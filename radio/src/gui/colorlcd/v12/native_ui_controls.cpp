/* Modified by the V12 Fusion project for release r64 (2026-12-21). */
/* HelloRadio V12 hardware input and function switch settings. GPLv2 or later. */
#include "native_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <lvgl/src/draw/sw/lv_draw_sw_blend.h>

#include "analogs.h"
#include "edgetx.h"
#include "input_mapping.h"
#include "gui_common.h"
#include "hal/adc_driver.h"
#include "hal/rgbleds.h"
#include "hal/switch_driver.h"
#include "strhelpers.h"
#include "switches.h"

namespace {

constexpr int trimReadingOffset = 14;
constexpr int gimbalReadingGap = 19;
constexpr int gimbalReadingHeight = 15;
constexpr int switchLabelOffset = 34;
constexpr int switchDetentSpacing = 16;
constexpr int switchDetentRadius = 6;

enum class Kind { Stick, Pot, Switch, Function, Group };
enum class Key { Name, Type, Invert, Input, Group, Start, AlwaysOn, Off, On, OffOverride, OnOverride };

struct Control {
  Kind kind;
  uint8_t index;
};

struct Field {
  Key key;
  const char* label;
  int minimum = 0;
  int maximum = 0;
};

std::vector<Control> controlList(bool model)
{
  std::vector<Control> controls;
  if (!model) {
    for (uint8_t i = 0; i < adcGetMaxInputs(ADC_INPUT_MAIN); ++i) controls.push_back({Kind::Stick, i});
    for (uint8_t i = 0; i < adcGetMaxInputs(ADC_INPUT_FLEX); ++i) controls.push_back({Kind::Pot, i});
  }
  for (uint8_t i = 0; i < switchGetMaxSwitches(); ++i) {
    if (switchIsCustomSwitch(i)) controls.push_back({Kind::Function, i});
    else if (!model && (switchIsFlex(i) || switchGetMaxType(i) != SWITCH_NONE))
      controls.push_back({Kind::Switch, i});
  }
  if (model) for (uint8_t i = 1; i <= 3; ++i) controls.push_back({Kind::Group, i});
  return controls;
}

char* nameBuffer(Control control, bool model)
{
  const auto i = control.index;
  if (control.kind == Kind::Stick) return const_cast<char*>(analogGetCustomLabel(ADC_INPUT_MAIN, i));
  if (control.kind == Kind::Pot) return const_cast<char*>(analogGetCustomLabel(ADC_INPUT_FLEX, i));
#if defined(FUNCTION_SWITCHES)
  if (model) return g_model.cfsName(i);
#endif
  return g_eeGeneral.getSwitchCustomName(i);
}

int nameCapacity(Control control)
{
  return control.kind == Kind::Stick || control.kind == Kind::Pot ? LEN_ANA_NAME : LEN_SWITCH_NAME;
}

std::string controlName(Control control)
{
  const auto i = control.index;
  switch (control.kind) {
    case Kind::Stick: return analogGetCanonicalName(ADC_INPUT_MAIN, i);
    case Kind::Pot: return adcGetInputLabel(ADC_INPUT_FLEX, i);
    case Kind::Group: return "Group " + std::to_string(i);
    default: return switchGetDefaultName(i);
  }
}

std::vector<Field> controlFields(Control control, bool model)
{
  const int i = control.index;
  if (control.kind == Kind::Group)
    return {{Key::AlwaysOn, "Always on", 0, 1}, {Key::Start, "Startup", 0, switchGetMaxSwitches() + 1}};
  std::vector<Field> fields = {{Key::Name, "Name"}};
  if (control.kind == Kind::Stick) {
    fields.push_back({Key::Invert, "Inverted", 0, 1});
  } else if (control.kind == Kind::Pot) {
    fields.push_back({Key::Type, "Type", FLEX_NONE, FLEX_SWITCH});
    if (!IS_POT_MULTIPOS(i)) fields.push_back({Key::Invert, "Inverted", 0, 1});
  } else if (control.kind == Kind::Switch) {
    if (switchIsFlex(i))
      fields.push_back({Key::Input, "Analog input", -1, adcGetMaxInputs(ADC_INPUT_FLEX) - 1});
    if (!switchIsFlex(i) || switchGetFlexConfig(i) >= 0)
      fields.push_back({Key::Type, "Type", SWITCH_NONE, switchGetMaxType(i)});
#if defined(FUNCTION_SWITCHES)
  } else {
    fields.push_back({Key::Type, "Type", SWITCH_NONE, model ? SWITCH_GLOBAL : SWITCH_2POS});
    const int type = model ? g_model.cfsType(i) : g_eeGeneral.switchType(i);
    if (type != SWITCH_NONE && type != SWITCH_GLOBAL) {
      if (model) fields.push_back({Key::Group, "Group", 0, 3});
      if (type != SWITCH_TOGGLE && (!model || !g_model.cfsGroup(i)))
        fields.push_back({Key::Start, "Startup", FS_START_OFF, FS_START_PREVIOUS});
#if defined(FUNCTION_SWITCHES_RGB_LEDS)
      fields.push_back({Key::Off, "Off colour"});
      fields.push_back({Key::On, "On colour"});
      fields.push_back({Key::OffOverride, "Lua overrides off colour", 0, 1});
      fields.push_back({Key::OnOverride, "Lua overrides on colour", 0, 1});
#endif
    }
#endif
  }
  return fields;
}

bool valid(Control control, bool model, Key key, int value)
{
  const int i = control.index;
  if (key == Key::Input) return value < 0 || switchIsFlexInputAvailable(i, value);
  if (control.kind == Kind::Pot && key == Key::Type) return isPotTypeAvailable(value);
#if defined(FUNCTION_SWITCHES)
  if (control.kind == Kind::Function && key == Key::Type) {
    const int group = model ? g_model.cfsGroup(i) : g_eeGeneral.switchGroup(i);
    return value != SWITCH_3POS &&
           (value != SWITCH_TOGGLE || !group || !g_model.cfsGroupAlwaysOn(group));
  }
  if (control.kind == Kind::Function && key == Key::Group)
    return value == 0 || g_model.cfsType(i) != SWITCH_TOGGLE || !g_model.cfsGroupAlwaysOn(value);
  if (control.kind == Kind::Group && key == Key::Start) {
    const int count = switchGetMaxSwitches();
    return value == 0 || (value == count + 1 && !g_model.cfsGroupAlwaysOn(i)) ||
           (value <= count && switchIsCustomSwitch(value - 1) && g_model.cfsGroup(value - 1) == i);
  }
#endif
  return true;
}

#if defined(FUNCTION_SWITCHES_RGB_LEDS)
RGBLedColor& ledColour(int i, bool model, Key key)
{
  if (key == Key::Off)
    return model ? g_model.cfsOffColor(i) : g_eeGeneral.switchOffColor(i);
  return model ? g_model.cfsOnColor(i) : g_eeGeneral.switchOnColor(i);
}
#endif

int read(Control control, bool model, Key key)
{
  const int i = control.index;
  switch (key) {
    case Key::Invert: return control.kind == Kind::Stick ? getStickInversion(i) : getPotInversion(i);
    case Key::Input: return switchGetFlexConfig(i);
    case Key::Type:
      if (control.kind == Kind::Pot) return getPotType(i);
#if defined(FUNCTION_SWITCHES)
      if (model) return g_model.cfsType(i);
#endif
      return g_eeGeneral.switchType(i);
#if defined(FUNCTION_SWITCHES)
    case Key::Group: return g_model.cfsGroup(i);
    case Key::AlwaysOn: return g_model.cfsGroupAlwaysOn(i);
    case Key::Start:
      if (control.kind == Kind::Group) return groupDefaultSwitch(i) + 1;
      return model ? g_model.cfsStart(i) : g_eeGeneral.switchStart(i);
#if defined(FUNCTION_SWITCHES_RGB_LEDS)
    case Key::Off: case Key::On: return ledColour(i, model, key).getColor();
    case Key::OffOverride:
      return model ? g_model.cfsOffColorLuaOverride(i) : g_eeGeneral.cfsOffColorLuaOverride(i);
    case Key::OnOverride:
      return model ? g_model.cfsOnColorLuaOverride(i) : g_eeGeneral.cfsOnColorLuaOverride(i);
#endif
#endif
    default: return 0;
  }
}

void apply(Control control, bool model, Key key, int value)
{
  const int i = control.index;
  switch (key) {
    case Key::Invert:
      if (control.kind == Kind::Stick) setStickInversion(i, value);
      else setPotInversion(i, value);
      break;
    case Key::Input:
      switchConfigFlex(i, value);
      if (value < 0) g_eeGeneral.switchSetType(i, SWITCH_NONE);
      break;
    case Key::Type:
      if (control.kind == Kind::Pot) {
        setPotType(i, value);
        switchFixFlexConfig();
        if (value == FLEX_MULTIPOS) setPotInversion(i, false);
      } else {
#if defined(FUNCTION_SWITCHES)
        if (model) g_model.cfsSetType(i, static_cast<SwitchConfig>(value));
        else
#endif
          g_eeGeneral.switchSetType(i, static_cast<SwitchConfig>(value));
#if defined(FUNCTION_SWITCHES)
        if (control.kind == Kind::Function && value == SWITCH_TOGGLE) {
          if (model) g_model.cfsSetStart(i, FS_START_PREVIOUS);
          else g_eeGeneral.switchSetStart(i, FS_START_PREVIOUS);
          setFSLogicalState(i, 0);
        }
#if defined(FUNCTION_SWITCHES_RGB_LEDS)
        if (control.kind == Kind::Function && value == SWITCH_NONE &&
            (model || g_model.getSwitchType(i) == SWITCH_NONE))
          fsLedRGB(switchGetCustomSwitchIdx(i), 0);
#endif
#endif
      }
      break;
#if defined(FUNCTION_SWITCHES)
    case Key::Group: {
      const int previous = g_model.cfsGroup(i);
      if (groupHasSwitchOn(value)) setFSLogicalState(i, 0);
      g_model.cfsSetGroup(i, value);
      g_model.cfsSetStart(i, value && groupDefaultSwitch(value) != -1 ? FS_START_OFF : FS_START_PREVIOUS);
      if (value) setGroupSwitchState(value);
      if (previous) setGroupSwitchState(previous);
      break;
    }
    case Key::AlwaysOn:
      g_model.cfsSetGroupAlwaysOn(i, value);
      setGroupSwitchState(i);
      break;
    case Key::Start:
      if (control.kind == Kind::Group) {
        for (int sw = 0; sw < switchGetMaxSwitches(); ++sw) {
          if (switchIsCustomSwitch(sw) && g_model.cfsGroup(sw) == i)
            g_model.cfsSetStart(sw, value == sw + 1 ? FS_START_ON : value ? FS_START_OFF : FS_START_PREVIOUS);
        }
      } else if (model) {
        g_model.cfsSetStart(i, static_cast<fsStartPositionType>(value));
      } else {
        g_eeGeneral.switchSetStart(i, static_cast<fsStartPositionType>(value));
      }
      break;
#if defined(FUNCTION_SWITCHES_RGB_LEDS)
    case Key::Off: case Key::On:
      ledColour(i, model, key).setColor(value);
      break;
    case Key::OffOverride:
      if (model) g_model.cfsSetOffColorLuaOverride(i, value);
      else g_eeGeneral.cfsSetOffColorLuaOverride(i, value);
      break;
    case Key::OnOverride:
      if (model) g_model.cfsSetOnColorLuaOverride(i, value);
      else g_eeGeneral.cfsSetOnColorLuaOverride(i, value);
      break;
#endif
#endif
    default: break;
  }
  storageDirty(model ? EE_MODEL : EE_GENERAL);
  storageCheck(true);
}

bool isColor(Key key) { return key == Key::Off || key == Key::On; }

bool isToggle(Key key)
{
  return key == Key::Invert || key == Key::AlwaysOn || key == Key::OffOverride || key == Key::OnOverride;
}

std::string fieldValue(Control control, bool model, Key key, int val)
{
  switch (key) {
    case Key::Name: {
      const auto* name = nameBuffer(control, model);
      return name ? std::string(name, strnlen(name, nameCapacity(control))) : "";
    }
    case Key::Input: return val < 0 ? STR_NONE : adcGetInputLabel(ADC_INPUT_FLEX, val);
    case Key::Type: return getStringAtIndex(control.kind == Kind::Pot ? STR_POTTYPES : STR_SWTYPES, val);
    case Key::Start:
      if (control.kind == Kind::Group) {
        if (val == 0) return "Previous";
        if (val == switchGetMaxSwitches() + 1) return "Off";
        return switchGetDefaultName(val - 1);
      }
      return val == FS_START_OFF ? "Off" : val == FS_START_ON ? "On" : "Previous";
    default: return std::to_string(val);
  }
}

void drawTrimRail(v12::Painter& ui, int x, int y, int length, bool vertical,
                 bool enabled, int value, int limit, bool minus, bool plus,
                 TrimLatchMode latch, uint8_t toggleBits)
{
  const bool dual = latch == TrimLatchMode::DualToggle;
  const bool binary = isTwoPositionTrim(latch);
  const auto accent = v12::theme.accent();
  const auto ink = enabled ? v12::theme.muted() : v12::theme.outline();
  // Leave the same number of blank rows on each side of the vertical readout.
  const int firstTick = vertical ? 1 : 0;
  const auto tick = [&](int point, int halfWidth, lv_color_t color) {
    if (vertical) ui.line(x - halfWidth, y + point, x + halfWidth, y + point, color);
    else ui.line(x + point, y - halfWidth, x + point, y + halfWidth, color);
  };
  if (vertical) ui.line(x, y + firstTick, x, y + length, ink);
  else ui.line(x, y, x + length, y, ink);
  tick(firstTick, 3, (vertical ? plus : minus) ? accent : ink);
  if (!binary && !dual) tick(length / 2, 4, ink);
  tick(length, 3, (vertical ? minus : plus) ? accent : ink);
  const auto drawMarker = [&](int mark) {
    if (vertical) ui.box(x - 4, y + mark - 2, 9, 5, accent, accent, 0, 1);
    else ui.box(x + mark - 2, y - 4, 5, 9, accent, accent, 0, 1);
  };
  if (dual) {
    if (toggleBits & 1) drawMarker(vertical ? length - 3 : 3);
    if (toggleBits & 2) drawMarker(vertical ? 3 : length - 3);
  } else if (enabled) {
    const int travel = length / 2 - 3;
    int offset = divRoundClosest(std::clamp(value, -limit, limit) * travel, limit);
    if (value && !offset) offset = value > 0 ? 1 : -1;
    drawMarker(length / 2 + (vertical ? -offset : offset));
  }

  char reading[9] = "–";
  if (enabled) snprintf(reading, sizeof(reading), value ? "%+d" : "%d", value);
  const int labelX = vertical ? x - 15 : x < LCD_W / 2 ? x - 32 : x + length + 2;
  const int labelY = vertical ? y - trimReadingOffset : y - 6;
  constexpr const char* dualText[] = {"OFF", "-", "+", "-+"};
  const char* text = dual ? dualText[toggleBits] : binary ? (value > 0 ? "ON" : "OFF") : reading;
  const bool highlight = dual ? toggleBits != 0 : binary ? value > 0 : value != 0;
  ui.label(labelX, labelY, 31, 12, text, highlight ? accent : ink, FONT(XXS),
           LV_TEXT_ALIGN_CENTER);
}

lv_point_t readStick(int horizontal, int vertical)
{
  const int offset = adcGetInputOffset(ADC_INPUT_MAIN);
  return {lv_coord_t(int(anaIn(offset + horizontal)) - RESX),
          lv_coord_t(int(anaIn(offset + vertical)) - RESX)};
}

struct TrailPoint {
  float x, y, life;
};

TrailPoint blendTrailPoint(TrailPoint a, TrailPoint b, float t)
{
  return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
          a.life + (b.life - a.life) * t};
}

