#pragma once
/*
 * Sensor identity: which socket each reading comes from, the names readings
 * are sent under, and the layout message that tells the kits site what is
 * plugged in where.
 *
 * NAMES
 *   A value keeps its usual name (`temp`, `hum`) unless another configured
 *   part sends the same kind of value. Then every one of that kind carries
 *   its port: `temp_i76` (I2C address 0x76), `temp_ow1` (1-Wire socket 1).
 *   The old rule numbered repeats in read order (`temp`, `temp1`), so a part
 *   that failed one cycle shifted the others onto its name.
 *
 *   Whether a value repeats is decided from the CONFIGURED sockets, never
 *   from what was read this cycle, so a failed read cannot rename the rest.
 *
 *   Several readings of one kind from one socket (DS18B20 probes chained on
 *   one 1-Wire socket) are numbered in read order after the first: `temp`,
 *   `temp1`, `temp2` as before, or `temp_ow1`, `temp_ow1_2` with a port.
 *
 * PORT BYTE (shared with the kits site, KitLayoutParser::port)
 *   0x08-0x7F  an address on the I2C bus (Level sits at 0x78)
 *   0x80 + (connector << 4 | socket number, 1-based)
 *              connector 0 = ADC, 1 = ONE_WIRE, 2 = I2C_5V, 3 = EXTRA
 *   In names:  i76, a1, ow1, i5v, x1 (TTN_JS/ttn_encoder.js uses the same)
 *
 * LAYOUT
 *   One [sensor-id, port] pair per configured part; sensor-id is the
 *   `sensor-id` in proto_sensors (the SensorsImplemented value + 1).
 *   Wi-Fi: `_layout` in an upload. LoRa: its own uplink on fport 2, starting
 *   with the marker byte 0x4C. Sent after a power-on, after the sockets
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

#define LAYOUT_LORA_MARKER 0x4C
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

// `i76`, `a1`, `ow1`, `i5v`, `x1`; empty for no port.
static String portCode(uint8_t port)
{
    if (port == 0)
        return "";

    if (port < 0x80)
    {
        char hex[4];
        snprintf(hex, sizeof(hex), "%02x", port);
        return String("i") + hex;
    }

    const int number = port & 0x0f;
    switch ((port >> 4) & 0x07)
    {
    case PORT_ADC:
        return "a" + String(number);
    case PORT_ONE_WIRE:
        return "ow" + String(number);
    case PORT_I2C_5V:
        return "i5v";
    case PORT_EXTRA:
        return "x" + String(number);
    default:
        return "";
    }
}

// One name per kind of value for port-suffixed keys, so a key is the same
// whichever part sent it and whether it came over Wi-Fi or LoRa (the TTN
// decoder has the same table). Mostly the parts' own data_name.
static const char *keyBase(ValueOrder valueOrder)
{
    switch (valueOrder)
    {
    case VOLT: return "Battery";
    case TEMP: return "temp";
    case HUMIDITY: return "hum";
    case PRESSURE: return "press";
    case DISTANCE: return "height";
    case TDSv: return "TDS";
    case MOIS: return "mois";
    case LUX: return "lux";
    case AMBIENT: return "ambient";
    case H2v: return "H2";
    case COv: return "CO";
    case CO2v: return "co2";
    case NO2v: return "NO2";
    case NH3v: return "NH3";
    case C4H10v: return "C4H10";
    case C3H8v: return "C3H8";
    case CH4v: return "CH4";
    case C2H5OHv: return "C2H5OH";
    case ALTITUDE: return "alt";
    case MV: return "ORP";
    case MGL: return "DO";
    case MSCM: return "EC";
    case PH: return "PH";
    case DBA: return "Sound lvl";
    case DEPTH: return "Pressure lvl";
    case UV_I: return "UV Int.";
    case RGB: return "LED";
    case ANGLE: return "angle";
    case KOHM: return "resist";
    case RED_v: return "red";
    case GREEN_v: return "green";
    case BLUE_v: return "blue";
    case CLEAR_v: return "clear";
    case DIRECTION: return "wind_dir";
    case SPEED: return "wind_spd";
    case BPM: return "BPM";
    case ACC_X: return "acc_x";
    case ACC_Y: return "acc_y";
    case ACC_Z: return "acc_z";
    case FLAME_V: return "flame";
    default: return nullptr;
    }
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

// The kinds of value two or more configured parts send.
static void repeatedValueOrders(bool repeated[FLAME_V + 1])
{
    uint8_t count[FLAME_V + 1] = {0};
    LayoutEntry entries[LAYOUT_MAX_ENTRIES];
    const size_t n = configuredLayout(entries);

    for (size_t e = 0; e < n; e++)
    {
        const Sensor &part = allSensors[entries[e].id - 1];
        for (int m = 0; m < part.returnCount && m < MEASURMENT_NUM; m++)
        {
            const int valueOrder = part.measurements[m].valueOrder;
            if (valueOrder >= 0 && valueOrder <= FLAME_V && count[valueOrder] < 255)
                count[valueOrder]++;
        }
    }

    for (int v = 0; v <= FLAME_V; v++)
        repeated[v] = count[v] > 1;
}

// Replaces the read-order numbering: a repeated kind of value carries its
// port. Readings that still share a name (several probes on one socket) are
// numbered after the first, in read order.
void applyPortNames(std::vector<Sensor> &readings)
{
    bool repeated[FLAME_V + 1];
    repeatedValueOrders(repeated);
    std::vector<String> seen;

    for (Sensor &sensor : readings)
    {
        for (int m = 0; m < sensor.returnCount && m < MEASURMENT_NUM; m++)
        {
            Measurement &measurement = sensor.measurements[m];
            const int valueOrder = measurement.valueOrder;
            const char *base = (valueOrder >= 0 && valueOrder <= FLAME_V)
                                   ? keyBase((ValueOrder)valueOrder)
                                   : nullptr;

            measurement.withPort = false;
            if (base && repeated[valueOrder] && sensor.port != 0)
            {
                measurement.data_name = String(base) + "_" + portCode(sensor.port);
                measurement.withPort = true;
            }

            const String name = measurement.data_name;
            int before = 0;
            for (const String &other : seen)
                if (other == name)
                    before++;
            seen.push_back(name);

            // Same numbering as the TTN decoder: temp, temp1 / temp_ow1, temp_ow1_2.
            if (before > 0)
                measurement.data_name = measurement.withPort
                                            ? name + "_" + String(before + 1)
                                            : name + String(before);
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

// JSON capacity addLayoutIfDue() can need.
static size_t layoutJsonCapacity()
{
    return JSON_OBJECT_SIZE(2) + JSON_ARRAY_SIZE(LAYOUT_MAX_ENTRIES) +
           LAYOUT_MAX_ENTRIES * JSON_ARRAY_SIZE(2) + 32;
}

// The LoRa layout uplink when one is due: marker, then [id, port] pairs (just
// the marker when nothing is set up). Called once per readings upload.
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
    if (capacity < 1 + 2 * n)
        return 0;

    size_t length = 0;
    buffer[length++] = LAYOUT_LORA_MARKER;
    for (size_t i = 0; i < n; i++)
    {
        buffer[length++] = entries[i].id;
        buffer[length++] = entries[i].port;
    }
    return length;
}
