/* HelloRadio V12 model GPS recovery history. GPLv2 or later. */
#include "model_gps_history.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "crc.h"
#include "edgetx.h"
#include "hal/usb_driver.h"
#include "telemetry/crossfire.h"

namespace modelgps {
namespace {

constexpr tmr10ms_t pollInterval = 20;
constexpr tmr10ms_t pointInterval = 100;
constexpr tmr10ms_t trackDuration = 3000;
constexpr tmr10ms_t saveInterval = 1000;
constexpr int maxDelay = 18;  // 160 ms telemetry ticks
constexpr tmr10ms_t fixTimeout = (maxDelay + 1) * 16;
constexpr unsigned capacity = trackDuration / pointInterval + 1;
constexpr uint32_t format = 0x31535047;  // GPS1
constexpr char directory[] = LOGS_PATH "/GPS";

struct Snapshot {
  uint32_t version;
  uint32_t sequence;
  uint32_t count;
  std::array<Point, capacity> points;
  uint32_t checksum;
};
static_assert(sizeof(Snapshot) == 512);

Snapshot history{};
std::array<tmr10ms_t, capacity> ticks{};
char modelFile[LEN_MODEL_FILENAME + 1];
char modelName[LEN_MODEL_NAME + 1];
char path[sizeof(directory) + 2 * (LEN_MODEL_FILENAME + LEN_MODEL_NAME + 1) + 4];
tmr10ms_t lastPoll, lastSave, latestFix, segmentSample;
bool storageLoaded, dirty, receiving, observed;
int selectedSensor = -1;
// Telemetry can update GPS in its timer task. Keep SD access on the UI task.
std::atomic<bool> gpsPending{false};

bool valid(const Point& p)
{
  return (p.latitude || p.longitude) && p.latitude >= -90000000 && p.latitude <= 90000000 &&
         p.longitude >= -180000000 && p.longitude <= 180000000;
}

uint16_t checksum(const Snapshot& snapshot)
{
  return crc16(CRC_1021, reinterpret_cast<const uint8_t*>(&snapshot), offsetof(Snapshot, checksum));
}

bool canUseStorage() { return path[0] && sdMounted() && !usbPlugged(); }

bool read(unsigned slot, Snapshot& snapshot)
{
  path[std::strlen(path) - 1] = '0' + slot;
  FIL file;
  if (f_open(&file, path, FA_READ) != FR_OK) return false;
  UINT count = 0;
  const bool complete = f_read(&file, &snapshot, sizeof(snapshot), &count) == FR_OK &&
                        count == sizeof(snapshot);
  f_close(&file);
  if (!complete || snapshot.version != format || !snapshot.count || snapshot.count > capacity ||
      checksum(snapshot) != snapshot.checksum) return false;
  for (unsigned i = 0; i < snapshot.count; ++i) {
    if (!valid(snapshot.points[i]) || snapshot.points[i].gap > 1) return false;
  }
  return true;
}

void load()
{
  if (storageLoaded || !canUseStorage()) return;
  uint32_t sequence = 0;
  Snapshot candidate;
  for (unsigned slot = 0; slot < 2; ++slot) {
    if (!read(slot, candidate) || candidate.sequence <= sequence) continue;
    sequence = candidate.sequence;
    if (!observed) history = candidate;
  }
  history.sequence = sequence;
  storageLoaded = true;
}

void removeOldest()
{
  --history.count;
  std::memmove(history.points.data(), history.points.data() + 1, history.count * sizeof(Point));
  std::memmove(ticks.data(), ticks.data() + 1, history.count * sizeof(tmr10ms_t));
}

void changeModel(std::string_view file, std::string_view name, tmr10ms_t now)
{
  flush();
  file.copy(modelFile, file.size());
  modelFile[file.size()] = 0;
  name.copy(modelName, name.size());
  modelName[name.size()] = 0;
  path[0] = 0;
  if (!file.empty()) {
    auto* out = strAppend(path, LOGS_PATH "/GPS/");
    constexpr char hex[] = "0123456789abcdef";
    const auto encode = [&](std::string_view text) {
      for (uint8_t c : text) {
        *out++ = hex[c >> 4];
        *out++ = hex[c & 15];
      }
    };
    encode(file);
    encode("/");
    encode(name);
    strAppend(out, ".0");
  }
  history = {};
  storageLoaded = dirty = receiving = observed = false;
  selectedSensor = -1;
  lastSave = now - saveInterval;
}

void loadForModel(tmr10ms_t now)
{
  const auto* file = g_eeGeneral.currModelFilename;
  const auto* name = g_model.header.name;
  const std::string_view filename(file, strnlen(file, LEN_MODEL_FILENAME));
  const std::string_view model(name, strnlen(name, LEN_MODEL_NAME));
  if (filename != modelFile || model != modelName) changeModel(filename, model, now);
  if (!sdMounted()) storageLoaded = false;
  load();
}

bool noFixReported(const TelemetrySensor& gps)
{
  if (gps.id != GPS_ID) return false;
  for (unsigned i = 0; i < MAX_TELEMETRY_SENSORS; ++i) {
    const auto& sensor = g_model.telemetrySensors[i];
    auto& item = telemetryItems[i];
    if (sensor.id == gps.id && sensor.instance == 5 && sensor.unit == UNIT_RAW &&
        sensor.isAvailable() && item.isAvailable() && !item.isOld())
      return item.value <= 0;
  }
  return false;
}

bool readFix(Point& p, int& slot, int& delay)
{
  if (!TELEMETRY_STREAMING()) return false;
  for (unsigned i = 0; i < MAX_TELEMETRY_SENSORS; ++i) {
    const auto& sensor = g_model.telemetrySensors[i];
    if (sensor.unit != UNIT_GPS || !sensor.isAvailable() || IS_FAI_FORBIDDEN(MIXSRC_FIRST_TELEM + i * 3))
      continue;
    auto& item = telemetryItems[i];
    const int elapsed = item.getDelaySinceLastValue();
    if (elapsed < 0 || elapsed > maxDelay) continue;
    Point candidate{item.gps.latitude, item.gps.longitude, 0, 0};
    if (!valid(candidate) || noFixReported(sensor)) continue;
    const bool preferred = int(i) == selectedSensor || !std::strncmp(sensor.label, "GPS", TELEM_LABEL_LEN);
    if (slot >= 0 && !preferred) continue;
    const auto seconds = static_cast<gtime_t>(elapsed * 16 / 100);
    candidate.utc = g_rtcTime > seconds ? g_rtcTime - seconds : 0;
    p = candidate;
    slot = i;
    delay = elapsed;
    if (preferred) return true;
  }
  return slot >= 0;
}

void record(Point p, int slot, int delay, tmr10ms_t now)
{
  const bool gap = !receiving || slot != selectedSensor;
  receiving = true;
  if (!observed) history.count = 0;  // start a new trail after a reboot
  if (history.count && !gap) {
    const auto& last = history.points[history.count - 1];
    if (delay > 1 && last.latitude == p.latitude && last.longitude == p.longitude) return;
  }
  observed = dirty = true;
  selectedSensor = slot;
  latestFix = now - delay * 16;
  while (history.count && now - ticks[0] > trackDuration) removeOldest();
  if (!history.count || gap || now - segmentSample >= pointInterval) {
    if (history.count == capacity) removeOldest();
    segmentSample = now;
    p.gap = !history.count || gap;
    ++history.count;
  } else {
    p.gap = history.points[history.count - 1].gap;
  }
  history.points[history.count - 1] = p;
  ticks[history.count - 1] = now;
}

}  // namespace

void flush()
{
  if (!dirty || !canUseStorage()) return;
  load();
  lastSave = get_tmr10ms();
  if (sdCheckAndCreateDirectory(LOGS_PATH) || sdCheckAndCreateDirectory(directory)) return;

  Snapshot snapshot{};
  snapshot.version = format;
  snapshot.sequence = history.sequence + 1;
  snapshot.count = history.count;
  std::copy_n(history.points.begin(), history.count, snapshot.points.begin());
  snapshot.checksum = checksum(snapshot);
  // Keep the previous slot valid if power is interrupted during a write.
  path[std::strlen(path) - 1] = '0' + (snapshot.sequence % 2);
  FIL file;
  if (f_open(&file, path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return;
  UINT bytes = 0;
  const bool written = f_write(&file, &snapshot, sizeof(snapshot), &bytes) == FR_OK && bytes == sizeof(snapshot);
  const auto closed = f_close(&file);
  if (written && closed == FR_OK) {
    dirty = false;
    history.sequence = snapshot.sequence;
  }
}

void telemetryUpdated()
{
  gpsPending.store(true, std::memory_order_release);
}

void loadCurrent()
{
  loadForModel(get_tmr10ms());
}

void wakeup()
{
  if (!receiving && !dirty && !gpsPending.load(std::memory_order_relaxed)) return;
  const auto now = get_tmr10ms();
  if (now - lastPoll < pollInterval) return;
  lastPoll = now;
  loadForModel(now);

  const bool wasReceiving = receiving;
  if (gpsPending.exchange(false, std::memory_order_acquire)) {
    Point p;
    int slot = -1, delay = 0;
    if (readFix(p, slot, delay)) record(p, slot, delay, now);
    else receiving = false;
  } else if (receiving && (!TELEMETRY_STREAMING() || now - latestFix >= fixTimeout)) {
    receiving = false;
  }
  if (dirty && ((wasReceiving && !receiving) || now - lastSave >= saveInterval)) flush();
}

unsigned size() { return history.count; }
const Point& point(unsigned index) { return history.points[index]; }
bool live() { return receiving; }

int age()
{
  if (!history.count) return -1;
  if (observed) return (get_tmr10ms() - latestFix) / 100;
  const auto utc = point(history.count - 1).utc;
  return utc && g_rtcTime > 0 && static_cast<uint32_t>(g_rtcTime) >= utc
      ? static_cast<uint32_t>(g_rtcTime) - utc : -1;
}

}  // namespace modelgps
