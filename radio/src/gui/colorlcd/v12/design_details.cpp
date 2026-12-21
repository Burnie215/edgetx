/*
 * Compact forms, overlays and instrument frames for the V12 interface designs.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "ui_components.h"

#include <algorithm>
#include <cstring>

namespace v12 {
namespace {

int detailTextWidth(const char* value, LcdFlags font)
{
  const auto* face = getFont(font == FONT(XS) ? FONT(STD) :
                             font == FONT(XXS) ? FONT(XS) : font);
  return lv_txt_get_width(value, std::strlen(value), face, 0, LV_TEXT_FLAG_NONE);
}

}  // namespace

void Painter::detailHeader(int height)
{
  const auto rule = theme.outline();
  const auto ink = theme.accent();
  switch (design) {
    case Design::Orbit:
      box(5, 1, LCD_W - 10, height - 1, theme.panel(), rule, 1, 11);
      box(13, 9, 8, 8, ink, ink, 0, 4);
      break;
    case Design::Vector:
      bevel(0, 0, LCD_W, height, theme.header(), 13);
      line(9, height - 1, LCD_W - 12, height - 1, ink);
      line(10, 10, 17, 15, ink);
      line(17, 15, 23, 8, ink);
      break;
    case Design::Pulse:
      line(8, 3, 8, height - 1, ink);
      line(8, 3, 21, 3, ink);
      line(8, height - 1, 29, height - 1, ink);
      line(36, height - 1, LCD_W - 9, height - 1, rule);
      line(12, 14, 15, 14, ink);
      line(15, 14, 17, 9, ink);
      line(17, 9, 20, 17, ink);
      line(20, 17, 23, 13, ink);
      break;
    case Design::Atlas:
      box(8, 2, LCD_W - 16, height - 1, theme.surface(), rule, 1);
      box(13, 7, 10, 13, theme.panel(), ink, 1);
      line(15, 11, 20, 11, ink);
      line(15, 15, 20, 15, rule);
      break;
    case Design::Stack:
      box(0, 0, LCD_W, height, theme.panel(), theme.panel());
      for (int y : {6, 11, 16}) box(10, y, 13, 3, ink, ink);
      line(0, height - 1, LCD_W - 1, height - 1, rule);
      break;
    case Design::Rail:
      box(0, 0, 27, height, theme.header(), theme.header());
      box(28, 0, LCD_W - 28, height, theme.panel(), theme.panel());
      line(26, 0, 26, height - 1, ink);
      line(0, height - 1, LCD_W - 1, height - 1, rule);
      for (int y : {6, 11, 16}) box(9, y, 8, 2, ink, ink);
      break;
    default:
      break;
  }
}

void Painter::detailFooter(int& left, int& split, int& right)
{
  const auto fill = theme.panel();
  const auto rule = theme.outline();
  const auto ink = theme.accent();
  switch (design) {
    case Design::Orbit:
      box(5, 220, 310, 19, fill, rule, 1, 9);
      line(190, 225, 190, 234, rule);
      left = 14; split = 193; right = 306;
      break;
    case Design::Vector:
      bevel(0, 220, LCD_W, 20, fill, 10);
      line(189, 220, 309, 220, ink);
      left = 14; split = 184; right = 305;
      break;
    case Design::Pulse:
      line(8, 220, 39, 220, ink);
      line(44, 220, 310, 220, rule);
      break;
    case Design::Atlas:
      box(8, 220, 304, 19, theme.surface(), rule, 1);
      line(181, 220, 181, 238, rule);
      left = 13; split = 185; right = 306;
      break;
    case Design::Stack:
      box(8, 221, 175, 18, fill, fill);
      box(185, 221, 127, 18, theme.header(), theme.header());
      break;
    case Design::Rail:
      box(0, 220, 189, 20, fill, fill);
      box(190, 220, 130, 20, theme.header(), theme.header());
      box(190, 220, 2, 20, ink, ink);
      split = 196;
      break;
    default:
      break;
  }
}

void Painter::detailRow(int x, int y, int width, bool focused, int h)
{
  const int end = x + width - 1;
  const auto rule = theme.outline();
  const auto focus = theme.accent();
  const auto fill = design == Design::Fusion ? theme.selectionTint() : theme.header();
  switch (design) {
    case Design::Orbit:
      box(x, y, width, h, focused ? fill : theme.surface(), focused ? focus : rule, 1, 8);
      break;
    case Design::Vector:
      if (focused) {
        bevel(x, y, width, h, fill, 6);
        for (int i = 0; i < 3; ++i) line(x + i * 3, y + 13, x + 5 + i * 3, y + 5, focus);
      } else {
        line(x + 7, y + h - 1, end - 7, y + h - 1, rule);
      }
      break;
    case Design::Pulse:
      line(x + 7, y + h - 1, end - 7, y + h - 1, focused ? focus : rule);
      if (focused) {
        line(x, y + 2, x, y + h - 3, focus);
        line(end, y + 2, end, y + h - 3, focus);
        line(x, y + 2, x + 5, y + 2, focus);
        line(end - 5, y + 2, end, y + 2, focus);
      }
      break;
    case Design::Atlas:
      box(x, y, width, h, focused ? theme.panel() : theme.surface(), focused ? focus : rule, 1);
      if (focused) box(x, y, 3, h, focus, focus);
      break;
    case Design::Stack:
      box(x, y, width, h, focused ? fill : theme.panel(), fill);
      if (focused) line(x, y, end, y, focus);
      break;
    case Design::Rail:
      box(x + 6, y, width - 6, h, focused ? fill : theme.surface(), fill);
      box(x, y, 4, h, focused ? focus : rule, rule);
      break;
    case Design::Fusion:
      if (focused) {
        box(x, y, width, h, fill, fill);
        box(x, y + 2, 2, h - 4, focus, focus);
      }
      line(x + 2, y + h - 1, end - 2, y + h - 1, rule);
      break;
    default:
      break;
  }
}

void Painter::detailTab(int x, int y, int width, int height, bool active)
{
  const auto fill = active ? theme.header() : theme.surface();
  const auto edge = active ? theme.accent() : theme.outline();
  switch (design) {
    case Design::Orbit:
      box(x, y, width, height, fill, edge, 1, 8);
      break;
    case Design::Vector:
      bevel(x, y, width, height, fill, 4);
      line(x + 4, y + height - 1, x + width - 4, y + height - 1, edge);
      break;
    case Design::Pulse:
      if (active) {
        line(x, y + 2, x, y + height - 2, edge);
        line(x + width - 1, y + 2, x + width - 1, y + height - 2, edge);
      }
      line(x + 2, y + height - 1, x + width - 3, y + height - 1, edge);
      break;
    case Design::Atlas:
      box(x, y, width, height, fill, edge, 1);
      break;
    case Design::Stack:
      box(x, y, width, height, fill, edge);
      if (active) line(x, y, x + width - 1, y, edge);
      break;
    case Design::Rail:
      box(x, y, width, height, fill, edge);
      box(x, y, 2, height, edge, edge);
      break;
    case Design::Fusion:
      box(x, y, width, height, fill, edge);
      line(x + 2, y + height - 1, x + width - 3, y + height - 1, edge);
      break;
    default:
      break;
  }
}

void Painter::detailField(int x, int y, int width, const char* name, const char* value,
                          bool focused, bool editing, bool opensPage, LcdFlags valueFont,
                          int trailingSpace, std::optional<DesignIcon> icon, bool enabled)
{
  int left = x + 11;
  int right = x + width - (opensPage ? 17 : 9) - trailingSpace;
  if (design == Design::Rail) left = x + 17;
  if (design == Design::Pulse) left = x + 8;
  if (design == Design::Vector && (focused || icon)) left = x + 16;
  const int iconX = left;
  if (icon) left += 19;
  const int gap = design == Design::Atlas ? 9 : 7;
  const int available = right - left - gap;
  const int nameWidth = detailTextWidth(name, FONT(XS));
  const int valueWidth = detailTextWidth(value, valueFont);
  const int minName = std::min(nameWidth, available / 2);
  const int requestedLabelWidth = !*value ? right - left :
      std::clamp(available - valueWidth, minName, std::min(available - 14, nameWidth + 2));
  const bool columns = design == Design::Atlas || design == Design::Stack ||
                       design == Design::Rail;
  const int labelWidth = *value && columns && requestedLabelWidth < available / 2 &&
                         valueWidth <= available / 2 ? available / 2 : requestedLabelWidth;
  const int valueX = left + labelWidth + gap;
  const auto nameInk = enabled && focused ? theme.text() : theme.muted();
  const auto valueInk = !enabled ? theme.muted() :
      editing ? theme.warm() : focused ? theme.accent() : theme.text();

  row(y, focused, x, width);
  if (icon) menuIcon(iconX, y + 3, *icon, enabled && focused ? theme.accent() : theme.muted());
  label(left, y + 2, labelWidth, 15, name, nameInk);
  if (*value) {
    const bool leftAligned = design == Design::Stack || design == Design::Pulse ||
                             design == Design::Rail;
    int start = valueX;
    if (design == Design::Atlas) line(valueX - 4, y + 3, valueX - 4, y + 15, theme.outline());
    if (design == Design::Orbit && focused && right - start >= valueWidth + 8) {
      box(right - valueWidth - 8, y + 2, valueWidth + 9, 15, theme.background(), theme.background(), 0, 7);
      right -= 4;
    }
    label(start, y + (valueFont == FONT(XXS) ? 3 : 2), right - start, 15, value,
          valueInk, valueFont, leftAligned ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT);
  }
  if (opensPage) detailMarker(x + width - 12, y + 9, theme.accent());
}

void Painter::detailMarker(int x, int y, lv_color_t ink)
{
  switch (design) {
    case Design::Orbit:
      box(x - 2, y - 5, 10, 11, theme.panel(), ink, 1, 5);
      break;
    case Design::Pulse:
      line(x - 1, y, x + 5, y, ink);
      break;
    case Design::Atlas:
      box(x - 2, y - 5, 10, 11, theme.panel(), theme.outline(), 1);
      break;
    default:
      break;
  }
  line(x + 1, y - 3, x + 4, y, ink);
  line(x + 4, y, x + 1, y + 3, ink);
}

void Painter::panel(int x, int y, int w, int h, bool caution, std::optional<lv_color_t> color)
{
  if (!color && design == Design::Atlas) color = theme.surface();
  const auto fill = color ? *color : theme.panel();
  const auto edge = caution ? theme.warm() : theme.outline();
  switch (design) {
    case Design::Orbit:
      box(x, y, w, h, fill, edge, 1, 9);
      break;
    case Design::Vector:
      bevel(x, y, w, h, fill, 10);
      line(x + 10, y, x + w - 11, y, edge);
      break;
    case Design::Pulse:
      box(x, y, w, h, fill, fill);
      line(x, y, x + 14, y, edge);
      line(x, y, x, y + 12, edge);
      line(x + w - 15, y + h - 1, x + w - 1, y + h - 1, edge);
      line(x + w - 1, y + h - 13, x + w - 1, y + h - 1, edge);
      break;
    case Design::Atlas:
      box(x, y, w, h, fill, edge, 1);
      break;
    case Design::Stack:
      box(x, y, w, h, fill, fill);
      box(x, y, w, 2, caution ? edge : theme.header(), edge);
      break;
    case Design::Rail:
      box(x + 4, y, w - 4, h, fill, fill);
      box(x, y, 3, h, edge, edge);
      break;
    case Design::Fusion:
      box(x, y, w, h, fill, edge, 1);
      if (caution) box(x, y + 2, 2, h - 4, edge, edge);
      break;
    default:
      bevel(x, y, w, h, fill);
      if (caution) box(x, y + 5, 3, h - 10, edge, edge);
      break;
  }
}

void Painter::zone(int x, int y, int w, int h, bool selected, bool assigned)
{
  const auto ink = selected ? theme.accent() : assigned ? theme.muted() : theme.outline();
  const auto fill = selected || assigned ? theme.header() : theme.surface();
  const int radius = w < 8 || h < 8 ? 0 : design == Design::Orbit ? 5 :
      design == Design::Native ? 2 : 0;
  box(x, y, w, h, fill, ink, 1, radius);
  if (!selected || w < 9 || h < 8) return;
  if (design == Design::Stack || design == Design::Vector)
    box(x + 2, y + 2, w - 4, 2, ink, ink);
  if (design == Design::Rail || design == Design::Fusion)
    box(x + 2, y + 2, 2, h - 4, ink, ink);
  if (design == Design::Pulse || design == Design::Atlas)
    box(x + 2, y + 2, 3, 3, ink, ink);
}

void Painter::metric(int x, int y, int width, const char* name, const char* reading)
{
  constexpr int height = 36;
  auto align = LV_TEXT_ALIGN_LEFT;
  int labelX = x + 7, labelY = y + 2, readY = y + 15;
  auto labelInk = theme.muted();
  if (design == Design::Native) {
    box(x, y, width, height, theme.panel(), theme.outline(), 1, 3);
  } else {
    panel(x, y, width, height);
    switch (design) {
      case Design::Orbit:
        align = LV_TEXT_ALIGN_CENTER;
        labelY = y + 20;
        readY = y + 3;
        break;
      case Design::Vector:
        align = LV_TEXT_ALIGN_RIGHT;
        labelInk = theme.accent();
        break;
      case Design::Pulse:
        labelY = y + 19;
        readY = y + 2;
        break;
      case Design::Atlas:
        line(x + 1, y + 15, x + width - 2, y + 15, theme.outline());
        readY = y + 18;
        break;
      case Design::Stack:
        box(x + 1, y + 2, width - 2, 14, theme.header(), theme.header());
        labelInk = theme.text();
        readY = y + 17;
        break;
      case Design::Rail:
        labelX = x + 12;
        labelInk = theme.accent();
        break;
      default:
        break;
    }
  }
  const int textWidth = x + width - labelX - 7;
  label(labelX, labelY, textWidth, 14, name, labelInk, FONT(XXS), align);
  label(labelX, readY, textWidth, 16, reading, theme.text(), FONT(XS), align);
}

void Painter::navigationRow(int y, bool focused, DesignIcon icon, const char* name,
                            const char* detail, bool enabled, int width)
{
  detailField(8, y, width, name, detail, focused, false, enabled, FONT(XXS), 0, icon, enabled);
}

void Painter::previewRow(int y, bool focused, DesignIcon icon, const char* name, const char* detail)
{
  row(y, focused);
  const int left = design == Design::Rail ? 25 : 21;
  menuIcon(left, y + 3, icon, focused ? theme.accent() : theme.muted());
  label(left + 18, y + 2, 148 - left, 15, name, focused ? theme.text() : theme.muted());
  label(200, y + 3, 92, 14, detail, theme.muted(), FONT(XXS),
        design == Design::Pulse ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT);
  if (design == Design::Native) label(296, y + 2, 12, 15, ">", theme.accent());
  else detailMarker(300, y + 9, theme.accent());
}

}  // namespace v12