void rasterizeTrailSegment(lv_opa_t* mask, const lv_area_t& area,
                           TrailPoint from, TrailPoint to)
{
  // The antialiasing edge covers half a pixel beyond the widest stroke.
  constexpr float minRadius = 0.45f;
  constexpr float radiusRange = 1.65f;
  constexpr float padding = minRadius + radiusRange + 0.5f;
  const float dx = to.x - from.x, dy = to.y - from.y;
  const float lengthSquared = dx * dx + dy * dy;
  if (lengthSquared < 0.001f) return;
  const float inverseLength = 1.f / lengthSquared;
  const int width = lv_area_get_width(&area);
  const int top = std::max<int>(area.y1, std::ceil(std::min(from.y, to.y) - padding));
  const int bottom = std::min<int>(area.y2, std::floor(std::max(from.y, to.y) + padding));
  for (int y = top; y <= bottom; ++y) {
    const float py = y - from.y;
    float xa = from.x, xb = to.x;
    if (std::abs(dy) > 0.001f) {
      xa = from.x + dx * std::clamp((py - padding) / dy, 0.f, 1.f);
      xb = from.x + dx * std::clamp((py + padding) / dy, 0.f, 1.f);
    }
    const int left = std::max<int>(area.x1, std::ceil(std::min(xa, xb) - padding));
    const int right = std::min<int>(area.x2, std::floor(std::max(xa, xb) + padding));
    auto* row = mask + (y - area.y1) * width;
    for (int x = left; x <= right; ++x) {
      const float px = x - from.x;
      const float t = std::clamp((px * dx + py * dy) * inverseLength, 0.f, 1.f);
      const float life = from.life + (to.life - from.life) * t;
      const float edge = minRadius + radiusRange * life + 0.5f;
      const float ox = px - t * dx, oy = py - t * dy;
      const float distanceSquared = ox * ox + oy * oy;
      if (distanceSquared >= edge * edge) continue;
      const float coverage = std::min(1.f, edge - std::sqrt(distanceSquared));
      const auto opacity = lv_opa_t(LV_OPA_90 * life * coverage + 0.5f);
      auto& pixel = row[x - area.x1];
      pixel = std::max(pixel, opacity);
    }
  }
}

