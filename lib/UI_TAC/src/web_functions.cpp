#include <web_functions.h>
#include <dashboard_state.h>
#include <lora_functions.h>
#include <link_health.h>
#include <esp_private/esp_clk.h>
#include <ArduinoJson.h>

DashboardState dashboard;
extern const char dashboardHtml[] asm("_binary_data_dashboard_html_start");

void handleRoot()
{
   server.sendHeader("Cache-Control", "no-cache");
   server.send_P(200, "text/html; charset=utf-8", dashboardHtml);
}

// Read the cached state only. The WebServer and LMIC scheduler share the loop.
void handleDashboard(uint32_t nextMs, bool ready, int32_t retryMs, const char *reset)
{
   const auto &d = dashboard;
   const uint32_t now = millis();
   DynamicJsonDocument doc(16384);
   doc["id"] = boardID;
   doc["version"] = TAC_VERSION;
   doc["region"] = lora_fqz;
   doc["uptime"] = now;
   doc["mode"] = upload;
   doc["battery"] = useBattery;
   doc["interval"] = upload_interval;
   doc["next"] = nextMs;
   doc["samples"] = d.samples;
   if (d.samples) doc["age"] = now - d.sampledAt;
   doc["heap"] = ESP.getFreeHeap();
   doc["minHeap"] = ESP.getMinFreeHeap();
   doc["reset"] = reset;
   doc["rtc"] = rtcEnabled;
   auto sd = doc.createNestedObject("sd");
   sd["status"] = saveDataSDCard ? d.card : "Disabled";
   sd["writes"] = d.writes;
   sd["errors"] = d.writeErrors;
   if (d.cardBytes) sd["gb"] = d.cardBytes / 1e9;
   if (d.totalBytes && d.usedBytes && d.totalBytes >= d.usedBytes && !strcmp(d.card, "Recording")) {
      sd["free"] = (d.totalBytes - d.usedBytes) / 1e9;
      sd["usedPercent"] = 100.0 * d.usedBytes / d.totalBytes;
   }
   if (d.writes) sd["age"] = now - d.writtenAt;
   if (upload == "LORA")
   {
      auto r = doc.createNestedObject("radio");
      r["status"] = d.radioMissing ? "Radio unavailable" : d.stalled ? "Timeout" :
         loraJoined ? "Joined" : loraJoinFailed ? "Join failed" : ready ? "Joining" : "Waiting";
      r["attempts"] = loraJoinAttempts;
      r["round"] = joinFailures;
#if defined(CFG_eu868)
      const uint64_t rtc = esp_clk_rtc_time();
      r["rejoins"] = linkHealth.rejoins;
#if defined(TAC_TEST_EU_JOIN_16DBM)
      r["joinTest"] = 16;
#endif
      r["misses"] = linkHealth.misses;
      r["adr"] = bool(LMIC.adrEnabled);
      if (loraJoined) {
         r["sessionAge"] = (rtc - linkHealth.joinedAt) / 1000000ULL;
         r["contactAge"] = (rtc - linkHealth.contactAt) / 1000000ULL;
         if (linkHealth.ackAt) r["ackAge"] = (rtc - linkHealth.ackAt) / 1000000ULL;
      }
#endif
      if (!ready) r["retry"] = retryMs > 0 ? retryMs : 0;
      else if (!loraJoined && (LMIC.opmode & OP_JOINING)) {
         int32_t ticks = int32_t(uint32_t(LMIC.txend) - uint32_t(os_getTime()));
         if (ticks > 0) r["retry"] = uint64_t(ticks) * US_PER_OSTICK / 1000;
      }
      if (d.freq) {
         r["frequency"] = d.freq;
         r["dr"] = d.dr;
#if defined(CFG_eu868)
         if (d.dr <= 5) r["sf"] = 12 - d.dr;
#endif
         r["power"] = d.power;
      }
      r["sent"] = d.sent;
      r["layout"] = d.layout;
      if (d.sent) {
         r["ack"] = d.ack;
         r["frame"] = d.frame;
         r["age"] = now - d.sentAt;
      }
      r["downlinks"] = d.downlinks;
      if (d.downlinks) {
         r["rssi"] = d.rssi;
         r["snr"] = d.snr;
      }
   }
   if (upload == "WIFI")
   {
      auto w = doc.createNestedObject("wifi");
      w["connected"] = WiFi.status() == WL_CONNECTED;
      if (WiFi.status() == WL_CONNECTED) {
         w["ssid"] = WiFi.SSID();
         w["ip"] = WiFi.localIP().toString();
         w["rssi"] = WiFi.RSSI();
      }
      w["ok"] = d.successes;
      w["failed"] = d.failures;
      if (d.successes + d.failures) w["code"] = d.http;
      if (d.successes) w["age"] = now - d.postedAt;
   }
   auto values = doc.createNestedArray("values");
   for (const Sensor &sensor : sensorVector)
      for (int i = 0; i < sensor.returnCount && i < MEASURMENT_NUM; ++i) {
         const auto &m = sensor.measurements[i];
         if (!m.data_name.length()) continue;
         auto row = values.createNestedArray();
         row.add(m.data_name);
         row.add(m.unit);
         if (isfinite(m.value)) row.add(m.value);
         else row.add(nullptr);
      }

   auto ports = doc.createNestedObject("ports");
   auto port = [&](String label, int index) {
      ports[label] = index >= 0 && index < SENSORS_NUM ? allSensors[index].sensor_name : String("—");
   };
   for (int i = 0; i < I2C_NUM; ++i) port("I2C " + String(i+1), I2C_con_table[i].sensorIndex);
   for (int i = 0; i < ADC_NUM; ++i) port("ADC " + String(i+1), ADC_con_table[i]);
   for (int i = 0; i < ONEWIRE_NUM; ++i) port("1-Wire " + String(i+1), OneWire_con_table[i]);
   for (int i = 0; i < EXTRA_NUM; ++i) port("Extra " + String(i+1), EXTRA_con_table[i]);
   port("I2C 5V", I2C_5V_con_table[0].sensorIndex);
   auto events = doc.createNestedArray("events");
   for (unsigned i = 0; i < d.count && i < d.capacity; ++i) {
      const auto &e = d.events[(d.count - i - 1) % d.capacity];
      auto row = events.createNestedArray();
      row.add(e.at);
      row.add(e.type);
      row.add(e.message);
   }
   doc["count"] = d.count;
   server.sendHeader("Cache-Control", "no-store");
   String body;
   if (doc.overflowed() || !body.reserve(measureJson(doc) + 1)) {
      server.send(503, "application/json", "{}");
      return;
   }
   serializeJson(doc, body);
   server.send(200, "application/json", body);
}

