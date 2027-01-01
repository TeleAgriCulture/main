#include <cassert>
#include <cstdio>
#include "tac_payload.h"
#include "layout_payload.h"

static void emit(const uint8_t *bytes, size_t count) {
    printf("[");
    for (size_t i = 0; i < count; ++i) printf("%s%u", i ? "," : "", unsigned(bytes[i]));
    puts("]");
}

int main() {
    Measurement m{};
    for (int type = VOLT; type <= FLAME_V; ++type) {
        LoraMessage message;
        m.valueOrder = static_cast<ValueOrder>(type);
        m.value = 42.25;
        assert(appendMeasurement(message, m));
        emit(message.getBytes(), message.getLength());
    }
    LoraMessage mixed;
    m.valueOrder = NOT;
    assert(!appendMeasurement(mixed, m));
    m.valueOrder = TEMP;
    m.value = NAN;
    assert(!appendMeasurement(mixed, m));
    m.repeated = true;
    m.value = -12.5;
    assert(appendMeasurement(mixed, m));
    m.index = 2;
    m.value = 0;
    assert(appendMeasurement(mixed, m));
    emit(mixed.getBytes(), mixed.getLength());

    const LayoutEntry entries[] = {{15, 118}, {8, 145}};
    uint8_t bytes[7];
    assert(!encodeLayout(bytes, 6, entries, 2, "2.00"));
    assert(encodeLayout(bytes, sizeof bytes, entries, 2, "2.00") == sizeof bytes);
    emit(bytes, sizeof bytes);
}
