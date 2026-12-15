#pragma once
/*
 * Sensor identity: which socket each reading comes from, the names readings
 * are sent under, and the layout message that tells the kits site what is
 * plugged in where.
 *
 * NAMES
 *   Today's keys, made stable. A value keeps its usual name (`temp`, `hum`);
 *   when more than one configured part sends the same kind, the repeats are
 *   numbered as the firmware always has: `temp`, `temp1`, `temp2`, in read
 *   order (battery, I2C, 1-Wire, analog, I2C 5V, extra). The numbers now
 *   come from the CONFIGURED sockets, not from what read this cycle, so a
 *   part that fails one cycle no longer moves the others onto its name.
 *
 * PORT BYTE (shared with the kits site, KitLayoutParser::port)
 *   0x08-0x7F  an address on the I2C bus (Level sits at 0x78)
 *   0x80 + (connector << 4 | socket number, 1-based)
 *              connector 0 = ADC, 1 = ONE_WIRE, 2 = I2C_5V, 3 = EXTRA
 *   Used in the layout only: keys never carry it.
 *
 * LAYOUT
 *   One [sensor-id, port] pair per configured part; sensor-id is the
 *   `sensor-id` in proto_sensors (the SensorsImplemented value + 1).
 *   Wi-Fi: `_layout` in an upload. LoRa: its own uplink on fport 2: the
 *   marker byte 0x4D, the firmware version as two bytes (major, minor), then
 *   the pairs. (Earlier test builds sent 0x4C and the pairs, with no version; the
 *   site reads both.) Sent after a power-on, after the sockets
 *   change, when the site asks for it (Wi-Fi, `X-Layout: wanted`), and once a
 *   day on LoRa, whose uplinks are unconfirmed and may be lost. A board with
 *   nothing set up sends an empty layout, so the site does not keep the old one.
 *
 * Included once, from sensor_Read.hpp.
 */

#include <Arduino.h>
#include <ArduinoJson.h>
#include <time.h>
#include <vector>

#include <init_Board.h>

#define LAYOUT_LORA_MARKER 0x4D
// Marker plus the two version bytes.
#define LAYOUT_LORA_HEADER 3
#define LAYOUT_MAX_ENTRIES (I2C_NUM + ADC_NUM + ONEWIRE_NUM + I2C_5V_NUM + EXTRA_NUM)

// A clock reading before 2024-01-01 means the clock has not been set yet.
#define LAYOUT_CLOCK_SET_AFTER 1704067200L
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

// What was last sent, kept through deep sleep. Zero after a power-on, so the
// layout goes out with the first upload.
RTC_DATA_ATTR uint32_t rtcLayoutHash = 0;
RTC_DATA_ATTR bool rtcLayoutWanted = false;
RTC_DATA_ATTR time_t rtcLayoutSentAt = 0;
// LoRa uploads since the layout was last sent: the daily resend's measure
// when the clock is not set.
RTC_DATA_ATTR uint32_t rtcLayoutUploadsSince = 0;

// The port of the connector being read; stamped on each reading by pushReading().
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

    // A port byte holds an I2C address from 0x08 to 0x7F only (the site and
    // the TTN decoder refuse the rest): any other address gets no port.
    return (value >= 0x08 && value <= 0x7F) ? (uint8_t)value : 0;
}

static void pushReading(Sensor &sensor)
{
    sensor.port = g_readPort;
    sensorVector.push_back(sensor);
}

