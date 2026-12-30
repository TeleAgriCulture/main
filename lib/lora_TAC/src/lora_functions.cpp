#include <dashboard_state.h>
#include <Arduino.h>
#include <lora_functions.h>
#include "lora_power.h"
#include "link_health.h"
#include <esp_private/esp_clk.h>

#include <SPI.h>
#include <driver/rtc_io.h>
#include <lmic.h>
#include <hal/hal.h>
#include <LoraMessage.h>

#ifdef TAC_TEST_EU_JOIN_16DBM
RTC_DATA_ATTR LinkHealth linkHealth = {};
static bool probeInFlight = false;
static uint32_t downBeforeTx = 0;

static void finishLinkCheck()
{
   const bool probe = probeInFlight;
   probeInFlight = false;
   if (LMIC.txrxFlags & TXRX_LENERR) return;

   // LMIC can clear the window flags if a valid downlink lacks the requested ACK.
   const bool down = (LMIC.txrxFlags & (TXRX_DNW1 | TXRX_DNW2)) ||
                     LMIC.seqnoDn != downBeforeTx;
   const bool ack = LMIC.txrxFlags & TXRX_ACK;
   linkHealth.complete(esp_clk_rtc_time(), probe, down, ack);
   if (down || ack)
      dashboard.log("LINK", ack ? "ACK received" : "Network contact");
   else if (probe)
      dashboard.log("WARN", "Network check missed %u/3", linkHealth.misses);

   // LMIC checks this counter just after EV_TXCOMPLETE. Retain its rate
   // fallback but let the daily policy decide when to discard the session.
   if (LMIC.adrAckReq > LINK_CHECK_UNJOIN) LMIC.adrAckReq = LINK_CHECK_UNJOIN;
}
#endif

RTC_DATA_ATTR uint8_t joinFailures = 0;
RTC_DATA_ATTR uint64_t joinRetryAt = 0;
static RTC_DATA_ATTR uint64_t savedRtcUs = 0;
static RTC_DATA_ATTR ostime_t savedTicks = 0;
uint32_t joinStarted = 0, txStarted = 0;
bool loraJoinFailed = false;
uint8_t loraJoinAttempts = 0; // join requests without JoinAccept in this round

// Probe the LoRa SPI bus for an SX127x radio before LMIC is initialized.
// The LoRa module sits on the default ESP32-S3 FSPI pins (the same bus LMIC
// later uses via SPI.begin()). We pulse the reset line and read RegVersion
// (0x42); SX1276/77/78/79 answer with 0x12, an empty socket reads 0x00/0xFF.
bool loRaModulePresent(void)
{
   // The LoRa module shares the switched 3V3 rail -> make sure it is powered
   digitalWrite(SW_3V3, HIGH);
   delay(100);

   // Reset pulse (SX127x: RST low > 100us, then high, settle ~5ms)
   pinMode(LORA_RST, OUTPUT);
   digitalWrite(LORA_RST, LOW);
   delay(2);
   digitalWrite(LORA_RST, HIGH);
   delay(10);

   pinMode(LORA_CS, OUTPUT);
   digitalWrite(LORA_CS, HIGH);

   SPI.begin(LORA_SCLK, LORA_MISO, LORA_MOSI, LORA_CS);

   SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
   digitalWrite(LORA_CS, LOW);
   SPI.transfer(0x42 & 0x7F); // RegVersion, read access (MSB = 0)
   uint8_t version = SPI.transfer(0x00);
   digitalWrite(LORA_CS, HIGH);
   SPI.endTransaction();

   SPI.end(); // release the bus so LMIC's hal_spi_init() can re-claim it

   Serial.printf("LoRa module probe: RegVersion = 0x%02X\n", version);

   return (version == 0x12);
}

// Lora functions
void os_getArtEui(u1_t *buf)
{
   std::copy(app_eui, app_eui + 8, buf);
}
void os_getDevEui(u1_t *buf)
{
   std::copy(dev_eui, dev_eui + 8, buf);
}
void os_getDevKey(u1_t *buf)
{
   std::copy(app_key, app_key + 16, buf);
}

