/*
 * HelloRadio V12 radio-settings descriptors.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "radio_fields.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "edgetx.h"
#include "gui_common.h"
#include "hal/adc_driver.h"
#include "hal/audio_driver.h"
#include "hal/led_driver.h"
#include "hal/usb_driver.h"
#include "input_mapping.h"
#include "rtc.h"
#include "serial.h"
#include "storage/modelslist.h"
#include "strhelpers.h"
#include "tasks/mixer_task.h"
#include "telemetry/crossfire.h"

#if defined(ALL_LANGS)
void setLanguageFont(int index);
#endif

namespace v12 {
namespace {

constexpr const char* onOff[] = {"Off", "On"};
constexpr const char* beepModes[] = {"Quiet", "Alarms", "No keys", "All"};
constexpr const char* backlightModes[] = {"Off", "Keys", "Sticks", "Keys + sticks", "Always"};
constexpr const char* countries[] = {"USA", "Japan", "Europe"};
constexpr const char* ppmUnits[] = {"Percent", "Percent .1", "Microseconds"};
constexpr const char* usbModes[] = {"Ask", "Joystick", "Storage", "Serial"};
constexpr const char* stickModes[] = {"Mode 1", "Mode 2", "Mode 3", "Mode 4"};

std::string voiceName(int index)
{
#if defined(ALL_LANGS)
  return std::string(languagePacks[index]->id) + " / " + languagePacks[index]->name();
#else
  return languagePacks[index]->name;
#endif
}

std::string sourceName(int source) { return getSourceString(source); }

bool controlSourceAvailable(int source)
{
  return isSourceAvailableForBacklightOrVolume(std::abs(source));
}

#define FIELD(NAME, MIN, MAX, STEP, SUFFIX, CHOICES, READ, WRITE) \
  {NAME, MIN, MAX, STEP, SUFFIX, CHOICES, \
   []() -> int { return READ; }, \
   [](int value) { WRITE; storageDirty(EE_GENERAL); }}

const RadioField general[] = {
  {"Date and time", 0, 0, 1, "", nullptr, [] { return 0; }, nullptr, nullptr,
   [](int) {
     int parts[6];
     readRadioClock(parts);
     char value[24];
     snprintf(value, sizeof(value), "%04d-%02d-%02d   %02d:%02d",
              parts[0], parts[1], parts[2], parts[3], parts[4]);
     return std::string(value);
   }},
  FIELD("Splash duration", 0, 7, 1, "", nullptr,
        3 - g_eeGeneral.splashMode, g_eeGeneral.splashMode = 3 - value),
  FIELD("Startup sound", 0, 1, 1, "", onOff,
        !g_eeGeneral.dontPlayHello, g_eeGeneral.dontPlayHello = !value),
#if defined(ALL_LANGS)
  {"EdgeTX text language", 0, LANG_COUNT - 1, 1, "", nullptr,
   []() -> int { return getLanguageId(g_eeGeneral.uiLanguage); },
   [](int value) {
     memcpy(g_eeGeneral.uiLanguage, languagePacks[value]->id, 2);
     currentLangStrings = langStrings[value];
     setLanguageFont(value);
     storageDirty(EE_GENERAL);
   }, isTextLangAvail, voiceName, true},
#endif
  {"Stick mode", 0, 3, 1, "", stickModes,
   []() -> int { return g_eeGeneral.stickMode; },
   [](int value) {
     mixerTaskStop();
     g_eeGeneral.stickMode = value;
     storageDirty(EE_GENERAL);
     checkThrottleStick();
     mixerTaskStart();
   }},
  FIELD("Country code", 0, 2, 1, "", countries,
        g_eeGeneral.countryCode, g_eeGeneral.countryCode = value),
  FIELD("Imperial units", 0, 1, 1, "", onOff,
        g_eeGeneral.imperial, g_eeGeneral.imperial = value),
  FIELD("PPM units", PPM_PERCENT_PREC0, PPM_US, 1, "", ppmUnits,
        g_eeGeneral.ppmunit, g_eeGeneral.ppmunit = value),
  FIELD("Switch delay", 0, 1000, 10, " ms", nullptr,
        (g_eeGeneral.switchesDelay + 15) * 10,
        g_eeGeneral.switchesDelay = value / 10 - 15),
  FIELD("USB mode", USB_UNSELECTED_MODE, USB_MAX_MODE, 1, "", usbModes,
        g_eeGeneral.USBMode, g_eeGeneral.USBMode = value),
  FIELD("One log per day", 0, 1, 1, "", onOff,
        g_eeGeneral.oneLogPerDay, g_eeGeneral.oneLogPerDay = value),
  {"Default channel order", 0, inputMappingGetMaxChannelOrder() - 1, 1, "", nullptr,
   []() -> int { return g_eeGeneral.templateSetup; },
   [](int value) { g_eeGeneral.templateSetup = value; storageDirty(EE_GENERAL); }, nullptr,
   [](int value) {
     std::string order;
     for (int i = 0; i < adcGetMaxInputs(ADC_INPUT_MAIN); ++i)
       order += getAnalogShortLabel(inputMappingChannelOrder(value, i));
     return order;
   }, true},
#if defined(PWR_BUTTON_PRESS) && !defined(PWR_BUTTON_MANAGED)
  {"Power-off delay", 0, 4, 1, "", nullptr,
   []() { return pwrDelayFromYaml(g_eeGeneral.pwrOffSpeed); },
   [](int value) { g_eeGeneral.pwrOffSpeed = pwrDelayToYaml(value); storageDirty(EE_GENERAL); }, nullptr,
   [](int value) { return getStringAtIndex(STR_PWR_OFF_DELAYS, value); }, true},
#endif
#if defined(PWR_BUTTON_PRESS)
  FIELD("Automatic power-off", 0, 255, 1, " min", nullptr,
        g_eeGeneral.pwrOffIfInactive, g_eeGeneral.pwrOffIfInactive = value),
#endif
#if defined(HAPTIC)
  FIELD("Power haptic", 0, 1, 1, "", onOff,
        !g_eeGeneral.disablePwrOnOffHaptic, g_eeGeneral.disablePwrOnOffHaptic = !value),
#endif
  {"Time zone", minTimezone(), maxTimezone(), 1, "", nullptr,
   []() -> int { return timezoneIndex(g_eeGeneral.timezone, g_eeGeneral.timezoneMinutes); },
   [](int value) {
     g_eeGeneral.timezone = timezoneHour(value);
     g_eeGeneral.timezoneMinutes = timezoneMinute(value);
     storageDirty(EE_GENERAL);
   }, nullptr, [](int value) { return timezoneDisplay(value); }, true},
  FIELD("GPS adjusts clock", 0, 1, 1, "", onOff, g_eeGeneral.adjustRTC, g_eeGeneral.adjustRTC = value),
  {"GPS coordinates", 0, 1, 1, "", nullptr,
   []() -> int { return g_eeGeneral.gpsFormat; },
   [](int value) { g_eeGeneral.gpsFormat = value; storageDirty(EE_GENERAL); }, nullptr,
   [](int value) { return getStringAtIndex(STR_GPSFORMAT, value); }},
  FIELD("Quick model selection", 0, 1, 1, "", onOff,
        g_eeGeneral.modelQuickSelect, g_eeGeneral.modelQuickSelect = value),
  {"Single-label filter", 0, 1, 1, "", onOff,
   []() -> int { return g_eeGeneral.labelSingleSelect; },
   [](int value) {
     g_eeGeneral.labelSingleSelect = value;
     modelCellManager.clearFilter();
     storageDirty(EE_GENERAL);
   }},
  FIELD("Match any label", 0, 1, 1, "", onOff,
        g_eeGeneral.labelMultiMode, g_eeGeneral.labelMultiMode = value),
  FIELD("Include favorites in any match", 0, 1, 1, "", onOff,
        g_eeGeneral.favMultiMode, g_eeGeneral.favMultiMode = value),
};

const RadioField menuVisibility[] = {
  FIELD("Show appearance", 0, 1, 1, "", onOff, !g_eeGeneral.radioThemesDisabled, g_eeGeneral.radioThemesDisabled = !value),
  FIELD("Show global functions", 0, 1, 1, "", onOff, !g_eeGeneral.radioGFDisabled, g_eeGeneral.radioGFDisabled = !value),
  FIELD("Show radio trainer", 0, 1, 1, "", onOff, !g_eeGeneral.radioTrainerDisabled, g_eeGeneral.radioTrainerDisabled = !value),
#if defined(HELI)
  FIELD("Show helicopter", 0, 1, 1, "", onOff, !g_eeGeneral.modelHeliDisabled, g_eeGeneral.modelHeliDisabled = !value),
#endif
  FIELD("Show flight modes", 0, 1, 1, "", onOff, !g_eeGeneral.modelFMDisabled, g_eeGeneral.modelFMDisabled = !value),
  FIELD("Show global variables", 0, 1, 1, "", onOff, !g_eeGeneral.modelGVDisabled, g_eeGeneral.modelGVDisabled = !value),
  FIELD("Show curves", 0, 1, 1, "", onOff, !g_eeGeneral.modelCurvesDisabled, g_eeGeneral.modelCurvesDisabled = !value),
  FIELD("Show logical switches", 0, 1, 1, "", onOff, !g_eeGeneral.modelLSDisabled, g_eeGeneral.modelLSDisabled = !value),
  FIELD("Show special functions", 0, 1, 1, "", onOff, !g_eeGeneral.modelSFDisabled, g_eeGeneral.modelSFDisabled = !value),
#if defined(LUA_MODEL_SCRIPTS)
  FIELD("Show mixer scripts", 0, 1, 1, "", onOff, !g_eeGeneral.modelCustomScriptsDisabled, g_eeGeneral.modelCustomScriptsDisabled = !value),
#endif
  FIELD("Show telemetry setup", 0, 1, 1, "", onOff, !g_eeGeneral.modelTelemetryDisabled, g_eeGeneral.modelTelemetryDisabled = !value),
};

const RadioField audio[] = {
  FIELD("Main volume", -VOLUME_LEVEL_DEF,
        VOLUME_LEVEL_MAX - VOLUME_LEVEL_DEF, 1, "", nullptr,
        g_eeGeneral.speakerVolume, g_eeGeneral.speakerVolume = value),
  FIELD("Background volume", -2, 2, 1, "", nullptr,
        g_eeGeneral.backgroundVolume, g_eeGeneral.backgroundVolume = value),
  {"Volume control source", -MIXSRC_LAST_SWITCH, MIXSRC_LAST_SWITCH, 1, "", nullptr,
   []() -> int { return g_eeGeneral.volumeSrc; },
   [](int value) { g_eeGeneral.volumeSrc = value; storageDirty(EE_GENERAL); }, controlSourceAvailable, sourceName, true, ControlChoice::Source},
};

const RadioField beep[] = {
  FIELD("Beep mode", e_mode_quiet, e_mode_all, 1, "", beepModes,
        g_eeGeneral.beepMode, g_eeGeneral.beepMode = value),
  FIELD("Beep volume", -2, 2, 1, "", nullptr,
        g_eeGeneral.beepVolume, g_eeGeneral.beepVolume = value),
  FIELD("Beep length", -2, 2, 1, "", nullptr,
        g_eeGeneral.beepLength, g_eeGeneral.beepLength = value),
  FIELD("Beep pitch", 0, 300, 15, " Hz", nullptr,
        15 * g_eeGeneral.speakerPitch,
        g_eeGeneral.speakerPitch = value / 15),
};

const RadioField vario[] = {
  FIELD("Vario volume", -2, 2, 1, "", nullptr,
        g_eeGeneral.varioVolume, g_eeGeneral.varioVolume = value),
#if defined(VARIO)
  FIELD("Vario pitch at zero", VARIO_FREQUENCY_ZERO - 400, VARIO_FREQUENCY_ZERO + 400, 10, " Hz", nullptr,
        VARIO_FREQUENCY_ZERO + g_eeGeneral.varioPitch * 10,
        g_eeGeneral.varioPitch = (value - VARIO_FREQUENCY_ZERO) / 10),
  FIELD("Vario pitch at max", 900, 2500, 10, " Hz", nullptr,
        VARIO_FREQUENCY_ZERO + VARIO_FREQUENCY_RANGE + (g_eeGeneral.varioPitch + g_eeGeneral.varioRange) * 10,
        g_eeGeneral.varioRange = (value - VARIO_FREQUENCY_ZERO - VARIO_FREQUENCY_RANGE) / 10 - g_eeGeneral.varioPitch),
  FIELD("Vario repeat at zero", 200, 1000, 10, " ms", nullptr,
        VARIO_REPEAT_ZERO + g_eeGeneral.varioRepeat * 10,
        g_eeGeneral.varioRepeat = (value - VARIO_REPEAT_ZERO) / 10),
#endif
};

const RadioField haptic[] = {
  FIELD("Haptic mode", e_mode_quiet, e_mode_all, 1, "", beepModes,
        g_eeGeneral.hapticMode, g_eeGeneral.hapticMode = value),
  FIELD("Haptic length", -2, 2, 1, "", nullptr,
        g_eeGeneral.hapticLength, g_eeGeneral.hapticLength = value),
  FIELD("Haptic strength", -2, 2, 1, "", nullptr,
        g_eeGeneral.hapticStrength, g_eeGeneral.hapticStrength = value),
};

const RadioField voice[] = {
  FIELD("Voice volume", -2, 2, 1, "", nullptr,
        g_eeGeneral.wavVolume, g_eeGeneral.wavVolume = value),
  {"Voice language", 0, LANG_COUNT - 1, 1, "", nullptr,
   []() -> int { return currentLanguagePackIdx; },
   [](int value) {
     currentLanguagePackIdx = value;
     currentLanguagePack = languagePacks[value];
     memcpy(g_eeGeneral.ttsLanguage, currentLanguagePack->id, 2);
     referenceSystemAudioFiles();
     storageDirty(EE_GENERAL);
   }, nullptr, voiceName, true},
};

const RadioField display[] = {
  FIELD("Flash on alarm", 0, 1, 1, "", onOff,
        g_eeGeneral.alarmsFlash, g_eeGeneral.alarmsFlash = value),
};

const RadioField backlight[] = {
  FIELD("Backlight mode", e_backlight_mode_off, e_backlight_mode_on,
        1, "", backlightModes,
        g_eeGeneral.backlightMode, g_eeGeneral.backlightMode = value),
  FIELD("Backlight timeout", 5, 600, 5, " s", nullptr,
        g_eeGeneral.lightAutoOff * 5,
        g_eeGeneral.lightAutoOff = value / 5),
  FIELD("Backlight on", BACKLIGHT_LEVEL_MIN, BACKLIGHT_LEVEL_MAX,
        1, "%", nullptr,
        BACKLIGHT_LEVEL_MAX - g_eeGeneral.backlightBright,
        g_eeGeneral.backlightBright = BACKLIGHT_LEVEL_MAX - value),
  FIELD("Backlight off", BACKLIGHT_LEVEL_MIN, BACKLIGHT_LEVEL_MAX,
        1, "%", nullptr,
        g_eeGeneral.blOffBright, g_eeGeneral.blOffBright = value),
  FIELD("Keys backlight", 0, 1, 1, "", onOff,
        g_eeGeneral.keysBacklight, g_eeGeneral.keysBacklight = value),
  {"Backlight control source", -MIXSRC_LAST_SWITCH, MIXSRC_LAST_SWITCH, 1, "", nullptr,
   []() -> int { return g_eeGeneral.backlightSrc; },
   [](int value) { g_eeGeneral.backlightSrc = value; storageDirty(EE_GENERAL); }, controlSourceAvailable, sourceName, true, ControlChoice::Source},
};

#if defined(STATUS_LED_PWM) || defined(STATUS_LED_COLORS)
const RadioField statusLed[] = {
#if defined(STATUS_LED_PWM)
  FIELD("Status LED brightness", 5, STATUS_LED_BRIGHT_MAX, 5, "%", nullptr,
        STATUS_LED_BRIGHT_MAX - g_eeGeneral.statusLedDim,
        g_eeGeneral.statusLedDim = STATUS_LED_BRIGHT_MAX - value),
  {"Status LED source", -MIXSRC_LAST_SWITCH, MIXSRC_LAST_SWITCH, 1, "", nullptr,
   []() -> int { return g_eeGeneral.statusLedSrc; },
   [](int value) { g_eeGeneral.statusLedSrc = value; storageDirty(EE_GENERAL); }, controlSourceAvailable, sourceName, true, ControlChoice::Source},
#endif
#if defined(STATUS_LED_COLORS)
  {"Error LED colour", STATUS_LED_COLOR_RED, STATUS_LED_COLOR_BLUE, 1, "", nullptr,
   []() -> int { return statusLedPhaseColor(STATUS_LED_PHASE_ERROR); },
   [](int value) { g_eeGeneral.statusLedError = value; storageDirty(EE_GENERAL); }, statusLedColorAvailable,
   [](int value) { return getStringAtIndex(STR_STATUS_LED_COLORS, value - STATUS_LED_COLOR_RED); }, true},
  {"Ready LED colour", STATUS_LED_COLOR_RED, STATUS_LED_COLOR_BLUE, 1, "", nullptr,
   []() -> int { return statusLedPhaseColor(STATUS_LED_PHASE_READY); },
   [](int value) { g_eeGeneral.statusLedReady = value; storageDirty(EE_GENERAL); }, statusLedColorAvailable,
   [](int value) { return getStringAtIndex(STR_STATUS_LED_COLORS, value - STATUS_LED_COLOR_RED); }, true},
  {"Transmit LED colour", STATUS_LED_COLOR_RED, STATUS_LED_COLOR_BLUE, 1, "", nullptr,
   []() -> int { return statusLedPhaseColor(STATUS_LED_PHASE_EMIT); },
   [](int value) { g_eeGeneral.statusLedEmit = value; storageDirty(EE_GENERAL); }, statusLedColorAvailable,
   [](int value) { return getStringAtIndex(STR_STATUS_LED_COLORS, value - STATUS_LED_COLOR_RED); }, true},
#endif
};

#endif

const RadioField warnings[] = {
  {"Battery warning", 30, 120, 1, "", nullptr,
   []() -> int { return g_eeGeneral.vBatWarn; },
   [](int value) { g_eeGeneral.vBatWarn = value; storageDirty(EE_GENERAL); },
   nullptr, [](int value) {
     return std::to_string(value / 10) + "." + std::to_string(value % 10) + " V";
   }},
  FIELD("Inactivity alarm", 0, 250, 1, " min", nullptr,
        g_eeGeneral.inactivityTimer, g_eeGeneral.inactivityTimer = value),
  FIELD("Alarm warning", 0, 1, 1, "", onOff,
        !g_eeGeneral.disableAlarmWarning,
        g_eeGeneral.disableAlarmWarning = !value),
  FIELD("Receiver shutdown", 0, 1, 1, "", onOff,
        !g_eeGeneral.disableRssiPoweroffAlarm,
        g_eeGeneral.disableRssiPoweroffAlarm = !value),
  FIELD("Trainer shutdown", 0, 1, 1, "", onOff,
        !g_eeGeneral.disableTrainerPoweroffAlarm,
        g_eeGeneral.disableTrainerPoweroffAlarm = !value),
  FIELD("Memory warning", 0, 1, 1, "", onOff,
        !g_eeGeneral.disableMemoryWarning,
        g_eeGeneral.disableMemoryWarning = !value),
  FIELD("RTC warning", 0, 1, 1, "", onOff,
        !g_eeGeneral.disableRtcWarning,
        g_eeGeneral.disableRtcWarning = !value),
};

const RadioField hardware[] = {
  {"Battery min", 30, 130, 1, " dV", nullptr,
   []() { return g_eeGeneral.vBatMin + 90; },
   [](int value) {
     g_eeGeneral.vBatMin = std::min(value, g_eeGeneral.vBatMax + 119) - 90;
     storageDirty(EE_GENERAL);
   },
   [](int value) { return value < g_eeGeneral.vBatMax + 120; }},
  {"Battery max", 60, 160, 1, " dV", nullptr,
   []() { return g_eeGeneral.vBatMax + 120; },
   [](int value) {
     g_eeGeneral.vBatMax = std::max(value, g_eeGeneral.vBatMin + 91) - 120;
     storageDirty(EE_GENERAL);
   },
   [](int value) { return value > g_eeGeneral.vBatMin + 90; }},
  FIELD("Battery calibration", -127, 127, 1, "", nullptr,
        g_eeGeneral.txVoltageCalibration,
        g_eeGeneral.txVoltageCalibration = value),
  FIELD("ADC jitter filter", 0, 1, 1, "", onOff,
        !g_eeGeneral.noJitterFilter, g_eeGeneral.noJitterFilter = !value),
#if defined(AUDIO_MUTE_GPIO)
  FIELD("Audio mute", 0, 1, 1, "", onOff, g_eeGeneral.audioMuteEnable, g_eeGeneral.audioMuteEnable = value),
#endif
  FIELD("Rotary mode", ROTARY_ENCODER_MODE_NORMAL,
        ROTARY_ENCODER_MODE_INVERT_BOTH, 1, "", nullptr,
        g_eeGeneral.rotEncMode, g_eeGeneral.rotEncMode = value),
#if defined(AUX_SERIAL)
  {"AUX serial mode", 0, UART_MODE_MAX, 1, "", nullptr,
   []() -> int { return serialGetMode(SP_AUX1); },
   [](int value) { serialSetMode(SP_AUX1, value); serialInit(SP_AUX1, value); storageDirty(EE_GENERAL); },
   [](int value) { return isSerialModeAvailable(SP_AUX1, value); },
   [](int value) { return getStringAtIndex(STR_AUX_SERIAL_MODES, value); }, true},
#endif
#if defined(USB_SERIAL)
  {"USB serial mode", 0, UART_MODE_MAX, 1, "", nullptr,
   []() -> int { return serialGetMode(SP_VCP); },
   [](int value) { serialSetMode(SP_VCP, value); serialInit(SP_VCP, value); storageDirty(EE_GENERAL); },
   [](int value) { return isSerialModeAvailable(SP_VCP, value); },
   [](int value) { return getStringAtIndex(STR_AUX_SERIAL_MODES, value); }, true},
#endif
};

#if (defined(CROSSFIRE) && defined(INTERNAL_MODULE_CRSF)) || \
    defined(HARDWARE_INTERNAL_MODULE) || defined(EXTERNAL_ANTENNA)
#define V12_RADIO_INTERNAL_RF_GROUP
const RadioField internalRf[] = {
#if defined(HARDWARE_INTERNAL_MODULE)
  {"Internal RF type", MODULE_TYPE_NONE, MODULE_TYPE_COUNT - 1, 1, "", nullptr,
   []() -> int { return g_eeGeneral.internalModule; },
   [](int value) {
     if (g_eeGeneral.internalModule == value) return;
     if (g_model.moduleData[INTERNAL_MODULE].type != value) {
       memclear(&g_model.moduleData[INTERNAL_MODULE], sizeof(ModuleData));
       storageDirty(EE_MODEL);
     }
     g_eeGeneral.internalModule = value;
     storageDirty(EE_GENERAL);
   }, isInternalModuleSupported,
   [](int value) { return getStringAtIndex(STR_MODULE_PROTOCOLS, value); }, true},
#endif
#if defined(CROSSFIRE) && defined(INTERNAL_MODULE_CRSF)
  {"Internal CRSF baud rate", 0, CROSSFIRE_MAX_INTERNAL_BAUDRATE, 1, "", nullptr,
   []() -> int { return CROSSFIRE_STORE_TO_INDEX(g_eeGeneral.internalModuleBaudrate); },
   [](int value) {
     g_eeGeneral.internalModuleBaudrate = CROSSFIRE_INDEX_TO_STORE(value);
     restartModule(INTERNAL_MODULE);
     storageDirty(EE_GENERAL);
   }, nullptr, [](int value) { return getStringAtIndex(STR_CRSF_BAUDRATE, value); }, true},
#endif
#if defined(EXTERNAL_ANTENNA)
  {"Internal RF antenna", ANTENNA_MODE_INTERNAL, ANTENNA_MODE_EXTERNAL, 1, "", nullptr,
   []() -> int { return g_eeGeneral.antennaMode; },
   [](int value) {
     setAntennaModeWithConfirm(value, EE_GENERAL,
                               [](int8_t mode) { g_eeGeneral.antennaMode = mode; });
   }, nullptr, [](int value) { return getStringAtIndex(STR_ANTENNA_MODES, value - ANTENNA_MODE_INTERNAL); },
   true},
#endif
};
#endif

#undef FIELD

template <size_t N>
constexpr RadioGroup group(const RadioField (&fields)[N], const char* heading = nullptr,
                           RadioFold fold = RadioFold::None)
{
  return {fields, int(N), heading, fold};
}

constexpr RadioGroup generalGroups[] = {
  group(general), group(menuVisibility, "Show menu items", RadioFold::MenuVisibility),
};
constexpr RadioGroup audioGroups[] = {
  group(audio), group(beep, "Beep"), group(vario, "Vario"), group(haptic, "Haptic"), group(voice, "Voice"),
};
constexpr RadioGroup displayGroups[] = {
  group(display), group(backlight, "Backlight"),
#if defined(STATUS_LED_PWM) || defined(STATUS_LED_COLORS)
  group(statusLed, "Status LED"),
#endif
};
constexpr RadioGroup warningGroups[] = {group(warnings)};
constexpr RadioGroup hardwareGroups[] = {
  group(hardware),
#if defined(V12_RADIO_INTERNAL_RF_GROUP)
  group(internalRf, "Internal RF", RadioFold::InternalRf),
#undef V12_RADIO_INTERNAL_RF_GROUP
#endif
};

const RadioSection sections[] = {
  {"GENERAL", generalGroups, int(std::size(generalGroups))},
  {"AUDIO", audioGroups, int(std::size(audioGroups))},
  {"DISPLAY", displayGroups, int(std::size(displayGroups))},
  {"WARNINGS", warningGroups, int(std::size(warningGroups))},
  {"HARDWARE", hardwareGroups, int(std::size(hardwareGroups))},
};
static_assert(sizeof(sections) / sizeof(sections[0]) == static_cast<int>(RadioPage::Count));

}  // namespace

const RadioSection& radioSection(RadioPage page)
{
  return sections[static_cast<int>(page)];
}

RadioBatteryRange radioBatteryRange()
{
  return {hardware[0].read(), hardware[1].read(), g_eeGeneral.vBatWarn};
}

int radioClockDays(int year, int month)
{
  static const int days[] = {31, 28, 31, 30, 31, 30,
                             31, 31, 30, 31, 30, 31};
  month = std::clamp(month, 1, 12);
  return month == 2 && year % 4 == 0 &&
         (year % 100 != 0 || year % 400 == 0) ? 29 : days[month - 1];
}

int radioClockFirstWeekday(int year, int month)
{
  gtm first{};
  first.tm_year = year - TM_YEAR_BASE;
  first.tm_mon = month - 1;
  first.tm_mday = 1;
  gmktime(&first);
  return (first.tm_wday + 6) % 7;
}

void readRadioClock(int parts[6])
{
  struct gtm time;
  gettime(&time);
  parts[0] = TM_YEAR_BASE + time.tm_year;
  parts[1] = time.tm_mon + 1;
  parts[2] = time.tm_mday;
  parts[3] = time.tm_hour;
  parts[4] = time.tm_min;
  parts[5] = time.tm_sec;
}

void writeRadioClock(const int parts[6])
{
  struct gtm time;
  gettime(&time);
  time.tm_year = parts[0] - TM_YEAR_BASE;
  time.tm_mon = parts[1] - 1;
  time.tm_mday = std::min(parts[2], radioClockDays(parts[0], parts[1]));
  time.tm_hour = parts[3];
  time.tm_min = parts[4];
  time.tm_sec = parts[5];
  SET_LOAD_DATETIME(&time);
}

}  // namespace v12
