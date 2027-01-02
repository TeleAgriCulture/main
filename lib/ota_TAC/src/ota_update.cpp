#include <ota_update.h>
#include <ota_offer.h>

#include <init_Board.h>
#include <file_functions.h>
#include <board_credentials.h>

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

#define LOG_TAG "OTA"
#include <debug_functions.h>

// Fixed on purpose: the site can only name a file of an official release.
#define OTA_BASE_URL "https://github.com/TeleAgriCulture/main/releases/download/v"
#define OTA_MIN_BATTERY 3.5f     // V, "battery low" on the kits site
#define OTA_STALL_MS 15000       // no data for this long: give up
#define OTA_TRIAL_MS 600000      // 10 min to upload once, or the old firmware comes back

static Preferences otaPrefs; // "version": attempted version, "reason": how it ended
static String offerText;
static String failedResult;
static volatile bool onTrial = false;

extern volatile bool configPortal_run;

// Arduino marks new firmware as good at startup, we decide in otaBoot()
extern "C" bool verifyRollbackLater()
{
   return true;
}

static void setAttempt(const char *version, const char *reason)
{
   otaPrefs.putString("version", version);
   otaPrefs.putString("reason", reason);
}

static void failAttempt(const char *version, const char *reason)
{
   Serial.printf("Update to %s failed: %s\n", version, reason);
   setAttempt(version, reason);
   failedResult = String(version) + " " + reason;
}

// Own task, so it also ends the trial of firmware that hangs
static void trialTask(void *)
{
   do
      vTaskDelay(pdMS_TO_TICKS(OTA_TRIAL_MS));
   while (onTrial && configPortal_run);

   if (onTrial)
   {
      Serial.printf("Firmware %s didn't upload, going back to the old one\n", TAC_VERSION);
      otaPrefs.putString("reason", "no_upload");
      esp_ota_mark_app_invalid_rollback_and_reboot();

      // Only reached when there is no old firmware to go back to
      onTrial = false;
      esp_ota_mark_app_valid_cancel_rollback();
      otaPrefs.clear();
   }
   vTaskDelete(NULL);
}

void otaBoot()
{
   otaPrefs.begin("ota", false);
   const String version = otaPrefs.getString("version", "");

   esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
   esp_ota_get_state_partition(esp_ota_get_running_partition(), &state);

   if (version == TAC_VERSION && state == ESP_OTA_IMG_PENDING_VERIFY)
   {
      onTrial = true;
      drd->stop(); // otherwise a crash would open the config portal of the old firmware
      xTaskCreate(trialTask, "OTATrial", 4096, NULL, 2, NULL);
      Serial.printf("Firmware %s on trial until its first upload\n", TAC_VERSION);
      return;
   }

   // Flashed by USB or the config portal, or back on the old firmware
   esp_ota_mark_app_valid_cancel_rollback();

   if (version == TAC_VERSION)
      otaPrefs.clear();
   else if (version.length())
      failedResult = version + " " + otaPrefs.getString("reason", "interrupted");
}

void otaSetOffer(const String &offer)
{
   if (!onTrial && failedResult.isEmpty())
      offerText = offer;
}

String otaResult()
{
   return failedResult;
}

bool otaOnTrial()
{
   return onTrial;
}

void otaUploaded()
{
   if (onTrial)
   {
      onTrial = false;
      esp_ota_mark_app_valid_cancel_rollback();
      otaPrefs.clear();
      Serial.printf("Firmware %s confirmed\n", TAC_VERSION);
   }
   else if (failedResult.length()) // reported with this upload
   {
      failedResult = "";
      otaPrefs.clear();
   }
}

// The release has no credentials: the new firmware finds them only in this file
static bool configHasIdentity()
{
   File file = SPIFFS.open("/board_config.json", "r");
   if (!file)
      return false;

   DynamicJsonDocument doc(3072);
   const DeserializationError err = deserializeJson(doc, file);
   file.close();

   return !err && doc["BoardID"].as<int>() == boardID && doc["API_KEY"].as<String>() == API_KEY;
}