bool lora_sendData(void)
{
   Serial.print("\nDEVEUI[8]={ ");
   for (int i = 0; i < 8; i++)
   {
      Serial.print("0x");
      Serial.print(dev_eui[i], HEX);
      if (i < 7)
      {
         Serial.print(", ");
      }
   }
   Serial.println(" };");

   Serial.print("APPEUI[8]={ ");
   for (int i = 0; i < 8; i++)
   {
      Serial.print("0x");
      Serial.print(app_eui[i], HEX);
      if (i < 7)
      {
         Serial.print(", ");
      }
   }
   Serial.println(" };");

   Serial.print("APPKEY[16]={ ");
   for (int i = 0; i < 16; i++)
   {
      Serial.print("0x");
      Serial.print(app_key[i], HEX);
      if (i < 15)
      {
         Serial.print(", ");
      }
   }
   Serial.println(" };\n");

   // https://github.com/thesolarnomad/lora-serialization
   // Decoder: TTN_JS/ttn_encoder.js. Repeated kinds set 0x80 on the type byte
   // and send their index next (temp1 = 1).

   LoraMessage message;

   for (int i = 0; i < sensorVector.size(); ++i)
   {
      const Sensor &sensor = sensorVector[i];

      for (int j = 0; j < sensor.returnCount && j < MEASURMENT_NUM; j++)
      {
         const Measurement &measurement = sensor.measurements[j];
         const LoraEncoding encoding = loraEncodingFor(measurement.valueOrder);

         if (isnan(measurement.value) || encoding == LORA_NONE)
            continue;

         const uint8_t type = static_cast<uint8_t>(measurement.valueOrder);
         const bool withIndex = measurement.repeated;

         message.addUint8(withIndex ? (type | LORA_INDEX_FLAG) : type);
         if (withIndex)
            message.addUint8(measurement.index);

         const double value = measurement.value;
         switch (encoding)
         {
         case LORA_TEMPERATURE:
            message.addTemperature(static_cast<float>(round(value * 100) / 100.0));
            break;
         case LORA_HUMIDITY:
            message.addHumidity(static_cast<float>(round(value * 100) / 100.0));
            break;
         case LORA_UINT16:
            message.addUint16(static_cast<uint16_t>(round(value)));
            break;
         case LORA_RAWFLOAT:
            message.addRawFloat(static_cast<float>(round(value * 100) / 100.0));
            break;
         default:
            break;
         }

         Serial.printf("%s: #%u%s Value: %.2f\n", measurement.data_name.c_str(),
                       (unsigned)type, withIndex ? " (indexed)" : "", value);
      }
   }

   if (message.getLength() > 2)
   {
      Serial.println("\nSend Lora Data: ");
      return do_send(message);
   }
   return false;
}

LoraEncoding loraEncodingFor(ValueOrder valueOrder)
{
   switch (valueOrder)
   {
   case VOLT:
   case TEMP:
   case DISTANCE:
   case MGL:
   case MSCM:
   case PH:
   case DBA:
   case UV_I:
   case ANGLE:
   case FLAME_V:
      return LORA_TEMPERATURE;
   case HUMIDITY:
      return LORA_HUMIDITY;
   case TDSv:
   case MOIS:
   case LUX:
   case AMBIENT:
   case H2v:
   case COv:
   case CO2v:
   case NO2v:
   case NH3v:
   case C4H10v:
   case C3H8v:
   case CH4v:
   case C2H5OHv:
   case ALTITUDE:
   case RGB:
   case RED_v:
   case GREEN_v:
   case BLUE_v:
   case CLEAR_v:
   case DIRECTION:
   case BPM:
      return LORA_UINT16;
   case PRESSURE:
   case MV:
   case DEPTH:
   case KOHM:
   case SPEED:
   case ACC_X:
   case ACC_Y:
   case ACC_Z:
      return LORA_RAWFLOAT;
   default:
      // unknown to the decoder: a type byte without a value breaks the rest
      return LORA_NONE;
   }
}

LayoutState layoutState = LayoutState::Idle;
uint32_t layoutReadyAt = 0;

bool lora_sendLayout(const uint8_t *bytes, uint8_t length)
{
   // fport 2: the site reads it as a layout (first byte 0x4D), never as readings.
   // LMIC refuses it while another uplink is queued or in progress.
   // LMIC may emit EV_TXSTART synchronously.
   layoutState = LayoutState::Queued;
   const lmic_tx_error_t result = LMIC_setTxData2(2, (xref2u1_t)bytes, length, 0);
   if (result != LMIC_ERROR_SUCCESS)
   {
      Serial.printf("Layout not queued (LMIC error %d), deferred to next cycle\n", (int)result);
      return false;
   }


   Serial.printf("Layout queued on fport 2 (%u bytes)\n", (unsigned)length);
   return true;
}