void drawGimbalTrail(lv_draw_ctx_t* ctx, v12::DesignBox box, lv_color_t color,
                     const TrailPoint* points, unsigned count)
{
  const lv_area_t area{
      lv_coord_t(std::max<int>(box.x, ctx->clip_area->x1)),
      lv_coord_t(std::max<int>(box.y, ctx->clip_area->y1)),
      lv_coord_t(std::min<int>(box.right(), ctx->clip_area->x2)),
      lv_coord_t(std::min<int>(box.bottom(), ctx->clip_area->y2))};
  if (area.x1 > area.x2 || area.y1 > area.y2) return;
  const auto size = lv_area_get_size(&area);
  auto* mask = static_cast<lv_opa_t*>(lv_mem_buf_get(size));
  if (!mask) return;
  std::memset(mask, 0, size);

  auto start = points[0];
  for (unsigned i = 1; i + 1 < count; ++i) {
    const auto incoming = blendTrailPoint(points[i - 1], points[i], 0.75f);
    const auto outgoing = blendTrailPoint(points[i], points[i + 1], 0.25f);
    rasterizeTrailSegment(mask, area, start, incoming);
    auto last = incoming;
    // Round the corner inside the sampled path, without overshooting a stick limit.
    for (int step = 1; step <= 4; ++step) {
      const float t = step * 0.25f;
      const auto next = blendTrailPoint(blendTrailPoint(incoming, points[i], t),
                                       blendTrailPoint(points[i], outgoing, t), t);
      rasterizeTrailSegment(mask, area, last, next);
      last = next;
    }
    start = outgoing;
  }
  rasterizeTrailSegment(mask, area, start, points[count - 1]);

  // Composite once so that joins and self-crossings retain the intended opacity.
  lv_draw_sw_blend_dsc_t blend{};
  blend.blend_area = blend.mask_area = &area;
  blend.color = color;
  blend.mask_buf = mask;
  blend.mask_res = LV_DRAW_MASK_RES_CHANGED;
  blend.opa = LV_OPA_COVER;
  lv_draw_sw_blend(ctx, &blend);
  lv_mem_buf_release(mask);
}

