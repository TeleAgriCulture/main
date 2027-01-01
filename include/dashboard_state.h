#pragma once
#include <Arduino.h>

// Written by the main loop, including synchronous LMIC callbacks.
// Keep only explicitly selected telemetry. Never copy serial output or keys.
struct DashboardState {
    struct Event {
        uint32_t at;
        const char *type;
        char message[64];
    };
    static constexpr unsigned capacity = 50;
    Event events[capacity];
    uint32_t count = 0, samples = 0, sampledAt = 0;
    uint32_t writes = 0, writeErrors = 0, writtenAt = 0;
    uint64_t cardBytes = 0, totalBytes = 0, usedBytes = 0;
    const char *card = "Waiting";
    int http = 0;
    uint32_t successes = 0, failures = 0, postedAt = 0;
    bool radioMissing = false, stalled = false, ack = false, layout = false;
    uint32_t freq = 0, sent = 0, sentAt = 0, downlinks = 0, frame = 0;
    int dr = 0, power = 0, rssi = 0;
    float snr = 0;

    void log(const char *type, const char *format, ...) {
        Event &e = events[count++ % capacity];
        e.at = millis();
        e.type = type;
        va_list args;
        va_start(args, format);
        vsnprintf(e.message, sizeof(e.message), format, args);
        va_end(args);
    }
    // Called just before radio RX. No formatting, allocation or I/O here.
    void rxWindow(bool second) {
        Event &e = events[count++ % capacity];
        e.at = millis();
        e.type = second ? "RX2" : "RX1";
        memcpy(e.message, "Receive window", sizeof("Receive window"));
    }
    void sample() {
        sampledAt = millis();
        ++samples;
        log("DATA", "Sensors sampled");
    }
    void sd(const char *result, bool ok = false) {
        card = result;
        if (ok) {
            ++writes;
            writtenAt = millis();
        } else ++writeErrors;
        log(ok ? "SD" : "WARN", "%s", ok ? "SD record saved" : result);
    }
    void post(int code) {
        http = code;
        bool ok = code >= 200 && code < 300;
        if (ok) {
            ++successes;
            postedAt = millis();
        } else ++failures;
        log(ok ? "HTTP" : "WARN", "Upload result %d", code);
    }
};
extern DashboardState dashboard;
