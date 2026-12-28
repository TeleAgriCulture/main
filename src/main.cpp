/*\
 *
 * TeleAgriCulture Board Firmware
 *
 * Copyright (c) 2026 artdanion @ teleagriculture.org (letmegrow@teleagriculture.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 *
 *


/*********************************** VERSION 1.97 ****************************
/*
 *
 * board credentials are in /include/board_credentials.h  (BoardID, API_KEY and LORA credentials)
 *
 *
 * ------> Config Portal opens after double reset or holding BooT button for > 5sec
 *____________________________________________________________
 *
 * WiFi Access Points are unique per board (XXXX = last 4 hex chars of MAC, since v.1.85):
 *   Config Portal:  SSID: TAC_config_XXXX   password: enter123
 *   Dashboard (AP): SSID: TAC_dash_XXXX     password: enter123
 *____________________________________________________________
 *
 *
 * !! to build this project, take care that board_credentials.h is in the include folder (gets ignored by git)
 * !! for using LoRa set the right frequency for your region in platformio.ini
 *
 * ___________________________________________________________
 *
 * main() handles Config Accesspoint, WiFi, LoRa, load, save, time and display UI
 * sensorRead() in /include/sensor_Read.hpp takes car of the sensor reading
 * HTML rendering for Config Portal is done here: /lib/WiFiManagerTz/src/WiFiManagerTz.h
 *
 * Global vector to store connected Sensor data:
 * std::vector<Sensor> sensorVector;
 *
 * Sensor Data Name: sensorVector[i].measurements[j].data_name    --> in order of apperiance (temp, temp1, temp2 ...)
 * Sensor Value:     sensorVector[i].measurements[j].value
 *
/*/

#include <Arduino.h>
#include <esp_log.h>

#include <utilities/tac_logo.h>
#include <utilities/customTitle_picture.h>
#include <board_credentials.h>

#include <init_Board.h>
#include <file_functions.h>
#include <time_functions.h>
#include <ui_functions.h>
#include <web_functions.h>
#include <calibrate_functions.h>
#include <lora_functions.h>
#include <ota_update.h>

#define LOG_TAG "MAIN"     // must be before debug_functions.h include
#include <debug_functions.h>

#include <sensor_Read.hpp> // Sensor read handling
#include <WiFiManagerTz.h> // Setup Page html rendering and Web UI input handling ( save_Config() and save_Connectors() gets called in /lib/WiFiManagerTz.h handleValues() )
#include <RTClib.h>
#include "mqtt_support.h"
#include "osc_support.h"
#include "esp_task_wdt.h"

#ifndef TAC_REGION // set per region env in platformio.ini
#define TAC_REGION "EU"
#endif

#define DEBUG_PRINT false // full debug print
#define DOUBLERESETDETECTOR_DEBUG true

// Battery mode: after a brownout reset (battery could not deliver the current
// peak of LoRa TX / WiFi) sleep this long before powering the radios again.
#ifndef BROWNOUT_SLEEP_MIN
#define BROWNOUT_SLEEP_MIN 60
#endif
volatile bool configPortal_run = false;

// WiFi AP SSIDs and hostname (unique per board)
String boardConfigSSID;
String boardDashSSID;
String boardHostname;

// ----- Function declaration -----//
void openConfig(void);
void handleWakeupDisplay();

void setUPWiFi();
bool wifi_sendData(void);

void connectIfWifi();
void setupLoRaIfNeeded();
void setupSDCardIfNeeded();
void setupWebpageIfNeeded();

void setupMQTTIfNeeded();
void setupOSCIfNeeded();

void updateTimeHandle();
void handleButtonPresses();
void updateDisplay();

void enterDeepSleep(uint64_t sleep_us);
const char *resetReasonStr(esp_reset_reason_t reason);

void handleLoraLoop();
void handleWiFiLoop();
void handleSDLoop();
void handleMQTTLoop();
void handleOSCLoop();

// Callbacks
void configModeCallback(WiFiManager *myWiFiManager);
void on_time_available(struct timeval *t);
void onMqttMessage(char *topic, byte *payload, unsigned int len);

// Task
TaskHandle_t configTaskHandle;
void configButtonTask(void *parameter);

// Generate unique SSID from MAC address (unique device bytes, not OUI prefix)
String generateUniqueSSID(const char* prefix) {
  uint64_t chipid = ESP.getEfuseMac();
  char ssid[32];
  snprintf(ssid, sizeof(ssid), "%s_%02X%02X",
    prefix, (uint8_t)(chipid >> 40), (uint8_t)(chipid >> 32));
  return String(ssid);
}

