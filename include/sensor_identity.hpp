#pragma once
/*
 * Sensor identity: stable reading names and the layout message.
 *
 * Names: repeats of a kind are numbered as before (temp, temp1, temp2), but
 * counted over the configured sockets instead of the readings that arrived,
 * so a part that fails one cycle does not move the others onto its name.
 *
 * Port byte: 0x08-0x7F is an I2C address, 0x80 + (connector << 4 | socket)
 * a numbered socket (connector 0 = ADC, 1 = 1-Wire, 2 = I2C 5V, 3 = extra).
 *
 * Layout: one [sensor-id, port] pair per configured part. Wi-Fi sends it as
 * `_layout` in an upload, LoRa as its own uplink on fport 2 (0x4D, version
 * major, minor, then the pairs). See Docu/API.md.
 *
 * Included once, from sensor_Read.hpp.
 */

#include <Arduino.h>
#include <ArduinoJson.h>
#include <time.h>
#include <vector>

#include <init_Board.h>

#define LAYOUT_LORA_MARKER 0x4D
#define LAYOUT_LORA_HEADER 3 // marker, version major, minor
#define LAYOUT_MAX_ENTRIES (I2C_NUM + ADC_NUM + ONEWIRE_NUM + I2C_5V_NUM + EXTRA_NUM)

#define LAYOUT_CLOCK_SET_AFTER 1704067200L // 2024-01-01: earlier means clock not set
#define LAYOUT_LORA_RESEND_SECONDS 86400L

enum PortConnector : uint8_t
{
    PORT_ADC = 0,
    PORT_ONE_WIRE = 1,
    PORT_I2C_5V = 2,
    PORT_EXTRA = 3
};

struct LayoutEntry
{
    uint8_t id;
    uint8_t port;
};

// Kept through deep sleep. Zero after power-on, so the layout goes out first.
RTC_DATA_ATTR uint32_t rtcLayoutHash = 0;
RTC_DATA_ATTR bool rtcLayoutWanted = false;
RTC_DATA_ATTR time_t rtcLayoutSentAt = 0;
RTC_DATA_ATTR uint32_t rtcLayoutUploadsSince = 0; // daily resend without a clock

// Port of the connector being read, stamped on each reading by pushReading().
uint8_t g_readPort = 0;

static inline uint8_t socketPort(PortConnector connector, int number)
{
    return 0x80 | ((uint8_t)connector << 4) | (uint8_t)(number & 0x0f);
}

static uint8_t i2cAddressOf(const I2CConnectorConf &conf)
{
    if (conf.sensorIndex < 0 || conf.sensorIndex >= SENSORS_NUM ||
        conf.addrIndex < 0 || conf.addrIndex >= MAX_I2C_ADDRESSES)
        return 0;

    const String &address = allSensors[conf.sensorIndex].possible_i2c_add[conf.addrIndex];
    const long value = strtol(address.c_str(), NULL, 0);

    // Only 0x08-0x7F fit in a port byte.
    return (value >= 0x08 && value <= 0x7F) ? (uint8_t)value : 0;
}

static void pushReading(Sensor &sensor)
{
    sensor.port = g_readPort;
    sensorVector.push_back(sensor);
}

