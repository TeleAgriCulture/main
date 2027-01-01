#include <unity.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <lmic/lmic.h>
#include <lmic/hal.h>

#include "network.h"
#include "lora_power.h"

// Independent expectations from Docu/LoRa-regions.md, plus MAC power requests.
struct Plan {
    u4_t base, step, last, rx2;
    int dr, rx2Dr, power;
};
#if defined(CFG_eu868)
constexpr Plan plan{868100000,200000,868500000,869525000,5,0,14};
#elif defined(CFG_us915)
constexpr Plan plan{902300000,200000,914900000,923300000,0,8,20};
#elif defined(CFG_au915)
constexpr Plan plan{915200000,200000,927800000,923300000,2,8,30};
#elif defined(CFG_as923)
constexpr Plan plan{923200000,200000,923400000,923200000,2,2,
                    LMIC_COUNTRY_CODE == LMIC_COUNTRY_CODE_JP ? 13 : 16};
#elif defined(CFG_kr920)
constexpr Plan plan{922100000,200000,922500000,921900000,5,0,14};
#elif defined(CFG_in866)
constexpr Plan plan{865062500,0,865985000,866550000,5,2,30};
#else
#error Missing regional expectations
#endif

struct Tx {
    u4_t start, freq, airtime;
    int rate, power, channel, nonce, length;
};
struct Rx {
    u4_t freq;
    int sf, bw, delay;
};
static Tx tx[24];
static Rx rx[48];
static u4_t ticks, seed;
static bool present, stalled, joined, complete, corrupt, acknowledge;
static int txParamCommand;
static int transmissions, windows, answer, failures;

extern "C" {
extern const char lmic_pins = 0;
void hal_init_ex(const void*) {}
void hal_disableIRQs() {}
void hal_enableIRQs() {}
void hal_processPendingIRQs() {}
void hal_sleep() { ticks += ms2osticks(1); }
// Time must also advance when LMIC polls inside the TX ramp-up interval.
u4_t hal_ticks() { return ticks++; }
u1_t hal_checkTimer(u4_t target) { return s4_t(ticks-target) >= 0; }
void hal_failed(const char *file, u2_t line) {
    fprintf(stderr, "%s:%u LMIC assertion\n", file, line);
    abort();
}
ostime_t os_getRadioRxRampup() { return RX_RAMPUP_DEFAULT; }
int radio_init() { return present; }
u1_t radio_rand1() { seed = seed * 1664525u + 1013904223u; return seed >> 24; }
void os_getArtEui(u1_t *buf) { memset(buf, 1, 8); }
void os_getDevEui(u1_t *buf) { memset(buf, 2, 8); }
void os_getDevKey(u1_t *buf) { memset(buf, 3, 16); }
void onEvent(ev_t ev) {
    if (ev == EV_JOINED) joined = true;
    if (ev == EV_TXCOMPLETE) complete = true;
    if (ev == EV_JOIN_FAILED) ++failures;
}
void os_radio(u1_t mode) {
    if (mode == RADIO_TX) {
        TEST_ASSERT_LESS_THAN(24, transmissions);
        u4_t duration = calcAirTime(LMIC.rps, LMIC.dataLen);
        tx[transmissions++] = {ticks, LMIC.freq, duration, LMIC.dndr, LMIC.radio_txpow,
            LMIC.txChnl, LMIC.frame[17] | LMIC.frame[18]<<8, LMIC.dataLen};
        if (stalled) return;
        ticks += duration;
        LMIC.txend = ticks;
    } else if (mode == RADIO_RX) {
        TEST_ASSERT_LESS_THAN(48, windows);
        rx[windows++] = {LMIC.freq, getSf(LMIC.rps)+6, int(getBw(LMIC.rps)),
                         int(osticks2ms(LMIC.rxtime - LMIC.txend))};
        ticks = LMIC.rxtime + ms2osticks(100);
        LMIC.dataLen = 0;
        if (windows == answer) {
            if (joined) downlink(acknowledge, txParamCommand);
            else joinAccept(plan.rx2Dr);
            if (corrupt) LMIC.frame[LMIC.dataLen-1] ^= 1;
        }
    } else return;
    os_setCallback(&LMIC.osjob, LMIC.osjob.func);
}
}

