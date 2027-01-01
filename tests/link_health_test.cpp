#include "../lib/lora_TAC/src/link_health.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

int main() {
    static_assert(std::is_trivial<LinkHealth>::value, "RTC state must survive sleep");
    constexpr uint64_t day = LinkHealth::day;
    constexpr uint64_t start = 12345678;
    LinkHealth h = {};
    assert(!h.due(10 * day));
    h.joined(start);
    assert(!h.due(start + day - 1));
    assert(h.due(start + day));
    // Unconfirmed readings and layout frames never count as missed checks.
    h.complete(start + day, false, false, false);
    assert(h.due(start + day) && !h.misses);
    h.complete(start + day, true, false, false);
    assert(h.misses == 1 && !h.due(start + 2 * day - 1));
    h.complete(start + day, true, false, false);
    assert(h.misses == 1);
    h.complete(start + 2 * day, true, false, false);
    assert(h.misses == 2 && !h.rejoinDue());
    h.complete(start + 2 * day + 1, false, true, false);
    assert(!h.misses && !h.due(start + 3 * day));
    h.complete(start + 4 * day, true, true, false);
    assert(!h.misses && !h.ackAt);
    h.complete(start + 5 * day, true, false, true);
    assert(h.ackAt == start + 5 * day && !h.misses);
    // Simulate 10-minute wakes, restoring only the RTC snapshot each time.
    unsigned checks = 0;
    for (unsigned i = 1; i <= 3 * 144; ++i) {
        const auto now = start + 5 * day + i * day / 144;
        LinkHealth wake = h;
        const bool probe = wake.due(now);
        if (probe) ++checks;
        wake.complete(now, probe, false, false);
        assert(wake.misses == i / 144);
        assert(wake.rejoinDue() == (i == 3 * 144));
        h = wake;
    }
    assert(checks == 3 && !h.due(start + 10 * day));
    ++h.rejoins;
    h.joined(start + 10 * day);
    assert(!h.rejoinDue() && h.rejoins == 1 && !h.ackAt);
    assert(!h.due(start + 10 * day) && h.due(start + 11 * day));
    // A year of 10-minute wakes with one acknowledged probe per day.
    checks = 0;
    for (unsigned i = 1; i <= 365 * 144; ++i) {
        const auto now = start + 10 * day + i * day / 144;
        const bool probe = h.due(now);
        if (probe) ++checks;
        h.complete(now, probe, probe, probe);
        assert(!h.rejoinDue());
    }
    assert(checks == 365 && h.ackAt == start + 375 * day);
    puts("Link health tests passed");
}