void drawPhysicalSwitch(v12::Painter& ui, int x, int middle, int index, int position)
{
  const bool threePositions = switchGetHwType(index) == SWITCH_HW_3POS;
  const auto& palette = v12::theme;
  const auto accent = palette.accent();
  ui.label(x - 10, middle - switchLabelOffset, 21, 13, switchGetDefaultName(index), palette.text(),
           FONT(XXS), LV_TEXT_ALIGN_CENTER);
  for (int i = SWITCH_HW_UP; i <= SWITCH_HW_DOWN; ++i) {
    if (i == SWITCH_HW_MID && !threePositions) continue;
    const int y = middle + (i - SWITCH_HW_MID) * switchDetentSpacing;
    const bool active = i == position;
    const auto ink = active ? palette.background() : palette.muted();
    if (active) ui.box(x - switchDetentRadius, y - switchDetentRadius,
                       2 * switchDetentRadius + 1, 2 * switchDetentRadius + 1, accent, accent, 0, 2);
    if (i == SWITCH_HW_MID) {
      ui.line(x - 4, y, x + 4, y, ink);
    } else {
      const int tip = i == SWITCH_HW_UP ? -4 : 4;
      ui.line(x, y - tip, x, y + tip, ink);
      ui.line(x - 3, y, x, y + tip, ink);
      ui.line(x + 3, y, x, y + tip, ink);
    }
  }
}

}  // namespace

