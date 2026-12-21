/* Sender GNSS observations for the V12 interface. GPLv2 or later. */
#include "gps_satellites.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace gpssat {
namespace {

enum System : uint8_t { Gps, Sbas, Galileo, Beidou, Imes, Qzss, Glonass, Navic, SystemCount, Unknown = 255 };
constexpr uint32_t expiry = 350;  // 10 ms ticks
constexpr uint32_t sameEpoch = 50;

struct Entry {
  Satellite satellite;
  uint32_t seenAt;
  uint32_t signalAt;
};

struct GsaGroup {
  std::array<uint8_t, 12> ids;
  uint32_t seenAt;
  bool valid;
};

struct NmeaSentence {
  enum class Kind { None, Gsa, Gsv } kind;
  System system;
  System systemId;
  int parts;
  int part;
  int count;
  int mode;
  std::array<int, 12> ids;
  std::array<int, 4> signals;
};

std::array<Entry, capacity> entries{};
std::array<GsaGroup, SystemCount> gsa{};
unsigned count = 0;
uint32_t lastReport = 0;
Source reportSource = Source::None;
NmeaSentence nmea{};

System talkerSystem(const char* talker)
{
  if (!strncmp(talker, "GP", 2)) return Gps;
  if (!strncmp(talker, "GL", 2)) return Glonass;
  if (!strncmp(talker, "GA", 2)) return Galileo;
  if (!strncmp(talker, "GB", 2) || !strncmp(talker, "BD", 2)) return Beidou;
  if (!strncmp(talker, "GQ", 2) || !strncmp(talker, "QZ", 2)) return Qzss;
  if (!strncmp(talker, "GI", 2)) return Navic;
  return Unknown;
}

System gsaSystem(int id)
{
  static constexpr System ids[] = {Unknown, Gps, Glonass, Galileo, Beidou, Qzss, Navic};
  return id > 0 && id < int(std::size(ids)) ? ids[id] : Unknown;
}

Satellite nmeaSatellite(System system, int id)
{
  // NMEA revisions differ in the numbering used for several constellations.
  if ((system == Gps || system == Unknown) && id >= 33 && id <= 64)
    return {Sbas, uint8_t(id + 87), 0, -1, -1};
  if ((system == Gps || system == Unknown || system == Sbas) && id >= 120 && id <= 158)
    return {Sbas, uint8_t(id), 0, -1, -1};
  if ((system == Glonass || system == Unknown) && id >= 65 && id <= 96)
    return {Glonass, uint8_t(id - 64), 0, -1, -1};
  if ((system == Galileo || system == Unknown) && id >= 301 && id <= 336)
    return {Galileo, uint8_t(id - 300), 0, -1, -1};
  if ((system == Beidou || system == Unknown) && id >= 401 && id <= 463)
    return {Beidou, uint8_t(id - 400), 0, -1, -1};
  if (system == Beidou && id >= 201 && id <= 263)
    return {Beidou, uint8_t(id - 200), 0, -1, -1};
  if ((system == Gps || system == Qzss || system == Unknown) && id >= 193 && id <= 202)
    return {Qzss, uint8_t(id - 192), 0, -1, -1};
  if (id < 1 || id > 255) return {Unknown, 0, 0, -1, -1};
  return {system, uint8_t(id), 0, -1, -1};
}

int number(const char* text)
{
  if (!*text) return -1;
  unsigned value = 0;
  while (*text >= '0' && *text <= '9') {
    value = value * 10 + (*text++ - '0');
    if (value > 999) return -1;
  }
  return *text ? -1 : int(value);
}

void updateGsa(uint32_t now)
{
  auto mainSystem = nmea.systemId == Unknown ? nmea.system : nmea.systemId;
  std::array<uint8_t, SystemCount> next{};
  const auto clear = [&](System system) {
    gsa[system] = {{}, now, true};
  };
  if (mainSystem < SystemCount) clear(mainSystem);
  if (mainSystem == Gps) clear(Sbas);
  if (nmea.mode < 2) return;
  for (int id : nmea.ids) {
    const auto item = nmeaSatellite(mainSystem, id);
    if (!item.id || item.system >= SystemCount) continue;
    auto& group = gsa[item.system];
    if (!next[item.system]) clear(System(item.system));
    group.ids[next[item.system]++] = item.id;
  }
}

void updateGsv(Satellite item, uint32_t now)
{
  if (!item.id) return;
  int expired = -1;
  for (unsigned i = 0; i < count; ++i) {
    auto& entry = entries[i];
    const bool fresh = now - entry.seenAt < expiry;
    if (entry.satellite.system == item.system && entry.satellite.id == item.id) {
      // Multiple GSV sequences may report the same satellite on different signals.
      if (fresh && now - entry.signalAt < sameEpoch && item.signal < entry.satellite.signal)
        entry.seenAt = now;
      else
        entry = {item, now, now};
      return;
    }
    if (!fresh && expired < 0) expired = i;
  }
  if (expired >= 0)
    entries[expired] = {item, now, now};
  else if (count < entries.size())
    entries[count++] = {item, now, now};
}

}  // namespace

