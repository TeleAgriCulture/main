#pragma once

#include <Arduino.h>
#include <init_Board.h>
#include <def_Board.h>

#include <driver/rtc_io.h>
#include <lmic.h>
#include <hal/hal.h>
#include <LoraMessage.h>

#define UNUSED_PIN 0xFF
#define LORA_PIN_RXTX UNUSED_PIN

// ------------------- RTC Persistente Variablen -------------------
extern RTC_DATA_ATTR int bootCount;
extern RTC_DATA_ATTR bool loraJoined;

extern RTC_DATA_ATTR u4_t RTC_LORAWAN_netid;
extern RTC_DATA_ATTR devaddr_t RTC_LORAWAN_devaddr;
extern RTC_DATA_ATTR u1_t RTC_LORAWAN_nwkKey[16];
extern RTC_DATA_ATTR u1_t RTC_LORAWAN_artKey[16];
extern RTC_DATA_ATTR u4_t RTC_LORAWAN_seqnoUp;
extern RTC_DATA_ATTR u4_t RTC_LORAWAN_seqnoDn;
extern RTC_DATA_ATTR u1_t RTC_LORAWAN_dn2Dr;
extern RTC_DATA_ATTR u1_t RTC_LORAWAN_dnConf;
extern RTC_DATA_ATTR s1_t RTC_LORAWAN_adrTxPow;
extern RTC_DATA_ATTR u1_t RTC_LORAWAN_txChnl;
extern RTC_DATA_ATTR s1_t RTC_LORAWAN_datarate;
extern RTC_DATA_ATTR u2_t RTC_LORAWAN_channelMap;
extern RTC_DATA_ATTR s2_t RTC_LORAWAN_adrAckReq;
extern RTC_DATA_ATTR u1_t RTC_LORAWAN_rx1DrOffset;
extern RTC_DATA_ATTR u1_t RTC_LORAWAN_rxDelay;

#if (CFG_eu868)
extern RTC_DATA_ATTR u4_t RTC_LORAWAN_channelFreq[MAX_CHANNELS];
extern RTC_DATA_ATTR u2_t RTC_LORAWAN_channelDrMap[MAX_CHANNELS];
extern RTC_DATA_ATTR u4_t RTC_LORAWAN_channelDlFreq[MAX_CHANNELS];
extern RTC_DATA_ATTR band_t RTC_LORAWAN_bands[MAX_BANDS];
#endif

extern RTC_DATA_ATTR lmic_t RTC_LMIC;
// ------------------- Join-fail battery protection -------------------
// In battery mode the board only goes to deep sleep after a successful join.
// Without a JoinAccept (no gateway in range, weak battery, ...) it would stay
// awake and keep re-joining until the battery is empty. After
// LORA_JOIN_MAX_ATTEMPTS join requests without JoinAccept, the board instead
// deep-sleeps for LORA_JOIN_FAIL_SLEEP_MIN minutes and then tries a fresh join.
// (EU868: join requests are ~1-2 min apart because of the join duty cycle,
// so 6 attempts = ~3x SF7 + ~3x SF8 = roughly 8-10 min awake.)
#ifndef LORA_JOIN_MAX_ATTEMPTS
#define LORA_JOIN_MAX_ATTEMPTS 6
#endif
#ifndef LORA_JOIN_FAIL_SLEEP_MIN
#define LORA_JOIN_FAIL_SLEEP_MIN 30
#endif

extern const unsigned TX_INTERVAL;
extern bool loraJoinFailed;
extern uint8_t loraJoinAttempts;
extern bool loraDataTransmitted;

// Probe the LoRa SPI bus for an SX127x radio (reads RegVersion, expects 0x12).
bool loRaModulePresent(void);

void os_getArtEui(u1_t *buf);
void os_getDevEui(u1_t *buf);
void os_getDevKey(u1_t *buf);

void lora_sendData(void);

// How a kind of value is packed in a LoRa uplink (TTN_JS/ttn_encoder.js).
enum LoraEncoding : uint8_t
{
   LORA_NONE,
   LORA_TEMPERATURE, // int16 / 100
   LORA_HUMIDITY,    // uint16 / 100
   LORA_UINT16,
   LORA_RAWFLOAT
};
// Set on a type byte when the reading's port byte follows it.
#define LORA_PORT_FLAG 0x80
LoraEncoding loraEncodingFor(ValueOrder valueOrder);

// The layout uplink (sensor_identity.hpp). Pending: due after this wake's
// readings; set by the main loop. In flight: queued. Done: sent, so the main
// loop can remember it. lora_sendLayout() returns false when LMIC did not
// queue it (another uplink still pending): try again later.
extern bool loraLayoutPending;
extern bool loraLayoutInFlight;
extern bool loraLayoutDone;
bool lora_sendLayout(const uint8_t *bytes, uint8_t length);

void convertTo_LSB_EUI(String input, uint8_t *output);
void convertTo_MSB_APPKEY(String input, uint8_t *output);

void onEvent(ev_t ev);
void do_send(LoraMessage &message);
void LoraWANPrintLMICOpmode(void);
void saveLMICToRTC(int deepsleep_sec);
void loadLMICFromRTC();

// Function to store LMIC configuration to RTC Memory
void saveLORA_State(void);
// Function to reload LMIC configuration from RTC Memory
void loadLORA_State();