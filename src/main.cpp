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
#include <dashboard_state.h>
#include <calibrate_functions.h>
#include <lora_functions.h>
#include <lora_power.h>
#include <link_health.h>
#include <esp_private/esp_clk.h>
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
int wifi_sendData(void);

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

static bool radioReady = false;
static bool sampleReady = false;
static RTC_DATA_ATTR LoraPower::LogSchedule logSchedule = {};
static uint32_t radioRetryAt = 0;
static RTC_DATA_ATTR LoraPower::LayoutRetry layoutRetry = {};
static uint64_t samplePeriodUs()
{
   return (uint64_t)max(1, (int)upload_interval) * uS_TO_MIN_FACTOR;
}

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

static void sampleForDashboard()
{
   sensorRead();
   dashboard.sample();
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
      enterDeepSleep((uint64_t)BROWNOUT_SLEEP_MIN * uS_TO_MIN_FACTOR);
   }

   // Check before switching on the shared sensor/radio rail or the display.
   if (useBattery && upload == "LORA" && !forceConfig)
   {
      float volts = 0;
      for (int i = 0; i < 8; ++i) volts += getBatteryVoltage() / 8;
      if (LoraPower::lowBattery(volts))
      {
         Serial.printf("LoRa battery %.2f V: sleep for 60 min\n", volts);
         enterDeepSleep(60 * LoraPower::minuteUs);
      }
   }
   digitalWrite(SW_3V3, HIGH);
   initDisplayIfNeeded();
   handleWakeupDisplay();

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
   // switch back to WiFi mode for this session. Radio faults use a timed retry.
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
   }

   connectIfWifi();
   if (upload == "LORA")
      setupLoRaIfNeeded();
   else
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
   // Service TX and both receive windows before any blocking display or HTTP work.
   if (radioReady && !configPortal_run && (LMIC.opmode & OP_TXRXPEND))
   {
      handleLoraLoop();
      vTaskDelay(1);
      return;
   }
   drd->loop(); // Process double reset detection

   static int appliedPwm = -1;
   const int pwm = useDisplay && (!useBattery || userWakeup || configPortal_run) ? backlight_pwm : 0;
   if (pwm != appliedPwm)
   {
      analogWrite(TFT_BL, pwm);
      appliedPwm = pwm;
   }

   updateTimeHandle(); // Update time and handle periodic tasks (display & upload)
   handleButtonPresses();

   if (no_upload && !configPortal_run)
   {
      sampleForDashboard(); // Read sensor data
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

   if (saveDataSDCard && !configPortal_run && tft && pwm && upload != "LORA")
      tft->drawRGBBitmap(145, 2, sdcard_icon, 14, 19);

   if (useSDCard && upload != "LORA" && !configPortal_run)
      handleSDLoop();

   if (upload == "LIVE")
   {
      if (live_mode == "MQTT" && !configPortal_run)
         handleMQTTLoop();

      if (live_mode == "OSC" && !configPortal_run)
         handleOSCLoop();
   }

   if (radioReady && !configPortal_run && (LMIC.opmode & OP_TXRXPEND))
   {
      vTaskDelay(1);
      return;
   }
   updateDisplay();

   if (webpage && !configPortal_run &&
       (!radioReady || !os_queryTimeCriticalJobs(ms2osticks(250))))
      server.handleClient(); // Handle incoming client requests

   // LMIC polls DIO pins. Never wait 50 ms through an RX window.
   const bool activeRadio = radioReady && !configPortal_run &&
       ((LMIC.opmode & (OP_JOINING | OP_TXDATA | OP_TXRXPEND)) ||
        layoutState != LayoutState::Idle || os_queryTimeCriticalJobs(ms2osticks(100)));
   vTaskDelay(activeRadio ? 1 : pdMS_TO_TICKS(50));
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

int wifi_sendData(void)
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
      return 0;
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
         return 0;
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
      return 0;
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
      return httpCode;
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
   return httpCode;
}