void setup()
{
   esp_log_level_set("ledc", ESP_LOG_WARN); // suppress LEDC driver spam from analogWrite(GPIO48)

#if DEBUG_PRINT
   delay(2000);
#endif

   // Generate unique SSIDs and hostname for this board (based onn MAC adress)
   boardConfigSSID = generateUniqueSSID("TAC_config");
   boardDashSSID   = generateUniqueSSID("TAC_dash");
   boardHostname   = generateUniqueSSID("tac");
   hostname        = boardHostname;

   initBoard();
   initFiles();

   load_Sensors();    // Prototypes get loaded
   load_Connectors(); // Connectors lookup table
   load_Config();     // load config Data
   load_Cal();        // load calibration data

   otaBoot(); // new firmware on trial, or the last update failed

   initDisplayIfNeeded();
   handleWakeupDisplay();

   // Reset reason helps to tell a brownout (weak battery) from a crash
   const esp_reset_reason_t resetReason = esp_reset_reason();
   Serial.printf("Reset reason: %s\n", resetReasonStr(resetReason));

   // Battery protection: a brownout means the battery is too weak for the
   // radio current peaks. Starting LoRa/WiFi again right away would only end
   // in the next brownout (reset loop that drains the battery completely).
   // Sleep first so the solar panel can recharge the battery.
   if (useBattery && resetReason == ESP_RST_BROWNOUT)
   {
      Serial.printf("Brownout in battery mode -> deep sleep for %u min before next try\n",
                    (unsigned)BROWNOUT_SLEEP_MIN);
      drd->stop(); // otherwise the reset flag would look like a double reset later
      enterDeepSleep((uint64_t)BROWNOUT_SLEEP_MIN * uS_TO_MIN_FACTOR);
   }

   // Start the task to monitor the config button. Runs now in its own task, since there have been some issues with it
   // NOTE: a long press starts the config portal INSIDE this task, so WiFiManager,
   // the WebServer and all portal handlers (form parsing, JSON, SPIFFS writes,
   // RTC/time setup on "Submit") run on this stack. 4000 bytes overflowed on
   // Submit (stack canary -> reset), so keep this generous.
   xTaskCreatePinnedToCore(
       configButtonTask,
       "ConfigButtonTask",
       12288, // Stack size (bytes)
       NULL,
       1, // priority
       &configTaskHandle,
       0 // Core-ID: 0 (Loop runs on Core 1)
   );

   if (rtcEnabled)
      setESP32timeFromRTC(timeZone.c_str()); // Set the time on ESP32 using the RTC module

#if DEBUG_PRINT
   delay(2000);
   // printProtoSensors();
   printRTCInfo();
   Serial.println();
   checkLoadedStuff();
   scanI2CDevices();
   delay(200);
#endif

   // upload = "LORA";
   // upload = "WIFI";
   // useSDCard = true;
   // useBattery = false;

   Serial.print("\nBoard ID: ");
   Serial.println(boardID);

   if (forceConfig)
      openConfig();

   if (upload == "NO")
      no_upload = true;

   if (!useBattery)
      webpage = true;

   // Boot status: show the upload mode and the OTAA credentials that the LoRa
   // credential check below actually evaluates. These reflect the values after
   // load_Config() (stored board_config.json) and any config-portal input, which
   // override the compiled board_credentials.h — so this reveals whether the
   // stored or the compiled keys are active.
   Serial.println("\n--- Boot status: upload / LoRa credentials ---");
   Serial.printf("Upload mode : %s\n", upload.c_str());
   Serial.printf("OTAA DEVEUI : %s\n", OTAA_DEVEUI.c_str());
   Serial.printf("OTAA APPEUI : %s\n", OTAA_APPEUI.c_str());
   Serial.printf("OTAA APPKEY : %s\n", OTAA_APPKEY.c_str());
   Serial.println("----------------------------------------------");

   // LoRa fallback: if LoRa is selected but no OTAA credentials are stored,
   // switch back to WiFi mode for this session. A missing or unsupported LoRa
   // module no longer forces WiFi — it only triggers a serial warning, so boards
   // with newer/unrecognized radios still attempt to use LoRa.
   if (upload == "LORA")
   {
      bool credsOk = (OTAA_DEVEUI != "0000000000000000") &&
                     (OTAA_APPKEY != "00000000000000000000000000000000");

      if (!credsOk)
      {
         Serial.println("LoRa selected but OTAA credentials missing -> switching to WiFi");
         upload = "WIFI";

         if (useDisplay)
         {
            tft->fillScreen(ST7735_BLACK);
            tft->setTextColor(ST7735_ORANGE);
            tft->setFont(&FreeSans9pt7b);
            tft->setTextSize(1);
            tft->setCursor(5, 40);
            tft->print("No LoRa -");
            tft->setCursor(5, 60);
            tft->print("using WiFi");
            delay(1500);
         }
      }
      else if (!loRaModulePresent())
      {
         // Credentials are present, so we stay in LoRa mode. The probe did not
         // see a supported SX127x (RegVersion != 0x12) — warn, but continue;
         // transmissions may fail if the radio really is absent/incompatible.
         Serial.println("WARNING: no supported LoRa module detected (RegVersion != 0x12) "
                        "-> staying in LoRa mode, transmissions may fail");
      }
   }

   connectIfWifi();
   setupLoRaIfNeeded();
   setupSDCardIfNeeded();
   setupMQTTIfNeeded();
   setupOSCIfNeeded();
   setupWebpageIfNeeded();

   // continuous pulse sampling, only in LIVE mode and only if a HEART_RATE sensor is configured
   if (upload == "LIVE" && pulseSensorConfiguredPin() >= 0)
      startPulseSensorTask();
}

void loop()
{
   drd->loop(); // Process double reset detection

   analogWrite(TFT_BL, backlight_pwm); // Set the backlight brightness of the TFT display

   updateTimeHandle(); // Update time and handle periodic tasks (display & upload)
   handleButtonPresses();

   if (no_upload && !configPortal_run)
   {
      sensorRead(); // Read sensor data
      no_upload = false;

      if (rtcEnabled == true)
         setESP32timeFromRTC(timeZone.c_str());

      if ((!useBattery || !gotoSleep) && useDisplay)
      {
         renderPage(currentPage); // Render the current page on the display
      }
   }

   if (upload == "LORA" && !configPortal_run)
      handleLoraLoop();

   if (upload == "WIFI" && !configPortal_run)
      handleWiFiLoop();

   if (saveDataSDCard && !configPortal_run && tft)
      tft->drawRGBBitmap(145, 2, sdcard_icon, 14, 19);

   if (useSDCard && !configPortal_run)
      handleSDLoop();

   if (upload == "LIVE")
   {
      if (live_mode == "MQTT" && !configPortal_run)
         handleMQTTLoop();

      if (live_mode == "OSC" && !configPortal_run)
         handleOSCLoop();
   }

   updateDisplay();

   if (webpage && !configPortal_run)
      server.handleClient(); // Handle incoming client requests

   vTaskDelay(50);
}

void openConfig()
{
   startBlinking(); // Start blinking an LED to indicate configuration mode

   backlight_pwm = 200;
   analogWrite(TFT_BL, backlight_pwm); // Backlight on for config mode... in deepsleep its off

   setUPWiFi();

   Serial.println("Starting Config Portal");

   // set callback that gets called when connecting to previous WiFi fails, and enters Access Point mode
   wifiManager.setAPCallback(configModeCallback);
   Serial.print("Board ID: ");
   Serial.println(boardID);
   Serial.print("Config Portal SSID: ");
   Serial.println(boardConfigSSID);
   Serial.println("PW: enter123");

   wifiManager.setCleanConnect(true);

   if (!wifiManager.startConfigPortal(boardConfigSSID.c_str(), "enter123"))
   {
      Serial.println("failed to connect and hit timeout");
      delay(3000);
      ESP.restart();
   }
   ESP.restart();
}

