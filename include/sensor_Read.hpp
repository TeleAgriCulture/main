/*\
 *
 * TeleAgriCulture Board Sensor Read
 *
 * Copyright (c) 2025 artdanion
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 *
\*/

#pragma once

#undef LOG_TAG
#define LOG_TAG "SENSOR"

#include <Arduino.h>
#include <cal_values.h>
#include <esp_adc_cal.h>
#include <soc/adc_channel.h>
#include <unordered_map>
#include <map>

#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_BME680.h>
#include <Adafruit_ADS1X15.h>
#include "Adafruit_VEML7700.h"
#include <LTR390.h>
#include <SHT2x.h>
#include <SensirionI2cScd4x.h>
#include <Multichannel_Gas_GMXXX.h>
#include <MiCS6814-I2C.h>
#include <DHT.h>
#include <OneWire.h>
#include "OneWireNg_CurrentPlatform.h"
#include "drivers/DSTherm.h"
#include "utils/Placeholder.h"
#include <GravityTDS.h>
#include <pulse_sensor.hpp> // PulseSensor beat detection (continuous sampling task, LIVE mode)

#define SPF_ANEMOMETER_MEASURE_INTERVAL 5000  // ms measurement window
#define SPF_ANEMOMETER_KMH_PER_HERTZ    2.4f  // km/h per Hz (SparkFun Weather Meter Kit)
#define SPF_WINDVANE_NUM_ANGLES         16
#define SPF_WINDVANE_DEGREES_PER_STEP   22.5f

#define VREF 3.3 // analog reference voltage(Volt) of the ADC
#define ADC_RES 4095
#define DHTTYPE1 DHT22
#define DHTTYPE2 DHT11

#define SEALEVELPRESSURE_HPA (1013.25)
#define RANGE 5000            // Depth measuring range 5000mm (for water)
#define CURRENT_INIT 4.00     // Current @ 0mm (uint: mA)
#define DENSITY_WATER 1       // Pure water density normalized to 1
#define DENSITY_GASOLINE 0.74 // Gasoline density

// ----- Sensor section ----- //

/*

        TODO: optimizing the read process ... mostly timing stuff

        TODO: implementing sensor_Calibrate ... just a few have to be calibrated

*/

// flag for saving Connector data
bool shouldSaveConfig = false;
extern bool newSensorDataAvailable;

// ----- Sensor section ----- //

GAS_GMXXX<TwoWire> gas;
MiCS6814 multiGasV1;

float temperature = 22, tdsValue = 0;

bool parseI2CAddress(const String &addressString, uint8_t *addressValue);
void readI2C_Connectors();
void readADC_Connectors();
void readOneWire_Connectors();
void readI2C_5V_Connector();
void readSPI_Connector();
void readEXTRA_Connectors();
void updateDataNames(std::vector<Sensor> &sensorVector);
float mapfloat(float x, float in_min, float in_max, float out_min, float out_max);

// LevelSensor
#define NO_TOUCH 0xFE
#define THRESHOLD 100
#define ATTINY1_HIGH_ADDR 0x78
#define ATTINY2_LOW_ADDR 0x77
unsigned char low_data[8] = {0};
unsigned char high_data[12] = {0};
void getHigh12SectionValue(void);
void getLow8SectionValue(void);
// Levelsensor

// TDS Sensor
#define SCOUNT 30 // sum of sample point
int getMedianNum(int bArray[], int iFilterLen);
// TDS Sensor

// OneWireNG
static bool printId(const OneWireNg::Id &id);
static void printScratchpad(const DSTherm::Scratchpad &scrpd);
// OneWireNg

// DO saturation table: index = temperature in °C (0..40)
const uint16_t DO_Table[41] = {
    14460, 14220, 13820, 13440, 13090, 12740, 12420, 12110, 11810, 11530,
    11260, 11010, 10770, 10530, 10300, 10080, 9860, 9660, 9460, 9270,
    9080, 8900, 8730, 8570, 8410, 8250, 8110, 7960, 7820, 7690,
    7560, 7430, 7300, 7180, 7070, 6950, 6840, 6730, 6630, 6530, 6410};

// EC constants (probe geometry, not user-calibrated)
#define RES2  820.0f
#define ECREF 200.0f

// Returns true if any active measurement slot (0..returnCount-1) holds NaN
static bool hasNaN(const Sensor &s) {
    int n = (s.returnCount > 0) ? s.returnCount : 1;
    for (int i = 0; i < n; i++)
        if (isnan((float)s.measurements[i].value)) return true;
    return false;
}

void sensorRead()
{
    LOGI("=== Sensor Read start ===");
    digitalWrite(LED, HIGH);
    pinMode(SW_3V3, OUTPUT);
    pinMode(SW_5V, OUTPUT);

    digitalWrite(SW_3V3, HIGH);
    digitalWrite(SW_5V, HIGH);
   
    sensorVector.clear();

    Wire.setPins(I2C_SDA, I2C_SCL);

    if (I2C_5V_con_table[0].sensorIndex == MULTIGAS_V1)
    {
        // MiCS6814 multiGasV1;
        String addrStr = allSensors[MULTIGAS_V1].possible_i2c_add[I2C_5V_con_table[0].addrIndex];
        uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

        if (multiGasV1.begin(addr) == true)
        {
            // Turn heater element on
            multiGasV1.powerOn();
            if (!forceConfig)
                delay(20000); // heat up 20sek
        }
        else
        {
            // Print error message on failed connection
            Serial.println("MultiChannel Gas Sensor V1 not found on this address");
        }
    }

    if (!forceConfig)
    {
        Sensor newSensor = allSensors[BATTERY];
        newSensor.measurements->value = getBatteryVoltage();
        LOGD("Battery: %.2f V", (float)newSensor.measurements->value);
        if (!hasNaN(newSensor))
            sensorVector.push_back(newSensor);

        // Serial.println("\nSensorRead.....");
        DEBUG_PRINT("Sensor Read ....");
        readI2C_Connectors();      // BMP/BME temperature feeds compensation first
        readOneWire_Connectors();  // DS18B20 overrides temperature (better for water probes)
        readADC_Connectors();      // TDS/EC/DO now uses best available temperature
        readI2C_5V_Connector();
        readEXTRA_Connectors();
    }
    // digitalWrite(SW_3V3, LOW);
    digitalWrite(SW_5V, LOW);
    digitalWrite(LED, LOW);

    updateDataNames(sensorVector); // adding # to sensor data_name (e.g. temp, temp1, temp2 ....)
    newSensorDataAvailable=true; // sets Data flag
    LOGI("=== Sensor Read done: %d sensor(s) ===", (int)sensorVector.size());
}