void V12NativeUI::GimbalTrail::add(lv_point_t position, uint32_t time)
{
  samples[next] = {position, time};
  next = (next + 1) % samples.size();
  if (count < samples.size()) ++count;
}

const V12NativeUI::GimbalTrail::Sample& V12NativeUI::GimbalTrail::at(unsigned index) const
{
  return samples[(next + samples.size() - count + index) % samples.size()];
}

void V12NativeUI::sampleControlGimbals()
{
  // Calibrated stick positions before the mixer applies model reversal or trainer input.
  const uint32_t now = lv_tick_get();
  controlTrails[0].add(readStick(ADC_MAIN_LH, ADC_MAIN_LV), now);
  controlTrails[1].add(readStick(ADC_MAIN_RH, ADC_MAIN_RV), now);
}

void V12NativeUI::drawControlGimbal(lv_draw_ctx_t* ctx, v12::Painter& ui, int x, int y, int size,
                                   lv_point_t current, const GimbalTrail& trail)
{
  ui.plotFrame(x, y, size, size);
  const auto point = [size](int value) {
    return 5.f + (std::clamp(value, -RESX, RESX) + RESX) * (size - 11) / (2.f * RESX);
  };
  const auto& palette = v12::theme;
  const auto backdrop = ui.layout() == v12::Design::Native || ui.layout() == v12::Design::Atlas
                            ? palette.surface() : palette.panel();
  const auto accent = v12::Theme::readableAccent(palette.accent(), backdrop);
  const auto highlight = lv_color_mix(v12::Theme::textOn(backdrop), accent, LV_OPA_60);
  const uint32_t now = lv_tick_get();
  constexpr uint32_t trailDuration = 440;
  std::array<TrailPoint, GimbalTrail::capacity + 1> path;
  unsigned count = 0;
  for (unsigned i = 0; i <= trail.count; ++i) {
    const auto sample = i == trail.count ? GimbalTrail::Sample{current, now} : trail.at(i);
    const uint32_t age = now - sample.time;
    if (age >= trailDuration &&
        i + 1 < trail.count && now - trail.at(i + 1).time >= trailDuration) continue;
    const TrailPoint next{x + point(sample.position.x), y + point(-sample.position.y),
                         1.f - float(std::min(age, trailDuration)) / trailDuration};
    if (count) {
      const float dx = next.x - path[count - 1].x, dy = next.y - path[count - 1].y;
      if (dx * dx + dy * dy < 0.36f) continue;
    }
    path[count++] = next;
  }
  if (count > 1) {
    path[0].life = 0;
    drawGimbalTrail(ctx, {x, y, size, size}, accent, path.data(), count);
  }
  const int headX = x + std::lround(point(current.x));
  const int headY = y + std::lround(point(-current.y));
  ui.box(headX - 4, headY - 4, 9, 9, accent, accent, 0, 4);
  ui.box(headX - 1, headY - 1, 3, 3, highlight, highlight, 0, 1);

  char reading[24];
  snprintf(reading, sizeof(reading), "X%+d%%   Y%+d%%",
           std::clamp(calcRESXto100(current.x), -100, 100),
           std::clamp(calcRESXto100(current.y), -100, 100));
  ui.label(x - 9, y + size + gimbalReadingGap, size + 18, gimbalReadingHeight, reading,
           v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_CENTER);
}

