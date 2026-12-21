/*
 * Six V12 cockpit layouts with instruments drawn directly to the LCD.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "design_cockpit.h"

#include <algorithm>
#include <climits>
#include <cmath>

#include "design_canvas.h"
#include "design_pages.h"
#include "edgetx.h"
#include "hal/adc_driver.h"
#include "radio_fields.h"
#include "strhelpers.h"
#include "telemetry/sensor_names.h"
#include "telemetry/telemetry.h"
#include "telemetry/telemetry_sensors.h"
#include "timers.h"
#include "ui_components.h"

namespace v12 {
namespace {

constexpr double degreesToRadians = 3.14159265358979323846 / 180.0;
constexpr int firstY = 37;
constexpr DesignBox fusionAttitudeBox{104, 35, 154, 129};
constexpr DesignBox vectorAttitudeBox{57, 39, 201, 149};
using Align = lv_text_align_t;
constexpr auto center = LV_TEXT_ALIGN_CENTER;
constexpr auto right = LV_TEXT_ALIGN_RIGHT;

struct Sensor {
  int value;
  uint8_t precision;
  uint8_t unit;

  int converted(uint8_t target, uint8_t targetPrecision = 0) const
  {
    return convertTelemetryValue(value, unit, precision, target, targetPrecision);
  }

  double decimal() const
  {
    constexpr double scales[] = {1, 10, 100, 1000};
    return value / scales[std::min<int>(precision, 3)];
  }
};

bool received(int index)
{
  const auto& sensor = g_model.telemetrySensors[index];
  auto& value = telemetryItems[index];
  return sensor.isAvailable() && value.isAvailable() && !value.isOld();
}

std::optional<Sensor> reading(const char* label)
{
  for (int i = 0; i < MAX_TELEMETRY_SENSORS; ++i) {
    const auto& sensor = g_model.telemetrySensors[i];
    if (strncasecmp(label, sensor.label, TELEM_LABEL_LEN) == 0 && received(i))
      return Sensor{telemetryItems[i].value, sensor.prec, sensor.unit};
  }
  return {};
}

std::string textReading(const char* label)
{
  for (int i = 0; i < MAX_TELEMETRY_SENSORS; ++i) {
    const auto& sensor = g_model.telemetrySensors[i];
    if (sensor.unit != UNIT_TEXT || strncasecmp(label, sensor.label, TELEM_LABEL_LEN) != 0 ||
        !received(i))
      continue;
    const auto& item = telemetryItems[i];
    std::string text(item.text, strnlen(item.text, sizeof(item.text)));
    const auto first = text.find_first_not_of(' ');
    if (first != std::string::npos) return text.substr(first, text.find_last_not_of(' ') - first + 1);
  }
  return {};
}

std::optional<int> integerReading(const char* label, uint8_t unit)
{
  const auto sensor = reading(label);
  if (!sensor || sensor->unit != unit) return {};
  return std::lround(sensor->decimal());
}

std::optional<int> heightMetres()
{
  for (const auto* name : {STR_SENSOR_GPSALT, STR_SENSOR_ALT}) {
    const auto value = reading(name);
    if (value && (value->unit == UNIT_METERS || value->unit == UNIT_FEET))
      return value->converted(UNIT_METERS);
  }
  return {};
}

std::optional<int> speedKmh()
{
  const auto speed = reading(STR_SENSOR_GSPD);
  if (!speed) return {};
  switch (speed->unit) {
    case UNIT_KMH: case UNIT_KTS: case UNIT_MPH:
    case UNIT_METERS_PER_SECOND: case UNIT_FEET_PER_SECOND:
      return speed->converted(UNIT_KMH);
    default: return {};
  }
}

std::optional<DesignPosition> position()
{
  for (int i = 0; i < MAX_TELEMETRY_SENSORS; ++i) {
    if (g_model.telemetrySensors[i].unit != UNIT_GPS || !received(i)) continue;
    const auto& gps = telemetryItems[i].gps;
    if ((gps.latitude || gps.longitude) && std::abs(int64_t(gps.latitude)) <= 90000000 &&
        std::abs(int64_t(gps.longitude)) <= 180000000)
      return DesignPosition{gps.latitude, gps.longitude};
  }
  return {};
}

std::optional<float> angle(const char* name)
{
  const auto value = reading(name);
  if (!value) return {};
  const auto decimal = static_cast<float>(value->decimal());
  if (value->unit == UNIT_RADIANS) return decimal / static_cast<float>(degreesToRadians);
  if (value->unit == UNIT_DEGREE) return decimal;
  return {};
}

struct Pack {
  std::optional<int> centivolts;
  std::optional<int> averageCellCentivolts;
  std::optional<int> remaining;
  std::array<std::optional<int>, MAX_CELLS> cells{};
  int count = 0;
};

std::optional<int> batteryVoltage(const char* label)
{
  const auto voltage = reading(label);
  if (voltage && voltage->unit == UNIT_VOLTS && voltage->value > 0)
    return voltage->converted(UNIT_VOLTS, 2);
  return {};
}

Pack pack()
{
  Pack result;
  const auto percentage = reading(STR_SENSOR_BATT_PERCENT);
  if (percentage && percentage->unit == UNIT_PERCENT)
    result.remaining = std::clamp(int(std::lround(percentage->decimal())), 0, 100);

  // Betaflight can send its average cell voltage in RxBt. The CRSF field also
  // carries pack voltage, so only accept readings in the single-cell range.
  const auto rxVoltage = batteryVoltage(STR_SENSOR_BATT);
  if (rxVoltage && *rxVoltage >= 100 && *rxVoltage <= 450)
    result.averageCellCentivolts = rxVoltage;

  for (int i = 0; i < MAX_TELEMETRY_SENSORS; ++i) {
    const auto& sensor = g_model.telemetrySensors[i];
    if (sensor.type != TELEM_TYPE_CUSTOM || sensor.unit != UNIT_CELLS || !received(i)) continue;
    const auto& values = telemetryItems[i].cells;
    result.count = std::min<int>(values.count, MAX_CELLS);
    int total = 0, valid = 0;
    for (int cell = 0; cell < result.count; ++cell) {
      if (!values.values[cell].state) continue;
      result.cells[cell] = values.values[cell].value;
      total += *result.cells[cell];
      ++valid;
    }
    if (valid && valid == result.count) {
      result.centivolts = total;
      if (valid == values.count) result.averageCellCentivolts = (total + valid / 2) / valid;
    }
    if (valid) return result;
  }

  result.centivolts = batteryVoltage(STR_SENSOR_VFAS);
  if (!result.centivolts) result.centivolts = rxVoltage;
  return result;
}

struct FlightData {
  std::string timer = "--:--", timerName = "TIMER", mode;
  std::string radio = "NO LINK", gps = "NO GPS";
  std::optional<int> timerProgress, percent, speed, height, signal;
  std::optional<int> linkQuality, rssi, snr;
  std::string rfPower, videoLabel, videoValue;
  std::optional<DesignPosition> gpsPosition;
  int tx = 0;
  std::optional<int> txLevel, txWarning;
  bool txLow = false;
  Pack battery;
};

FlightData readFlight(std::optional<VideoChannel> video)
{
  FlightData data;
  const int phase = getFlightMode();
  const auto& phaseData = g_model.flightModeData[phase];
  data.mode = textReading(STR_SENSOR_FLIGHT_MODE);
  if (data.mode.empty()) {
    data.mode.assign(phaseData.name, strnlen(phaseData.name, LEN_FLIGHT_MODE_NAME));
    if (data.mode.empty()) data.mode = "FM" + std::to_string(phase);
  }
  for (int i = 0; i < TIMERS; ++i) {
    const auto& timer = g_model.timers[i];
    if (!timer.mode) continue;
    int seconds = timersStates[i].val;
    if (timer.start && timer.showElapsed) seconds = int(timer.start) - seconds;
    if (timer.start) data.timerProgress = 100 * std::clamp(seconds, 0, int(timer.start)) / timer.start;
    data.timer = getTimerString(seconds);
    if (timer.name[0]) data.timerName.assign(timer.name, strnlen(timer.name, LEN_TIMER_NAME));
    break;
  }
  if (TELEMETRY_STREAMING()) {
    const auto* stat = getRxStatLabels();
    data.signal = TELEMETRY_RSSI();
    if (stat->max > 0) data.percent = std::clamp(100 * *data.signal / stat->max, 0, 100);
    data.radio = std::to_string(*data.signal) + stat->unit;
    data.linkQuality = integerReading(STR_SENSOR_RX_QUALITY, UNIT_PERCENT);
    if (!data.linkQuality && strcmp(stat->unit, "%") == 0) data.linkQuality = data.signal;
    for (const auto* label : {STR_SENSOR_RX_RSSI1, STR_SENSOR_RX_RSSI2}) {
      const auto antenna = integerReading(label, UNIT_DBM);
      if (antenna && *antenna && *antenna >= -160 && *antenna <= 160) {
        const int strength = -std::abs(*antenna);
        if (!data.rssi || strength > *data.rssi) data.rssi = strength;
      }
    }
    data.snr = integerReading(STR_SENSOR_RX_SNR, UNIT_DB);
    if (const auto power = reading(STR_SENSOR_TX_POWER)) {
      if (power->unit == UNIT_MILLIWATTS || power->unit == UNIT_DBM)
        data.rfPower = std::to_string(int(std::lround(power->decimal()))) +
                       (power->unit == UNIT_MILLIWATTS ? " mW" : " dBm");
    }
    const auto channel = integerReading(STR_SENSOR_VTX_CHAN, UNIT_RAW);
    const auto frequency = integerReading(STR_SENSOR_VTX_FREQ, UNIT_RAW);
    if ((channel && *channel > 0) || (frequency && *frequency > 0)) {
      data.videoLabel = "VTX";
      const auto band = textReading(STR_SENSOR_VTX_BAND);
      if (!band.empty()) data.videoLabel += " " + band;
      if (channel && *channel > 0) data.videoLabel += " CH" + std::to_string(*channel);
      if (frequency && *frequency > 0) data.videoValue = std::to_string(*frequency) + " MHz";
    } else if (video) {
      data.videoLabel = video->band ? "VTX B" + std::to_string(video->band) : "VTX";
      if (video->channel) data.videoLabel += " CH" + std::to_string(video->channel);
      if (video->frequency) data.videoValue = std::to_string(video->frequency) + " MHz";
    }
  }
  data.gpsPosition = position();
  if (data.gpsPosition) {
    const auto sats = reading(STR_SENSOR_SATELLITES);
    data.gps = sats ? "GPS " + std::to_string(sats->value) + " SAT" : "GPS LIVE";
  }
  data.height = heightMetres();
  data.speed = speedKmh();
  data.tx = getBatteryVoltage();
  const auto range = radioBatteryRange();
  if (range.maximum > range.minimum) {
    const int min = range.minimum * 10, span = (range.maximum - range.minimum) * 10;
    if (data.tx)
      data.txLevel = 100 * (std::clamp(data.tx, min, min + span) - min) / span;
    data.txWarning = 100 * (std::clamp(range.warning * 10, min, min + span) - min) / span;
  }
  data.txLow = data.tx && data.tx <= range.warning * 10;
  data.battery = pack();
  return data;
}

std::string unit(std::optional<int> value, const char* suffix)
{
  return value ? std::to_string(*value) + suffix : "--";
}

std::string volts(std::optional<int> value)
{
  return value ? getValueWithUnit(*value, UNIT_VOLTS, PREC2) : "--";
}

std::optional<int> flightOrTxVoltage(const FlightData& data)
{
  if (data.battery.centivolts) return data.battery.centivolts;
  return data.tx ? std::optional<int>(data.tx) : std::nullopt;
}

void caption(DesignCanvas& ui, DesignBox box, const std::string& label, const std::string& value,
             Align align = LV_TEXT_ALIGN_LEFT, DesignFont size = DesignFont::Value)
{
  ui.text(box.x, box.y, box.w, label, ui.muted, DesignFont::Small, align);
  ui.text(box.x, box.y + 13, box.w, value, ui.ink, size, align);
}

void radioBars(DesignCanvas& ui, DesignBox box, std::optional<int> level)
{
  for (int i = 0; i < 5; ++i) {
    const int w = box.w / 5;
    const int h = (i + 1) * box.h / 5;
    const auto color = level && *level >= (i + 1) * 18 ? ui.accent : ui.rule;
    ui.fill({box.x + i * w, box.bottom() - h + 1, w - 3, h}, color);
  }
}

void batteryIcon(DesignCanvas& ui, DesignBox box, std::optional<int> level, bool warning)
{
  ui.border(box, ui.ink, 2);
  ui.fill({box.right() + 1, box.y + box.h / 3, 3, box.h / 3}, ui.ink);
  const int segments = std::clamp((box.w - 6) / 2, 1, 5);
  const int width = (box.w - 6) / segments;
  for (int i = 0; i < segments; ++i) {
    const bool lit = level && i * 100 < *level * segments;
    ui.fill({box.x + 3 + i * width, box.y + 3, width - 1, box.h - 6},
            lit ? warning ? ui.warning : ui.accent : ui.rule);
  }
}

void dial(DesignCanvas& ui, int x, int y, int radius, const std::string& label,
          const std::string& value, std::optional<int> progress, bool timer = false)
{
  ui.dot(x, y, radius, ui.surface);
  ui.arc(x, y, radius, 0, 360, ui.muted);
  ui.arc(x, y, radius - 4, 140, 400, ui.rule);
  for (int i = 0; i < 20; ++i) {
    const auto color = progress && i * 5 < *progress ? ui.accent : ui.rule;
    ui.arc(x, y, radius - 4, 140 + 13 * i, 150 + 13 * i, color, 3);
  }
  for (int i = 0; i <= 20; ++i) {
    const double a = (140 + 13 * i) * degreesToRadians;
    const auto xx = std::cos(a), yy = std::sin(a);
    const int inside = radius - (i % 5 == 0 ? 12 : 9);
    ui.line(x + int(xx * inside), y + int(yy * inside),
            x + int(xx * (radius - 7)), y + int(yy * (radius - 7)), ui.muted);
  }
  ui.text(x - radius + 8, y - 22, 2 * radius - 16, label, ui.muted, DesignFont::Small, center);
  ui.text(x - radius + 8, y - 8, 2 * radius - 16, value, ui.accent,
          timer ? DesignFont::Hero : DesignFont::Value, center);
  if (!timer) return;
  if (progress) ui.text(x - 24, y + 23, 48, unit(progress, "%"), ui.muted, DesignFont::Small, center);
}

enum class HorizonStyle { PitchLadder, ReferenceLine };

void fillShadedHorizon(DesignCanvas& ui, DesignBox field, float sn, float cs, float pitchOffset,
                       lv_color_t sky, lv_color_t ground)
{
  // Shade by distance from the horizon, so the lit edges rotate with the scene.
  constexpr std::array<int, 7> boundaries{-56, -34, -16, 0, 14, 30, 52};
  const auto shade = [](lv_color_t color, int amount) {
    return lv_color_mix(amount < 0 ? lv_color_black() : lv_color_white(), color, std::abs(amount));
  };
  const std::array<lv_color_t, 8> colors{
      shade(sky, -62), shade(sky, -26), shade(sky, 5), shade(sky, 42),
      shade(ground, 37), shade(ground, 3), shade(ground, -26), shade(ground, -67)};
  if (std::abs(sn) < .001f) {
    // At level or inverted bank, adjacent rows share each horizontal band.
    int from = field.y;
    for (int y = field.y; y <= field.bottom(); ++y) {
      const float height = (y - (field.y + field.h / 2)) * cs - pitchOffset;
      const auto band = std::upper_bound(boundaries.begin(), boundaries.end(), height);
      const auto color = colors[band - boundaries.begin()];
      const float nextHeight = height + cs;
      if (y == field.bottom() || band != std::upper_bound(boundaries.begin(), boundaries.end(), nextHeight)) {
        ui.fill({field.x, from, field.w, y + 1 - from}, color);
        from = y + 1;
      }
    }
    return;
  }
  std::array<lv_color_t, LCD_W> pixels;
  const float inverseSin = 1.f / sn;
  const int end = field.right() + 1;
  for (int y = field.y; y <= field.bottom(); ++y) {
    const float height = (y - (field.y + field.h / 2)) * cs - pitchOffset;
    int from = field.x;
    const int direction = sn > 0 ? -1 : 1;
    int color = sn > 0 ? int(boundaries.size()) : 0;
    for (size_t i = 0; i < boundaries.size(); ++i, color += direction) {
      const int threshold = sn > 0 ? boundaries[color - 1] : boundaries[color];
      const float boundary = field.center() + (height - threshold) * inverseSin;
      const float firstRight = sn > 0 ? std::floor(boundary) + 1 : std::ceil(boundary);
      const int to = int(std::clamp(firstRight, float(field.x), float(end)));
      std::fill(pixels.begin() + (from - field.x), pixels.begin() + (to - field.x), colors[color]);
      from = to;
      if (from == end) break;
    }
    std::fill(pixels.begin() + (from - field.x), pixels.begin() + field.w, colors[color]);
    ui.colorRow(field.x, y, pixels.data(), field.w);
  }
}

void horizon(DesignCanvas& ui, DesignBox box, const FlightAttitude& attitude,
             HorizonStyle style = HorizonStyle::PitchLadder)
{
  const bool ladder = style == HorizonStyle::PitchLadder;
  const bool available = attitude.roll && attitude.pitch;
  const int cx = box.center(), cy = box.y + box.h / 2;
  const int left = box.x + 5, edge = box.right() - 5;
  const DesignBox field{left, box.y + 5, box.w - 10, box.h - 10};
  const auto shade = !ladder && !theme.light ? LV_OPA_30 : LV_OPA_TRANSP;
  const auto sky = lv_color_mix(lv_color_black(), ladder ? lv_color_make(35, 92, 142) :
                               lv_color_make(34, 84, 125), shade);
  const auto ground = lv_color_mix(lv_color_black(), ladder ? lv_color_make(111, 73, 41) :
                                  lv_color_make(54, 100, 79), shade);
  if (!available) {
    if (ladder) ui.line(left + 2, cy, edge - 2, cy, ui.rule);
    ui.text(box.x + 3, cy + 14, box.w - 6, "NO ATTITUDE", ui.muted, DesignFont::Small, center);
  } else {
    // Betaflight reports positive pitch for nose-down. The horizon moves
    // opposite to the aircraft's roll and pitch.
    const float bank = -*attitude.roll * static_cast<float>(degreesToRadians);
    const float sn = std::sin(bank), cs = std::cos(bank);
    constexpr float pixelsPerDegree = 2.f;
    const float pitchDegrees = std::clamp(-*attitude.pitch, -90.f, 90.f);
    const float offset = pitchDegrees * pixelsPerDegree;
    const int top = box.y + 5, bottom = box.bottom() - 5;
    if (ladder) {
      for (int y = top; y <= bottom; ++y) {
        const float distance = (y - cy) * cs - offset;
        if (std::abs(sn) < .001f) {
          ui.fill({left, y, edge - left + 1, 1}, distance < 0 ? sky : ground);
        } else {
          const float boundary = cx + distance / sn;
          const float firstRight = sn > 0 ? std::floor(boundary) + 1 : std::ceil(boundary);
          const int split = int(std::clamp(firstRight, float(left), float(edge + 1)));
          ui.fill({left, y, split - left, 1}, sn > 0 ? ground : sky);
          ui.fill({split, y, edge - split + 1, 1}, sn > 0 ? sky : ground);
        }
      }
      const auto inside = [&](int x, int y) {
        return x >= left && x <= edge && y >= top && y <= bottom;
      };
      for (int degrees = -90; degrees <= 90; degrees += 10) {
        const float vertical = (pitchDegrees - degrees) * pixelsPerDegree;
        const int width = degrees == 0 ? 44 : degrees % 20 == 0 ? 24 : 15;
        const auto px = [&](int x) { return cx + int(std::lround(x * cs - vertical * sn)); };
        const auto py = [&](int x) { return cy + int(std::lround(x * sn + vertical * cs)); };
        int first = -width, last = width;
        while (first < last && !inside(px(first), py(first))) ++first;
        while (last > first && !inside(px(last), py(last))) --last;
        if (last > first) {
          ui.line(px(first), py(first), px(last), py(last), ui.ink);
          const int labelX = px(width + 12) - 8, labelY = py(width + 12) - 5;
          if (degrees != 0 && inside(labelX, labelY) && inside(labelX + 15, labelY + 10))
            ui.text(labelX, labelY, 16, std::to_string(std::abs(degrees)), ui.ink, DesignFont::Small, center);
        }
      }
    } else {
      fillShadedHorizon(ui, field, sn, cs, offset, sky, ground);
    }
  }
  if (!ladder) {
    const auto edgeShadow = lv_color_mix(lv_color_black(), theme.panel(), LV_OPA_60);
    const auto edgeLight = lv_color_mix(lv_color_white(), theme.panel(), LV_OPA_20);
    ui.line(left - 1, field.y - 1, edge + 1, field.y - 1, edgeShadow);
    ui.line(left - 1, field.y, left - 1, field.bottom(), edgeShadow);
    ui.line(left - 1, field.bottom() + 1, edge + 1, field.bottom() + 1, edgeLight);
    ui.line(edge + 1, field.y, edge + 1, field.bottom(), edgeLight);
    const auto reference = available ? lv_color_make(189, 205, 213) : ui.rule;
    paintDash(ui, left + 3, cy, cx - 22, cy, reference);
    paintDash(ui, cx + 22, cy, edge - 3, cy, reference);
  }
  const int wing = ladder ? 28 : 18;
  const auto marker = ladder || !available ? ui.warning :
                      Theme::readableAccent(ui.accent, ground);
  ui.line(cx - wing, cy, cx - 9, cy, marker);
  ui.line(cx + 9, cy, cx + wing, cy, marker);
  ui.line(cx - 9, cy, cx, cy + 4, marker);
  ui.line(cx, cy + 4, cx + 9, cy, marker);
}

bool timeGap(uint32_t next, uint32_t previous)
{
  return next - previous > 180;
}

void trace(DesignCanvas& ui, DesignBox box, const DesignFlightHistory& history, bool altitude)
{
  if (altitude) ui.fill(box, ui.surface);
  else ui.frame(box);
  ui.text(box.x + 5, box.y + 4, box.w - 10, altitude ? "ALTITUDE (m)" : getRxStatLabels()->label,
          ui.muted, DesignFont::Small);
  constexpr int timeColumns = DesignFlightHistory::capacity;
  constexpr int interval = (timeColumns - 1) * 100;
  const int left = box.x + 30, edge = box.right() - 6;
  const int top = box.y + 20, bottom = box.bottom() - 17;
  const auto measurement = [&](int i) -> const std::optional<int>& {
    return altitude ? history.at(i).height : history.at(i).signal;
  };
  int low = 0, high = altitude ? 0 : getRxStatLabels()->max;
  bool available = false;
  for (int i = 0; i < history.size(); ++i) {
    const auto& value = measurement(i);
    if (!value) continue;
    if (altitude && !available) low = high = *value;
    low = std::min(low, *value);
    high = std::max(high, *value);
    available = true;
  }
  const int64_t minimum = altitude ? std::min<int64_t>(0, low) : low;
  const int64_t maximum = std::max<int64_t>(minimum + 25, high);
  const uint32_t latest = history.size() ? history.at(history.size() - 1).time : 0;
  const auto xAt = [&](int i) {
    const uint32_t age = std::min<uint32_t>(latest - history.at(i).time, interval);
    return edge - int(age * (edge - left) / interval);
  };
  const auto yAt = [&](int value) {
    return bottom - int((std::clamp<int64_t>(value, minimum, maximum) - minimum) *
                        (bottom - top) / (maximum - minimum));
  };
  const auto segments = [&](const auto& render) {
    for (int i = 1; i < history.size(); ++i) {
      const auto& before = history.at(i - 1);
      const auto& after = history.at(i);
      if (latest - after.time > interval || !measurement(i - 1) || !measurement(i) ||
          timeGap(after.time, before.time)) continue;
      render(xAt(i - 1), yAt(*measurement(i - 1)), xAt(i), yAt(*measurement(i)));
    }
  };
  if (altitude) {
    const auto fill = lv_color_mix(ui.accent, ui.surface, 70);
    segments([&](int fromX, int fromY, int toX, int toY) {
      for (int x = fromX; x <= toX; ++x) {
        const int y = toX == fromX ? toY : fromY + (toY - fromY) * (x - fromX) / (toX - fromX);
        ui.line(x, y, x, bottom, fill);
      }
    });
  }
  for (int i = 0; i <= 4; ++i) {
    const int y = top + (bottom - top) * i / 4;
    const int x = left + (edge - left) * i / 4;
    ui.line(left, y, edge, y, ui.rule);
    ui.line(x, top, x, bottom, ui.rule);
    if (altitude || i % 2 == 0)
      ui.text(box.x + 2, y - 5, 25, std::to_string(maximum - (maximum - minimum) * i / 4),
              ui.muted, DesignFont::Small, right);
  }
  segments([&](int x, int y, int endX, int endY) { ui.line(x, y, endX, endY, ui.accent); });
  if (available) {
    const int index = history.size() - 1;
    if (measurement(index)) ui.dot(xAt(index), yAt(*measurement(index)), 1, ui.accent);
  } else {
    ui.text(left, (top + bottom) / 2 - 5, edge - left, "NO HISTORY", ui.muted, DesignFont::Small, center);
  }
  ui.text(left, bottom + 3, 32, "-63s", ui.muted, DesignFont::Small);
  if (altitude) {
    constexpr int ticks[] = {47, 31, 16};
    for (int i = 0; i < 3; ++i)
      ui.text(left + (edge - left) * (i + 1) / 4 - 15, bottom + 3, 30,
              "-" + std::to_string(ticks[i]), ui.muted, DesignFont::Small, center);
  }
  ui.text(edge - 34, bottom + 3, 34, "NOW", ui.muted, DesignFont::Small, right);
}

struct Metres { double east, north; };

Metres offsetFrom(DesignPosition point, DesignPosition origin)
{
  constexpr double metresPerDegree = 111195;
  const double latitude = (double(point.latitude) + origin.latitude) / 2e6 * degreesToRadians;
  const double lon = std::remainder((double(point.longitude) - origin.longitude) / 1e6, 360.0);
  return {lon * metresPerDegree * std::cos(latitude),
          (double(point.latitude) - origin.latitude) * metresPerDegree / 1e6};
}

std::optional<int> originDistance(const FlightData& data, const DesignFlightHistory& history)
{
  if (!history.origin() || !data.gpsPosition) return {};
  const auto delta = offsetFrom(*data.gpsPosition, *history.origin());
  return int(std::lround(std::hypot(delta.east, delta.north)));
}

void route(DesignCanvas& ui, DesignBox box, const DesignFlightHistory& history,
           const std::optional<DesignPosition>& live)
{
  ui.frame(box);
  ui.text(box.x + 6, box.y + 6, 19, "N", ui.muted, DesignFont::Small);
  ui.line(box.x + 11, box.y + 18, box.x + 11, box.y + 29, ui.muted);
  ui.line(box.x + 8, box.y + 21, box.x + 11, box.y + 18, ui.muted);
  ui.line(box.x + 11, box.y + 18, box.x + 14, box.y + 21, ui.muted);
  if (!history.origin()) {
    ui.text(box.x + 5, box.y + box.h / 2, box.w - 10, "WAITING FOR GPS",
            ui.muted, DesignFont::Small, center);
    return;
  }
  const auto origin = *history.origin();
  double west = 0, east = 0, south = 0, north = 0;
  const auto include = [&](DesignPosition position) {
    const auto point = offsetFrom(position, origin);
    west = std::min(west, point.east); east = std::max(east, point.east);
    south = std::min(south, point.north); north = std::max(north, point.north);
  };
  for (int i = 0; i < history.size(); ++i) {
    const auto& sample = history.at(i);
    if (sample.gps) include(*sample.gps);
  }
  if (live) include(*live);
  const double scale = std::min((box.w - 40) / std::max(east - west, 25.0),
                                (box.h - 47) / std::max(north - south, 25.0));
  const auto at = [&](DesignPosition point) {
    const auto delta = offsetFrom(point, origin);
    return lv_point_t{lv_coord_t(box.center() + int((delta.east - (west + east) / 2) * scale)),
                     lv_coord_t(box.y + (box.h - 13) / 2 -
                                int((delta.north - (south + north) / 2) * scale))};
  };
  for (int i = 0; i < history.size(); ++i) {
    const auto& sample = history.at(i);
    if (!sample.gps) continue;
    const auto p = at(*sample.gps);
    ui.dot(p.x, p.y, 1, ui.muted);
  }
  const auto start = at(origin);
  ui.border({start.x - 3, start.y - 3, 7, 7}, ui.warning);
  if (live) {
    const auto p = at(*live);
    ui.line(p.x, p.y - 5, p.x - 4, p.y + 4, ui.accent);
    ui.line(p.x, p.y - 5, p.x + 4, p.y + 4, ui.accent);
    ui.line(p.x - 4, p.y + 4, p.x + 4, p.y + 4, ui.accent);
  }
  const int ruler = std::max(1, int(38 / scale));
  const int rulerWidth = int(std::min(38.0, scale * ruler));
  const int y = box.bottom() - 11;
  ui.line(box.x + 8, y, box.x + 8 + rulerWidth, y, ui.ink);
  ui.line(box.x + 8, y - 2, box.x + 8, y + 2, ui.ink);
  ui.line(box.x + 8 + rulerWidth, y - 2, box.x + 8 + rulerWidth, y + 2, ui.ink);
  ui.text(box.x + 52, y - 5, box.w - 57,
          live ? std::to_string(ruler) + " m" : "LAST GPS", ui.muted, DesignFont::Small);
}

void tape(DesignCanvas& ui, DesignBox box, const char* label, std::optional<int> value,
          int span, const char* suffix)
{
  caption(ui, {box.x, box.y, box.w / 2, box.h}, label, unit(value, suffix), LV_TEXT_ALIGN_LEFT,
          DesignFont::Label);
  const int x = box.x + box.w / 2 + 5, width = box.w / 2 - 8;
  const int y = box.y + 20;
  const int extent = std::max(span, value ? int(std::min<int64_t>(
      (int64_t(*value) + span - 1) / span * span, INT_MAX)) : span);
  ui.line(x, y, x + width, y, ui.rule);
  for (int i = 0; i <= 6; ++i) {
    const int tick = x + width * i / 6;
    ui.line(tick, y - (i % 3 == 0 ? 9 : 5), tick, y + 2, ui.muted);
    if (i % 3 == 0) {
      const auto alignment = i == 0 ? LV_TEXT_ALIGN_LEFT : i == 6 ? right : center;
      const int start = i == 0 ? tick : i == 6 ? tick - 23 : tick - 11;
      ui.text(start, y + 4, 23, std::to_string(int64_t(extent) * i / 6),
              ui.muted, DesignFont::Small, alignment);
    }
  }
  if (value) {
    const int point = x + int(width * int64_t(std::clamp(*value, 0, extent)) / extent);
    ui.fill({point - 1, y - 10, 3, 14}, ui.accent);
  }
}

void cellStrip(DesignCanvas& ui, const Pack& battery, int y)
{
  if (!battery.count) return;
  int minimum = INT_MAX, maximum = 0;
  for (int i = 0; i < battery.count; ++i) {
    if (!battery.cells[i]) continue;
    minimum = std::min(minimum, *battery.cells[i]);
    maximum = std::max(maximum, *battery.cells[i]);
  }
  const int w = 298 / battery.count;
  for (int i = 0; i < battery.count; ++i) {
    const int x = 10 + i * w;
    ui.line(x + 5, y - 5, x + w - 5, y - 5, ui.rule);
    if (battery.cells[i]) {
      const int delta = maximum - minimum;
      const int marker = delta ? x + 5 + (*battery.cells[i] - minimum) * (w - 10) / delta :
                                 x + w / 2;
      ui.dot(marker, y - 5, 1, *battery.cells[i] == minimum && delta >= 10 ? ui.warning : ui.accent);
    }
    const auto label = std::to_string(i + 1) + " " + volts(battery.cells[i]);
    ui.text(x, y, w - 1, label, ui.muted, DesignFont::Small, center);
  }
}

void orbit(DesignCanvas& ui, const FlightData& data, const std::string& model)
{
  dial(ui, 68, 109, 59, data.timerName, data.timer, data.timerProgress, true);
  dial(ui, 165, 109, 36, "LINK", data.radio, data.percent);
  dial(ui, 260, 109, 46, data.battery.centivolts ? "PACK" : "TX",
       volts(flightOrTxVoltage(data)), data.battery.centivolts ? data.battery.remaining : data.txLevel);
  ui.line(12, 186, 308, 186, ui.muted);
  ui.icon(DesignIcon::Radio, 14, 195, ui.ink);
  ui.text(32, 192, 111, data.gps, ui.accent, DesignFont::Label);
  ui.line(154, 193, 154, 213, ui.rule);
  ui.text(164, 191, 139, model, ui.ink, DesignFont::Bold, right);
  ui.text(32, 209, 113, unit(data.speed, " km/h") + "  " + unit(data.height, " m"),
          ui.muted, DesignFont::Small);
  ui.text(158, 211, 145, "L/R  VIEWS", ui.muted, DesignFont::Small, right);
}

void positionReadout(DesignCanvas& ui, int x, int y, int width, const FlightData& data, lv_color_t labelInk)
{
  ui.text(x, y, width, "POSITION", labelInk, DesignFont::Small);
  ui.text(x, y + 13, width, data.gps, ui.accent, DesignFont::Label);
}

void vector(DesignCanvas& ui, const FlightData& data, const FlightAttitude& attitude)
{
  paintChamfer(ui, {10, 39, 43, 149}, 5, ui.surface, ui.muted);
  ui.text(14, 44, 34, "BAT", ui.ink, DesignFont::Small);
  batteryIcon(ui, {16, 59, 27, 13}, data.txLevel, data.txLow);
  ui.text(13, 74, 37, volts(data.tx ? std::optional<int>(data.tx) : std::nullopt),
          ui.accent, DesignFont::Small, center);
  ui.line(14, 90, 48, 90, ui.muted);
  ui.text(14, 95, 34, "LINK", ui.ink, DesignFont::Small);
  radioBars(ui, {16, 112, 31, 24}, data.percent);
  ui.text(13, 140, 37, data.radio, ui.accent, DesignFont::Small, center);
  ui.line(14, 155, 48, 155, ui.rule);
  ui.text(14, 160, 34, "LINK %", ui.ink, DesignFont::Small);
  ui.text(14, 172, 34, unit(data.percent, "%"), ui.accent, DesignFont::Small);

  drawFlightAttitude(ui, attitude);
  paintChamfer(ui, {263, 39, 46, 149}, 5, ui.surface, ui.muted);
  ui.text(267, 44, 38, "ALT m", ui.ink, DesignFont::Small, center);
  const int current = 113;
  for (int i = -3; i <= 3; ++i) {
    const int y = current + i * 17;
    ui.line(267, y, 267 + (i % 2 ? 5 : 10), y, ui.muted);
    if (data.height && i)
      ui.text(278, y - 5, 28, std::to_string(int64_t(*data.height) - i * 10),
              ui.ink, DesignFont::Small, center);
  }
  paintChamfer(ui, {266, current - 9, 40, 18}, 4,
               data.height ? ui.selected : ui.surface, data.height ? ui.accent : ui.rule);
  ui.text(270, current - 6, 32, unit(data.height, ""), data.height ? ui.accent : ui.muted,
          DesignFont::Label, center);

  paintChamfer(ui, {9, 192, 116, 35}, 5, ui.surface, ui.rule);
  ui.text(17, 194, 96, data.timerName, ui.ink, DesignFont::Small);
  ui.text(18, 204, 100, data.timer, ui.accent, DesignFont::Value);
  ui.line(129, 195, 129, 223, ui.rule);
  ui.text(137, 198, 76, "SPEED", ui.muted, DesignFont::Small);
  ui.text(137, 211, 76, unit(data.speed, " km/h"), ui.accent, DesignFont::Label);
  ui.line(218, 196, 218, 223, ui.rule);
  positionReadout(ui, 228, 198, 74, data, ui.muted);
}

void pulse(DesignCanvas& ui, const FlightData& data, const DesignFlightHistory& history,
           const std::string& model)
{
  paintCorners(ui, {11, 40, 140, 70}, 7, ui.ink);
  if (data.timer == "--:--") ui.text(18, 54, 127, data.timer, ui.accent, DesignFont::Value);
  else ui.matrixClock(17, 48, 128, data.timer);
  ui.text(17, 91, 128, data.timerName + "  /  TX", ui.ink, DesignFont::Small);
  paintCorners(ui, {160, 40, 149, 70}, 7, ui.ink);
  ui.border({167, 46, 90, 13}, ui.muted);
  ui.gauge({169, 48, 86, 9}, data.battery.centivolts ? data.battery.remaining : data.txLevel,
           true, ui.accent);
  ui.text(260, 45, 44, volts(flightOrTxVoltage(data)), ui.accent, DesignFont::Small, right);
  ui.text(167, 67, 45, "Model", ui.ink, DesignFont::Small);
  ui.text(218, 67, 83, model, ui.accent, DesignFont::Small);
  ui.text(167, 82, 45, "Mode", ui.ink, DesignFont::Small);
  ui.text(218, 82, 83, data.mode, ui.accent, DesignFont::Small);
  ui.text(167, 97, 45, "GPS", ui.ink, DesignFont::Small);
  ui.text(218, 97, 83, data.gps, ui.accent, DesignFont::Small);
  ui.line(11, 114, 308, 114, ui.muted);
  paintCorners(ui, {11, 119, 122, 102}, 6, ui.ink);
  ui.text(17, 122, 104, "LINK", ui.ink, DesignFont::Bold);
  radioBars(ui, {19, 142, 49, 21}, data.percent);
  ui.text(73, 148, 51, data.radio, ui.accent, DesignFont::Small, right);
  ui.line(18, 170, 125, 170, ui.muted);
  ui.text(18, 177, 31, "ALT", ui.ink, DesignFont::Small);
  ui.text(61, 177, 63, unit(data.height, " m"), ui.accent, DesignFont::Small, right);
  ui.text(18, 195, 31, "SPD", ui.ink, DesignFont::Small);
  ui.text(61, 195, 63, unit(data.speed, " km/h"), ui.accent, DesignFont::Small, right);
  trace(ui, {140, 119, 168, 102}, history, false);
}

void atlas(DesignCanvas& ui, const FlightData& data, const DesignFlightHistory& history)
{
  const DesignBox map{11, 43, 207, 165};
  route(ui, map, history, data.gpsPosition);
  ui.border(map, ui.muted);
  for (int i = 1; i < 6; ++i) {
    const int x = map.x + i * map.w / 6;
    ui.line(x, map.y, x, map.y + 4, ui.muted);
    ui.line(x, map.bottom() - 4, x, map.bottom(), ui.muted);
  }
  for (int i = 1; i < 4; ++i) {
    const int y = map.y + i * map.h / 4;
    ui.line(map.x, y, map.x + 4, y, ui.muted);
    ui.line(map.right() - 4, y, map.right(), y, ui.muted);
  }
  ui.line(224, 41, 224, 210, ui.muted);
  const auto metric = [&](int y, const char* heading, std::optional<int> value, const char* suffix) {
    ui.text(231, y, 74, heading, ui.ink, DesignFont::Small);
    ui.text(236, y + 15, 68, unit(value, suffix), ui.accent, DesignFont::Hero);
  };
  metric(45, "ALT", data.height, " m");
  ui.line(231, 95, 306, 95, ui.rule);
  metric(99, "FROM START", originDistance(data, history), " m");
  ui.line(231, 149, 306, 149, ui.rule);
  metric(154, "SPEED", data.speed, "");
  ui.text(269, 191, 37, "km/h", ui.ink, DesignFont::Small, right);
  ui.line(10, 214, 310, 214, ui.rule);
  ui.text(14, 219, 136, data.timerName + "  " + data.timer, ui.ink, DesignFont::Label);
  ui.text(215, 220, 91, data.radio, ui.ink, DesignFont::Small, right);
}

void stack(DesignCanvas& ui, const FlightData& data)
{
  ui.fill({9, 49, 302, 45}, ui.surface);
  tape(ui, {15, 54, 132, 35}, "SPEED", data.speed, 150, " km/h");
  tape(ui, {167, 54, 134, 35}, "ALTITUDE", data.height, 400, " m");
  ui.line(157, 52, 157, 90, ui.rule);
  ui.line(9, 96, 310, 96, ui.muted);
  ui.text(15, 103, 133, data.timerName, ui.ink, DesignFont::Small);
  ui.text(15, 117, 143, data.timer, ui.accent, DesignFont::Hero);
  ui.line(160, 104, 160, 150, ui.rule);
  ui.text(171, 106, 134, "MODE  " + data.mode, ui.accent, DesignFont::Bold);
  ui.text(171, 124, 134, "LINK  " + data.radio, ui.ink, DesignFont::Small);
  ui.text(171, 139, 134, data.gps, ui.ink, DesignFont::Small);
  ui.line(9, 156, 310, 156, ui.muted);
  ui.text(13, 162, 85, data.battery.centivolts ? "FLIGHT PACK" : "TX BATTERY", ui.ink, DesignFont::Small);
  ui.text(13, 176, 85, volts(flightOrTxVoltage(data)), ui.accent, DesignFont::Value);
  const auto remaining = data.battery.centivolts ? data.battery.remaining : data.txLevel;
  ui.text(106, 162, 198, remaining ? unit(remaining, "%") : "CAPACITY --", ui.muted,
          DesignFont::Small, right);
  ui.border({106, 177, 197, 10}, ui.muted, 2);
  ui.gauge({108, 179, 193, 6}, remaining, false, data.txLow && !data.battery.centivolts ?
           ui.warning : ui.accent, data.battery.centivolts ? std::nullopt : data.txWarning);
  if (data.battery.count) cellStrip(ui, data.battery, 208);
  else ui.text(13, 207, 296, "CELL DATA --", ui.muted, DesignFont::Small);
}

void rail(DesignCanvas& ui, const FlightData& data, const DesignFlightHistory& history,
          const std::string& model)
{
  ui.fill({7, firstY, 77, 174}, ui.surface);
  ui.line(84, firstY, 84, 210, ui.rule);
  ui.text(10, 40, 70, data.timer, ui.ink, DesignFont::Hero);
  ui.text(12, 68, 68, data.timerName, ui.muted, DesignFont::Small);
  batteryIcon(ui, {12, 85, 38, 15}, data.txLevel, data.txLow);
  ui.text(53, 86, 28, unit(data.txLevel, "%"), ui.ink, DesignFont::Small, right);
  ui.line(12, 108, 77, 108, ui.rule);
  radioBars(ui, {12, 119, 33, 22}, data.percent);
  ui.text(48, 116, 31, "LINK", ui.muted, DesignFont::Small);
  ui.text(48, 132, 31, data.radio, ui.ink, DesignFont::Small);
  ui.line(12, 150, 77, 150, ui.rule);
  caption(ui, {12, 157, 68, 28}, "MODEL", model, LV_TEXT_ALIGN_LEFT, DesignFont::Label);
  ui.line(12, 187, 77, 187, ui.rule);
  ui.text(12, 193, 66, "TX  " + volts(data.tx ? std::optional<int>(data.tx) : std::nullopt),
          ui.muted, DesignFont::Small);
  if (data.gpsPosition) {
    const auto latitude = getGPSCoord(data.gpsPosition->latitude, "NS");
    const auto longitude = getGPSCoord(data.gpsPosition->longitude, "EW");
    ui.text(93, 39, 121, "GPS  " + latitude, ui.muted, DesignFont::Small);
    ui.text(117, 54, 97, longitude, ui.ink, DesignFont::Small);
  } else {
    ui.text(93, 44, 121, "NO GPS POSITION", ui.muted, DesignFont::Small);
  }
  caption(ui, {220, 37, 90, 34}, "SPEED", unit(data.speed, " km/h"), right, DesignFont::Label);
  trace(ui, {92, 74, 221, 138}, history, true);
}

void fusion(DesignCanvas& ui, const FlightData& data, const std::string& model,
            const FlightAttitude& attitude)
{
  const auto panel = theme.panel();
  const auto outline = ui.rule;
  const auto labelInk = ui.muted;
  const auto frame = [&](DesignBox box) {
    ui.fill(box, panel);
    ui.border(box, outline);
  };
  frame({8, 35, 91, 61});
  ui.text(14, 42, 79, data.timerName, labelInk, DesignFont::Small);
  ui.matrixClock(14, 61, 78, data.timer);
  if (data.timerProgress) ui.gauge({14, 89, 79, 3}, data.timerProgress, false, ui.accent);

  frame({8, 101, 91, 63});
  ui.text(14, 104, 48, "LINK", labelInk, DesignFont::Small);
  radioBars(ui, {65, 106, 28, 8}, data.linkQuality ? data.linkQuality : data.percent);
  if (data.signal) {
    const auto metric = [&](int y, const char* title, const std::string& value) {
      ui.text(14, y, 29, title, labelInk, DesignFont::Small);
      ui.text(44, y, 49, value, ui.ink, DesignFont::Small, right);
    };
    if (data.linkQuality) metric(115, "LQ", unit(data.linkQuality, "%"));
    if (data.rssi) metric(126, "RSSI", unit(data.rssi, " dBm"));
    else if (!data.linkQuality) metric(126, "RSSI", data.radio);
    if (data.snr) metric(137, "SNR", unit(data.snr, " dB"));
    if (!data.rfPower.empty()) metric(148, "TX", data.rfPower);
  } else {
    ui.text(14, 128, 79, data.radio, labelInk, DesignFont::Label);
  }

  drawFlightAttitude(ui, attitude);

  frame({263, 35, 49, 129});
  ui.text(268, 41, 39, "ALT m", labelInk, DesignFont::Small, center);
  for (int i = 0; i < 7; ++i) {
    const int y = 63 + i * 14;
    ui.line(269, y, 269 + (i % 2 ? 10 : 5), y, ui.rule);
  }
  if (data.height) ui.fill({272, 94, 36, 22}, lv_color_mix(ui.accent, panel, LV_OPA_10));
  ui.border({272, 94, 36, 22}, data.height ? ui.accent : ui.rule);
  ui.text(273, 98, 34, unit(data.height, ""), data.height ? ui.accent : labelInk,
          DesignFont::Label, center);

  frame({8, 169, 91, 65});
  ui.text(14, 174, 79, "MODE", labelInk, DesignFont::Small);
  ui.text(14, 186, 79, data.mode, ui.accent, DesignFont::Label);
  if (!data.videoLabel.empty()) {
    ui.line(14, 202, 92, 202, outline);
    ui.text(14, 204, 79, data.videoLabel, labelInk, DesignFont::Small);
    ui.text(14, 216, 79, data.videoValue, ui.ink, DesignFont::Label);
  } else {
    if (data.speed) ui.text(14, 203, 79, unit(data.speed, " km/h"), labelInk, DesignFont::Small);
    ui.text(14, 218, 79, model, labelInk, DesignFont::Small);
  }

  frame({104, 169, 208, 65});
  ui.line(208, 175, 208, 227, ui.rule);
  const auto battery = [&](int x, const char* name, std::optional<int> voltage,
                           std::optional<int> level, bool warning) {
    const auto valueInk = warning ? ui.warning : voltage ? ui.accent : labelInk;
    ui.text(x, 175, 46, name, labelInk, DesignFont::Small);
    ui.text(x, 190, 46, volts(voltage), valueInk, DesignFont::Label);
    batteryIcon(ui, {x, 213, 14, 10}, level, warning);
    if (level) ui.text(x + 21, 212, 25, unit(level, "%"), valueInk, DesignFont::Small, right);
  };
  battery(110, "FLIGHT Ø", data.battery.averageCellCentivolts, data.battery.remaining, false);
  battery(161, "RC", data.tx ? std::optional<int>(data.tx) : std::nullopt, data.txLevel, data.txLow);
  positionReadout(ui, 218, 175, 86, data, labelInk);
}

}  // namespace

FlightAttitude readFlightAttitude(Design design)
{
  return {angle(STR_SENSOR_ROLL), angle(STR_SENSOR_PITCH),
          design == Design::Fusion ? angle(STR_SENSOR_YAW) : std::nullopt};
}

const lv_area_t* flightAttitudeArea(Design design)
{
  static const lv_area_t fusion{fusionAttitudeBox.x, fusionAttitudeBox.y,
                               fusionAttitudeBox.right(), fusionAttitudeBox.bottom()};
  static const lv_area_t vector{vectorAttitudeBox.x, vectorAttitudeBox.y,
                               vectorAttitudeBox.right(), vectorAttitudeBox.bottom()};
  if (design == Design::Fusion) return &fusion;
  if (design == Design::Vector) return &vector;
  return nullptr;
}

void drawFlightAttitude(DesignCanvas& ui, const FlightAttitude& attitude)
{
  if (ui.style == Design::Vector) {
    ui.frame(vectorAttitudeBox);
    horizon(ui, vectorAttitudeBox, attitude);
    ui.line(153, 44, 159, 51, ui.ink);
    ui.line(159, 51, 165, 44, ui.ink);
    ui.line(130, 45, 133, 50, ui.ink);
    ui.line(183, 45, 180, 50, ui.ink);
    return;
  }

  ui.fill(fusionAttitudeBox, theme.panel());
  ui.border(fusionAttitudeBox, ui.rule);
  horizon(ui, {108, 49, 146, 99}, attitude, HorizonStyle::ReferenceLine);
  ui.text(112, 40, 78, "ATTITUDE", ui.muted, DesignFont::Small);
  if (attitude.yaw) {
    const int degrees = (int(std::lround(*attitude.yaw)) % 360 + 360) % 360;
    ui.text(180, 40, 69, "YAW " + std::to_string(degrees) + "°", ui.ink, DesignFont::Small, right);
  }
  const auto signedAngle = [](std::optional<float> angle) {
    if (!angle) return std::string("--");
    const int degrees = std::lround(*angle);
    return (degrees > 0 ? "+" : "") + std::to_string(degrees) + "°";
  };
  ui.line(181, 149, 181, 158, ui.rule);
  ui.text(112, 149, 28, "ROLL", ui.muted, DesignFont::Small);
  ui.text(140, 147, 36, signedAngle(attitude.roll), ui.ink, DesignFont::Label, right);
  ui.text(187, 149, 32, "PITCH", ui.muted, DesignFont::Small);
  ui.text(219, 147, 30, signedAngle(attitude.pitch), ui.ink, DesignFont::Label, right);
}

const DesignFlightSample& DesignFlightHistory::at(int index) const
{
  return samples[(write + capacity - count + index) % capacity];
}

void DesignFlightHistory::sample()
{
  if (model != g_eeGeneral.currModelFilename) {
    model = g_eeGeneral.currModelFilename;
    count = write = 0;
    start.reset();
  }
  const uint32_t now = get_tmr10ms();
  if (count && now - at(count - 1).time < 100) return;
  const auto gps = position();
  if (gps && !start) start = gps;
  samples[write] = {now, gps, heightMetres(),
                   TELEMETRY_STREAMING() ? std::optional<int>(TELEMETRY_RSSI()) : std::nullopt};
  write = (write + 1) % capacity;
  count = std::min(count + 1, capacity);
}

void drawDesignFlight(DesignCanvas& ui, const std::string& model,
                      const DesignFlightHistory& history, int pages,
                      std::optional<VideoChannel> video, const FlightAttitude& attitude)
{
  const auto data = readFlight(video);
  const bool fusionLayout = ui.style == Design::Fusion;
  const std::string voltage = fusionLayout ? "" : data.tx ? volts(data.tx) : "--";
  pagesFor(ui.style).header(ui, "FLIGHT", voltage, mainViewTabs(pages, 0, fusionLayout));
  switch (ui.style) {
    case Design::Orbit: orbit(ui, data, model); break;
    case Design::Vector: vector(ui, data, attitude); break;
    case Design::Pulse: pulse(ui, data, history, model); break;
    case Design::Atlas: atlas(ui, data, history); break;
    case Design::Stack: stack(ui, data); break;
    case Design::Rail: rail(ui, data, history, model); break;
    case Design::Fusion: fusion(ui, data, model, attitude); break;
    default: break;
  }
}

}  // namespace v12
