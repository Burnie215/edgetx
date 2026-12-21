/*
 * HelloRadio V12 reusable, keyboard-first UI elements.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <lvgl/lvgl.h>
#include <optional>
#include <string>
#include <vector>
#include "design_canvas.h"
#include "fonts.h"

class BitmapBuffer;

namespace v12 {

uint32_t rgbFrom565(uint16_t value);

struct ListMetrics {
  static constexpr int top = 52;
  static constexpr int plainTop = 31;
  static constexpr int step = 21;
  static constexpr int height = 19;
  static constexpr int visible = 8;
  static constexpr int choices = 5;
  static constexpr int choiceY(int row) { return 96 + row * 22; }
  static constexpr int y(int row) { return top + row * step; }
  static constexpr int contentEnd = 239;
  static constexpr int plainVisible = 1 + (contentEnd - plainTop - height) / step;
  static constexpr int tableTop = 47;
  static constexpr int tableVisible = (contentEnd - tableTop) / height;
  static constexpr int denseChoiceRows = (220 - tableTop) / height;
  static constexpr int fusionChoices = 7;
  static constexpr int fusionChoiceY(int row) { return 70 + row * step; }
  static constexpr int plainRows(Design design)
  {
    return design == Design::Fusion ? plainVisible : visible;
  }
  static constexpr int choiceRows(Design design)
  {
    return design == Design::Fusion ? fusionChoices : choices;
  }
};

struct PreviewMetrics {
  static constexpr int top = 94;
  static constexpr int visible = 6;
  static constexpr int y(int row) { return top + row * ListMetrics::step; }
};

struct PagePosition {
  int count = 0;
  int current = 0;

};

enum class DashboardHeader { Extended, Time, Voltage, Count };
inline constexpr const char* dashboardHeaderChoices[] = {"Extended tabs", "Time", "Radio voltage"};
static_assert(std::size(dashboardHeaderChoices) == int(DashboardHeader::Count));

struct Theme {
  uint16_t surfaceHue = 40;
  uint16_t accentHue = 46;
  uint16_t surfaceBrightness = 14;
  uint16_t accentBrightness = 65;
  uint16_t surfaceSaturation = 23;
  uint16_t accentSaturation = 70;
  uint16_t backgroundHue = 40;
  uint16_t backgroundSaturation = 46;
  uint16_t backgroundBrightness = 5;
  uint16_t menuHue = 40;
  uint16_t menuSaturation = 46;
  uint16_t menuBrightness = 5;
  bool light = false;
  DashboardHeader dashboardHeader = DashboardHeader::Voltage;

  void load();
  bool save() const;
  void toggleMode();

  static lv_color_t color(int hue, int saturation, int brightness);
  static lv_color_t textOn(lv_color_t backdrop);
  static lv_color_t mutedOn(lv_color_t backdrop);
  static lv_color_t readableAccent(lv_color_t color, lv_color_t backdrop);

  lv_color_t background() const;
  lv_color_t dashboardBackground() const;
  lv_color_t panel() const;
  lv_color_t panelBackdrop() const;
  lv_color_t surface() const;
  lv_color_t outline() const;
  lv_color_t header() const;
  lv_color_t text() const;
  lv_color_t muted() const;
  lv_color_t accent() const;
  lv_color_t warm() const;
  lv_color_t selectionTint() const;

 private:
  lv_color_t surfaceTone(int offset) const;
};

extern Theme theme;
std::string loadSplashImage();
bool saveSplashImage(const std::string& name);

struct RadioBatteryRange;

class Painter {
 public:
  enum class PageIcon { Sheet, Home, Channels, Logic, Dashboard, Controls };
  enum class BatteryEndpoint { None, Minimum, Maximum };

  Painter(lv_draw_ctx_t* context, Design design, PagePosition pages = {}, SectionTabs sections = {},
          bool dashboard = false)
      : ctx(context), pages(pages), sections(sections), design(design), dashboard(dashboard) {}
  Design layout() const { return design; }

  void box(int x, int y, int w, int h, lv_color_t fill,
           lv_color_t stroke, uint8_t border = 0, uint8_t radius = 0);
  void label(int x, int y, int w, int h, const char* text, lv_color_t ink,
             LcdFlags font = FONT(XS),
             lv_text_align_t align = LV_TEXT_ALIGN_LEFT, bool fitText = false);
  void title(const char* heading, const char* subheading, DesignTabs tabs = {});
  int plainListY(int row) const;
  int tableListY(int row) const;
  int columnHeadingY() const { return design == Design::Fusion ? ListMetrics::plainTop : 38; }
  int choiceListY(int row, int count) const;
  void pageStrip(PagePosition position, int right, int y,
                 const PageIcon* icons = nullptr, int namedIcons = 0);
  void footer(const char* left, const char* right, const std::string& position = {});
  void notice(const std::string& message, bool nearTop = false);
  void line(int x1, int y1, int x2, int y2, lv_color_t ink,
            lv_opa_t opacity = LV_OPA_COVER, int width = 1);
  void arc(int x, int y, int radius, int first, int last, lv_color_t ink);
  void bevel(int x, int y, int w, int h, lv_color_t fill, int cut = 8);
  void panel(int x, int y, int w, int h, bool caution = false,
             std::optional<lv_color_t> color = {});
  void zone(int x, int y, int w, int h, bool selected, bool assigned);
  void metric(int x, int y, int width, const char* name, const char* reading);
  void previewRow(int y, bool focused, DesignIcon icon, const char* name, const char* detail);
  void menuIcon(int x, int y, DesignIcon icon, lv_color_t ink);
  void menuTab(int x, int y, int width, DesignIcon icon, const char* title,
               bool active);
  void listScroll(int y, int height, int count, int offset, int visible);
  void menuTile(int x, int y, bool focused, DesignIcon icon, const char* name,
                const char* detail);
  void battery(int x, int y, const char* voltage, int bars, bool warning);
  void batteryRange(int y, const RadioBatteryRange& range, unsigned centivolts,
                    BatteryEndpoint focus = BatteryEndpoint::None, bool editing = false);
  void signalTrack(int x, int y, int width, int percent, int limit,
                   std::optional<int> reference = {});
  void positionTrack(int x, int y, int width, int limit, int value,
                     std::optional<int> target = {}, bool warning = false);
  void limitTrack(int x, int y, int width, int limit, int low, int high, int value);
  void intervalTrack(int x, int y, int width, int minimum, int maximum, int value,
                     bool active = true);
  void progressTrack(int x, int y, int width, std::optional<int> percent,
                     std::optional<int> threshold = {}, bool warning = false);
  void switchTrack(int x, int y, int width, bool threePositions, int actual, int target = 0);
  void statusDot(int x, int y, bool active, bool warning = false);
  void previewPanel();
  void previewSidebar();
  void plotFrame(int x, int y, int width, int height);
  void plotTrace(DesignBox box, const PlotPoint* points, int count);
  void outputLane(int x, int y, int channel, int raw);
  void editorTab(int x, const char* title, bool focused);
  void dotTime(int x, int y, const char* value);
  void inspectorRow(int y, bool focused, const char* name, const char* value,
                    bool editing = false, bool opensPage = false);
  void row(int y, bool focused, int x = 8, int width = 304, int height = ListMetrics::height);
  void insertionMarker(int y);
  void glyph(int x, int y, int type, lv_color_t ink);
  void valueRow(int y, bool focused, const char* name, const char* value,
                bool editing = false, bool opensPage = false, int indent = 0);
  void colorRow(int y, bool focused, const char* name, uint32_t rgb);
  void checkRow(int y, bool focused, const char* name, bool checked, bool active = false);
  void actionRow(int y, bool focused, const char* name,
                 const char* detail = nullptr, bool enabled = true);
  void navigationRow(int y, bool focused, DesignIcon icon, const char* name,
                     const char* detail = "", bool enabled = true, int width = 304);
  void splitRow(int y, bool focused, const char* name, const char* value,
                bool editing = false, bool opensPage = true, int trailingSpace = 0);
  void editorRow(int y, bool focused, const char* name, const char* value,
                 bool editing = false, bool opensPage = false);
  void confirmation(const char* heading, const char* prompt, const char* detail,
                    const char* note, const char* action, int focused,
                    bool caution);
  void choiceOverlay(const char* heading,
                     const std::vector<std::string>& choices,
                     int focused, int offset,
                     const std::vector<bool>& enabled = {}, const char* message = nullptr,
                     int width = 288, bool dense = false);
  void numberOverlay(const char* heading, const char* const labels[3],
                     const int values[3], int focused);

 private:
  void detailHeader(int height);
  void detailFooter(int& left, int& split, int& right);
  void detailRow(int x, int y, int width, bool focused, int height = ListMetrics::height);
  void detailTab(int x, int y, int width, int height, bool active);
  void detailField(int x, int y, int width, const char* name, const char* value,
                   bool focused, bool editing, bool opensPage,
                   LcdFlags valueFont = FONT(XS), int trailingSpace = 0,
                   std::optional<DesignIcon> icon = {}, bool enabled = true);
  void detailMarker(int x, int y, lv_color_t ink);
  void overlayFrame(int y, const char* heading, const char* indicator = nullptr,
                    bool caution = false, int headingWidth = 224);
  void pageIcon(int x, int y, PageIcon icon, lv_color_t ink);
  void sectionStrip();
  lv_draw_ctx_t* ctx;
  std::string focusDetail;
  int focusDetailY = 0;
  PagePosition pages;
  SectionTabs sections;
  Design design;
  bool dashboard;
};

int wrapListIndex(int index, int count);

class ListCursor {
 public:
  ListCursor(int& selected, int& offset, int itemCount, int visibleCount)
    : selected(selected), offset(offset), itemCount(itemCount),
      visibleCount(visibleCount) {}

  void move(int delta);
  void select(int index);

 private:
  int& selected;
  int& offset;
  int itemCount;
  int visibleCount;
};

class ImageCache {
 public:
  ~ImageCache();
  void draw(lv_draw_ctx_t* ctx, int slot, const char* filename, int x, int y);
  bool draw(lv_draw_ctx_t* ctx, int slot, const char* filename, int x, int y,
            int width, int height);

 private:
  struct Slot {
    std::string filename;
    int width = 0;
    int height = 0;
    BitmapBuffer* bitmap = nullptr;
    lv_img_dsc_t descriptor = {};
  };
  Slot slots[13];
};

}  // namespace v12