void convertTo_LSB_EUI(String input, uint8_t *output)
{
   // Check if input matches pattern
   if (input.length() != 16)
   {
      Serial.println("Input must be 16 characters long.");
      return;
   }
   for (int i = 0; i < 16; i++)
   {
      if (!isxdigit(input.charAt(i)))
      {
         Serial.println("Input must be in hexadecimal format.");
         return;
      }
   }

   // Convert string to byte array
   for (int i = 0; i < 8; i++)
   {
      String byteStr = input.substring(i * 2, i * 2 + 2);
      output[7 - i] = strtol(byteStr.c_str(), NULL, 16);
   }
}

void convertTo_MSB_APPKEY(String input, uint8_t *output)
{
   // Check if input matches pattern
   if (input.length() != 32)
   {
      Serial.println("Input must be 16 characters long.");
      return;
   }
   for (int i = 0; i < 32; i++)
   {
      if (!isxdigit(input.charAt(i)))
      {
         Serial.println("Input must be in hexadecimal format.");
         return;
      }
   }

   // Convert string to byte array
   for (int i = 0; i < 16; i++)
   {
      String byteStr = input.substring(i * 2, i * 2 + 2);
      output[i] = strtol(byteStr.c_str(), NULL, 16);
   }
}

void onEvent(ev_t ev)
{
   Serial.print(os_getTime());
   Serial.print(": ");
   switch (ev)
   {
   case EV_SCAN_TIMEOUT:
      Serial.println(F("EV_SCAN_TIMEOUT"));
      break;
   case EV_BEACON_FOUND:
      Serial.println(F("EV_BEACON_FOUND"));
      break;
   case EV_BEACON_MISSED:
      Serial.println(F("EV_BEACON_MISSED"));
      break;
   case EV_BEACON_TRACKED:
      Serial.println(F("EV_BEACON_TRACKED"));
      break;
   case EV_JOINING:
      dashboard.log("INFO", "OTAA join started");
      // Also handle a fresh join initiated by LMIC itself (session loss).
      loraJoined = false;
      joinStarted = millis();
      Serial.println(F("EV_JOINING"));
      break;
   case EV_JOINED:
      dashboard.log("INFO", "OTAA joined");
   {
      Serial.println(F("EV_JOINED"));

      u4_t netid = 0;
      devaddr_t devaddr = 0;
      u1_t nwkKey[16];
      u1_t artKey[16];
      LMIC_getSessionKeys(&netid, &devaddr, nwkKey, artKey);
      Serial.print("netid: ");
      Serial.println(netid, DEC);
      Serial.print("devaddr: ");
      Serial.println(devaddr, HEX);
      Serial.print("artKey: ");
      for (size_t i = 0; i < sizeof(artKey); ++i)
      {
         Serial.print(artKey[i], HEX);
      }
      Serial.println("");
      Serial.print("nwkKey: ");
      for (size_t i = 0; i < sizeof(nwkKey); ++i)
      {
         Serial.print(nwkKey[i], HEX);
      }
      Serial.println("\n");

      loraJoined = true;
      joinFailures = 0;
      joinRetryAt = 0;
      loraJoinFailed = false;
      loraJoinAttempts = 0;
      displayRefresh = true;

#ifdef TAC_TEST_EU_JOIN_16DBM
      probeInFlight = false;
      linkHealth.joined(esp_clk_rtc_time());
      LMIC_setAdrMode(1);
      LMIC_setLinkCheckMode(1);
      saveLORA_State();
#else
      saveLORA_State();

      // Disable link check validation (automatically enabled
      // during join, but because slow data rates change max TX
      // size, we don't use it in this example.
      if (lora_ADR)
      {
         Serial.println("\nuse ADR for LORA (for mobile Nodes)");
         LMIC_setLinkCheckMode(0);
      }
      else
      {
         Serial.println("\nuse ADR for LORA (for mobile Nodes)");
      }
#endif
   }
   break;
   /*
       || This event is defined but not used in the code. No
       || point in wasting codespace on it.
       ||
       || case EV_RFU1:
       ||     Serial.println(F("EV_RFU1"));
       ||     break;
       */
   case EV_JOIN_FAILED:
      dashboard.log("WARN", "Join round failed");
      Serial.println(F("EV_JOIN_FAILED"));
      loraJoinFailed = true;
      // Scheduled retries are handled in the main loop, without a reboot.
      if (!scheduledJoin(useBattery))
         ESP.restart();
      break;
   case EV_REJOIN_FAILED:
      Serial.println(F("EV_REJOIN_FAILED"));
      break;
   case EV_TXCOMPLETE:
#ifdef TAC_TEST_EU_JOIN_16DBM
      finishLinkCheck();
#endif
      Serial.println(F("EV_TXCOMPLETE (includes waiting for RX windows)"));
      if (LMIC.txrxFlags & TXRX_ACK)
      {
         Serial.println(F("Received ack"));
      }
      if (LMIC.dataLen)
      {
         Serial.print(F("Received "));
         Serial.print(LMIC.dataLen);
         Serial.println(F(" bytes of payload"));
      }
      if (LMIC.txrxFlags & TXRX_LENERR) {
         dashboard.log("WARN", "Frame length error");
      } else {
         ++dashboard.sent;
         dashboard.sentAt = millis();
         dashboard.ack = LMIC.txrxFlags & TXRX_ACK;
         dashboard.frame = LMIC.seqnoUp ? LMIC.seqnoUp - 1 : 0;
         if (layoutState == LayoutState::Sending) dashboard.layout = true;
         dashboard.log("TX", "%s %s", layoutState == LayoutState::Sending ? "Layout" : "Readings",
                       dashboard.ack ? "acknowledged" : "sent, unconfirmed");
         if (LMIC.txrxFlags & (TXRX_DNW1 | TXRX_DNW2)) {
            ++dashboard.downlinks;
            dashboard.rssi = LMIC.rssi - RSSI_OFF;
            dashboard.snr = LMIC.snr / 4.0f;
            dashboard.log("RX", "Downlink %d dBm", dashboard.rssi);
         }
      }
      // LMIC also emits EV_TXCOMPLETE when frame construction failed.
      if (LMIC.txrxFlags & TXRX_LENERR)
      {
         Serial.println("LoRa frame discarded (length error)");
         layoutState = LayoutState::Idle;
      }
      else if (layoutState == LayoutState::AfterReadings)
      {
         layoutReadyAt = millis();
         layoutState = LayoutState::Ready;
         break;
      }
      if (layoutState == LayoutState::Sending || layoutState == LayoutState::Queued)
         layoutState = LayoutState::Done;
      if (!userWakeup)
      {
         gotoSleep = true;
      }
      break;
   case EV_LOST_TSYNC:
      Serial.println(F("EV_LOST_TSYNC"));
      break;
   case EV_RESET:
      Serial.println(F("EV_RESET"));
      break;
   case EV_RXCOMPLETE:
      // data received in ping slot
      Serial.println(F("EV_RXCOMPLETE"));
      break;
   case EV_LINK_DEAD:
      Serial.println(F("EV_LINK_DEAD"));
      break;
   case EV_LINK_ALIVE:
      Serial.println(F("EV_LINK_ALIVE"));
      break;
   /*
       || This event is defined but not used in the code. No
       || point in wasting codespace on it.
       ||
       || case EV_SCAN_FOUND:
       ||    Serial.println(F("EV_SCAN_FOUND"));
       ||    break;
       */
   case EV_TXSTART:
#if defined(TAC_TEST_EU_JOIN_16DBM)
#if !defined(CFG_eu868)
#error "TAC_TEST_EU_JOIN_16DBM requires the EU868 region"
#endif
      // LMIC calls EV_TXSTART after channel selection, before SX1276 configPower().
      downBeforeTx = LMIC.seqnoDn;
      probeInFlight = loraJoined && LMIC.txCnt && LMIC.pendTxPort == 1;
      if (probeInFlight) {
         // MCCI LMIC 4.x builds the confirmed frame before EV_TXSTART.
         // Mark this as the final attempt without changing the on-air frame.
         LMIC.txCnt = TXCONF_ATTEMPTS;
         dashboard.log("LINK", "Daily ACK requested");
      }
      // Limit this bench test to OTAA. Leave band deadlines and ADR intact.
      if ((LMIC.opmode & OP_JOINING) && LMIC.adrTxPow >= 16 &&
          (LMIC.freq == 868100000UL || LMIC.freq == 868300000UL || LMIC.freq == 868500000UL))
         LMIC.radio_txpow = 16;
#endif
      txStarted = millis();
      dashboard.freq = LMIC.freq;
      dashboard.dr = LMIC.dndr;
      dashboard.power = LMIC.radio_txpow;
      dashboard.log("TX", "%s %lu Hz DR%u %d dBm", loraJoined ? "Data" : "Join",
                    (unsigned long)LMIC.freq, LMIC.dndr, LMIC.radio_txpow);
      if (layoutState == LayoutState::Queued)
         layoutState = LayoutState::Sending;
      Serial.printf("EV_TXSTART: %lu Hz DR%u %d dBm\n",
                    (unsigned long)LMIC.freq, LMIC.datarate, LMIC.radio_txpow);
      break;
   case EV_TXCANCELED:
#ifdef TAC_TEST_EU_JOIN_16DBM
      probeInFlight = false;
#endif
      dashboard.log("WARN", "Transmission canceled");
      layoutState = LayoutState::Idle;
      if (!userWakeup) gotoSleep = true;
      Serial.println(F("EV_TXCANCELED"));
      break;
   case EV_RXSTART:
      /* do not print anything -- it wrecks timing */
      break;
   case EV_JOIN_TXCOMPLETE:
      ++loraJoinAttempts;
      dashboard.log("WARN", "No JoinAccept, attempt %u", loraJoinAttempts);
      Serial.printf("EV_JOIN_TXCOMPLETE: no JoinAccept (attempt %u)\n", loraJoinAttempts);
      displayRefresh = true;
#if !defined(CFG_eu868)
      if (useBattery && loraJoinAttempts >= 6) loraJoinFailed = true;
#endif
      break;
   default:
      Serial.print(F("Unknown event: "));
      Serial.println((unsigned)ev);
      break;
   }
}