// Every configured part with its port, in socket-table order.
static size_t configuredLayout(LayoutEntry out[LAYOUT_MAX_ENTRIES])
{
    size_t n = 0;

    for (int j = 0; j < I2C_NUM; j++)
    {
        const uint8_t address = i2cAddressOf(I2C_con_table[j]);
        if (address != 0)
            out[n++] = {(uint8_t)(I2C_con_table[j].sensorIndex + 1), address};
    }
    for (int i = 0; i < ADC_NUM; i++)
        if (ADC_con_table[i] >= 0)
            out[n++] = {(uint8_t)(ADC_con_table[i] + 1), socketPort(PORT_ADC, i + 1)};
    for (int i = 0; i < ONEWIRE_NUM; i++)
        if (OneWire_con_table[i] >= 0)
            out[n++] = {(uint8_t)(OneWire_con_table[i] + 1), socketPort(PORT_ONE_WIRE, i + 1)};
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

// The sockets in the order the board reads them (readSensors): I2C, 1-Wire,
// analog, I2C 5V, extra. The battery, with no socket, is read before all of
// them. Names are numbered in this order, as the old firmware did.
static size_t socketsInReadOrder(LayoutEntry out[LAYOUT_MAX_ENTRIES])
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

// The kind a reading is counted as. Flame was sent as VOLT before it had a
// kind of its own; it counts as itself now (see the README).
static int nameKind(const Measurement &measurement)
{
    const int kind = measurement.valueOrder;
    return (kind >= 0 && kind <= FLAME_V) ? kind : -1;
}

// How many readings this cycle came from `port`, at least 1: a 1-Wire
// socket can carry several chained DS18B20 probes.
static int readingsFrom(const std::vector<Sensor> &readings, uint8_t port)
{
    int n = 0;
    for (const Sensor &sensor : readings)
        if (sensor.port == port)
            n++;
    return n > 0 ? n : 1;
}

/*
 * Names repeats exactly as the old firmware did (`temp`, `temp1`, `temp2`:
 * the n-th value of a kind, counted in read order, gets n - 1 appended), but
 * counts over the CONFIGURED sockets rather than over the readings that
 * arrived. A part that fails one cycle keeps its number for when it returns,
 * and the others keep theirs: before, they moved up onto its name.
 *
 * A board whose parts all read sends exactly the keys it always has.
 * Measurement::index is the number (0 for the first of a kind), and
 * Measurement::repeated says whether another value of its kind is
 * configured, for LoRa.
 */
void applyStableNames(std::vector<Sensor> &readings)
{
    LayoutEntry sockets[LAYOUT_MAX_ENTRIES];
    const size_t nSockets = socketsInReadOrder(sockets);

    // count[kind]: values of that kind before the socket being numbered.
    int count[FLAME_V + 1] = {0};
    int before[LAYOUT_MAX_ENTRIES][FLAME_V + 1];

    // The battery comes first, as it is read first.
    for (const Sensor &sensor : readings)
        if (sensor.port == 0)
            for (int m = 0; m < sensor.returnCount && m < MEASURMENT_NUM; m++)
                if (nameKind(sensor.measurements[m]) >= 0)
                    count[nameKind(sensor.measurements[m])]++;

    for (size_t s = 0; s < nSockets; s++)
    {
        memcpy(before[s], count, sizeof(count));
        const Sensor &part = allSensors[sockets[s].id - 1];
        // Each reading from this socket (chained probes) counts its values.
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

        // The how-many-th reading from this socket (chained probes).
        const int copy = s >= 0 ? seenOnPort[s]++ : 0;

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
                // Values of this kind before this socket, then those of the
                // earlier readings from it, then the earlier slots of this one.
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

    // No clock: count uploads, one per upload interval. Counted by
    // loraLayoutIfDue(), so boards that stay awake count too.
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

// Adds `_layout` to a Wi-Fi upload when it is due; returns the layout's hash,
// or 0 when none was added.
uint32_t addLayoutIfDue(JsonDocument &doc)
{
    LayoutEntry entries[LAYOUT_MAX_ENTRIES];
    const size_t n = configuredLayout(entries);
    const uint32_t hash = layoutHash(entries, n);

    // An empty list is sent too: it tells the site the parts were removed.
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

// One number of a "major.minor" version string, read at compile time.
static constexpr unsigned versionNumber(const char *s, unsigned value = 0)
{
    return (*s >= '0' && *s <= '9') ? versionNumber(s + 1, value * 10 + (*s - '0')) : value;
}
static constexpr const char *afterDot(const char *s)
{
    return *s == '\0' ? s : (*s == '.' ? s + 1 : afterDot(s + 1));
}
// Whether s is digits, one dot, exactly two digits ("1.98", "2.00").
static constexpr bool versionDigit(char c)
{
    return c >= '0' && c <= '9';
}
static constexpr bool versionForm(const char *s, bool any = false)
{
    return versionDigit(*s) ? versionForm(s + 1, true)
                       : (*s == '.' && any && versionDigit(s[1]) && versionDigit(s[2]) && s[3] == '\0');
}
static_assert(versionForm(TAC_VERSION) && versionNumber(TAC_VERSION) < 256,
              "TAC_VERSION must be major.minor with a two-digit minor (1.98, 2.00), major 0-255");

// JSON capacity addLayoutIfDue() can need.
static size_t layoutJsonCapacity()
{
    return JSON_OBJECT_SIZE(2) + JSON_ARRAY_SIZE(LAYOUT_MAX_ENTRIES) +
           LAYOUT_MAX_ENTRIES * JSON_ARRAY_SIZE(2) + 32;
}

// The LoRa layout uplink when one is due: marker, version (major, minor), then
// [id, port] pairs (no pairs when nothing is set up). Called once per readings
// upload.
// Returns its length (0 when not due) and the hash to mark once it is sent.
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

    size_t length = 0;
    buffer[length++] = LAYOUT_LORA_MARKER;
    buffer[length++] = (uint8_t)versionNumber(TAC_VERSION);
    buffer[length++] = (uint8_t)versionNumber(afterDot(TAC_VERSION));
    for (size_t i = 0; i < n; i++)
    {
        buffer[length++] = entries[i].id;
        buffer[length++] = entries[i].port;
    }
    return length;
}