void handleWakeupDisplay()
{
   if (useBattery && useDisplay && !userWakeup)
   {
      analogWrite(TFT_BL, 0);
      tft->fillScreen(ST7735_BLACK);
   }

   if (!useBattery && useDisplay)
   {
      analogWrite(TFT_BL, backlight_pwm);
      tft->fillScreen(background_color);
      tft->drawRGBBitmap(0, 0, tac_logo, 160, 128);
   }

   if (userWakeup && useDisplay)
   {
      analogWrite(TFT_BL, backlight_pwm);
      tft->fillScreen(ST7735_BLACK);
      tft->setTextColor(0x9E6F);
      tft->setFont(&FreeSans9pt7b);
      tft->setCursor(5, 50);
      tft->print("Wakeup by USER");
   }
}

void setUPWiFi()
{
   if (customNTPaddress != NULL)
   {
      if (WiFiManagerNS::NTP::NTP_Servers.size() == NUM_PREDIFINED_NTP)
      {
         const std::string constStr = customNTPaddress.c_str();
         WiFiManagerNS::NTP::NTP_Server newServer = {"Custom NTP Server", constStr};
         WiFiManagerNS::NTP::NTP_Servers.push_back(newServer);
      }
   }

   if (useNTP)
   {
      // optionally attach external RTC update callback
      WiFiManagerNS::NTP::onTimeAvailable(&on_time_available);
   }

   // set callback that gets called when connecting to previous WiFi fails, and enters Access Point mode
   wifiManager.setAPCallback(configModeCallback);

   // attach board-setup page to the WiFi Manager
   WiFiManagerNS::init(&wifiManager);

#if DEBUG_PRINT
   wifiManager.setDebugOutput(true);
#endif

   wifiManager.setHostname(hostname.c_str());
   wifiManager.setTitle("Board Config");
   wifiManager.setCustomHeadElement(custom_Title_Html.c_str());

   Serial.println("Starting WiFi");

   wifiManager.setConnectRetries(10);
   wifiManager.setCleanConnect(true);
   wifiManager.setConfigPortalBlocking(true);
   wifiManager.setTimeout(900); // set timeout for ConfigPortal to 15min (900s)

   //custom menu added to WiFiMAnager
   std::vector<const char *> menu = {"custom", "wifi", "info", "update", "restart", "exit"};
   wifiManager.setMenu(menu);

   wifiManager.setShowInfoUpdate(true);
   wifiManager.setDarkMode(true);
   wifiManager.setSaveConfigCallback([]()
                                     { configSaved = true; }); // restart on credentials save, ESP32 doesn't like to switch between AP/STA

   Serial.println("WiFi data initialized");
}

bool wifi_sendData(void)
{
   size_t nItems = 0;
   size_t keyBytes = 0;

   for (size_t i = 0; i < sensorVector.size(); ++i)
   {
      const Sensor &s = sensorVector[i];
      int cap = arrlen(s.measurements); // == 8
      int nTake = s.returnCount;
      if (nTake < 0)
         nTake = 0;
      if (nTake > cap)
      {
         LOGW("sensor[%u]: returnCount=%d > cap=%d, clamping", (unsigned)i, s.returnCount, cap);
         nTake = cap;
      }
      for (int j = 0; j < nTake; ++j)
      {
         const Measurement &m = s.measurements[j];
         if (m.data_name.length() == 0)
            continue;
         if (isnan(m.value))
            continue;
         ++nItems;
         keyBytes += (size_t)m.data_name.length() + 1;
      }
   }

   const size_t capacity = JSON_OBJECT_SIZE(nItems + 2) + keyBytes + nItems * 16 + 64 + layoutJsonCapacity();
   DynamicJsonDocument docMeasures(capacity);

   LOGD("build JSON: sensors=%u, items=%u, capacity=%u",
        (unsigned)sensorVector.size(), (unsigned)nItems, (unsigned)capacity);

   for (size_t i = 0; i < sensorVector.size(); ++i)
   {
      const Sensor &s = sensorVector[i];
      int cap = arrlen(s.measurements);
      int nTake = s.returnCount;
      if (nTake < 0)
         nTake = 0;
      if (nTake > cap)
         nTake = cap;

      for (int j = 0; j < nTake; ++j)
      {
         const Measurement &m = s.measurements[j];
         if (m.data_name.length() == 0)
         {
            LOGD("sensor[%u].m[%d]: empty name, skip", (unsigned)i, j);
            continue;
         }
         if (isnan(m.value))
         {
            LOGD("sensor[%u].m[%d]: NaN, skip", (unsigned)i, j);
            continue;
         }
         const float v = round2f(static_cast<float>(m.value)); // value ist double → float
         docMeasures[m.data_name] = v;
      }
   }

   char timeString[64];
   getLocalTimeString(timeString, sizeof(timeString));
   if (timeString[0] != '\0')
      docMeasures["time"] = timeString;

   // What is plugged in where, when due (0 = not added).
   const uint32_t layoutSent = addLayoutIfDue(docMeasures);

   if (docMeasures.overflowed())
   {
      LOGW("JSON overflowed (cap=%u). Ergebnis kann abgeschnitten sein!", (unsigned)capacity);
   }

   // 4) Serialisieren
   String output;
   output.reserve(capacity + 32);
   serializeJson(docMeasures, output);

   if (output.length() <= 2)
   { // "{}" 
      LOGI("kein sendbarer Inhalt (empty JSON)");
      return false;
   }

   LOGD("payload bytes=%u", (unsigned)output.length());


   if (WiFi.status() != WL_CONNECTED)
   {
      LOGW("WiFi disconnected, attempting reconnect");
      WiFi.reconnect();
      for (int i = 0; i < 50 && WiFi.status() != WL_CONNECTED; i++) delay(100);
      if (WiFi.status() != WL_CONNECTED)
      {
         LOGW("WiFi reconnect failed, abort");
         return false;
      }
   }

   const String serverName = "https://kits.teleagriculture.org/api/kits/" + String(boardID) + "/measurements";
   const String api_Bearer = "Bearer " + API_KEY;


   String api_tail = (API_KEY.length() > 6) ? API_KEY.substring(API_KEY.length() - 6) : API_KEY;
   LOGI("POST %s (items=%u), token[..%s]", serverName.c_str(), (unsigned)nItems, api_tail.c_str());

   WiFiClientSecure client;
   client.setCACertBundle(rootca_bundle_crt_start);

   HTTPClient https;

   if (!https.begin(client, serverName))
   {
      LOGE("HTTPS begin() failed");
      return false;
   }

   https.addHeader("Content-Type", "application/json");
   https.addHeader("Authorization", api_Bearer);
   https.addHeader("X-Firmware", TAC_VERSION " " TAC_REGION);
   LOGI("X-Firmware: %s", TAC_VERSION " " TAC_REGION);

   if (otaResult().length())
      https.addHeader("X-Firmware-Result", otaResult());

   https.setTimeout(5000);

   // The site answers `X-Layout: wanted` when it holds no layout for this kit,
   // and `X-Firmware-Update` when someone asked for an update.
   const char *replyHeaders[] = {"X-Layout", "X-Firmware-Update"};
   https.collectHeaders(replyHeaders, 2);

   const int httpCode = https.POST((uint8_t *)output.c_str(), output.length());
   if (httpCode <= 0)
   {
      LOGE("HTTP POST error: %d", httpCode);
      https.end();
      return false;
   }

   LOGI("HTTP %d", httpCode);
   const bool sent = httpCode >= 200 && httpCode < 300;
   if (sent)
   {
      if (layoutSent != 0)
         markLayoutSent(layoutSent);
      else if (https.header("X-Layout") == "wanted")
      {
         LOGI("layout: the site asked for it, sending with the next upload");
         rtcLayoutWanted = true;
      }
      otaSetOffer(https.header("X-Firmware-Update"));
   }
   https.end();
   return sent;
}