static void boot() {
    ticks = sec2osticks(10);
    memset(&LMIC, 0, sizeof LMIC);
    TEST_ASSERT_TRUE(os_init_ex(nullptr));
    LMIC_reset();
    LMIC_setClockError(MAX_CLOCK_ERROR * 5 / 100);
}
void setUp() {
    txParamCommand = -1;
    seed = 42;
    present = true;
    stalled = joined = complete = corrupt = acknowledge = false;
    transmissions = windows = answer = failures = 0;
    boot();
}
void tearDown() {}

#define WAIT_FOR(condition) do { \
    for (int step=0; step<20000000 && !(condition); ++step) os_runloop_once(); \
    TEST_ASSERT_TRUE_MESSAGE((condition), "Timeout waiting for " #condition); \
} while(0)

static void outage() {
    LMIC_startJoining();
    WAIT_FOR(windows == 12);
    TEST_ASSERT_EQUAL(6, transmissions);
    for (int i=0; i<6; ++i) {
        const auto &t = tx[i];
        const auto &first = rx[2*i];
        const auto &second = rx[2*i+1];
        TEST_ASSERT_EQUAL(23, t.length);
        TEST_ASSERT_EQUAL(plan.power, t.power);
        if (i) TEST_ASSERT_NOT_EQUAL(tx[i-1].nonce, t.nonce);
#if defined(CFG_us915) || defined(CFG_au915)
        if (i) TEST_ASSERT_NOT_EQUAL(tx[i-1].channel, t.channel);
        bool wide = t.channel >= 64;
        TEST_ASSERT_TRUE(t.channel >= 0);
        TEST_ASSERT_LESS_THAN(72, t.channel);
        TEST_ASSERT_EQUAL(plan.dr + (wide ? 4 : 0), t.rate);
        TEST_ASSERT_EQUAL(plan.base + (wide ? 700000 + 1600000*(t.channel-64)
                                           : 200000*t.channel), t.freq);
        TEST_ASSERT_EQUAL(923300000 + 600000*(t.channel%8), first.freq);
        TEST_ASSERT_EQUAL(wide ? 7 : 10, first.sf);
        TEST_ASSERT_EQUAL(2, first.bw);
#else
#if defined(CFG_in866)
        TEST_ASSERT_TRUE(t.freq==plan.base || t.freq==865402500 || t.freq==plan.last);
#else
        TEST_ASSERT_TRUE(t.freq >= plan.base && t.freq <= plan.last);
        TEST_ASSERT_EQUAL(0, (t.freq-plan.base)%plan.step);
#endif
        TEST_ASSERT_EQUAL(t.freq, first.freq);
        TEST_ASSERT_EQUAL(12-t.rate, first.sf);
        TEST_ASSERT_EQUAL(0, first.bw);
        TEST_ASSERT_EQUAL(plan.dr == 2 ? 2 : 5-i/3, t.rate);
#endif
        TEST_ASSERT_EQUAL(plan.rx2, second.freq);
        TEST_ASSERT_EQUAL(plan.rx2Dr==2 ? 10 : 12, second.sf);
        TEST_ASSERT_EQUAL(plan.rx2Dr==8 ? 2 : 0, second.bw);
        TEST_ASSERT_INT_WITHIN(100, 5000, first.delay);
        TEST_ASSERT_INT_WITHIN(100, 6000, second.delay);
    }
    TEST_ASSERT_FALSE(joined);
}

static void accessSettings() {
    LMIC_startJoining();
    WAIT_FOR(transmissions);
#if defined(CFG_as923)
    TEST_ASSERT_TRUE(tx[0].airtime <= ms2osticks(400));
    if (plan.power == 13) {
        TEST_ASSERT_EQUAL(ms2osticks(5), LMIC.lbt_ticks);
        TEST_ASSERT_EQUAL(-80, LMIC.lbt_dbmax);
    } else TEST_ASSERT_EQUAL(0, LMIC.lbt_ticks);
#elif defined(CFG_kr920)
    TEST_ASSERT_TRUE_MESSAGE(LMIC.lbt_ticks >= us2osticks(128),
                             "KR920 LBT missing after LMIC_reset");
    TEST_ASSERT_EQUAL(-80, LMIC.lbt_dbmax);
#elif defined(CFG_eu868)
    WAIT_FOR(transmissions == 2);
    TEST_ASSERT_TRUE(tx[1].start-tx[0].start >= tx[0].airtime*100);
#else
    TEST_ASSERT_EQUAL(plan.dr, tx[0].rate);
#endif
}

