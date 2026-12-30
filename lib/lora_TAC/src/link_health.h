#pragma once
#include <stdint.h>

// Monotonic RTC microseconds continue through deep sleep, independently of NTP.
struct LinkHealth {
    static constexpr uint64_t day = 86400ULL * 1000000ULL;
    uint64_t joinedAt, contactAt, ackAt, nextCheck;
    uint32_t rejoins;
    uint8_t misses;

    void contact(uint64_t now, bool ack) {
        contactAt = now;
        if (ack) ackAt = now;
        nextCheck = now + day;
        misses = 0;
    }
    void joined(uint64_t now) {
        joinedAt = now;
        ackAt = 0;
        contact(now, false);
    }
    bool due(uint64_t now) const {
        return nextCheck && now >= nextCheck && !rejoinDue();
    }
    bool rejoinDue() const { return misses >= 3; }
    void complete(uint64_t now, bool probe, bool downlink, bool ack) {
        if (downlink || ack) contact(now, ack);
        else if (probe && due(now)) {
            ++misses;
            nextCheck = now + day;
        }
    }
};

#ifdef TAC_TEST_EU_JOIN_16DBM
extern LinkHealth linkHealth;
#endif