void connectIfWifi()
{
   if (upload != "WIFI")
      return;

   if (useEnterpriseWPA)
   {
      esp_wifi_sta_wpa2_ent_set_ca_cert((uint8_t *)user_CA.c_str(), strlen(user_CA.c_str()) + 1);
      esp_wifi_sta_wpa2_ent_set_identity((uint8_t *)anonym.c_str(), strlen(anonym.c_str()));
   }

   setUPWiFi();
   startBlinking();

   // set callback that gets called when connecting to previous WiFi fails, and enters Access Point mode
   wifiManager.setAPCallback(configModeCallback);

   bool success = wifiManager.autoConnect(boardConfigSSID.c_str(), "enter123");

   if (!success)
   {
      Serial.println("Failed to connect");
      ESP.restart();
   }
   else
   {
      Serial.println("Connected");

      if (upload == "WIFI")
         sendDataWifi = true;

      if (useDisplay)
      {
         analogWrite(TFT_BL, backlight_pwm); // turn TFT Backlight on
         tft->fillScreen(ST7735_BLACK);
         tft->setTextColor(ST7735_ORANGE);
         tft->setFont(&FreeSans9pt7b);
         tft->setTextSize(1);
         tft->setCursor(5, 50);
         tft->print("WiFi Connected");
      }

      if ((WiFi.status() == WL_CONNECTED) && useNTP)
      {
         WiFiManagerNS::configTime();
         WiFiManagerNS::NTP::onTimeAvailable(&on_time_available);
      }
      else if (!useNTP && !rtcEnabled)
      {
         String header = get_header();

         if (!setEsp32TimeFromHeader(header, timeZone))
         {
            Serial.println("Failed to set time");
         }
      }
   }

   stopBlinking();

   if (configSaved) {
      Serial.println("WiFi credentials saved, restarting to apply");
      delay(500);
      ESP.restart();
   }
}

void setupLoRaIfNeeded()
{
   if (upload != "LORA")
      return;

   // WiFiManagerNS::TZ::loadPrefs();

   if (rtcEnabled == true)
      setESP32timeFromRTC(timeZone.c_str());

   digitalWrite(SW_3V3, HIGH);
   delay(500);

   sendDataLoRa = true;

   convertTo_LSB_EUI(OTAA_DEVEUI, dev_eui);
   convertTo_LSB_EUI(OTAA_APPEUI, app_eui);
   convertTo_MSB_APPKEY(OTAA_APPKEY, app_key);

   // LMIC init
   os_init();

   if (loraJoined && (!freshBoot)) // new join request every 24h because freshBoot gets reseted
   {
      loadLORA_State(); // load the LMIC settings
      delay(200);

      if ((RTC_LMIC.seqnoUp != 0) && CFG_LMIC_EU_like) // just for EU
      {
         Serial.println("load air time for channels");
         delay(200);
         loadLMICFromRTC();
         delay(200);
      }
   }
   else
   {
      // Reset the MAC state. Session and pending data transfers will be discarded.
      LMIC_reset();
      LMIC_setClockError(MAX_CLOCK_ERROR * 5 / 100);
      freshBoot = false;
      loraJoined = false;
      // LMIC_startJoining();
   }
}

void setupSDCardIfNeeded()
{
   if (!saveDataSDCard)
      return;

   digitalWrite(SW_3V3, HIGH);
   delay(200);

   if (!SD.begin(SPI_CON_CS, *spi))
   {
      Serial.println("Card Mount Failed");
      return;
   }

   uint8_t cardType = SD.cardType();
   if (cardType == CARD_NONE)
   {
      Serial.println("No SD card attached");
      return;
   }

   Serial.print("SD Card Type: ");
   Serial.println(cardType == CARD_MMC ? "MMC" : cardType == CARD_SD ? "SDSC"
                                             : cardType == CARD_SDHC ? "SDHC"
                                                                     : "UNKNOWN");

   Serial.printf("SD Card Size: %lluMB\n", SD.cardSize() / (1024 * 1024));

   SD.end();

   saveDataSDCard = true;
   digitalWrite(SW_3V3, LOW);
}

void setupWebpageIfNeeded()
{
   if (!webpage || forceConfig)
      return;

   WiFi.mode(WIFI_AP_STA);
   WiFi.softAP(boardDashSSID.c_str(), "enter123");

   IPAddress IP = WiFi.softAPIP();
   Serial.print("Dashboard AP: ");
   Serial.print(boardDashSSID);
   Serial.print("  IP: ");
   Serial.println(IP);

   if (MDNS.begin(boardHostname.c_str()))
   {
      Serial.println("MDNS responder started");
   }

   server.on("/", handleRoot);
   server.on("/test.svg", drawGraph);
   server.on("/inline", []()
             { server.send(200, "text/plain", "this works as well"); });
   server.on("/calibrate", handleCalibrate);
   server.on("/calread",   handleCalRead);
   server.on("/calsave",   HTTP_POST, handleCalSave);
   server.onNotFound(handleNotFound);
   server.begin();

   Serial.println("HTTP server started");
}