bool do_send(LoraMessage &message)
{
   // Check before LMIC converts the length to a single byte.
   if (message.getLength() > (int)sizeof(LMIC.pendTxData))
   {
      Serial.printf("Readings exceed LMIC buffer (%d bytes)\n", message.getLength());
      return false;
   }
#ifdef TAC_TEST_EU_JOIN_16DBM
   const bool confirmed = linkHealth.due(esp_clk_rtc_time());
#else
   const bool confirmed = false;
#endif
   const auto result = LMIC_setTxData2(1, message.getBytes(), message.getLength(), confirmed);
   if (result != LMIC_ERROR_SUCCESS)
      Serial.printf("Readings not queued (LMIC error %d)\n", (int)result);
   return result == LMIC_ERROR_SUCCESS;
}

void LoraWANPrintLMICOpmode(void)
{
   Serial.print(F("LMIC.opmode: "));
   if (LMIC.opmode & OP_NONE)
   {
      Serial.print(F("OP_NONE "));
   }
   if (LMIC.opmode & OP_SCAN)
   {
      Serial.print(F("OP_SCAN "));
   }
   if (LMIC.opmode & OP_TRACK)
   {
      Serial.print(F("OP_TRACK "));
   }
   if (LMIC.opmode & OP_JOINING)
   {
      Serial.print(F("OP_JOINING "));
   }
   if (LMIC.opmode & OP_TXDATA)
   {
      Serial.print(F("OP_TXDATA "));
   }
   if (LMIC.opmode & OP_POLL)
   {
      Serial.print(F("OP_POLL "));
   }
   if (LMIC.opmode & OP_REJOIN)
   {
      Serial.print(F("OP_REJOIN "));
   }
   if (LMIC.opmode & OP_SHUTDOWN)
   {
      Serial.print(F("OP_SHUTDOWN "));
   }
   if (LMIC.opmode & OP_TXRXPEND)
   {
      Serial.print(F("OP_TXRXPEND "));
   }
   if (LMIC.opmode & OP_RNDTX)
   {
      Serial.print(F("OP_RNDTX "));
   }
   if (LMIC.opmode & OP_PINGINI)
   {
      Serial.print(F("OP_PINGINI "));
   }
   if (LMIC.opmode & OP_PINGABLE)
   {
      Serial.print(F("OP_PINGABLE "));
   }
   if (LMIC.opmode & OP_NEXTCHNL)
   {
      Serial.print(F("OP_NEXTCHNL "));
   }
   if (LMIC.opmode & OP_LINKDEAD)
   {
      Serial.print(F("OP_LINKDEAD "));
   }
   if (LMIC.opmode & OP_LINKDEAD)
   {
      Serial.print(F("OP_LINKDEAD "));
   }
   if (LMIC.opmode & OP_TESTMODE)
   {
      Serial.print(F("OP_TESTMODE "));
   }
   if (LMIC.opmode & OP_UNJOIN)
   {
      Serial.print(F("OP_UNJOIN "));
   }
}

