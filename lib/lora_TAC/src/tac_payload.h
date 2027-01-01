#pragma once
#include <math.h>
#include <def_Sensors.h>
#include <LoraMessage.h>

// How a kind of value is packed in a LoRa uplink (TTN_JS/ttn_encoder.js).
enum LoraEncoding : uint8_t
{
   LORA_NONE,
   LORA_TEMPERATURE, // int16 / 100
   LORA_HUMIDITY,    // uint16 / 100
   LORA_UINT16,
   LORA_RAWFLOAT
};
// Set on a type byte when the value's index byte follows it.
#define LORA_INDEX_FLAG 0x80
inline LoraEncoding loraEncodingFor(ValueOrder valueOrder)
{
   switch (valueOrder)
   {
   case VOLT:
   case TEMP:
   case DISTANCE:
   case MGL:
   case MSCM:
   case PH:
   case DBA:
   case UV_I:
   case ANGLE:
   case FLAME_V:
      return LORA_TEMPERATURE;
   case HUMIDITY:
      return LORA_HUMIDITY;
   case TDSv:
   case MOIS:
   case LUX:
   case AMBIENT:
   case H2v:
   case COv:
   case CO2v:
   case NO2v:
   case NH3v:
   case C4H10v:
   case C3H8v:
   case CH4v:
   case C2H5OHv:
   case ALTITUDE:
   case RGB:
   case RED_v:
   case GREEN_v:
   case BLUE_v:
   case CLEAR_v:
   case DIRECTION:
   case BPM:
      return LORA_UINT16;
   case PRESSURE:
   case MV:
   case DEPTH:
   case KOHM:
   case SPEED:
   case ACC_X:
   case ACC_Y:
   case ACC_Z:
      return LORA_RAWFLOAT;
   default:
      // unknown to the decoder: a type byte without a value breaks the rest
      return LORA_NONE;
   }
}

inline bool appendMeasurement(LoraMessage &message, const Measurement &measurement)
{
   const LoraEncoding encoding = loraEncodingFor(measurement.valueOrder);

   if (isnan(measurement.value) || encoding == LORA_NONE)
      return false;

   const uint8_t type = static_cast<uint8_t>(measurement.valueOrder);
   const bool withIndex = measurement.repeated;

   message.addUint8(withIndex ? (type | LORA_INDEX_FLAG) : type);
   if (withIndex)
      message.addUint8(measurement.index);

   const double value = measurement.value;
   switch (encoding)
   {
   case LORA_TEMPERATURE:
      message.addTemperature(static_cast<float>(round(value * 100) / 100.0));
      break;
   case LORA_HUMIDITY:
      message.addHumidity(static_cast<float>(round(value * 100) / 100.0));
      break;
   case LORA_UINT16:
      message.addUint16(static_cast<uint16_t>(round(value)));
      break;
   case LORA_RAWFLOAT:
      message.addRawFloat(static_cast<float>(round(value * 100) / 100.0));
      break;
   default:
      break;
   }
   return true;
}