void setupMQTTIfNeeded()
{
   if (upload != "LIVE" || live_mode != "MQTT" || forceConfig)
      return;

   setUPWiFi();

   wifiManager.setAPCallback(configModeCallback);
   bool success = wifiManager.autoConnect(boardConfigSSID.c_str(), "enter123");
   if (!success)
   {
      Serial.println("Failed to connect");
      ESP.restart();
   }

   Serial.println("WiFi connected");

   if (configSaved) {
      Serial.println("WiFi credentials saved, restarting to apply");
      delay(500);
      ESP.restart();
   }

   if (live_mode == "MQTT")
      sendDataMQTT = true;

   if ((WiFi.status() == WL_CONNECTED) && useNTP)
   {
      WiFiManagerNS::configTime();
      WiFiManagerNS::NTP::onTimeAvailable(&on_time_available);
   }
   else if (!useNTP && !rtcEnabled)
   {
      String header = get_header();
      if (!setEsp32TimeFromHeader(header, timeZone))
      {
         Serial.println("Failed to set time");
      }
   }

   selectMqttNetClient();

#if DEBUG_PRINT
   Serial.print("Network is ok: ");
   Serial.println(mqttPreflightCheck(mqtt_server_ip, mqtt_port));
#endif

   setMqttServerFromString(mqtt_server_ip, mqtt_port);

   mqtt.setKeepAlive(30);
   mqtt.setBufferSize(2048);

   mqttConnectNow();

   Serial.println("MQTT Setup done...");
}

void setupOSCIfNeeded()
{
   if (upload != "LIVE" || live_mode != "OSC" || forceConfig)
      return;

   setUPWiFi();
   wifiManager.setAPCallback(configModeCallback);
   if (!wifiManager.autoConnect(boardConfigSSID.c_str(), "enter123"))
   {
      Serial.println("Failed to connect");
      ESP.restart();
   }
   Serial.println("WiFi connected");

   if (configSaved) {
      Serial.println("WiFi credentials saved, restarting to apply");
      delay(500);
      ESP.restart();
   }

   sendDataOSC = true;

   if ((WiFi.status() == WL_CONNECTED) && useNTP)
   {
      WiFiManagerNS::configTime();
      WiFiManagerNS::NTP::onTimeAvailable(&on_time_available);
   }
   else if (!useNTP && !rtcEnabled)
   {
      String header = get_header();
      if (!setEsp32TimeFromHeader(header, timeZone))
      {
         Serial.println("Failed to set time");
      }
   }

   if (!oscConnectNow())
   {
      Serial.println("OSC: initial resolve failed (will retry).");
   }

   Serial.println("OSC Setup done...");
}

void updateTimeHandle()
{
   // --- time & day change handling ---
   time_t rawtime;
   time(&rawtime);
   localtime_r(&rawtime, &timeInfo);
   currentDay = timeInfo.tm_mday;

   // Not while the config portal runs: "Submit" sets the clock (day may change)
   // and an HTTPS request from here would race the portal's WebServer in AP mode.
   if ((currentDay != lastDay) && (upload == "WIFI") && !WiFiManagerNS::NTPEnabled && !freshBoot && !configPortal_run)
   {
      String header = get_header();
      if (!setEsp32TimeFromHeader(header, timeZone))
      {
         Serial.println("Failed to set time");
      }
      lastDay = currentDay;
   }

   const unsigned long now = millis();

   // --- interval-based upload (default mode) ---
   if (now - previousMillis_upload >= (upload_interval * mS_TO_MIN_FACTOR))
   {
      if (upload == "NO")
      {
         no_upload = true;
      }
      if (upload == "WIFI")
      {
         sendDataWifi = true;
      }
      if (upload == "LORA" && !useBattery && loraJoined)
      {
         sendDataLoRa = true;
      }

      if (!instant_upload)
      { // instant handles LIVE separately
         if (live_mode == "MQTT")
            sendDataMQTT = true;
         if (live_mode == "OSC")
            sendDataOSC = true;
      }

      if (saveDataSDCard)
      {
         useSDCard = true;
      }

      previousMillis_upload = now;
   }

   // --- instant upload (only when new data available) ---
   if (instant_upload && newSensorDataAvailable)
   {
      static unsigned long lastInstantPush = 0;
      const uint32_t minGap = 50; // ms, caps LIVE mode at 20 sends/sec

      if (now - lastInstantPush >= minGap)
      {
         if (live_mode == "MQTT")
            sendDataMQTT = true;
         if (live_mode == "OSC")
            sendDataOSC = true;

         lastInstantPush = now;
         newSensorDataAvailable = false; // reset flag once handled
      }
   }

   // --- periodic UI/power tasks ---
   if (now - previousMillis >= interval) // dim TFT after 1 min
   {
      backlight_pwm = 5;
      previousMillis = now;

      if (useBattery)
      {
         if (upload == "WIFI")
            gotoSleep = true;
         if (upload == "LORA")
            gotoSleep = true;
         if (useSDCard)
            gotoSleep = true;
      }
   }

   if (now - previousMillis_long >= interval2) // turn off TFT after 5 min
   {
      backlight_pwm = 0;
      previousMillis_long = now;
      displayRefresh = true;
      if (tft) // tft is nullptr when the display is not in use
      {
         tft->fillScreen(ST7735_BLACK);
         tft->enableSleep(true);
      }
   }
}

void handleButtonPresses()
{
   // navigate with Down-Button
   if (downButton.pressed())
   {
      currentPage = (currentPage + 1) % num_pages;
      backlight_pwm = 250;
      tft->enableSleep(false);
      gotoSleep = false;
   }

   // navigate with Up-Button
   if (upButton.pressed())
   {
      currentPage = (currentPage - 1 + num_pages) % num_pages;
      backlight_pwm = 250;
      tft->enableSleep(false);
      upButtonsMillis = millis(); // start time stored
      gotoSleep = false;
   }
}