// Returns nullptr when the new firmware is installed, otherwise the reason
static const char *install(const OtaOffer &offer)
{
   WiFiClientSecure client;
   client.setCACertBundle(rootca_bundle_crt_start);

   HTTPClient https;
   https.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
   https.setTimeout(OTA_STALL_MS);

   const String url = String(OTA_BASE_URL) + offer.version + "/" + offer.file;
   Serial.printf("Downloading %s\n", url.c_str());

   if (!https.begin(client, url))
      return "download";

   const int httpCode = https.GET();
   const int size = https.getSize();
   if (httpCode != HTTP_CODE_OK || size <= 0)
   {
      LOGE("HTTP %d, size %d", httpCode, size);
      https.end();
      return "download";
   }

   if (!Update.begin(size))
   {
      LOGE("%s", Update.errorString());
      https.end();
      return "install";
   }

   mbedtls_sha256_context sha;
   mbedtls_sha256_init(&sha);
   mbedtls_sha256_starts_ret(&sha, 0);

   static uint8_t buffer[4096];
   WiFiClient *stream = https.getStreamPtr();
   const char *error = nullptr;
   int received = 0;
   unsigned long lastData = millis();

   while (received < size && !error)
   {
      const int available = stream->available();
      if (available > 0)
      {
         const int wanted = min(min(available, (int)sizeof(buffer)), size - received);
         const int n = stream->read(buffer, wanted);
         if (n > 0)
         {
            mbedtls_sha256_update_ret(&sha, buffer, n);
            if (Update.write(buffer, n) != (size_t)n)
               error = "install";
            received += n;
            lastData = millis();
            continue;
         }
      }
      if (!stream->connected() || millis() - lastData > OTA_STALL_MS)
         error = "download";
      delay(10);
   }

   uint8_t digest[32];
   mbedtls_sha256_finish_ret(&sha, digest);
   mbedtls_sha256_free(&sha);
   https.end();

   if (!error)
   {
      char hex[65];
      for (int i = 0; i < 32; i++)
         snprintf(hex + i * 2, 3, "%02x", digest[i]);
      if (strcmp(hex, offer.sha256) != 0)
         error = "checksum";
   }

   if (error)
   {
      LOGE("%d of %d bytes, %s", received, size, Update.errorString());
      Update.abort(); // the running firmware stays the boot partition
      return error;
   }

   return Update.end() ? nullptr : "install";
}

void otaUpdateIfOffered()
{
   if (offerText.isEmpty())
      return;

   OtaOffer offer;
   const bool valid = otaParseOffer(offerText.c_str(), TAC_VERSION, offer);
   offerText = "";
   if (!valid)
   {
      LOGW("update offer ignored");
      return;
   }

   if (useBattery && getBatteryVoltage() < OTA_MIN_BATTERY)
   {
      failAttempt(offer.version, "battery");
      return;
   }

   if (!configHasIdentity())
   {
      save_Config();
      if (!configHasIdentity())
      {
         failAttempt(offer.version, "config");
         return;
      }
   }

   if (useDisplay && tft)
   {
      tft->fillScreen(ST7735_BLACK);
      tft->setTextColor(ST7735_ORANGE);
      tft->setFont();
      tft->setTextSize(2);
      tft->setCursor(5, 50);
      tft->print("Update ");
      tft->print(offer.version);
   }

   // Survives a power cut: the next boot reports it instead of trying again
   setAttempt(offer.version, "interrupted");
   drd->stop(); // otherwise the restart would look like a double reset

   const char *error = install(offer);
   if (error)
   {
      failAttempt(offer.version, error);
      return;
   }

   setAttempt(offer.version, "rolled_back"); // reported if the old firmware boots again
   if (configPortal_run)
      return; // opened during the download, it restarts the board when it closes

   Serial.printf("Firmware %s installed, restarting\n", offer.version);
   delay(500);
   ESP.restart();
}