void readI2C_Connectors()
{
    Wire.begin(I2C_SDA, I2C_SCL, I2C_FREQ);

    for (int j = 0; j < I2C_NUM; j++)
    {
        switch (int(I2C_con_table[j].sensorIndex))
        {
        case NO:
        {
            LOGD("NO I2C Sensors attached @ I2C_%d", (j+1));
            // Serial.print("\nNo Sensor attaches at ");
            // Serial.print("I2C_");
            // Serial.println(j + 1);
        }
        break;

        case BMP_280:
        {
            String addrStr = allSensors[BMP_280].possible_i2c_add[I2C_con_table[j].addrIndex];
            uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

            LOGI("BMP280 @ 0x%02X - connecting...", addr);

            Adafruit_BMP280 bmp;

            if (!bmp.begin(addr))
            {
                // BMP280 uses 0x76 (SDO=GND) or 0x77 (SDO=VCC)
                LOGE("BMP280 not found @ 0x%02X! Try 0x%02X. Check wiring & SDO pin.", addr, addr ^ 0x01);
                break; // was missing — caused NAN readings when sensor absent
            }

            // chip ID tells what is really connected: 0x56-0x58 = BMP280, 0x60 = BME280
            LOGI("BMP280 found, chipID=0x%02X", bmp.sensorID());
            delay(100);

            bmp.setSampling(Adafruit_BMP280::MODE_FORCED,
                            Adafruit_BMP280::SAMPLING_X2,
                            Adafruit_BMP280::SAMPLING_X16,
                            Adafruit_BMP280::FILTER_X16,
                            Adafruit_BMP280::STANDBY_MS_500);

            Sensor newSensor = allSensors[BMP_280];

            if (bmp.takeForcedMeasurement())
            {
                const float press_hPa = bmp.readPressure() / 100.0F;
                newSensor.measurements[0].value = bmp.readTemperature();
                newSensor.measurements[1].value = (double)press_hPa;
                // fixed sea-level reference -> drifts with the weather (~8 m per hPa)
                newSensor.measurements[2].value = 44330.0 * (1.0 - pow(press_hPa / SEALEVELPRESSURE_HPA, 0.1903));
                temperature = (float)newSensor.measurements[0].value;

                // operating range 300..1100 hPa (datasheet): outside = bad sensor/read
                if (!(press_hPa >= 300.0F && press_hPa <= 1100.0F))
                {
                    LOGW("BMP280: implausible pressure %.2f hPa -> press/alt set to NaN (check sensor)", press_hPa);
                    newSensor.measurements[1].value = NAN;
                    newSensor.measurements[2].value = NAN;
                }
                LOGI("BMP280: temp=%.2f C  press=%.2f hPa  alt=%.1f m",
                     (float)newSensor.measurements[0].value,
                     (float)newSensor.measurements[1].value,
                     (float)newSensor.measurements[2].value);
            }
            else
            {
                LOGW("BMP280: forced measurement failed!");
                break;
            }

            // Keep the sensor as long as the temperature is valid; NaN press/alt
            // (implausible pressure) are skipped per value by WiFi/LoRa upload.
            if (isnan((float)newSensor.measurements[0].value))
                LOGW("BMP280: temperature NaN — not added to sensor vector");
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case BME_280:
        {
            Adafruit_BME280 bme;
            unsigned status;

            String addrStr = allSensors[BME_280].possible_i2c_add[I2C_con_table[j].addrIndex];
            uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

            LOGI("BME280 @ 0x%02X - connecting...", addr);
            status = bme.begin(addr, &Wire);
            if (!status)
            {
                // ID 0x56-0x58 = BMP280 (no humidity!), 0x60 = BME280, 0x61 = BME680
                LOGE("BME280 not found @ 0x%02X (sensorID=0x%02X) - check wiring/address", addr, bme.sensorID());
                break;
            }

            LOGI("BME280 found, sensorID=0x%02X", bme.sensorID());

            // begin() leaves the sensor in NORMAL mode with 16x oversampling and
            // waits only 100 ms, but one 16x/16x/16x conversion takes up to ~113 ms
            // (datasheet 9.1). Use a forced measurement instead, which waits until
            // the conversion is done (recommended "weather monitoring" setup).
            bme.setSampling(Adafruit_BME280::MODE_FORCED,
                            Adafruit_BME280::SAMPLING_X1, // temperature
                            Adafruit_BME280::SAMPLING_X1, // pressure
                            Adafruit_BME280::SAMPLING_X1, // humidity
                            Adafruit_BME280::FILTER_OFF);

            Sensor newSensor = allSensors[BME_280];

            if (!bme.takeForcedMeasurement())
            {
               LOGW("BME280: forced measurement failed!");
               break;
            }

            const float press_hPa = bme.readPressure() / 100.0F;
            newSensor.measurements[0].value = bme.readHumidity();
            newSensor.measurements[1].value = bme.readTemperature();
            newSensor.measurements[2].value = (double)press_hPa;
            // same formula as Adafruit readAltitude(), but from the value above
            // (no second read). NOTE: relative to a fixed sea-level reference,
            // so it drifts with the weather (~8 m per hPa).
            newSensor.measurements[3].value = 44330.0 * (1.0 - pow(press_hPa / SEALEVELPRESSURE_HPA, 0.1903));
            temperature = (float)newSensor.measurements[1].value;

            // Sensor operating range is 300..1100 hPa (datasheet 1.). Anything
            // outside is a defective/counterfeit sensor or a bad read: don't upload
            // it and don't derive a bogus altitude from it.
            if (!(press_hPa >= 300.0F && press_hPa <= 1100.0F))
            {
               LOGW("BME280: implausible pressure %.2f hPa -> press/alt set to NaN (check sensor)", press_hPa);
               newSensor.measurements[2].value = NAN;
               newSensor.measurements[3].value = NAN;
            }

            LOGI("BME280: hum=%.1f%%  temp=%.2f C  press=%.2f hPa  alt=%.1f m",
                 (float)newSensor.measurements[0].value,
                 (float)newSensor.measurements[1].value,
                 (float)newSensor.measurements[2].value,
                 (float)newSensor.measurements[3].value);

            // Keep the sensor as long as the temperature is valid; NaN press/alt
            // (implausible pressure) are skipped per value by WiFi/LoRa upload.
            if (isnan((float)newSensor.measurements[1].value))
                LOGW("BME280: temperature NaN — not added to sensor vector");
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case SCD4X:
        {
            // Sensirion SCD40 / SCD41 / SCD43 CO2 sensor. All share I2C addr 0x62
            // and the same driver; periodic measurement works on every variant
            // (single-shot would only work on SCD41/43, so we don't use it here).
            String addrStr = allSensors[SCD4X].possible_i2c_add[I2C_con_table[j].addrIndex];
            uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

            LOGI("SCD4x @ 0x%02X - connecting...", addr);

            SensirionI2cScd4x scd;
            scd.begin(Wire, addr);

            // The sensor may still be measuring from a previous cycle (or powered
            // down) - bring it to a known idle state before (re)configuring.
            scd.wakeUp();                  // no-op if already awake
            scd.stopPeriodicMeasurement(); // ignored if it was already idle
            delay(500);                    // stop command needs ~500 ms
            scd.reinit();
            delay(30);

            // Identify the exact chip - answers "did I get an SCD40 or SCD41?"
            SCD4xSensorVariant variant;
            if (scd.getSensorVariant(variant) != 0)
            {
                LOGE("SCD4x @ 0x%02X not responding - check wiring/address", addr);
                break;
            }
            const char *variantName =
                (variant == SCD4X_SENSOR_VARIANT_SCD40) ? "SCD40" :
                (variant == SCD4X_SENSOR_VARIANT_SCD41) ? "SCD41" :
                (variant == SCD4X_SENSOR_VARIANT_SCD43) ? "SCD43" : "SCD4x (unknown)";
            LOGI("SCD4x variant detected: %s", variantName);

            // Periodic measurement: first sample is ready after ~5 s. Poll the
            // data-ready flag instead of a blind delay.
            if (scd.startPeriodicMeasurement() != 0)
            {
                LOGE("SCD4x: startPeriodicMeasurement failed");
                break;
            }

            bool dataReady = false;
            for (int t = 0; t < 60 && !dataReady; t++) // up to ~6 s
            {
                delay(100);
                scd.getDataReadyStatus(dataReady);
            }

            Sensor newSensor = allSensors[SCD4X];
            // start from NaN so a failed read is dropped instead of reporting the
            // JSON placeholder values.
            newSensor.measurements[0].value = NAN;
            newSensor.measurements[1].value = NAN;
            newSensor.measurements[2].value = NAN;

            uint16_t co2 = 0;
            float scdTemp = NAN, scdHum = NAN;
            if (dataReady && scd.readMeasurement(co2, scdTemp, scdHum) == 0 && co2 != 0)
            {
                newSensor.measurements[0].value = (double)co2;
                newSensor.measurements[1].value = (double)scdTemp;
                newSensor.measurements[2].value = (double)scdHum;
                temperature = scdTemp;
                LOGI("%s: CO2=%u ppm  temp=%.2f C  hum=%.1f%%",
                     variantName, co2, scdTemp, scdHum);
            }
            else
            {
                LOGW("SCD4x: no valid measurement (dataReady=%d, co2=%u ppm)",
                     (int)dataReady, co2);
            }

            // leave the sensor idle until the next cycle
            scd.stopPeriodicMeasurement();

            if (hasNaN(newSensor))
                LOGW("SCD4x: NaN — not added to sensor vector");
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case LIS331HH:
        {
            String addrStr = allSensors[LIS331HH].possible_i2c_add[I2C_con_table[j].addrIndex];
            uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

            LOGI("LIS331HH @ 0x%02X - connecting...", addr);

            // WHO_AM_I (0x0F) must read 0x32
            Wire.beginTransmission(addr);
            Wire.write(0x0F);
            if (Wire.endTransmission(false) != 0)
            {
                LOGE("LIS331HH no ACK @ 0x%02X - check wiring/address (0x18 or 0x19)", addr);
                break;
            }
            Wire.requestFrom((int)addr, 1);
            uint8_t whoami = Wire.available() ? Wire.read() : 0;
            if (whoami != 0x32)
            {
                LOGE("LIS331HH WHO_AM_I=0x%02X (expected 0x32) @ 0x%02X", whoami, addr);
                break;
            }

            // CTRL_REG1 (0x20): normal power mode, 50 Hz ODR, X/Y/Z enabled
            Wire.beginTransmission(addr);
            Wire.write(0x20);
            Wire.write(0x27);
            Wire.endTransmission();
            // CTRL_REG4 (0x23): BDU=1, full-scale ±6 g (FS=00)
            Wire.beginTransmission(addr);
            Wire.write(0x23);
            Wire.write(0x80);
            Wire.endTransmission();
            delay(20); // let the first conversion complete

            // Burst-read OUT_X_L..OUT_Z_H (0x28..0x2D); MSB of subaddress = auto-increment
            Wire.beginTransmission(addr);
            Wire.write(0x28 | 0x80);
            if (Wire.endTransmission(false) != 0)
            {
                LOGE("LIS331HH: read setup failed @ 0x%02X", addr);
                break;
            }
            Wire.requestFrom((int)addr, 6);
            if (Wire.available() < 6)
            {
                LOGE("LIS331HH: short read @ 0x%02X", addr);
                break;
            }
            uint8_t b[6];
            for (int k = 0; k < 6; k++)
                b[k] = Wire.read();

            int16_t rawX = (int16_t)((b[1] << 8) | b[0]);
            int16_t rawY = (int16_t)((b[3] << 8) | b[2]);
            int16_t rawZ = (int16_t)((b[5] << 8) | b[4]);

            // data is 12-bit left-justified -> >> 4; ±6 g => 6/2048 g per LSB
            const float lsb_g = 6.0f / 2048.0f;
            Sensor newSensor = allSensors[LIS331HH];
            newSensor.measurements[0].value = (rawX >> 4) * lsb_g;
            newSensor.measurements[1].value = (rawY >> 4) * lsb_g;
            newSensor.measurements[2].value = (rawZ >> 4) * lsb_g;

            LOGI("LIS331HH: x=%.3f y=%.3f z=%.3f g",
                 (float)newSensor.measurements[0].value,
                 (float)newSensor.measurements[1].value,
                 (float)newSensor.measurements[2].value);

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case LEVEL:
        {
            //          https://github.com/SeeedDocument/Grove-Water-Level-Sensor/blob/master/water-level-sensor-demo.ino
            int sensorvalue_min = 250;
            int sensorvalue_max = 255;
            uint32_t touch_val = 0;
            uint8_t trig_section = 0;
            int low_count = 0;
            int high_count = 0;

            for (int i = 0; i < 8; i++)
            {

                if (low_data[i] >= sensorvalue_min && low_data[i] <= sensorvalue_max)
                {
                    low_count++;
                }
            }
            for (int i = 0; i < 12; i++)
            {
                if (high_data[i] >= sensorvalue_min && high_data[i] <= sensorvalue_max)
                {
                    high_count++;
                }
            }

            for (int i = 0; i < 8; i++)
            {
                if (low_data[i] > THRESHOLD)
                {
                    touch_val |= 1 << i;
                }
            }
            for (int i = 0; i < 12; i++)
            {
                if (high_data[i] > THRESHOLD)
                {
                    touch_val |= (uint32_t)1 << (8 + i);
                }
            }

            while (touch_val & 0x01)
            {
                trig_section++;
                touch_val >>= 1;
            }
            Sensor newSensor = allSensors[LEVEL];
            newSensor.measurements[0].value = trig_section * 5;

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case VEML7700:
        {
            Adafruit_VEML7700 veml = Adafruit_VEML7700();
            //          See Vishy App Note "Designing the VEML7700 Into an Application"
            //          Vishay Document Number: 84323, Fig. 24 Flow Chart
            if (!veml.begin(&Wire)) // just one i2c address known
            {
                Serial.println("Sensor VEML7700 not found");
                break;
            }
            // allSensors[VEML7700].measurements[0].value = veml.readLux(VEML_LUX_AUTO);

            Sensor newSensor = allSensors[VEML7700];
            newSensor.measurements[0].value = veml.readLux(VEML_LUX_AUTO);
            newSensor.measurements[1].value = veml.readALS();

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case ADS1115:
        {
            Adafruit_ADS1115 ads;
            ads.setGain(GAIN_ONE); // 1x gain   +/- 4.096V  1 bit = 0.125mV

            String addrStr = allSensors[ADS1115].possible_i2c_add[I2C_con_table[j].addrIndex];
            uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

            if (!ads.begin(addr, &Wire))
            {
                Serial.println("16-Bit ADC ADS1115 not found");
                break;
            }
            delay(200); // wait for sensors

            int16_t adc0, adc1, adc2, adc3;
            float volts0, volts1, volts2, volts3;

            adc0 = ads.readADC_SingleEnded(0);
            adc1 = ads.readADC_SingleEnded(1);
            adc2 = ads.readADC_SingleEnded(2);
            adc3 = ads.readADC_SingleEnded(3);

            volts0 = (adc0 * 0.125f) + cal_ORP_offset; // ORP: raw mV + calibrated offset
            volts1 = (adc1 * 0.125);        // adc*resolution 1gain
            volts2 = (adc2 * 0.125);        // adc*resolution 1gain
            volts3 = (adc3 * 0.125);        // adc*resolution 1gain

            // Serial.print("\nvolt 0: ");
            // Serial.println(volts0);

            // Serial.print("\nvolt 1: ");
            // Serial.println(volts1);

            // Serial.print("\nvolt 2: ");
            // Serial.println(volts2);

            // Serial.print("\nvolt 3: ");
            // Serial.println(volts3);

            Sensor newSensor = allSensors[ADS1115];

            // ORP calc
            newSensor.measurements[0].value = volts0; // ORP in mV

            // DO calc — single-point calibration using cal_DO_sat_mV @ cal_DO_sat_T
            {
                int t_idx = constrain((int)temperature, 0, 40);
                uint16_t V_saturation = (uint16_t)(cal_DO_sat_mV + 35.0f * (temperature - cal_DO_sat_T));
                newSensor.measurements[1].value = (volts1 * DO_Table[t_idx] / (float)V_saturation);
            }

            // EC calc
            float value = 0, rawEC = 0;
            rawEC = volts2 / RES2 / ECREF;
            value = rawEC * cal_EC_kvalue;
            value = value / (1.0f + 0.0185f * (temperature - 25.0f)); // temperature compensation
            newSensor.measurements[2].value = value;

            // pH calc — two-point using cal buffers (pH 7.0 neutral, pH 4.0 acid)
            float slope     = (7.0f - 4.0f) / ((cal_pH_neutral - 1500.0f) / 3.0f - (cal_pH_acid - 1500.0f) / 3.0f);
            float intercept = 7.0f - slope * (cal_pH_neutral - 1500.0f) / 3.0f;
            newSensor.measurements[3].value = slope * (volts3 - 1500.0f) / 3.0f + intercept;

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case SHT_21:
        {
            float temp, humi;

            temp=SHT2x.GetTemperature();
            humi=SHT2x.GetHumidity();

            Sensor newSensor = allSensors[SHT_21];
            newSensor.measurements[0].value = temp;
            newSensor.measurements[1].value = humi;

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case BH_1750:
        {
            String addrStr = allSensors[BH_1750].possible_i2c_add[I2C_con_table[j].addrIndex];
            uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

            // One-Time High Resolution Mode (1 lx resolution, max 180 ms)
            Wire.beginTransmission(addr);
            Wire.write(0x20);
            if (Wire.endTransmission() != 0)
            {
                Serial.println("BH1750: not found on this address");
                break;
            }
            delay(180);

            Wire.requestFrom(addr, (uint8_t)2);
            if (Wire.available() < 2)
            {
                Serial.println("BH1750: read failed");
                break;
            }
            uint16_t raw = ((uint16_t)Wire.read() << 8) | Wire.read();
            float lux = raw / 1.2f;

            Sensor newSensor = allSensors[BH_1750];
            newSensor.measurements[0].value = lux;

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case RTCDS3231:
        {
            // DS3231 has fixed address 0x68 — temperature in registers 0x11 (MSB) and 0x12 (LSB)
            Wire.beginTransmission(0x68);
            Wire.write(0x11);
            if (Wire.endTransmission() != 0)
            {
                Serial.println("DS3231: not found");
                break;
            }
            Wire.requestFrom((uint8_t)0x68, (uint8_t)2);
            if (Wire.available() < 2)
            {
                Serial.println("DS3231: read failed");
                break;
            }
            int8_t msb = (int8_t)Wire.read();
            uint8_t lsb = Wire.read();
            float temp = msb + ((lsb >> 6) * 0.25f);

            Sensor newSensor = allSensors[RTCDS3231];
            newSensor.measurements[0].value = temp;
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case BMP_680:
        {
            Adafruit_BME680 bme;
            bme.begin();

            // Set up oversampling and filter initialization
            bme.setTemperatureOversampling(BME680_OS_8X);
            bme.setHumidityOversampling(BME680_OS_2X);
            bme.setPressureOversampling(BME680_OS_4X);
            bme.setIIRFilterSize(BME680_FILTER_SIZE_3);
            bme.setGasHeater(320, 150); // 320*C for 150 ms

            delay(50);
            bme.beginReading();
            delay(100); // wait for the measurement to complete
            bme.endReading();

            Sensor newSensor = allSensors[BMP_680];
            newSensor.measurements[0].value = bme.readTemperature();
            newSensor.measurements[1].value = bme.readHumidity();
            newSensor.measurements[2].value = (double)(bme.readPressure() / 100.0F);
            newSensor.measurements[3].value = bme.readAltitude(SEALEVELPRESSURE_HPA);
            newSensor.measurements[4].value = (bme.gas_resistance / 1000.0);
            temperature = (float)newSensor.measurements[0].value;

            if (hasNaN(newSensor))
                LOGW("BME680: NaN — not added to sensor vector");
            else
                if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case LTR_390:
        {
            String addrStr = allSensors[LTR_390].possible_i2c_add[I2C_con_table[j].addrIndex];
            uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

            LTR390 ltr(addr);

            if (!ltr.init()) // just one i2c address known
            {
                delay(50);
                Serial.println("Couldn't find LTR sensor!");
                break;
            }
            Serial.println("Found LTR sensor!");

            Sensor newSensor = allSensors[LTR_390];

            ltr.setGain(LTR390_GAIN_3);                 // Recommended for Lux - x3
            ltr.setResolution(LTR390_RESOLUTION_18BIT); // Recommended for Lux - 18-bit
            ltr.setMode(LTR390_MODE_ALS);
            delay(50);
            newSensor.measurements[0].value = ltr.getLux();

            ltr.setGain(LTR390_GAIN_18);                // Recommended for UVI - x18
            ltr.setResolution(LTR390_RESOLUTION_20BIT); // Recommended for UVI - 20-bit
            ltr.setMode(LTR390_MODE_UVS);
            delay(50);
            newSensor.measurements[1].value = ltr.getUVI();

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case BH_1745:
        {
            // ROHM BH1745NUC RGBC color sensor (Pimoroni BH1745 breakout uses this chip)
            // Addresses: 0x38 (ADDR pin low) or 0x39 (ADDR pin high)
            String addrStr = allSensors[BH_1745].possible_i2c_add[I2C_con_table[j].addrIndex];
            uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

            // Software reset
            Wire.beginTransmission(addr);
            Wire.write(0x40); // SYSTEM_CONTROL
            Wire.write(0x80); // SW_RESET bit
            if (Wire.endTransmission() != 0)
            {
                Serial.println("BH1745: not found on this address");
                break;
            }
            delay(10);

            // MODE_CONTROL1: measurement time 160 ms
            Wire.beginTransmission(addr);
            Wire.write(0x41);
            Wire.write(0x00);
            Wire.endTransmission();

            // MODE_CONTROL2: RGBC enable (bit4), gain 16x (bits[1:0] = 0b10)
            Wire.beginTransmission(addr);
            Wire.write(0x42);
            Wire.write(0x12);
            Wire.endTransmission();

            // MODE_CONTROL3: always 0x02
            Wire.beginTransmission(addr);
            Wire.write(0x43);
            Wire.write(0x02);
            Wire.endTransmission();

            delay(200); // wait for first 160 ms measurement to finish

            // Read 8 bytes of RGBC data starting at register 0x50
            Wire.beginTransmission(addr);
            Wire.write(0x50);
            Wire.endTransmission();
            Wire.requestFrom(addr, (uint8_t)8);

            if (Wire.available() < 8)
            {
                Serial.println("BH1745: RGBC read failed");
                break;
            }

            uint16_t r = Wire.read() | ((uint16_t)Wire.read() << 8);
            uint16_t g = Wire.read() | ((uint16_t)Wire.read() << 8);
            uint16_t b = Wire.read() | ((uint16_t)Wire.read() << 8);
            uint16_t c = Wire.read() | ((uint16_t)Wire.read() << 8);

            Sensor newSensor = allSensors[BH_1745];
            newSensor.measurements[0].value = r;
            newSensor.measurements[1].value = g;
            newSensor.measurements[2].value = b;
            newSensor.measurements[3].value = c;

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        default:
            break;
        }
    }
}

void readADC_Connectors()
{
    for (int i = 0; i < ADC_NUM; i++)
    {
        switch (ADC_con_table[i])
        {
        case NO:
        {
            LOGD("NO ADC Sensors attached @ ADC_%d", (i+1));
            // Serial.print("\nNo Sensor attaches at ");
            // Serial.print("ADC_");
            // Serial.println(i + 1);
        }
        break;

        case TDS:
        {
            GravityTDS gravityTds;

            int analogBuffer[SCOUNT]; // store the analog value in the array, read from ADC
            int analogBufferTemp[SCOUNT];
            int analogBufferIndex = 0, copyIndex = 0;
            float averageVoltage = 0, tdsValue = 0;

            int tdsSensorPin;

            if (i == 0)
            {
                tdsSensorPin = ANALOG1;
            }

            if (i == 1)
            {
                tdsSensorPin = ANALOG2;
            }

            if (i == 2)
            {
                tdsSensorPin = ANALOG3;
            }

            gravityTds.setPin(tdsSensorPin);
            gravityTds.setAref(3.3);      // reference voltage on ADC, default 5.0V on Arduino UNO
            gravityTds.setAdcRange(4096); // 1024 for 10bit ADC;4096 for 12bit ADC
            gravityTds.begin();           // initialization

            gravityTds.setTemperature(temperature); // set the temperature and execute temperature compensation
            gravityTds.update();                    // sample and calculate
            tdsValue = gravityTds.getTdsValue();    // then get the value

            Sensor newSensor = allSensors[TDS];
            newSensor.measurements[0].value = tdsValue;

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);

            // pinMode(tdsSensorPin, INPUT);

            //          www.cqrobot.wiki/index.php/TDS_(Total_Dissolved_Solids)_Meter_Sensor_SKU:_CQRSENTDS01
            // unsigned long messureTime = millis();
            // do
            // {
            //     static unsigned long analogSampleTimepoint = millis();
            //     if (millis() - analogSampleTimepoint > 40U) // every 40 milliseconds,read the analog value from the ADC
            //     {
            //         analogSampleTimepoint = millis();
            //         analogBuffer[analogBufferIndex] = analogRead(tdsSensorPin); // read the analog value and store into the buffer
            //         analogBufferIndex++;
            //         if (analogBufferIndex == SCOUNT)
            //             analogBufferIndex = 0;
            //     }
            //     static unsigned long printTimepoint = millis();
            //     if (millis() - printTimepoint > 1800U)
            //     {
            //         printTimepoint = millis();
            //         for (copyIndex = 0; copyIndex < SCOUNT; copyIndex++)
            //             analogBufferTemp[copyIndex] = analogBuffer[copyIndex];
            //         averageVoltage = getMedianNum(analogBufferTemp, SCOUNT) * (float)VREF / 1024.0;                                                                                                  // read the analog value more stable by the median filtering algorithm, and convert to voltage value
            //         float compensationCoefficient = 1.0 + 0.02 * (temperature - 25.0);                                                                                                               // temperature compensation formula: fFinalResult(25^C) = fFinalResult(current)/(1.0+0.02*(fTP-25.0));
            //         float compensationVolatge = averageVoltage / compensationCoefficient;                                                                                                            // temperature compensation
            //         tdsValue = (133.42 * compensationVolatge * compensationVolatge * compensationVolatge - 255.86 * compensationVolatge * compensationVolatge + 857.39 * compensationVolatge) * 0.5; // convert voltage value to tds value

            //         Sensor newSensor = allSensors[TDS];
            //         newSensor.measurements[0].value = tdsValue;

            //         sensorVector.push_back(newSensor);
            //     }
            // } while (millis() - messureTime < 2000U);
        }
        break;

        case CAP_SOIL:
        {
            int cap_SoilPin;
            if (i == 0)
            {
                cap_SoilPin = ANALOG1;
            }

            if (i == 1)
            {
                cap_SoilPin = ANALOG2;
            }

            if (i == 2)
            {
                cap_SoilPin = ANALOG3;
            }

            pinMode(cap_SoilPin, INPUT);

            int soilmoisturepercent = map(analogRead(cap_SoilPin), cal_soil_air, cal_soil_water, 0, 100);

            Sensor newSensor = allSensors[CAP_SOIL];
            newSensor.measurements[0].value = soilmoisturepercent;

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case CAP_GROOVE:
        {
            int cap_GroovePin;
            bool cal_grooveConnected = false;
            if (i == 0)
            {
                cap_GroovePin = ANALOG1;
            }

            if (i == 1)
            {
                cap_GroovePin = ANALOG2;
            }

            if (i == 2)
            {
                cap_GroovePin = ANALOG3;
            }

            pinMode(cap_GroovePin, INPUT);

            Sensor newSensor = allSensors[CAP_GROOVE];
            newSensor.measurements[0].value = analogRead(cap_GroovePin);

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case SOUND:
        {
            int soundPin;
            uint32_t raw;
            uint32_t millivolts;

            if (i == 0)
            {
                soundPin = ANALOG1;
                raw = adc1_get_raw(ADC1_CHANNEL_4);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 1)
            {
                soundPin = ANALOG2;
                raw = adc1_get_raw(ADC1_CHANNEL_5);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 2)
            {
                soundPin = ANALOG3;
                raw = adc1_get_raw(ADC1_CHANNEL_6);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            Serial.print("Millivolts: ");
            Serial.println(millivolts);

            Sensor newSensor = allSensors[SOUND];
            newSensor.measurements[0].value = ((float)millivolts / 1000.0) * 50.0; // mV to decibel value by *50.0
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case PRE_LVL:
        {
            int depthPin;
            uint32_t raw;
            uint32_t millivolts;

            int16_t dataVoltage;
            float dataCurrent, depth; // unit:mA

            if (i == 0)
            {
                depthPin = ANALOG1;
                raw = adc1_get_raw(ADC1_CHANNEL_4);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 1)
            {
                depthPin = ANALOG2;
                raw = adc1_get_raw(ADC1_CHANNEL_5);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 2)
            {
                depthPin = ANALOG3;
                raw = adc1_get_raw(ADC1_CHANNEL_6);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            Sensor newSensor = allSensors[DEPTH];
            dataCurrent = (float)millivolts / 120.0;                               // Sense Resistor:120ohm
            depth = (dataCurrent - CURRENT_INIT) * (RANGE / DENSITY_WATER / 16.0); // Calculate depth from current readings
            newSensor.measurements[0].value = depth;                               // depth in mm
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case UV_DFR:
        {
            int uvPin;
            uint32_t raw;
            uint32_t millivolts;

            if (i == 0)
            {
                uvPin = ANALOG1;
                raw = adc1_get_raw(ADC1_CHANNEL_4);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 1)
            {
                uvPin = ANALOG2;
                pinMode(uvPin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_5);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 2)
            {
                uvPin = ANALOG3;
                pinMode(uvPin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_6);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            Sensor newSensor = allSensors[UV_DFR];

            Serial.print("Millivolts: ");
            Serial.println(millivolts);

            float uvIntensity = mapfloat(((float)millivolts / 1000.0), 0.98, 2.9, 0.0, 15.0);

            newSensor.measurements[0].value = uvIntensity;
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case LIGHT_DFR:
        {
            int lightPin;
            uint32_t raw;
            uint32_t millivolts;

            if (i == 0)
            {
                lightPin = ANALOG1;
                pinMode(lightPin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_4);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 1)
            {
                lightPin = ANALOG2;
                pinMode(lightPin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_5);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 2)
            {
                lightPin = ANALOG3;
                pinMode(lightPin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_6);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            Sensor newSensor = allSensors[LIGHT_DFR];

            int light = mapfloat(((float)millivolts / 1000.0), 0.01, 3.3, 0.0, 1000.0);

            newSensor.measurements[0].value = light;
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case DFR_LM35:
        {
            int lm35Pin;
            uint32_t raw;
            uint32_t millivolts;

            if (i == 0)
            {
                lm35Pin = ANALOG1;
                pinMode(lm35Pin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_4);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 1)
            {
                lm35Pin = ANALOG2;
                pinMode(lm35Pin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_5);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 2)
            {
                lm35Pin = ANALOG3;
                pinMode(lm35Pin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_6);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            Sensor newSensor = allSensors[DFR_LM35];

            float temp = millivolts / 10;

            newSensor.measurements[0].value = temp;
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case DFR_FLAME:
        {
            int flamePin;
            uint32_t raw;
            uint32_t millivolts;

            if (i == 0)
            {
                flamePin = ANALOG1;
                pinMode(flamePin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_4);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 1)
            {
                flamePin = ANALOG2;
                pinMode(flamePin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_5);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            if (i == 2)
            {
                flamePin = ANALOG3;
                pinMode(flamePin, INPUT);
                raw = adc1_get_raw(ADC1_CHANNEL_6);
                millivolts = esp_adc_cal_raw_to_voltage(raw, &adc_cal);
            }

            Sensor newSensor = allSensors[DFR_FLAME];

            float temp = millivolts;

            newSensor.measurements[0].value = temp;
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case SPF_WINDVANE:
        {
            // SparkFun Weather Meter Kit wind vane — 4.7kΩ pullup on SIGN pin
            // 16-direction ADC calibration table (0° … 337.5°, steps of 22.5°)
            static const uint16_t vaneADC[SPF_WINDVANE_NUM_ANGLES] = {
                3580, 2267, 2473,  590,  653,  467, 1210,  866,
                1750, 1541, 3048, 2945, 4095, 3734, 3950, 3293
            };

            int windVanePin = (i == 0) ? ANALOG1 : (i == 1) ? ANALOG2 : ANALOG3;
            pinMode(windVanePin, INPUT);

            uint16_t raw = (uint16_t)analogRead(windVanePin);

            int16_t closestDiff = 32767;
            uint8_t closestIdx  = 0;
            for (uint8_t k = 0; k < SPF_WINDVANE_NUM_ANGLES; k++)
            {
                int16_t diff = abs((int16_t)vaneADC[k] - (int16_t)raw);
                if (diff < closestDiff) { closestDiff = diff; closestIdx = k; }
            }

            Sensor newSensor = allSensors[SPF_WINDVANE];
            newSensor.measurements[0].value = closestIdx * SPF_WINDVANE_DEGREES_PER_STEP;
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case HEART_RATE:
        {
            // Beat detection runs continuously in pulseSensorTask() (LIVE mode);
            // here we just read its latest result. NaN when no task is running or
            // no recent beat was seen, so it is dropped instead of reporting a
            // misleading default value.
            Sensor newSensor = allSensors[HEART_RATE];
            newSensor.measurements[0].value = pulseSensorBPM();

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        default:
            break;
        }
    }
}

void readOneWire_Connectors()
{
    for (int OWi = 0; OWi < ONEWIRE_NUM; OWi++)
    {
        switch (OneWire_con_table[OWi])
        {
        case NO:
        {
            LOGD("NO 1-Wire Sensors attached @ 1-W_%d", (OWi+1));
            // Serial.print("\nNo Sensor attaches at ");
            // Serial.print("1-Wire_");
            // Serial.println(OWi + 1);
        }
        break;

        case DHT_22:
        {
             delay(2000); // DHT11/22 need ~1s stabilization after 5V power-on (SW_5V cycles every read)

            int dht22SensorPin;
            if (OWi == 0)
            {
                dht22SensorPin = ONEWIRE_1;
            }

            if (OWi == 1)
            {
                dht22SensorPin = ONEWIRE_2;
            }

            if (OWi == 2)
            {
                dht22SensorPin = ONEWIRE_3;
            }

            DHT dht(dht22SensorPin, DHTTYPE1);
            dht.begin(); // default 55us pullup timing
            delay(500);

            Sensor newSensor = allSensors[DHT_22];

            newSensor.measurements[0].value = dht.readTemperature();
            newSensor.measurements[1].value = dht.readHumidity();

            if (isnan((float)newSensor.measurements[0].value) || isnan((float)newSensor.measurements[1].value))
                LOGW("DHT22 pin=%d: NAN reading - check wiring/power", dht22SensorPin);
            else
                LOGI("DHT22 pin=%d: temp=%.1f C  hum=%.1f%%", dht22SensorPin,
                     (float)newSensor.measurements[0].value, (float)newSensor.measurements[1].value);

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case DHT_11:
        {
             delay(2000); // DHT11/22 need ~1s stabilization after 5V power-on (SW_5V cycles every read)

            int dht11SensorPin;
            if (OWi == 0)
            {
                dht11SensorPin = ONEWIRE_1;
            }

            if (OWi == 1)
            {
                dht11SensorPin = ONEWIRE_2;
            }

            if (OWi == 2)
            {
                dht11SensorPin = ONEWIRE_3;
            }

            DHT dht2(dht11SensorPin, DHTTYPE2);
            dht2.begin(); // default 55us pullup timing
            delay(500);

            Sensor newSensor = allSensors[DHT_11];

            newSensor.measurements[0].value = dht2.readTemperature();
            newSensor.measurements[1].value = dht2.readHumidity();

            if (isnan((float)newSensor.measurements[0].value) || isnan((float)newSensor.measurements[1].value))
                LOGW("DHT11 pin=%d: NAN reading - check wiring/power", dht11SensorPin);
            else
                LOGI("DHT11 pin=%d: temp=%.1f C  hum=%.1f%%", dht11SensorPin,
                     (float)newSensor.measurements[0].value, (float)newSensor.measurements[1].value);

            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        case DS18B20:
        {

#define PARASITE_POWER_ARG false

            int ds18b20SensorPin;
            if (OWi == 0)
            {
                ds18b20SensorPin = ONEWIRE_1;
            }

            if (OWi == 1)
            {
                ds18b20SensorPin = ONEWIRE_2;
            }

            if (OWi == 2)
            {
                ds18b20SensorPin = ONEWIRE_3;
            }

            static Placeholder<OneWireNg_CurrentPlatform> ow;
            new (&ow) OneWireNg_CurrentPlatform(ds18b20SensorPin, false);
            DSTherm drv(ow);

#if (CONFIG_MAX_SEARCH_FILTERS > 0)
            drv.filterSupportedSlaves();
#endif

            /* convert temperature on all sensors connected... */
            drv.convertTempAll(DSTherm::MAX_CONV_TIME, PARASITE_POWER_ARG);

            /* read sensors one-by-one */
            Placeholder<DSTherm::Scratchpad> scrpd;

            // for (const auto &id : *ow)
            // {
            //     if (printId(id))
            //     {
            //         if (drv.readScratchpad(id, scrpd) == OneWireNg::EC_SUCCESS)
            //             printScratchpad(scrpd);
            //         else
            //             Serial.println("  Read scratchpad error.");
            //     }
            // }

            /* read sensors one-by-one and print temperature */
            for (const auto &id : *ow)
            {
                if (drv.readScratchpad(id, scrpd) == OneWireNg::EC_SUCCESS)
                {
                    /* get temperature and print */
                    long temp = scrpd->getTemp();
                    Sensor newSensor = allSensors[DS18B20];

                    newSensor.measurements[0].value = static_cast<double>(temp) / 1000.0;
                    if (hasNaN(newSensor)) {
                        LOGW("DS18B20: NaN — not added to sensor vector");
                    } else {
                        sensorVector.push_back(newSensor);
                        temperature = float(newSensor.measurements[0].value);
                        LOGI("DS18B20 pin=%d: temp=%.3f C (used for TDS compensation)", ds18b20SensorPin, temperature);
                    }
                }
            }
        }
        break;

        case SPF_ANEMOMETER:
        {
            // SparkFun Weather Meter Kit anemometer — counts reed-switch pulses over 5 s
            int anemometerPin = (OWi == 0) ? ONEWIRE_1 : (OWi == 1) ? ONEWIRE_2 : ONEWIRE_3;
            pinMode(anemometerPin, INPUT);

            unsigned long startTime     = millis();
            unsigned long firstPulse    = 0;
            unsigned long lastPulse     = 0;
            int           pulseCount    = 0;
            int           lastState     = HIGH;

            while (millis() < startTime + SPF_ANEMOMETER_MEASURE_INTERVAL)
            {
                int state = digitalRead(anemometerPin);
                if (state == LOW && lastState == HIGH)
                {
                    if (pulseCount == 0) firstPulse = millis();
                    lastPulse = millis();
                    pulseCount++;
                    delay(5); // debounce
                }
                lastState = state;
            }

            float speed = 0.0f;
            if (pulseCount > 1)
            {
                float intervalSec = (lastPulse - firstPulse) / 1000.0f;
                if (intervalSec > 0)
                    speed = SPF_ANEMOMETER_KMH_PER_HERTZ / (intervalSec / (pulseCount - 1));
            }

            Sensor newSensor = allSensors[SPF_ANEMOMETER];
            newSensor.measurements[0].value = speed;
            if (hasNaN(newSensor))
                LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
            else
                sensorVector.push_back(newSensor);
        }
        break;

        default:
            break;
        }
    }
}

void readI2C_5V_Connector()
{
    if (I2C_5V_con_table[0].sensorIndex == MULTIGAS)
    {
        String addrStr = allSensors[MULTIGAS].possible_i2c_add[I2C_5V_con_table[0].addrIndex];
        uint8_t addr_i2c = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

        gas.begin(Wire, addr_i2c);
        static uint8_t recv_cmd[8] = {};
        int PPM = 0;
        double lgPPM;

        delay(200);

        /* Multichannel sensor Grove V2, by vcoder 2021
            CO range 0 - 1000 PPM
            Calibrated according calibration curve by Winsen: 0 - 150 PPM

        RS/R0       PPM
        1           0
        0.77        1
        0.6         3
        0.53        5
        0.4         10
        0.29        20
        0.21        50
        0.17        100
        0.15        150
        */

        uint8_t len = 0;
        uint8_t addr = 0;
        uint8_t i;
        uint32_t val = 0;

        float sensor_volt;
        float RS_gas;
        float R0;

        float ratio;
        unsigned long messureTime = millis();

        float sensorValue = 0;

        sensorValue = gas.measure_CO();

        sensor_volt = (sensorValue / 1024) * 3.3;
        RS_gas = (3.3 - sensor_volt) / sensor_volt;

        R0 = 3.21; // measured on ambient air
        ratio = RS_gas / R0;
        // ratio = 1; //it is for tests of the calibration curve

        lgPPM = (log10(ratio) * -2.82) - 0.12; //- 3.82) - 0.66; - default      - 2.82) - 0.12; - best for range up to 150 ppm

        PPM = pow(10, lgPPM);

        Sensor newSensor = allSensors[MULTIGAS];
        newSensor.measurements[0].value = PPM;

        delay(200);

        /* Multichannel sensor Grove V2, by vcoder 2021
            NO2 range 0 - 10 PPM
            Calibrated according calibration curve by Winsen: 0 - 10 PPM

        RS/R0       PPM
        1           0
        1.4         1
        1.8         2
        2.25        3
        2.7         4
        3.1         5
        3.4         6
        3.8         7
        4.2         8
        4.4         9
        4.7         10
        */

        sensorValue = 0;

        sensorValue = gas.measure_NO2();

        sensor_volt = (sensorValue / 1024) * 3.3;
        RS_gas = (3.3 - sensor_volt) / sensor_volt;

        R0 = 1.07; // measured on ambient air
        ratio = RS_gas / R0;
        // ratio = 4.7; //for tests of the calibration curve

        lgPPM = (log10(ratio) * +1.9) - 0.2; //+2   -0.3

        PPM = pow(10, lgPPM);

        delay(10);

        newSensor.measurements[1].value = PPM;

        if (hasNaN(newSensor))
            LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
        else
            sensorVector.push_back(newSensor);

        Wire.end();
    }
    else if (I2C_5V_con_table[0].sensorIndex == MULTIGAS_V1)
    {
        MiCS6814 multiGasV1;

        String addrStr = allSensors[MULTIGAS_V1].possible_i2c_add[I2C_5V_con_table[0].addrIndex];
        uint8_t addr = (uint8_t)strtol(addrStr.c_str(), NULL, 0);

        multiGasV1.begin(addr);
        multiGasV1.powerOn();

        delay(200);

        Sensor newSensor = allSensors[MULTIGAS_V1];

        newSensor.measurements[0].value = multiGasV1.measureCO();
        newSensor.measurements[1].value = multiGasV1.measureNO2();
        newSensor.measurements[2].value = multiGasV1.measureNH3();
        newSensor.measurements[3].value = multiGasV1.measureC3H8();
        newSensor.measurements[4].value = multiGasV1.measureC4H10();
        newSensor.measurements[5].value = multiGasV1.measureCH4();
        newSensor.measurements[6].value = multiGasV1.measureH2();
        newSensor.measurements[7].value = multiGasV1.measureC2H5OH();

        if (hasNaN(newSensor))
            LOGW("%s: NaN — not added to sensor vector", newSensor.sensor_name.c_str());
        else
            sensorVector.push_back(newSensor);

        multiGasV1.powerOff();
    }
    else
    {
        // Serial.print("\nNo Sensor attaches at ");
        // Serial.println("I2C_5V");
    }
}

void readSPI_Connector()
{
    if (SPI_con_table[0] != NO)
    {
        Serial.println("\nNo SPI Sensor implemented now...");
    }
    else
    {
        Serial.print("\nNo Sensor attaches at ");
        Serial.println("SPI_CON");
    }
}

void readEXTRA_Connectors()
{
}

bool parseI2CAddress(const String &addressString, uint8_t *addressValue)
{
    char buffer[5];
    addressString.toCharArray(buffer, sizeof(buffer));
    char *endPtr;
    *addressValue = strtol(buffer, &endPtr, 16);

    if (*endPtr != '\0' || endPtr == buffer ||
        *addressValue > 0xFF)
    {
        return false;
    }

    return true;
}

void getHigh12SectionValue(void)
{
    memset(high_data, 0, sizeof(high_data));
    Wire.requestFrom(ATTINY1_HIGH_ADDR, 12);
    while (12 != Wire.available())
        ;

    for (int i = 0; i < 12; i++)
    {
        high_data[i] = Wire.read();
    }
    delay(10);
}

void getLow8SectionValue(void)
{
    memset(low_data, 0, sizeof(low_data));
    Wire.requestFrom(ATTINY2_LOW_ADDR, 8);
    while (8 != Wire.available())
        ;

    for (int i = 0; i < 8; i++)
    {
        low_data[i] = Wire.read(); // receive a byte as character
    }
    delay(10);
}

int getMedianNum(int bArray[], int iFilterLen)
{
    int bTab[iFilterLen];
    for (byte i = 0; i < iFilterLen; i++)
        bTab[i] = bArray[i];
    int i, j, bTemp;
    for (j = 0; j < iFilterLen - 1; j++)
    {
        for (i = 0; i < iFilterLen - j - 1; i++)
        {
            if (bTab[i] > bTab[i + 1])
            {
                bTemp = bTab[i];
                bTab[i] = bTab[i + 1];
                bTab[i + 1] = bTemp;
            }
        }
    }
    if ((iFilterLen & 1) > 0)
        bTemp = bTab[(iFilterLen - 1) / 2];
    else
        bTemp = (bTab[iFilterLen / 2] + bTab[iFilterLen / 2 - 1]) / 2;
    return bTemp;
}

/* returns false if not supported */
static bool printId(const OneWireNg::Id &id)
{
    const char *name = DSTherm::getFamilyName(id);

    Serial.print(id[0], HEX);
    for (size_t i = 1; i < sizeof(OneWireNg::Id); i++)
    {
        Serial.print(':');
        Serial.print(id[i], HEX);
    }
    if (name)
    {
        Serial.print(" -> ");
        Serial.print(name);
    }
    Serial.println();

    return (name != NULL);
}

static void printScratchpad(const DSTherm::Scratchpad &scrpd)
{
    const uint8_t *scrpd_raw = scrpd.getRaw();

    Serial.print("  Scratchpad:");
    for (size_t i = 0; i < DSTherm::Scratchpad::LENGTH; i++)
    {
        Serial.print(!i ? ' ' : ':');
        Serial.print(scrpd_raw[i], HEX);
    }

    Serial.print("; Th:");
    Serial.print(scrpd.getTh());

    Serial.print("; Tl:");
    Serial.print(scrpd.getTl());

    Serial.print("; Resolution:");
    Serial.print(9 + (int)(scrpd.getResolution() - DSTherm::RES_9_BIT));

    long temp = scrpd.getTemp();
    Serial.print("; Temp:");
    if (temp < 0)
    {
        temp = -temp;
        Serial.print('-');
    }
    Serial.print(temp / 1000);
    Serial.print('.');
    Serial.print(temp % 1000);
    Serial.print(" C");

    Serial.println();
}

void updateDataNames(std::vector<Sensor> &sensorVector)
{
    std::unordered_map<ValueOrder, int> valueOrderCount;

    for (Sensor &sensor : sensorVector)
    {
        for (Measurement &measurement : sensor.measurements)
        {
            ValueOrder valueOrder = measurement.valueOrder;
            if (valueOrderCount.find(valueOrder) == valueOrderCount.end())
            {
                valueOrderCount[valueOrder] = 0;
            }
            int count = ++valueOrderCount[valueOrder];
            if (count > 1)
            {
                measurement.data_name += String(count - 1);
            }
        }
    }
}

float mapfloat(float x, float in_min, float in_max, float out_min, float out_max)
{
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

#undef LOG_TAG
#define LOG_TAG "MAIN"