void configButtonTask(void *parameter)
{
   unsigned long pressStart = 0;
   bool pressed = false;

   for (;;)
   {
      if (digitalRead(LEFT_BUTTON_PIN) == LOW)
      {
         if (!pressed)
         {
            // first edge -> remember start time
            pressed = true;
            pressStart = millis();
         }
         // already pressed for more than 4s?
         if (pressed && (millis() - pressStart > 4000))
         {
            Serial.println("Long press detected -> Starting ConfigPortal");
            configPortal_run = true;

            startBlinking();

            if (webpage)
            {
               server.close();
            }
            if (upload != "WIFI")
            {
               setUPWiFi();
            }

            // stopping Button Task Watchdog
            esp_task_wdt_delete(xTaskGetIdleTaskHandleForCPU(0));
            esp_task_wdt_delete(xTaskGetIdleTaskHandleForCPU(1));
            wifiManager.setCleanConnect(true);

            // start configuration portal
            if (!wifiManager.startConfigPortal(boardConfigSSID.c_str(), "enter123"))
            {
               Serial.println("failed to connect and hit timeout");
               delay(3000);
            }
            ESP.restart();
         }
      }
      else
      {
         // config button (LEFT_BUTTON_PIN) released -> reset
         pressed = false;
         pressStart = 0;
      }

      vTaskDelay(50 / portTICK_PERIOD_MS); // check every 50ms
   }
}

void updateDisplay()
{
   if (useDisplay && (!useBattery || !gotoSleep))
   {
      num_pages = NUM_PAGES + total_measurement_pages; // Calculate the total number of pages

      // Refresh the display if the current page has changed
      if ((currentPage != lastPage) || displayRefresh)
      {
         lastPage = currentPage;
         if ((useDisplay && !useBattery) || (userWakeup && useDisplay))
         {
            analogWrite(TFT_BL, backlight_pwm); // Turn on the TFT Backlight
            renderPage(currentPage);            // Render the current page on the display
            displayRefresh = false;
         }
      }

      if (currentPage == 0)
      {
         if ((now() != prevDisplay) && upload == "WIFI")
         {
            // Update the display only if time has changed
            prevDisplay = now();
            if (useDisplay && (!useBattery || !gotoSleep))
            {
               digitalClockDisplay(5, 95, false); // Display the digital clock
            }
         }
      }
   }
}

// Layout uplink waiting to go after this wake's readings.
static uint8_t loraLayoutBytes[LAYOUT_LORA_HEADER + 2 * LAYOUT_MAX_ENTRIES];
static uint8_t loraLayoutLength = 0;
static uint32_t loraLayoutHash = 0;

void handleLoraLoop()
{
   os_runloop_once(); // Run the LoRaWAN OS run loop

   if (sendDataLoRa && layoutState == LayoutState::Idle) // If it's time to send lora data
   {
      sensorRead(); // Read sensor data

      sendDataLoRa = false;
      gotoSleep = false;

      if (useSDCard)
      {
         if (SD.begin(SPI_CON_CS, *spi))
         {
            SD_sendData();
            saveDataSDCard = false;
         }
         else
            Serial.println("Card mount failed, continuing with LoRa");
      }

      if (lora_sendData())
      {
         loraLayoutLength = loraLayoutIfDue(loraLayoutBytes, sizeof(loraLayoutBytes), loraLayoutHash);
         if (loraLayoutLength) layoutState = LayoutState::AfterReadings;
      }
      else if (!userWakeup)
      {
         // With no queued frame LMIC may never start joining or emit TXCOMPLETE.
         if (useBattery && !loraJoined && !(LMIC.opmode & (OP_JOINING | OP_TXRXPEND | OP_TXDATA)))
            enterDeepSleep((uint64_t)upload_interval * uS_TO_MIN_FACTOR);
         gotoSleep = true;
      }
   }

   // One optional uplink per cycle. Never cancel readings or active RX/TX.
   constexpr uint32_t layoutWaitMs = 15000;
   if ((layoutState == LayoutState::Ready || layoutState == LayoutState::Queued) &&
       millis() - layoutReadyAt >= layoutWaitMs)
   {
      if (layoutState == LayoutState::Queued) LMIC_clrTxData();
      Serial.println("Layout deferred to next cycle");
      layoutState = LayoutState::Idle;
      if (!userWakeup) gotoSleep = true;
   }
   else if (layoutState == LayoutState::Ready && loraJoined && LMIC_queryTxReady())
   {
      if (!lora_sendLayout(loraLayoutBytes, loraLayoutLength))
      {
         layoutState = LayoutState::Idle;
         if (!userWakeup) gotoSleep = true;
      }
   }
   else if (layoutState == LayoutState::Done)
   {
      markLayoutSent(loraLayoutHash);
      layoutState = LayoutState::Idle;
   }

   if (loraJoinFailed && useDisplay)
   {
      analogWrite(TFT_BL, backlight_pwm); // turn TFT Backlight on
      tft->fillScreen(background_color);

      tft->setTextColor(0x9E6F);
      tft->setFont(&FreeSans9pt7b);
      tft->setTextSize(1);
      tft->setCursor(5, 50);
      tft->print("NO LORA GW near");
   }

   if (loraJoinFailed && useBattery)
   {
      // No JoinAccept after LORA_JOIN_MAX_ATTEMPTS: don't stay awake re-joining
      // (drains the battery). Sleep and start a fresh join after wake-up
      // (loraJoined is still false, so setupLoRaIfNeeded() does LMIC_reset()).
      Serial.printf("NO Gateway found (%u join attempts) -> deep sleep for %u min, then retry\n",
                    loraJoinAttempts, (unsigned)LORA_JOIN_FAIL_SLEEP_MIN);
      enterDeepSleep((uint64_t)LORA_JOIN_FAIL_SLEEP_MIN * uS_TO_MIN_FACTOR);
   }

   const bool timeCriticalJobs = os_queryTimeCriticalJobs(ms2osticksRound((TX_INTERVAL * 1000)));

   if (!timeCriticalJobs && !(LMIC.opmode & OP_TXRXPEND) && loraJoined) // if no transmission is active
   {
      if ((useBattery || !useDisplay) && gotoSleep)
      {
         Serial.print(F("Can go sleep "));

         saveLORA_State();
         saveLMICToRTC(TX_INTERVAL);
         delay(200);

         esp_sleep_enable_ext1_wakeup(BUTTON_PIN_BITMASK, ESP_EXT1_WAKEUP_ALL_LOW);
         uint64_t time_interval = (uint64_t)upload_interval * uS_TO_MIN_FACTOR; // 64 bit: 60 min = 3.6e9 us overflows int
         esp_sleep_enable_timer_wakeup(time_interval);

         // Stop all events
         blinker.detach();

         // Stop I2C
         Wire.end();

         if (tft) // tft is nullptr when the display is not in use
         {
            tft->fillScreen(ST7735_BLACK);
            tft->enableSleep(true);
         }
         analogWrite(TFT_BL, 0); // turn TFT Backlight off
         delay(100);

         // Stop SPI
         spi_bus_free(SPI2_HOST);

         // Reset Pins
         gpio_reset_pin((gpio_num_t)SW_3V3);
         gpio_reset_pin((gpio_num_t)SW_5V);
         gpio_reset_pin((gpio_num_t)TFT_BL);

         pinMode(SW_3V3, OUTPUT);
         digitalWrite(SW_3V3, LOW);
         pinMode(SW_5V, OUTPUT);
         digitalWrite(SW_5V, LOW);
         pinMode(TFT_BL, OUTPUT);
         digitalWrite(TFT_BL, LOW);

         gpio_hold_en((gpio_num_t)SW_3V3);
         gpio_hold_en((gpio_num_t)SW_5V);
         gpio_hold_en((gpio_num_t)TFT_BL);

         gpio_deep_sleep_hold_en();

         Serial.print("Setup ESP32 to sleep for ");
         Serial.print(upload_interval);
         Serial.println(" minutes");
         Serial.print("wakeup in: ");
         Serial.print(time_interval);
         Serial.println(" MicroSeconds");

         Serial.end();
         Serial.flush();

         delay(100);

         esp_deep_sleep_start(); // Enter deep sleep mode
      }
   }
}