static void join(int window) {
    answer = window;
    LMIC_startJoining();
    WAIT_FOR(joined || transmissions>1);
    TEST_ASSERT_TRUE(joined);
    TEST_ASSERT_EQUAL_HEX32(0x26020304, LMIC.devaddr);
    TEST_ASSERT_EQUAL(window, windows);
    TEST_ASSERT_EQUAL(plan.rx2Dr, LMIC.dn2Dr);
}
static void joinRx2() { join(2); }
static void badJoin() {
    answer = 1;
    corrupt = true;
    LMIC_startJoining();
    WAIT_FOR(transmissions == 2);
    TEST_ASSERT_FALSE(joined);
    TEST_ASSERT_EQUAL(0, LMIC.devaddr);
}

static void sendData(bool confirmed) {
    u1_t bytes[] = {1,0,100};
    complete = false;
    TEST_ASSERT_EQUAL(0, LMIC_setTxData2(1,bytes,sizeof bytes,confirmed));
    WAIT_FOR(complete);
}
static void confirmedAck() {
    join(1);
    answer = 2;
    acknowledge = true;
    sendData(true);
    TEST_ASSERT_EQUAL(2, transmissions);
    TEST_ASSERT_EQUAL(2, windows);
    TEST_ASSERT_TRUE(LMIC.txrxFlags & TXRX_ACK);
    TEST_ASSERT_EQUAL(1, LMIC.seqnoDn);
    TEST_ASSERT_INT_WITHIN(100,1000,rx[1].delay);
}
static void sessionRestore() {
    join(1);
    answer = 3;
    sendData(false);
    TEST_ASSERT_EQUAL(1, LMIC.seqnoDn);
    TEST_ASSERT_FALSE(LMIC.txrxFlags & TXRX_ACK);
    TEST_ASSERT_INT_WITHIN(100,2000,rx[2].delay);
    u4_t net;
    devaddr_t address;
    u1_t nwk[16], app[16];
    LMIC_getSessionKeys(&net,&address,nwk,app);
    auto up = LMIC_getSeqnoUp(), down = LMIC.seqnoDn;
    const auto rate = LMIC.datarate;
    const auto power = LMIC.adrTxPow;
    boot();
    joined = true; // restored session, no second JoinAccept
    LMIC_setSession(net,address,nwk,app);
    LMIC_setSeqnoUp(up);
    LMIC.seqnoDn = down;
    LMIC_setDrTxpow(rate, power);
    sendData(false);
    TEST_ASSERT_EQUAL(2, LMIC.seqnoUp);
    TEST_ASSERT_EQUAL(1, LMIC.seqnoDn);
}
#if defined(CFG_au915)
static void auNetworkDwell() {
    join(1);
    TEST_ASSERT_EQUAL(0xff, LMIC.txParam);
    answer = windows+1;
    txParamCommand = 0x0d; // disable dwell, MaxEIRP index 13
    sendData(false);
    TEST_ASSERT_EQUAL(0x0d, LMIC.txParam);
    TEST_ASSERT_EQUAL(1, LMIC.pendMacLen);
    TEST_ASSERT_EQUAL(0x09, LMIC.pendMacData[0]);

    WAIT_FOR(LMIC_queryTxReady()); // LMIC sends TxParamSetupAns first.
    TEST_ASSERT_EQUAL(3, transmissions);
    // A longer packet at DR2 is now permitted.
    u1_t bytes[12] = {};
    complete = false;
    TEST_ASSERT_EQUAL(0, LMIC_setTxData2_strict(1,bytes,sizeof bytes,0));
    WAIT_FOR(complete);
    TEST_ASSERT_EQUAL(2, tx[3].rate);
    TEST_ASSERT_EQUAL(25, tx[3].length);
    TEST_ASSERT_TRUE(tx[3].airtime > ms2osticks(400));

    LMIC_setDrTxpow(1, plan.power);
    answer = windows+1;
    txParamCommand = 0x1d; // enable dwell again while at DR1
    sendData(false);
    TEST_ASSERT_EQUAL(0x1d, LMIC.txParam);
    TEST_ASSERT_EQUAL(2, LMIC.datarate);
    WAIT_FOR(LMIC_queryTxReady());
    sendData(false);
    TEST_ASSERT_EQUAL(2, tx[6].rate);
    TEST_ASSERT_TRUE(tx[6].airtime <= ms2osticks(400));
}
static void auAutoRate() {
    join(1);
    u1_t bytes[12] = {};
    TEST_ASSERT_EQUAL(0, LMIC_setTxData2(1,bytes,sizeof bytes,0));
    WAIT_FOR(complete);
    TEST_ASSERT_EQUAL(3,tx[1].rate);
    TEST_ASSERT_TRUE(tx[1].airtime <= ms2osticks(400));
}
static void auDwellFloor() {
    join(1);
    LMIC_setAdrMode(1);
    LMIC_setLinkCheckMode(1);
    LMIC.adrAckReq = LINK_CHECK_DEAD;
    sendData(false);
    TEST_ASSERT_EQUAL(2, LMIC.datarate);
    sendData(true);
    TEST_ASSERT_EQUAL(2 + TXCONF_ATTEMPTS, transmissions);
    for (int i=2; i<transmissions; ++i) {
        TEST_ASSERT_EQUAL(2, tx[i].rate);
        TEST_ASSERT_TRUE(tx[i].airtime <= ms2osticks(400));
    }
}
#elif defined(CFG_kr920)
static void krReset() {
    join(1);
    LMIC.lbt_ticks = 0;
    LMIC.lbt_dbmax = 0;
    LMIC_reset();
    TEST_ASSERT_TRUE(LMIC.lbt_ticks >= us2osticks(128));
    TEST_ASSERT_EQUAL(-80, LMIC.lbt_dbmax);
    u1_t key[16] = {};
    LMIC_setSession(0x13, 0x26020304, key, key);
    sendData(false);
    TEST_ASSERT_TRUE(LMIC.lbt_ticks >= us2osticks(128));
    TEST_ASSERT_EQUAL(-80, LMIC.lbt_dbmax);
}
#endif