void V12NativeUI::drawControlMonitor(lv_draw_ctx_t* ctx)
{
  auto ui = detailPainter(ctx);
  const bool fusion = ui.layout() == v12::Design::Fusion;
  ui.title("CONTROLS", nullptr, v12::mainViewTabs(mainViewCount(), mainViewIndex(), true));
  if (!fusion) drawMainViewPages(ui);

  const int potTop = fusion ? 33 : 53;
  const int pots = adcGetMaxInputs(ADC_INPUT_FLEX);
  const int potWidth = 308 / std::max(1, pots);
  const int potOffset = adcGetInputOffset(ADC_INPUT_FLEX);
  const int potHeight = fusion ? 20 : 15;
  for (int i = 0; i < pots; ++i) {
    const int x = 8 + i * potWidth;
    const int position = int(anaIn(potOffset + i)) - RESX;
    ui.panel(x, potTop, potWidth - 3, potHeight);
    ui.label(x + 5, potTop + (fusion ? 3 : 1), 22, 15, adcGetInputLabel(ADC_INPUT_FLEX, i),
             v12::theme.text(), fusion ? FONT(XS) : FONT(XXS));
    char value[8];
    snprintf(value, sizeof(value), "%+d%%", std::clamp(calcRESXto100(position), -100, 100));
    ui.positionTrack(x + 30, potTop + potHeight / 2, potWidth - 79, RESX, position);
    ui.label(x + potWidth - 45, potTop + (fusion ? 3 : 1), 36, 15, value, v12::theme.muted(),
             fusion ? FONT(XS) : FONT(XXS), LV_TEXT_ALIGN_RIGHT);
  }

  const int functionTop = fusion ? 205 : 191;
  const int functionHeight = fusion ? 28 : 24;
  const int controlsCenterY = (potTop + potHeight + functionTop) / 2;
  const int plotSize = fusion ? 86 : 66;
  const int plotTop = fusion ? controlsCenterY -
      (plotSize + gimbalReadingGap + gimbalReadingHeight - trimReadingOffset) / 2 : 83;
  constexpr int left = 32;
  const int right = LCD_W - left - plotSize;
  const int trimRailBottom = fusion ? plotTop + plotSize + trimReadingOffset : 160;
  drawControlGimbal(ctx, ui, left, plotTop, plotSize, readStick(ADC_MAIN_LH, ADC_MAIN_LV),
                    controlTrails[0]);
  drawControlGimbal(ctx, ui, right, plotTop, plotSize, readStick(ADC_MAIN_RH, ADC_MAIN_RV),
                    controlTrails[1]);

  const auto phase = mixerCurrentFlightMode;
  const auto trimRail = [&](int axis, int x, int y, bool vertical) {
    const int trim = inputMappingConvertMode(axis);
    const int mode = getRawTrimValue(phase, trim).mode;
    const auto latch = getTrimLatchMode(phase, trim);
    const bool minus = trimDown(axis * 2);
    const bool plus = trimDown(axis * 2 + 1);
    const bool usesPositions = latch != TrimLatchMode::None || mode == TRIM_MODE_3POS;
    const int limit = usesPositions ? 1 : g_model.extendedTrims ? TRIM_EXTENDED_MAX : TRIM_MAX;
    const int value = latch != TrimLatchMode::None ? latchedTrimPosition(latch, trim) :
                      usesPositions ? int(plus) - int(minus) : getTrimValue(phase, trim);
    const uint8_t toggleBits = latch == TrimLatchMode::DualToggle ? latchedTrimToggleBits(trim) : 0;
    drawTrimRail(ui, x, y, plotSize - 1, vertical, usesPositions || mode != TRIM_MODE_NONE,
                 value, limit, minus, plus, latch, toggleBits);
  };
  trimRail(ADC_MAIN_LH, left, trimRailBottom, false);
  trimRail(ADC_MAIN_LV, 16, plotTop, true);
  trimRail(ADC_MAIN_RV, LCD_W - 17, plotTop, true);
  trimRail(ADC_MAIN_RH, right, trimRailBottom, false);

  const int switches = switchGetMaxSwitches();
  int functions = 0;
  for (int index = 0; index < switches; ++index)
    functions += switchIsCustomSwitch(index);
  const int functionWidth = 308 / std::max(1, functions);
  constexpr int switchSpacing = 21;
  const int firstSwitchX = (LCD_W - (switches - functions - 1) * switchSpacing) / 2;
  const int switchMiddle = fusion ? controlsCenterY +
      (switchLabelOffset - switchDetentSpacing - switchDetentRadius) / 2 : plotTop + plotSize / 2 + 5;
  int switchSlot = 0;
  int functionSlot = 0;
  for (int index = 0; index < switches; ++index) {
    const auto position = switchGetPosition(index);
    if (switchIsCustomSwitch(index)) {
      const int x = 8 + functionSlot++ * functionWidth;
      const int width = functionWidth - 3;
      const bool pressed = position != SWITCH_HW_UP;
      const auto accent = v12::theme.accent();
      ui.panel(x, functionTop, width, functionHeight);
      if (pressed) {
        ui.line(x + 2, functionTop + 2, x + width - 3, functionTop + 2, accent);
        ui.line(x + 2, functionTop + functionHeight - 3, x + width - 3, functionTop + functionHeight - 3, accent);
      }
      ui.label(x + 5, functionTop + (functionHeight - 14) / 2, 24, 14,
               switchGetDefaultName(index), v12::theme.text(), FONT(XXS));
#if defined(FUNCTION_SWITCHES)
      const bool configured = g_model.getSwitchType(index) != SWITCH_NONE;
      const bool active = configured && g_model.cfsState(index);
      const auto outline = configured ? v12::theme.muted() : v12::theme.outline();
      ui.box(x + width - 17, functionTop + (functionHeight - 8) / 2, 12, 8, active ? accent : v12::theme.dashboardBackground(),
             active ? accent : outline, 1, 2);
#endif
    } else {
      drawPhysicalSwitch(ui, firstSwitchX + switchSlot++ * switchSpacing, switchMiddle,
                         index, position);
    }
  }

  ui.footer("L/R  VIEWS", "ENTER  SYSTEM");
}