// Deep sleep for the battery-protection paths (LoRa join failed, brownout).
// Same power-down as the regular sleep paths: switched 3V3/5V rails (sensors,
// LoRa module) and TFT backlight are held low, the button wake-up stays armed.
// No LoRa session is saved here — there is none, the next wake-up joins fresh.
void enterDeepSleep(uint64_t sleep_us)
{
   esp_sleep_enable_ext1_wakeup(BUTTON_PIN_BITMASK, ESP_EXT1_WAKEUP_ALL_LOW);
   esp_sleep_enable_timer_wakeup(sleep_us);

   // Stop all events
   blinker.detach();

   // Stop I2C
   Wire.end();

   if (tft) // tft is only created when the display is in use
   {
      tft->fillScreen(ST7735_BLACK);
      tft->enableSleep(true);
   }
   analogWrite(TFT_BL, 0); // turn TFT Backlight off
   delay(100);

   // Stop SPI
   spi_bus_free(SPI2_HOST);

   // Reset Pins
   gpio_reset_pin((gpio_num_t)SW_3V3);
   gpio_reset_pin((gpio_num_t)SW_5V);
   gpio_reset_pin((gpio_num_t)TFT_BL);

   pinMode(SW_3V3, OUTPUT);
   digitalWrite(SW_3V3, LOW);
   pinMode(SW_5V, OUTPUT);
   digitalWrite(SW_5V, LOW);
   pinMode(TFT_BL, OUTPUT);
   digitalWrite(TFT_BL, LOW);

   gpio_hold_en((gpio_num_t)SW_3V3);
   gpio_hold_en((gpio_num_t)SW_5V);
   gpio_hold_en((gpio_num_t)TFT_BL);

   gpio_deep_sleep_hold_en();

   Serial.printf("Setup ESP32 to sleep for %llu minutes\n", sleep_us / uS_TO_MIN_FACTOR);
   Serial.flush();
   delay(100);

   esp_deep_sleep_start(); // Enter deep sleep mode
}

const char *resetReasonStr(esp_reset_reason_t reason)
{
   switch (reason)
   {
   case ESP_RST_POWERON:   return "POWERON (power-on)";
   case ESP_RST_EXT:       return "EXT (external pin)";
   case ESP_RST_SW:        return "SW (software restart)";
   case ESP_RST_PANIC:     return "PANIC (crash / exception)";
   case ESP_RST_INT_WDT:   return "INT_WDT (interrupt watchdog)";
   case ESP_RST_TASK_WDT:  return "TASK_WDT (task watchdog)";
   case ESP_RST_WDT:       return "WDT (other watchdog)";
   case ESP_RST_DEEPSLEEP: return "DEEPSLEEP (wake from deep sleep)";
   case ESP_RST_BROWNOUT:  return "BROWNOUT (supply voltage too low)";
   case ESP_RST_SDIO:      return "SDIO";
   default:                return "UNKNOWN";
   }
}

void handleWiFiLoop()
{
   if (sendDataWifi)
   {
      sensorRead(); // Read sensor data
      delay(1000);
      if (wifi_sendData()) // Send data via WiFi
         otaUploaded();
      else if (otaOnTrial())
      {
         delay(15000); // new firmware tries again, sleeping would bring the old one back
         return;
      }

      if (!configPortal_run)
         otaUpdateIfOffered();

      sendDataWifi = false;

      setUploadTime();

      if ((!useBattery || !gotoSleep) && useDisplay)
      {
         renderPage(currentPage); // Render the current page on the display
      }
   }
   if (!saveDataSDCard)
   {
      if ((useBattery && gotoSleep) || (!useDisplay))
      {
         // Stop WiFi before sleep
         wifiManager.disconnect();
         WiFi.mode(WIFI_OFF);

         esp_sleep_enable_ext1_wakeup(BUTTON_PIN_BITMASK, ESP_EXT1_WAKEUP_ALL_LOW);
         if (upload_interval == 60)
         {
            esp_sleep_enable_timer_wakeup((seconds_to_next_hour() - 15) * uS_TO_S_FACTOR);
            Serial.println("Setup ESP32 to sleep for " + String(seconds_to_next_hour() / 60) + " Minutes");
         }
         else
         {
            uint64_t time_interval = (uint64_t)upload_interval * uS_TO_MIN_FACTOR; // 64 bit: 60 min = 3.6e9 us overflows int
            esp_sleep_enable_timer_wakeup(time_interval);
            Serial.print("Setup ESP32 to sleep for ");
            Serial.print(upload_interval);
            Serial.println(" minutes");
         }

         // Stop all events
         blinker.detach();

         // Stop I2C
         Wire.end();

         if (tft) // tft is nullptr when the display is not in use
         {
            tft->fillScreen(ST7735_BLACK);
            tft->enableSleep(true);
         }
         analogWrite(TFT_BL, 0); // turn TFT Backlight off

         // Stop SPI
         spi_bus_free(SPI2_HOST);

         // Reset Pins
         gpio_reset_pin((gpio_num_t)SW_3V3);
         gpio_reset_pin((gpio_num_t)SW_5V);
         gpio_reset_pin((gpio_num_t)TFT_BL);

         pinMode(SW_3V3, OUTPUT);
         digitalWrite(SW_3V3, LOW);
         pinMode(SW_5V, OUTPUT);
         digitalWrite(SW_5V, LOW);
         pinMode(TFT_BL, OUTPUT);
         digitalWrite(TFT_BL, LOW);

         gpio_hold_en((gpio_num_t)SW_3V3);
         gpio_hold_en((gpio_num_t)SW_5V);
         gpio_hold_en((gpio_num_t)TFT_BL);

         gpio_deep_sleep_hold_en();

         Serial.end();
         Serial.flush();

         delay(100);

         esp_deep_sleep_start(); // Enter deep sleep mode
      }
   }
}

