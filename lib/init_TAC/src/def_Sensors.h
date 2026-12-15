#pragma once
#include <Arduino.h>

// Sensor settings
#define SENSORS_NUM 33
#define MEASURMENT_NUM 8
#define MAX_I2C_ADDRESSES 4
#define JSON_BUFFER 19000 // proto_sensors JSON (incl. copied strings) for all SENSORS_NUM prototypes

// ---- Classes and Enum ---- //

enum class ConnectorType : uint8_t {
  I2C, ONE_WIRE, ADC, I2C_5V, SPI_CON, EXTRA
};

enum ValueOrder {
  NOT = -1, VOLT, TEMP, HUMIDITY, PRESSURE, DISTANCE,
  TDSv, MOIS, LUX, AMBIENT, H2v, COv, CO2v, NO2v,
  NH3v, C4H10v, C3H8v, CH4v, C2H5OHv, ALTITUDE,
  MV, MGL, MSCM, PH, DBA, DEPTH, UV_I, RGB, ANGLE, KOHM,
  RED_v, GREEN_v, BLUE_v, CLEAR_v,
  DIRECTION, SPEED, BPM,
  ACC_X, ACC_Y, ACC_Z,
  FLAME_V // DFR flame: was sent as VOLT, which LoRa decoded as Battery
};

enum SensorsImplemented {
  NO = -1, BMP_280, LEVEL, VEML7700, TDS, CAP_SOIL,
  CAP_GROOVE, DHT_22, DS18B20, MULTIGAS, MULTIGAS_V1,
  RTCDS3231, BATTERY, WS2812, SERVO, BME_280, ADS1115,
  SOUND, PRE_LVL, UV_DFR, LIGHT_DFR, DFR_LM35,
  DFR_FLAME, DHT_11, BMP_680, BH_1750, SHT_21, LTR_390,
  BH_1745, SPF_WINDVANE, SPF_ANEMOMETER, HEART_RATE, LIS331HH,
  SCD4X
};

class Measurement {
public:
  double value;
  ValueOrder valueOrder;
  String unit;
  String data_name;
  // Its number among the values of its kind (0 for the first): `temp1` is
  // index 1. Set by applyStableNames (sensor_identity.hpp).
  uint8_t index = 0;
  // Another configured part sends the same kind of value: LoRa then sends
  // the index after the type byte, so the decoder names it the same way.
  bool repeated = false;
};

class Sensor {
public:
  SensorsImplemented sensor_id;
  String sensor_name;
  String con_typ;
  int returnCount;
  Measurement measurements[8];
  int addr_num;
  String possible_i2c_add[4];
  // Where this reading came from, as a layout port byte (sensor_identity.hpp):
  // an I2C address, or 0x80 + (connector << 4 | socket number). 0 = none.
  uint8_t port;

  Sensor();
  Sensor(const Sensor &s);
};

// Funktionen
ValueOrder getValueOrderFromString(String str);

// Proto JSON
extern const char *proto_sensors;