static void missingRadio() {
    present = false;
    TEST_ASSERT_FALSE(os_init_ex(nullptr));
}
static void missingInterrupt() {
    stalled = true;
    LMIC_startJoining();
    WAIT_FOR(transmissions);
    for (int i=0; i<60000; ++i) os_runloop_once();
    TEST_ASSERT_EQUAL(0, windows);
    TEST_ASSERT_FALSE(joined);
    TEST_ASSERT_TRUE(LMIC.opmode & OP_TXRXPEND);
}
static void adrFallback() {
    join(1);
    LMIC_setAdrMode(1);
    LMIC_setLinkCheckMode(1);
    const int rate = plan.rx2Dr == 8 ? 3 : 5;
    LMIC_setDrTxpow(rate, plan.power);
    LMIC.adrAckReq = LINK_CHECK_DEAD;
    sendData(false);
    TEST_ASSERT_EQUAL(rate-1, LMIC.datarate);
}

// No FOpts. Use the lowest initial uplink rate and bypass automatic DR changes.
#if defined(CFG_us915) || defined(CFG_au915) || defined(CFG_as923)
constexpr int initialLimit = 11;
#else
constexpr int initialLimit = 51;
#endif
constexpr int slowRate = (plan.dr == 2 ? 2 : 0);

static void overRegionalLimit() {
    join(1);
    LMIC_setDrTxpow(slowRate, plan.power);
    u1_t data[initialLimit+1] = {};
    auto result = LMIC_setTxData2_strict(1,data,sizeof data,0);
    if (result == LMIC_ERROR_SUCCESS) WAIT_FOR(complete);
    if (transmissions > 1) {
        printf("DR%d sent %d application bytes in %lu us\n", tx[1].rate,
               tx[1].length-13, (unsigned long)osticks2us(tx[1].airtime));
    }
    TEST_ASSERT_EQUAL_MESSAGE(1, transmissions, "Oversize payload transmitted at initial regional DR");
    TEST_ASSERT_TRUE(result == LMIC_ERROR_TX_NOT_FEASIBLE || (LMIC.txrxFlags & TXRX_LENERR));
}

