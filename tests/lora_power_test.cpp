// Standalone: g++ -std=c++11 -Wall -Wextra tests/lora_power_test.cpp -o /tmp/lora_power && /tmp/lora_power
#include <cassert>
#include <cstdio>
#include "../lib/lora_TAC/src/lora_power.h"

int main()
{
    using namespace LoraPower;
    assert(!localSample(true, false, false));
    assert(localSample(true, true, false));
    assert(localSample(true, false, true));
    assert(localSample(true, true, true));
    assert(localSample(false, false, false)); // mains, dashboard only
    assert(localSample(false, false, true));
    assert(!lowBattery(0.0f));
    assert(lowBattery(3.19f));
    assert(!lowBattery(3.20f));
    assert(!lowBattery(4.1f));

    const unsigned pauses[] = {15, 30, 60, 120, 240, 240};
    for (unsigned i = 0; i < 6; ++i) {
        assert(backoffMinutes(i) == pauses[i]);
        assert(euJoinSF(i) == 7 + i);
    }
    for (unsigned failures = 0; failures <= 8; ++failures)
        assert(euJoinRoundFailed(failures) == (failures >= 6));
    const unsigned euPauses[] = {2, 3, 5, 8, 15, 30, 60, 120, 240};
    unsigned untilSF12 = 0;
    for (unsigned i = 0; i < 9; ++i) {
        assert(euJoinPauseMinutes(i) == euPauses[i]);
        if (euJoinSF(i) < 12) untilSF12 += euJoinPauseMinutes(i);
        else assert(euJoinSF(i) == 12);
    }
    assert(untilSF12 == 33);
    assert(euJoinSF(255) == 12);
    assert(euJoinPauseMinutes(255) == 240);
    assert(backoffMinutes(255) == 240);
    const auto wait = 240 * minuteUs;
    assert(sleepFor(wait, 10 * minuteUs, true) == 10 * minuteUs);
    assert(sleepFor(wait, 10 * minuteUs, false) == wait);
    assert(sleepFor(30 * minuteUs, 60 * minuteUs, true) == 30 * minuteUs);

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
