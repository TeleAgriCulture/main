// Standalone: g++ -std=c++11 -Wall -Wextra tests/lora_power_test.cpp -o /tmp/lora_power && /tmp/lora_power
#include <cassert>
#include <cstdio>
#include "../lib/lora_TAC/src/lora_power.h"

int main()
{
    using namespace LoraPower;
    assert(!lowBattery(0.0f));
    assert(lowBattery(3.19f));
    assert(!lowBattery(3.20f));
    assert(!lowBattery(4.1f));

    const unsigned pauses[] = {15, 30, 60, 120, 240, 240};
    for (unsigned i = 0; i < 6; ++i) {
        assert(backoffMinutes(i) == pauses[i]);
    }
    assert(backoffMinutes(255) == 240);

    // Mirror LMIC's EU868 selection after each missed request. The final
    // request ends the round, so only 17 selections cross a sleep boundary.
    struct Radio {
        uint16_t channelShuffleMap, devNonce;
        uint8_t txChnl, datarate;
    };
    JoinResume resume = {};
    const uint16_t unused[] = {6, 4, 0};
    for (uint8_t i = 1; i < 18; ++i) {
        Radio next = {unused[i % 3], uint16_t(400 + i),
                      uint8_t(i % 3), uint8_t(5 - i / 3)};
        resume.save(next, i);
        Radio boot = {};
        assert(resume.restore(boot) == i);
        assert(boot.channelShuffleMap == next.channelShuffleMap);
        assert(boot.devNonce == next.devNonce);
        assert(boot.txChnl == next.txChnl);
        assert(boot.datarate == next.datarate);
        Radio fresh = {7, 42, 1, 5};
        assert(!resume.restore(fresh));
        assert(fresh.devNonce == 42 && fresh.datarate == 5);
    }

    // 10-minute logging continues through a 37-minute radio pause.
    LogSchedule log = {};
    assert(log.due(0));
    log.advance(0, 10 * minuteUs);
    assert(log.sleepFor(2 * minuteUs, minuteUs) == minuteUs);
    assert(!log.due(3 * minuteUs));
    const auto radioAt = 37 * minuteUs;
    uint64_t wake = 3 * minuteUs;
    unsigned records = 1;
    while (wake < radioAt) {
        wake += log.sleepFor(wake, radioAt - wake);
        if (log.due(wake)) {
            ++records;
            log.advance(wake + 2 * 1000000ULL, 10 * minuteUs);
            assert(!log.due(wake + 2 * 1000000ULL));
        }
    }
    assert(records == 4 && wake == radioAt && log.next == 40 * minuteUs);
    // A long blocking operation skips missed slots without a burst of writes.
    assert(log.sleepFor(65 * minuteUs, minuteUs) == 0);
    log.advance(65 * minuteUs, 10 * minuteUs);
    assert(log.next == 70 * minuteUs);
    assert(log.sleepFor(65 * minuteUs, 5 * minuteUs) == 5 * minuteUs);

    // Times in LMIC ticks. A button can wake the node before the timer.
    assert(rebase(150, 100, 8, 15) == 43);
    assert(rebase(150, 100, 8, 50) == 8);
    assert(rebase(50, 100, 8, 0) == 8);
    assert(rebase(150, 100, 8, 1ULL << 33) == 8);
    assert(rebase(INT32_MIN + 4, INT32_MAX - 5, 8, 4) == 14);
    assert(rebase(0, -100, 8, 0) == 8);

    LayoutRetry retry = {};
    uint64_t now = 1234;
    for (unsigned i = 0; i < 6; ++i) {
        assert(retry.due(123, now));
        retry.defer(123, now);
        now += pauses[i] * minuteUs;
        assert(!retry.due(123, now - 1));
        assert(retry.due(999, now - 1));
    }
    retry.defer(999, now);
    assert(retry.earliest == now + 15 * minuteUs);
    retry = {};
    assert(retry.due(999, now));
    puts("LoRa battery policy tests passed");
}
