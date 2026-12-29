#pragma once
#include <stdint.h>

// Pure policy shared with the host tests. Clocks are independent of wall time.
namespace LoraPower {
constexpr uint64_t minuteUs = 60000000ULL;

inline uint32_t backoffMinutes(uint8_t failures) {
    return 15U << (failures < 4 ? failures : 4);
}

inline uint8_t euJoinSF(uint8_t step) {
    return step < 5 ? 7 + step : 12;
}

inline bool euJoinRoundFailed(uint8_t failures) {
    return failures >= 6; // SF7 through SF12 inclusive
}

inline uint32_t euJoinPauseMinutes(uint8_t failures) {
    // Reach SF12 promptly, then conserve the battery on an extended outage.
    constexpr uint16_t minutes[] = {2, 3, 5, 8, 15, 30, 60, 120, 240};
    return minutes[failures < 8 ? failures : 8];
}

inline bool lowBattery(float volts) {
    // The existing battery gauge reports empty at 3.2 V. USB-only boards read 0.
    return volts >= 1.0f && volts < 3.2f;
}

inline bool localSample(bool battery, bool manual, bool logging) {
    return !battery || manual || logging;
}

inline uint64_t sleepFor(uint64_t remaining, uint64_t interval, bool logging) {
    return logging && interval < remaining ? interval : remaining;
}

// LMIC deadlines are relative to the old boot. Subtract elapsed RTC time once,
// then express the remaining wait in the new boot's tick domain.
inline int32_t rebase(int32_t deadline, int32_t saved, int32_t now, uint64_t elapsedTicks) {
    const int32_t wait = int32_t(uint32_t(deadline) - uint32_t(saved));
    if (deadline == 0 || wait <= 0 || elapsedTicks >= uint32_t(wait)) return now;
    return int32_t(uint32_t(now) + uint32_t(wait) - uint32_t(elapsedTicks));
}

struct LayoutRetry {
    uint32_t hash;
    uint8_t failures;
    uint64_t earliest;
    bool due(uint32_t current, uint64_t now) const {
        return current != hash || now >= earliest;
    }
    void defer(uint32_t current, uint64_t now) {
        if (current != hash) failures = 0;
        hash = current;
        earliest = now + backoffMinutes(failures) * minuteUs;
        if (failures < 4) ++failures;
    }
};
}