void saveLMICToRTC()
{
   RTC_LMIC = LMIC;
   savedTicks = os_getTime();
   savedRtcUs = esp_clk_rtc_time();
}

void loadLMICFromRTC()
{
   // Restore only an idle snapshot. RTC time includes early button wakes and
   // boot time and does not change when the external clock sets wall time.
   LMIC = RTC_LMIC;
   const uint64_t current = esp_clk_rtc_time();
   const uint64_t elapsed = current >= savedRtcUs ? current - savedRtcUs : 0;
   const uint64_t ticks = elapsed / US_PER_OSTICK;
   const ostime_t now = os_getTime();
#if defined(CFG_eu868)
   for (auto &band : LMIC.bands)
      band.avail = LoraPower::rebase(band.avail, savedTicks, now, ticks);
#endif
   LMIC.globalDutyAvail = LoraPower::rebase(LMIC.globalDutyAvail, savedTicks, now, ticks);
}

// Function to store LMIC configuration to RTC Memory
void saveLORA_State(void)
{
   Serial.println(F("Save LMIC to RTC ..."));
   RTC_LORAWAN_netid = LMIC.netid;
   RTC_LORAWAN_devaddr = LMIC.devaddr;
   memcpy(RTC_LORAWAN_nwkKey, LMIC.nwkKey, 16);
   memcpy(RTC_LORAWAN_artKey, LMIC.artKey, 16);
   RTC_LORAWAN_dn2Dr = LMIC.dn2Dr;
   RTC_LORAWAN_dnConf = LMIC.dnConf;
   RTC_LORAWAN_seqnoDn = LMIC.seqnoDn;
   RTC_LORAWAN_seqnoUp = LMIC.seqnoUp;
   RTC_LORAWAN_adrTxPow = LMIC.adrTxPow;
   RTC_LORAWAN_txChnl = LMIC.txChnl;
   RTC_LORAWAN_datarate = LMIC.datarate;
   RTC_LORAWAN_adrAckReq = LMIC.adrAckReq;
   RTC_LORAWAN_rx1DrOffset = LMIC.rx1DrOffset;
   RTC_LORAWAN_rxDelay = LMIC.rxDelay;

#if (CFG_eu868)
   memcpy(RTC_LORAWAN_channelFreq, LMIC.channelFreq, MAX_CHANNELS * sizeof(u4_t));
   memcpy(RTC_LORAWAN_channelDrMap, LMIC.channelDrMap, MAX_CHANNELS * sizeof(u2_t));
   memcpy(RTC_LORAWAN_channelDlFreq, LMIC.channelDlFreq, MAX_CHANNELS * sizeof(u4_t));
   memcpy(RTC_LORAWAN_bands, LMIC.bands, MAX_BANDS * sizeof(band_t));
   RTC_LORAWAN_channelMap = LMIC.channelMap;
#endif

   Serial.println("LMIC configuration stored in RTC Memory.");
}

