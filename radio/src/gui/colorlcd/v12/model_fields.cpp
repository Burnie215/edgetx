/*
 * HelloRadio V12 model-settings descriptors.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "model_fields.h"

#include <algorithm>

#include "edgetx.h"
#include "gui/gui_common.h"
#include "hal/adc_driver.h"
#include "strhelpers.h"

namespace v12 {
namespace {

constexpr const char* onOff[] = {"Off", "On"};
constexpr const char* warningModes[] = {"Off", "Manual", "Auto"};
constexpr const char* overrideModes[] = {"Radio", "Off", "On"};
constexpr const char* usbModes[] = {"Radio", "Ask", "Joystick", "Storage", "Serial"};

#define MODEL_FIELD(NAME, MIN, MAX, STEP, SUFFIX, CHOICES, READ, WRITE) \
  {NAME, MIN, MAX, STEP, SUFFIX, CHOICES, \
   []() -> int { return READ; }, \
   [](int value) { WRITE; storageDirty(EE_MODEL); }}

const SettingField safety[] = {
  MODEL_FIELD("Throttle warning", 0, 1, 1, "", onOff,
              !g_model.disableThrottleWarning,
              g_model.disableThrottleWarning = !value),
  MODEL_FIELD("Custom throttle", 0, 1, 1, "", onOff,
              g_model.enableCustomThrottleWarning,
              g_model.enableCustomThrottleWarning = value),
  MODEL_FIELD("Throttle position", -100, 100, 1, "%", nullptr,
              g_model.customThrottleWarningPosition,
              g_model.customThrottleWarningPosition = value),
  MODEL_FIELD("Checklist", 0, 1, 1, "", onOff,
              g_model.displayChecklist, g_model.displayChecklist = value),
  MODEL_FIELD("Interactive checklist", 0, 1, 1, "", onOff,
              g_model.checklistInteractive, g_model.checklistInteractive = value),
  MODEL_FIELD("Pot warning", POTS_WARN_OFF, POTS_WARN_AUTO, 1, "", warningModes,
              g_model.potsWarnMode, g_model.potsWarnMode = value),
};

const SettingField behavior[] = {
  MODEL_FIELD("Throttle reversed", 0, 1, 1, "", onOff,
              g_model.throttleReversed, g_model.throttleReversed = value),
  MODEL_FIELD("Throttle trim", 0, 1, 1, "", onOff,
              g_model.thrTrim, g_model.thrTrim = value),
  {"Throttle source", 0, MIXSRC_LAST_CH, 1, "", nullptr,
   []() -> int { return throttleSource2Source(g_model.thrTraceSrc); },
   [](int source) {
     const int value = source2ThrottleSource(source);
     if (value >= 0) {
       g_model.thrTraceSrc = value;
       storageDirty(EE_MODEL);
     }
   },
   [](int source) { return isThrottleSourceAvailable(source); },
   [](int source) -> std::string { return getSourceString(source); }, true, ControlChoice::Source},
  {"Throttle trim source", MIXSRC_FIRST_TRIM, MIXSRC_LAST_TRIM, 1, "", nullptr,
   []() -> int { return g_model.getThrottleStickTrimSource(); },
   [](int source) { g_model.setThrottleStickTrimSource(source); storageDirty(EE_MODEL); },
   nullptr, [](int source) -> std::string { return getSourceString(source); }, true, ControlChoice::Source},
  MODEL_FIELD("Extended limits", 0, 1, 1, "", onOff,
              g_model.extendedLimits, g_model.extendedLimits = value),
  MODEL_FIELD("Global functions", 0, 1, 1, "", onOff,
              !g_model.noGlobalFunctions, g_model.noGlobalFunctions = !value),
  MODEL_FIELD("Sensor IDs", 0, 1, 1, "", onOff,
              !g_model.ignoreSensorIds, g_model.ignoreSensorIds = !value),
  MODEL_FIELD("Show sensor IDs", 0, 1, 1, "", onOff,
              g_model.showInstanceIds, g_model.showInstanceIds = value),
  MODEL_FIELD("Telemetry warning", 0, 1, 1, "", onOff,
              !g_model.disableTelemetryWarning,
              g_model.disableTelemetryWarning = !value),
};

const SettingField overrides[] = {
  MODEL_FIELD("Jitter filter", OVERRIDE_GLOBAL, OVERRIDE_ON, 1, "", overrideModes,
              g_model.jitterFilter, g_model.jitterFilter = value),
  MODEL_FIELD("USB mode", USBMODE_GLOBAL, USBMODE_SERIAL, 1, "", usbModes,
              g_model.usbMode, g_model.usbMode = value),
#define SHOW_PAGE(label, field) MODEL_FIELD(label, OVERRIDE_GLOBAL, OVERRIDE_ON, 1, "", overrideModes, g_model.field, g_model.field = value)
  SHOW_PAGE("Show appearance", radioThemesDisabled),
  SHOW_PAGE("Show global functions", radioGFDisabled),
  SHOW_PAGE("Show radio trainer", radioTrainerDisabled),
#if defined(HELI)
  SHOW_PAGE("Show helicopter", modelHeliDisabled),
#endif
  SHOW_PAGE("Show flight modes", modelFMDisabled),
  SHOW_PAGE("Show global variables", modelGVDisabled),
  SHOW_PAGE("Show curves", modelCurvesDisabled),
  SHOW_PAGE("Show logical switches", modelLSDisabled),
  SHOW_PAGE("Show special functions", modelSFDisabled),
#if defined(LUA_MODEL_SCRIPTS)
  SHOW_PAGE("Show mixer scripts", modelCustomScriptsDisabled),
#endif
  SHOW_PAGE("Show telemetry setup", modelTelemetryDisabled),
#undef SHOW_PAGE
};

const SettingField telemetry[] = {
  MODEL_FIELD("Show sensor IDs", 0, 1, 1, "", onOff,
              g_model.showInstanceIds, g_model.showInstanceIds = value),
  MODEL_FIELD("Ignore IDs", 0, 1, 1, "", onOff,
              g_model.ignoreSensorIds, g_model.ignoreSensorIds = value),
  MODEL_FIELD("Low alarm", 0, 100, 1, "%", nullptr,
              g_model.rfAlarms.warning, g_model.rfAlarms.warning = value),
  MODEL_FIELD("Critical alarm", 0, 100, 1, "%", nullptr,
              g_model.rfAlarms.critical, g_model.rfAlarms.critical = value),
  MODEL_FIELD("Disable alarm", 0, 1, 1, "", onOff,
              g_model.disableTelemetryWarning,
              g_model.disableTelemetryWarning = value),
  {"Vario source", 0, MAX_TELEMETRY_SENSORS, 1, "", nullptr,
   []() { return int(g_model.varioData.source); },
   [](int value) {
     g_model.varioData.source = value;
     storageDirty(EE_MODEL);
   },
   [](int value) { return value == 0 || isVarioSensorAvailable(value); },
   [](int value) -> std::string {
     return value == 0 ? "None" :
         getSourceString(MIXSRC_FIRST_TELEM + 3 * (value - 1));
   }, true},
  {"Vario minimum", -17, 17, 1, "", nullptr,
   []() { return int(g_model.varioData.min) - 10; },
   [](int value) {
     g_model.varioData.min = value + 10;
     storageDirty(EE_MODEL);
   },
   [](int value) { return value < int(g_model.varioData.max) + 10; }},
  {"Vario maximum", -17, 17, 1, "", nullptr,
   []() { return int(g_model.varioData.max) + 10; },
   [](int value) {
     g_model.varioData.max = value - 10;
     storageDirty(EE_MODEL);
   },
   [](int value) { return int(g_model.varioData.min) - 10 < value; }},
  {"Center minimum", -15, 15, 1, "", nullptr,
   []() { return int(g_model.varioData.centerMin) - 5; },
   [](int value) {
     g_model.varioData.centerMin = value + 5;
     storageDirty(EE_MODEL);
   },
   [](int value) { return value < int(g_model.varioData.centerMax) + 5; }},
  {"Center maximum", -15, 15, 1, "", nullptr,
   []() { return int(g_model.varioData.centerMax) + 5; },
   [](int value) {
     g_model.varioData.centerMax = value - 5;
     storageDirty(EE_MODEL);
   },
   [](int value) { return int(g_model.varioData.centerMin) - 5 < value; }},
  MODEL_FIELD("Silent center", 0, 1, 1, "", onOff,
              g_model.varioData.centerSilent,
              g_model.varioData.centerSilent = value),
};

int activeOutputLimit()
{
  return g_model.extendedLimits ? LIMIT_EXT_MAX : LIMIT_STD_MAX;
}

const SourceBinding subtrimSource = {
  [](int ch) -> uint16_t { return limitAddress(ch)->offset; },
  [](int ch, int source) { limitAddress(ch)->offset = makeLimitNumVal(source, true); }
};
const SourceBinding minimumSource = {
  [](int ch) -> uint16_t { return limitAddress(ch)->min; },
  [](int ch, int source) { limitAddress(ch)->min = makeLimitNumVal(source, true); }
};
const SourceBinding maximumSource = {
  [](int ch) -> uint16_t { return limitAddress(ch)->max; },
  [](int ch, int source) { limitAddress(ch)->max = makeLimitNumVal(source, true); }
};

const IndexedSettingField outputFields[] = {
  {"Subtrim", -LIMIT_STD_MAX, LIMIT_STD_MAX, 1, " d%", nullptr,
   [](int index) { return int(LIMIT_OFS(limitAddress(index))); },
   [](int index, int value) {
     limitAddress(index)->offset = makeLimitNumVal(value);
     storageDirty(EE_MODEL);
   }, nullptr, nullptr, &subtrimSource, nullptr, nullptr, outputLimitText},
  {"Minimum", -LIMIT_EXT_MAX, 0, 1, " d%", nullptr,
   [](int index) { return int(LIMIT_MIN(limitAddress(index))); },
   [](int index, int value) {
     limitAddress(index)->min = makeLimitNumVal(value + LIMIT_STD_MAX);
     storageDirty(EE_MODEL);
   },
   [](int) { return -activeOutputLimit(); }, nullptr, &minimumSource, nullptr, nullptr, outputLimitText},
  {"Maximum", 0, LIMIT_EXT_MAX, 1, " d%", nullptr,
   [](int index) { return int(LIMIT_MAX(limitAddress(index))); },
   [](int index, int value) {
     limitAddress(index)->max = makeLimitNumVal(value - LIMIT_STD_MAX);
     storageDirty(EE_MODEL);
   },
   nullptr, [](int) { return activeOutputLimit(); }, &maximumSource, nullptr, nullptr, outputLimitText},
  {"Inverted", 0, 1, 1, "", onOff,
   [](int index) { return int(limitAddress(index)->revert); },
   [](int index, int value) {
     limitAddress(index)->revert = value;
     storageDirty(EE_MODEL);
   }},
  {"Curve", -MAX_CURVES, MAX_CURVES, 1, "", nullptr,
   [](int index) { return int(limitAddress(index)->curve); },
   [](int index, int value) {
     limitAddress(index)->curve = value;
     storageDirty(EE_MODEL);
   }, nullptr, nullptr, nullptr, [](int, int value) { return std::string(getCurveString(value)); }},
  {"PPM center", PPM_CENTER - PPM_CENTER_MAX,
   PPM_CENTER + PPM_CENTER_MAX, 1, " us", nullptr,
   [](int index) { return int(limitAddress(index)->ppmCenter) + PPM_CENTER; },
   [](int index, int value) {
     limitAddress(index)->ppmCenter = value - PPM_CENTER;
     storageDirty(EE_MODEL);
   }},
  {"Subtrim mode", 0, 1, 1, "", onOff,
   [](int index) { return int(limitAddress(index)->symetrical); },
   [](int index, int value) {
     limitAddress(index)->symetrical = value;
     storageDirty(EE_MODEL);
   }},
};

const IndexedSettingField flightFields[] = {
  {"Fade in", 0, DELAY_MAX, 1, " x0.1s", nullptr,
   [](int index) { return int(g_model.flightModeData[index].fadeIn); },
   [](int index, int value) {
     g_model.flightModeData[index].fadeIn = value;
     storageDirty(EE_MODEL);
   }},
  {"Fade out", 0, DELAY_MAX, 1, " x0.1s", nullptr,
   [](int index) { return int(g_model.flightModeData[index].fadeOut); },
   [](int index, int value) {
     g_model.flightModeData[index].fadeOut = value;
     storageDirty(EE_MODEL);
   }},
};

constexpr const char* gvarUnits[] = {"None", "Percent"};
constexpr const char* gvarPrecision[] = {"Integer", "Tenths"};

void clampGVarValues(int index)
{
  int minimum = GVAR_MIN + g_model.gvars[index].min;
  int maximum = GVAR_MAX - g_model.gvars[index].max;
  for (auto& flight : g_model.flightModeData) {
    int value = flight.gvars[index];
    if (value <= GVAR_MAX)
      flight.gvars[index] = std::clamp<int>(value, minimum, maximum);
  }
}

const IndexedSettingField gvarFields[] = {
  {"Unit", 0, 1, 1, "", gvarUnits,
   [](int index) { return int(g_model.gvars[index].unit); },
   [](int index, int value) {
     g_model.gvars[index].unit = value;
     storageDirty(EE_MODEL);
   }},
  {"Precision", 0, 1, 1, "", gvarPrecision,
   [](int index) { return int(g_model.gvars[index].prec); },
   [](int index, int value) {
     g_model.gvars[index].prec = value;
     storageDirty(EE_MODEL);
   }},
  {"Minimum", GVAR_MIN, GVAR_MAX, 1, "", nullptr,
   [](int index) { return GVAR_MIN + int(g_model.gvars[index].min); },
   [](int index, int value) {
     g_model.gvars[index].min = value - GVAR_MIN;
     clampGVarValues(index);
     storageDirty(EE_MODEL);
   },
   nullptr,
   [](int index) { return GVAR_MAX - int(g_model.gvars[index].max); }},
  {"Maximum", GVAR_MIN, GVAR_MAX, 1, "", nullptr,
   [](int index) { return GVAR_MAX - int(g_model.gvars[index].max); },
   [](int index, int value) {
     g_model.gvars[index].max = GVAR_MAX - value;
     clampGVarValues(index);
     storageDirty(EE_MODEL);
   },
   [](int index) { return GVAR_MIN + int(g_model.gvars[index].min); }},
  {"Popup", 0, 1, 1, "", onOff,
   [](int index) { return int(g_model.gvars[index].popup); },
   [](int index, int value) {
     g_model.gvars[index].popup = value;
     storageDirty(EE_MODEL);
   }},
};

#if defined(HELI)
const SettingField helicopter[] = {
  {"Swash type", 0, SWASH_TYPE_MAX, 1, "", nullptr,
   []() -> int { return g_model.swashR.type; },
   [](int value) { g_model.swashR.type = value; storageDirty(EE_MODEL); }, nullptr,
   [](int value) { return getStringAtIndex(STR_VSWASHTYPE, value); }, true},
  MODEL_FIELD("Swash ring", 0, 100, 1, "%", nullptr, g_model.swashR.value, g_model.swashR.value = value),
  {"Elevator source", 0, MIXSRC_LAST_CH, 1, "", nullptr,
   []() -> int { return g_model.swashR.elevatorSource; },
   [](int value) { g_model.swashR.elevatorSource = value; storageDirty(EE_MODEL); },
   isSourceAvailable, [](int value) { return std::string(getSourceString(value)); }, true, ControlChoice::Source},
  MODEL_FIELD("Elevator weight", -100, 100, 1, "%", nullptr,
              g_model.swashR.elevatorWeight, g_model.swashR.elevatorWeight = value),
  {"Aileron source", 0, MIXSRC_LAST_CH, 1, "", nullptr,
   []() -> int { return g_model.swashR.aileronSource; },
   [](int value) { g_model.swashR.aileronSource = value; storageDirty(EE_MODEL); },
   isSourceAvailable, [](int value) { return std::string(getSourceString(value)); }, true, ControlChoice::Source},
  MODEL_FIELD("Aileron weight", -100, 100, 1, "%", nullptr,
              g_model.swashR.aileronWeight, g_model.swashR.aileronWeight = value),
  {"Collective source", 0, MIXSRC_LAST_CH, 1, "", nullptr,
   []() -> int { return g_model.swashR.collectiveSource; },
   [](int value) { g_model.swashR.collectiveSource = value; storageDirty(EE_MODEL); },
   isSourceAvailable, [](int value) { return std::string(getSourceString(value)); }, true, ControlChoice::Source},
  MODEL_FIELD("Collective weight", -100, 100, 1, "%", nullptr,
              g_model.swashR.collectiveWeight, g_model.swashR.collectiveWeight = value),
};
#endif

#undef MODEL_FIELD

const SettingSection sections[] = {
  {"SAFETY", "MODEL WARNINGS / ROTARY", safety,
   int(sizeof(safety) / sizeof(safety[0]))},
  {"BEHAVIOR", "MODEL OPERATION", behavior,
   int(sizeof(behavior) / sizeof(behavior[0]))},
  {"OVERRIDES", "MODEL-SPECIFIC RADIO SETTINGS", overrides,
   int(sizeof(overrides) / sizeof(overrides[0]))},
  {"TELEMETRY", "SENSORS / ALARMS / VARIO", telemetry,
   int(sizeof(telemetry) / sizeof(telemetry[0]))},
#if defined(HELI)
  {"HELICOPTER", "SWASHPLATE", helicopter, int(std::size(helicopter))},
#endif
};

}  // namespace

int modelSectionCount() { return int(sizeof(sections) / sizeof(sections[0])); }

std::vector<int> modelCenterBeeps()
{
  std::vector<int> inputs;
  const int sticks = adcGetMaxInputs(ADC_INPUT_MAIN);
  const int pots = adcGetMaxInputs(ADC_INPUT_FLEX);
  for (int i = 0; i < sticks; ++i) inputs.push_back(i);
  for (int i = 0; i < pots; ++i)
    if (IS_POT_SLIDER_AVAILABLE(i) && !IS_POT_MULTIPOS(i)) inputs.push_back(sticks + i);
  return inputs;
}

const SettingSection& modelSection(int index)
{
  return sections[std::clamp(index, 0, modelSectionCount() - 1)];
}

int modelOutputFieldCount()
{
  return int(sizeof(outputFields) / sizeof(outputFields[0]));
}

const IndexedSettingField& modelOutputField(int index)
{
  return outputFields[std::clamp(index, 0, modelOutputFieldCount() - 1)];
}

int flightFieldCount()
{
  return int(sizeof(flightFields) / sizeof(flightFields[0]));
}

const IndexedSettingField& flightField(int index)
{
  return flightFields[std::clamp(index, 0, flightFieldCount() - 1)];
}

int gvarFieldCount()
{
  return int(sizeof(gvarFields) / sizeof(gvarFields[0]));
}

const IndexedSettingField& gvarField(int index)
{
  return gvarFields[std::clamp(index, 0, gvarFieldCount() - 1)];
}

}  // namespace v12