void reset()
{
  gsa = {};
  count = 0;
  reportSource = Source::None;
  nmea.kind = NmeaSentence::Kind::None;
}

Source source(uint32_t now)
{
  return now - lastReport < expiry ? reportSource : Source::None;
}

void ubxFrame(const uint8_t* data, unsigned length, uint32_t now)
{
  if (length < 8 || data[4] != 1 || length != 8u + 12u * data[5]) return;
  reportSource = Source::Ubx;
  lastReport = now;
  count = std::min<unsigned>(data[5], capacity);
  for (unsigned i = 0; i < count; ++i) {
    const auto* sv = data + 8 + i * 12;
    entries[i] = {{sv[0], sv[1], sv[2], int8_t(sv[8] & 7), int8_t((sv[8] >> 3) & 1)},
                  now, now};
  }
}

bool nmeaStart(const char* type)
{
  nmea = {};
  nmea.system = talkerSystem(type);
  nmea.systemId = Unknown;
  if (strlen(type) != 5) return false;
  if (!strcmp(type + 2, "GSV")) nmea.kind = NmeaSentence::Kind::Gsv;
  if (!strcmp(type + 2, "GSA")) nmea.kind = NmeaSentence::Kind::Gsa;
  return nmea.kind != NmeaSentence::Kind::None;
}

void nmeaField(unsigned field, const char* text)
{
  const int value = number(text);
  if (nmea.kind == NmeaSentence::Kind::Gsa) {
    if (field == 2) nmea.mode = value;
    else if (field >= 3 && field <= 14) nmea.ids[field - 3] = value;
    else if (field == 18) nmea.systemId = gsaSystem(value);
  } else if (nmea.kind == NmeaSentence::Kind::Gsv) {
    if (field == 1) nmea.parts = value;
    else if (field == 2) nmea.part = value;
    else if (field == 3) nmea.count = value;
    else if (field >= 4 && field <= 19) {
      const auto slot = (field - 4) / 4;
      const auto fieldInSlot = (field - 4) % 4;
      if (fieldInSlot == 0) nmea.ids[slot] = value;
      else if (fieldInSlot == 3) nmea.signals[slot] = value;
    }
  }
}

bool nmeaFrame(unsigned fields, uint32_t now)
{
  if (nmea.kind == NmeaSentence::Kind::Gsa) {
    if (fields < 18 || nmea.mode < 1 || nmea.mode > 3) return false;
    updateGsa(now);
    return true;
  }
  if (nmea.kind != NmeaSentence::Kind::Gsv || nmea.count < 0 ||
      nmea.part < 1 || nmea.part > nmea.parts) return false;
  const int rows = std::min(4, nmea.count - (nmea.part - 1) * 4);
  if (rows < 0 || fields < 4u + 4u * rows) return false;
  if (source(now) == Source::Ubx) return true;
  if (source(now) != Source::Nmea) count = 0;
  reportSource = Source::Nmea;
  lastReport = now;
  for (int i = 0; i < rows; ++i) {
    auto item = nmeaSatellite(nmea.system, nmea.ids[i]);
    item.signal = std::clamp(nmea.signals[i], 0, 99);
    updateGsv(item, now);
  }
  return true;
}

bool satellite(unsigned slot, uint32_t now, Satellite& result)
{
  const auto current = source(now);
  if (current == Source::None || slot >= count || now - entries[slot].seenAt >= expiry)
    return false;
  result = entries[slot].satellite;
  if (current == Source::Nmea && result.system < SystemCount) {
    const auto& group = gsa[result.system];
    if (group.valid && now - group.seenAt < expiry) {
      result.used = std::find(group.ids.begin(), group.ids.end(), result.id) != group.ids.end();
    }
  }
  return result.id != 0;
}

}  // namespace gpssat
