/*
 * Drawing surface for the V12 interface designs.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "design_canvas.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <lvgl/src/draw/sw/lv_draw_sw_blend.h>

#include "edgetx.h"
#include "fonts.h"
#include "hal/adc_driver.h"
#include "radio_fields.h"
#include "sdcard.h"
#include "storage/sdcard_common.h"
#include "ui_components.h"

namespace v12 {
namespace {

constexpr std::array<const char*, 2> configPaths{
    THEMES_PATH "/v12-design-a.txt", THEMES_PATH "/v12-design-b.txt"};
constexpr char currentLayoutFormat[] = "V12D3";

constexpr std::array<const char*, static_cast<size_t>(Design::Count)> names{
    "Native", "Orbit", "Vector", "Pulse", "Atlas", "Stack", "Rail", "Fusion"};
static_assert(2 * unsigned(Design::Count) <= 16, "Two library preference bits per layout");

uint32_t configCheck(uint32_t generation, unsigned design, uint32_t libraryViews,
                     bool currentFormat)
{
  return (generation * 16777619u) ^ (design + 0x10371471u) ^
         (libraryViews * 0x9e3779b9u) ^ (currentFormat ? 0x56313233u : 0u);
}

struct SavedLayout {
  Design design;
  uint32_t generation;
  uint16_t libraryViews;
  bool currentFormat;
};

bool readNumber(const char*& next, uint32_t& result, char delimiter)
{
  if (*next < '0' || *next > '9') return false;
  result = 0;
  do {
    const unsigned digit = *next++ - '0';
    if (result > (UINT32_MAX - digit) / 10) return false;
    result = result * 10 + digit;
  } while (*next >= '0' && *next <= '9');
  if (*next != delimiter) return false;
  ++next;
  return true;
}

std::optional<SavedLayout> readLayout(const char* path)
{
  FIL file;
  if (f_open(&file, path, FA_READ) != FR_OK) return {};
  char buffer[52]{};
  UINT length = 0;
  const auto status = f_read(&file, buffer, sizeof(buffer) - 1, &length);
  f_close(&file);
  const bool hasLibraryViews = std::strncmp(buffer, "V12D1 ", 6) != 0;
  const bool currentFormat = std::strncmp(buffer, currentLayoutFormat, 5) == 0 && buffer[5] == ' ';
  const char* next = buffer + 6;
  uint32_t generation, checksum, design, libraryViews = 0;
  if (status != FR_OK ||
      (hasLibraryViews && !currentFormat && std::strncmp(buffer, "V12D2 ", 6) != 0) ||
      !readNumber(next, generation, ' ') || !readNumber(next, design, ' ') ||
      (hasLibraryViews && !readNumber(next, libraryViews, ' ')) ||
      !readNumber(next, checksum, '\n') || next != buffer + length ||
      design >= unsigned(Design::Count) || libraryViews >= (1u << (2 * unsigned(Design::Count))) ||
      checksum != configCheck(generation, design, libraryViews, currentFormat))
    return {};
  return SavedLayout{static_cast<Design>(design), generation, static_cast<uint16_t>(libraryViews),
                     currentFormat};
}

const lv_font_t* fontFor(DesignFont size)
{
  switch (size) {
    case DesignFont::Small: return getFont(FONT(XS));
    case DesignFont::Bold: return getFont(FONT(BOLD));
    case DesignFont::Value: return getFont(FONT(L));
    case DesignFont::Hero: return getFont(FONT(XL));
    default: return getFont(FONT(STD));
  }
}

const char* shortFusionTitle(const std::string& title)
{
  static constexpr struct {
    const char* full;
    const char* compact;
  } names[] = {
      {"CUSTOM SCREENS", "CUSTOM VIEWS"},
      {"FUNCTION SWITCHES", "FUNC SWITCHES"},
      {"GLOBAL FUNCTIONS", "GLOBAL FUNCS"},
      {"GLOBAL VARIABLES", "GLOBAL VARS"},
      {"LOGICAL SWITCHES", "LOGIC SW."},
      {"RADIO CONTROLS", "CONTROLS"},
      {"SPECIAL FUNCTIONS", "SPECIAL FUNCS"},
  };
  for (const auto& name : names)
    if (title == name.full) return name.compact;
  return title.c_str();
}

bool newer(uint32_t a, uint32_t b)
{
  return a != b && (a - b) < 0x80000000u;
}

}  // namespace

const char* designName(Design design)
{
  return names[static_cast<size_t>(design)];
}

std::string visibleListRange(int total, int offset, int rows)
{
  if (total <= rows || offset >= total) return {};
  return std::to_string(offset + 1) + "-" + std::to_string(std::min(total, offset + rows)) +
         "/" + std::to_string(total);
}

void DesignSelection::load()
{
  *this = DesignSelection{};
  for (int i = 0; i < int(configPaths.size()); ++i) {
    const auto candidate = readLayout(configPaths[i]);
    if (candidate && (savedSlot < 0 || newer(candidate->generation, generation))) {
      // Older records keep their library preferences. Fusion is selected on upgrade.
      selected = candidate->currentFormat ? candidate->design : defaultDesign;
      generation = candidate->generation;
      libraryViews = candidate->libraryViews;
      savedSlot = i;
    }
  }
}

bool DesignSelection::choose(Design design)
{
  selected = design;
  if (sdCheckAndCreateDirectory(THEMES_PATH)) return false;
  const int next = savedSlot == 0 ? 1 : 0;
  const auto sequence = generation + 1;
  FIL file;
  if (f_open(&file, configPaths[next], FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
  char buffer[52];
  const int length = snprintf(buffer, sizeof(buffer), "%s %lu %u %u %lu\n", currentLayoutFormat,
                             static_cast<unsigned long>(sequence), unsigned(design), unsigned(libraryViews),
                             static_cast<unsigned long>(configCheck(sequence, unsigned(design), libraryViews,
                                                                    true)));
  UINT written = 0;
  const auto status = f_write(&file, buffer, length, &written);
  if (f_close(&file) != FR_OK || status != FR_OK || written != unsigned(length)) return false;
  const auto saved = readLayout(configPaths[next]);
  if (!saved || !saved->currentFormat || saved->generation != sequence || saved->design != selected ||
      saved->libraryViews != libraryViews) return false;
  savedSlot = next;
  generation = sequence;
  return true;
}

bool DesignSelection::libraryGrid() const
{
  const unsigned preference = (libraryViews >> (2 * unsigned(selected))) & 3u;
  if (preference == 1 || preference == 2) return preference == 1;
  return selected != Design::Atlas && selected != Design::Stack && selected != Design::Fusion;
}

bool DesignSelection::setLibraryGrid(bool grid)
{
  const unsigned shift = 2 * unsigned(selected);
  libraryViews = (libraryViews & ~(3u << shift)) | ((grid ? 1u : 2u) << shift);
  return choose(selected);
}

DesignCanvas::DesignCanvas(lv_draw_ctx_t* context, Design design, const Theme& palette, bool dashboard)
    : DesignCanvas(context, design, palette, dashboard ? palette.dashboardBackground() : palette.background())
{
}

DesignCanvas::DesignCanvas(lv_draw_ctx_t* context, Design design, const Theme& palette, lv_color_t backdrop)
    : style(design), background(backdrop),
      surface(palette.surface()),
      selected(palette.selectionTint()),
      rule(palette.outline()), muted(Theme::mutedOn(background)), ink(Theme::textOn(background)),
      accent(palette.accent()), warning(palette.warm()), ctx(context)
{
}

void DesignCanvas::fill(DesignBox box, lv_color_t color, int corner)
{
  if (box.w <= 0 || box.h <= 0) return;
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.bg_color = color;
  dsc.bg_opa = LV_OPA_COVER;
  dsc.radius = corner;
  const lv_area_t area{lv_coord_t(box.x), lv_coord_t(box.y),
                       lv_coord_t(box.right()), lv_coord_t(box.bottom())};
  lv_draw_rect(ctx, &dsc, &area);
}

void DesignCanvas::colorRow(int x, int y, const lv_color_t* pixels, int width)
{
  const lv_area_t row{lv_coord_t(x), lv_coord_t(y), lv_coord_t(x + width - 1), lv_coord_t(y)};
  lv_draw_sw_blend_dsc_t blend{};
  blend.blend_area = &row;
  blend.src_buf = pixels;
  blend.opa = LV_OPA_COVER;
  lv_draw_sw_blend(ctx, &blend);
}

void DesignCanvas::border(DesignBox box, lv_color_t color, int corner)
{
  if (box.w <= 0 || box.h <= 0) return;
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.bg_opa = LV_OPA_TRANSP;
  dsc.border_color = color;
  dsc.border_opa = LV_OPA_COVER;
  dsc.border_width = 1;
  dsc.radius = corner;
  const lv_area_t area{lv_coord_t(box.x), lv_coord_t(box.y),
                       lv_coord_t(box.right()), lv_coord_t(box.bottom())};
  lv_draw_rect(ctx, &dsc, &area);
}

void DesignCanvas::line(int x, int y, int endX, int endY, lv_color_t color)
{
  lv_draw_line_dsc_t dsc;
  lv_draw_line_dsc_init(&dsc);
  dsc.color = color;
  dsc.width = 1;
  const lv_point_t first{lv_coord_t(x), lv_coord_t(y)};
  const lv_point_t last{lv_coord_t(endX), lv_coord_t(endY)};
  lv_draw_line(ctx, &dsc, &first, &last);
}

void drawPlotTrace(lv_draw_ctx_t* ctx, DesignBox box, const PlotPoint* points,
                   int count, lv_color_t color, int width)
{
  if (count < 2) return;
  const int left = std::max<int>(box.x, ctx->clip_area->x1);
  const int right = std::min<int>(box.right(), ctx->clip_area->x2);
  const int top = std::max({box.y, int(ctx->clip_area->y1), 0});
  const int bottom = std::min({box.bottom(), int(ctx->clip_area->y2), LCD_H - 1});
  if (left > right || top > bottom) return;

  const float edge = (width + 1) * 0.5f;
  const float inner = edge - 1;
  const float edgeSquared = edge * edge;
  const float innerSquared = inner * inner;
  std::array<lv_opa_t, LCD_H> mask;
  int first = 0;
  for (int x = left; x <= right; ++x) {
    while (first + 1 < count && points[first + 1].x < x - edge) ++first;
    if (first + 1 == count) break;

    std::fill(mask.begin() + top, mask.begin() + bottom + 1, LV_OPA_TRANSP);
    int from = bottom + 1, to = top - 1;
    for (int i = first; i + 1 < count && points[i].x <= x + edge; ++i) {
      const auto a = points[i];
      const auto b = points[i + 1];
      const float dx = b.x - a.x, dy = b.y - a.y;
      const float px = x - a.x;
      const float lengthSquared = dx * dx + dy * dy;
      const float inverseLength = lengthSquared > 0 ? 1.f / lengthSquared : 0.f;
      const float y1 = dx > 0 ? a.y + dy * std::clamp((px - edge) / dx, 0.f, 1.f) : a.y;
      const float y2 = dx > 0 ? a.y + dy * std::clamp((px + edge) / dx, 0.f, 1.f) : b.y;
      const int low = std::max(top, int(std::ceil(std::min(y1, y2) - edge)));
      const int high = std::min(bottom, int(std::floor(std::max(y1, y2) + edge)));
      for (int y = low; y <= high; ++y) {
        const float py = y - a.y;
        const float t = std::clamp((px * dx + py * dy) * inverseLength, 0.f, 1.f);
        const float ox = px - t * dx, oy = py - t * dy;
        const float distanceSquared = ox * ox + oy * oy;
        if (distanceSquared >= edgeSquared) continue;
        const auto opacity = distanceSquared <= innerSquared ? LV_OPA_COVER :
            lv_opa_t(255 * (edge - std::sqrt(distanceSquared)) + 0.5f);
        mask[y] = std::max<lv_opa_t>(mask[y], opacity);
        from = std::min(from, y);
        to = std::max(to, y);
      }
    }
    if (from > to) continue;
    // Blend once per pixel so adjacent segments do not brighten their joins.
    const lv_area_t column{lv_coord_t(x), lv_coord_t(from), lv_coord_t(x), lv_coord_t(to)};
    lv_draw_sw_blend_dsc_t blend{};
    blend.blend_area = blend.mask_area = &column;
    blend.color = color;
    blend.mask_buf = mask.data() + from;
    blend.mask_res = LV_DRAW_MASK_RES_CHANGED;
    blend.opa = LV_OPA_COVER;
    lv_draw_sw_blend(ctx, &blend);
  }
}

void DesignCanvas::plotTrace(DesignBox box, const PlotPoint* points, int count, int width)
{
  drawPlotTrace(ctx, box, points, count, accent, width);
}

void DesignCanvas::dot(int x, int y, int radius, lv_color_t color)
{
  fill({x - radius, y - radius, 2 * radius + 1, 2 * radius + 1}, color, radius + 1);
}

void DesignCanvas::arc(int x, int y, int radius, int first, int last, lv_color_t color, int width)
{
  lv_draw_arc_dsc_t dsc;
  lv_draw_arc_dsc_init(&dsc);
  dsc.color = color;
  dsc.width = width;
  const lv_point_t center{lv_coord_t(x), lv_coord_t(y)};
  lv_draw_arc(ctx, &dsc, &center, radius, first, last);
}

void DesignCanvas::text(int x, int y, int width, const std::string& value, lv_color_t color,
                        DesignFont font, lv_text_align_t align)
{
  if (width <= 0 || value.empty()) return;
  lv_draw_label_dsc_t dsc;
  lv_draw_label_dsc_init(&dsc);
  dsc.font = fontFor(font);
  dsc.color = color.full == accent.full ? Theme::readableAccent(color, background) : color;
  dsc.align = align;
  dsc.flag = LV_TEXT_FLAG_EXPAND;

  const auto fits = [&](const std::string& candidate) {
    return lv_txt_get_width(candidate.c_str(), candidate.size(), dsc.font, 0,
                            LV_TEXT_FLAG_NONE) <= width;
  };
  const char* shown = value.c_str();
  std::string cropped;
  if (!fits(value)) {
    uint32_t length = value.size();
    do {
      _lv_txt_encoded_prev(value.c_str(), &length);
      cropped = value.substr(0, length) + "...";
    } while (length && !fits(cropped));
    if (!fits(cropped)) return;
    shown = cropped.c_str();
  }
  const lv_area_t area{lv_coord_t(x), lv_coord_t(y), lv_coord_t(x + width - 1),
                       lv_coord_t(y + dsc.font->line_height - 1)};
  lv_draw_label(ctx, &dsc, &area, shown, nullptr);
}

void DesignCanvas::rowText(int x, int y, int width, const std::string& value, lv_color_t color,
                           bool active, DesignFont font, lv_text_align_t align)
{
  if (active && lv_txt_get_width(value.c_str(), value.size(), fontFor(DesignFont::Bold),
                                 0, LV_TEXT_FLAG_NONE) <= width) {
    text(x, y - (font == DesignFont::Small), width, value, color, DesignFont::Bold, align);
  } else {
    text(x, y, width, value, color, font, align);
  }
}

void DesignCanvas::corners(DesignBox box, int size, lv_color_t color)
{
  for (const int x : {box.x, box.right()}) {
    for (const int y : {box.y, box.bottom()}) {
      line(x, y, x + (x == box.x ? size : -size), y, color);
      line(x, y, x, y + (y == box.y ? size : -size), color);
    }
  }
}

void DesignCanvas::clipped(DesignBox box, lv_color_t fillColor, lv_color_t edge, int cut)
{
  fill({box.x + cut, box.y, box.w - 2 * cut, box.h}, fillColor);
  fill({box.x, box.y + cut, box.w, box.h - 2 * cut}, fillColor);
  for (int i = 0; i < cut; ++i) {
    const int gap = cut - i;
    fill({box.x + gap, box.y + i, box.w - 2 * gap, 1}, fillColor);
    fill({box.x + gap, box.bottom() - i, box.w - 2 * gap, 1}, fillColor);
  }
  for (const int y : {box.y, box.bottom()}) {
    line(box.x + cut, y, box.right() - cut, y, edge);
    const int inner = y + (y == box.y ? cut : -cut);
    line(box.x, inner, box.x + cut, y, edge);
    line(box.right(), inner, box.right() - cut, y, edge);
  }
  line(box.x, box.y + cut, box.x, box.bottom() - cut, edge);
  line(box.right(), box.y + cut, box.right(), box.bottom() - cut, edge);
}

void DesignCanvas::frame(DesignBox box, bool active)
{
  const auto edge = active ? accent : rule;
  if (style == Design::Vector) {
    clipped(box, active ? selected : surface, edge, 5);
  } else if (style == Design::Pulse || style == Design::Atlas) {
    fill(box, active ? selected : surface);
    corners(box, style == Design::Pulse ? 6 : 4, edge);
  } else {
    fill(box, active ? selected : surface, style == Design::Orbit ? 6 : 0);
    border(box, edge, style == Design::Orbit ? 6 : 0);
  }
}

void DesignCanvas::focus(DesignBox box)
{
  if (style == Design::Pulse || style == Design::Atlas)
    corners(box, 7, accent);
  else if (style == Design::Vector) {
    line(box.x + 5, box.y, box.right() - 5, box.y, accent);
    line(box.x + 5, box.bottom(), box.right() - 5, box.bottom(), accent);
  } else
    border(box, accent, style == Design::Orbit ? 6 : 0);
}

void DesignCanvas::selectionRow(DesignBox box, bool active)
{
  if (active && (style == Design::Orbit || style == Design::Vector)) {
    frame(box, true);
    return;
  }
  if (active) {
    fill(box, selected);
    if (style == Design::Pulse || style == Design::Atlas) corners(box, 5, accent);
    else if (style == Design::Rail) border(box, accent, 3);
    else if (style == Design::Fusion) fill({box.x, box.y + 2, 2, box.h - 4}, accent);
    else fill({box.x, box.y, 3, box.h}, accent);
  }
  line(box.x + 2, box.bottom(), box.right() - 2, box.bottom(), rule);
}

void DesignCanvas::icon(DesignIcon glyph, int x, int y, lv_color_t color)
{
  const auto stroke = [&](int ax, int ay, int bx, int by) {
    line(x + ax, y + ay, x + bx, y + by, color);
  };
  switch (glyph) {
    case DesignIcon::Flight:
      stroke(6, 0, 6, 13); stroke(1, 8, 6, 4); stroke(6, 4, 11, 8);
      stroke(3, 12, 6, 10); stroke(6, 10, 9, 12);
      break;
    case DesignIcon::Channels:
      for (int i = 0; i < 3; ++i) {
        stroke(3 + 4 * i, 1, 3 + 4 * i, 12);
        stroke(1 + 4 * i, 4 + 2 * i, 5 + 4 * i, 4 + 2 * i);
      }
      break;
    case DesignIcon::Logic:
      stroke(1, 10, 4, 10); stroke(4, 10, 4, 3); stroke(4, 3, 9, 3);
      stroke(9, 3, 9, 10); stroke(9, 10, 12, 10);
      break;
    case DesignIcon::Model:
      stroke(1, 5, 6, 2); stroke(6, 2, 12, 5); stroke(12, 5, 6, 8);
      stroke(6, 8, 1, 5); stroke(1, 8, 6, 11); stroke(6, 11, 12, 8);
      break;
    case DesignIcon::Radio:
      stroke(6, 6, 6, 13); stroke(3, 11, 6, 6); stroke(6, 6, 9, 11);
      arc(x + 6, y + 6, 5, 205, 335, color);
      dot(x + 6, y + 5, 1, color);
      break;
    case DesignIcon::Screen:
    case DesignIcon::Widget:
      border({x + 1, y + 2, 11, 8}, color);
      if (glyph == DesignIcon::Widget) stroke(5, 2, 5, 10);
      else stroke(4, 12, 9, 12);
      break;
    case DesignIcon::Tools:
      stroke(2, 11, 9, 4); stroke(9, 4, 9, 1); stroke(9, 4, 12, 4);
      stroke(4, 11, 11, 4); stroke(2, 9, 4, 11);
      break;
    case DesignIcon::Star:
      stroke(6, 0, 8, 4); stroke(8, 4, 12, 5); stroke(12, 5, 9, 8);
      stroke(9, 8, 10, 12); stroke(10, 12, 6, 10); stroke(6, 10, 2, 12);
      stroke(2, 12, 3, 8); stroke(3, 8, 0, 5); stroke(0, 5, 4, 4); stroke(4, 4, 6, 0);
      break;
    case DesignIcon::Grid:
      for (int i = 0; i < 4; ++i)
        border({x + 1 + 6 * (i % 2), y + 1 + 6 * (i / 2), 5, 5}, color);
      break;
    case DesignIcon::Table:
      for (int i = 0; i < 3; ++i) {
        stroke(0, 3 + 4 * i, 2, 3 + 4 * i);
        stroke(5, 3 + 4 * i, 12, 3 + 4 * i);
      }
      break;
    case DesignIcon::Plus:
      stroke(1, 6, 11, 6); stroke(6, 1, 6, 11);
      break;
    case DesignIcon::Settings:
      arc(x + 6, y + 6, 4, 0, 360, color);
      dot(x + 6, y + 6, 1, color);
      stroke(6, 0, 6, 2); stroke(6, 10, 6, 12);
      stroke(0, 6, 2, 6); stroke(10, 6, 12, 6);
      stroke(2, 2, 3, 3); stroke(9, 9, 10, 10);
      stroke(2, 10, 3, 9); stroke(9, 3, 10, 2);
      break;
    case DesignIcon::Sound:
      stroke(0, 4, 3, 4); stroke(0, 4, 0, 8); stroke(0, 8, 3, 8);
      stroke(3, 4, 6, 1); stroke(3, 8, 6, 11); stroke(6, 1, 6, 11);
      arc(x + 6, y + 6, 3, 310, 50, color);
      arc(x + 6, y + 6, 6, 315, 45, color);
      break;
    case DesignIcon::Warning:
      stroke(6, 0, 12, 11); stroke(12, 11, 0, 11); stroke(0, 11, 6, 0);
      stroke(6, 4, 6, 7); dot(x + 6, y + 9, 0, color);
      break;
    case DesignIcon::Clock:
      arc(x + 6, y + 6, 6, 0, 360, color);
      stroke(6, 2, 6, 6); stroke(6, 6, 9, 8);
      break;
    case DesignIcon::Mixer:
      for (int yy : {2, 6, 10}) {
        stroke(0, yy, 3, yy); stroke(3, yy, 7, 6);
      }
      stroke(7, 6, 12, 6); stroke(9, 3, 12, 6); stroke(9, 9, 12, 6);
      break;
    case DesignIcon::Output:
      stroke(5, 1, 1, 1); stroke(1, 1, 1, 11); stroke(1, 11, 5, 11);
      stroke(4, 6, 12, 6); stroke(9, 3, 12, 6); stroke(9, 9, 12, 6);
      break;
    case DesignIcon::Variable:
      stroke(3, 1, 1, 1); stroke(1, 1, 1, 11); stroke(1, 11, 3, 11);
      stroke(9, 1, 11, 1); stroke(11, 1, 11, 11); stroke(11, 11, 9, 11);
      stroke(4, 4, 8, 8); stroke(4, 8, 8, 4);
      break;
    case DesignIcon::Curve:
      stroke(0, 0, 0, 12); stroke(0, 12, 12, 12);
      stroke(2, 9, 5, 8); stroke(5, 8, 7, 4); stroke(7, 4, 11, 2);
      break;
    case DesignIcon::Script:
      stroke(3, 3, 0, 6); stroke(0, 6, 3, 9);
      stroke(9, 3, 12, 6); stroke(12, 6, 9, 9);
      stroke(7, 2, 5, 10);
      break;
    case DesignIcon::Note:
      stroke(2, 0, 8, 0); stroke(8, 0, 11, 3);
      stroke(11, 3, 11, 12); stroke(11, 12, 2, 12); stroke(2, 12, 2, 0);
      stroke(8, 0, 8, 3); stroke(8, 3, 11, 3);
      stroke(4, 6, 9, 6); stroke(4, 9, 9, 9);
      break;
    case DesignIcon::Scope:
      border({x, y + 1, 13, 11}, color);
      stroke(2, 7, 4, 7); stroke(4, 7, 6, 3); stroke(6, 3, 8, 9); stroke(8, 9, 10, 6);
      break;
    case DesignIcon::Storage:
      stroke(4, 0, 11, 0); stroke(11, 0, 11, 12); stroke(11, 12, 1, 12);
      stroke(1, 12, 1, 3); stroke(1, 3, 4, 0);
      for (int xx : {5, 7, 9}) stroke(xx, 2, xx, 5);
      break;
    case DesignIcon::Reset:
      arc(x + 6, y + 6, 5, 300, 225, color);
      stroke(2, 1, 2, 5); stroke(2, 5, 6, 4);
      break;
    case DesignIcon::Info:
      arc(x + 6, y + 6, 6, 0, 360, color);
      dot(x + 6, y + 3, 0, color); stroke(6, 6, 6, 9);
      break;
    case DesignIcon::Trainer:
      dot(x + 3, y + 3, 1, color); dot(x + 9, y + 3, 1, color);
      arc(x + 3, y + 10, 3, 180, 360, color);
      arc(x + 9, y + 10, 3, 180, 360, color);
      break;
    case DesignIcon::Appearance:
      arc(x + 6, y + 6, 6, 0, 360, color);
      for (int xx = 3; xx <= 9; xx += 3)
        stroke(xx, 8 - xx + 2, xx, 10);
      break;
    case DesignIcon::Key:
      border({x, y + 2, 13, 9}, color, 2);
      stroke(6, 4, 8, 6); stroke(8, 6, 6, 8);
      break;
    case DesignIcon::Target:
      arc(x + 6, y + 6, 4, 0, 360, color);
      stroke(0, 6, 3, 6); stroke(9, 6, 12, 6);
      stroke(6, 0, 6, 3); stroke(6, 9, 6, 12);
      dot(x + 6, y + 6, 0, color);
      break;
    case DesignIcon::Pin:
      arc(x + 6, y + 5, 4, 160, 20, color);
      stroke(2, 6, 6, 12); stroke(10, 6, 6, 12);
      dot(x + 6, y + 5, 1, color);
      break;
    case DesignIcon::Image:
      border({x, y + 1, 13, 11}, color);
      stroke(1, 9, 5, 5); stroke(5, 5, 9, 9); stroke(9, 9, 11, 7);
      dot(x + 9, y + 4, 1, color);
      break;
    case DesignIcon::Label:
      stroke(0, 6, 5, 1); stroke(5, 1, 12, 1); stroke(12, 1, 12, 8);
      stroke(12, 8, 7, 12); stroke(7, 12, 0, 6);
      dot(x + 9, y + 4, 1, color);
      break;
    case DesignIcon::Shield:
      stroke(1, 2, 6, 0); stroke(6, 0, 11, 2); stroke(11, 2, 10, 8);
      stroke(10, 8, 6, 12); stroke(6, 12, 2, 8); stroke(2, 8, 1, 2);
      stroke(4, 6, 6, 8); stroke(6, 8, 8, 4);
      break;
    case DesignIcon::Folder:
      stroke(0, 3, 5, 3); stroke(5, 3, 6, 5); stroke(6, 5, 12, 5);
      stroke(12, 5, 12, 11); stroke(12, 11, 0, 11); stroke(0, 11, 0, 3);
      break;
    case DesignIcon::Gimbals:
      for (int center : {3, 10}) {
        stroke(center - 2, 7, center + 2, 7);
        stroke(center, 5, center, 9);
        dot(x + center, y + 7, 1, color);
      }
      break;
  }
}

void DesignCanvas::fusionHeader(const std::string& title, const std::string& context,
                                const DesignTabs& tabs)
{
  constexpr int height = 28, tabWidth = 20, right = 312, titleStart = 29;
  fill({0, 0, 23, height}, selected);
  line(23, 0, 23, height - 1, rule);
  line(0, height - 1, 319, height - 1, rule);
  const auto tabInk = Theme::readableAccent(accent, background);
  for (int y : {7, 12, 17}) fill({7, y, 9, 2}, tabInk);

  const bool dashboardStatus = tabs.dashboard && theme.dashboardHeader != DashboardHeader::Extended;
  const int tabEnd = dashboardStatus ? 255 : right;
  const int count = std::min(tabs.count, dashboardStatus ? 6 : SectionTabs::capacity);
  const int first = tabs.first(count);
  const int tabStart = tabEnd - count * tabWidth;
  std::string status = context;
  if (tabs.dashboard) {
    status.clear();
    if (theme.dashboardHeader == DashboardHeader::Time) {
      int parts[6];
      readRadioClock(parts);
      char time[8];
      snprintf(time, sizeof(time), "%02d:%02d", parts[3], parts[4]);
      status = time;
    } else if (theme.dashboardHeader == DashboardHeader::Voltage) {
      const auto voltage = getBatteryVoltage();
      status = voltage ? getValueWithUnit(voltage, UNIT_VOLTS, PREC2) : "-- V";
    }
  }
  const int titleEnd = count ? tabStart : status.empty() ? right : 197;
  const int titleWidth = titleEnd - titleStart - 4;
  const int boldWidth = lv_txt_get_width(title.c_str(), title.size(), fontFor(DesignFont::Bold),
                                         0, LV_TEXT_FLAG_NONE);
  const char* shown = boldWidth <= titleWidth ? title.c_str() : shortFusionTitle(title);
  text(titleStart, 6, titleWidth, shown, ink, DesignFont::Bold);
  for (int i = 0; i < count; ++i) {
    const int index = first + i;
    const int x = tabStart + i * tabWidth;
    const bool active = index == tabs.active;
    const auto color = active ? tabInk : muted;
    if (active) {
      fill({x + 1, 4, tabWidth - 2, 20}, selected);
      fill({x + 3, 25, tabWidth - 6, 2}, tabInk);
    }
    if (tabs.numberUnnamed && index >= tabs.iconCount)
      text(x, 8, tabWidth, std::to_string(index + 1 - tabs.iconCount), color,
           DesignFont::Small, LV_TEXT_ALIGN_CENTER);
    else
      icon(tabs.icon(index), x + 4, 6, color);
  }
  if (!status.empty()) {
    int statusStart = dashboardStatus ? 260 : 197;
    int statusEnd = right;
    if (count && !dashboardStatus) {
      const int statusWidth = lv_txt_get_width(status.c_str(), status.size(), fontFor(DesignFont::Small),
                                             0, LV_TEXT_FLAG_NONE);
      const int shownWidth = lv_txt_get_width(shown, strlen(shown), fontFor(DesignFont::Bold),
                                             0, LV_TEXT_FLAG_NONE);
      statusEnd = tabStart - 5;
      statusStart = statusEnd - statusWidth;
      if (statusStart < titleStart + shownWidth + 10) return;
    }
    line(statusStart - 3, 5, statusStart - 3, 22, rule);
    text(statusStart, 8, statusEnd - statusStart, status, muted, DesignFont::Small, LV_TEXT_ALIGN_RIGHT);
  }
}

void DesignCanvas::header(const std::string& title, const std::string& context, const DesignTabs& tabs)
{
  if (style == Design::Fusion) {
    fusionHeader(title, context, tabs);
    return;
  }
  const int left = style == Design::Orbit ? 26 : 11;
  const auto* font = fontFor(DesignFont::Bold);
  const int titleWidth = lv_txt_get_width(title.c_str(), title.size(), font, 0, LV_TEXT_FLAG_NONE);
  const int boundary = std::clamp(left + titleWidth + 7, 86, 217);
  if (style == Design::Vector) clipped({5, 4, boundary - 5, 22}, surface, rule, 5);
  else if (style == Design::Pulse) corners({6, 5, boundary - 6, 21}, 4, rule);
  else if (style == Design::Orbit) arc(14, 14, 6, 0, 355, accent);
  else if (style == Design::Rail) line(boundary, 4, boundary, 25, rule);
  else if (style == Design::Stack) fill({0, 0, 320, 28}, surface);
  text(left, 7, 217 - left, title, ink, DesignFont::Bold);
  text(219, 8, 91, context, muted, DesignFont::Small, LV_TEXT_ALIGN_RIGHT);
  line(7, 28, 312, 28, rule);
}

void DesignCanvas::footer(const std::string& left, const std::string& right, const std::string& position)
{
  if (style == Design::Fusion) return;
  fill({0, 220, 320, 20}, style == Design::Stack || style == Design::Rail ? surface : background);
  line(7, 220, 312, 220, rule);
  if (style == Design::Pulse)
    for (int i = 0; i < 3; ++i) fill({7 + i * 7, 220, 4, 1}, accent);
  text(9, 225, position.empty() ? 179 : 115, left, muted, DesignFont::Small);
  text(125, 225, 69, position, muted, DesignFont::Small, LV_TEXT_ALIGN_CENTER);
  text(195, 225, 116, right, ink, DesignFont::Small, LV_TEXT_ALIGN_RIGHT);
}

void DesignCanvas::notice(const std::string& message, bool nearTop)
{
  if (message.empty()) return;
  const DesignBox box{8, nearTop ? 31 : 216, 304, 21};
  fill(box, surface, 3);
  border(box, rule, 3);
  text(15, box.y + 3, 290, message, ink, DesignFont::Label);
}

void DesignCanvas::scrollTrack(int top, int count, int offset, int rows, int x)
{
  if (rows <= 0 || count <= rows) return;
  const int height = ListMetrics::contentEnd - 2 - top;
  const int thumb = std::max(8, height * rows / count);
  const int last = count - rows;
  const int y = top + (height - thumb) * std::clamp(offset, 0, last) / last;
  line(x, top, x, top + height - 1, rule);
  fill({x, y, 2, thumb}, muted);
}

void DesignCanvas::pageTabs(const DesignIcon* icons, int count, int active, int total, int y, int right)
{
  if (total < 2) return;
  constexpr int visible = 5, stride = 21;
  const int shown = std::min(total, visible);
  const int first = std::clamp(active - 2, 0, total - shown);
  int x = right + 1 - shown * stride;
  for (int i = first; i < first + shown; ++i, x += stride) {
    const bool current = i == active;
    const auto color = current ? accent : muted;
    if (current) frame({x, y, stride - 2, 17}, true);
    icon(i < count ? icons[i] : DesignIcon::Widget, x + 3, y + 2, color);
  }
}

void DesignCanvas::gauge(DesignBox box, std::optional<int> percent, bool segmented,
                         lv_color_t color, std::optional<int> threshold)
{
  if (!segmented) {
    fill(box, rule);
    if (percent)
      fill({box.x, box.y, box.w * std::clamp(*percent, 0, 100) / 100, box.h}, color);
  } else {
    const int segments = std::clamp(box.w / 5, 1, 36);
    for (int i = 0; i < segments; ++i) {
      const auto fillColor = percent && i * 100 < *percent * segments ? color : rule;
      const int x = box.x + i * box.w / segments;
      fill({x, box.y, box.w / segments - 1, box.h}, fillColor);
    }
  }
  if (threshold) {
    const int x = box.x + (box.w - 1) * std::clamp(*threshold, 0, 100) / 100;
    line(x, box.y - 3, x, box.bottom() + 3, warning);
  }
}

void DesignCanvas::matrixClock(int x, int y, int maxWidth, const std::string& value)
{
  static constexpr uint8_t digits[][5] = {
      {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7},
      {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7},
      {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7},
      {7, 5, 7, 1, 7}};
  int columns = 0;
  for (const char digit : value) columns += digit == ':' ? 2 : 4;
  if (columns == 0) return;
  const int step = std::clamp(maxWidth / columns, 2, 7);
  for (const char digit : value) {
    if (digit == ':') {
      fill({x, y + step, step - 1, step - 1}, accent);
      fill({x, y + 3 * step, step - 1, step - 1}, accent);
      x += 2 * step;
    } else {
      if (digit == '-') fill({x, y + 2 * step, 3 * step - 1, step - 1}, accent);
      if (digit >= '0' && digit <= '9')
        for (int row = 0; row < 5; ++row)
          for (int column = 0; column < 3; ++column)
            if (digits[digit - '0'][row] & (4 >> column))
              fill({x + column * step, y + row * step, step - 1, step - 1}, accent);
      x += 4 * step;
    }
  }
}

}  // namespace v12