void V12NativeUI::openControls(bool forModel)
{
  modelControls = forModel;
  screen = Screen::ControlsList;
  selection = scroll = 0;
  controlEditing = false;
  actionMessage.clear();
}

bool V12NativeUI::moveControls(int direction)
{
  if (screen != Screen::ControlsList && screen != Screen::ControlsEditor &&
      screen != Screen::ControlsText) return false;
  const auto list = controlList(modelControls);
  if (list.empty()) return true;
  int count = list.size();
  if (screen == Screen::ControlsEditor) {
    const auto control = list[controlRow];
    const auto fields = controlFields(control, modelControls);
    count = fields.size();
    if (controlEditing) {
      const auto field = fields[selection];
      int next = controlDraftValue + direction;
      while (next >= field.minimum && next <= field.maximum &&
             !valid(control, modelControls, field.key, next)) next += direction;
      if (next >= field.minimum && next <= field.maximum) controlDraftValue = next;
      return true;
    }
  }
  v12::ListCursor cursor(selection, scroll, count, visibleRows(screen));
  cursor.move(direction);
  return true;
}

int V12NativeUI::controlTextCapacity() const
{
  return nameCapacity(controlList(modelControls)[controlRow]);
}

bool V12NativeUI::activateControls()
{
  if (screen != Screen::ControlsList && screen != Screen::ControlsEditor &&
      screen != Screen::ControlsText) return false;
  const auto list = controlList(modelControls);
  if (list.empty()) return true;
  if (screen == Screen::ControlsList) {
    controlRow = selection;
    screen = Screen::ControlsEditor;
    selection = scroll = 0;
    return true;
  }

  const auto control = list[controlRow];
  const auto fields = controlFields(control, modelControls);
  if (screen == Screen::ControlsText) {
    actionMessage.clear();
    auto* name = nameBuffer(control, modelControls);
    if (name) {
      memset(name, 0, nameCapacity(control));
      memcpy(name, editBuffer.data(), std::min<int>(editBuffer.size(), nameCapacity(control)));
      storageDirty(modelControls ? EE_MODEL : EE_GENERAL);
      storageCheck(true);
    }
    backControls();
    return true;
  }

  const auto field = fields[selection];
  const int value = read(control, modelControls, field.key);
  if (isColor(field.key)) {
    openColorPicker(controlName(control) + " / " + field.label, value,
                   [control, model = modelControls, key = field.key](uint32_t rgb) {
                     apply(control, model, key, rgb);
                   });
  } else if (field.key == Key::Name) {
    editBuffer = fieldValue(control, modelControls, field.key, value);
    screen = Screen::ControlsText;
    selection = 0;
    actionMessage.clear();
  } else if (isToggle(field.key)) {
    apply(control, modelControls, field.key, !value);
  } else if (controlEditing) {
    if (valid(control, modelControls, field.key, controlDraftValue))
      apply(control, modelControls, field.key, controlDraftValue);
    controlEditing = false;
  } else if (!openFieldChoice(field.label, value, field.minimum, field.maximum,
                              [control, model = modelControls, field](int option) {
                                return fieldValue(control, model, field.key, option);
                              },
                              [control, model = modelControls, field](int option) {
                                if (valid(control, model, field.key, option)) apply(control, model, field.key, option);
                              },
                              [control, model = modelControls, field](int option) {
                                return valid(control, model, field.key, option);
                              })) {
    controlDraftValue = std::clamp(value, field.minimum, field.maximum);
    controlEditing = true;
  }
  return true;
}

