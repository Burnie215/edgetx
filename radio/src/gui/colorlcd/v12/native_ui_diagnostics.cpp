/*
 * HelloRadio V12 hardware diagnostics.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "native_ui.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>

#include "colors.h"
#include "edgetx.h"
#include "hal/adc_driver.h"
#include "hal/key_driver.h"
#include "hal/rgbleds.h"
#include "hal/rotary_encoder.h"
#include "hal/switch_driver.h"
#include "lua/lua_states.h"
#include "mixer_scheduler.h"
#include "os/task.h"
#include "sdcard.h"
#include "strhelpers.h"
#include "tasks.h"
#include "tasks/mixer_task.h"
#include "timers.h"

namespace {

using Icon = v12::DesignIcon;
constexpr int tableY = 72;
constexpr int rowHeight = 18;

int analogCount()
{
  return adcGetMaxInputs(ADC_INPUT_MAIN) + adcGetMaxInputs(ADC_INPUT_FLEX);
}

bool analogEnabled(int input)
{
  const int flex = adcGetInputOffset(ADC_INPUT_FLEX);
  return input < flex || POT_CONFIG(input - flex) != FLEX_NONE;
}

void column(v12::Painter& ui, int x, int w, const char* text,
            lv_text_align_t align = LV_TEXT_ALIGN_LEFT)
{
  ui.label(x, 54, w, 14, text, v12::theme.muted(), FONT(XXS), align);
}

void tableRow(v12::Painter& ui, int y)
{
  ui.box(8, y, 304, rowHeight - 1, v12::theme.panel(), v12::theme.panel(), 0, 2);
}

void value(v12::Painter& ui, int x, int y, int w, int number)
{
  ui.label(x, y + 1, w, 15, std::to_string(number).c_str(), v12::theme.text(),
           FONT(XS), LV_TEXT_ALIGN_RIGHT);
}

void metric(v12::Painter& ui, int x, int y, int w,
            const char* name, const std::string& reading)
{
  ui.metric(x, y, w, name, reading.c_str());
}

std::string bytes(unsigned amount)
{
  return std::to_string(amount) + " B";
}

}  // namespace

void V12NativeUI::openDiagnostics()
{
  screen = Screen::Diagnostics;
  selection = scroll = 0;
  actionMessage.clear();
  diagnosticPage = DiagnosticPage::Power;
  diagnosticKeyTest = false;
  diagnosticSampleIndex = diagnosticSampleCount = 0;
}

void V12NativeUI::moveDiagnostics(int direction)
{
  const int count = static_cast<int>(DiagnosticPage::Count);
  diagnosticPage = static_cast<DiagnosticPage>(
      (static_cast<int>(diagnosticPage) + direction + count) % count);
  sampleDiagnostics();
  redraw();
}

void V12NativeUI::activateDiagnostics()
{
  switch (diagnosticPage) {
    case DiagnosticPage::Inputs:
      diagnosticKeyTest = true;
      break;
    case DiagnosticPage::Range:
      diagnosticSampleIndex = diagnosticSampleCount = 0;
      sampleDiagnostics();
      break;
    case DiagnosticPage::Performance:
      maxMixerDuration = 0;
#if defined(LUA)
      maxLuaDuration = maxLuaInterval = 0;
#endif
      break;
    default:
      break;
  }
}

bool V12NativeUI::handleDiagnosticKey(event_t event)
{
  if (!diagnosticKeyTest) return false;
  if (event == EVT_KEY_LONG(KEY_EXIT)) {
    diagnosticKeyTest = false;
    killEvents(KEY_EXIT);
    redraw();
  }
  return true;
}

void V12NativeUI::sampleDiagnostics()
{
  if (diagnosticPage != DiagnosticPage::Range) return;
  for (int i = 0; i < analogCount(); ++i) {
    auto& sample = diagnosticAnalogs[i];
    const int raw = getAnalogValue(i);
    sample.latest[diagnosticSampleIndex] = raw;
    sample.low = diagnosticSampleCount ? std::min(sample.low, raw) : raw;
    sample.high = diagnosticSampleCount ? std::max(sample.high, raw) : raw;
  }
  const unsigned length = diagnosticAnalogs.front().latest.size();
  diagnosticSampleIndex = (diagnosticSampleIndex + 1) % length;
  diagnosticSampleCount = std::min(diagnosticSampleCount + 1, length);
}

void V12NativeUI::drawDiagnostics(lv_draw_ctx_t* ctx)
{
  constexpr Icon icons[] = {Icon::Radio, Icon::Scope, Icon::Table, Icon::Key, Icon::Channels, Icon::Clock};
  constexpr const char* titles[] = {"POWER", "ANALOG", "ADC RANGE", "KEYS & TRIMS", "FUNCTION SWITCHES", "PERFORMANCE"};
  constexpr int count = std::size(icons);
  static_assert(count == static_cast<int>(DiagnosticPage::Count) && std::size(titles) == count);
  const int current = static_cast<int>(diagnosticPage);
  auto ui = detailPainter(ctx);
  if (ui.layout() == v12::Design::Fusion) {
    const char* title = diagnosticPage == DiagnosticPage::Switches ? "SWITCHES" : titles[current];
    ui.title(title, "DIAG", {icons, nullptr, count, count, current});
  } else {
    ui.title("DIAGNOSTICS", titles[current]);
    for (int i = 0; i < count; ++i)
      ui.menuTab(8 + i * 51, 29, 49, icons[i], nullptr, i == current);
  }

  const char* left = "EXIT  TOOLS";
  const char* right = "LEFT / RIGHT  PAGE";
  switch (diagnosticPage) {
    case DiagnosticPage::Power: drawDiagnosticPower(ui); break;
    case DiagnosticPage::Analog: drawDiagnosticAnalog(ui, false); break;
    case DiagnosticPage::Range:
      drawDiagnosticAnalog(ui, true);
      right = "ENTER  RESET RANGE";
      break;
    case DiagnosticPage::Inputs:
      drawDiagnosticInputs(ui);
      left = diagnosticKeyTest ? "HOLD EXIT  END TEST" : left;
      right = diagnosticKeyTest ? "KEY TEST ACTIVE" : "ENTER  TEST KEYS";
      break;
    case DiagnosticPage::Switches: drawDiagnosticFunctionSwitches(ui); break;
    case DiagnosticPage::Performance:
      drawDiagnosticPerformance(ui);
      right = "ENTER  RESET PEAKS";
      break;
    default: break;
  }
  if (ui.layout() == v12::Design::Fusion && diagnosticPage == DiagnosticPage::Inputs && diagnosticKeyTest)
    ui.notice("KEY TEST ACTIVE / HOLD EXIT TO END");
  ui.footer(left, right);
}

void V12NativeUI::drawDiagnosticPower(v12::Painter& ui)
{
  const unsigned voltage = getBatteryVoltage();
  const unsigned rtcVoltage = getRTCBatteryVoltage();
  const bool mounted = sdMounted();
  char rtcBattery[20];
  snprintf(rtcBattery, sizeof(rtcBattery), "%u.%02u V", rtcVoltage / 100, rtcVoltage % 100);
  const int y = ui.layout() == v12::Design::Fusion ? ui.plainListY(0) : 59;
  ui.batteryRange(y, v12::radioBatteryRange(), voltage);
  metric(ui, 8, y + 53, 148, "RTC BATTERY", rtcBattery);
  metric(ui, 164, y + 53, 148, "SD CARD / FREE",
         mounted ? std::to_string(sdGetFreeKB() / 1024) + " MB" : "MISSING");

  const int percent = calcRESXto100(channelOutputs[0]);
  ui.row(y + 99, false);
  ui.label(17, y + 102, 113, 15, "CH01 OUTPUT", v12::theme.muted());
  ui.signalTrack(131, y + 109, 113, percent,
                 g_model.extendedLimits ? LIMIT_EXT_PERCENT : LIMIT_STD_PERCENT);
  ui.label(258, y + 102, 45, 15, (std::to_string(percent) + "%").c_str(),
           v12::theme.text(), FONT(XS), LV_TEXT_ALIGN_RIGHT);
}

void V12NativeUI::drawDiagnosticAnalog(v12::Painter& ui, bool range)
{
  column(ui, 15, 58, "INPUT");
  if (range) {
    column(ui, 70, 38, "MIN", LV_TEXT_ALIGN_RIGHT);
    column(ui, 113, 38, "MAX", LV_TEXT_ALIGN_RIGHT);
    column(ui, 154, 38, "SPAN", LV_TEXT_ALIGN_RIGHT);
    column(ui, 196, 39, "+/-", LV_TEXT_ALIGN_RIGHT);
    column(ui, 239, 69, "ADC RANGE", LV_TEXT_ALIGN_CENTER);
  } else {
    column(ui, 75, 38, "CAL %", LV_TEXT_ALIGN_RIGHT);
    column(ui, 130, 37, "RAW", LV_TEXT_ALIGN_RIGHT);
    column(ui, 173, 45, "FILTERED", LV_TEXT_ALIGN_RIGHT);
    column(ui, 234, 73, "POSITION", LV_TEXT_ALIGN_CENTER);
  }

  int y = tableY;
  for (int i = 0; i < analogCount(); ++i) {
    if (!analogEnabled(i)) continue;
    tableRow(ui, y);
    const auto* name = adcGetInputName(i);
    ui.label(15, y + 1, 57, 15, name, v12::theme.text(), FONT(XS));
    const int raw = getAnalogValue(i);
    if (range) {
      const auto& sample = diagnosticAnalogs[i];
      const auto end = sample.latest.begin() + diagnosticSampleCount;
      const int mean = std::accumulate(sample.latest.begin(), end, 0) /
                       static_cast<int>(std::max(1u, diagnosticSampleCount));
      int deviation = 0;
      for (auto it = sample.latest.begin(); it != end; ++it)
        deviation = std::max(deviation, std::abs(*it - mean));
      value(ui, 70, y, 38, sample.low);
      value(ui, 113, y, 38, sample.high);
      value(ui, 154, y, 38, sample.high - sample.low);
      value(ui, 196, y, 39, deviation);
      constexpr int midpoint = (ADC_MAX_VALUE + 1) / 2;
      const int latest = sample.latest[(diagnosticSampleIndex + sample.latest.size() - 1) %
                                       sample.latest.size()];
      ui.limitTrack(248, y + 7, 51, midpoint, sample.low - midpoint,
                    sample.high - midpoint, latest - midpoint);
    } else {
      const int percent = calcRESXto100(calibratedAnalogs[i]);
      value(ui, 75, y, 38, percent);
      value(ui, 130, y, 37, raw);
      value(ui, 173, y, 45, anaIn_diag(i));
      ui.signalTrack(241, y + 8, 58, percent, 100);
    }
    y += rowHeight;
  }
  if (range)
    ui.label(15, 196, 288, 18, "Move controls to measure range.  +/- recent deviation",
             v12::theme.muted(), FONT(XXS));
}

bool V12NativeUI::physicalTrimPressed(int trim, bool positive)
{
  constexpr uint8_t hardwareKey[] = {6, 7, 4, 5, 2, 3, 0, 1, 8, 9, 10, 11};
  return keysGetTrimState(hardwareKey[trim * 2 + positive]);
}

void V12NativeUI::drawDiagnosticInputs(v12::Painter& ui)
{
  column(ui, 16, 91, "KEYS");
  column(ui, 119, 88, "SWITCHES");
  column(ui, 224, 85, "TRIMS   -     +");

  for (int x : {8, 110, 212})
    ui.box(x, tableY, 99, 125, v12::theme.panel(), v12::theme.outline(), 1, 3);

  int row = 0;
  const auto supported = keysGetSupported();
  for (int key = 0; key < MAX_KEYS; ++key) {
    if (!(supported & (1u << key))) continue;
    const int y = tableY + 4 + row++ * 15;
    ui.label(16, y, 71, 15, keysGetLabel(static_cast<EnumKeys>(key)), v12::theme.text());
    ui.statusDot(96, y + 7, keysGetState(key));
  }
#if defined(ROTARY_ENCODER_NAVIGATION) && !defined(USE_HATS_AS_KEYS)
  ui.label(16, 200, 185, 16, ("Encoder " + std::to_string(rotaryEncoderGetValue())).c_str(),
           v12::theme.muted(), FONT(XXS));
#endif

  row = 0;
  for (int i = 0; i < switchGetMaxAllSwitches(); ++i) {
    if (!SWITCH_EXISTS(i) || switchIsCustomSwitch(i)) continue;
    bool available = true;
    const int position = getValue(MIXSRC_FIRST_SWITCH + i, &available);
    const int y = tableY + 4 + row++ * 16;
    ui.label(119, y, 32, 15, switchGetDefaultName(i), v12::theme.text());
    if (available)
      ui.switchTrack(155, y + 7, 42, g_model.getSwitchType(i) == SWITCH_3POS,
                     position < 0 ? 1 : position > 0 ? 3 : 2);
  }

  for (int i = 0; i < keysGetMaxTrims(); ++i) {
    const int y = tableY + 4 + i * 16;
    const auto name = "T" + std::to_string(i + 1);
    ui.label(224, y, 30, 15, name.c_str(), v12::theme.text());
    ui.statusDot(266, y + 7, physicalTrimPressed(i, false));
    ui.statusDot(290, y + 7, physicalTrimPressed(i, true));
  }
}

void V12NativeUI::drawDiagnosticFunctionSwitches(v12::Painter& ui)
{
  column(ui, 15, 55, "SWITCH");
  column(ui, 102, 71, "PHYSICAL");
  column(ui, 178, 69, "MODEL");
  column(ui, 265, 40, "LED");
#if defined(FUNCTION_SWITCHES)
  for (int i = 0, row = 0; i < switchGetMaxSwitches(); ++i) {
    if (!switchIsCustomSwitch(i)) continue;
    const int y = tableY + row * rowHeight;
    tableRow(ui, y);
    ui.label(15, y + 1, 70, 15, switchGetDefaultName(i), v12::theme.text());
    const bool pressed = getFSPhysicalState(i);
    const bool active = g_model.cfsState(i);
    ui.statusDot(106, y + 8, pressed);
    ui.statusDot(182, y + 8, active);
    ui.label(118, y + 1, 59, 15, pressed ? "DOWN" : "UP", v12::theme.text());
    ui.label(194, y + 1, 48, 15, active ? "ON" : "OFF", v12::theme.text());
#if defined(FUNCTION_SWITCHES_RGB_LEDS)
    const uint32_t rgb = getFSLedRGBColor(row);
    const auto color = lv_color_make(GET_RED32(rgb), GET_GREEN32(rgb), GET_BLUE32(rgb));
    ui.box(264, y + 4, 32, 9, color, v12::theme.outline(), 1, 2);
#else
    ui.statusDot(278, y + 8, getFSLedState(i));
#endif
    ++row;
  }
#endif
}

void V12NativeUI::drawDiagnosticPerformance(v12::Painter& ui)
{
  const unsigned peak = DURATION_MS_PREC2(maxMixerDuration);
  const unsigned period = getMixerSchedulerPeriod();
  char timing[36];
  snprintf(timing, sizeof(timing), "%u.%02u / %u.%02u ms", peak / 100, peak % 100,
           period / 1000, (period % 1000) / 10);
  metric(ui, 8, 54, 148, "MIXER PEAK / PERIOD", timing);
  metric(ui, 164, 54, 148, "FREE MEMORY", bytes(availableMemory()));

  const int width = 145;
  const uint32_t peakMicros = peak * 10u;
  const int fill = period ? std::min(peakMicros, static_cast<uint32_t>(period)) * width / period : 0;
  ui.box(9, 94, width, 3, v12::theme.outline(), v12::theme.outline(), 0, 1);
  if (fill > 0) {
    const auto ink = peakMicros >= period ? v12::theme.warm() : v12::theme.accent();
    ui.box(9, 94, fill, 3, ink, ink, 0, 1);
  }
#if defined(LUA)
  metric(ui, 8, 104, 148, "LUA PEAK / INTERVAL",
         std::to_string(10 * maxLuaDuration) + " / " + std::to_string(10 * maxLuaInterval) + " ms");
  metric(ui, 164, 104, 148, "LUA EXTRA MEMORY", bytes(luaExtraMemoryUsage));
  metric(ui, 8, 144, 148, "LUA SCRIPTS", bytes(luaGetMemUsed(lsScripts)));
  metric(ui, 164, 144, 148, "LUA WIDGETS", bytes(luaGetMemUsed(lsWidgets)));
#endif

#if defined(SIMU)
  ui.label(15, 190, 291, 18, "Stack usage available on radio", v12::theme.muted(), FONT(XXS));
#else
  std::string stacks = "Free stack: UI " + std::to_string(task_get_stack_usage(&menusTaskId)) +
      "   Mix " + std::to_string(task_get_stack_usage(&mixerTaskId));
#if defined(AUDIO)
  stacks += "   Audio " + std::to_string(task_get_stack_usage(&audioTaskId));
#endif
  ui.label(15, 190, 291, 18, stacks.c_str(), v12::theme.text(), FONT(XXS));
#endif
}

void V12NativeUI::drawStatistics(lv_draw_ctx_t* ctx)
{
  auto ui = detailPainter(ctx);
  ui.title("STATISTICS", nullptr);
  metric(ui, 8, 32, 73, "SESSION", getTimerString(sessionTimer));
  metric(ui, 85, 32, 73, "RADIO ON", getTimerString(g_eeGeneral.globalTimer + sessionTimer));
  metric(ui, 162, 32, 73, "THR ACTIVE", getTimerString(s_timeCumThr));
  metric(ui, 239, 32, 73, "THR EQUIV", getTimerString(s_timeCum16ThrP / 16));

  ui.box(8, 73, 304, 21, v12::theme.panel(), v12::theme.outline(), 1, 3);
  for (int i = 0; i < TIMERS; ++i) {
    const auto timer = "T" + std::to_string(i + 1) + "  " + getTimerString(timersStates[i].val);
    ui.label(12 + i * (296 / TIMERS), 76, 296 / TIMERS, 15, timer.c_str(),
             v12::theme.text(), FONT(XS), LV_TEXT_ALIGN_CENTER);
  }

#if defined(THRTRACE)
  constexpr int plotLeft = 45;
  constexpr int plotRight = 301;
  constexpr int plotTop = 129;
  constexpr int plotBottom = 195;
  constexpr int sampleSeconds = 10;
  constexpr int maxSample = 32;
  const unsigned written = s_traceWr;
  const int count = std::min<int>(written, MAXTRACE);
  const int first = written - count;
  const int window = 60 * std::max(1, (sampleSeconds * (count - 1) + 59) / 60);

  ui.box(8, 100, 304, 117, v12::theme.panel(), v12::theme.outline(), 1, 3);
  ui.label(15, 105, 195, 15, "THROTTLE HISTORY", v12::theme.text());
  ui.label(207, 106, 96, 14, "10 S AVERAGE", v12::theme.muted(),
           FONT(XXS), LV_TEXT_ALIGN_RIGHT);
  for (int i = 0; i <= 2; ++i) {
    const int y = plotBottom - i * (plotBottom - plotTop) / 2;
    const auto label = std::to_string(i * 50) + "%";
    ui.line(plotLeft, y, plotRight, y, v12::theme.outline());
    ui.label(12, y - 6, 28, 13, label.c_str(), v12::theme.muted(),
             FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    const int x = plotLeft + i * (plotRight - plotLeft) / 2;
    ui.line(x, plotTop, x, plotBottom, v12::theme.outline());
    const auto age = i == 2 ? std::string("LATEST") :
        std::string("-") + getTimerString(window - i * window / 2);
    ui.label(x - 35, 198, i == 2 ? 35 : 70, 14, age.c_str(), v12::theme.muted(),
             FONT(XXS), i == 2 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER);
  }

  int prevX = 0;
  int prevY = 0;
  for (int i = 0; i < count; ++i) {
    const int age = (count - i - 1) * sampleSeconds;
    const int x = plotRight - age * (plotRight - plotLeft) / window;
    const int sample = std::min<int>(s_traceBuf[(first + i) % MAXTRACE], maxSample);
    const int y = plotBottom - sample * (plotBottom - plotTop) / maxSample;
    if (i > 0) ui.line(prevX, prevY, x, y, v12::theme.accent());
    if (i == count - 1)
      ui.box(x - 2, y - 2, 5, 5, v12::theme.accent(), v12::theme.accent(), 0, 2);
    prevX = x;
    prevY = y;
  }
  if (!count)
    ui.label(plotLeft, 153, plotRight - plotLeft, 17, "Waiting for first sample",
             v12::theme.muted(), FONT(XS), LV_TEXT_ALIGN_CENTER);
#endif
  ui.footer("EXIT  TOOLS", "ENTER  RESET");
}