void handleSDLoop()
{
   digitalWrite(SW_3V3, HIGH);
   delay(200);

   if (!SD.begin(SPI_CON_CS, *spi))
   {
      Serial.println("Card Mount Failed");
      return;
   }

   sensorRead(); 
   delay(1000);
   SD_sendData(); // Send data to SD Card

   useSDCard = false;

   setUploadTime();

   if ((!useBattery || !gotoSleep) && useDisplay)
   {
      renderPage(currentPage); // Render the current page on the display
   }

   if ((useBattery && gotoSleep) || (!useDisplay))
   {
      // Stop WiFi before sleep
      wifiManager.disconnect();
      WiFi.mode(WIFI_OFF);

      esp_sleep_enable_ext1_wakeup(BUTTON_PIN_BITMASK, ESP_EXT1_WAKEUP_ALL_LOW);
      if (upload_interval == 60)
      {
         esp_sleep_enable_timer_wakeup((seconds_to_next_hour() - 15) * uS_TO_S_FACTOR);
         Serial.println("Setup ESP32 to sleep for " + String(seconds_to_next_hour() / 60) + " Minutes");
      }
      else
      {
         uint64_t time_interval = (uint64_t)upload_interval * uS_TO_MIN_FACTOR; // 64 bit: 60 min = 3.6e9 us overflows int
         esp_sleep_enable_timer_wakeup(time_interval);
         Serial.print("Setup ESP32 to sleep for ");
         Serial.print(upload_interval);
         Serial.println(" minutes");
      }

      // Stop all events
      blinker.detach();

      // Stop I2C
      Wire.end();

      if (tft) // tft is nullptr when the display is not in use
      {
         tft->fillScreen(ST7735_BLACK);
         tft->enableSleep(true);
      }
      analogWrite(TFT_BL, 0); // turn TFT Backlight off

      // Stop SPI
      spi_bus_free(SPI2_HOST);

      // Reset Pins
      gpio_reset_pin((gpio_num_t)SW_3V3);
      gpio_reset_pin((gpio_num_t)SW_5V);
      gpio_reset_pin((gpio_num_t)TFT_BL);

      pinMode(SW_3V3, OUTPUT);
      digitalWrite(SW_3V3, LOW);
      pinMode(SW_5V, OUTPUT);
      digitalWrite(SW_5V, LOW);
      pinMode(TFT_BL, OUTPUT);
      digitalWrite(TFT_BL, LOW);

      gpio_hold_en((gpio_num_t)SW_3V3);
      gpio_hold_en((gpio_num_t)SW_5V);
      gpio_hold_en((gpio_num_t)TFT_BL);

      gpio_deep_sleep_hold_en();

      Serial.end();
      Serial.flush();

      delay(100);

      esp_deep_sleep_start(); // Enter deep sleep mode
   }
}

void handleMQTTLoop()
{
   mqttLoop();

   if (sendDataMQTT)
   {
      sensorRead();
      publishLiveTopics();
      sendDataMQTT = false;
   }
}

void handleOSCLoop()
{
   oscLoop();

   if (sendDataOSC)
   {
      sensorRead();
      publishLiveOsc();
      sendDataOSC = false;
   }
}

// callback function, fired when NTP gets updated.
void on_time_available(struct timeval *t)
{
   const char *tz = timeZone.c_str();
   setenv("TZ", tz, 1);
   tzset();

   Serial.println("NTP time updated");

   if (rtcEnabled && rtc.begin())
   {
      rtc.adjust(DateTime(t->tv_sec));
      Serial.println("RTC updated from NTP");
      setESP32timeFromRTC(timeZone.c_str());
   }

#if DEBUG_PRINT
   printLocalTime();
   printRTCInfo();
#endif
}

// callback function, fired when WiFiManager is in config mode
void configModeCallback(WiFiManager *myWiFiManager)
{
#if DEBUG_PRINT
   Serial.println("Entered Conf Mode");
   Serial.print("Config SSID: ");
   Serial.println(myWiFiManager->getConfigPortalSSID());
   Serial.print("Config IP Address: ");
   Serial.println(WiFi.softAPIP());
#endif

   if (useDisplay)
   {
      tft->fillScreen(ST7735_BLACK);
      tft->setTextColor(ST7735_WHITE);
      tft->setFont(&FreeSans9pt7b);
      tft->setTextSize(1);
      tft->setCursor(5, 17);
      tft->print("TeleAgriCulture");
      tft->setCursor(5, 38);
      tft->print("Board V2.1");

      tft->setTextColor(ST7735_RED);
      tft->setFont();
      tft->setTextSize(2);
      tft->setCursor(5, 50);
      tft->print("Config MODE");
      tft->setTextColor(ST7735_WHITE);
      tft->setTextSize(1);
      tft->setCursor(5, 73);
      tft->print("SSID: ");
      tft->print(myWiFiManager->getConfigPortalSSID());
      tft->setCursor(5, 85);
      tft->setTextColor(ST7735_ORANGE);
      tft->print("Kit ID: ");
      tft->print(boardID);
      tft->setTextColor(ST7735_WHITE);
      tft->setCursor(5, 95);
      tft->print("IP: ");
      tft->print(WiFi.softAPIP());
      tft->setCursor(5, 108);
      tft->print("MAC: ");
      tft->print(WiFi.macAddress());
      tft->setCursor(5, 117);
      tft->setTextColor(ST7735_BLUE);
      tft->print(version);
   }
}

void onMqttMessage(char *topic, byte *payload, unsigned int len)
{
   // handle commands if you subscribe later
   // future implement??
}