// Function to reload LMIC configuration from RTC Memory
void loadLORA_State()
{
   Serial.println(F("Load LMIC State from RTC ..."));

   LMIC_setSession(RTC_LORAWAN_netid, RTC_LORAWAN_devaddr, RTC_LORAWAN_nwkKey, RTC_LORAWAN_artKey);
   LMIC_setSeqnoUp(RTC_LORAWAN_seqnoUp);
   LMIC_setDrTxpow(RTC_LORAWAN_datarate, RTC_LORAWAN_adrTxPow);
   LMIC.seqnoDn = RTC_LORAWAN_seqnoDn;
   LMIC.dnConf = RTC_LORAWAN_dnConf;
   LMIC.adrAckReq = RTC_LORAWAN_adrAckReq;
   LMIC.dn2Dr = RTC_LORAWAN_dn2Dr;
   LMIC.rx1DrOffset = RTC_LORAWAN_rx1DrOffset;
   LMIC.rxDelay = RTC_LORAWAN_rxDelay;
   LMIC.txChnl = RTC_LORAWAN_txChnl;

#if (CFG_eu868)
   memcpy(LMIC.bands, RTC_LORAWAN_bands, MAX_BANDS * sizeof(band_t));
   memcpy(LMIC.channelFreq, RTC_LORAWAN_channelFreq, MAX_CHANNELS * sizeof(u4_t));
   memcpy(LMIC.channelDlFreq, RTC_LORAWAN_channelDlFreq, MAX_CHANNELS * sizeof(u4_t));
   memcpy(LMIC.channelDrMap, RTC_LORAWAN_channelDrMap, MAX_CHANNELS * sizeof(u2_t));
   LMIC.channelMap = RTC_LORAWAN_channelMap;
#endif
   Serial.println("LMIC configuration reloaded from RTC Memory.");
}