void handleNotFound()
{
   String message = "File Not Found\n\n";
   message += "URI: ";
   message += server.uri();
   message += "\nMethod: ";
   message += (server.method() == HTTP_GET) ? "GET" : "POST";
   message += "\nArguments: ";
   message += server.args();
   message += "\n";

   for (uint8_t i = 0; i < server.args(); i++)
   {
      message += " " + server.argName(i) + ": " + server.arg(i) + "\n";
   }

   server.send(404, "text/plain", message);
}

void drawGraph()
{
   String out = "";
   char temp[100];
   out += "<svg xmlns=\"http://www.w3.org/2000/svg\" version=\"1.1\" width=\"400\" height=\"150\">\n";
   out += "<rect width=\"400\" height=\"150\" fill=\"rgb(250, 230, 210)\" stroke-width=\"1\" stroke=\"rgb(0, 0, 0)\" />\n";
   out += "<g stroke=\"black\">\n";
   int y = rand() % 130;
   for (int x = 10; x < 390; x += 10)
   {
      int y2 = rand() % 130;
      sprintf(temp, "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke-width=\"1\" />\n", x, 140 - y, x + 10, 140 - y2);
      out += temp;
      y = y2;
   }
   out += "</g>\n</svg>\n";

   server.send(200, "image/svg+xml", out);
}