static void payloadLimit() {
    join(1);
    LMIC_setDrTxpow(slowRate, plan.power);
    u1_t data[255] = {};
    TEST_ASSERT_EQUAL(LMIC_ERROR_TX_TOO_LARGE, LMIC_setTxData2_strict(1,data,255,0));
    TEST_ASSERT_EQUAL(1, transmissions);
    TEST_ASSERT_EQUAL(0, LMIC_setTxData2_strict(1,data,initialLimit,0));
    TEST_ASSERT_EQUAL(LMIC_ERROR_TX_BUSY, LMIC_setTxData2_strict(1,data,1,0));
    WAIT_FOR(complete);
    TEST_ASSERT_EQUAL(initialLimit+13,tx[1].length);
    TEST_ASSERT_EQUAL(slowRate, tx[1].rate);
    if (initialLimit == 11) TEST_ASSERT_TRUE(tx[1].airtime <= ms2osticks(400));
}

#if defined(CFG_eu868)
static void fullRound() {
    LMIC_startJoining();
    WAIT_FOR(failures || transmissions > 18);
    TEST_ASSERT_EQUAL(18, transmissions);
    TEST_ASSERT_EQUAL(1, failures);
    for (int i=1; i<18; ++i)
        TEST_ASSERT_TRUE(tx[i].start-tx[i-1].start >= tx[i-1].airtime*100);
    for (int i=0; i<18; i+=3) {
        int mask = 0;
        for (int j=i; j<i+3; ++j) {
            TEST_ASSERT_EQUAL(5-i/3, tx[j].rate);
            TEST_ASSERT_TRUE(tx[j].channel >= 0 && tx[j].channel < 3);
            mask |= 1 << tx[j].channel;
        }
        TEST_ASSERT_EQUAL(7, mask);
    }
    WAIT_FOR(transmissions == 19);
    TEST_ASSERT_EQUAL(0, tx[18].rate);
}
static void batteryResume() {
    LMIC_startJoining();
    WAIT_FOR(windows == 6);
    WAIT_FOR(!(LMIC.opmode & OP_TXRXPEND));
    LoraPower::JoinResume rtc{};
    rtc.save(LMIC, 3);
    boot();
    LMIC_startJoining();
    TEST_ASSERT_EQUAL(3, rtc.restore(LMIC));
    WAIT_FOR(transmissions == 4);
    TEST_ASSERT_EQUAL(4, tx[3].rate);
    TEST_ASSERT_EQUAL(rtc.channel, tx[3].channel);
    TEST_ASSERT_EQUAL_UINT16(tx[2].nonce+1, tx[3].nonce);
}
#endif

int main() {
    UNITY_BEGIN();
    RUN_TEST(outage);
#if defined(CFG_au915)
    RUN_TEST(auNetworkDwell);
    RUN_TEST(auAutoRate);
    RUN_TEST(auDwellFloor);
#elif defined(CFG_kr920)
    RUN_TEST(krReset);
#endif
    RUN_TEST(payloadLimit);
    RUN_TEST(overRegionalLimit);
    RUN_TEST(adrFallback);
#if defined(CFG_eu868)
    RUN_TEST(fullRound);
    RUN_TEST(batteryResume);
#endif
    RUN_TEST(accessSettings);
    RUN_TEST(joinRx2);
    RUN_TEST(badJoin);
    RUN_TEST(confirmedAck);
    RUN_TEST(sessionRestore);
    RUN_TEST(missingRadio);
    RUN_TEST(missingInterrupt);
    return UNITY_END();
}
