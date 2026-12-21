/*
 * HelloRadio V12 mixer-field descriptors.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "model_mixes_fields.h"

#include <algorithm>
#include <array>

#include "edgetx.h"
#include "mixes.h"
#include "strhelpers.h"
#include "curves.h"
#include "tasks/mixer_task.h"

// EdgeTX's model line data operations are shared without instantiating its UI.
uint8_t getExposCount();
void insertExpo(uint8_t index, uint8_t input);
void copyExpo(uint8_t source, uint8_t destination, uint8_t input);
void deleteExpo(uint8_t index);
int32_t getSourceNumFieldValue(int16_t value, int16_t minimum, int16_t maximum);

namespace v12 {
namespace {

constexpr const char* multiplex[] = {"Add", "Multiply", "Replace"};
constexpr const char* offOn[] = {"Off", "On"};
constexpr const char* precision[] = {"0.1 s", "0.01 s"};
constexpr const char* inputSide[] = {"Negative", "Positive", "Both"};
constexpr const char* curveTypes[] = {"Differential", "Expo", "Function", "Custom"};
constexpr const char* warnings[] = {"Off", "1", "2", "3"};

int curveMinimum(int type)
{
  return type == CURVE_REF_FUNC ? 0 :
         type == CURVE_REF_CUSTOM ? -MAX_CURVES : -100;
}

int curveMaximum(int type)
{
  return type == CURVE_REF_FUNC ? CURVE_BASE - 1 :
         type == CURVE_REF_CUSTOM ? MAX_CURVES : 100;
}

int numericValue(uint16_t raw)
{
  SourceNumVal value;
  value.rawValue = raw;
  return value.value;
}

bool usesNumericCurve(int type)
{
  return type == CURVE_REF_DIFF || type == CURVE_REF_EXPO;
}

std::string curveChoiceText(int type, int value)
{
  if (value == 0) return "None";
  char text[32] = {};
  CurveRef curve{};
  curve.type = type;
  curve.value = makeSourceNumVal(value);
  return getCurveRefString(text, sizeof(text), curve);
}

std::string inputTrimText(int index, int value)
{
  return getTrimSourceLabel(std::abs(expoAddress(index)->srcRaw), -value);
}

const SourceBinding mixWeightSource = {
  [](int index) -> uint16_t { return mixAddress(index)->weight; },
  [](int index, int source) { mixAddress(index)->weight = makeSourceNumVal(source, true); }
};
const SourceBinding mixOffsetSource = {
  [](int index) -> uint16_t { return mixAddress(index)->offset; },
  [](int index, int source) { mixAddress(index)->offset = makeSourceNumVal(source, true); }
};
const SourceBinding mixCurveSource = {
  [](int index) -> uint16_t { return mixAddress(index)->curve.value; },
  [](int index, int source) { mixAddress(index)->curve.value = makeSourceNumVal(source, true); },
  [](int index) { return usesNumericCurve(mixAddress(index)->curve.type); }
};
const SourceBinding inputWeightSource = {
  [](int index) -> uint16_t { return expoAddress(index)->weight; },
  [](int index, int source) { expoAddress(index)->weight = makeSourceNumVal(source, true); }
};
const SourceBinding inputOffsetSource = {
  [](int index) -> uint16_t { return expoAddress(index)->offset; },
  [](int index, int source) { expoAddress(index)->offset = makeSourceNumVal(source, true); }
};
const SourceBinding inputCurveSource = {
  [](int index) -> uint16_t { return expoAddress(index)->curve.value; },
  [](int index, int source) { expoAddress(index)->curve.value = makeSourceNumVal(source, true); },
  [](int index) { return usesNumericCurve(expoAddress(index)->curve.type); }
};

#define MIX_FIELD(NAME, MIN, MAX, STEP, SUFFIX, CHOICES, READ, WRITE) \
  {NAME, MIN, MAX, STEP, SUFFIX, CHOICES, \
   [](int index) -> int { auto* mix = mixAddress(index); return READ; }, \
   [](int index, int value) { auto* mix = mixAddress(index); WRITE; \
                          storageDirty(EE_MODEL); }}

const IndexedSettingField fields[] = {
  {"Weight", MIX_WEIGHT_MIN, MIX_WEIGHT_MAX, 1, "%", nullptr,
   [](int index) { return int(getSourceNumFieldValue(mixAddress(index)->weight, MIX_WEIGHT_MIN, MIX_WEIGHT_MAX) / 10); },
   [](int index, int value) { mixAddress(index)->weight = makeSourceNumVal(value); storageDirty(EE_MODEL); },
   nullptr, nullptr, &mixWeightSource},
  {"Offset", MIX_OFFSET_MIN, MIX_OFFSET_MAX, 1, "%", nullptr,
   [](int index) { return int(getSourceNumFieldValue(mixAddress(index)->offset, MIX_OFFSET_MIN, MIX_OFFSET_MAX) / 10); },
   [](int index, int value) { mixAddress(index)->offset = makeSourceNumVal(value); storageDirty(EE_MODEL); },
   nullptr, nullptr, &mixOffsetSource},
  MIX_FIELD("Multiplex", MLTPX_ADD, MLTPX_REPL, 1, "", multiplex,
            mix->mltpx, mix->mltpx = value),
  MIX_FIELD("Use trim", 0, 1, 1, "", offOn,
            !mix->carryTrim, mix->carryTrim = !value),
  MIX_FIELD("Warning", 0, 3, 1, "", warnings,
            mix->mixWarn, mix->mixWarn = value),
  MIX_FIELD("Delay precision", 0, 1, 1, "", precision,
            mix->delayPrec, mix->delayPrec = value),
  MIX_FIELD("Delay up", 0, DELAY_MAX, 1, "", nullptr,
            mix->delayUp, mix->delayUp = value),
  MIX_FIELD("Delay down", 0, DELAY_MAX, 1, "", nullptr,
            mix->delayDown, mix->delayDown = value),
  MIX_FIELD("Speed precision", 0, 1, 1, "", precision,
            mix->speedPrec, mix->speedPrec = value),
  MIX_FIELD("Speed up", 0, DELAY_MAX, 1, "", nullptr,
            mix->speedUp, mix->speedUp = value),
  MIX_FIELD("Speed down", 0, DELAY_MAX, 1, "", nullptr,
            mix->speedDown, mix->speedDown = value),
  MIX_FIELD("Curve type", CURVE_REF_DIFF, CURVE_REF_CUSTOM, 1, "", curveTypes,
            mix->curve.type,
            mix->curve.type = value; mix->curve.value = 0),
  {"Curve value", -MAX_CURVES, MAX_CURVES, 1, "", nullptr,
   [](int index) {
     const auto& curve = mixAddress(index)->curve;
     return usesNumericCurve(curve.type) ? int(getSourceNumFieldValue(curve.value, -100, 100) / 10) :
                                          numericValue(curve.value);
   },
   [](int index, int value) {
     mixAddress(index)->curve.value = makeSourceNumVal(value);
     storageDirty(EE_MODEL);
   },
   [](int index) { return curveMinimum(mixAddress(index)->curve.type); },
   [](int index) { return curveMaximum(mixAddress(index)->curve.type); }, &mixCurveSource,
   [](int index, int value) { return curveChoiceText(mixAddress(index)->curve.type, value); },
   [](int index) { return !usesNumericCurve(mixAddress(index)->curve.type); }},
};

#undef MIX_FIELD

#define INPUT_FIELD(NAME, MIN, MAX, STEP, SUFFIX, CHOICES, READ, WRITE) \
  {NAME, MIN, MAX, STEP, SUFFIX, CHOICES, \
   [](int index) -> int { auto* expo = expoAddress(index); return READ; }, \
   [](int index, int value) { auto* expo = expoAddress(index); WRITE; \
                          storageDirty(EE_MODEL); }}

const IndexedSettingField inputFields[] = {
  {"Weight", -100, 100, 1, "%", nullptr,
   [](int index) { return int(getSourceNumFieldValue(expoAddress(index)->weight, -100, 100) / 10); },
   [](int index, int value) { expoAddress(index)->weight = makeSourceNumVal(value); storageDirty(EE_MODEL); },
   nullptr, nullptr, &inputWeightSource},
  {"Offset", -100, 100, 1, "%", nullptr,
   [](int index) { return int(getSourceNumFieldValue(expoAddress(index)->offset, -100, 100) / 10); },
   [](int index, int value) { expoAddress(index)->offset = makeSourceNumVal(value); storageDirty(EE_MODEL); },
   nullptr, nullptr, &inputOffsetSource},
  INPUT_FIELD("Side", 1, 3, 1, "", inputSide,
              expo->mode, expo->mode = value),
  {"Trim", -TRIM_OFF, MAX_TRIMS, 1, "", nullptr,
   [](int index) { return -expoAddress(index)->trimSource; },
   [](int index, int value) { expoAddress(index)->trimSource = -value; storageDirty(EE_MODEL); },
   nullptr, [](int) { return TRIM_OFF + keysGetMaxTrims() - 1; }, nullptr,
   inputTrimText, nullptr, inputTrimText,
   [](int index, int value) {
     const int source = std::abs(expoAddress(index)->srcRaw);
     return value != TRIM_ON || (source >= MIXSRC_FIRST_STICK && source <= MIXSRC_LAST_STICK);
   }},
  INPUT_FIELD("Curve type", CURVE_REF_DIFF, CURVE_REF_CUSTOM, 1, "", curveTypes,
              expo->curve.type,
              expo->curve.type = value; expo->curve.value = 0),
  {"Curve value", -MAX_CURVES, MAX_CURVES, 1, "", nullptr,
   [](int index) {
     const auto& curve = expoAddress(index)->curve;
     return usesNumericCurve(curve.type) ? int(getSourceNumFieldValue(curve.value, -100, 100) / 10) :
                                          numericValue(curve.value);
   },
   [](int index, int value) {
     expoAddress(index)->curve.value = makeSourceNumVal(value);
     storageDirty(EE_MODEL);
   },
   [](int index) { return curveMinimum(expoAddress(index)->curve.type); },
   [](int index) { return curveMaximum(expoAddress(index)->curve.type); }, &inputCurveSource,
   [](int index, int value) { return curveChoiceText(expoAddress(index)->curve.type, value); },
   [](int index) { return !usesNumericCurve(expoAddress(index)->curve.type); }},
};

#undef INPUT_FIELD

}  // namespace

int mixFieldCount() { return int(sizeof(fields) / sizeof(fields[0])); }

const IndexedSettingField& mixField(int index)
{
  return fields[std::clamp(index, 0, mixFieldCount() - 1)];
}

std::string mixFieldText(int fieldIndex, int mixIndex)
{
  if (fieldIndex == mixFieldCount() - 1) {
    char buffer[32] = {};
    getCurveRefString(buffer, sizeof(buffer), mixAddress(mixIndex)->curve);
    return buffer;
  }
  return settingFieldText(mixField(fieldIndex), mixIndex);
}

int inputFieldCount()
{
  return int(sizeof(inputFields) / sizeof(inputFields[0]));
}

const IndexedSettingField& inputField(int index)
{
  return inputFields[std::clamp(index, 0, inputFieldCount() - 1)];
}

std::string inputFieldText(int fieldIndex, int inputIndex)
{
  if (fieldIndex == inputFieldCount() - 1) {
    char buffer[32] = {};
    getCurveRefString(buffer, sizeof(buffer), expoAddress(inputIndex)->curve);
    return buffer;
  }
  return settingFieldText(inputField(fieldIndex), inputIndex);
}

int inputLineCount() { return getExposCount(); }

void insertInputLine(int index, int channel)
{
  insertExpo(index, channel);
}

void copyInputLine(int source, int destination, int channel)
{
  copyExpo(source, destination, channel);
}

template <typename T>
static void moveLine(T* lines, int source, int destination)
{
  if (source < destination) std::rotate(lines + source, lines + source + 1, lines + destination + 1);
  else if (source > destination) std::rotate(lines + destination, lines + source, lines + source + 1);
}

void moveInputLine(int source, int destination, int channel)
{
  mixerTaskLock();
  const int origin = expoAddress(source)->chn;
  moveLine(expoAddress(0), source, destination);
  expoAddress(destination)->chn = channel;
  if (origin != channel && !isInputAvailable(origin))
    memclear(&g_model.inputNames[origin], LEN_INPUT_NAME);
  mixerTaskUnlock();
  storageDirty(EE_MODEL);
}

void moveMixLine(int source, int destination, int channel)
{
  mixerTaskLock();
  moveLine(mixAddress(0), source, destination);
  mixAddress(destination)->destCh = channel;
  moveLine(act, source, destination);

  // Input activity shares this array but uses its own line order.
  const int first = std::min(source, destination);
  const int last = std::max(source, destination);
  std::array<bool, MAX_MIXERS> inputActivity{};
  for (int i = first; i <= last; ++i) inputActivity[i] = mixState[i].activeExpo;
  moveLine(mixState, source, destination);
  for (int i = first; i <= last; ++i) mixState[i].activeExpo = inputActivity[i];
  mixerTaskUnlock();
  storageDirty(EE_MODEL);
}

void deleteInputLine(int index)
{
  deleteExpo(index);
}

bool lineFlightModeEnabled(bool input, int index, int phase)
{
  int mask = input ? expoAddress(index)->flightModes :
                     mixAddress(index)->flightModes;
  return (mask & (1 << phase)) == 0;
}

void toggleLineFlightMode(bool input, int index, int phase)
{
  if (input)
    expoAddress(index)->flightModes ^= (1 << phase);
  else
    mixAddress(index)->flightModes ^= (1 << phase);
  storageDirty(EE_MODEL);
}

int lineFlightModeCount(bool input, int index)
{
  int count = 0;
  for (int phase = 0; phase < MAX_FLIGHT_MODES; ++phase)
    if (lineFlightModeEnabled(input, index, phase)) ++count;
  return count;
}

}  // namespace v12
