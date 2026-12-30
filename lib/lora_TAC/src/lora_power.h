#pragma once
#include <stdint.h>

// Pure policy shared with the host tests. Clocks are independent of wall time.
namespace LoraPower {
constexpr uint64_t minuteUs = 60000000ULL;

inline uint32_t backoffMinutes(uint8_t failures) {
    return 15U << (failures < 4 ? failures : 4);
}

// Save only the next EU868 join selection, never LMIC scheduler pointers.
struct JoinResume {
    uint16_t remainingChannels;
    uint16_t devNonce;
    uint8_t channel;
    uint8_t rate;
    uint8_t attempts;

    template<class Radio> void save(const Radio &radio, uint8_t count) {
        remainingChannels = radio.channelShuffleMap;
        devNonce = radio.devNonce;
        channel = radio.txChnl;
        rate = radio.datarate;
        attempts = count;
    }
    template<class Radio> uint8_t restore(Radio &radio) {
        if (!attempts) return 0;
        radio.channelShuffleMap = remainingChannels;
        radio.devNonce = devNonce;
        radio.txChnl = channel;
        radio.datarate = rate;
        const uint8_t count = attempts;
        attempts = 0;
        return count;
    }
};

inline bool lowBattery(float volts) {
    // The existing battery gauge reports empty at 3.2 V. USB-only boards read 0.
    return volts >= 1.0f && volts < 3.2f;
}

// Absolute RTC deadlines keep intermediate radio wakes from moving SD slots.
struct LogSchedule {
    uint64_t next;
    bool due(uint64_t now) const { return now >= next; }
    void advance(uint64_t now, uint64_t period) {
        if (!next) next = now + period;
        else if (due(now)) next += (1 + (now - next) / period) * period;
    }
    uint64_t sleepFor(uint64_t now, uint64_t radioWait) const {
        if (due(now)) return 0;
        return next - now < radioWait ? next - now : radioWait;
    }
};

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
