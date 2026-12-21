/*
 * HelloRadio V12 logical-switch data adapter.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "model_logical.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>

#include "edgetx.h"
#include "strhelpers.h"
#include "switches.h"

namespace v12 {
namespace {

constexpr const char* functions[] = {
  "None", "A = x", "A ~= x", "A > x", "A < x", "|A| > x",
  "|A| < x", "AND", "OR", "XOR", "Edge", "A = B", "A > B",
  "A < B", "dA > x", "|dA| > x", "Timer", "Sticky"
};
static_assert(sizeof(functions) / sizeof(functions[0]) == LS_FUNC_COUNT,
              "Update V12 logical-function names when EdgeTX changes");

std::string tenths(int value)
{
  return std::string(value < 0 ? "-" : "") +
         std::to_string(std::abs(value) / 10) + "." +
         std::to_string(std::abs(value) % 10) + "s";
}

}  // namespace

const char* logicalFunctionName(int function)
{
  return functions[std::clamp(function, 0, LS_FUNC_COUNT - 1)];
}

int logicalFieldCount(int index)
{
  int family = lswFamily(lswAddress(index)->func);
  return family == LS_FAMILY_STICKY ? 7 : 6;
}

LogicalField logicalField(int index, int row)
{
  auto* logic = lswAddress(index);
  int family = lswFamily(logic->func);
  if (row == 0)
    return {LogicalFieldKey::Function, LogicalValueKind::Function,
            "Function", LS_FUNC_NONE, LS_FUNC_MAX};
  if (row == 1) {
    if (family == LS_FAMILY_TIMER)
      return {LogicalFieldKey::V1, LogicalValueKind::Number,
              "V1", -128, 122};
    if (family == LS_FAMILY_BOOL || family == LS_FAMILY_STICKY ||
        family == LS_FAMILY_EDGE)
      return {LogicalFieldKey::V1, LogicalValueKind::Switch,
              "V1", SWSRC_FIRST_IN_LOGICAL_SWITCHES,
              SWSRC_LAST_IN_LOGICAL_SWITCHES};
    return {LogicalFieldKey::V1, LogicalValueKind::Source,
            "V1", 0, MIXSRC_LAST_TELEM};
  }
  if (row == 2) {
    if (family == LS_FAMILY_BOOL || family == LS_FAMILY_STICKY)
      return {LogicalFieldKey::V2, LogicalValueKind::Switch,
              "V2", SWSRC_FIRST_IN_LOGICAL_SWITCHES,
              SWSRC_LAST_IN_LOGICAL_SWITCHES};
    if (family == LS_FAMILY_COMP)
      return {LogicalFieldKey::V2, LogicalValueKind::Source,
              "V2", 0, MIXSRC_LAST_TELEM};
    if (family == LS_FAMILY_TIMER)
      return {LogicalFieldKey::V2, LogicalValueKind::Number,
              "V2", -128, 122};
    if (family == LS_FAMILY_EDGE)
      return {LogicalFieldKey::V2, LogicalValueKind::Number,
              "V2", -129, 122};
    int16_t minimum = 0, maximum = 0;
    if (validateLSV2Range(logic, minimum, maximum, nullptr))
      storageDirty(EE_MODEL);
    return {LogicalFieldKey::V2, LogicalValueKind::Number,
            "V2", minimum, maximum};
  }
  if (family == LS_FAMILY_EDGE) {
    if (row == 3)
      return {LogicalFieldKey::V3, LogicalValueKind::Number,
              "V3", -1, 222 - logic->v2};
    if (row == 4)
      return {LogicalFieldKey::And, LogicalValueKind::Switch,
              "AND switch", -MAX_LS_ANDSW, MAX_LS_ANDSW};
    return {LogicalFieldKey::Duration, LogicalValueKind::Number,
            "Duration", 0, MAX_LS_DURATION};
  }
  if (row == 3)
    return {LogicalFieldKey::And, LogicalValueKind::Switch,
            "AND switch", -MAX_LS_ANDSW, MAX_LS_ANDSW};
  if (row == 4)
    return {LogicalFieldKey::Duration, LogicalValueKind::Number,
            "Duration", 0, MAX_LS_DURATION};
  if (row == 5)
    return {LogicalFieldKey::Delay, LogicalValueKind::Number,
            "Delay", 0, MAX_LS_DELAY};
  return {LogicalFieldKey::Persist, LogicalValueKind::Toggle,
          "Persistent", 0, 1};
}

int logicalRead(int index, LogicalFieldKey key)
{
  auto* logic = lswAddress(index);
  switch (key) {
    case LogicalFieldKey::Function: return logic->func;
    case LogicalFieldKey::V1: return logic->v1;
    case LogicalFieldKey::V2: return logic->v2;
    case LogicalFieldKey::V3: return logic->v3;
    case LogicalFieldKey::And: return logic->andsw;
    case LogicalFieldKey::Duration: return logic->duration;
    case LogicalFieldKey::Delay: return logic->delay;
    case LogicalFieldKey::Persist: return logic->lsPersist;
  }
  return 0;
}

void logicalWrite(int index, LogicalFieldKey key, int value)
{
  auto* logic = lswAddress(index);
  switch (key) {
    case LogicalFieldKey::Function:
      logic->func = value;
      if (lswFamily(value) == LS_FAMILY_EDGE) {
        logic->v1 = 0;
        logic->v2 = -129;
        logic->v3 = 0;
      } else {
        logic->v1 = logic->v2 = 0;
      }
      break;
    case LogicalFieldKey::V1:
      logic->v1 = value;
      if (lswFamily(logic->func) == LS_FAMILY_OFS ||
          lswFamily(logic->func) == LS_FAMILY_DIFF ||
          lswFamily(logic->func) == LS_FAMILY_RANGE) {
        int16_t minimum = 0, maximum = 0;
        validateLSV2Range(logic, minimum, maximum, nullptr);
      }
      break;
    case LogicalFieldKey::V2: logic->v2 = value; break;
    case LogicalFieldKey::V3: logic->v3 = value; break;
    case LogicalFieldKey::And: logic->andsw = value; break;
    case LogicalFieldKey::Duration: logic->duration = value; break;
    case LogicalFieldKey::Delay: logic->delay = value; break;
    case LogicalFieldKey::Persist: logic->lsPersist = value; break;
  }
  storageDirty(EE_MODEL);
}

static std::string logicalValueText(int index, LogicalFieldKey key, LogicalValueKind kind)
{
  int value = logicalRead(index, key);
  if (kind == LogicalValueKind::Function)
    return logicalFunctionName(value);
  if (kind == LogicalValueKind::Source)
    return getSourceString(value);
  if (kind == LogicalValueKind::Switch)
    return getSwitchPositionName(value);
  if (kind == LogicalValueKind::Toggle)
    return value ? "On" : "Off";
  if (key == LogicalFieldKey::Duration || key == LogicalFieldKey::Delay)
    return tenths(value);
  auto* logic = lswAddress(index);
  int family = lswFamily(logic->func);
  if (key == LogicalFieldKey::V3 && family == LS_FAMILY_EDGE) {
    if (value < 0) return "<<";
    if (value == 0) return "--";
    return tenths(lswTimerValue(logic->v2 + value));
  }
  if (key == LogicalFieldKey::V2 &&
      (family == LS_FAMILY_OFS || family == LS_FAMILY_DIFF ||
       family == LS_FAMILY_RANGE)) {
    int displayed = value;
    int source = std::abs(logic->v1);
#if defined(LUA_INPUTS)
    if (source <= MIXSRC_LAST_CH &&
        (source < MIXSRC_FIRST_LUA || source > MIXSRC_LAST_LUA))
#else
    if (source <= MIXSRC_LAST_CH)
#endif
      displayed = calc100toRESX(value);
    return getSourceCustomValueString(logic->v1, displayed, 0);
  }
  if (family == LS_FAMILY_TIMER ||
      (key == LogicalFieldKey::V2 && family == LS_FAMILY_EDGE))
    return tenths(lswTimerValue(value));
  return std::to_string(value);
}

std::string logicalFieldText(int index, const LogicalField& field)
{
  return logicalValueText(index, field.key, field.kind);
}

std::string logicalExpression(int index)
{
  using Key = LogicalFieldKey;
  using Kind = LogicalValueKind;
  const auto* logic = lswAddress(index);
  const auto family = lswFamily(logic->func);
  const auto value = [index](Key key, Kind kind) { return logicalValueText(index, key, kind); };
  const char* name = logicalFunctionName(logic->func);
  switch (family) {
    case LS_FAMILY_BOOL:
      return value(Key::V1, Kind::Switch) + " " + name + " " + value(Key::V2, Kind::Switch);
    case LS_FAMILY_STICKY:
      return std::string(logic->lsPersist ? "Sticky* " : "Sticky ") +
             value(Key::V1, Kind::Switch) + " / " + value(Key::V2, Kind::Switch);
    case LS_FAMILY_TIMER:
      return "Timer " + value(Key::V1, Kind::Number) + " / " + value(Key::V2, Kind::Number);
    case LS_FAMILY_EDGE:
      return "Edge " + value(Key::V1, Kind::Switch) + " " + value(Key::V2, Kind::Number) +
             " / " + value(Key::V3, Kind::Number);
    default:
      break;
  }

  const auto first = value(Key::V1, Kind::Source);
  const auto second = value(Key::V2, family == LS_FAMILY_COMP ? Kind::Source : Kind::Number);
  std::string expression;
  for (const char part : std::string_view(name)) {
    if (part == 'A') expression += first;
    else if (part == 'B' || part == 'x') expression += second;
    else expression += part;
  }
  return expression;
}

std::string logicalTiming(int index)
{
  const auto* logic = lswAddress(index);
  const int delay = lswFamily(logic->func) == LS_FAMILY_EDGE ? 0 : logic->delay;
  if (!delay && !logic->duration) return {};
  return (delay ? tenths(delay) : "-") + " / " + (logic->duration ? tenths(logic->duration) : "-");
}

}  // namespace v12