// Every configured part with its port, in the order sensorRead() reads them:
// I2C, 1-Wire, ADC, I2C 5V, extra (the battery has no socket and comes first).
static size_t configuredLayout(LayoutEntry out[LAYOUT_MAX_ENTRIES])
{
    size_t n = 0;

    for (int j = 0; j < I2C_NUM; j++)
    {
        const uint8_t address = i2cAddressOf(I2C_con_table[j]);
        if (address != 0)
            out[n++] = {(uint8_t)(I2C_con_table[j].sensorIndex + 1), address};
    }
    for (int i = 0; i < ONEWIRE_NUM; i++)
        if (OneWire_con_table[i] >= 0)
            out[n++] = {(uint8_t)(OneWire_con_table[i] + 1), socketPort(PORT_ONE_WIRE, i + 1)};
    for (int i = 0; i < ADC_NUM; i++)
        if (ADC_con_table[i] >= 0)
            out[n++] = {(uint8_t)(ADC_con_table[i] + 1), socketPort(PORT_ADC, i + 1)};
    for (int i = 0; i < I2C_5V_NUM; i++)
        if (I2C_5V_con_table[i].sensorIndex >= 0)
            out[n++] = {(uint8_t)(I2C_5V_con_table[i].sensorIndex + 1), socketPort(PORT_I2C_5V, i + 1)};
    for (int i = 0; i < EXTRA_NUM; i++)
        if (EXTRA_con_table[i] >= 0)
            out[n++] = {(uint8_t)(EXTRA_con_table[i] + 1), socketPort(PORT_EXTRA, i + 1)};

    return n;
}

// FNV-1a over the entries: changes whenever a part or a port changes.
static uint32_t layoutHash(const LayoutEntry entries[], size_t n)
{
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < n; i++)
    {
        hash = (hash ^ entries[i].id) * 16777619u;
        hash = (hash ^ entries[i].port) * 16777619u;
    }
    return hash;
}

static int nameKind(const Measurement &measurement)
{
    const int kind = measurement.valueOrder;
    return (kind >= 0 && kind <= FLAME_V) ? kind : -1;
}

// Readings from `port` this cycle, at least 1 (chained DS18B20s share a socket).
static int readingsFrom(const std::vector<Sensor> &readings, uint8_t port)
{
    int n = 0;
    for (const Sensor &sensor : readings)
        if (sensor.port == port)
            n++;
    return n > 0 ? n : 1;
}

// Replaces updateDataNames(). Sets data_name, index and repeated.
void applyStableNames(std::vector<Sensor> &readings)
{
    LayoutEntry sockets[LAYOUT_MAX_ENTRIES];
    const size_t nSockets = configuredLayout(sockets);

    // count[kind]: values of that kind before the socket being numbered.
    int count[FLAME_V + 1] = {0};
    int before[LAYOUT_MAX_ENTRIES][FLAME_V + 1];

    // Battery first, as it is read first.
    for (const Sensor &sensor : readings)
        if (sensor.port == 0)
            for (int m = 0; m < sensor.returnCount && m < MEASURMENT_NUM; m++)
                if (nameKind(sensor.measurements[m]) >= 0)
                    count[nameKind(sensor.measurements[m])]++;

    for (size_t s = 0; s < nSockets; s++)
    {
        memcpy(before[s], count, sizeof(count));
        const Sensor &part = allSensors[sockets[s].id - 1];
        const int copies = readingsFrom(readings, sockets[s].port);
        for (int c = 0; c < copies; c++)
            for (int m = 0; m < part.returnCount && m < MEASURMENT_NUM; m++)
                if (nameKind(part.measurements[m]) >= 0)
                    count[nameKind(part.measurements[m])]++;
    }

    // count[] now holds each kind's total: more than one means repeated.
    int seenBattery[FLAME_V + 1] = {0};
    int seenOnPort[LAYOUT_MAX_ENTRIES] = {0};

    for (Sensor &sensor : readings)
    {
        int s = -1;
        for (size_t i = 0; i < nSockets; i++)
            if (sensor.port != 0 && sockets[i].port == sensor.port)
                s = (int)i;

        const int copy = s >= 0 ? seenOnPort[s]++ : 0; // which chained probe

        for (int m = 0; m < sensor.returnCount && m < MEASURMENT_NUM; m++)
        {
            Measurement &measurement = sensor.measurements[m];
            const int kind = nameKind(measurement);
            measurement.index = 0;
            measurement.repeated = false;
            if (kind < 0)
                continue;

            int index;
            if (s >= 0)
            {
                int earlierSlots = 0;
                for (int k = 0; k < m; k++)
                    if (nameKind(sensor.measurements[k]) == kind)
                        earlierSlots++;
                int perCopy = 0;
                for (int k = 0; k < sensor.returnCount && k < MEASURMENT_NUM; k++)
                    if (nameKind(sensor.measurements[k]) == kind)
                        perCopy++;
                index = before[s][kind] + copy * perCopy + earlierSlots;
            }
            else
            {
                index = seenBattery[kind]++;
            }

            measurement.index = (uint8_t)min(index, 255);
            measurement.repeated = count[kind] > 1;
            if (index > 0)
                measurement.data_name += String(index);
        }
    }
}

