/*
 * HelloRadio V12 curve formula editor.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "native_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "edgetx.h"
#include "curves.h"

namespace {

class Formula {
 public:
  Formula(const char* expression, float input) : cursor(expression), x(input) {}

  bool evaluate(float& output)
  {
    if (take('y') && !take('=')) syntaxError = true;
    output = sum();
    skipSpace();
    return !syntaxError && !*cursor;
  }

  bool validValue() const { return finite; }

 private:
  void skipSpace()
  {
    while (*cursor == ' ' || *cursor == '\t') ++cursor;
  }

  bool take(char character)
  {
    skipSpace();
    if (*cursor != character) return false;
    ++cursor;
    return true;
  }

  bool take(const char* token)
  {
    skipSpace();
    const auto length = strlen(token);
    if (strncmp(cursor, token, length)) return false;
    cursor += length;
    return true;
  }

  float checked(float value)
  {
    finite &= std::isfinite(value);
    return value;
  }

  float sum()
  {
    float value = product();
    while (!syntaxError) {
      if (take('+')) value = checked(value + product());
      else if (take('-')) value = checked(value - product());
      else break;
    }
    return value;
  }

  float product()
  {
    float value = unary();
    while (!syntaxError) {
      if (take('*')) value = checked(value * unary());
      else if (take('/')) value = checked(value / unary());
      else break;
    }
    return value;
  }

  float unary()
  {
    if (take('+')) return unary();
    if (take('-')) return -unary();
    const float value = atom();
    return take('^') ? checked(std::pow(value, unary())) : value;
  }

  float group()
  {
    const float value = sum();
    if (!take(')')) syntaxError = true;
    return value;
  }

  float atom()
  {
    if (take('(')) return group();
    if (take('x')) return x;
    if (take("abs(")) return std::abs(group());
    if (take("sqrt(")) return checked(std::sqrt(group()));
    if ((*cursor >= '0' && *cursor <= '9') || *cursor == '.') {
      char* end;
      const float value = std::strtof(cursor, &end);
      if (end != cursor) {
        cursor = end;
        return checked(value);
      }
    }
    syntaxError = true;
    return 0;
  }

  const char* cursor;
  const float x;
  bool syntaxError = false;
  bool finite = true;
};

struct FormulaPreview {
  const char* error = nullptr;
  bool clips = false;
};

FormulaPreview sampleFormula(const std::string& expression, int count, int8_t* samples)
{
  bool clips = false;
  for (int i = 0; i < count; ++i) {
    Formula formula(expression.c_str(), -1.f + 2.f * i / (count - 1));
    float y;
    if (!formula.evaluate(y)) return {"Check formula syntax"};
    if (!formula.validValue()) return {"Undefined at a sample"};
    clips |= y < -1.f || y > 1.f;
    samples[i] = std::lround(100.f * std::clamp(y, -1.f, 1.f));
  }
  return {nullptr, clips};
}

constexpr const char* squareFormula = "y=x^2";
constexpr const char* doubleFormula = "y=2*x";

}  // namespace

void V12NativeUI::openCurveFormula()
{
  curveExpression = squareFormula;
  formulaCountIndex = std::size(formulaSampleCounts) - 1;
  formulaCountEditing = false;
  formulaClips = sampleFormula(curveExpression, formulaSampleCounts[formulaCountIndex],
                               formulaPoints.data()).clips;
  actionMessage.clear();
  screen = Screen::CurveFormula;
  selection = int(CurveFormulaRow::Expression);
  scroll = 0;
}

void V12NativeUI::moveCurveFormula(int direction)
{
  if (!formulaCountEditing) {
    selection = v12::wrapListIndex(selection + direction, int(CurveFormulaRow::Count));
    actionMessage.clear();
    return;
  }
  const int countIndex = std::clamp(formulaCountIndex + direction, 0,
                                    int(std::size(formulaSampleCounts)) - 1);
  auto points = formulaPoints;
  const auto preview = sampleFormula(curveExpression, formulaSampleCounts[countIndex],
                                     points.data());
  if (preview.error) {
    actionMessage = preview.error;
  } else {
    formulaCountIndex = countIndex;
    formulaPoints = points;
    formulaClips = preview.clips;
    actionMessage.clear();
  }
}

void V12NativeUI::finishCurveFormulaEntry(const std::string& value)
{
  auto points = formulaPoints;
  const auto preview = sampleFormula(value, formulaSampleCounts[formulaCountIndex], points.data());
  if (preview.error) {
    actionMessage = preview.error;
  } else {
    curveExpression = value;
    formulaPoints = points;
    formulaClips = preview.clips;
    actionMessage.clear();
    if (screen == Screen::CurveFormulaEntry) {
      screen = Screen::CurveFormula;
      selection = int(CurveFormulaRow::Expression);
    }
  }
  redraw();
}

void V12NativeUI::activateCurveFormula()
{
  switch (static_cast<CurveFormulaRow>(selection)) {
    case CurveFormulaRow::Expression:
      editBuffer = curveExpression;
      screen = Screen::CurveFormulaEntry;
      return;
    case CurveFormulaRow::Square: finishCurveFormulaEntry(squareFormula); return;
    case CurveFormulaRow::Double: finishCurveFormulaEntry(doubleFormula); return;
    case CurveFormulaRow::Samples:
      if (!formulaCountEditing) formulaOriginalCount = formulaCountIndex;
      formulaCountEditing = !formulaCountEditing;
      actionMessage.clear();
      return;
    case CurveFormulaRow::Apply: {
      auto& curve = g_model.curves[curveIndex];
      const int previous = curvePointCount();
      const int oldSize = curve.type == CURVE_TYPE_CUSTOM ? 2 * previous - 2 : previous;
      const int count = formulaSampleCounts[formulaCountIndex];
      if (count != oldSize && !moveCurve(curveIndex, count - oldSize)) {
        actionMessage = "Curve memory full";
        return;
      }
      curve.type = CURVE_TYPE_STANDARD;
      curve.smooth = false;
      curve.points = count - 5;
      std::copy_n(formulaPoints.begin(), count, curveAddress(curveIndex));
      storageDirty(EE_MODEL);
      storageCheck(true);
      screen = Screen::CurveDetails;
      selection = int(CurveRow::Formula);
      actionMessage.clear();
      return;
    }
    case CurveFormulaRow::Count: return;
  }
}

void V12NativeUI::openCurveActions(bool fromEditor)
{
  curveActionsFromEditor = fromEditor;
  screen = Screen::CurveActions;
  selection = scroll = 0;
  actionMessage.clear();
}

void V12NativeUI::returnFromCurveActions()
{
  if (curveActionsFromEditor) {
    screen = Screen::CurveDetails;
    selection = int(CurveRow::Actions);
    scroll = 0;
  } else {
    screen = Screen::Curves;
    selection = curveIndex;
    scroll = std::max(0, curveIndex - visibleRows(screen) + 1);
  }
}