static RTC_DATA_ATTR uint8_t wifiFailures = 0;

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

   // Battery: after a timer wake nobody is there to use the portal. Try briefly,
   // then sleep. A button wake or a reset still opens it.
   const bool unattended = useBattery && !userWakeup && esp_reset_reason() == ESP_RST_DEEPSLEEP;
   if (unattended)
   {
      wifiManager.setEnableConfigPortal(false);
      wifiManager.setConnectRetries(3);
   }

   bool success = wifiManager.autoConnect(boardConfigSSID.c_str(), "enter123");

   if (!success)
   {
      Serial.println("Failed to connect");
      // Firmware on trial has to restart, the bootloader then brings the old one back.
      if (useBattery && !otaOnTrial())
      {
         // After the portal a 1 s sleep replaces the restart: new settings are
         // loaded and the next try is unattended.
         uint64_t wait = 1000000ULL;
         if (unattended)
         {
            wait = LoraPower::backoffMinutes(wifiFailures) * LoraPower::minuteUs;
            if (wifiFailures < 4) ++wifiFailures;
         }
         if (!configPortal_run) WiFi.mode(WIFI_OFF);
         for (;;)
         {
            enterDeepSleep(wait); // returns only while a long press portal is open
            delay(1000);          // the button task restarts the board afterwards
         }
      }
      while (configPortal_run) delay(1000);
      ESP.restart();
   }
   else
   {
      Serial.println("Connected");
      wifiFailures = 0;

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

// A local measurement is independent of gateway availability. Reuse it if
// this wake also joins, so a sensor or SD record is never duplicated.
static void sampleLoRa(bool required)
{
   const uint64_t now = esp_clk_rtc_time();
   const bool slot = logSchedule.due(now);
   if (slot) logSchedule.advance(now, samplePeriodUs());

   bool mounted = false;
   if (slot && saveDataSDCard)
   {
      mounted = SD.begin(SPI_CON_CS, *spi) && SD.cardType() != CARD_NONE;
      if (!mounted)
      {
         SD.end();
         dashboard.sd("Card unavailable");
         Serial.println("Card unavailable, continuing with LoRa");
      }
   }
   if (!required && !mounted) return;

   sampleForDashboard();
   sampleReady = true;
   if (!useBattery) displayRefresh = true;
   if (mounted)
   {
      SD_sendData();
      SD.end();
   }
}

static uint64_t sleepUntilLogOrRadio(uint64_t waitUs)
{
   if (!saveDataSDCard) return waitUs;
   // A log slot may have become due during the receive windows.
   const uint64_t sleepUs = logSchedule.sleepFor(esp_clk_rtc_time(), waitUs);
   return sleepUs ? sleepUs : 1000ULL;
}

#if defined(CFG_eu868)
static RTC_DATA_ATTR LoraPower::JoinResume joinResume = {};
#endif

static void waitForRadio(uint64_t waitUs)
{
   if (useBattery)
   {
      joinRetryAt = esp_clk_rtc_time() + waitUs;
      if (!userWakeup || gotoSleep)
         enterDeepSleep(sleepUntilLogOrRadio(waitUs));
   }
   radioRetryAt = millis() + (waitUs + 999) / 1000;
   radioReady = false;
   dashboard.log("WAIT", "Radio retry in %lu s", (unsigned long)(waitUs / 1000000ULL));
}

void setupLoRaIfNeeded()
{
   sendDataLoRa = true;
   if ((!useBattery && !sampleReady) ||
       (saveDataSDCard && logSchedule.due(esp_clk_rtc_time())))
      sampleLoRa(!useBattery);

   const uint64_t now = esp_clk_rtc_time();
   if (useBattery && joinRetryAt > now)
   {
      waitForRadio(joinRetryAt - now);
      return;
   }

   convertTo_LSB_EUI(OTAA_DEVEUI, dev_eui);
   convertTo_LSB_EUI(OTAA_APPEUI, app_eui);
   convertTo_MSB_APPKEY(OTAA_APPKEY, app_key);

   // os_init() asserts on a failed radio_init(). Use its recoverable variant.
   bool present = loRaModulePresent();
   if (!present)
   {
      delay(100);
      present = loRaModulePresent();
   }
   if (!present || !os_init_ex(&lmic_pins))
   {
      dashboard.radioMissing = true;
      dashboard.log("WARN", "Radio unavailable");
      Serial.println("SX127x unavailable, retry in 60 minutes");
      waitForRadio(60 * LoraPower::minuteUs);
      return;
   }
   dashboard.radioMissing = dashboard.stalled = false;
   radioReady = true;
   joinRetryAt = 0;
   LMIC_reset();
   // Legacy onEvent deliberately skips RXSTART. Keep its dynamic hook tiny.
   LMIC_registerEventCb([](void *, ev_t ev) {
      if (ev == EV_RXSTART && (LMIC.txrxFlags & (TXRX_DNW1 | TXRX_DNW2)))
         dashboard.rxWindow(LMIC.txrxFlags & TXRX_DNW2);
   }, nullptr);
   if (loraJoined && !freshBoot && RTC_LORAWAN_devaddr != 0)
   {
      loadLORA_State();
#if defined(CFG_eu868)
      if (RTC_LMIC.devaddr == RTC_LORAWAN_devaddr)
         loadLMICFromRTC();
#endif
      return;
   }

   freshBoot = false;
   loraJoined = false;
   loraJoinFailed = false;
   loraJoinAttempts = 0;
   displayRefresh = true;
   LMIC_setClockError(MAX_CLOCK_ERROR * 5 / 100);
   joinStarted = millis();
   if (!LMIC_startJoining())
   {
      loraJoinFailed = true;
      return;
   }
#if defined(CFG_eu868)
   // LMIC initializes channels synchronously. The RTC deadline has elapsed.
   if (useBattery) loraJoinAttempts = joinResume.restore(LMIC);
   else joinResume.attempts = 0;
#endif
}

void setupSDCardIfNeeded()
{
   if (!saveDataSDCard)
      return;

   digitalWrite(SW_3V3, HIGH);
   delay(200);

   if (!SD.begin(SPI_CON_CS, *spi))
   {
      dashboard.sd("Card unavailable");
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
   if (!webpage || forceConfig || configPortal_run)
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

   server.on("/", HTTP_GET, handleRoot);
   server.on("/api/status", HTTP_GET, []() {
      const uint32_t now = millis();
      const uint32_t period = samplePeriodUs() / 1000;
      const uint32_t elapsed = now - previousMillis_upload;
      uint32_t next = elapsed < period ? period - elapsed : 0;
      if (upload == "LORA" && (saveDataSDCard || !loraJoined)) {
         const uint64_t rtcNow = esp_clk_rtc_time();
         next = logSchedule.due(rtcNow) ? 0 : (logSchedule.next - rtcNow) / 1000;
      }
      handleDashboard(next, radioReady, int32_t(radioRetryAt - now), resetReasonStr(esp_reset_reason()));
   });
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

      if (saveDataSDCard && upload != "LORA")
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
         if (upload == "LORA" && userWakeup)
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
   if (!tft) return;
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
   // An offline logging wake must not bring the radio deadline forward.
   // Defer blocking reads until both receive windows have closed.
   if ((saveDataSDCard || (!useBattery && (!radioReady || !loraJoined))) &&
       (!radioReady || !(LMIC.opmode & OP_TXRXPEND)) &&
       logSchedule.due(esp_clk_rtc_time()))
      sampleLoRa(!useBattery);

   if (!radioReady)
   {
      if (useBattery && gotoSleep)
      {
         const uint64_t now = esp_clk_rtc_time();
         if (joinRetryAt > now)
            enterDeepSleep(sleepUntilLogOrRadio(joinRetryAt - now));
      }
      if (int32_t(millis() - radioRetryAt) >= 0)
         setupLoRaIfNeeded();
      return;
   }

#if defined(CFG_eu868)
   const uint8_t before = loraJoinAttempts;
   // At the last channel of DR0, let LMIC dispatch EV_JOIN_FAILED next.
   const bool lastChannel = LMIC.datarate == EU868_DR_SF12 && !LMIC.channelShuffleMap;
#endif
   os_runloop_once();
   // A missing DIO edge must not leave the radio and sensor rail powered.
   // Drop the session instead of reusing an uncertain frame counter.
   if (useBattery && loraJoined && (LMIC.opmode & OP_TXRXPEND) &&
       millis() - txStarted > 45000UL)
   {
      Serial.println("LoRa TX/RX timeout, discarding session");
      LMIC_shutdown();
      loraJoined = false;
      layoutState = LayoutState::Idle;
      waitForRadio(60 * LoraPower::minuteUs);
      return;
   }
#if defined(CFG_eu868)
   // Only abandon a session outside LMIC callbacks, after all RX/MAC jobs.
   if (loraJoined && linkHealth.rejoinDue() && LMIC_queryTxReady())
   {
      uint64_t wait = 1000000ULL;
      const ostime_t now = os_getTime();
      for (const auto &band : LMIC.bands) {
         const int32_t ticks = int32_t(uint32_t(band.avail) - uint32_t(now));
         if (ticks > 0) wait = max(wait, uint64_t(ticks) * US_PER_OSTICK);
      }
      ++linkHealth.rejoins;
      dashboard.log("LINK", "Three missed checks, restarting OTAA");
      LMIC_shutdown();
      RTC_LMIC.devaddr = 0;
      RTC_LORAWAN_devaddr = 0;
      loraJoined = false;
      layoutState = LayoutState::Idle;
      displayRefresh = true;
      waitForRadio(wait);
      return;
   }
#endif
   if (!loraJoined)
   {
#if defined(CFG_eu868)
      // EV_JOIN_TXCOMPLETE precedes nextJoinState. Only after the scheduler
      // returns are the next channel, rate and randomized TX deadline valid.
      const ostime_t now = os_getTime();
      const int32_t untilTx = int32_t(uint32_t(LMIC.txend) - uint32_t(now));
      if (useBattery && before != loraJoinAttempts && !lastChannel &&
          !loraJoinFailed && untilTx > 0)
      {
         joinResume.save(LMIC, loraJoinAttempts);
         const uint64_t delayUs = uint64_t(untilTx) * US_PER_OSTICK;
         Serial.printf("Next OTAA: SF%u channel %u in %llu s\n",
                       12 - LMIC.datarate, LMIC.txChnl, delayUs / 1000000ULL);
         LMIC_shutdown();
         waitForRadio(delayUs);
         return;
      }
      // Idle duty-cycle waits can be long. Time only an active TX/RX.
      const bool stalled = (LMIC.opmode & OP_TXRXPEND) && millis() - txStarted >= 45000UL;
#else
      const bool stalled = millis() - joinStarted >= 12UL * 60000UL;
#endif
      if (scheduledJoin(useBattery) && (loraJoinFailed || stalled))
      {
         LMIC_shutdown();
         uint64_t wait = LoraPower::backoffMinutes(joinFailures) * LoraPower::minuteUs;
#if defined(CFG_eu868)
         // A fresh LMIC_reset() loses band deadlines. Respect them across sleep,
         // even when an early SD or button wake occurs.
         for (const auto &band : LMIC.bands)
         {
            const int32_t ticks = int32_t(uint32_t(band.avail) - uint32_t(now));
            if (ticks > 0)
               wait = max(wait, uint64_t(ticks) * US_PER_OSTICK);
         }
#endif
         dashboard.stalled = stalled;
         if (stalled) Serial.println("Join stalled, restarting after pause");
         displayRefresh = true;
         if (joinFailures < 4) ++joinFailures;
         Serial.printf("No JoinAccept, retry in %llu seconds\n", wait / 1000000ULL);
         waitForRadio(wait);
      }
      return;
   }

   if (sendDataLoRa && layoutState == LayoutState::Idle && LMIC_queryTxReady())
   {
      if (!sampleReady) sampleLoRa(true);
      sampleReady = false;
      sendDataLoRa = false;
      if (!userWakeup) gotoSleep = false;

      if (lora_sendData())
      {
         loraLayoutLength = loraLayoutIfDue(loraLayoutBytes, sizeof(loraLayoutBytes), loraLayoutHash);
         if (loraLayoutLength && (!useBattery || layoutRetry.due(loraLayoutHash, esp_clk_rtc_time())))
            layoutState = LayoutState::AfterReadings;
      }
      else if (!userWakeup)
         gotoSleep = true;
   }

   // One optional uplink per cycle. Never cancel readings or active RX/TX.
   constexpr uint32_t layoutWaitMs = 15000;
   // LMIC can already know that the channel will be busy past our deadline.
   const bool tooLate = useBattery && layoutState == LayoutState::Queued &&
       int32_t(uint32_t(LMIC.txend) - uint32_t(os_getTime())) > ms2osticks(layoutWaitMs);
   if (tooLate || ((layoutState == LayoutState::Ready || layoutState == LayoutState::Queued) &&
                   millis() - layoutReadyAt >= layoutWaitMs))
   {
      if (useBattery && layoutState == LayoutState::Ready)
         layoutRetry.defer(loraLayoutHash, esp_clk_rtc_time());
      if (layoutState == LayoutState::Queued)
      {
         LMIC_clrTxData();
         // The cancelled job cached a txend relative to this boot. Force
         // channel selection using the restored band deadlines on next TX.
         LMIC.opmode |= OP_NEXTCHNL;
      }
      Serial.println("Layout deferred to a later cycle");
      layoutState = LayoutState::Idle;
      if (!userWakeup) gotoSleep = true;
   }
   else if (layoutState == LayoutState::Ready && loraJoined && LMIC_queryTxReady())
   {
      // Arm the retry delay before submitting, covering synchronous errors,
      // cancellation and TXRX_LENERR. A completed layout clears it.
      if (useBattery) layoutRetry.defer(loraLayoutHash, esp_clk_rtc_time());
      if (!lora_sendLayout(loraLayoutBytes, loraLayoutLength))
      {
         layoutState = LayoutState::Idle;
         if (!userWakeup) gotoSleep = true;
      }
   }
   else if (layoutState == LayoutState::Done)
   {
      layoutRetry = {};
      markLayoutSent(loraLayoutHash);
      layoutState = LayoutState::Idle;
   }

   // Never snapshot the LMIC scheduler while a transaction is queued.
   if ((useBattery || !useDisplay) && gotoSleep && !sendDataLoRa &&
       layoutState == LayoutState::Idle && LMIC_queryTxReady() &&
       !os_queryTimeCriticalJobs(ms2osticks(100)))
   {
      saveLORA_State();
      saveLMICToRTC();
      enterDeepSleep(sleepUntilLogOrRadio(samplePeriodUs()));
   }
}

void enterDeepSleep(uint64_t sleep_us)
{
   if (configPortal_run) return; // long press during this loop pass: keep the portal alive
   if (drd->waitingForDRD()) drd->stop();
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

// Wake 15 s before the full hour. If that moment has passed, use the next hour.
static uint64_t sleepToNextHourUs()
{
   int seconds = seconds_to_next_hour() - 15;
   if (seconds <= 0) seconds += 3600;
   return (uint64_t)seconds * uS_TO_S_FACTOR;
}

void handleWiFiLoop()
{
   if (sendDataWifi)
   {
      sampleForDashboard(); // Read sensor data
      delay(1000);
      const int code = wifi_sendData();
      dashboard.post(code);
      if (code >= 200 && code < 300) // errors are 0, negative or an HTTP status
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
      if (!configPortal_run && ((useBattery && gotoSleep) || (!useDisplay)))
      {
         // Stop WiFi before sleep
         wifiManager.disconnect();
         WiFi.mode(WIFI_OFF);

         esp_sleep_enable_ext1_wakeup(BUTTON_PIN_BITMASK, ESP_EXT1_WAKEUP_ALL_LOW);
         if (upload_interval == 60)
         {
            esp_sleep_enable_timer_wakeup(sleepToNextHourUs());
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
      dashboard.sd("Card unavailable");
      Serial.println("Card Mount Failed");
      return;
   }

   sampleForDashboard();
   delay(1000);
   SD_sendData(); // Send data to SD Card

   useSDCard = false;

   setUploadTime();

   if ((!useBattery || !gotoSleep) && useDisplay)
   {
      renderPage(currentPage); // Render the current page on the display
   }

   if (!configPortal_run && ((useBattery && gotoSleep) || (!useDisplay)))
   {
      // Stop WiFi before sleep
      wifiManager.disconnect();
      WiFi.mode(WIFI_OFF);

      esp_sleep_enable_ext1_wakeup(BUTTON_PIN_BITMASK, ESP_EXT1_WAKEUP_ALL_LOW);
      if (upload_interval == 60)
      {
         esp_sleep_enable_timer_wakeup(sleepToNextHourUs());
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
      sampleForDashboard();
      publishLiveTopics();
      sendDataMQTT = false;
   }
}

void handleOSCLoop()
{
   oscLoop();

   if (sendDataOSC)
   {
      sampleForDashboard();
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
