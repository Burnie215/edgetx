/*
 * Drawing surface for the V12 interface designs.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <lvgl/lvgl.h>

namespace v12 {

enum class Design : uint8_t { Native, Orbit, Vector, Pulse, Atlas, Stack, Rail, Fusion, Count };
const char* designName(Design design);
std::string visibleListRange(int total, int offset, int rows);

class DesignSelection
{
 public:
  void load();
  bool choose(Design design);
  bool libraryGrid() const;
  bool setLibraryGrid(bool grid);
  Design active() const { return selected; }

 private:
  static constexpr Design defaultDesign = Design::Fusion;
  Design selected = defaultDesign;
  uint32_t generation = 0;
  uint16_t libraryViews = 0;
  int savedSlot = -1;
};

struct DesignBox {
  int x, y, w, h;
  int right() const { return x + w - 1; }
  int bottom() const { return y + h - 1; }
  int center() const { return x + w / 2; }
};

struct PlotPoint {
  float x, y;
};

// Points are in screen coordinates and ordered by increasing x.
void drawPlotTrace(lv_draw_ctx_t* ctx, DesignBox box, const PlotPoint* points,
                   int count, lv_color_t color, int width = 1);

enum class DesignIcon {
  Flight, Channels, Logic, Widget, Star, Model, Radio, Screen, Tools, Grid, Table, Plus,
  Settings, Sound, Warning, Clock, Mixer, Output, Variable, Curve, Script, Note,
  Scope, Storage, Reset, Info, Trainer, Appearance, Key, Target, Pin, Image, Label,
  Shield, Folder, Gimbals,
};
enum class DesignFont { Small, Label, Bold, Value, Hero };

struct SectionTabs {
  static constexpr int capacity = 8;
  std::array<DesignIcon, capacity> icons{};
  int count = 0;
  int active = 0;
};

struct DesignTabs {
  const DesignIcon* icons = nullptr;
  const char* const* labels = nullptr;
  int iconCount = 0;
  int count = 0;
  int active = 0;
  bool numberUnnamed = false;
  DesignIcon fallback = DesignIcon::Widget;
  bool dashboard = false;

  static DesignTabs forSections(const SectionTabs& sections)
  {
    return {sections.icons.data(), nullptr, sections.count, sections.count, sections.active};
  }
  DesignIcon icon(int index) const;
  int first(int visible) const;
};

struct Theme;

class DesignCanvas
{
 public:
  DesignCanvas(lv_draw_ctx_t* context, Design design, const Theme& palette, bool dashboard = false);
  DesignCanvas(lv_draw_ctx_t* context, Design design, const Theme& palette, lv_color_t backdrop);

  const Design style;
  const lv_color_t background, surface, selected, rule, muted, ink, accent, warning;

  void fill(DesignBox box, lv_color_t color, int corner = 0);
  void colorRow(int x, int y, const lv_color_t* pixels, int width);
  void border(DesignBox box, lv_color_t color, int corner = 0);
  void line(int x, int y, int endX, int endY, lv_color_t color);
  void plotTrace(DesignBox box, const PlotPoint* points, int count, int width);
  void dot(int x, int y, int radius, lv_color_t color);
  void arc(int x, int y, int radius, int first, int last, lv_color_t color, int width = 1);
  void text(int x, int y, int width, const std::string& value, lv_color_t color,
            DesignFont font = DesignFont::Label, lv_text_align_t align = LV_TEXT_ALIGN_LEFT);
  void rowText(int x, int y, int width, const std::string& value, lv_color_t color,
               bool active, DesignFont font = DesignFont::Label,
               lv_text_align_t align = LV_TEXT_ALIGN_LEFT);
  void icon(DesignIcon glyph, int x, int y, lv_color_t color);
  void frame(DesignBox box, bool active = false);
  void focus(DesignBox box);
  void selectionRow(DesignBox box, bool active);
  void header(const std::string& title, const std::string& context = "", const DesignTabs& tabs = {});
  void footer(const std::string& left, const std::string& right, const std::string& position = {});
  void notice(const std::string& message, bool nearTop = false);
  void scrollTrack(int top, int count, int offset, int rows, int x = 316);
  void pageTabs(const DesignIcon* icons, int count, int active, int total, int y, int right = 311);
  void gauge(DesignBox box, std::optional<int> percent, bool segmented,
             lv_color_t color, std::optional<int> threshold = {});
  void matrixClock(int x, int y, int maxWidth, const std::string& value);

 private:
  lv_draw_ctx_t* ctx;
  void fusionHeader(const std::string& title, const std::string& context, const DesignTabs& tabs);
  void corners(DesignBox box, int size, lv_color_t color);
  void clipped(DesignBox box, lv_color_t fillColor, lv_color_t edge, int cut);
};

}  // namespace v12
