/* Modified by the V12 Fusion project for release r64 (2026-12-21). */
/*
 * HelloRadio V12 screen layouts.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "native_ui.h"
#include "fw_version.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>

#include "edgetx.h"
#include "fonts.h"
#include "hal/adc_driver.h"
#include "lib_file.h"
#include "mixer_scheduler.h"
#include "options.h"
#include "pulses/modules_helpers.h"
#include "sdcard.h"
#include "storage/modelslist.h"
#include "strhelpers.h"
#include "timers.h"
#include "mixes.h"
#include "curves.h"
#include "telemetry/telemetry.h"
#include "telemetry/telemetry_sensors.h"

int32_t getSourceNumFieldValue(int16_t value, int16_t minimum, int16_t maximum);

namespace {

struct TableColumn {
  int x;
  int width;
  const char* heading;
};

template <size_t N>
void tableHeading(v12::Painter& ui, const TableColumn (&columns)[N], int y = 38)
{
  for (const auto& column : columns)
    ui.label(column.x, y, column.width, 13, column.heading, v12::theme.muted(), FONT(XXS));
}

template <size_t N>
void tableLine(v12::Painter& ui, const TableColumn (&columns)[N],
               const char* const (&values)[N], int y, bool focused, int boldColumn = -1,
               int height = v12::ListMetrics::height)
{
  ui.row(y, focused, 8, 304, height);
  const int textY = y + 3 + (height - v12::ListMetrics::height) / 2;
  for (size_t i = 0; i < N; ++i) {
    const auto ink = focused && i == 0 ? v12::theme.accent() : v12::theme.text();
    const bool bold = int(i) == boldColumn && getTextWidth(values[i], 0, FONT(BOLD)) <= columns[i].width;
    ui.label(columns[i].x, bold ? textY - 1 : textY, columns[i].width, bold ? 16 : 14,
             values[i], ink, bold ? FONT(BOLD) : FONT(XXS));
  }
}

int transmitterBatteryBars(int voltage)
{
  const auto range = v12::radioBatteryRange();
  if (range.maximum <= range.minimum) return 0;
  const int level = std::clamp(voltage, range.minimum, range.maximum) - range.minimum;
  return divRoundClosest(10 * level, range.maximum - range.minimum);
}

void drawCurveLine(v12::Painter& ui, int x, int y, int width, int height, int index)
{
  constexpr int maxSteps = 52;
  const int steps = std::min(width, maxSteps);
  std::array<v12::PlotPoint, maxSteps + 1> points;
  for (int i = 0; i <= steps; ++i) {
    const int input = -RESX + 2 * RESX * i / steps;
    const int value = std::clamp(applyCustomCurve(input, index), -RESX, RESX);
    points[i] = {x + width * float(i) / steps, y + (RESX - value) * float(height) / (2 * RESX)};
  }
  ui.plotTrace({x, y, width + 1, height + 1}, points.data(), steps + 1);
}

struct CurvePlot {
  static constexpr int x = 35, y = 55, size = 128;

  static void drawGrid(v12::Painter& ui)
  {
    ui.box(x, y, size + 1, size + 1, v12::theme.surface(), v12::theme.surface());
    ui.label(9, y - 21, size, 14, "OUTPUT %", v12::theme.muted(), FONT(XXS));
    ui.label(x, y + size + 23, size + 1, 13, "INPUT %", v12::theme.muted(), FONT(XXS),
             LV_TEXT_ALIGN_RIGHT);
    for (int i = 0; i <= 4; ++i) {
      const int offset = i * size / 4;
      const auto ink = i == 2 ? lv_color_mix(v12::theme.muted(), v12::theme.outline(), 100) :
                               v12::theme.outline();
      ui.line(x + offset, y, x + offset, y + size, ink);
      ui.line(x, y + offset, x + size, y + offset, ink);
      if (i % 2) continue;
      char tick[6];
      snprintf(tick, sizeof(tick), "%d", 100 - i * 50);
      ui.label(4, y + offset - 6, 27, 13, tick, v12::theme.muted(), FONT(XXS),
               LV_TEXT_ALIGN_RIGHT);
      snprintf(tick, sizeof(tick), "%d", i * 50 - 100);
      ui.label(x + offset - 15, y + size + 4, 30, 13, tick, v12::theme.muted(), FONT(XXS),
               LV_TEXT_ALIGN_CENTER);
    }
  }

  static void dot(v12::Painter& ui, float input, int output, bool active)
  {
    const int centerX = x + std::lround((input + 100) * size / 200.f);
    const int centerY = y + std::lround((100 - output) * size / 200.f);
    const auto ink = active ? v12::theme.text() : v12::theme.accent();
    const int radius = active ? 4 : 2;
    ui.box(centerX - radius, centerY - radius, 2 * radius + 1, 2 * radius + 1,
           ink, active ? v12::theme.surface() : ink, active ? 1 : 0, radius + 1);
  }
};

v12::DesignIcon fileIcon(const char* name)
{
  using Icon = v12::DesignIcon;
  const char* extension = getFileExtension(name);
  if (!extension) return Icon::Note;
  if (!strcasecmp(extension, ".lua") || !strcasecmp(extension, ".luac")) return Icon::Script;
  if (!strcasecmp(extension, ".csv")) return Icon::Table;
  if (!strcasecmp(extension, ".bmp") || !strcasecmp(extension, ".png") ||
      !strcasecmp(extension, ".jpg") || !strcasecmp(extension, ".jpeg")) return Icon::Image;
  return Icon::Note;
}

struct LineResponse {
  CurveRef curve;
  int weight;
  int offset;
  int sides;
  bool mix;
  std::optional<int> fixedInput{};

  bool includes(int input) const
  {
    return sides & (input < 0 ? 1 : 2);
  }

  int apply(int input) const
  {
    input = fixedInput.value_or(input);
    auto shape = curve;
    if (shape.value && (!mix || shape.type != CURVE_REF_DIFF))
      input = applyCurve(input, shape);
    if (!mix)
      return divRoundClosest(int32_t(input) * weight, 1000) + offset;
    int32_t result = divRoundClosest(int32_t(input) * calc100to256_16Bits(weight), 10) + offset * 256;
    if (shape.value && shape.type == CURVE_REF_DIFF) result = applyCurve(result, shape);
    return result >> 8;
  }
};

LineResponse mixResponse(int index)
{
  const auto* mix = mixAddress(index);
  const int source = std::abs(int(mix->srcRaw));
  const auto fixedInput = source == MIXSRC_MIN || source == MIXSRC_MAX
                              ? std::optional<int>(getValue(mix->srcRaw)) : std::nullopt;
  return {mix->curve, getSourceNumFieldValue(mix->weight, -RESX, RESX),
          divRoundClosest(calc100toRESX_16Bits(getSourceNumFieldValue(mix->offset, -RESX, RESX)), 10),
          3, true, fixedInput};
}

int responsePlot(v12::Painter& ui, const LineResponse& response, int at, bool showMarker)
{
  constexpr int x = 209, width = 96;
  const int y = ui.layout() == v12::Design::Fusion ? 55 : 74;
  const int height = 144 - y;
  constexpr int count = 33;
  ui.plotFrame(x, y, width, height);
  std::array<int, count> samples{};
  int extent = RESX;
  for (int i = 0; i < count; ++i) {
    const int input = -RESX + 2 * RESX * i / (count - 1);
    samples[i] = response.apply(input);
    if (response.includes(input)) extent = std::max(extent, std::abs(samples[i]));
  }
  const int scale = (extent + RESX / 4 - 1) / (RESX / 4) * (RESX / 4);
  const auto plotX = [](int v) { return x + 2 + (v + RESX) * (width - 5) / (2 * RESX); };
  const auto plotY = [=](int v) {
    return y + 2 + (scale - std::clamp(v, -scale, scale)) * (height - 5) / (2 * scale);
  };
  const int first = response.includes(-RESX) ? 0 : count / 2;
  const int end = response.includes(RESX) ? count : count / 2;
  std::array<v12::PlotPoint, count> points;
  for (int i = first; i < end; ++i) {
    points[i] = {x + 2 + (width - 5) * float(i) / (count - 1),
                 y + 2 + (scale - samples[i]) * float(height - 5) / (2 * scale)};
  }
  ui.plotTrace({x + 2, y + 2, width - 4, height - 4}, points.data() + first, end - first);
  if (showMarker && response.includes(at)) {
    const int py = plotY(response.apply(at));
    ui.box(plotX(at) - 2, py - 2, 5, 5, v12::theme.text(), v12::theme.text(), 0, 2);
  }
  return calcRESXto100(scale);
}

void previewMeter(v12::Painter& ui, int y, const char* label, std::optional<int> value,
                  const char* readout = nullptr)
{
  ui.label(209, y, 44, 14, label, v12::theme.muted(), FONT(XXS));
  if (value)
    ui.signalTrack(211, y + 20, 92, std::clamp(*value, -100, 100), 100);
  char text[16];
  if (value) snprintf(text, sizeof(text), "%+d%%", *value);
  else snprintf(text, sizeof(text), "—");
  ui.label(258, y, 47, 14, readout ? readout : text, v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
}

std::optional<int> failsafeTargetPercent(int channel)
{
  const int value = g_model.failsafeChannels[channel];
  if (value == FAILSAFE_CHANNEL_HOLD || value == FAILSAFE_CHANNEL_NOPULSE) return {};
  return calcRESXto100(value);
}

void linePreview(v12::Painter& ui, const LineResponse& response, mixsrc_t source,
                 int destination, bool active, unsigned scale = 0)
{
  bool available = true;
  int32_t value = getValue(source, &available);
  const int sourceIndex = std::abs(int(source));
  if (!response.mix && scale && sourceIndex >= MIXSRC_FIRST_TELEM) {
    const auto divisor = convertTelemValue(sourceIndex - MIXSRC_FIRST_TELEM + 1, scale);
    if (divisor)
      value = std::clamp<int64_t>(int64_t(value) * RESX / divisor, -RESX, RESX);
    else
      available = false;
  }
  const int reading = std::clamp<int32_t>(value, -RESX * 5, RESX * 5);
  ui.previewSidebar();
  const int range = responsePlot(ui, response, std::clamp(reading, -RESX, RESX),
                                 available && active);
  char title[32];
  snprintf(title, sizeof(title), "+/-%d%%", range);
  const int heading = ui.layout() == v12::Design::Fusion ? 37 : 55;
  ui.statusDot(209, heading + 4, active);
  ui.label(220, heading, 43, 14, active ? "ACTIVE" : "IDLE", v12::theme.text(), FONT(XXS));
  ui.label(263, heading, 42, 14, title, v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
  previewMeter(ui, 151, "SOURCE", available ? std::optional<int>(calcRESXto100(reading)) :
                                         std::nullopt);
  char label[8];
  snprintf(label, sizeof(label), response.mix ? "CH%02d" : "I%02d", destination + 1);
  const int output = response.mix ? channelOutputs[destination] :
                                   getValue(MIXSRC_FIRST_INPUT + destination);
  const auto pulse = response.mix ? v12::channelMicrosecondsText(destination, output) : std::string{};
  previewMeter(ui, 184, label, calcRESXto100(output), response.mix ? pulse.c_str() : nullptr);
}

std::string formattedGVar(int index, int value)
{
  const auto& variable = g_model.gvars[index];
  if (!variable.prec) return std::to_string(value) + (variable.unit == 1 ? "%" : "");
  char text[24];
  snprintf(text, sizeof(text), "%s%d.%d%s", value < 0 ? "-" : "", std::abs(value) / 10,
           std::abs(value) % 10, variable.unit == 1 ? "%" : "");
  return text;
}

void timeText(char* out, size_t size, unsigned deciseconds)
{
  snprintf(out, size, "%u.%u s", deciseconds / 10, deciseconds % 10);
}

void drawModuleVersion(v12::Painter& ui, int module, int y)
{
  using Key = v12::RfKey;
  ui.label(17, y, 287, 15, module == INTERNAL_MODULE ? "INTERNAL RF" : "EXTERNAL RF",
           v12::theme.accent(), FONT(BOLD));
  const int type = v12::rfRead(module, Key::Type);
  auto name = v12::rfChoiceText(module, Key::Type, type);
#if defined(CROSSFIRE)
  if (isModuleCrossfire(module)) {
    const auto info = crossfireModuleStatus[module];
    std::string version = "Waiting for version";
    if (info.queryCompleted && info.name[0]) {
      name.assign(info.name, strnlen(info.name, sizeof(info.name)));
      version = std::to_string(info.major) + "." + std::to_string(info.minor) + "." +
                std::to_string(info.revision);
    }
    ui.valueRow(y + 19, false, "Module", name.c_str());
    ui.valueRow(y + 40, false, "Module version", version.c_str());
    const auto period = getMixerSchedulerPeriod();
    const auto rate = period ? std::to_string(1000000 / period) + " Hz" : "—";
    ui.valueRow(y + 61, false, "Mixer rate", rate.c_str());
    return;
  }
#endif
  ui.valueRow(y + 19, false, "Module", name.c_str());
  if (type == MODULE_TYPE_NONE) return;
  char status[64] = {};
  getModuleStatusString(module, status);
  ui.valueRow(y + 40, false, "Module status", *status ? status : "—");
}

void drawFlightSummary(v12::Painter& ui, int flightIndex)
{
  const auto& phase = g_model.flightModeData[flightIndex];
  ui.previewSidebar();
  ui.label(209, 57, 96, 14, "EFFECTIVE TRIMS", v12::theme.muted(), FONT(XXS));
  const int limit = g_model.extendedTrims ? TRIM_EXTENDED_MAX : TRIM_MAX;
  for (int i = 0; i < std::min<int>(4, keysGetMaxTrims()); ++i) {
    const int y = 76 + i * 15;
    const auto latch = getTrimLatchMode(flightIndex, i);
    ui.label(209, y, 24, 14, getAnalogShortLabel(i), v12::theme.text(), FONT(XXS));
    if (latch == TrimLatchMode::DualToggle) {
      const auto bits = latchedTrimToggleBits(i);
      ui.label(235, y, 34, 14, bits & 1 ? "- ON" : "- OFF", v12::theme.text(), FONT(XXS));
      ui.label(272, y, 34, 14, bits & 2 ? "+ ON" : "+ OFF", v12::theme.text(), FONT(XXS));
      continue;
    }
    const bool latching = latch != TrimLatchMode::None;
    const int value = latching ? latchedTrimPosition(latch, i) : getTrimValue(flightIndex, i);
    ui.positionTrack(234, y + 6, 39, latching ? 1 : limit, value);
    char text[12];
    if (isTwoPositionTrim(latch))
      snprintf(text, sizeof(text), "%s", value > 0 ? "ON" : "OFF");
    else
      snprintf(text, sizeof(text), "%+d", latching ? value * 100 : value);
    ui.label(276, y, 29, 14, text, v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
  }
  ui.line(209, 141, 305, 141, v12::theme.outline());
  ui.label(209, 147, 96, 13, "TRANSITION", v12::theme.muted(), FONT(XXS));
  char in[16], out[16];
  timeText(in, sizeof(in), phase.fadeIn);
  timeText(out, sizeof(out), phase.fadeOut);
  const int longest = std::max<int>(1, std::max(phase.fadeIn, phase.fadeOut));
  const auto duration = [&](int y, const char* label, const char* text, int value) {
    ui.label(209, y - 6, 22, 13, label, v12::theme.muted(), FONT(XXS));
    ui.line(232, y, 269, y, v12::theme.outline());
    if (value) ui.line(232, y, 232 + 37 * value / longest, y, v12::theme.accent());
    ui.label(270, y - 6, 35, 13, text, v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
  };
  duration(174, "IN", in, phase.fadeIn);
  duration(195, "OUT", out, phase.fadeOut);
}

void dataCell(v12::Painter& ui, int x, int y, int width, const char* heading,
              const char* value, bool emphasized = false)
{
  ui.box(x, y, width, 39, emphasized ? v12::theme.header() : v12::theme.surface(),
         emphasized ? v12::theme.accent() : v12::theme.outline(), 1, 3);
  ui.label(x + 3, y + 3, width - 6, 13, heading, v12::theme.muted(), FONT(XXS),
           LV_TEXT_ALIGN_CENTER);
  ui.label(x + 3, y + 17, width - 6, 18, value,
           emphasized ? v12::theme.accent() : v12::theme.text(), FONT(XS), LV_TEXT_ALIGN_CENTER);
}

void flowArrow(v12::Painter& ui, int x, int y, int width)
{
  ui.line(x, y, x + width, y, v12::theme.accent());
  ui.line(x + width - 4, y - 3, x + width, y, v12::theme.accent());
  ui.line(x + width - 4, y + 3, x + width, y, v12::theme.accent());
}

void logicalPreview(v12::Painter& ui, int index)
{
  auto* logic = lswAddress(index);
  const int family = lswFamily(logic->func);
  const bool output = logic->func && getSwitch(SWSRC_FIRST_LOGICAL_SWITCH + index);
  ui.previewPanel();
  const bool switches = family == LS_FAMILY_BOOL || family == LS_FAMILY_STICKY;
  for (int i = 0; i < 2; ++i) {
    const auto value = v12::logicalFieldText(index, v12::logicalField(index, i + 1));
    const int y = 44 + i * 22;
    const int operand = i == 0 ? logic->v1 : logic->v2;
    ui.label(17, y, 16, 13, i ? "V2" : "V1", v12::theme.muted(), FONT(XXS));
    ui.label(38, y, 66, 14, value.c_str(), v12::theme.text(), FONT(XXS));
    if (switches && operand) ui.statusDot(105, y + 3, getSwitch(operand));
    ui.line(116, y + 5, 130, y + 5, v12::theme.outline());
  }
  ui.line(130, 49, 130, 71, v12::theme.outline());
  ui.line(130, 60, 137, 60, v12::theme.outline());
  ui.box(137, 47, 64, 27, v12::theme.header(), v12::theme.outline(), 1, 3);
  ui.label(141, 54, 56, 14, v12::logicalFunctionName(logic->func), v12::theme.text(),
           FONT(XXS), LV_TEXT_ALIGN_CENTER);
  flowArrow(ui, 204, 60, 26);
  char label[15];
  snprintf(label, sizeof(label), "L%02d OUTPUT", index + 1);
  ui.label(237, 43, 69, 13, label, v12::theme.muted(), FONT(XXS));
  ui.statusDot(237, 64, output);
  ui.label(249, 59, 49, 17, output ? "ON" : "OFF", v12::theme.text());
}

void sidebarValue(v12::Painter& ui, int y, const char* heading, const std::string& value,
                  lv_color_t ink = v12::theme.text())
{
  ui.label(209, y, 46, 13, heading, v12::theme.muted(), FONT(XXS));
  ui.label(254, y, 51, 13, value.c_str(), ink, FONT(XXS), LV_TEXT_ALIGN_RIGHT);
}

void receiverPreview(v12::Painter& ui)
{
  const auto* stat = getRxStatLabels();
  const bool linked = TELEMETRY_STREAMING();
  const bool alarms = !g_model.disableTelemetryWarning;
  const int reading = TELEMETRY_RSSI();
  const int low = g_model.rfAlarms.warning;
  const int critical = g_model.rfAlarms.critical;
  const bool warning = alarms && linked && reading < std::max(low, critical);
  const auto percent = [&](int value) { return 100 * value / stat->max; };
  const auto readingText = [&](int value) { return std::to_string(value) + stat->unit; };

  ui.previewSidebar();
  ui.label(209, 58, 95, 14, "RECEIVER LINK", v12::theme.muted(), FONT(XXS));
  ui.label(209, 79, 95, 20, linked ? readingText(reading).c_str() : "NO LINK",
           warning ? v12::theme.warm() : linked ? v12::theme.accent() : v12::theme.muted());
  ui.label(209, 99, 95, 13, stat->label, v12::theme.muted(), FONT(XXS));
  ui.progressTrack(212, 125, 91, linked ? std::optional<int>(percent(reading)) : std::nullopt,
                   alarms && low ? std::optional<int>(percent(low)) : std::nullopt, warning);
  if (alarms) {
    if (critical) {
      const int x = 212 + 90 * std::clamp(percent(critical), 0, 100) / 100;
      ui.line(x, 125, x, 131, v12::theme.warm());
    }
    sidebarValue(ui, 145, "LOW", readingText(low));
    sidebarValue(ui, 162, "CRITICAL", readingText(critical));
  } else {
    ui.label(209, 145, 95, 14, "ALARMS OFF", v12::theme.muted(), FONT(XXS));
  }
}

void cellPreview(v12::Painter& ui, const TelemetryItem& data, bool stale)
{
  const int count = std::min<int>(data.cells.count, MAX_CELLS);
  int low = INT_MAX, high = 0;
  for (int i = 0; i < count; ++i) {
    const auto& cell = data.cells.values[i];
    if (!cell.state) continue;
    low = std::min(low, int(cell.value));
    high = std::max(high, int(cell.value));
  }
  if (low == INT_MAX) return;

  for (int i = 0; i < count; ++i) {
    const auto& cell = data.cells.values[i];
    const int x = 209 + 50 * (i % 2);
    const int y = 94 + 19 * (i / 2);
    const int span = high - low;
    const bool weakest = cell.state && span && cell.value == low;
    const auto ink = stale ? v12::theme.muted() :
        weakest ? v12::theme.warm() : v12::theme.text();
    ui.label(x, y, 10, 13, std::to_string(i + 1).c_str(), v12::theme.muted(), FONT(XXS));
    ui.label(x + 11, y, 33, 13, cell.state ? getValueWithUnit(cell.value, UNIT_RAW, PREC2).c_str() : "—",
             ink, FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    if (cell.state) {
      const int position = span ? 100 * (cell.value - low) / span : 50;
      ui.progressTrack(x + 12, y + 14, 33, stale ? std::nullopt : std::optional<int>(position),
                       {}, weakest);
    }
  }
  sidebarValue(ui, 173, "SPREAD", std::to_string((high - low) * 10) + " mV",
               stale ? v12::theme.muted() : v12::theme.text());
}

void sensorPreview(v12::Painter& ui, int index, const std::vector<v12::SensorField>* fields = nullptr)
{
  const auto& sensor = g_model.telemetrySensors[index];
  auto& item = telemetryItems[index];
  const bool available = item.isAvailable();
  const bool stale = item.isOld();
  ui.previewSidebar();
  const bool hasCells = available && sensor.unit == UNIT_CELLS && item.cells.count;
  ui.label(209, 57, hasCells ? 42 : 91, 14, v12::sensorName(index).c_str(),
           v12::theme.text(), FONT(XS));
  ui.statusDot(209, 78, available && !stale, stale);
  ui.label(222, 75, 81, 13, stale ? "LAST RECEIVED" : available ? "LIVE" : "NO DATA",
           stale ? v12::theme.warm() : v12::theme.muted(), FONT(XXS));

  const bool scalar = sensor.unit < UNIT_FIRST_VIRTUAL || sensor.unit == UNIT_CELLS;
  const auto flags = sensor.prec == 1 ? PREC1 : sensor.prec == 2 ? PREC2 : 0;
  if (hasCells) {
    ui.label(254, 57, 51, 14, getValueWithUnit(item.value, UNIT_VOLTS, flags).c_str(),
             stale ? v12::theme.muted() : v12::theme.accent(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    cellPreview(ui, item, stale);
    sidebarValue(ui, 188, "MIN", getValueWithUnit(item.valueMin, UNIT_VOLTS, flags));
    sidebarValue(ui, 202, "MAX", getValueWithUnit(item.valueMax, UNIT_VOLTS, flags));
    return;
  }
  if (available && sensor.unit == UNIT_GPS) {
    ui.label(209, 103, 96, 17, getGPSCoord(item.gps.latitude, "NS").c_str(),
             v12::theme.text(), FONT(XS));
    ui.label(209, 126, 96, 17, getGPSCoord(item.gps.longitude, "EW").c_str(),
             v12::theme.text(), FONT(XS));
    return;
  }
  if (available && scalar) {
    const auto current = getValueWithUnit(item.value, sensor.unit, flags);
    ui.label(209, 94, 96, 20, current.c_str(),
             stale ? v12::theme.muted() : v12::theme.accent(), FONT(XS));
    ui.intervalTrack(213, 122, 88, item.valueMin, item.valueMax, item.value, !stale);
    sidebarValue(ui, 135, "MIN", getValueWithUnit(item.valueMin, sensor.unit, flags));
    sidebarValue(ui, 151, "MAX", getValueWithUnit(item.valueMax, sensor.unit, flags));
  } else if (available && !stale) {
    ui.label(209, 96, 96, 17, v12::sensorLiveText(index).c_str(), v12::theme.text(), FONT(XS));
  }
  if (fields && sensor.type == TELEM_TYPE_CALCULATED) {
    const auto describe = [&](v12::SensorKey key) {
      const auto field = std::find_if(fields->begin(), fields->end(),
                                    [=](const auto& value) { return value.key == key; });
      if (field == fields->end()) return std::string("—");
      return v12::sensorValueText(index, *field, v12::sensorRead(index, key));
    };
    ui.label(209, 173, 95, 13, describe(v12::SensorKey::Formula).c_str(),
             v12::theme.muted(), FONT(XXS));
    sidebarValue(ui, 191, "SOURCE 1", describe(v12::SensorKey::Source1));
  }
}

const char* timerModeName(int mode)
{
  static constexpr const char* modes[] = {"Off", "On", "Switch start", "Throttle",
                                         "Throttle %", "Throttle start"};
  return modes[std::clamp<int>(mode, 0, TMRMODE_MAX)];
}

int displayedTimerValue(int index)
{
  const auto& timer = g_model.timers[index];
  const int value = timersStates[index].val;
  return timer.start && timer.showElapsed ? int(timer.start) - value : value;
}

void timerProgress(v12::Painter& ui, int x, int y, int width, int index)
{
  const auto& timer = g_model.timers[index];
  const int start = timer.start;
  if (!start || !timer.mode) return;
  const int remaining = timersStates[index].val;
  const int elapsed = 100 * (start - std::clamp(remaining, 0, start)) / start;
  const int alert = std::min(start, TIMER_COUNTDOWN_START(index));
  const auto threshold = timer.countdownBeep ?
      std::optional<int>(100 * (start - alert) / start) : std::nullopt;
  ui.progressTrack(x, y, width, elapsed, threshold,
                   remaining <= 0 || (threshold && remaining <= alert));
}

void timerPreview(v12::Painter& ui, int index)
{
  const auto& timer = g_model.timers[index];
  const int remaining = timersStates[index].val;
  const bool expired = timer.mode && timer.start && remaining <= 0;
  ui.previewSidebar();
  ui.label(209, 57, 96, 14, timer.start ? "COUNTDOWN" : "COUNT UP",
           v12::theme.muted(), FONT(XXS));
  ui.label(209, 78, 96, 22, timer.mode ? getTimerString(displayedTimerValue(index)) : "OFF",
           expired ? v12::theme.warm() : v12::theme.text(), FONT(STD));
  ui.label(209, 103, 96, 14, expired ? "TIME UP" :
           timer.start && !timer.showElapsed ? "REMAINING" : "ELAPSED",
           expired ? v12::theme.warm() : v12::theme.muted(), FONT(XXS));
  timerProgress(ui, 212, 132, 90, index);
  if (timer.start) {
    sidebarValue(ui, 149, "START", getTimerString(timer.start));
    if (timer.countdownBeep)
      sidebarValue(ui, 169, "ALERT AT", std::to_string(TIMER_COUNTDOWN_START(index)) + " s");
  }
  ui.label(209, 196, 96, 14, timerModeName(timer.mode), v12::theme.muted(), FONT(XXS));
}

}

std::array<int, v12::mixPlotPoints> V12NativeUI::mixSamples(int index) const
{
  const auto response = mixResponse(index);
  std::array<int, v12::mixPlotPoints> samples;
  for (int i = 0; i < int(samples.size()); ++i)
    samples[i] = response.apply(-RESX + (2 * RESX * i) / (int(samples.size()) - 1));
  return samples;
}

bool V12NativeUI::isKeyboardScreen(Screen value)
{
  switch (value) {
    case Screen::LabelEntry: case Screen::LabelRenameEntry: case Screen::LibraryLabelEntry:
    case Screen::ModelNameEntry: case Screen::TimerNameEntry:
    case Screen::OutputNameEntry: case Screen::MixNameEntry:
    case Screen::InputGroupNameEntry: case Screen::InputLineNameEntry:
    case Screen::FlightNameEntry: case Screen::GVarNameEntry:
    case Screen::CurveNameEntry: case Screen::CurveFormulaEntry:
    case Screen::SdNameEntry:
    case Screen::DashboardText:
    case Screen::ControlsText:
    case Screen::SdThemeText:
    case Screen::MixerScriptName:
    case Screen::SensorNameEntry: return true;
    default: return false;
  }
}

bool V12NativeUI::isChoiceOverlayScreen(Screen value)
{
  switch (value) {
    case Screen::TimerSwitchPicker: case Screen::MixSourcePicker:
    case Screen::MixSwitchPicker: case Screen::MixChannelPicker:
    case Screen::InputSourcePicker: case Screen::InputSwitchPicker:
    case Screen::InputChannelPicker: case Screen::FlightSwitchPicker:
    case Screen::FlightTrimModePicker: case Screen::GVarReferencePicker:
    case Screen::CurvePresetPicker: case Screen::LogicalChoicePicker:
    case Screen::SpecialPicker: case Screen::SensorPicker:
    case Screen::SpecialFilePicker:
    case Screen::NumberSourcePicker: case Screen::FieldChoice:
    case Screen::DashboardChoice:
    case Screen::MixerScriptChoice:
    case Screen::SdActions:
    case Screen::InputActions: case Screen::MixActions:
    case Screen::RfPicker: return true;
    default: return false;
  }
}

bool V12NativeUI::isInlineOverlayScreen(Screen value)
{
  return isKeyboardScreen(value) || isChoiceOverlayScreen(value) ||
         isConfirmationScreen(value) || value == Screen::TimerTimeEdit || value == Screen::RadioClock ||
         value == Screen::ColorPicker;
}

bool V12NativeUI::isConfirmationScreen(Screen value)
{
  switch (value) {
    case Screen::Confirm: case Screen::LabelDeleteConfirm:
    case Screen::MixDeleteConfirm: case Screen::InputDeleteConfirm:
    case Screen::CurveClearConfirm: case Screen::LogicalClearConfirm:
    case Screen::SpecialClearConfirm: case Screen::SensorDeleteConfirm:
    case Screen::TrimResetConfirm: return true;
    default: return false;
  }
}

void V12NativeUI::draw(lv_draw_ctx_t* ctx)
{
  if (!isInlineOverlayScreen(screen) || overlayBaseScreen == screen) {
    drawPage(ctx);
    if (design.active() == v12::Design::Fusion && !isInlineOverlayScreen(screen)) {
      v12::DesignCanvas ui(ctx, design.active(), v12::theme, isMainView());
      const int rows = visibleRows(screen);
      if (screen == Screen::FlightModes)
        ui.scrollTrack(v12::ListMetrics::tableTop, listItemCount(), scroll, rows);
      else if (rows == v12::ListMetrics::plainVisible && screen != Screen::ModelsTable)
        ui.scrollTrack(v12::ListMetrics::plainTop, listItemCount(), scroll, rows);
      if (!isMainView() && !actionMessage.empty()) ui.notice(actionMessage, selection - scroll >= 7);
    }
    return;
  }
  const Screen activeScreen = screen;
  const int activeSelection = selection;
  const int activeScroll = scroll;
  screen = overlayBaseScreen;
  selection = overlayBaseSelection;
  const bool lineOverlay = activeScreen == Screen::MixActions || activeScreen == Screen::InputActions ||
                           activeScreen == Screen::MixDeleteConfirm || activeScreen == Screen::InputDeleteConfirm;
  scroll = lineOverlay && design.active() != v12::Design::Fusion ? overlayBaseSelection : overlayBaseScroll;
  drawPage(ctx);
  screen = activeScreen;
  selection = activeSelection;
  scroll = activeScroll;
  drawInlineOverlay(ctx);
}

void V12NativeUI::drawInlineOverlay(lv_draw_ctx_t* ctx)
{
  if (screen == Screen::ColorPicker) {
    drawColorPicker(ctx);
    return;
  }
  if (isConfirmationScreen(screen)) {
    drawConfirmation(ctx);
    return;
  }
  if (screen == Screen::RadioClock) {
    drawRadioClock(ctx);
    return;
  }
  auto ui = detailPainter(ctx);
  if (screen == Screen::TimerTimeEdit) {
    const char* labels[] = {"HOURS", "MINUTES", "SECONDS"};
    ui.numberOverlay("TIMER START", labels, timerTimeParts, timerTimeField);
    return;
  }
  if (isKeyboardScreen(screen)) return;

  if (screen == Screen::FieldChoice) {
    const int count = fieldChoiceLabels.size();
    const int offset = std::min(scroll, std::max(0, count - visibleRows(screen)));
    ui.choiceOverlay(fieldChoiceHeading.c_str(), fieldChoiceLabels, selection, offset, {}, nullptr, 288, true);
    return;
  }

  if (screen == Screen::MixActions || screen == Screen::InputActions) {
    const bool input = screen == Screen::InputActions;
    const int count = listItemCount();
    std::vector<std::string> choices;
    std::vector<bool> enabled;
    for (int action = 0; action < count; ++action) {
      const auto kind = static_cast<LineAction>(action);
      choices.emplace_back(lineActionNames[action]);
      if (kind == LineAction::ToggleMonitors)
        choices.back() += showMixMonitors ? "  ON" : "  OFF";
      enabled.push_back(lineActionEnabled(input, kind));
    }
    if (design.active() != v12::Design::Native)
      drawDesignChoice(ctx, input ? "INPUT ACTIONS" : "MIX ACTIONS", choices, enabled);
    else
      ui.choiceOverlay(input ? "INPUT ACTIONS" : "MIX ACTIONS", choices, selection, scroll,
                       enabled, actionMessage.c_str());
    return;
  }

  std::vector<std::string> choices;
  const char* heading = "SELECT VALUE";
  if (screen == Screen::MixerScriptChoice) {
    heading = mixerScriptChoiceIsFile ? "MIXER SCRIPT" : "INPUT SOURCE";
    choices = mixerScriptChoices;
  } else if (screen == Screen::DashboardChoice) {
    heading = dashboardChoice == DashboardChoice::Layout ? "LAYOUT" :
              dashboardChoice == DashboardChoice::Widget ? "WIDGET" :
              dashboardChoice == DashboardChoice::TopbarWidth ? "WIDGET WIDTH" : "OPTION VALUE";
    choices = dashboardChoiceLabels;
  } else if (screen == Screen::NumberSourcePicker) {
    heading = "VALUE SOURCE";
    choices.emplace_back("Fixed value");
    for (size_t i = 1; i < numberSources.size(); ++i)
      choices.push_back(sourceChoiceText(numberSources[i]));
  } else if (screen == Screen::SdActions) {
    heading = "SD CARD ACTIONS";
    for (const auto& command : sdCommands) choices.emplace_back(command.label);
  } else if (screen == Screen::TimerSwitchPicker || screen == Screen::MixSwitchPicker ||
      screen == Screen::InputSwitchPicker || screen == Screen::FlightSwitchPicker) {
    heading = "SWITCH";
    for (int value : timerSwitches) choices.push_back(switchChoiceText(value));
  } else if (screen == Screen::MixSourcePicker ||
             screen == Screen::InputSourcePicker) {
    heading = "SOURCE";
    for (int value : mixSources) choices.push_back(sourceChoiceText(value));
  } else if (screen == Screen::MixChannelPicker) {
    heading = "MIX CHANNEL";
    for (int i = 0; i < MAX_OUTPUT_CHANNELS; ++i)
      choices.push_back("CH" + std::to_string(i + 1));
  } else if (screen == Screen::InputChannelPicker) {
    heading = "INPUT NUMBER";
    for (int i = 0; i < MAX_INPUTS; ++i)
      choices.push_back("I" + std::to_string(i + 1));
  } else if (screen == Screen::FlightTrimModePicker) {
    heading = "TRIM MODE";
    for (int value : trimModes) choices.push_back(trimModeText(value));
  } else if (screen == Screen::GVarReferencePicker) {
    heading = "REFERENCE PHASE";
    for (int i = 0; i < MAX_FLIGHT_MODES - 1; ++i)
      choices.push_back("FM" + std::to_string(i >= gvarPhaseIndex ? i + 1 : i));
  } else if (screen == Screen::CurvePresetPicker) {
    heading = "CURVE SLOPE";
    for (int i = 0; i < 7; ++i)
      choices.push_back(std::to_string(-45 + i * 15) + " degrees");
  } else if (screen == Screen::LogicalChoicePicker) {
    auto field = v12::logicalField(logicalIndex, logicalPickerRow);
    heading = field.label;
    for (int value : logicalChoices) {
      choices.emplace_back(field.kind == v12::LogicalValueKind::Function ?
          v12::logicalFunctionName(value) :
          field.kind == v12::LogicalValueKind::Source ?
          sourceChoiceText(value) : switchChoiceText(value));
    }
  } else if (screen == Screen::SpecialFilePicker) {
    heading = "FUNCTION FILE";
    choices.emplace_back("None");
    choices.insert(choices.end(), specialFiles.begin(), specialFiles.end());
  } else if (screen == Screen::SpecialPicker) {
    auto field = v12::specialFields({specialIndex, globalFunctions})[specialPickerRow];
    heading = field.label;
    for (int value : specialChoices)
      choices.push_back(field.kind == v12::SpecialKind::Source ? sourceChoiceText(value) :
                        field.kind == v12::SpecialKind::Switch ? switchChoiceText(value) :
                        v12::specialValueText({specialIndex, globalFunctions}, field, value));
  } else if (screen == Screen::SensorPicker) {
    auto field = v12::sensorFields(sensorIndex)[sensorPickerRow - 1];
    heading = field.label;
    for (int value : sensorChoices)
      choices.push_back(v12::sensorValueText(sensorIndex, field, value));
  } else if (screen == Screen::RfPicker) {
    heading = rfPickerField.label;
    for (int value : rfChoices)
      choices.push_back(v12::rfChoiceText(rfModule, rfPickerField.key, value));
  }
  if (design.active() != v12::Design::Native &&
      screen != Screen::CurvePresetPicker && screen != Screen::DashboardChoice) {
    drawDesignChoice(ctx, heading, choices);
    return;
  }
  const int pageSize = visibleRows(screen);
  int offset = std::clamp(scroll, 0, std::max(0, int(choices.size()) - 1));
  if (selection < offset || selection >= offset + pageSize)
    offset = std::max(0, selection - pageSize + 1);
  if (ui.layout() == v12::Design::Fusion)
    offset = std::min(offset, std::max(0, int(choices.size()) - pageSize));
  const bool layoutPreview = screen == Screen::DashboardChoice && dashboardChoice == DashboardChoice::Layout;
  const bool curvePreview = screen == Screen::CurvePresetPicker;
  const bool compact = ui.layout() == v12::Design::Fusion && (layoutPreview || curvePreview);
  ui.choiceOverlay(heading, choices, selection, offset, {}, nullptr, compact ? 173 : 288);
  if (layoutPreview)
    drawDashboardLayoutChoices(ui, offset);
  if (curvePreview)
    drawCurvePresetGraph(ui, 200, compact ? 74 : 97, 102, compact ? 132 : 103);
}

void V12NativeUI::drawCurveFormula(v12::Painter& ui) const
{
  char title[32], samples[24];
  snprintf(title, sizeof(title), "CV%02d / FORMULA", curveIndex + 1);
  const int count = formulaSampleCounts[formulaCountIndex];
  snprintf(samples, sizeof(samples), "%d", count);
  ui.title(title, nullptr);
  CurvePlot::drawGrid(ui);
  std::array<v12::PlotPoint, formulaSampleCounts[2]> trace;
  for (int i = 0; i < count; ++i) {
    trace[i] = {CurvePlot::x + CurvePlot::size * float(i) / (count - 1),
                CurvePlot::y + (100 - formulaPoints[i]) * CurvePlot::size / 200.f};
  }
  ui.plotTrace({CurvePlot::x, CurvePlot::y, CurvePlot::size + 1, CurvePlot::size + 1}, trace.data(), count);
  for (int i = 0; i < count; ++i)
    CurvePlot::dot(ui, -100.f + 200.f * i / (count - 1), formulaPoints[i], false);
  ui.label(173, 34, 138, 14, "x and y in -1 to +1", v12::theme.muted(), FONT(XXS));
  const auto row = [&](int y, CurveFormulaRow target, const char* name, const char* value,
                       bool arrow = false) {
    const bool focused = selection == int(target);
    ui.inspectorRow(y, focused, name, value, focused && formulaCountEditing, arrow);
  };
  row(54, CurveFormulaRow::Expression, "Edit formula", "", true);
  ui.label(180, 77, 132, 16, curveExpression.c_str(), v12::theme.accent(), FONT(XS));
  row(98, CurveFormulaRow::Square, "Square", "x^2");
  row(120, CurveFormulaRow::Double, "Double", "2*x");
  row(148, CurveFormulaRow::Samples, "Linear points", samples);
  row(176, CurveFormulaRow::Apply, "Apply to curve", "", true);
  if (formulaClips)
    ui.label(177, 201, 135, 14, "Clipped to +/-100%", v12::theme.muted(), FONT(XXS));
}

void V12NativeUI::drawCurvePresetGraph(v12::Painter& ui, int x, int y, int width,
                                      int height) const
{
  ui.plotFrame(x, y, width, height);
  const int angle = -45 + selection * 15;
  const int count = std::min(curvePointCount(), MAX_POINTS_PER_CURVE);
  std::array<v12::PlotPoint, MAX_POINTS_PER_CURVE> points;
  for (int point = 0; point < count; ++point) {
    points[point] = {x + 3 + (100 + curvePointX(point)) * (width - 7) / 200.f,
                     y + 3 + (100 - curvePresetY(point, angle)) * (height - 7) / 200.f};
  }
  ui.plotTrace({x + 2, y + 2, width - 4, height - 4}, points.data(), count);
  for (int point = 0; point < count; ++point)
    ui.box(int(points[point].x) - 1, int(points[point].y) - 1, 3, 3, v12::theme.text(), v12::theme.text());
}

void V12NativeUI::drawConfirmation(lv_draw_ctx_t* ctx)
{
  auto ui = detailPainter(ctx);
  struct Prompt {
    const char* title;
    const char* question;
    const char* action;
  };
  if (screen != Screen::Confirm) {
    Prompt prompt;
    switch (screen) {
      case Screen::LabelDeleteConfirm:
        prompt = {"REMOVE LABEL", "Remove this label from all models?", "Remove"};
        break;
      case Screen::MixDeleteConfirm:
        prompt = {"DELETE MIX", "Delete this mix line?", "Delete"};
        break;
      case Screen::InputDeleteConfirm:
        prompt = {"DELETE INPUT", "Delete this input line?", "Delete"};
        break;
      case Screen::CurveClearConfirm:
        prompt = {"CLEAR CURVE", "Reset this curve?", "Clear"};
        break;
      case Screen::LogicalClearConfirm:
        prompt = {"CLEAR SWITCH", "Reset this logical switch?", "Clear"};
        break;
      case Screen::SpecialClearConfirm:
        prompt = specialDeleteSlot ? Prompt{"DELETE FUNCTION", "Delete and shift remaining slots?", "Delete"} :
                                    Prompt{"CLEAR FUNCTION", "Reset this function slot?", "Clear"};
        break;
      case Screen::SensorDeleteConfirm:
        prompt = deleteAllSensors ?
            Prompt{"DELETE ALL SENSORS", "Delete all telemetry sensors for this model?", "Delete all"} :
            Prompt{"DELETE SENSOR", "Reset this telemetry sensor?", "Delete"};
        break;
      case Screen::TrimResetConfirm:
        prompt = {"RESET TRIMS", "Reset trims in all flight modes for this model?", "Reset trims"};
        break;
      default:
        return;
    }
    ui.confirmation(prompt.title, prompt.question,
                    screen == Screen::LabelDeleteConfirm ? selectedLabel.c_str() : nullptr,
                    actionMessage.c_str(), prompt.action, selection, true);
    return;
  }

  if (pendingAction == Action::New) {
    const bool fromTemplate = !selectedTemplateFile.empty();
    const char* note = actionMessage.c_str();
    if (fromTemplate && actionMessage.empty()) {
      const std::string script = std::string(TEMPLATES_PATH) + "/" +
          selectedTemplateFolder + "/" + selectedTemplateFile + SCRIPT_EXT;
      if (isFileAvailable(script.c_str(), true)) note = "INCLUDES LUA WIZARD";
    }
    ui.confirmation("CREATE MODEL", fromTemplate ? "Create from template?" :
                    "Create blank model?", fromTemplate ? selectedTemplateFile.c_str() :
                    "New model slot", note, "Create", selection, false);
    return;
  }

  const auto models = libraryModels();
  if (modelSelection >= static_cast<int>(models.size())) return;
  auto* model = models[modelSelection];
  const char* question = "Power off receiver, then confirm";
  const char* button = "Confirm";
  bool caution = true;
  if (pendingAction == Action::Delete) {
    question = "Delete this model?";
    button = "Delete";
  } else if (pendingAction == Action::Duplicate) {
    question = "Duplicate this model?";
    button = "Duplicate";
    caution = false;
  } else if (pendingAction == Action::SaveTemplate) {
    const char* folder = isFileAvailable(PERS_TEMPL_PATH) ? PERS_TEMPL_PATH :
        (isFileAvailable(PERS_TEMPL_PATH_OLD) ? PERS_TEMPL_PATH_OLD : PERS_TEMPL_PATH);
    const std::string target = std::string(folder) + "/" + model->modelName + YAML_EXT;
    caution = isFileAvailable(target.c_str(), true);
    question = caution ? "Overwrite saved template?" : "Save model as template?";
    button = caution ? "Overwrite" : "Save";
  }
  ui.confirmation("CONFIRM", question, model->modelName, actionMessage.c_str(),
                  button, selection, caution);
}

void V12NativeUI::drawRadioClock(lv_draw_ctx_t* ctx)
{
  using namespace v12;
  constexpr auto center = LV_TEXT_ALIGN_CENTER;
  constexpr auto small = DesignFont::Small;
  constexpr auto bold = DesignFont::Bold;
  const auto fill = theme.panel();
  DesignCanvas ui(ctx, design.active(), theme, fill);
  const auto ink = Theme::textOn(fill);
  const auto muted = Theme::mutedOn(fill);
  const auto edge = lv_color_mix(ink, fill, 86);
  const auto accent = Theme::readableAccent(theme.accent(), fill);
  const auto slot = lv_color_mix(ink, fill, 24);

  ui.fill({8, 41, 304, 171}, fill, 3);
  ui.border({8, 41, 304, 171}, edge, 3);
  ui.icon(DesignIcon::Clock, 16, 49, accent);
  ui.text(34, 48, 263, "DATE & TIME", ink, bold);
  ui.line(16, 66, 303, 66, edge);
  ui.line(186, 73, 186, 199, edge);

  const auto choice = [&](DesignBox box, const std::string& value, ClockField field) {
    const bool focused = selection == int(field);
    ui.fill(box, focused ? lv_color_mix(accent, fill, 53) : slot, 2);
    if (focused) ui.border(box, accent, 2);
    ui.text(box.x + 2, box.y + 2, box.w - 4, value, ink, small, center);
  };
  constexpr const char* months[] = {"January", "February", "March", "April", "May", "June",
      "July", "August", "September", "October", "November", "December"};
  choice({17, 74, 58, 17}, std::to_string(clockParts[0]), ClockField::Year);
  choice({80, 74, 98, 17}, months[clockParts[1] - 1], ClockField::Month);

  constexpr const char* weekdays[] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
  constexpr int calendarX = 17, calendarY = 108, dayWidth = 23, dayHeight = 15;
  for (int i = 0; i < 7; ++i)
    ui.text(calendarX + i * dayWidth, 94, dayWidth, weekdays[i], muted, small, center);
  const int first = radioClockFirstWeekday(clockParts[0], clockParts[1]);
  const int days = radioClockDays(clockParts[0], clockParts[1]);
  for (int day = 1; day <= days; ++day) {
    const int cell = first + day - 1;
    const int x = calendarX + cell % 7 * dayWidth;
    const int y = calendarY + cell / 7 * dayHeight;
    const bool current = day == clockParts[2];
    const bool focus = current && selection == int(ClockField::Day);
    if (current) ui.fill({x + 2, y, dayWidth - 4, dayHeight - 1}, focus ? accent : slot, 2);
    ui.text(x, y + 1, dayWidth, std::to_string(day), focus ? Theme::textOn(accent) : ink, small, center);
  }

  constexpr const char* columns[] = {"HOUR", "MIN", "SEC"};
  const auto twoDigits = [](int value) {
    return (value < 10 ? "0" : "") + std::to_string(value);
  };
  for (int i = 0; i < 3; ++i) {
    const int x = 194 + i * 36;
    const int count = i == 0 ? 24 : 60;
    const int value = clockParts[int(ClockField::Hour) + i];
    const auto field = static_cast<ClockField>(int(ClockField::Hour) + i);
    ui.text(x, 78, 33, columns[i], muted, small, center);
    ui.text(x, 102, 33, twoDigits((value + count - 1) % count), muted, small, center);
    choice({x, 118, 33, 17}, twoDigits(value), field);
    ui.text(x, 141, 33, twoDigits((value + 1) % count), muted, small, center);
  }
  choice({194, 174, 105, 23}, "Set date & time", ClockField::Save);
  ui.footer("L/R  FIELD / WHEEL  CHANGE", selection == int(ClockField::Save) ? "ENTER  SET" : "ENTER  NEXT");
}

void V12NativeUI::drawRadioPage(lv_draw_ctx_t* ctx)
{
  using Metrics = v12::ListMetrics;
  auto ui = detailPainter(ctx);
  const bool fusion = ui.layout() == v12::Design::Fusion;
  const bool inRadioMenu = systemTab == SystemTab::Radio && atSystemDestination();
  const auto& section = v12::radioSection(radioPage);
  if (fusion) {
    constexpr int count = std::size(radioIcons);
    const int active = static_cast<int>(radioPage);
    ui.title(section.title, nullptr,
             inRadioMenu ? v12::DesignTabs{} : v12::DesignTabs{radioIcons, nullptr, count, count, active});
  } else {
    ui.title(section.title, "RADIO");
    if (inRadioMenu) {
      const auto tabs = sectionTabs();
      v12::DesignCanvas canvas(ctx, ui.layout(), v12::theme);
      canvas.pageTabs(tabs.icons.data(), tabs.count, tabs.active, tabs.count, 30);
    } else {
      for (int tab = 0; tab < static_cast<int>(std::size(radioIcons)); ++tab)
        ui.menuTab(12 + tab * 50, 29, 46, radioIcons[tab], nullptr,
                   tab == static_cast<int>(radioPage));
    }
  }

  const bool showRange = scroll == 0 && radioPage == v12::RadioPage::Hardware;
  if (showRange) {
    auto range = v12::radioBatteryRange();
    using Endpoint = v12::Painter::BatteryEndpoint;
    const auto focus = selection == 0 ? Endpoint::Minimum :
                       selection == 1 ? Endpoint::Maximum : Endpoint::None;
    if (radioEditing && focus == Endpoint::Minimum) range.minimum = radioDraftValue;
    if (radioEditing && focus == Endpoint::Maximum) range.maximum = radioDraftValue;
    ui.batteryRange(ui.plainListY(0), range, getBatteryVoltage(), focus, radioEditing);
  }
  const int count = radioRows.size();
  const auto groupIsOpen = [&](const v12::RadioRow& row) {
    return openRadioGroups[int(row.group->fold)];
  };
  for (int row = showRange ? 2 : 0; row < visibleRows(screen) && scroll + row < count; ++row) {
    const int index = scroll + row;
    const auto& item = radioRows[index];
    const int y = ui.plainListY(row);
    const bool focused = index == selection;
    if (!item.field) {
      const auto& theme = v12::theme;
      if (item.selectable()) {
        ui.row(y, focused);
        const auto ink = focused ? theme.accent() : theme.muted();
        if (groupIsOpen(item)) {
          ui.line(294, y + 7, 298, y + 11, ink);
          ui.line(298, y + 11, 302, y + 7, ink);
        } else {
          ui.line(296, y + 5, 300, y + 9, ink);
          ui.line(300, y + 9, 296, y + 13, ink);
        }
      } else {
        ui.line(19, y + 18, 302, y + 18, theme.outline());
      }
      ui.label(19, y + 2, 262, 15, item.group->heading,
               focused ? theme.text() : theme.muted(), FONT(BOLD));
      continue;
    }
    const auto& field = *item.field;
    const bool editing = radioEditing && index == selection;
    const auto text = v12::settingFieldText(field, editing ? std::optional<int>(radioDraftValue) : std::nullopt);
    const bool dateTime = radioPage == v12::RadioPage::General && index == v12::radioClockRow;
    ui.valueRow(y, focused, field.label, text.c_str(), editing, dateTime, item.group->heading ? 13 : 0);
  }
  if (!fusion)
    ui.listScroll(ui.plainListY(0), Metrics::step * visibleRows(screen) - 2,
                  count, scroll, visibleRows(screen));
  const auto& focused = radioRows[selection];
  const char* action = focused.field ? "ENTER  EDIT" : groupIsOpen(focused) ? "ENTER  COLLAPSE" : "ENTER  EXPAND";
  ui.footer(radioEditing ? (fusion ? "TURN / EXIT UNDO" : "WHEEL  CHANGE / EXIT  UNDO") :
            fusion ? "L/R PAGE / TURN" : "L/R  PAGE    WHEEL  SELECT",
            radioEditing ? "ENTER  SAVE" : action,
            fusion ? v12::visibleListRange(count, scroll, visibleRows(screen)) : std::string{});
}

void V12NativeUI::drawPage(lv_draw_ctx_t* ctx)
{
  if (drawSdThemes(ctx)) return;
  if (drawDesignPage(ctx)) return;
  if (drawDashboardPage(ctx)) return;
  if (drawControls(ctx)) return;
  if (drawDeviceTools(ctx)) return;
  if (drawNavigation(ctx)) return;
  if (screen == Screen::RadioSettings) {
    drawRadioPage(ctx);
    return;
  }
#if defined(LUA_MODEL_SCRIPTS)
  if (drawMixerScripts(ctx)) return;
#endif
#if defined(USBJ_EX)
  if (drawUsbJoystick(ctx)) return;
#endif
  auto ui = detailPainter(ctx);
  const bool fusion = ui.layout() == v12::Design::Fusion;
  const auto listRange = [&] {
    return fusion ? v12::visibleListRange(listItemCount(), scroll, visibleRows(screen)) : std::string{};
  };

  if (screen == Screen::Home) {
    auto* active = modelCellManager.getCurrentModel();
    ui.label(10, 8, 84, 15, "EDGETX / V12", v12::theme.muted(), FONT(XXS));
    ui.label(87, 4, 146, 21, active ? active->modelName : "NO MODEL",
             v12::theme.text(), FONT(STD), LV_TEXT_ALIGN_CENTER);
    ui.line(10, 26, 309, 26, v12::theme.outline());
    drawMainViewPages(ui);

    int timer = 0;
    while (timer < TIMERS && g_model.timers[timer].mode == TMRMODE_OFF)
      ++timer;
    if (timer < TIMERS) {
      char name[LEN_TIMER_NAME + 10] = {};
      if (g_model.timers[timer].name[0])
        memcpy(name, g_model.timers[timer].name, LEN_TIMER_NAME);
      else
        snprintf(name, sizeof(name), "TIMER %d", timer + 1);
      const int seconds = timersStates[timer].val;
      const int elapsed = std::abs(seconds);
      char time[20];
      if (elapsed < 3600)
        snprintf(time, sizeof(time), "%s%02d:%02d", seconds < 0 ? "-" : "",
                 elapsed / 60, elapsed % 60);
      else
        snprintf(time, sizeof(time), "%s%d:%02d:%02d", seconds < 0 ? "-" : "",
                 elapsed / 3600, (elapsed / 60) % 60, elapsed % 60);
      ui.label(12, 52, 168, 14, name, v12::theme.accent(), FONT(XXS));
      ui.dotTime(12, 67, time);
    } else if (active && active->modelBitmap[0]) {
      drawModelImage(ctx, 0, active, 10, 51, 172, 56);
    } else {
      ui.label(12, 54, 168, 15, "ACTIVE MODEL", v12::theme.muted(), FONT(XXS));
      ui.label(12, 69, 168, 31, active ? active->modelName : "No model",
               v12::theme.text(), FONT(L));
    }

    // The simulator supplies an ADC value even before the periodic filter runs.
    const unsigned voltage = g_vbat100mV ? g_vbat100mV :
                                           (getBatteryVoltage() + 5) / 10;
    char volts[16];
    if (voltage)
      snprintf(volts, sizeof(volts), "%u.%u V", voltage / 10, voltage % 10);
    else
      snprintf(volts, sizeof(volts), "-- V");
    ui.label(212, 52, 96, 15, "TRANSMITTER", v12::theme.muted(), FONT(XXS),
             LV_TEXT_ALIGN_RIGHT);
    ui.battery(213, 68, volts, transmitterBatteryBars(voltage),
               voltage && voltage <= g_eeGeneral.vBatWarn);
    if (!actionMessage.empty())
      ui.label(12, 96, 296, 15, actionMessage.c_str(), v12::theme.warm(), FONT(XXS));

    for (int i = 0; i < 4; ++i)
      ui.outputLane(i < 2 ? 12 : 212, 116 + (i % 2) * 51, i, channelOutputs[i]);

    const bool live = TELEMETRY_STREAMING();
    const unsigned rssi = live ? TELEMETRY_RSSI() : 0;
    constexpr unsigned levels[] = {30, 40, 50, 60, 80};
    for (int i = 0; i < int(std::size(levels)); ++i) {
      const auto ink = rssi >= levels[i] ? v12::theme.accent() : v12::theme.outline();
      const int height = 8 + i * 5;
      ui.box(138 + i * 9, 140 - height, 6, height, ink, ink);
    }
    char link[24];
    if (live) {
      const auto* stat = getRxStatLabels();
      snprintf(link, sizeof(link), "%s %u%s", stat->label, rssi, stat->unit);
    } else {
      snprintf(link, sizeof(link), "NO TELEMETRY");
    }
    ui.label(108, 146, 104, 13, link, v12::theme.muted(), FONT(XXS),
             LV_TEXT_ALIGN_CENTER);
    if (timer < TIMERS && active && active->modelBitmap[0])
      drawModelImage(ctx, 0, active, 119, 162, 82, 45);
    ui.footer("SYS  MENU", "MODEL  LIBRARY");
    return;
  }

  if (screen == Screen::Menu) {
    drawSystemMenu(ctx);
    return;
  }

  if (screen == Screen::Tools) {
    using Icon = v12::DesignIcon;
    ui.title("TOOLS", nullptr);
    ui.menuTile(12, 34, selection == 0, Icon::Scope,
                "DIAGNOSTICS", "BATTERY / OUTPUT");
    ui.menuTile(166, 34, selection == 1, Icon::Storage,
                "SD CARD", "FILES");
    ui.menuTile(12, 80, selection == 2, Icon::Target,
                "CALIBRATION", "STICKS / POTS");
    if (radioTrainerEnabled())
      ui.menuTile(166, 80, selection == 3, Icon::Trainer,
                  "TRAINER", "INPUT MIX");
    ui.menuTile(12, 126, selection == 4, Icon::Script,
                "LUA TOOLS", "SD SCRIPTS");
    ui.menuTile(166, 126, selection == 5, Icon::Clock,
                "STATISTICS", "SESSION / TIMERS");
    ui.menuTile(12, 172, selection == 6, Icon::Tools,
                "DEVICE TOOLS", "GPS / RF");
    ui.menuTile(166, 172, selection == 7, Icon::Info,
                "FIRMWARE", "BUILD INFO");
    ui.footer("EXIT  SYSTEM", "ENTER  OPEN");
    return;
  }

  if (screen == Screen::Version) {
    ui.title("FIRMWARE", "HELLORADIO V12");
    const auto stampValue = [](const char* stamp) {
      const auto* separator = strstr(stamp, ": ");
      return separator ? separator + 2 : stamp;
    };
    ui.label(15, 44, 290, 22, stampValue(fw_stamp), v12::theme.text(), FONT(STD));
    ui.label(15, 69, 290, 22, stampValue(vers_stamp), v12::theme.text(), FONT(STD));
    ui.valueRow(102, false, "Build date", stampValue(date_stamp));
    ui.valueRow(126, false, "Build time", stampValue(time_stamp));
    ui.valueRow(158, selection == 0, "Modules / RX version", "", false, true);
    ui.valueRow(179, selection == 1, "Build options", "", false, true);
    ui.footer(atSystemDestination() ? "L/R  PAGE" : "EXIT  TOOLS", "EDGETX.ORG");
    return;
  }

  if (screen == Screen::ModuleVersions) {
    ui.title("MODULES / RX VERSION", nullptr);
    drawModuleVersion(ui, INTERNAL_MODULE, 36);
    drawModuleVersion(ui, EXTERNAL_MODULE, 125);
    ui.footer("EXIT  FIRMWARE", "");
    return;
  }

  if (screen == Screen::BuildOptions) {
    ui.title("BUILD OPTIONS", nullptr);
    for (int i = 0; i < visibleRows(screen) && scroll + i < listItemCount(); ++i)
      ui.actionRow(ui.plainListY(i), selection == scroll + i, options[scroll + i]);
    ui.footer("EXIT  FIRMWARE", "", listRange());
    return;
  }

  if (screen == Screen::CockpitActions || screen == Screen::Reset) {
    using Icon = v12::DesignIcon;
    const bool reset = screen == Screen::Reset;
    ui.title(reset ? "RESET" : "COCKPIT ACTIONS", nullptr);
    constexpr std::pair<Icon, const char*> actions[] = {
        {Icon::Widget, "Custom screens"}, {Icon::Output, "Channel monitor"},
        {Icon::Logic, "Logical switches"}, {Icon::Note, "Model notes"},
        {Icon::Reset, "Reset"}, {Icon::Star, "Favorites"}, {Icon::Key, "Key shortcuts"}};
    const int count = reset ? TIMERS + 2 : int(std::size(actions));
    for (int i = 0; i < count; ++i) {
      const int y = ui.plainListY(i);
      if (reset) {
        const auto label = i == 0 ? "Flight session" :
                           i > TIMERS ? "Telemetry" : "Timer " + std::to_string(i);
        ui.actionRow(y, selection == i, label.c_str());
      } else {
        ui.navigationRow(y, selection == i, actions[i].first, actions[i].second);
      }
    }
    ui.footer(actionMessage.empty() ? "EXIT  BACK" : actionMessage.c_str(), reset ? "ENTER  RESET" : "ENTER  OPEN");
    return;
  }

  if (screen == Screen::Diagnostics) {
    drawDiagnostics(ctx);
    return;
  }

  if (screen == Screen::Calibration) {
    drawCalibration(ctx);
    return;
  }

  if (screen == Screen::TrainerModel || screen == Screen::TrainerRadio) {
    drawTrainer(ctx);
    return;
  }

  if (screen == Screen::LuaTools) {
    ui.title("LUA TOOLS", nullptr);
    if (luaToolNames.empty())
      ui.label(15, 58, 287, 40, "No Lua tools in /SCRIPTS/TOOLS", v12::theme.muted());
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int row = scroll + i;
      if (row >= static_cast<int>(luaToolNames.size())) break;
      ui.navigationRow(ui.plainListY(i), selection == row,
                       v12::DesignIcon::Script, luaToolNames[row].c_str());
    }
    ui.footer(actionMessage.empty() ? "EXIT  BACK" : actionMessage.c_str(), "ENTER  RUN");
    return;
  }

  if (screen == Screen::Statistics) {
    drawStatistics(ctx);
    return;
  }

  if (screen == Screen::SdBrowser) {
    ui.title("SD CARD", sdPath.c_str());
    if (!fusion)
      ui.label(15, 38, 287, 13, actionMessage.empty() ? "FILE / FOLDER" : actionMessage.c_str(),
               v12::theme.accent(), FONT(XXS));
    int parentOffset = sdPath == "/" ? 0 : 1;
    if (!sdItemCount())
      ui.label(21, 86, 270, 18, actionMessage.empty() ?
               "EMPTY DIRECTORY" : actionMessage.c_str(),
               v12::theme.muted(), FONT(XS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= sdItemCount()) break;
      const int y = ui.plainListY(i);
      if (parentOffset && index == 0) {
        ui.navigationRow(y, selection == index, v12::DesignIcon::Folder, ".. / Parent folder");
        continue;
      }
      const auto& entry = sdEntries[index - parentOffset];
      char detail[20];
      if (entry.directory) {
        snprintf(detail, sizeof(detail), "FOLDER");
      } else if (entry.size < 1024) {
        snprintf(detail, sizeof(detail), "%lu B", static_cast<unsigned long>(entry.size));
      } else {
        snprintf(detail, sizeof(detail), "%lu KB",
                 static_cast<unsigned long>(1 + (entry.size - 1) / 1024));
      }
      ui.navigationRow(y, selection == index, entry.directory ? v12::DesignIcon::Folder :
                       fileIcon(entry.name.c_str()), entry.name.c_str(), detail);
    }
    ui.footer(fusion && !actionMessage.empty() ? actionMessage.c_str() : "HOLD ENTER  ACTIONS",
              "ENTER  OPEN", listRange());
    return;
  }

  if (screen == Screen::SdPreview) {
    ui.title("FILE PREVIEW", previewName.c_str());
    if (!sdBitmapPreview.empty()) {
      images.draw(ctx, 0, sdBitmapPreview.c_str(), 8, 39, 304, 171);
      ui.footer("EXIT  BROWSER", "");
      return;
    }
    ui.label(15, 38, 287, 13, "FIRST 2 KB / TEXT", v12::theme.accent(),
             FONT(XXS));
    for (int i = 0; i < 8; ++i) {
      int index = scroll + i;
      if (index >= static_cast<int>(previewLines.size())) break;
      ui.label(18, 57 + i * 19, 286, 17, previewLines[index].c_str(),
               v12::theme.text(), FONT(XXS));
    }
    ui.footer("EXIT  BROWSER", "ROTATE  SCROLL");
    return;
  }

  if (screen == Screen::ModelBasics) {
    const auto* model = modelCellManager.getCurrentModel();
    ui.title("MODEL BASICS", model ? model->modelName : "NO MODEL");
    for (int i = 0; i < visibleRows(screen) && scroll + i < int(ModelBasicsRow::Count); ++i) {
      const int index = scroll + i;
      std::string value;
      if (index == int(ModelBasicsRow::Name) && model) value = model->modelName;
      else if (index == int(ModelBasicsRow::Image))
        value = model && model->modelBitmap[0] ? model->modelBitmap : "None";
      else if (index == int(ModelBasicsRow::Timers)) {
        const int configured = std::count_if(std::begin(g_model.timers), std::end(g_model.timers),
                                              [](const auto& timer) { return timer.mode != 0; });
        value = std::to_string(configured) + " configured";
      }
      const auto& entry = modelBasicsEntries[index];
      ui.navigationRow(ui.plainListY(i), selection == index, entry.icon, entry.label, value.c_str());
    }
    ui.footer(actionMessage.empty() ? "EXIT  SYSTEM" : actionMessage.c_str(), "ENTER  OPEN", listRange());
    return;
  }

  if (screen == Screen::ModelSettings) {
    const auto& section = v12::modelSection(modelSectionIndex);
    ui.title(section.title, fusion ? nullptr : section.subtitle);
    if (!fusion) ui.label(15, 38, 287, 13, "SETTING", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= section.count) break;
      const auto& field = section.fields[index];
      std::string value = v12::settingFieldText(field);
      ui.valueRow(ui.plainListY(i), selection == index, field.label,
                  value.c_str(), modelEditing);
    }
    ui.footer(modelEditing ? (fusion ? "TURN / EXIT UNDO" : "ROTATE  CHANGE / EXIT  UNDO") :
                 "WHEEL  SELECT", modelEditing ? "ENTER  SAVE" :
                 "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::Outputs) {
    ui.title("OUTPUTS", nullptr);
    const auto outputHeading = std::string("OUT ") + STR_US;
    const TableColumn columns[] = {
        {17, 70, "CHANNEL"}, {89, 42, "MIN"}, {133, 42, "MAX"},
        {177, 46, "SUBTRIM"}, {260, 46, outputHeading.c_str()}};
    tableHeading(ui, columns, ui.columnHeadingY());
    ui.label(224, ui.columnHeadingY(), 34, 13, "LIVE", v12::theme.muted(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int index = scroll + i;
      if (index >= MAX_OUTPUT_CHANNELS) break;
      const auto* output = limitAddress(index);
      char name[LEN_CHANNEL_NAME + 10];
      snprintf(name, sizeof(name), "%02d%s %.*s", index + 1,
               output->revert ? "R" : " ", LEN_CHANNEL_NAME, output->name);
      const auto subtrim = v12::settingFieldText(v12::modelOutputField(0), index);
      const auto minimum = v12::settingFieldText(v12::modelOutputField(1), index);
      const auto maximum = v12::settingFieldText(v12::modelOutputField(2), index);
      const int percent = calcRESXto100(channelOutputs[index]);
      const auto live = v12::channelMicrosecondsText(index, channelOutputs[index], false);
      const char* values[] = {name, minimum.c_str(), maximum.c_str(), subtrim.c_str(), live.c_str()};
      const int y = ui.tableListY(i);
      tableLine(ui, columns, values, y, index == selection);
      ui.signalTrack(224, y + 9, 30, percent, g_model.extendedLimits ? LIMIT_EXT_PERCENT : LIMIT_STD_PERCENT);
    }
    ui.footer(actionMessage.empty() ? "HOLD ENTER  ACTIONS" : actionMessage.c_str(),
              "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::OutputActions) {
    char channel[12];
    snprintf(channel, sizeof(channel), "CH%02d", outputIndex + 1);
    ui.title("OUTPUT ACTIONS", channel);
    for (int i = 0; i < int(std::size(outputActions)); ++i) {
      if (i == int(OutputAction::ExtendedLimits))
        ui.checkRow(ui.plainListY(i), selection == i, outputActions[i],
                    g_model.extendedLimits);
      else
        ui.actionRow(ui.plainListY(i), selection == i, outputActions[i]);
    }
    ui.footer("EXIT  OUTPUTS", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::OutputSettings) {
    char title[32];
    snprintf(title, sizeof(title), "OUTPUT / CH%02d", outputIndex + 1);
    ui.title(title, "CHANNEL LIMITS / ACTIVE MODEL");
    const auto* limits = limitAddress(outputIndex);
    const int low = limits->revert ? -LIMIT_MAX(limits) : LIMIT_MIN(limits);
    const int high = limits->revert ? -LIMIT_MIN(limits) : LIMIT_MAX(limits);
    const int live = calcRESXto1000(channelOutputs[outputIndex]);
    ui.label(15, 37, 78, 13, "LIVE / TRAVEL", v12::theme.muted(), FONT(XXS));
    ui.limitTrack(98, 42, 139, g_model.extendedLimits ? LIMIT_EXT_MAX : LIMIT_STD_MAX,
                  low, high, live);
    const auto liveText = v12::channelMicrosecondsText(outputIndex, channelOutputs[outputIndex]);
    ui.label(243, 36, 61, 14, liveText.c_str(), v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index > v12::modelOutputFieldCount()) break;
      if (index == 0) {
        char name[LEN_CHANNEL_NAME + 1];
        memcpy(name, limitAddress(outputIndex)->name, LEN_CHANNEL_NAME);
        name[LEN_CHANNEL_NAME] = '\0';
        ui.valueRow(v12::ListMetrics::y(i), selection == 0, "Name",
                    name[0] ? name : "--", false, true);
        continue;
      }
      const auto& field = v12::modelOutputField(index - 1);
      std::string value = v12::settingFieldText(field, outputIndex);
      ui.valueRow(v12::ListMetrics::y(i), selection == index, field.label,
                  value.c_str(), outputEditing);
    }
    int dataIndex = 0;
    ui.footer(outputEditing ? "ROTATE  CHANGE / EXIT  UNDO" : numberSourceField(dataIndex) ?
                 "HOLD ENTER  SOURCE" : "WHEEL  SELECT", outputEditing ? "ENTER  SAVE" :
                 "ENTER  EDIT");
    return;
  }

  if (screen == Screen::Mixes || screen == Screen::Inputs) {
    const bool input = screen == Screen::Inputs;
    const bool monitor = !input && showMixMonitors;
    const bool placing = linePlacementPending(input);
    char placement[32] = {};
    if (placing) {
      const char* verb = linePlacement.edit == LineEdit::Copy ? "COPY" :
                         linePlacement.edit == LineEdit::Move ? "MOVE" : "INSERT";
      const int origin = input ? expoAddress(linePlacement.source)->chn :
                                 mixAddress(linePlacement.source)->destCh;
      snprintf(placement, sizeof(placement), "%s %s%02d", verb, input ? "I" : "CH", origin + 1);
      if (fusion) snprintf(placement, sizeof(placement), "%s", verb);
    }
    ui.title(input ? "INPUTS" : "MIXES", placing ? placement : nullptr);
    const TableColumn columns[] = {
        {17, 39, input ? "INPUT" : "CH"}, {57, 48, "SOURCE"}, {106, 34, "WGT"},
        {141, 38, "SW"}, {180, 41, "CURVE"}, {222, 52, monitor ? "MIX" : "NAME"},
        {275, 30, monitor ? "OUT" : "FM"}};
    tableHeading(ui, columns);
    const int count = input ? v12::inputLineCount() : getMixCount();
    const int rows = lineListCount(input);
    const bool after = placing && linePlacement.targets[linePlacement.target].after;
    auto position = listRange();
    if (placing && fusion) {
      const auto name = [&](int index) {
        return std::string(input ? "I" : "CH") + std::to_string(index + 1);
      };
      const int origin = input ? expoAddress(linePlacement.source)->chn :
                                 mixAddress(linePlacement.source)->destCh;
      position = name(origin) + " > " + name(linePlacement.rows[selection].channel);
      ui.box(220, 38, 87, 13, v12::theme.background(), v12::theme.background());
      ui.label(220, 38, 86, 13, position.c_str(), v12::theme.accent(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    }
    const int capacity = input ? MAX_EXPOS : MAX_MIXERS;
    int channelSize[MAX_OUTPUT_CHANNELS] = {};
    if (!input) {
      for (int index = 0; index < count; ++index)
        ++channelSize[mixAddress(index)->destCh];
    }
    for (int i = 0; i < visibleRows(screen) && scroll + i < rows; ++i) {
      const int row = scroll + i;
      const int index = placing ? linePlacement.rows[row].line : row;
      const int y = v12::ListMetrics::y(i);
      if (index < 0) {
        char name[12];
        snprintf(name, sizeof(name), "%s%02d", input ? "I" : "CH",
                 linePlacement.rows[row].channel + 1);
        ui.actionRow(y, selection == row, name, input ? "EMPTY INPUT" : "EMPTY CHANNEL");
        continue;
      }
      if (index == count) {
        ui.actionRow(y, selection == row, input ? "+ Add input" : "+ Add mix",
                     count >= capacity ? "FULL" : input ? "CHOOSE INPUT" : "CHOOSE CHANNEL");
        continue;
      }

      const auto* expo = input ? expoAddress(index) : nullptr;
      const auto* mix = input ? nullptr : mixAddress(index);
      const int channel = input ? expo->chn : mix->destCh;
      const auto source = std::string(getSourceString(input ? expo->srcRaw : mix->srcRaw));
      const int sw = input ? expo->swtch : mix->swtch;
      const auto curve = input ? expo->curve : mix->curve;
      const int mask = input ? expo->flightModes : mix->flightModes;
      const auto* lineName = input ? expo->name : mix->name;
      const std::string name(lineName, strnlen(lineName, LEN_EXPOMIX_NAME));
      SourceNumVal weight;
      weight.rawValue = input ? expo->weight : mix->weight;
      char number[12], weightText[20], curveText[20] = "-";
      static constexpr const char* operations[] = {"+", "*", "="};
      if (input)
        snprintf(number, sizeof(number), "I%02d", channel + 1);
      else
        snprintf(number, sizeof(number), "%02d %s", channel + 1,
                 operations[std::min<int>(mix->mltpx, std::size(operations) - 1)]);
      if (weight.isSource)
        snprintf(weightText, sizeof(weightText), "%s", getSourceString(weight.value));
      else
        snprintf(weightText, sizeof(weightText), "%d%%", weight.value);
      if (curve.value && isCurveValid(curve)) getCurveRefString(curveText, sizeof(curveText), curve);
      const auto mixed = monitor ? v12::channelValueText(channel, ex_chans[channel]) : std::string{};
      const auto live = monitor ? v12::channelValueText(channel, channelOutputs[channel]) : std::string{};
      const auto phases = mask ? std::to_string(v12::lineFlightModeCount(input, index)) + "/" +
                                       std::to_string(MAX_FLIGHT_MODES) : "ALL";
      const char* values[] = {number, source.c_str(), weightText,
                              sw ? getSwitchPositionName(sw) : "-", curveText,
                              monitor ? mixed.c_str() : name.c_str(), monitor ? live.c_str() : phases.c_str()};
      const bool active = input ? isExpoActive(index) : isMixActive(index);
      tableLine(ui, columns, values, y, selection == row, active ? 2 : -1);
      if (!input && channelSize[channel] > 1) {
        const auto ink = selection == row ? v12::theme.accent() : v12::theme.muted();
        if (i == 0 || index == 0 || mixAddress(index - 1)->destCh != channel) {
          char badge[5];
          snprintf(badge, sizeof(badge), "%d", channelSize[channel]);
          ui.box(41, y + 2, 13, 14, v12::theme.surface(), ink, 1, 2);
          ui.label(42, y + 2, 11, 14, badge, ink, FONT(XXS), LV_TEXT_ALIGN_CENTER);
        } else {
          ui.line(47, y - 2, 47, y + 10, ink);
          ui.line(47, y + 10, 52, y + 10, ink);
        }
      }
      if (placing && index == linePlacement.source) {
        ui.box(10, y + 7, 4, 4, v12::theme.muted(), v12::theme.muted(), 0, 2);
      }
      if (placing && row == selection) {
        if (fusion) {
          const int markerY = after ? std::min(y + v12::ListMetrics::height, LCD_H - 1) : y - 2;
          ui.line(14, markerY, 307, markerY, v12::theme.accent());
        } else {
          ui.insertionMarker(y + (after ? v12::ListMetrics::height : 0));
        }
      }
    }
    ui.footer(placing ? "TURN  POSITION" :
              actionMessage.empty() ? "HOLD ENTER  ACTIONS" : actionMessage.c_str(),
              placing ? "ENTER  PLACE" : "ENTER  EDIT", position);
    return;
  }

  if (screen == Screen::MixDetails) {
    auto* mix = mixAddress(mixIndex);
    const auto response = mixResponse(mixIndex);
    char title[32];
    snprintf(title, sizeof(title), "MIX / CH%02d", mix->destCh + 1);
    ui.title(title, nullptr);
    linePreview(ui, response, mix->srcRaw, mix->destCh, isMixActive(mixIndex));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= v12::mixFieldCount() + 4) break;
      int y = v12::ListMetrics::y(i);
      if (index == 0) {
        char name[LEN_EXPOMIX_NAME + 1];
        memcpy(name, mix->name, LEN_EXPOMIX_NAME);
        name[LEN_EXPOMIX_NAME] = '\0';
        ui.editorRow(y, selection == index, "Name", name[0] ? name : "--",
                    false, true);
      } else if (index == 1) {
        ui.editorRow(y, selection == index, "Source",
                    getSourceString(mix->srcRaw), false, true);
      } else if (index == 2) {
        ui.editorRow(y, selection == index, "Switch",
                    getSwitchPositionName(mix->swtch), false, true);
      } else if (index == v12::mixFieldCount() + 3) {
        std::string count = std::to_string(
            v12::lineFlightModeCount(false, mixIndex)) + " active";
        ui.editorRow(y, selection == index, "Flight modes",
                    count.c_str(), false, true);
      } else {
        const auto& field = v12::mixField(index - 3);
        std::string value = v12::mixFieldText(index - 3, mixIndex);
        ui.editorRow(y, selection == index, field.label,
                    value.c_str(), mixEditing);
      }
    }
    int dataIndex = 0;
    ui.footer(mixEditing ? "ROTATE  CHANGE / EXIT  UNDO" : numberSourceField(dataIndex) ?
                 "HOLD ENTER  SOURCE" : "WHEEL  SELECT", mixEditing ? "ENTER  SAVE" :
                 "ENTER  EDIT");
    return;
  }

  if (screen == Screen::MixFlightModes ||
      screen == Screen::InputFlightModes) {
    bool input = screen == Screen::InputFlightModes;
    ui.title(input ? "INPUT FLIGHT MODES" : "MIX FLIGHT MODES",
             "SELECT ACTIVE PHASES");
    if (!fusion) ui.label(15, 38, 287, 13, "PHASE", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int phase = scroll + i;
      if (phase >= MAX_FLIGHT_MODES) break;
      char name[24];
      snprintf(name, sizeof(name), "FM%d", phase);
      ui.valueRow(ui.plainListY(i), selection == phase, name,
          v12::lineFlightModeEnabled(input, input ? inputIndex : mixIndex,
                                     phase) ? "ACTIVE" : "OFF");
    }
    ui.footer("WHEEL  SELECT", "ENTER  TOGGLE");
    return;
  }

  if (screen == Screen::MixSourcePicker ||
      screen == Screen::MixSwitchPicker ||
      screen == Screen::MixChannelPicker) {
    bool sourcePicker = screen == Screen::MixSourcePicker;
    bool switchPicker = screen == Screen::MixSwitchPicker;
    ui.title(sourcePicker ? "MIX SOURCE" :
             switchPicker ? "MIX SWITCH" : "MIX CHANNEL",
             "ROTATE AND CONFIRM");
    ui.label(15, 38, 287, 13, "CHOICE", v12::theme.accent(), FONT(XXS));
    int count = sourcePicker ? int(mixSources.size()) :
                switchPicker ? int(timerSwitches.size()) : MAX_OUTPUT_CHANNELS;
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= count) break;
      char channel[20];
      if (!sourcePicker && !switchPicker)
        snprintf(channel, sizeof(channel), "CH%02d", index + 1);
      const auto text = sourcePicker ? sourceChoiceText(mixSources[index]) :
                        switchPicker ? switchChoiceText(timerSwitches[index]) :
                        channel;
      ui.actionRow(v12::ListMetrics::y(i), selection == index, text.c_str());
    }
    ui.footer("WHEEL  SELECT", "ENTER  SELECT");
    return;
  }

  if (screen == Screen::InputDetails) {
    auto* expo = expoAddress(inputIndex);
    char title[32];
    snprintf(title, sizeof(title), "INPUT / I%02d", expo->chn + 1);
    ui.title(title, nullptr);
    const LineResponse response{expo->curve, getSourceNumFieldValue(expo->weight, -100, 100),
        divRoundClosest(calc100toRESX(getSourceNumFieldValue(expo->offset, -100, 100)), 10),
        expo->mode, false};
    linePreview(ui, response, expo->srcRaw, expo->chn, isExpoActive(inputIndex), expo->scale);
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= v12::inputFieldCount() + 5) break;
      int y = ui.plainListY(i);
      if (index <= 1) {
        char name[(LEN_INPUT_NAME > LEN_EXPOMIX_NAME ?
                   LEN_INPUT_NAME : LEN_EXPOMIX_NAME) + 1];
        const char* source = index == 0 ? g_model.inputNames[expo->chn] :
                                          expo->name;
        const size_t size = index == 0 ? LEN_INPUT_NAME : LEN_EXPOMIX_NAME;
        memcpy(name, source, size);
        name[size] = '\0';
        ui.editorRow(y, selection == index,
                    index == 0 ? "Input name" : "Line name",
                    name[0] ? name : "--", false, true);
      } else if (index == 2) {
        ui.editorRow(y, selection == index, "Source",
                    getSourceString(expo->srcRaw), false, true);
      } else if (index == 3) {
        ui.editorRow(y, selection == index, "Switch",
                    getSwitchPositionName(expo->swtch), false, true);
      } else if (index == v12::inputFieldCount() + 4) {
        std::string count = std::to_string(
            v12::lineFlightModeCount(true, inputIndex)) + " active";
        ui.editorRow(y, selection == index, "Flight modes",
                    count.c_str(), false, true);
      } else {
        const auto& field = v12::inputField(index - 4);
        std::string value = v12::inputFieldText(index - 4, inputIndex);
        ui.editorRow(y, selection == index, field.label,
                    value.c_str(), inputEditing);
      }
    }
    int dataIndex = 0;
    ui.footer(inputEditing ? (fusion ? "TURN / EXIT UNDO" : "ROTATE  CHANGE / EXIT  UNDO") : numberSourceField(dataIndex) ?
                 "HOLD ENTER  SOURCE" : "WHEEL  SELECT", inputEditing ? "ENTER  SAVE" :
                 "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::InputSourcePicker ||
      screen == Screen::InputSwitchPicker ||
      screen == Screen::InputChannelPicker) {
    bool sourcePicker = screen == Screen::InputSourcePicker;
    bool switchPicker = screen == Screen::InputSwitchPicker;
    ui.title(sourcePicker ? "INPUT SOURCE" :
             switchPicker ? "INPUT SWITCH" : "INPUT NUMBER",
             "ROTATE AND CONFIRM");
    ui.label(15, 38, 287, 13, "CHOICE", v12::theme.accent(), FONT(XXS));
    int count = sourcePicker ? int(mixSources.size()) :
                switchPicker ? int(timerSwitches.size()) : MAX_INPUTS;
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= count) break;
      char input[20];
      if (!sourcePicker && !switchPicker)
        snprintf(input, sizeof(input), "I%02d", index + 1);
      const auto text = sourcePicker ? sourceChoiceText(mixSources[index]) :
                        switchPicker ? switchChoiceText(timerSwitches[index]) :
                        input;
      ui.actionRow(v12::ListMetrics::y(i), selection == index, text.c_str());
    }
    ui.footer("WHEEL  SELECT", "ENTER  SELECT");
    return;
  }

  if (screen == Screen::FlightModes) {
    ui.title("FLIGHT MODES", fusion ? nullptr : "PHASES / ROTARY");
    static constexpr TableColumn columns[] = {{27, 28, "MODE"}, {55, 41, ""}, {98, 36, "SW"},
                                              {263, 21, "IN"}, {287, 24, "OUT"}};
    tableHeading(ui, columns, ui.columnHeadingY());
    const int trimCount = std::min<int>(4, keysGetMaxTrims());
    const auto trimColumn = [](int trim) { return 135 + 31 * trim; };
    for (int trim = 0; trim < trimCount; ++trim)
      ui.label(trimColumn(trim), ui.columnHeadingY(), 28, 13, getAnalogShortLabel(trim),
               v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_CENTER);
    const int currentPhase = getFlightMode();
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= listItemCount()) break;
      const int y = ui.tableListY(0) + flightModeRowHeight * i;
      if (index == MAX_FLIGHT_MODES) {
        ui.valueRow(y + 2, selection == index, "Check FM trims", trimsCheckTimer ? "ACTIVE" : "");
        continue;
      }
      const auto& flight = g_model.flightModeData[index];
      char name[LEN_FLIGHT_MODE_NAME + 1];
      memcpy(name, flight.name, LEN_FLIGHT_MODE_NAME);
      name[LEN_FLIGHT_MODE_NAME] = '\0';
      char label[12];
      snprintf(label, sizeof(label), "FM%d", index);
      const bool active = index == currentPhase;
      const auto seconds = [](unsigned duration) {
        return formatNumberAsString(duration, PREC1);
      };
      const auto fadeIn = seconds(flight.fadeIn), fadeOut = seconds(flight.fadeOut);
      const char* values[] = {label, name, index == 0 ? "BASE" : getSwitchPositionName(flight.swtch),
                             fadeIn.c_str(), fadeOut.c_str()};
      tableLine(ui, columns, values, y, selection == index, active ? 0 : -1, flightModeRowHeight);
      ui.statusDot(16, y + 9, active);
      for (int trim = 0; trim < trimCount; ++trim) {
        const auto mode = flightTrimMode(index, trim);
        std::string source;
        if (mode == TRIM_MODE_NONE) source = "—";
        else if (mode == TRIM_MODE_3POS) source = "3P";
        else if (mode == latchingTrimChoice) source = "3L";
        else if (mode == toggleTrimChoice) source = "2T";
        else if (mode == twoPositionTrimChoice) source = "2L";
        else if (mode == dualToggleTrimChoice) source = "2x2";
        else source = std::string(mode & 1 ? "+" : "=") + std::to_string(mode >> 1);
        const int x = trimColumn(trim);
        const bool numeric = mode != TRIM_MODE_NONE && mode != TRIM_MODE_3POS;
        ui.label(x, y + (numeric ? 1 : 5), 28, 10, source.c_str(), v12::theme.muted(),
                 FONT(XXS), LV_TEXT_ALIGN_CENTER);
        if (numeric) {
          const auto latch = getTrimLatchMode(index, trim);
          std::string value;
          if (latch == TrimLatchMode::DualToggle) {
            constexpr const char* states[] = {"OFF", "-", "+", "-+"};
            value = states[latchedTrimToggleBits(trim)];
          } else if (isTwoPositionTrim(latch)) {
            value = latchedTrimPosition(latch, trim) > 0 ? "ON" : "OFF";
          } else {
            value = std::to_string(latch == TrimLatchMode::ThreePosition ?
                                   latchedTrimPosition(latch, trim) * 100 : getTrimValue(index, trim));
          }
          ui.label(x, y + 11, 28, 10, value.c_str(), v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_CENTER);
        }
      }
    }
    ui.footer("WHEEL  SELECT", "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::FlightDetails) {
    char title[32];
    snprintf(title, sizeof(title), "FLIGHT MODE / FM%d", flightIndex);
    ui.title(title, nullptr);
    drawFlightSummary(ui, flightIndex);
    const auto& flight = g_model.flightModeData[flightIndex];
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= listItemCount()) break;
      int y = ui.plainListY(i);
      if (index == 0) {
        char name[LEN_FLIGHT_MODE_NAME + 1];
        memcpy(name, flight.name, LEN_FLIGHT_MODE_NAME);
        name[LEN_FLIGHT_MODE_NAME] = '\0';
        ui.editorRow(y, selection == index, "Name", name[0] ? name : "--",
                    false, true);
      } else if (index == 1) {
        ui.editorRow(y, selection == index, "Switch",
                    flightIndex == 0 ? "Always" :
                    getSwitchPositionName(flight.swtch), false,
                    flightIndex > 0);
      } else if (index <= 3) {
        const auto& field = v12::flightField(index - 2);
        std::string value = v12::settingFieldText(field, flightIndex);
        ui.editorRow(y, selection == index, field.label,
                    value.c_str(), flightEditing);
      } else if (index < flightTrimStartRow()) {
        ui.editorRow(y, selection == index, "Global variables", "", false, true);
      } else {
        int trim = index - flightTrimStartRow();
        const auto& data = flight.trim[trim];
        std::string name = "Trim " + std::to_string(trim + 1);
        const int mode = flightTrimMode(flightIndex, trim);
        std::string value = trimModeText(mode);
        if (mode >= 0) value += " / " + std::to_string(data.value);
        ui.editorRow(y, selection == index, name.c_str(),
                    value.c_str(), false, true);
      }
    }
    ui.footer(flightEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
                 "WHEEL  SELECT", flightEditing ? "ENTER  SAVE" :
                 "ENTER  EDIT");
    return;
  }

  if (screen == Screen::FlightSwitchPicker) {
    ui.title("FLIGHT SWITCH", "SELECT ACTIVATION");
    ui.label(15, 38, 287, 13, "SWITCH", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= int(timerSwitches.size())) break;
      ui.actionRow(v12::ListMetrics::y(i), selection == index,
                   switchChoiceText(timerSwitches[index]).c_str());
    }
    ui.footer("WHEEL  SELECT", "ENTER  SELECT");
    return;
  }

  if (screen == Screen::FlightTrim) {
    char title[32];
    snprintf(title, sizeof(title), "FM%d / TRIM %d", flightIndex,
             trimIndex + 1);
    ui.title(title, "TRIM LINK AND VALUE");
    const auto& trim = g_model.flightModeData[flightIndex].trim[trimIndex];
    const auto latch = getTrimLatchMode(flightIndex, trimIndex);
    std::string mode = trimModeText(flightTrimMode(flightIndex, trimIndex));
    std::string value = std::to_string(trim.value);
    ui.valueRow(v12::ListMetrics::y(0), selection == 0, "Mode", mode.c_str(), false, true);
    if (latch == TrimLatchMode::DualToggle) {
      const auto bits = latchedTrimToggleBits(trimIndex);
      ui.box(8, 92, 304, 112, v12::theme.panel(), v12::theme.outline(), 1, 4);
      ui.label(17, 103, 284, 18, "INDEPENDENT TRIM TOGGLES", v12::theme.muted(), FONT(XXS));
      dataCell(ui, 17, 140, 137, "TRIM -", bits & 1 ? "ON  +100%" : "OFF  -100%", bits & 1);
      dataCell(ui, 166, 140, 137, "TRIM +", bits & 2 ? "ON  +100%" : "OFF  -100%", bits & 2);
      return;
    }
    if (latch != TrimLatchMode::None) {
      const int position = latchedTrimPosition(latch, trimIndex);
      const auto percentage = std::to_string(position * 100) + "%";
      ui.valueRow(v12::ListMetrics::y(1), false, "Position", percentage.c_str());
      ui.box(8, 105, 304, 99, v12::theme.panel(), v12::theme.outline(), 1, 4);
      if (isTwoPositionTrim(latch)) {
        const char* instruction = latch == TrimLatchMode::TwoPosition ? "TRIM - OFF / TRIM + ON" :
                                  "PRESS EITHER SIDE TO TOGGLE";
        ui.label(17, 114, 284, 18, instruction, v12::theme.muted(), FONT(XXS));
        dataCell(ui, 17, 148, 137, "OFF", "-100%", position < 0);
        dataCell(ui, 166, 148, 137, "ON", "+100%", position > 0);
        return;
      }
      ui.label(17, 114, 284, 18, "ONE POSITION PER PRESS", v12::theme.muted(), FONT(XXS));
      ui.positionTrack(35, 155, 250, 1, position);
      ui.label(19, 170, 61, 15, "-100%", position < 0 ? v12::theme.accent() : v12::theme.text());
      ui.label(129, 170, 62, 15, "0%", position == 0 ? v12::theme.accent() : v12::theme.text(),
               FONT(XS), LV_TEXT_ALIGN_CENTER);
      ui.label(241, 170, 60, 15, "+100%", position > 0 ? v12::theme.accent() : v12::theme.text(),
               FONT(XS), LV_TEXT_ALIGN_RIGHT);
      return;
    }
    ui.valueRow(v12::ListMetrics::y(1), selection == 1, "Value", value.c_str(), trimEditing);
    ui.box(8, 105, 304, 99, v12::theme.panel(), v12::theme.outline(), 1, 4);
    ui.label(17, 112, 276, 14, "TRIM SOURCE", v12::theme.muted(), FONT(XXS));
    const int origin = trim.mode >> 1;
    const bool linked = flightIndex && origin < MAX_FLIGHT_MODES && origin != flightIndex;
    const bool positionTrim = trim.mode == TRIM_MODE_3POS;
    const bool disabled = trim.mode == TRIM_MODE_NONE;
    const int effective = getTrimValue(flightIndex, trimIndex);
    const auto effectiveText = std::to_string(effective);
    if (linked) {
      char phase[12];
      snprintf(phase, sizeof(phase), "FM%d", origin);
      const auto base = std::to_string(getTrimValue(origin, trimIndex));
      dataCell(ui, 17, 132, 75, phase, base.c_str());
      if (trim.mode & 1) {
        ui.label(96, 143, 17, 15, "+", v12::theme.accent());
        dataCell(ui, 114, 132, 75, "LOCAL", value.c_str());
        flowArrow(ui, 194, 151, 22);
      } else {
        flowArrow(ui, 97, 151, 119);
      }
    } else {
      dataCell(ui, 17, 132, 172, disabled ? "DISABLED" : positionTrim ? "SWITCH TRIM" : "OWN VALUE",
               disabled || positionTrim ? "—" : value.c_str());
      flowArrow(ui, 194, 151, 22);
    }
    dataCell(ui, 220, 132, 83, "EFFECTIVE", disabled || positionTrim ? "—" :
                                                       effectiveText.c_str(), true);
    if (!disabled && !positionTrim) {
      const int limit = g_model.extendedTrims ? TRIM_EXTENDED_MAX : TRIM_MAX;
      ui.positionTrack(23, 188, 274, limit, effective);
    }
    ui.footer(trimEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
                 "ROTATE  SELECT", trimEditing ? "ENTER  SAVE" :
                 "ENTER  EDIT");
    return;
  }

  if (screen == Screen::FlightTrimModePicker) {
    ui.title("TRIM MODE", nullptr);
    if (!fusion) ui.label(15, 38, 287, 13, "MODE", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= int(trimModes.size())) break;
      std::string mode = trimModeText(trimModes[index]);
      ui.actionRow(ui.plainListY(i), selection == index, mode.c_str());
    }
    ui.footer("WHEEL  SELECT", "ENTER  SELECT");
    return;
  }

  if (screen == Screen::GVars && modelFMEnabled()) {
    const int active = getFlightMode();
    const int heading = ui.columnHeadingY();
    constexpr int first = 49, width = 29;
    ui.title("GLOBAL VARIABLES", nullptr);
    ui.label(16, heading, first - 16, 13, "VAR", v12::theme.muted(), FONT(XXS));
    for (int phase = 0; phase < MAX_FLIGHT_MODES; ++phase) {
      const auto text = "FM" + std::to_string(phase);
      ui.label(first + width * phase, heading, width, 13, text.c_str(),
               phase == active ? v12::theme.accent() : v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_CENTER);
    }
    for (int i = 0; i < visibleRows(screen) && scroll + i < MAX_GVARS; ++i) {
      const int index = scroll + i;
      const auto& variable = g_model.gvars[index];
      std::string name(variable.name, strnlen(variable.name, sizeof(variable.name)));
      if (name.empty()) name = "GV" + std::to_string(index + 1);
      if (variable.unit == 1) name += "%";
      const int y = ui.tableListY(i);
      const bool focused = index == selection;
      ui.row(y, focused);
      ui.label(16, y + 3, first - 16, 13, name.c_str(), focused ? v12::theme.accent() : v12::theme.text(),
               FONT(XXS), LV_TEXT_ALIGN_LEFT, true);
      for (int phase = 0; phase < MAX_FLIGHT_MODES; ++phase) {
        const auto value = gvarValueText(index, phase, false);
        const auto ink = phase == active ? v12::theme.accent() :
            gvarReferenceTarget(index, phase) >= 0 ? v12::theme.muted() : v12::theme.text();
        ui.label(first + width * phase, y + 3, width, 13, value.c_str(), ink, FONT(XXS), LV_TEXT_ALIGN_CENTER, true);
      }
    }
    ui.footer(actionMessage.empty() ? "HOLD ENTER  ACTIONS" : actionMessage.c_str(), "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::FlightGVars || screen == Screen::GVars) {
    const bool fromFlightMode = screen == Screen::FlightGVars;
    const int phase = fromFlightMode ? flightIndex : 0;
    char context[12];
    snprintf(context, sizeof(context), "FM%d", phase);
    ui.title("GLOBAL VARIABLES", context);
    ui.label(19, ui.columnHeadingY(), 105, 13, "VARIABLE", v12::theme.muted(), FONT(XXS));
    ui.label(129, ui.columnHeadingY(), 100, 13, fromFlightMode ? "SOURCE" : "PERMITTED RANGE",
             v12::theme.muted(), FONT(XXS));
    ui.label(240, ui.columnHeadingY(), 53, 13, "VALUE", v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= MAX_GVARS) break;
      const auto& variable = g_model.gvars[index];
      char name[LEN_GVAR_NAME + 1];
      memcpy(name, variable.name, LEN_GVAR_NAME);
      name[LEN_GVAR_NAME] = '\0';
      char label[32];
      snprintf(label, sizeof(label), "GV%02d  %s", index + 1, name);
      const int value = ::getGVarValue(index, phase);
      const auto display = formattedGVar(index, value);
      const int y = ui.tableListY(i);
      const bool focused = selection == index;
      ui.row(y, focused);
      ui.label(19, y + 2, 102, 15, label, focused ? v12::theme.accent() : v12::theme.text());
      if (fromFlightMode) {
        const int owner = getGVarFlightMode(phase, index);
        const auto source = owner == phase ? std::string("Own") : "FM" + std::to_string(owner);
        ui.label(129, y + 2, 100, 15, source.c_str(), v12::theme.muted(), FONT(XS));
      } else {
        ui.intervalTrack(132, y + 9, 96, MODEL_GVAR_MIN(index), MODEL_GVAR_MAX(index), value);
      }
      ui.label(232, y + 2, 61, 15, display.c_str(), v12::theme.text(), FONT(XS), LV_TEXT_ALIGN_RIGHT);
      ui.label(298, y + 2, 11, 15, ">", v12::theme.accent());
    }
    ui.footer(fromFlightMode ? "WHEEL  SELECT" :
                  actionMessage.empty() ? "HOLD ENTER  ACTIONS" : actionMessage.c_str(),
              "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::GVarActions) {
    char name[16];
    snprintf(name, sizeof(name), "GV%02d", gvarIndex + 1);
    ui.title("GLOBAL VARIABLE", name);
    for (int i = 0; i < int(std::size(gvarActions)); ++i)
      ui.actionRow(ui.plainListY(i), selection == i, gvarActions[i]);
    ui.footer("EXIT  VARIABLES", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::GVarDetails) {
    char title[32];
    snprintf(title, sizeof(title), "GLOBAL / GV%02d", gvarIndex + 1);
    ui.title(title, fusion ? nullptr : "PROPERTIES AND FLIGHT MODES");
    if (!fusion) ui.label(15, 38, 287, 13, "SETTING", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= 6 + MAX_FLIGHT_MODES) break;
      int y = ui.plainListY(i);
      if (index == 0) {
        char name[LEN_GVAR_NAME + 1];
        memcpy(name, g_model.gvars[gvarIndex].name, LEN_GVAR_NAME);
        name[LEN_GVAR_NAME] = '\0';
        ui.valueRow(y, selection == index, "Name", name[0] ? name : "--",
                    false, true);
      } else if (index <= 5) {
        const auto& field = v12::gvarField(index - 1);
        std::string value = v12::settingFieldText(field, gvarIndex);
        ui.valueRow(y, selection == index, field.label,
                    value.c_str(), gvarEditing);
      } else {
        int phase = index - 6;
        std::string name = "FM" + std::to_string(phase);
        std::string value = gvarValueText(gvarIndex, phase);
        ui.valueRow(y, selection == index, name.c_str(),
                    value.c_str(), false, true);
      }
    }
    ui.footer(gvarEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
                 "WHEEL  SELECT", gvarEditing ? "ENTER  SAVE" :
                 "ENTER  EDIT");
    return;
  }

  if (screen == Screen::GVarPhaseValue) {
    char title[32];
    snprintf(title, sizeof(title), "GV%02d / FM%d", gvarIndex + 1,
             gvarPhaseIndex);
    ui.title(title, "VALUE OR FLIGHT MODE LINK");
    bool reference = gvarReferenceTarget(gvarIndex, gvarPhaseIndex) >= 0;
    std::string value = gvarValueText(gvarIndex, gvarPhaseIndex);
    ui.valueRow(v12::ListMetrics::y(0), selection == 0, "Mode",
                reference ? "Reference" : "Own", false,
                gvarPhaseIndex > 0);
    ui.valueRow(v12::ListMetrics::y(1), selection == 1,
                reference ? "Reference" : "Value", value.c_str(),
                gvarValueEditing, reference);
    ui.box(8, 105, 304, 99, v12::theme.panel(), v12::theme.outline(), 1, 4);
    ui.label(17, 111, 276, 14, "VALUE USED IN THIS MODE", v12::theme.muted(), FONT(XXS));
    const int owner = getGVarFlightMode(gvarPhaseIndex, gvarIndex);
    const int effective = ::getGVarValue(gvarIndex, gvarPhaseIndex);
    const auto actual = formattedGVar(gvarIndex, effective);
    if (reference) {
      char from[20], to[14];
      snprintf(from, sizeof(from), "FM%d SOURCE", owner);
      snprintf(to, sizeof(to), "FM%d", gvarPhaseIndex);
      dataCell(ui, 17, 130, 102, from, actual.c_str());
      flowArrow(ui, 128, 149, 54);
      dataCell(ui, 191, 130, 112, to, actual.c_str(), true);
    } else {
      dataCell(ui, 17, 130, 286, "OWN VALUE", actual.c_str(), true);
    }
    const int minimum = MODEL_GVAR_MIN(gvarIndex), maximum = MODEL_GVAR_MAX(gvarIndex);
    ui.intervalTrack(19, 183, 282, minimum, maximum, effective);
    const auto low = formattedGVar(gvarIndex, minimum);
    const auto high = formattedGVar(gvarIndex, maximum);
    ui.label(18, 189, 113, 13, low.c_str(), v12::theme.muted(), FONT(XXS));
    ui.label(188, 189, 112, 13, high.c_str(), v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    ui.footer(gvarValueEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
                 "ROTATE  SELECT", gvarValueEditing ? "ENTER  SAVE" :
                 "ENTER  EDIT");
    return;
  }

  if (screen == Screen::GVarReferencePicker) {
    ui.title("GV REFERENCE", "CHOOSE ANOTHER FLIGHT MODE");
    ui.label(15, 38, 287, 13, "PHASE", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= MAX_FLIGHT_MODES - 1) break;
      int phase = index >= gvarPhaseIndex ? index + 1 : index;
      char name[20];
      snprintf(name, sizeof(name), "FM%d", phase);
      ui.actionRow(v12::ListMetrics::y(i), selection == index, name);
    }
    ui.footer("WHEEL  SELECT", "ENTER  SELECT");
    return;
  }

  if (screen == Screen::Curves) {
    ui.title("CURVES", nullptr);
    ui.label(15, ui.columnHeadingY(), 113, 13, "CURVE", v12::theme.muted(), FONT(XXS));
    ui.label(143, ui.columnHeadingY(), 65, 13, "SHAPE", v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_CENTER);
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= MAX_CURVES) break;
      const auto& curve = g_model.curves[index];
      char name[LEN_CURVE_NAME + 1];
      memcpy(name, curve.name, LEN_CURVE_NAME);
      name[LEN_CURVE_NAME] = '\0';
      char label[32];
      snprintf(label, sizeof(label), "CV%02d  %s", index + 1, name);
      char detail[24];
      snprintf(detail, sizeof(detail), "%s / %d pt",
               curve.type == CURVE_TYPE_CUSTOM ? "Custom" : "Even",
               5 + curve.points);
      const int y = ui.tableListY(i);
      const bool used = isCurveUsed(index);
      ui.valueRow(y, selection == index, label, used ? detail : "EMPTY", false, true);
      if (used) {
        ui.box(143, y + 2, 65, 15, v12::theme.surface(), v12::theme.outline(), 1, 2);
        ui.line(145, y + 9, 205, y + 9, v12::theme.outline());
        drawCurveLine(ui, 146, y + 4, 58, 10, index);
      }
    }
    ui.footer("HOLD ENTER  ACTIONS", "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::CurveFormula) {
    drawCurveFormula(ui);
    return;
  }

  if (screen == Screen::CurveDetails || screen == Screen::CurvePointEdit) {
    const bool pointEditor = screen == Screen::CurvePointEdit;
    const auto& curve = g_model.curves[curveIndex];
    const int count = curvePointCount();
    const int8_t* points = curveAddress(curveIndex);
    char name[LEN_CURVE_NAME + 1] = {};
    memcpy(name, curve.name, LEN_CURVE_NAME);
    char title[32];
    snprintf(title, sizeof(title), "CV%02d%s%s", curveIndex + 1, name[0] ? " / " : "", name);
    ui.title(title, nullptr);
    CurvePlot::drawGrid(ui);
    drawCurveLine(ui, CurvePlot::x, CurvePlot::y, CurvePlot::size, CurvePlot::size, curveIndex);
    for (int i = 0; i < count; ++i)
      CurvePlot::dot(ui, curvePointX(i), points[i], pointEditor && i == curvePointIndex);
    if (pointEditor) {
      char counter[28], input[16], output[16];
      snprintf(counter, sizeof(counter), "<  POINT %d / %d  >", curvePointIndex + 1, count);
      snprintf(input, sizeof(input), "%+d%%", curvePointX(curvePointIndex));
      snprintf(output, sizeof(output), "%+d%%", points[curvePointIndex]);
      ui.label(173, 46, 139, 16, counter, v12::theme.accent(), FONT(XS), LV_TEXT_ALIGN_CENTER);
      ui.inspectorRow(80, selection == 0, "X / Input", input, curvePointEditing && selection == 0);
      ui.inspectorRow(111, selection == 1, "Y / Output", output, curvePointEditing && selection == 1);
      if (!curvePointXEditable())
        ui.label(179, 147, 131, 15, "Fixed X position", v12::theme.muted(), FONT(XXS));
      ui.label(179, 177, 131, 15, curvePointEditing ? "Exit  Undo change" : "L/R  Next point",
               v12::theme.muted(), FONT(XXS));
      ui.label(179, 192, 131, 15, curvePointEditing ? "Enter  Save" : "Enter  Edit value",
               v12::theme.muted(), FONT(XXS));
    } else {
      char samples[16];
      snprintf(samples, sizeof(samples), "%d", curveEditing ? curveDraftCount : count);
      const char* labels[] = {"Formula", "Edit points", "Point count", "X spacing",
                              "Interpolation", "Name", "Actions"};
      const char* values[] = {"", "", samples, curve.type == CURVE_TYPE_CUSTOM ? "Custom" : "Even",
                              curve.smooth ? "Smooth" : "Linear", name[0] ? name : "-", ""};
      static_assert(std::size(labels) == int(CurveRow::Count));
      for (int i = 0; i < int(CurveRow::Count); ++i) {
        const bool opens = i == int(CurveRow::Formula) || i == int(CurveRow::Points) ||
                           i == int(CurveRow::Name) || i == int(CurveRow::Actions);
        ui.inspectorRow(46 + i * 22, i == selection, labels[i], values[i],
                        curveEditing && i == selection, opens);
      }
    }
    return;
  }

  if (screen == Screen::CurveActions) {
    ui.title("CURVE ACTIONS", "ACTIVE CURVE");
    if (!fusion) ui.label(15, 38, 287, 13, "ACTION", v12::theme.accent(), FONT(XXS));
    ui.actionRow(ui.plainListY(0), selection == 0, "Mirror vertically");
    ui.actionRow(ui.plainListY(1), selection == 1, "Apply preset");
    ui.actionRow(ui.plainListY(2), selection == 2, "Clear curve");
    ui.footer("EXIT  CURVES", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::CurvePresetPicker) {
    ui.title("CURVE PRESET", "SELECT SLOPE");
    ui.label(15, 38, 287, 13, "ANGLE", v12::theme.accent(), FONT(XXS));
    for (int index = 0; index < 7; ++index) {
      char angle[20];
      snprintf(angle, sizeof(angle), "%+d degrees", -45 + index * 15);
      ui.splitRow(v12::ListMetrics::y(index), selection == index, angle, "");
    }
    ui.label(204, 38, 104, 13, "PRESET POINTS", v12::theme.muted(), FONT(XXS));
    drawCurvePresetGraph(ui, 203, 52, 107, 108);
    ui.footer("ROTATE  SELECT", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::LogicalSwitches) {
    ui.title("LOGICAL SWITCHES", nullptr);
    static constexpr TableColumn columns[] = {{15, 29, "ID"}, {46, 135, "CONDITION"},
                                              {183, 41, "AND"}, {227, 61, "DLY / DUR"},
                                              {290, 22, "OUT"}};
    tableHeading(ui, columns, ui.columnHeadingY());
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= MAX_LOGICAL_SWITCHES) break;
      auto* logic = lswAddress(index);
      char label[24];
      snprintf(label, sizeof(label), "L%02d", index + 1);
      const bool configured = logic->func != LS_FUNC_NONE;
      const bool active = configured && getSwitch(SWSRC_FIRST_LOGICAL_SWITCH + index);
      const auto expression = configured ? v12::logicalExpression(index) : std::string{};
      const auto timing = configured ? v12::logicalTiming(index) : std::string{};
      const char* gate = configured && logic->andsw ? getSwitchPositionName(logic->andsw) : "";
      const auto stickyPrefixLength = lswFamily(logic->func) == LS_FAMILY_STICKY && getLSStickyState(index) ?
                                      expression.find(' ') : std::string::npos;
      const bool latched = stickyPrefixLength != std::string::npos;
      const char* values[] = {label, latched ? "" : expression.c_str(), gate, timing.c_str(), ""};
      const int y = ui.tableListY(i);
      tableLine(ui, columns, values, y, selection == index, active ? 0 : -1);
      if (latched) {
        const auto& condition = columns[1];
        const auto prefix = expression.substr(0, stickyPrefixLength);
        const int prefixWidth = getTextWidth(prefix.c_str(), 0, FONT(BOLD)) + 1;
        const int offset = prefixWidth + 4;
        ui.label(condition.x, y + 2, prefixWidth, 16, prefix.c_str(), v12::theme.text(), FONT(BOLD));
        ui.label(condition.x + offset, y + 3, condition.width - offset, 14,
                 expression.c_str() + stickyPrefixLength + 1, v12::theme.text(), FONT(XXS));
      }
      if (configured) ui.statusDot(296, y + 6, active);
    }
    ui.footer(actionMessage.empty() ? "HOLD ENTER  ACTIONS" :
              actionMessage.c_str(), "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::LogicalDetails) {
    char title[32];
    snprintf(title, sizeof(title), "LOGICAL / L%02d", logicalIndex + 1);
    ui.title(title, nullptr);
    logicalPreview(ui, logicalIndex);
    for (int i = 0; i < v12::PreviewMetrics::visible; ++i) {
      int index = scroll + i;
      if (index >= v12::logicalFieldCount(logicalIndex)) break;
      auto field = v12::logicalField(logicalIndex, index);
      auto value = v12::logicalFieldText(logicalIndex, field);
      ui.valueRow(v12::PreviewMetrics::y(i), selection == index, field.label,
                  value.c_str(), logicalEditing && selection == index,
                  field.kind != v12::LogicalValueKind::Number);
    }
    ui.footer(logicalEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
              "WHEEL  SELECT", logicalEditing ? "ENTER  SAVE" :
              "ENTER  EDIT");
    return;
  }

  if (screen == Screen::LogicalChoicePicker) {
    auto field = v12::logicalField(logicalIndex, logicalPickerRow);
    ui.title("SELECT VALUE", field.label);
    ui.label(15, 38, 287, 13, "OPTION", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= static_cast<int>(logicalChoices.size())) break;
      int value = logicalChoices[index];
      const char* name = field.kind == v12::LogicalValueKind::Function ?
          v12::logicalFunctionName(value) :
          field.kind == v12::LogicalValueKind::Source ?
          getSourceString(value) : getSwitchPositionName(value);
      ui.actionRow(v12::ListMetrics::y(i), selection == index, name);
    }
    ui.footer("WHEEL  SELECT", "ENTER  SELECT");
    return;
  }

  if (screen == Screen::LogicalActions) {
    ui.title("LOGICAL ACTIONS", "ACTIVE SWITCH");
    if (!fusion) ui.label(15, 38, 287, 13, "ACTION", v12::theme.accent(), FONT(XXS));
    ui.actionRow(ui.plainListY(0), selection == 0, "Copy switch");
    ui.actionRow(ui.plainListY(1), selection == 1, "Paste switch");
    ui.actionRow(ui.plainListY(2), selection == 2, "Clear switch");
    ui.footer("EXIT  SWITCHES", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::SwitchWarnings) {
    ui.title("SWITCH WARNINGS", "PREFLIGHT / ROTARY");
    ui.label(19, ui.columnHeadingY(), 88, 13, "SWITCH", v12::theme.muted(), FONT(XXS));
    ui.statusDot(111, ui.columnHeadingY() + 3, true);
    ui.label(122, ui.columnHeadingY(), 70, 13, "LIVE", v12::theme.muted(), FONT(XXS));
    ui.box(196, ui.columnHeadingY() + 3, 8, 8, v12::theme.surface(), v12::theme.warm(), 1, 1);
    ui.label(209, ui.columnHeadingY(), 93, 13, "TARGET", v12::theme.muted(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int row = scroll + i;
      if (row >= static_cast<int>(preflightSwitches.size())) break;
      int index = preflightSwitches[row];
      const int y = ui.tableListY(i);
      ui.valueRow(y, selection == row,
                  switchGetDefaultName(index),
                  v12::warningSwitchText(index).c_str());
      ui.switchTrack(110, y + 9, 91, g_model.getSwitchType(index) == SWITCH_3POS,
                     v12::liveSwitchPosition(index), g_model.getSwitchWarning(index));
    }
    ui.footer(actionMessage.empty() ? "HOLD ENTER  CAPTURE ALL" :
              actionMessage.c_str(), "ENTER  SELECT", listRange());
    return;
  }

  if (screen == Screen::PotWarnings) {
    ui.title("POT WARNINGS", "PREFLIGHT / ROTARY");
    ui.label(19, ui.columnHeadingY(), 88, 13, "CONTROL", v12::theme.muted(), FONT(XXS));
    ui.statusDot(106, ui.columnHeadingY() + 3, true);
    ui.label(117, ui.columnHeadingY(), 70, 13, "LIVE", v12::theme.muted(), FONT(XXS));
    ui.box(191, ui.columnHeadingY() + 3, 8, 8, v12::theme.surface(), v12::theme.warm(), 1, 1);
    ui.label(204, ui.columnHeadingY(), 93, 13, "TARGET", v12::theme.muted(), FONT(XXS));
    const char* modes[] = {"Off", "Manual", "Auto"};
    for (int i = 0; i < visibleRows(screen); ++i) {
      int row = scroll + i;
      if (row >= static_cast<int>(preflightPots.size()) + 1) break;
      if (row == 0)
        ui.valueRow(ui.tableListY(i), selection == row, "Mode",
                    modes[std::clamp<int>(g_model.potsWarnMode, 0, 2)]);
      else {
        int index = preflightPots[row - 1];
        const int y = ui.tableListY(i);
        ui.valueRow(y, selection == row, getPotLabel(index),
                    v12::warningPotText(index).c_str());
        const int current = GET_LOWRES_POT_POSITION(index);
        const bool enabled = g_model.potsWarnMode && IS_POT_SLIDER_AVAILABLE(index) &&
                             (g_model.potsWarnEnabled & (1 << index));
        const int target = g_model.potsWarnPosition[index];
        ui.positionTrack(110, y + 9, 96, RESX >> 4, current,
                         enabled ? std::optional<int>(target) : std::nullopt,
                         enabled && std::abs(target - current) > 1);
      }
    }
    ui.footer("WHEEL  SELECT", "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::SpecialFunctions) {
    ui.title(globalFunctions ? "GLOBAL FUNCTIONS" : "SPECIAL FUNCTIONS", nullptr);
    static constexpr TableColumn columns[] = {{15, 31, "ID"}, {47, 42, "SWITCH"},
                                              {91, 91, "FUNCTION"}, {184, 90, "PARAMETERS"},
                                              {279, 33, "STATE"}};
    tableHeading(ui, columns, ui.columnHeadingY());
    auto& context = globalFunctions ? globalFunctionsContext : modelFunctionsContext;
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= MAX_SPECIAL_FUNCTIONS) break;
      const auto* cfn = globalFunctions ? &g_eeGeneral.customFn[index] : &g_model.customFn[index];
      char label[24];
      snprintf(label, sizeof(label), "%s%02d", globalFunctions ? "GF" : "SF", index + 1);
      const bool configured = !cfn->isEmpty();
      const auto function = CFN_FUNC(cfn);
      const auto parameters = configured ? v12::specialParameters({index, globalFunctions}) : std::string{};
      const char* values[] = {label, configured ? getSwitchPositionName(CFN_SWITCH(cfn)) : "",
                              !configured ? "" : function == FUNC_SET_TIMER ? "Set timer" : funcGetLabel(function),
                              parameters.c_str(), ""};
      const int y = ui.tableListY(i);
      const bool enabled = configured && CFN_ACTIVE(cfn);
      const bool active = enabled && context.isFunctionSwitchActive(index);
      tableLine(ui, columns, values, y, selection == index, active ? 1 : -1);
      if (configured) {
        ui.label(columns[4].x, y + 3, columns[4].width, 14,
                 active ? "ON" : enabled ? "WAIT" : "OFF",
                 active ? v12::theme.accent() : v12::theme.muted(), FONT(XXS));
      }
    }
    ui.footer(actionMessage.empty() ? "HOLD ENTER  ACTIONS" :
              actionMessage.c_str(), "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::SpecialDetails) {
    char title[32];
    snprintf(title, sizeof(title), "%s / %02d", globalFunctions ? "GLOBAL" : "SPECIAL", specialIndex + 1);
    ui.title(title, fusion ? nullptr : "SWITCH / FUNCTION / PARAMETERS");
    if (!fusion) ui.label(15, 38, 287, 13, "SETTING", v12::theme.accent(), FONT(XXS));
    auto fields = v12::specialFields({specialIndex, globalFunctions});
    for (int i = 0; i < visibleRows(screen); ++i) {
      int row = scroll + i;
      if (row >= static_cast<int>(fields.size())) break;
      const auto& field = fields[row];
      auto value = v12::specialFieldText({specialIndex, globalFunctions}, field);
      ui.valueRow(ui.plainListY(i), selection == row, field.label,
                  value.c_str(), specialEditing && selection == row,
                  field.kind != v12::SpecialKind::Number);
    }
    ui.footer(actionMessage.empty() ?
              (specialEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
                                "WHEEL  SELECT") :
              actionMessage.c_str(), specialEditing ? "ENTER  SAVE" :
              "ENTER  EDIT");
    return;
  }

  if (screen == Screen::SpecialPicker) {
    auto field = v12::specialFields({specialIndex, globalFunctions})[specialPickerRow];
    ui.title("SELECT VALUE", field.label);
    if (!fusion) ui.label(15, 38, 287, 13, "OPTION", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int row = scroll + i;
      if (row >= static_cast<int>(specialChoices.size())) break;
      auto value = v12::specialValueText({specialIndex, globalFunctions}, field,
                                         specialChoices[row]);
      ui.actionRow(ui.plainListY(i), selection == row, value.c_str());
    }
    ui.footer("WHEEL  SELECT", "ENTER  SELECT");
    return;
  }

  if (screen == Screen::SpecialActions) {
    ui.title("FUNCTION ACTIONS", "ACTIVE SLOT");
    if (!fusion) ui.label(15, 38, 287, 13, "ACTION", v12::theme.accent(), FONT(XXS));
    ui.actionRow(ui.plainListY(0), selection == 0, "Copy function");
    ui.actionRow(ui.plainListY(1), selection == 1, "Paste function");
    ui.actionRow(ui.plainListY(2), selection == 2, "Clear function");
    ui.actionRow(ui.plainListY(3), selection == 3, "Insert function");
    ui.actionRow(ui.plainListY(4), selection == 4, "Delete and shift");
    ui.footer("EXIT  FUNCTIONS", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::TelemetryLive) {
    ui.title("TELEMETRY", TELEMETRY_STREAMING() ? "LIVE" : "NO LINK");
    ui.label(16, ui.columnHeadingY(), 181, 13, "SENSOR / VALUE", v12::theme.muted(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int row = scroll + i;
      if (row > static_cast<int>(telemetrySlots.size())) break;
      if (!row) {
        ui.editorRow(ui.tableListY(i), selection == row, "Sensor setup", "", false, true);
      } else {
        const int sensor = telemetrySlots[row - 1];
        const auto label = v12::sensorName(sensor);
        const auto value = v12::sensorLiveText(sensor);
        auto& item = telemetryItems[sensor];
        const int y = ui.tableListY(i);
        const auto ink = selection == row ? v12::theme.accent() : v12::theme.text();
        ui.row(y, selection == row, 8, 188);
        ui.statusDot(18, y + 6, item.isAvailable() && !item.isOld(), item.isOld());
        ui.label(32, y + 2, 55, 15, label.c_str(), ink, FONT(XS));
        ui.label(87, y + 3, 100, 14, value.c_str(), ink, FONT(XXS), LV_TEXT_ALIGN_RIGHT);
      }
    }
    if (selection > 0 && selection <= static_cast<int>(telemetrySlots.size()))
      sensorPreview(ui, telemetrySlots[selection - 1]);
    else
      receiverPreview(ui);
    ui.footer("EXIT  COCKPIT", selection == 0 ? "ENTER  SETUP" : "WHEEL  SCROLL", listRange());
    return;
  }

  if (screen == Screen::TelemetrySensors) {
    if (ui.layout() == v12::Design::Fusion)
      ui.title("SENSORS", nullptr);
    else
      ui.title("TELEMETRY SENSORS", "DISCOVER / EDIT / MANAGE");
    ui.label(19, ui.columnHeadingY(), 111, 13, "SENSOR", v12::theme.muted(), FONT(XXS));
    ui.label(197, ui.columnHeadingY(), 105, 13, "RECEPTION / TYPE", v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    for (int i = 0; i < visibleRows(screen); ++i) {
      int row = scroll + i;
      if (row >= listItemCount()) break;
      int y = ui.tableListY(i);
      if (row == 0) {
        ui.valueRow(y, selection == row, "Discover sensors",
                    allowNewSensors ? "ON" : "OFF", false, true);
        ui.statusDot(260, y + 6, allowNewSensors);
      } else if (row == 1) {
        ui.actionRow(y, selection == row, "+ New sensor",
                     availableTelemetryIndex() < 0 ? "FULL" : "CREATE");
      } else if (row == int(telemetrySlots.size()) + 2) {
        ui.actionRow(y, selection == row, "Delete all sensors", nullptr, !telemetrySlots.empty());
      } else {
        int index = telemetrySlots[row - 2];
        const auto* item = &g_model.telemetrySensors[index];
        char label[32];
        snprintf(label, sizeof(label), "S%02d  %s", index + 1,
                 v12::sensorName(index).c_str());
        ui.valueRow(y, selection == row, label,
                    item->type == TELEM_TYPE_CALCULATED ? "CALC" : "CUSTOM",
                    false, true);
        auto& reception = telemetryItems[index];
        const bool available = reception.isAvailable();
        const bool stale = reception.isOld();
        ui.statusDot(170, y + 6, available && !stale, stale);
        ui.label(182, y + 3, 62, 14, stale ? "STALE" : available ? "LIVE" : "NO DATA",
                 v12::theme.muted(), FONT(XXS));
      }
    }
    ui.footer(actionMessage.empty() ? "HOLD ENTER  ACTIONS" :
              actionMessage.c_str(), "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::SensorDetails) {
    char title[32];
    snprintf(title, sizeof(title), "SENSOR / S%02d", sensorIndex + 1);
    ui.title(title, nullptr);
    auto fields = v12::sensorFields(sensorIndex);
    sensorPreview(ui, sensorIndex, &fields);
    for (int i = 0; i < visibleRows(screen); ++i) {
      int row = scroll + i;
      if (row >= static_cast<int>(fields.size()) + 1) break;
      int y = ui.plainListY(i);
      if (row == 0) {
        auto name = v12::sensorName(sensorIndex);
        ui.editorRow(y, selection == row, "Name", name.c_str(), false, true);
      } else {
        auto field = fields[row - 1];
        auto value = v12::sensorValueText(sensorIndex, field,
                                          v12::sensorRead(sensorIndex, field.key));
        ui.editorRow(y, selection == row, field.label, value.c_str(),
                     sensorEditing && selection == row,
                     field.kind != v12::SensorKind::Number);
      }
    }
    ui.footer(actionMessage.empty() ?
              (sensorEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
                               "WHEEL  SELECT") :
              actionMessage.c_str(), sensorEditing ? "ENTER  SAVE" :
              "ENTER  EDIT");
    return;
  }

  if (screen == Screen::SensorPicker) {
    auto field = v12::sensorFields(sensorIndex)[sensorPickerRow - 1];
    ui.title("SELECT VALUE", field.label);
    ui.label(15, 38, 287, 13, "OPTION", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int row = scroll + i;
      if (row >= static_cast<int>(sensorChoices.size())) break;
      auto value = v12::sensorValueText(sensorIndex, field,
                                        sensorChoices[row]);
      ui.actionRow(v12::ListMetrics::y(i), selection == row, value.c_str());
    }
    ui.footer("WHEEL  SELECT", "ENTER  SELECT");
    return;
  }

  if (screen == Screen::SensorActions) {
    ui.title("SENSOR ACTIONS", "ACTIVE SENSOR");
    if (!fusion) ui.label(15, 38, 287, 13, "ACTION", v12::theme.accent(), FONT(XXS));
    ui.actionRow(ui.plainListY(0), selection == 0, "Copy sensor");
    ui.actionRow(ui.plainListY(1), selection == 1, "Delete sensor");
    ui.footer("EXIT  SENSORS", "ENTER  APPLY");
    return;
  }

#if defined(AFHDS3)
  if (screen == Screen::Afhds) {
    drawAfhds(ctx);
    return;
  }
#endif
  if (screen == Screen::RfModule) {
    char range[29] = {};
    if (moduleState[rfModule].mode == MODULE_MODE_RANGECHECK)
      snprintf(range, sizeof(range), "RANGE CHECK / RSSI %u", unsigned(TELEMETRY_RSSI()));
    ui.title(rfModule == INTERNAL_MODULE ? "INTERNAL RF" : "EXTERNAL RF",
             range[0] ? range : fusion ? nullptr : "MODULE / CHANNELS / FAILSAFE");
    if (!fusion) ui.label(15, 38, 287, 13, "SETTING", v12::theme.accent(), FONT(XXS));
    auto fields = v12::rfFields(rfModule);
    for (int i = 0; i < visibleRows(screen); ++i) {
      int row = scroll + i;
      if (row >= static_cast<int>(fields.size())) break;
      const auto& field = fields[row];
      auto value = v12::rfText(rfModule, field);
      ui.valueRow(ui.plainListY(i), selection == row, field.label, value.c_str(),
                  rfEditing && selection == row,
                  field.kind != v12::RfKind::Number && field.kind != v12::RfKind::ReadOnly);
    }
    ui.footer(actionMessage.empty() ? (rfEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
                                       "WHEEL  SELECT") : actionMessage.c_str(),
              rfEditing ? "ENTER  SAVE" : "ENTER  EDIT");
    return;
  }

  if (screen == Screen::RfFailsafe) {
    ui.title("CUSTOM FAILSAFE", rfModule == INTERNAL_MODULE ? "Internal RF" : "External RF");
    const int heading = ui.columnHeadingY();
    ui.label(17, heading, 59, 13, "CHANNEL", v12::theme.muted(), FONT(XXS));
    ui.label(84, heading, 153, 13, "LIVE OUTPUT / TARGET", v12::theme.muted(), FONT(XXS));
    ui.label(242, heading, 59, 13, "FAILSAFE", v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    const int first = v12::failsafeFirstChannel(rfModule);
    const int count = listItemCount();
    const int limit = g_model.extendedLimits ? LIMIT_EXT_PERCENT : LIMIT_STD_PERCENT;
    for (int i = 0; i < visibleRows(screen) && scroll + i < count; ++i) {
      const int row = scroll + i;
      const int y = ui.tableListY(i);
      if (row == 0) {
        ui.actionRow(y, selection == row, "Capture all outputs");
        continue;
      }
      const int channel = first + row - 1;
      char name[16];
      snprintf(name, sizeof(name), "CH%02d", channel + 1);
      const auto target = v12::failsafeChannelText(channel);
      ui.row(y, selection == row);
      ui.label(17, y + 2, 60, 15, name, selection == row ? v12::theme.accent() : v12::theme.text());
      ui.signalTrack(85, y + 7, 147, calcRESXto100(channelOutputs[channel]),
                     limit, failsafeTargetPercent(channel));
      ui.label(242, y + 2, 59, 15, target.c_str(), v12::theme.text(), FONT(XS), LV_TEXT_ALIGN_RIGHT);
    }
    ui.footer(actionMessage.empty() ? "WHEEL  SELECT" : actionMessage.c_str(), "ENTER  OPTIONS");
    return;
  }

  if (screen == Screen::RfFailsafeValue) {
    char title[32];
    snprintf(title, sizeof(title), "FAILSAFE / CH%02d", rfChannel + 1);
    ui.title(title, "MODE / VALUE / LIVE OUTPUT");
    ui.label(15, 38, 287, 13, "ACTION", v12::theme.accent(), FONT(XXS));
    const auto value = v12::failsafeChannelText(rfChannel);
    const auto target = failsafeTargetPercent(rfChannel);
    const int live = calcRESXto100(channelOutputs[rfChannel]);
    const auto liveText = v12::channelValueText(rfChannel, channelOutputs[rfChannel]);
    const int limit = g_model.extendedLimits ? LIMIT_EXT_PERCENT : LIMIT_STD_PERCENT;
    ui.splitRow(v12::ListMetrics::y(0), selection == 0, "Mode",
                target ? "CUSTOM" : value.c_str(), false, false);
    ui.splitRow(v12::ListMetrics::y(1), selection == 1, "Custom value",
                target ? value.c_str() : "—", rfChannelEditing, false);
    ui.splitRow(v12::ListMetrics::y(2), selection == 2, "Capture output",
                liveText.c_str(), false, false);
    ui.previewSidebar();
    ui.label(209, 58, 97, 14, "LIVE VS FAILSAFE", v12::theme.muted(), FONT(XXS));
    ui.signalTrack(213, 87, 87, live, limit, target);
    const auto minimum = v12::channelValueText(rfChannel, calc1000toRESX(-10 * limit));
    const auto maximum = v12::channelValueText(rfChannel, calc1000toRESX(10 * limit));
    ui.label(209, 94, 47, 13, minimum.c_str(), v12::theme.muted(), FONT(XXS));
    ui.label(259, 94, 47, 13, maximum.c_str(), v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    ui.label(209, 112, 52, 14, "LIVE", v12::theme.accent(), FONT(XXS));
    ui.label(249, 112, 57, 14, liveText.c_str(),
             v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    ui.label(209, 132, 52, 14, "TARGET", v12::theme.muted(), FONT(XXS));
    ui.label(247, 132, 59, 14, value.c_str(), v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    ui.footer(rfChannelEditing ? "ROTATE  CHANGE / EXIT  UNDO" :
                 "ROTATE  SELECT", rfChannelEditing ? "ENTER  SAVE" :
                 "ENTER  APPLY");
    return;
  }

  if (screen == Screen::TrimSettings) {
    ui.title("TRIM SETTINGS", "ACTIVE MODEL / ROTARY CONTROL");
    const char* names[] = {"Trim step", "Extended trims", "Display trims"};
    const char* values[] = {
        trimChoiceText(0, g_model.trimInc),
        g_model.extendedTrims ? "ON" : "OFF",
        trimChoiceText(2, g_model.displayTrims)};
    const auto inputs = v12::modelCenterBeeps();
    const int resetRow = 3 + inputs.size();
    for (int i = 0; i < visibleRows(screen) && scroll + i <= resetRow; ++i) {
      const int row = scroll + i;
      if (row < 3) {
        ui.valueRow(ui.plainListY(i), selection == row, names[row], values[row]);
      } else if (row == resetRow) {
        ui.actionRow(ui.plainListY(i), selection == row, "Reset all trims");
      } else {
        const int input = inputs[row - 3];
        const auto label = std::string("Center beep / ") + getAnalogShortLabel(input);
        ui.checkRow(ui.plainListY(i), selection == row, label.c_str(),
                    bfSingleBitGet<BeepANACenter>(g_model.beepANACenter, input));
      }
    }
    ui.footer(actionMessage.empty() ? "ROTATE  SELECT" : actionMessage.c_str(), "ENTER  EDIT");
    return;
  }

  if (screen == Screen::TimerList) {
    ui.title("MODEL TIMERS", nullptr);
    for (int i = 0; i < MAX_TIMERS; ++i) {
      const auto& timer = g_model.timers[i];
      char name[LEN_TIMER_NAME + 1] = {};
      memcpy(name, timer.name, LEN_TIMER_NAME);
      char label[32];
      snprintf(label, sizeof(label), "T%d  %s", i + 1, name[0] ? name : "Unnamed");
      char start[24], live[LEN_TIMER_STRING + 1];
      snprintf(start, sizeof(start), "START %u:%02u:%02u", timer.start / 3600,
               (timer.start / 60) % 60, timer.start % 60);
      getTimerString(live, displayedTimerValue(i));
      const int y = 41 + i * 58;
      const bool focused = selection == i;
      const auto ink = focused ? v12::theme.accent() : v12::theme.outline();
      ui.box(8, y, 304, 50, focused ? v12::theme.header() : v12::theme.surface(), ink, 1, 4);
      ui.menuIcon(18, y + 10, v12::DesignIcon::Clock,
                  focused ? v12::theme.accent() : v12::theme.muted());
      ui.label(41, y + 6, 125, 16, label, v12::theme.text());
      ui.label(41, y + 26, 125, 14, timerModeName(timer.mode),
               v12::theme.muted(), FONT(XXS));
      const bool expired = timer.mode && timer.start && timersStates[i].val <= 0;
      ui.label(164, y + 5, 135, 23, timer.mode ? live : "—",
               expired ? v12::theme.warm() : v12::theme.text(),
               FONT(STD), LV_TEXT_ALIGN_RIGHT);
      ui.label(164, y + 26, 135, 14, timer.start ? start : timer.mode ? "COUNT UP" : "",
               v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
      timerProgress(ui, 166, y + 43, 132, i);
    }
    ui.footer("EXIT  MODEL SETUP", "ENTER  SETTINGS");
    return;
  }

  if (screen == Screen::TimerDetail) {
    const auto& timer = g_model.timers[timerIndex];
    char heading[20];
    snprintf(heading, sizeof(heading), "TIMER %d", timerIndex + 1);
    ui.title(heading, nullptr);
    timerPreview(ui, timerIndex);
    static const char* names[] = {"Name", "Mode", "Switch", "Start",
                                  "Direction", "Minute beep", "Countdown",
                                  "Countdown from", "Persistent"};
    char timerName[LEN_TIMER_NAME + 1] = {};
    memcpy(timerName, timer.name, LEN_TIMER_NAME);
    char startValue[22];
    snprintf(startValue, sizeof(startValue), "%u:%02u:%02u",
             timer.start / 3600, (timer.start / 60) % 60, timer.start % 60);
    int countdown = timer.countdownBeep +
                    (timer.extraHaptic ? COUNTDOWN_NON_HAPTIC_LAST + 1 : 0);
    const char* values[] = {
      timerName[0] ? timerName : "UNNAMED",
      timerChoiceText(1, timer.mode),
      getSwitchPositionName(timer.swtch), startValue,
      timer.showElapsed ? "Elapsed" : "Remaining",
      timer.minuteBeep ? "On" : "Off",
      timerChoiceText(6, countdown), timerChoiceText(7, timer.countdownStart),
      timerChoiceText(8, timer.persistent)};
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= 9) break;
      int y = ui.plainListY(i);
      ui.editorRow(y, selection == index, names[index], values[index],
                   editingTimerField && selection == index,
                   index == 0 || index == 2 || index == 3);
    }
    ui.footer(editingTimerField ? "ROTATE  CHANGE" : "WHEEL  SELECT",
           editingTimerField ? "ENTER  DONE" : "ENTER  EDIT", listRange());
    return;
  }

  if (screen == Screen::TimerTimeEdit) {
    ui.title("TIMER START", "HOURS / MINUTES / SECONDS");
    const char* names[] = {"HOURS", "MINUTES", "SECONDS"};
    for (int i = 0; i < 3; ++i) {
      int x = 8 + i * 103;
      ui.box(x, 68, 98, 79,
          timerTimeField == i ? v12::theme.header() : v12::theme.surface(),
          timerTimeField == i ? v12::theme.accent() : v12::theme.outline(), 1, 2);
      ui.label(x + 7, 76, 84, 15, names[i], v12::theme.accent(), FONT(XXS),
            LV_TEXT_ALIGN_CENTER);
      char value[8];
      snprintf(value, sizeof(value), i == 0 ? "%04d" : "%02d",
               timerTimeParts[i]);
      ui.label(x + 4, 101, 90, 31, value, v12::theme.text(), FONT(STD),
            LV_TEXT_ALIGN_CENTER);
    }
    ui.box(8, 157, 304, 51, v12::theme.panel(), v12::theme.outline(), 1, 2);
    ui.label(19, 167, 274, 16, "ROTATE THE VALUE", v12::theme.text(), FONT(XS));
    ui.label(19, 189, 274, 13, "L/R  FIELD / ENTER  SAVE",
          v12::theme.muted(), FONT(XXS));
    ui.footer("EXIT  CANCEL", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::TimerSwitchPicker) {
    ui.title("TIMER SWITCH", "AVAILABLE SWITCH SOURCES");
    ui.label(15, 38, 287, 13, "SOURCE", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= static_cast<int>(timerSwitches.size())) break;
      int y = v12::ListMetrics::y(i);
      ui.row(y, selection == index);
      char number[7];
      snprintf(number, sizeof(number), "%03d", index + 1);
      ui.label(19, y + 6, 35, 15, number, v12::theme.muted(), FONT(XXS));
      ui.label(62, y + 4, 215, 18,
            switchChoiceText(timerSwitches[index]).c_str(), v12::theme.text(), FONT(XS));
      if (g_model.timers[timerIndex].swtch == timerSwitches[index])
        ui.box(287, y + 9, 7, 7, v12::theme.warm(), v12::theme.warm(), 0, 3);
    }
    ui.footer("WHEEL  SELECT", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::BitmapPicker || screen == Screen::SplashPicker) {
    const bool splash = screen == Screen::SplashPicker;
    ui.title(splash ? "SPLASH SCREEN" : "MODEL IMAGE", "SD CARD / IMAGES");
    if (!fusion) ui.label(15, 38, 186, 13, "CHOOSE FILE", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index > static_cast<int>(bitmapFiles.size())) break;
      int y = ui.plainListY(i);
      bool focused = index == selection;
      ui.row(y, focused, 8, 192);
      ui.label(19, y + 2, 171, 15,
            index == 0 ? (splash ? "V12 animation" : "No image") : bitmapFiles[index - 1].c_str(),
            focused ? v12::theme.text() : v12::theme.muted(), FONT(XS));
    }
    ui.panel(208, 52, 104, 125);
    ui.label(215, 58, 91, 13, "PREVIEW", v12::theme.muted(), FONT(XXS));
    if (selection > 0) {
      const char* filename = bitmapFiles[selection - 1].c_str();
      if (splash) {
        if (!images.draw(ctx, 0, filename, 214, 75, 92, 69))
          ui.label(214, 98, 92, 16, "Image unavailable", v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_CENTER);
      } else {
        drawBitmapImage(ctx, 0, filename, 213, 76);
      }
      ui.label(214, splash ? 146 : 137, 92, 29, filename, v12::theme.text(), FONT(XXS),
            LV_TEXT_ALIGN_CENTER);
    } else if (splash) {
      ui.label(214, 85, 92, 30, "V12", v12::theme.accent(), FONT(XL), LV_TEXT_ALIGN_CENTER);
      ui.label(214, 131, 92, 16, "BUILT-IN", v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_CENTER);
    } else {
      ui.glyph(251, 86, 2, v12::theme.muted());
      ui.label(214, 139, 92, 17, "NO IMAGE", v12::theme.muted(), FONT(XXS),
            LV_TEXT_ALIGN_CENTER);
    }
    if (fusion && splash && bitmapFiles.empty() && actionMessage.empty())
      ui.notice("ADD IMAGES TO /IMAGES");
    ui.footer(splash ? (actionMessage.empty() ? (bitmapFiles.empty() ? "ADD IMAGES TO /IMAGES" : "EXIT  APPEARANCE") :
                         actionMessage.c_str()) : "EXIT  SETUP", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::NewModelSources || screen == Screen::TemplateFiles) {
    bool folders = screen == Screen::NewModelSources;
    const int count = folders ? static_cast<int>(templateFolders.size()) + 1 :
                                static_cast<int>(templateFiles.size());
    ui.title(folders ? "CREATE MODEL" : "CHOOSE TEMPLATE",
          folders ? "BLANK MODEL / YAML TEMPLATES" :
                    selectedTemplateFolder.c_str());
    ui.label(15, 38, 287, 13,
          folders ? "SOURCE" : "TEMPLATE FILE", v12::theme.accent(), FONT(XXS));
    if (!count) {
      ui.label(17, 91, 285, 19, "NO YAML TEMPLATES", v12::theme.muted(), FONT(XS));
    }
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= count) break;
      int y = v12::ListMetrics::y(i);
      ui.row(y, index == selection);
      char number[4];
      snprintf(number, sizeof(number), "%02d", index + 1);
      ui.label(19, y + 6, 27, 15, number,
            index == selection ? v12::theme.accent() : v12::theme.muted(), FONT(XXS));
      const char* name = folders ?
          (index == 0 ? "Blank model" : templateFolders[index - 1].c_str()) :
          templateFiles[index].c_str();
      ui.label(56, y + 4, 225, 18, name, v12::theme.text(), FONT(XS));
      ui.label(286, y + 4, 18, 18, ">", v12::theme.accent(), FONT(XS));
    }
    if (!folders)
      ui.label(17, 205, 286, 12, "YAML SETTINGS ONLY",
            v12::theme.warm(), FONT(XXS));
    ui.footer("EXIT  BACK", "ENTER  OPEN");
    return;
  }

  if (screen == Screen::LibraryOptions) {
    using Icon = v12::DesignIcon;
    ui.title("LIBRARY OPTIONS", "MODEL LIST / ROTARY NAVIGATION");
    ui.label(15, 38, 287, 13, "ORGANIZE", v12::theme.accent(), FONT(XXS));
    const char* names[] = {"Switch view", "Sort models", "Filter by labels", "Create label"};
    const char* details[] = {previousScreen == Screen::ModelsTable ? "IMAGE GRID" :
                                                                        "TABLE",
                             "NAME / RECENT", "LABELS", ""};
    const Icon icons[] = {previousScreen == Screen::ModelsTable ? Icon::Grid : Icon::Table,
                         Icon::Table, Icon::Label, Icon::Label};
    for (int i = 0; i < int(DIM(names)); ++i) {
      int y = v12::ListMetrics::y(i);
      ui.navigationRow(y, selection == i, icons[i], names[i], details[i]);
    }
    ui.footer("EXIT  LIBRARY", "ENTER  OPEN");
    return;
  }

  if (screen == Screen::FilterLabels) {
    const auto& labels = modelCellManager.getLabels();
    const auto filtered = libraryUseLabelFilters ? modelCellManager.filteredLabels() : std::set<uint32_t>{};
    const int count = labels.size() + 2;
    ui.title("FILTER MODELS", nullptr);
    if (!fusion) ui.label(15, 38, 287, 13, "SHOW MODELS WITH", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index >= count) break;
      int y = ui.plainListY(i);
      const char* name = index == 0 ? "All models" :
                         index == count - 1 ? "Unlabeled" :
                         labels[index - 1].c_str();
      bool checked = index == 0 ? filtered.empty() && !unlabeledFilter :
                     index == count - 1 ? unlabeledFilter :
                     filtered.count(index - 1) != 0;
      ui.checkRow(y, index == selection, name, checked);
    }
    ui.footer("EXIT  LIBRARY", "ENTER  TOGGLE",
              std::to_string(libraryModels().size()) + " MODELS");
    return;
  }

  if (screen == Screen::LabelActions) {
    ui.title("LABEL ACTIONS", selectedLabel.c_str());
    const char* actions[] = {"Rename", "Delete", "Move up", "Move down", "Back"};
    const int label = modelCellManager.getIndexByLabel(selectedLabel);
    for (int i = 0; i < 5; ++i) {
      const bool enabled = (i != 2 || label > 0) &&
                           (i != 3 || label + 1 < int(modelCellManager.getLabels().size()));
      ui.actionRow(ui.plainListY(i), selection == i, actions[i], nullptr, enabled);
    }
    ui.footer("EXIT  LABELS", "ENTER  CHOOSE");
    return;
  }

  if (screen == Screen::Labels) {
    auto* model = labelModel;
    if (!model) return;
    auto labels = modelCellManager.getLabels();
    const int newLabel = labels.size();
    ui.title("MODEL LABELS", model->modelName);
    if (!fusion) ui.label(15, 38, 287, 13, "ASSIGNED TO MODEL",
          v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index > newLabel) break;
      int y = ui.plainListY(i);
      if (index == newLabel) {
        ui.navigationRow(y, index == selection, v12::DesignIcon::Plus, "New label");
      } else {
        bool assigned = model->hasLabel(labels[index]);
        ui.checkRow(y, index == selection, labels[index].c_str(), assigned);
      }
    }
    const bool creating = selection == newLabel;
    ui.footer(actionMessage.empty() ? (creating ? "WHEEL  SELECT" : "HOLD ENTER  MANAGE") :
              actionMessage.c_str(), creating ? "ENTER  CREATE" : "ENTER  TOGGLE");
    return;
  }

  if (screen == Screen::SortModels) {
    static const char* names[] = {"Name A-Z", "Name Z-A",
                                  "Oldest opened", "Newest opened"};
    ui.title("SORT MODELS", fusion ? nullptr : "LIBRARY ORDER");
    if (!fusion) ui.label(15, 38, 287, 13, "SORT BY", v12::theme.accent(), FONT(XXS));
    for (int i = 0; i < 4; ++i) {
      const int y = fusion ? ui.plainListY(i) : 57 + i * 36;
      ui.row(y, i == selection);
      if (!fusion) {
        char number[4];
        snprintf(number, sizeof(number), "%02d", i + 1);
        ui.label(19, y + 6, 27, 15, number,
                 i == selection ? v12::theme.accent() : v12::theme.muted(), FONT(XXS));
      }
      ui.label(fusion ? 19 : 56, y + (fusion ? 2 : 4), 223, 18, names[i], v12::theme.text(), FONT(XS));
      if (modelCellManager.sortOrder() == NAME_ASC + i)
        ui.box(286, y + 9, 7, 7, v12::theme.warm(), v12::theme.warm(), 0, 3);
    }
    ui.footer("EXIT  OPTIONS", "ENTER  APPLY");
    return;
  }

  if (screen == Screen::ModelActions) {
    using Icon = v12::DesignIcon;
    auto models = libraryModels();
    if (modelSelection >= static_cast<int>(models.size())) return;
    auto* model = models[modelSelection];
    const bool active = model == modelCellManager.getCurrentModel();
    ui.title("MODEL ACTIONS", model->modelName);
    ui.label(15, 38, 287, 11, active ? "ACTIVE MODEL" : "SAVED MODEL",
             v12::theme.muted(), FONT(XXS));
    const char* actions[] = {"Select", "Duplicate", "Labels", "Save template", "Delete"};
    constexpr Icon icons[] = {Icon::Model, Icon::Plus, Icon::Label, Icon::Note, Icon::Warning};
    static_assert(std::size(actions) == std::size(icons));
    for (int i = 0; i < static_cast<int>(std::size(actions)); ++i)
      ui.navigationRow(v12::ListMetrics::y(i), selection == i, icons[i], actions[i], "",
                       i != 4 || !active);
    ui.footer(actionMessage.empty() ? "EXIT  LIBRARY" : actionMessage.c_str(),
              "ENTER  CHOOSE");
    return;
  }

  ModelsVector models = libraryModels();
  auto* active = modelCellManager.getCurrentModel();
  auto library = detailPainter(ctx);
  const bool filtered = libraryFiltered();
  if (screen == Screen::ModelsTable) {
    library.title("MODEL LIBRARY", filtered ? "FILTERED TABLE" : "TABLE VIEW");
    ui.box(8, 39, 304, 15, v12::theme.surface(), v12::theme.surface());
    ui.label(17, 40, 35, 13, "NO.", v12::theme.accent(), FONT(XXS));
    ui.label(61, 40, 126, 13, "MODEL", v12::theme.muted(), FONT(XXS));
    ui.label(193, 40, 80, 13, "LABEL", v12::theme.muted(), FONT(XXS));
    ui.label(278, 40, 29, 13, "ON", v12::theme.muted(), FONT(XXS),
          LV_TEXT_ALIGN_RIGHT);
    for (int i = 0; i < visibleRows(screen); ++i) {
      int index = scroll + i;
      if (index > static_cast<int>(models.size())) break;
      int y = v12::ListMetrics::y(i);
      ui.row(y, index == selection);
      if (index == static_cast<int>(models.size())) {
        ui.glyph(20, y + 1, 4, v12::theme.accent());
        ui.label(63, y + 2, 225, 15, "Create new model", v12::theme.accent(), FONT(XS));
        continue;
      }
      auto* model = models[index];
      char number[4];
      snprintf(number, sizeof(number), "%02d", index + 1);
      ui.label(19, y + 2, 27, 15, number,
            index == selection ? v12::theme.accent() : v12::theme.muted(), FONT(XXS));
      ui.glyph(45, y + 1, 0, model->modelBitmap[0] ? v12::theme.accent() : v12::theme.muted());
      ui.label(63, y + 2, 124, 15, model->modelName, v12::theme.text());
      auto labels = model->getLabels();
      if (!labels.empty())
        ui.label(193, y + 2, 77, 15, labels.front().c_str(), v12::theme.muted(),
              FONT(XXS));
      if (model == active) {
        ui.box(290, y + 6, 7, 7, v12::theme.warm(), v12::theme.warm(), 0, 3);
      }
    }
    ui.footer("HOLD L/R  VIEW OPTIONS", "ENTER  ACTIONS");
    return;
  }

  library.title("MODEL LIBRARY", filtered ? "FILTERED GRID" : "IMAGE GRID");
  for (int i = 0; i < visibleRows(screen); ++i) {
    int index = scroll + i;
    if (index > static_cast<int>(models.size())) break;
    int x = 5 + (i % 4) * 78;
    int y = 53 + (i / 4) * 78;
    const bool focused = index == selection;
    const auto fill = focused ? v12::theme.header() : v12::theme.panel();
    ui.bevel(x, y, 74, 73, fill);
    ui.line(x + 4, y + 71, x + 69, y + 71,
            focused ? v12::theme.accent() : v12::theme.outline());
    if (index == static_cast<int>(models.size())) {
      ui.glyph(x + 29, y + 19, 4, v12::theme.accent());
      ui.label(x + 4, y + 55, 66, 14, "New model", v12::theme.text(), FONT(XXS),
               LV_TEXT_ALIGN_CENTER);
      continue;
    }
    auto* model = models[index];
    if (model->modelBitmap[0])
      drawModelImage(ctx, i, model, x + 2, y + 2, 70, 50);
    else
      ui.glyph(x + 29, y + 19, 2, v12::theme.muted());
    if (model == active)
      ui.box(x + 64, y + 6, 6, 6, v12::theme.warm(), v12::theme.warm(), 0, 3);
    ui.label(x + 4, y + 55, 66, 14, model->modelName, v12::theme.text(),
             FONT(XXS), LV_TEXT_ALIGN_CENTER);
  }
  ui.footer("HOLD L/R  VIEW OPTIONS", "ENTER  ACTIONS");
}
