/* Sender GNSS observations for the V12 interface. GPLv2 or later. */
#pragma once

#include <cstdint>

namespace gpssat {

constexpr unsigned capacity = 96;
constexpr uint16_t ubxMessage = 0x0135;  // UBX-NAV-SAT
constexpr unsigned ubxPayloadSize = 8 + 12 * capacity;

enum class Source { None, Ubx, Nmea };

struct Satellite {
  uint8_t system;
  uint8_t id;
  uint8_t signal;
  int8_t quality;  // UBX quality indicator, or -1 when NMEA did not report it.
  int8_t used;     // -1 when the receiver has not supplied fix membership.
};

void reset();
void ubxFrame(const uint8_t* payload, unsigned length, uint32_t now);
bool nmeaStart(const char* type);
void nmeaField(unsigned field, const char* text);
bool nmeaFrame(unsigned fields, uint32_t now);
Source source(uint32_t now);
bool satellite(unsigned slot, uint32_t now, Satellite& result);

}  // namespace gpssat
