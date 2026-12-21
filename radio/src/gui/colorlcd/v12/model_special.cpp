/* HelloRadio V12 special-function data adapter. GPLv2 or later. */
#include "model_special.h"

#include <algorithm>
#include <cstring>

#include "edgetx.h"
#include "gui/gui_common.h"
#include "strhelpers.h"
#include "hal/adc_driver.h"
#include "telemetry/telemetry.h"
#include "lua/lua_api.h"

namespace v12 {
namespace {

CustomFunctionData* function(SpecialSlot slot)
{
  return slot.global ? &g_eeGeneral.customFn[slot.index] : &g_model.customFn[slot.index];
}

}  // namespace

std::vector<SpecialField> specialFields(SpecialSlot slot)
{
  int func = CFN_FUNC(function(slot));
  const bool scriptRepeat = func == FUNC_PLAY_SCRIPT || func == FUNC_RGB_LED;
  std::vector<SpecialField> fields = {
      {SpecialKey::Switch, SpecialKind::Switch, "Switch", SWSRC_FIRST, SWSRC_LAST},
      {SpecialKey::Function, SpecialKind::Function, "Function", 0, FUNC_MAX - 1}};
  auto add = [&](SpecialKey key, SpecialKind kind, const char* name,
                 int low, int high) {
    fields.push_back({key, kind, name, low, high});
  };
  switch (func) {
    case FUNC_OVERRIDE_CHANNEL:
      add(SpecialKey::Channel, SpecialKind::Choice, "Channel", 0,
          MAX_OUTPUT_CHANNELS - 1);
      add(SpecialKey::Value, SpecialKind::Number, "Value",
          g_model.extendedLimits ? -LIMIT_EXT_PERCENT : -LIMIT_STD_PERCENT,
          g_model.extendedLimits ? LIMIT_EXT_PERCENT : LIMIT_STD_PERCENT);
      break;
    case FUNC_TRAINER:
      add(SpecialKey::Channel, SpecialKind::Choice, "Control", 0,
          adcGetMaxInputs(ADC_INPUT_MAIN) + 1);
      break;
    case FUNC_RESET:
      add(SpecialKey::Reset, SpecialKind::Choice, "Reset", 0,
          slot.global ? FUNC_RESET_PARAM_FIRST_TELEM - 1 :
                        FUNC_RESET_PARAM_FIRST_TELEM + lastUsedTelemetryIndex());
      break;
    case FUNC_VOLUME:
    case FUNC_BACKLIGHT:
      add(SpecialKey::Source, SpecialKind::Source, "Source", 0,
          MIXSRC_LAST_CH);
      break;
    case FUNC_PLAY_VALUE:
      add(SpecialKey::Source, SpecialKind::Source, "Source", 0,
          MIXSRC_LAST_TELEM);
      break;
    case FUNC_PLAY_SOUND:
      add(SpecialKey::Sound, SpecialKind::Choice, "Sound", 0,
          AU_SPECIAL_SOUND_LAST - AU_SPECIAL_SOUND_FIRST - 1);
      break;
    case FUNC_PLAY_TRACK:
    case FUNC_BACKGND_MUSIC:
    case FUNC_PLAY_SCRIPT:
    case FUNC_RGB_LED:
      add(SpecialKey::File, SpecialKind::File, "File", 0, 0);
      break;
    case FUNC_SET_TIMER:
      add(SpecialKey::Timer, SpecialKind::Choice, "Timer", 0, MAX_TIMERS - 1);
      add(SpecialKey::Value, SpecialKind::Number, "Seconds", 0, 9 * 3600 - 1);
      break;
    case FUNC_SET_FAILSAFE:
      add(SpecialKey::Module, SpecialKind::Choice, "Module", 0,
          NUM_MODULES - 1);
      break;
    case FUNC_HAPTIC:
      add(SpecialKey::Value, SpecialKind::Number, "Value", 0, 3);
      break;
    case FUNC_LOGS:
      add(SpecialKey::Value, SpecialKind::Number, "Interval", 1, 255);
      break;
    case FUNC_SET_SCREEN:
      add(SpecialKey::Value, SpecialKind::Number, "Screen", 1, MAX_CUSTOM_SCREENS);
      break;
    case FUNC_ADJUST_GVAR:
      add(SpecialKey::GVar, SpecialKind::Choice, "Global variable", 0,
          MAX_GVARS - 1);
      add(SpecialKey::GVarMode, SpecialKind::Choice, "Mode",
          FUNC_ADJUST_GVAR_CONSTANT, FUNC_ADJUST_GVAR_INCDEC);
      if (CFN_GVAR_MODE(function(slot)) == FUNC_ADJUST_GVAR_SOURCE ||
          CFN_GVAR_MODE(function(slot)) == FUNC_ADJUST_GVAR_SOURCERAW)
        add(SpecialKey::Source, SpecialKind::Source, "Source", 0,
            MIXSRC_LAST_CH);
      else if (CFN_GVAR_MODE(function(slot)) == FUNC_ADJUST_GVAR_GVAR)
        add(SpecialKey::Source, SpecialKind::Choice, "Source GV", 0,
            MAX_GVARS - 1);
      else
        add(SpecialKey::Value, SpecialKind::Number, "Value",
            -GVAR_MAX, GVAR_MAX);
      break;
#if defined(FUNCTION_SWITCHES)
    case FUNC_PUSH_CUST_SWITCH:
      add(SpecialKey::FunctionSwitch, SpecialKind::Choice, "Switch", 0,
          switchGetMaxSwitches() - 1);
      add(SpecialKey::Value, SpecialKind::Number, "Duration",
          0, 255);
      break;
#endif
    default:
      break;
  }
  if (HAS_REPEAT_PARAM(func))
    add(SpecialKey::Repeat, scriptRepeat ? SpecialKind::Choice : SpecialKind::Number,
        "Repeat", scriptRepeat ? 0 : -1, scriptRepeat ? 1 : 60 / CFN_PLAY_REPEAT_MUL);
  add(SpecialKey::Active, SpecialKind::Toggle, "Enabled", 0, 1);
  return fields;
}

std::vector<int> specialChoices(bool global, const SpecialField& field)
{
  std::vector<int> result;
  for (int value = field.minimum; value <= field.maximum; ++value) {
    if (field.kind == SpecialKind::Function &&
        !isAssignableFunctionAvailable(value, !global)) continue;
    if (field.kind == SpecialKind::Switch && value != 0 &&
        !isSwitchAvailable(value, global ? GeneralCustomFunctionsContext :
                                          ModelCustomFunctionsContext)) continue;
    if (field.kind == SpecialKind::Source && value != 0 &&
        !isSourceAvailable(value)) continue;
    if (field.key == SpecialKey::Reset &&
        !(global ? isSourceAvailableInGlobalResetSpecialFunction(value) :
                   isSourceAvailableInResetSpecialFunction(value))) continue;
    if (field.key == SpecialKey::Timer &&
        !isTimerSourceAvailable(value)) continue;
#if defined(FUNCTION_SWITCHES)
    if (field.key == SpecialKey::FunctionSwitch &&
        switchGetSwitchFromCustomIdx(value) >= switchGetMaxSwitches()) continue;
#endif
    result.push_back(value);
  }
  return result;
}

int specialRead(SpecialSlot slot, SpecialKey key)
{
  auto* cfn = function(slot);
  switch (key) {
    case SpecialKey::Switch: return CFN_SWITCH(cfn);
    case SpecialKey::Function: return CFN_FUNC(cfn);
    case SpecialKey::Channel:
    case SpecialKey::Timer:
    case SpecialKey::GVar: return CFN_CH_INDEX(cfn);
    case SpecialKey::FunctionSwitch: return CFN_CS_INDEX(cfn);
    case SpecialKey::GVarMode: return CFN_GVAR_MODE(cfn);
    case SpecialKey::Value:
    case SpecialKey::Source:
    case SpecialKey::Module:
    case SpecialKey::Reset:
    case SpecialKey::Sound: return CFN_PARAM(cfn);
    case SpecialKey::Repeat: return CFN_PLAY_REPEAT(cfn);
    case SpecialKey::Active: return CFN_ACTIVE(cfn);
    case SpecialKey::File: return 0;
  }
  return 0;
}

void specialWrite(SpecialSlot slot, SpecialKey key, int value)
{
  auto* cfn = function(slot);
  switch (key) {
    case SpecialKey::Switch: CFN_SWITCH(cfn) = value; break;
    case SpecialKey::Function:
      CFN_FUNC(cfn) = value;
      CFN_RESET(cfn);
      CFN_PLAY_REPEAT(cfn) = 0;
      break;
    case SpecialKey::Channel:
    case SpecialKey::Timer:
    case SpecialKey::GVar: CFN_CH_INDEX(cfn) = value; break;
    case SpecialKey::FunctionSwitch: CFN_CS_INDEX(cfn) = value; break;
    case SpecialKey::GVarMode:
      CFN_GVAR_MODE(cfn) = value;
      CFN_PARAM(cfn) = 0;
      break;
    case SpecialKey::Value:
    case SpecialKey::Source:
    case SpecialKey::Module:
    case SpecialKey::Reset:
    case SpecialKey::Sound: CFN_PARAM(cfn) = value; break;
    case SpecialKey::Repeat: CFN_PLAY_REPEAT(cfn) = value; break;
    case SpecialKey::Active: CFN_ACTIVE(cfn) = value; break;
    case SpecialKey::File: break;
  }
  storageDirty(slot.global ? EE_GENERAL : EE_MODEL);
  if ((key == SpecialKey::Active || key == SpecialKey::Function) &&
      (CFN_FUNC(cfn) == FUNC_PLAY_SCRIPT || CFN_FUNC(cfn) == FUNC_RGB_LED))
    LUA_LOAD_MODEL_SCRIPTS();
}

std::string specialFieldText(SpecialSlot slot, const SpecialField& field)
{
  return specialValueText(slot, field, specialRead(slot, field.key));
}

std::string specialParameters(SpecialSlot slot)
{
  std::string text;
  const int func = CFN_FUNC(function(slot));
  for (const auto& field : specialFields(slot)) {
    switch (field.key) {
      case SpecialKey::Switch: case SpecialKey::Function: case SpecialKey::Active:
        continue;
      case SpecialKey::GVarMode:
        text += specialRead(slot, field.key) == FUNC_ADJUST_GVAR_INCDEC ? " +=" : " =";
        continue;
      case SpecialKey::Repeat:
        if (!text.empty()) text += " /";
        break;
      default:
        break;
    }
    if (!text.empty()) text += ' ';
    if (field.key == SpecialKey::Value && func == FUNC_SET_TIMER) text += "= ";
    text += specialFieldText(slot, field);
    if (field.key == SpecialKey::Value && func == FUNC_SET_TIMER) text += 's';
    if (field.key == SpecialKey::Value && func == FUNC_OVERRIDE_CHANNEL) text += '%';
  }
  return text;
}

std::string specialValueText(SpecialSlot slot, const SpecialField& field, int value)
{
  auto* cfn = function(slot);
  switch (field.key) {
    case SpecialKey::Switch: return getSwitchPositionName(value);
    case SpecialKey::Function: return funcGetLabel(value);
    case SpecialKey::Active: return value ? "ON" : "OFF";
    case SpecialKey::File: return specialFileName(slot);
    case SpecialKey::Channel:
      if (CFN_FUNC(cfn) == FUNC_TRAINER)
        return value == 0 ? "Sticks" :
               value == adcGetMaxInputs(ADC_INPUT_MAIN) + 1 ? "Channels" :
               getMainControlLabel(value - 1);
      return std::string("CH") + std::to_string(value + 1);
    case SpecialKey::FunctionSwitch:
#if defined(FUNCTION_SWITCHES)
      if (const auto index = switchGetSwitchFromCustomIdx(value); index < switchGetMaxSwitches())
        return switchGetDefaultName(index);
#endif
      return "Unavailable";
    case SpecialKey::Timer: return std::string("Timer ") + std::to_string(value + 1);
    case SpecialKey::Module: return value == 0 ? "Internal" : "External";
    case SpecialKey::Reset:
      if (value < FUNC_RESET_PARAM_FIRST_TELEM) return STR_VFSWRESET[value];
      return std::string(g_model.telemetrySensors[value -
          FUNC_RESET_PARAM_FIRST_TELEM].label, TELEM_LABEL_LEN);
    case SpecialKey::Sound: return std::string("Sound ") + std::to_string(value + 1);
    case SpecialKey::GVar: return std::string("GV") + std::to_string(value + 1);
    case SpecialKey::GVarMode: {
      static const char* modes[] = {"Constant", "Source", "Raw source",
                                     "Global var", "Increment"};
      return modes[std::clamp(value, 0, 4)];
    }
    case SpecialKey::Source:
      return CFN_FUNC(cfn) == FUNC_ADJUST_GVAR &&
             CFN_GVAR_MODE(cfn) == FUNC_ADJUST_GVAR_GVAR ?
             std::string("GV") + std::to_string(value + 1) :
             getSourceString(value);
    case SpecialKey::Repeat:
      if (CFN_FUNC(cfn) == FUNC_PLAY_SCRIPT || CFN_FUNC(cfn) == FUNC_RGB_LED)
        return value ? "Once" : "While on";
      return value == -1 ? "Once, no start" :
             value == 0 ? "Once" : std::to_string(value * CFN_PLAY_REPEAT_MUL) + " s";
    case SpecialKey::Value:
      return std::to_string(value);
  }
  return "";
}

std::string specialFileName(SpecialSlot slot)
{
  auto* cfn = function(slot);
  return std::string(cfn->play.name,
                     strnlen(cfn->play.name, sizeof(cfn->play.name)));
}

std::string specialFileDirectory(SpecialSlot slot)
{
  switch (CFN_FUNC(function(slot))) {
    case FUNC_PLAY_SCRIPT: return SCRIPTS_FUNCS_PATH;
    case FUNC_RGB_LED: return SCRIPTS_RGB_PATH;
    default:
      return std::string(SOUNDS_PATH, SOUNDS_PATH_LNG_OFS) +
             std::string(currentLanguagePack->id, 2);
  }
}

const char* specialFileExtensions(SpecialSlot slot)
{
  const auto func = CFN_FUNC(function(slot));
  return func == FUNC_PLAY_SCRIPT || func == FUNC_RGB_LED ? SCRIPTS_EXT : SOUNDS_EXT;
}

size_t specialFileNameLimit(SpecialSlot slot)
{
  return sizeof(function(slot)->play.name);
}

void specialSetFileName(SpecialSlot slot, const std::string& value)
{
  auto* cfn = function(slot);
  memset(cfn->play.name, 0, sizeof(cfn->play.name));
  memcpy(cfn->play.name, value.data(),
         std::min(value.size(), sizeof(cfn->play.name)));
  storageDirty(slot.global ? EE_GENERAL : EE_MODEL);
  LUA_LOAD_MODEL_SCRIPTS();
}

void specialClear(SpecialSlot slot)
{
  memset(function(slot), 0, sizeof(CustomFunctionData));
  storageDirty(slot.global ? EE_GENERAL : EE_MODEL);
  LUA_LOAD_MODEL_SCRIPTS();
}

std::vector<uint8_t> specialSnapshot(SpecialSlot slot)
{
  const auto* cfn = function(slot);
  const auto* bytes = reinterpret_cast<const uint8_t*>(cfn);
  return std::vector<uint8_t>(bytes, bytes + sizeof(*cfn));
}

bool specialPaste(SpecialSlot slot, const std::vector<uint8_t>& snapshot)
{
  if (snapshot.size() != sizeof(CustomFunctionData)) return false;
  CustomFunctionData entry;
  memcpy(&entry, snapshot.data(), sizeof(entry));
  if (!isAssignableFunctionAvailable(CFN_FUNC(&entry), !slot.global) ||
      (CFN_SWITCH(&entry) != SWSRC_NONE &&
       !isSwitchAvailable(CFN_SWITCH(&entry), slot.global ? GeneralCustomFunctionsContext :
                                                       ModelCustomFunctionsContext))) return false;
  *function(slot) = entry;
  storageDirty(slot.global ? EE_GENERAL : EE_MODEL);
  LUA_LOAD_MODEL_SCRIPTS();
  return true;
}

bool specialInsert(SpecialSlot slot)
{
  if (!function({MAX_SPECIAL_FUNCTIONS - 1, slot.global})->isEmpty()) return false;
  auto* entry = function(slot);
  const int count = MAX_SPECIAL_FUNCTIONS - 1 - slot.index;
  if (count) memmove(entry + 1, entry, count * sizeof(*entry));
  specialClear(slot);
  return true;
}

void specialDelete(SpecialSlot slot)
{
  auto* entry = function(slot);
  const int count = MAX_SPECIAL_FUNCTIONS - 1 - slot.index;
  if (count) memmove(entry, entry + 1, count * sizeof(*entry));
  specialClear({MAX_SPECIAL_FUNCTIONS - 1, slot.global});
}

}  // namespace v12