static bool layoutChanged(uint32_t hash)
{
    return hash != rtcLayoutHash;
}

static bool layoutDayElapsed()
{
    const time_t now = time(nullptr);
    if (now > LAYOUT_CLOCK_SET_AFTER && rtcLayoutSentAt > LAYOUT_CLOCK_SET_AFTER)
        return now - rtcLayoutSentAt >= LAYOUT_LORA_RESEND_SECONDS;

    // No clock: count uploads instead.
    const uint32_t perDay = upload_interval > 0 ? max(1, 1440 / upload_interval) : 1;
    return rtcLayoutUploadsSince >= perDay;
}

void markLayoutSent(uint32_t hash)
{
    rtcLayoutHash = hash;
    rtcLayoutWanted = false;
    rtcLayoutSentAt = time(nullptr);
    rtcLayoutUploadsSince = 0;
}

// Adds `_layout` to a Wi-Fi upload when due. Returns its hash, 0 if not added.
uint32_t addLayoutIfDue(JsonDocument &doc)
{
    LayoutEntry entries[LAYOUT_MAX_ENTRIES];
    const size_t n = configuredLayout(entries);
    const uint32_t hash = layoutHash(entries, n);

    // An empty list is sent too, so the site drops the old one.
    if (!(layoutChanged(hash) || rtcLayoutWanted))
        return 0;

    JsonObject layout = doc.createNestedObject("_layout");
    layout["fw"] = TAC_VERSION;
    JsonArray sensors = layout.createNestedArray("sensors");
    for (size_t i = 0; i < n; i++)
    {
        JsonArray pair = sensors.createNestedArray();
        pair.add(entries[i].id);
        pair.add(entries[i].port);
    }

    LOGI("layout: %u part(s) added to this upload", (unsigned)n);
    return hash;
}

static size_t layoutJsonCapacity()
{
    return JSON_OBJECT_SIZE(2) + JSON_ARRAY_SIZE(LAYOUT_MAX_ENTRIES) +
           LAYOUT_MAX_ENTRIES * JSON_ARRAY_SIZE(2) + 32;
}

// Fills `buffer` with the LoRa layout uplink when due. Returns its length
// (0 if not due) and the hash to pass to markLayoutSent() once sent.
size_t loraLayoutIfDue(uint8_t *buffer, size_t capacity, uint32_t &hash)
{
    LayoutEntry entries[LAYOUT_MAX_ENTRIES];
    const size_t n = configuredLayout(entries);
    hash = layoutHash(entries, n);

    if (rtcLayoutUploadsSince < UINT32_MAX)
        rtcLayoutUploadsSince++;

    if (!(layoutChanged(hash) || layoutDayElapsed()))
        return 0;
    if (capacity < LAYOUT_LORA_HEADER + 2 * n)
        return 0;

    unsigned major = 0, minor = 0; // TAC_VERSION is "major.minor", e.g. "2.00"
    sscanf(TAC_VERSION, "%u.%u", &major, &minor);

    size_t length = 0;
    buffer[length++] = LAYOUT_LORA_MARKER;
    buffer[length++] = (uint8_t)major;
    buffer[length++] = (uint8_t)minor;
    for (size_t i = 0; i < n; i++)
    {
        buffer[length++] = entries[i].id;
        buffer[length++] = entries[i].port;
    }
    return length;
}