bool V12NativeUI::backControls()
{
  if (screen == Screen::ControlsText) {
    screen = overlayBaseScreen;
    selection = overlayBaseSelection;
    scroll = overlayBaseScroll;
  } else if (screen == Screen::ControlsEditor) {
    if (controlEditing) {
      controlEditing = false;
    } else {
      screen = Screen::ControlsList;
      selection = controlRow;
      scroll = std::max(0, selection - visibleRows(screen) + 1);
    }
  } else if (screen == Screen::ControlsList) {
    if (modelControls) {
      closeModelPage();
    } else {
      closeRadioPage();
    }
  } else {
    return false;
  }
  return true;
}

bool V12NativeUI::drawControls(lv_draw_ctx_t* ctx)
{
  if (screen != Screen::ControlsList && screen != Screen::ControlsEditor) return false;
  const auto controls = controlList(modelControls);
  if (screen == Screen::ControlsList) {
    auto ui = detailPainter(ctx);
    const char* title = ui.layout() == v12::Design::Fusion ? "CONTROLS" : "RADIO CONTROLS";
    ui.title(modelControls ? "FUNCTION SWITCHES" : title, nullptr);
    ui.label(19, ui.columnHeadingY(), 89, 13, "CONTROL", v12::theme.muted(), FONT(XXS));
    ui.label(115, ui.columnHeadingY(), 103, 13, "LIVE POSITION", v12::theme.muted(), FONT(XXS));
    ui.label(224, ui.columnHeadingY(), 69, 13, "ALIAS", v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int index = scroll + i;
      if (index >= static_cast<int>(controls.size())) break;
      const auto control = controls[index];
      const auto name = controlName(control);
      const auto alias = control.kind == Kind::Group ? "" : fieldValue(control, modelControls, Key::Name, 0);
      const int y = ui.tableListY(i);
      const bool focused = index == selection;
      ui.row(y, focused);
      const auto ink = focused ? v12::theme.accent() : v12::theme.muted();
      const bool analog = control.kind == Kind::Stick || control.kind == Kind::Pot;
      using Icon = v12::DesignIcon;
      ui.menuIcon(18, y + 2, analog ? Icon::Channels :
                  control.kind == Kind::Group ? Icon::Model : Icon::Logic, ink);
      ui.label(42, y + 2, 67, 15, name.c_str(), v12::theme.text());
      if (analog) {
        const auto group = control.kind == Kind::Stick ? ADC_INPUT_MAIN : ADC_INPUT_FLEX;
        const int position = calibratedAnalogs[adcGetInputOffset(group) + control.index];
        ui.positionTrack(117, y + 9, 87, RESX, position);
      } else if (control.kind != Kind::Group) {
        const auto type = g_model.getSwitchType(control.index);
        if (type != SWITCH_NONE)
          ui.switchTrack(117, y + 9, 87, type == SWITCH_3POS,
                         v12::liveSwitchPosition(control.index));
      }
      ui.label(216, y + 2, 77, 15, alias.c_str(), v12::theme.text(), FONT(XS),
               LV_TEXT_ALIGN_RIGHT);
      ui.label(298, y + 2, 11, 15, ">", v12::theme.accent());
    }
  } else {
    const auto control = controls[controlRow];
    const auto fields = controlFields(control, modelControls);
    auto ui = detailPainter(ctx);
    ui.title(controlName(control).c_str(), nullptr);
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int index = scroll + i;
      if (index >= static_cast<int>(fields.size())) break;
      const auto field = fields[index];
      const bool edited = controlEditing && index == selection;
      const int value = edited ? controlDraftValue : read(control, modelControls, field.key);
      if (isToggle(field.key)) {
        ui.checkRow(ui.plainListY(i), index == selection, field.label, value != 0);
      } else if (isColor(field.key)) {
        ui.colorRow(ui.plainListY(i), index == selection, field.label, value);
      } else {
        const auto label = fieldValue(control, modelControls, field.key, value);
        ui.valueRow(ui.plainListY(i), index == selection, field.label, label.c_str(), edited);
      }
    }
  }
  auto ui = detailPainter(ctx);
  ui.footer(controlEditing ? "EXIT  CANCEL" : "EXIT  BACK",
            controlEditing ? "ENTER  SAVE" : "ENTER  EDIT",
            screen == Screen::ControlsList && ui.layout() == v12::Design::Fusion ?
              v12::visibleListRange(controls.size(), scroll, visibleRows(screen)) : std::string{});
  return true;
}
