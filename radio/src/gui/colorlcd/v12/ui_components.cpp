/*
 * HelloRadio V12 reusable, keyboard-first UI elements.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "ui_components.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "bitmapbuffer.h"
#include "edgetx.h"
#include "radio_fields.h"
#include "settings_fields.h"
#include "storage/sdcard_common.h"

namespace v12 {

Theme theme;

namespace {
constexpr const char* palettePath = THEMES_PATH "/v12-palette.txt";
constexpr const char* splashImagePath = THEMES_PATH "/v12-splash.txt";
constexpr const char* splashImageBackup = THEMES_PATH "/v12-splash.bak";
constexpr const char* splashImageDraft = THEMES_PATH "/v12-splash.tmp";
constexpr int pageTabStep = 26;
constexpr int maxPageTabs = 4;
constexpr int pageCounterWidth = 37;
constexpr long paletteVersion = 2;

const lv_font_t* nativeFont(LcdFlags font)
{
  // Use 13 px for ordinary text and 10 px for compact annotations.
  if (font == FONT(XS)) return getFont(FONT(STD));
  if (font == FONT(XXS)) return getFont(FONT(XS));
  return getFont(font);
}

int textWidth(const char* text, const lv_font_t* font)
{
  return lv_txt_get_width(text, strlen(text), font, 0, LV_TEXT_FLAG_NONE);
}

int pageStripWidth(PagePosition pages)
{
  return pages.count <= 1 ? 0 :
      std::min(pages.count, maxPageTabs) * pageTabStep +
      (pages.count > maxPageTabs ? pageCounterWidth : 0);
}

bool validSplashName(const std::string& name)
{
  return name.empty() || (name.size() <= FF_MAX_LFN && name.front() != '.' &&
      name.find_first_of("/\\:\r\n") == std::string::npos && name.find('\0') == std::string::npos);
}

std::optional<std::string> readSplashSelection(const char* path)
{
  FIL file;
  if (f_open(&file, path, FA_READ) != FR_OK) return {};
  char record[FF_MAX_LFN + 2];
  UINT count = 0;
  const auto status = f_read(&file, record, sizeof(record), &count);
  f_close(&file);
  if (status != FR_OK || !count || count >= sizeof(record) || record[count - 1] != '\n') return {};
  std::string name(record, count - 1);
  if (!validSplashName(name)) return {};
  return name;
}
}

std::string loadSplashImage()
{
  if (auto name = readSplashSelection(splashImagePath)) return *name;
  return readSplashSelection(splashImageBackup).value_or(SPLASH_FILE);
}

bool saveSplashImage(const std::string& name)
{
  if (!validSplashName(name) || sdCheckAndCreateDirectory(THEMES_PATH)) return false;
  const std::string record = name + "\n";
  FIL file;
  if (f_open(&file, splashImageDraft, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
  UINT written = 0;
  const auto result = f_write(&file, record.data(), record.size(), &written);
  const auto closed = f_close(&file);
  if (closed != FR_OK || result != FR_OK || written != record.size()) return false;

  // Keep the previous selection readable if power is lost between the two renames.
  if (isFileAvailable(splashImagePath)) {
    if (isFileAvailable(splashImageBackup) && f_unlink(splashImageBackup) != FR_OK) return false;
    if (f_rename(splashImagePath, splashImageBackup) != FR_OK) return false;
  }
  return f_rename(splashImageDraft, splashImagePath) == FR_OK;
}

void Theme::load()
{
  FIL file;
  if (f_open(&file, palettePath, FA_READ) != FR_OK) return;
  char buffer[80] = {};
  UINT bytes = 0;
  const auto result = f_read(&file, buffer, sizeof(buffer) - 1, &bytes);
  f_close(&file);
  if (result != FR_OK) return;

  long values[15];
  unsigned count = 0;
  for (const char* start = buffer; count < DIM(values); ++count) {
    char* end;
    values[count] = strtol(start, &end, 10);
    if (end == start) break;
    start = end;
  }
  if (count < 2 || values[0] < 0 || values[0] >= 360 ||
      values[1] < 0 || values[1] >= 360) return;

  const bool legacy = count < 14 || values[13] != paletteVersion;
  Theme loaded;
  if (!legacy && count >= 15 && values[14] >= 0 && values[14] < int(DashboardHeader::Count))
    loaded.dashboardHeader = static_cast<DashboardHeader>(values[14]);
  if (legacy) {
    loaded.surfaceBrightness = 50;
    loaded.surfaceSaturation = 46;
    loaded.accentBrightness = 100;
  }
  loaded.surfaceHue = values[0];
  loaded.accentHue = values[1];
  const auto percentage = [](long value) { return value >= 0 && value <= 100; };
  const auto colorSettings = [&](unsigned first) {
    return count >= first + 3 && values[first] >= 0 && values[first] < 360 &&
        percentage(values[first + 1]) && percentage(values[first + 2]);
  };
  if (count >= 5 && percentage(values[2]) && percentage(values[3]) &&
      (values[4] == 0 || values[4] == 1)) {
    loaded.surfaceBrightness = values[2];
    loaded.accentBrightness = values[3];
    loaded.light = values[4];
    if (count >= 7 && percentage(values[5]) && percentage(values[6])) {
      loaded.surfaceSaturation = values[5];
      loaded.accentSaturation = values[6];
    }
  }
  // Older palettes derive the page background from the surface settings.
  loaded.backgroundHue = loaded.surfaceHue;
  loaded.backgroundSaturation = loaded.surfaceSaturation;
  loaded.backgroundBrightness = loaded.surfaceBrightness;
  if (colorSettings(7)) {
    loaded.backgroundHue = values[7];
    loaded.backgroundSaturation = values[8];
    loaded.backgroundBrightness = values[9];
  }
  // Preserve the saved page settings as the starting point for both backgrounds.
  loaded.menuHue = loaded.backgroundHue;
  loaded.menuSaturation = loaded.backgroundSaturation;
  loaded.menuBrightness = loaded.backgroundBrightness;
  if (colorSettings(10)) {
    loaded.menuHue = values[10];
    loaded.menuSaturation = values[11];
    loaded.menuBrightness = values[12];
  }
  if (legacy) {
    // Older versions spent the whole brightness control on a narrow band around each default.
    const auto oldLevel = [](int setting, int depth) {
      return (100 * (depth + (setting - 50) * 8 / 50) + 127) / 255;
    };
    loaded.menuBrightness = oldLevel(loaded.menuBrightness, 14);
    loaded.backgroundBrightness = oldLevel(loaded.backgroundBrightness, 14);
    loaded.surfaceBrightness = oldLevel(loaded.surfaceBrightness, 37);
    loaded.accentBrightness = 45 + loaded.accentBrightness * 20 / 100;
    const int saturation = loaded.surfaceSaturation;
    loaded.surfaceSaturation = saturation <= 46 ? saturation / 2 :
        23 + (saturation - 46) * 77 / 54;
    if (loaded.light) {
      loaded.light = false;
      loaded.toggleMode();
    }
  }
  *this = loaded;
}

bool Theme::save() const
{
  if (sdCheckAndCreateDirectory(THEMES_PATH)) return false;
  FIL file;
  if (f_open(&file, palettePath, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK)
    return false;
  char buffer[80];
  const int length = snprintf(buffer, sizeof(buffer), "%u %u %u %u %u %u %u %u %u %u %u %u %u %ld %u\n",
                              unsigned(surfaceHue), unsigned(accentHue), unsigned(surfaceBrightness),
                              unsigned(accentBrightness), unsigned(light), unsigned(surfaceSaturation),
                              unsigned(accentSaturation), unsigned(backgroundHue),
                              unsigned(backgroundSaturation), unsigned(backgroundBrightness),
                              unsigned(menuHue), unsigned(menuSaturation), unsigned(menuBrightness),
                              paletteVersion, unsigned(dashboardHeader));
  UINT written = 0;
  auto result = f_write(&file, buffer, length, &written);
  return f_close(&file) == FR_OK && result == FR_OK && written == unsigned(length);
}

void Theme::toggleMode()
{
  light = !light;
  menuBrightness = 100 - menuBrightness;
  backgroundBrightness = 100 - backgroundBrightness;
  surfaceBrightness = 100 - surfaceBrightness;
  accentBrightness = 100 - accentBrightness;
}

uint32_t rgbFrom565(uint16_t value)
{
  lv_color_t color;
  color.full = value;
  return lv_color_to32(color) & 0xFFFFFFu;
}

lv_color_t Theme::color(int hue, int saturation, int brightness)
{
  // HSL lightness retains the same hue and saturation when Dark/Light mirrors it.
  const int chroma = (100 - std::abs(2 * brightness - 100)) * saturation;
  const int base = (200 * brightness - chroma) * 255;
  lv_color32_t rgb;
  rgb.full = lv_color_to32(lv_color_hsv_to_rgb(hue, 100, 100));
  const auto channel = [&](int component) {
    return (base + 2 * chroma * component + 10000) / 20000;
  };
  return lv_color_make(channel(LV_COLOR_GET_R32(rgb)), channel(LV_COLOR_GET_G32(rgb)),
                       channel(LV_COLOR_GET_B32(rgb)));
}

lv_color_t Theme::textOn(lv_color_t backdrop)
{
  return lv_color_brightness(backdrop) >= 128 ? lv_color_black() : lv_color_white();
}

lv_color_t Theme::mutedOn(lv_color_t backdrop)
{
  return lv_color_mix(textOn(backdrop), backdrop, 188);
}

lv_color_t Theme::readableAccent(lv_color_t color, lv_color_t backdrop)
{
  const auto ink = textOn(backdrop);
  const int direction = ink.full == lv_color_white().full ? 1 : -1;
  const int backgroundLevel = lv_color_brightness(backdrop);
  const int gap = direction * (lv_color_brightness(color) - backgroundLevel);
  constexpr int minimumGap = 110;
  if (gap >= minimumGap) return color;
  const int maxGap = direction * (lv_color_brightness(ink) - backgroundLevel);
  return lv_color_mix(ink, color, (minimumGap - gap) * 255 / (maxGap - gap));
}

lv_color_t Theme::surfaceTone(int offset) const
{
  const int room = std::min({int(surfaceBrightness), 100 - surfaceBrightness, 10});
  const int shift = (light ? -offset : offset) * room / 10;
  return color(surfaceHue, surfaceSaturation, surfaceBrightness + shift);
}

lv_color_t Theme::selectionTint() const
{
  const auto backdrop = background();
  return lv_color_mix(readableAccent(accent(), backdrop), backdrop, 40);
}

lv_color_t Theme::background() const
{
  return color(menuHue, menuSaturation, menuBrightness);
}

lv_color_t Theme::dashboardBackground() const
{
  return color(backgroundHue, backgroundSaturation, backgroundBrightness);
}

lv_color_t Theme::panel() const
{
  return surfaceTone(0);
}

lv_color_t Theme::panelBackdrop() const
{
  return surfaceTone(-9);
}

lv_color_t Theme::surface() const
{
  return surfaceTone(-3);
}

lv_color_t Theme::outline() const
{
  const auto backdrop = background();
  return lv_color_mix(textOn(backdrop), backdrop, 79);
}

lv_color_t Theme::header() const
{
  return surfaceTone(4);
}

lv_color_t Theme::text() const
{
  return textOn(background());
}

lv_color_t Theme::muted() const
{
  return mutedOn(background());
}

lv_color_t Theme::accent() const
{
  return color(accentHue, accentSaturation, accentBrightness);
}

lv_color_t Theme::warm() const
{
  return light ? lv_color_make(117, 60, 9) : lv_color_make(243, 191, 104);
}

void Painter::box(int x, int y, int w, int h, lv_color_t fill,
                  lv_color_t stroke, uint8_t border, uint8_t radius)
{
  if (w <= 0 || h <= 0) return;
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.bg_color = fill;
  dsc.bg_opa = LV_OPA_COVER;
  dsc.border_color = stroke;
  dsc.border_opa = border ? LV_OPA_COVER : LV_OPA_TRANSP;
  dsc.border_width = border;
  dsc.radius = radius;
  lv_area_t area = {(lv_coord_t)x, (lv_coord_t)y,
                    (lv_coord_t)(x + w - 1), (lv_coord_t)(y + h - 1)};
  lv_draw_rect(ctx, &dsc, &area);
}

void Painter::label(int x, int y, int w, int h, const char* text,
                    lv_color_t ink, LcdFlags font, lv_text_align_t align, bool fitText)
{
  if (w <= 0 || h <= 0 || !text || !*text) return;
  lv_draw_label_dsc_t dsc;
  lv_draw_label_dsc_init(&dsc);
  dsc.color = ink;
  dsc.font = nativeFont(font);
  if (fitText && textWidth(text, dsc.font) > w)
    dsc.font = getFont(font);
  dsc.align = align;
  std::string fitted;
  if (h < 2 * dsc.font->line_height && !strchr(text, '\n') &&
      textWidth(text, dsc.font) > w) {
    constexpr char ellipsis[] = "...";
    const int available = w - textWidth(ellipsis, dsc.font);
    uint32_t length = strlen(text);
    while (length && lv_txt_get_width(text, length, dsc.font, 0,
                                     LV_TEXT_FLAG_NONE) > available)
      _lv_txt_encoded_prev(text, &length);
    fitted.assign(text, length);
    fitted += ellipsis;
    if (available < 0) return;
    text = fitted.c_str();
    dsc.flag = LV_TEXT_FLAG_EXPAND;
  }
  lv_area_t area = {(lv_coord_t)x, (lv_coord_t)y,
                    (lv_coord_t)(x + w - 1), (lv_coord_t)(y + h - 1)};
  lv_draw_label(ctx, &dsc, &area, text, nullptr);
}

int Painter::plainListY(int row) const
{
  return design == Design::Fusion ? ListMetrics::plainTop + row * ListMetrics::step : ListMetrics::y(row);
}

int Painter::tableListY(int row) const
{
  return design == Design::Fusion ? ListMetrics::tableTop + row * ListMetrics::height : ListMetrics::y(row);
}

int Painter::choiceListY(int row, int count) const
{
  if (design != Design::Fusion) return ListMetrics::choiceY(row);
  return ListMetrics::fusionChoiceY(row + std::max(0, ListMetrics::fusionChoices - count));
}

void Painter::title(const char* heading, const char* subheading, DesignTabs tabs)
{
  if (design == Design::Fusion) {
    if (!tabs.count) {
      if (pages.count > 1) tabs = {nullptr, nullptr, 0, pages.count, pages.current, true};
      else tabs = DesignTabs::forSections(sections);
    }
    DesignCanvas(ctx, design, theme, dashboard).header(heading, subheading ? subheading : "", tabs);
    return;
  }
  const bool hasContext = subheading && *subheading;
  const int tabsWidth = sections.count ? sections.count * pageTabStep : pageStripWidth(pages);
  const int left = design == Design::Rail ? 35 : 29;
  const int available = 308 - left - (tabsWidth ? tabsWidth + 8 : 0);
  const int titleWidth = textWidth(heading, nativeFont(FONT(XS)));
  const int contextWidth = hasContext ? textWidth(subheading, nativeFont(FONT(XXS))) : 0;
  const bool contextFits = !hasContext || titleWidth + contextWidth + 12 <= available;
  const int height = contextFits ? 26 : 34;
  if (design == Design::Native) {
    bevel(0, 0, LCD_W, height, theme.panel());
    line(9, 12, 14, 9, theme.accent());
    line(9, 12, 14, 15, theme.accent());
    line(10, height, 309, height, theme.outline());
  } else {
    detailHeader(height);
  }
  label(left, 4, available, 17, heading, theme.text(), FONT(XS));
  if (hasContext) {
    if (contextFits)
      label(left + titleWidth + 12, 7, available - titleWidth - 12, 14, subheading,
            theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
    else
      label(left, 19, 307 - left, 14, subheading, theme.muted(), FONT(XXS));
  }
  pageStrip(pages, 309, 5);
  sectionStrip();
}

void Painter::sectionStrip()
{
  int x = 310 - sections.count * pageTabStep;
  for (int i = 0; i < sections.count; ++i, x += pageTabStep) {
    const bool active = i == sections.active;
    const auto ink = active ? theme.accent() : theme.muted();
    if (design == Design::Native)
      box(x, 5, pageTabStep - 3, 17, active ? theme.header() : theme.surface(),
          active ? ink : theme.outline(), 1, 2);
    else
      detailTab(x, 5, pageTabStep - 3, 17, active);
    menuIcon(x + 5, 7, sections.icons[i], ink);
  }
}
void Painter::pageIcon(int x, int y, PageIcon icon, lv_color_t ink)
{
  switch (icon) {
    case PageIcon::Sheet:
      box(x, y, 7, 10, theme.panel(), ink, 1);
      line(x + 2, y + 3, x + 4, y + 3, ink);
      line(x + 2, y + 6, x + 4, y + 6, ink);
      break;
    case PageIcon::Home:
      line(x, y + 4, x + 5, y, ink);
      line(x + 5, y, x + 10, y + 4, ink);
      line(x + 2, y + 5, x + 2, y + 9, ink);
      line(x + 8, y + 5, x + 8, y + 9, ink);
      line(x + 2, y + 9, x + 8, y + 9, ink);
      break;
    case PageIcon::Channels:
      for (int i = 0; i < 3; ++i) {
        const int at = x + 2 + i * 3;
        const int level = y + 2 + (i + 1) % 3 * 2;
        line(at, y, at, y + 9, ink);
        line(at - 1, level, at + 1, level, ink);
      }
      break;
    case PageIcon::Logic:
      line(x, y + 8, x + 3, y + 8, ink);
      line(x + 3, y + 8, x + 3, y + 2, ink);
      line(x + 3, y + 2, x + 8, y + 2, ink);
      line(x + 8, y + 2, x + 8, y + 8, ink);
      line(x + 8, y + 8, x + 10, y + 8, ink);
      break;
    case PageIcon::Dashboard:
      for (int tile = 0; tile < 4; ++tile)
        box(x + (tile % 2) * 6, y + (tile / 2) * 6, 4, 4, ink, ink);
      break;
    case PageIcon::Controls:
      menuIcon(x, y - 2, DesignIcon::Gimbals, ink);
      break;
  }
}

void Painter::pageStrip(PagePosition position, int right, int y,
                        const PageIcon* icons, int namedIcons)
{
  if (position.count <= 1) return;
  const int tabs = std::min(position.count, maxPageTabs);
  const int first = std::clamp(position.current - 1, 0, position.count - tabs);
  int x = right - pageStripWidth(position) + 1;
  for (int index = first; index < first + tabs; ++index, x += pageTabStep) {
    const bool active = index == position.current;
    const auto ink = active ? theme.accent() : theme.muted();
    const auto icon = !icons ? PageIcon::Sheet : index < namedIcons ?
                      icons[index] : PageIcon::Dashboard;
    const bool showNumber = (icon == PageIcon::Sheet && position.count <= 99) ||
                            icon == PageIcon::Dashboard;
    if (design == Design::Native)
      box(x, y, pageTabStep - 3, 17, active ? theme.header() : theme.surface(),
          active ? ink : theme.outline(), 1, 2);
    else
      detailTab(x, y, pageTabStep - 3, 17, active);
    pageIcon(x + (showNumber ? 2 : 6), y + 3, icon, ink);
    if (showNumber) {
      char number[12];
      snprintf(number, sizeof(number), "%d", index + 1 - namedIcons);
      label(x + 11, y + 2, 12, 14, number, ink, FONT(XXS), LV_TEXT_ALIGN_CENTER);
    }
  }
  if (position.count > maxPageTabs) {
    char number[24];
    snprintf(number, sizeof(number), "%d/%d", position.current + 1, position.count);
    label(x, y + 2, pageCounterWidth - 1, 14, number, theme.accent(), FONT(XXS),
          LV_TEXT_ALIGN_RIGHT);
  }
}

void Painter::footer(const char* left, const char* right, const std::string&)
{
  if (design == Design::Fusion) {
    if (!focusDetail.empty()) notice(focusDetail, focusDetailY >= 196);
    return;
  }
  int first = 10, split = 188, end = 309;
  if (design == Design::Native) {
    box(0, 220, LCD_W, 20, theme.panel(), theme.panel());
    line(10, 220, 309, 220, theme.outline());
  } else {
    const auto background = dashboard ? theme.dashboardBackground() : theme.background();
    box(0, 220, LCD_W, 20, background, background);
    detailFooter(first, split, end);
  }
  label(first, 224, split - first - 2, 14, left, theme.muted(), FONT(XXS));
  label(split, 224, end - split, 14, right, theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
}

void Painter::notice(const std::string& message, bool nearTop)
{
  DesignCanvas canvas(ctx, design, theme, dashboard);
  canvas.notice(message, nearTop);
}

void Painter::line(int x1, int y1, int x2, int y2, lv_color_t ink, lv_opa_t opacity, int width)
{
  lv_draw_line_dsc_t dsc;
  lv_draw_line_dsc_init(&dsc);
  dsc.color = ink;
  dsc.width = width;
  dsc.round_start = dsc.round_end = width > 1;
  dsc.opa = opacity;
  const lv_point_t a = {lv_coord_t(x1), lv_coord_t(y1)};
  const lv_point_t b = {lv_coord_t(x2), lv_coord_t(y2)};
  lv_draw_line(ctx, &dsc, &a, &b);
}

void Painter::plotTrace(DesignBox box, const PlotPoint* points, int count)
{
  drawPlotTrace(ctx, box, points, count, theme.accent());
}

void Painter::arc(int x, int y, int radius, int first, int last, lv_color_t ink)
{
  lv_draw_arc_dsc_t dsc;
  lv_draw_arc_dsc_init(&dsc);
  dsc.color = ink;
  dsc.width = 1;
  const lv_point_t center = {lv_coord_t(x), lv_coord_t(y)};
  lv_draw_arc(ctx, &dsc, &center, radius, first, last);
}

void Painter::menuIcon(int x, int y, DesignIcon icon, lv_color_t ink)
{
  DesignCanvas canvas(ctx, design, theme);
  canvas.icon(icon, x, y, ink);
}

void Painter::menuTab(int x, int y, int width, DesignIcon icon, const char* title,
                       bool active)
{
  const auto fill = active ? theme.header() : theme.surface();
  const auto ink = active ? theme.accent() : theme.muted();
  const int height = title ? 35 : 20;
  if (design == Design::Native) {
    box(x, y, width, height, fill, active ? ink : theme.outline(), 1, 2);
    if (active) box(x + 1, y + height - 2, width - 2, 2, ink, ink);
  } else {
    detailTab(x, y, width, height, active);
  }
  menuIcon(x + (width - 13) / 2, y + (title ? 4 : 2), icon, ink);
  if (title)
    label(x, y + 20, width, 13, title, active ? theme.text() : theme.muted(),
          FONT(XXS), LV_TEXT_ALIGN_CENTER);
}

void Painter::listScroll(int y, int height, int count, int offset, int visible)
{
  if (count <= visible) return;
  const int thumb = std::max(1, height * visible / count);
  const int limit = count - visible;
  const int top = y + (height - thumb) * std::clamp(offset, 0, limit) / limit;
  line(314, y, 314, y + height - 1, theme.outline());
  box(313, top, 2, thumb, theme.accent(), theme.accent());
}

void Painter::positionTrack(int x, int y, int width, int limit, int value,
                            std::optional<int> target, bool warning)
{
  const auto pos = [&](int v) {
    return x + (std::clamp(v, -limit, limit) + limit) * (width - 1) / (2 * limit);
  };
  line(x, y, x + width - 1, y, theme.outline());
  for (int point : {x, pos(0), x + width - 1})
    line(point, y - 2, point, y + 2, theme.muted());
  const auto ink = warning ? theme.warm() : theme.accent();
  if (target)
    box(pos(*target) - 3, y - 4, 7, 9, theme.surface(), theme.warm(), 1, 1);
  box(pos(value) - 2, y - 2, 5, 5, ink, ink, 0, 2);
}

void Painter::limitTrack(int x, int y, int width, int limit, int low, int high, int value)
{
  const auto pos = [&](int v) {
    return x + (std::clamp(v, -limit, limit) + limit) * (width - 1) / (2 * limit);
  };
  line(x, y, x + width - 1, y, theme.outline());
  const int left = pos(std::min(low, high));
  const int right = pos(std::max(low, high));
  box(left, y - 1, right - left + 1, 3, theme.header(), theme.header());
  for (const int edge : {left, right})
    line(edge, y - 4, edge, y + 4, theme.accent());
  const int zero = pos(0);
  line(zero, y + 3, zero, y + 6, theme.muted());
  const auto ink = value < std::min(low, high) || value > std::max(low, high) ?
                   theme.warm() : theme.text();
  box(pos(value) - 2, y - 2, 5, 5, ink, ink, 0, 2);
}

void Painter::intervalTrack(int x, int y, int width, int minimum, int maximum, int value,
                            bool active)
{
  const int end = x + width - 1;
  line(x, y, end, y, theme.outline());
  line(x, y - 3, x, y + 3, theme.muted());
  line(end, y - 3, end, y + 3, theme.muted());
  if (maximum < minimum) return;
  const auto point = [&](int v) {
    if (maximum == minimum) return x + width / 2;
    const auto offset = int64_t(std::clamp(v, minimum, maximum)) - minimum;
    return x + int(offset * (width - 1) / (int64_t(maximum) - minimum));
  };
  if (minimum < 0 && maximum > 0) line(point(0), y - 2, point(0), y + 2, theme.muted());
  const auto ink = !active ? theme.muted() : value < minimum || value > maximum ?
                  theme.warm() : theme.accent();
  const int marker = point(value);
  line(x, y, marker, y, ink);
  box(marker - 2, y - 2, 5, 5, ink, ink, 0, 2);
}

void Painter::progressTrack(int x, int y, int width, std::optional<int> percent,
                            std::optional<int> threshold, bool warning)
{
  const auto point = [=](int value) {
    return x + (width - 1) * std::clamp(value, 0, 100) / 100;
  };
  box(x, y - 1, width, 3, theme.outline(), theme.outline(), 0, 1);
  if (percent) {
    const int marker = point(*percent);
    const auto ink = warning ? theme.warm() : theme.accent();
    box(x, y - 1, marker - x + 1, 3, ink, ink, 0, 1);
    line(marker, y - 3, marker, y + 3, ink);
  }
  if (threshold) {
    const int mark = point(*threshold);
    line(mark, y - 4, mark, y + 4, theme.warm());
  }
}

void Painter::switchTrack(int x, int y, int width, bool threePositions, int actual,
                          int target)
{
  line(x, y, x + width - 1, y, theme.outline());
  for (int state = 1; state <= 3; state += threePositions ? 1 : 2) {
    const int point = x + (state - 1) * (width - 1) / 2;
    if (state == target)
      box(point - 4, y - 4, 9, 9, theme.surface(), theme.warm(), 1, 1);
    if (state == actual) {
      const auto ink = !target || target == actual ? theme.accent() : theme.warm();
      box(point - 2, y - 2, 5, 5, ink, ink, 0, 2);
    } else {
      line(point, y - 2, point, y + 2, theme.muted());
    }
  }
}

void Painter::statusDot(int x, int y, bool active, bool warning)
{
  const auto ink = warning ? theme.warm() : active ? theme.accent() : theme.outline();
  box(x, y, 7, 7, active || warning ? ink : theme.surface(), ink, 1, 3);
}

void Painter::previewPanel()
{
  if (design == Design::Native) box(8, 36, 304, 53, theme.panel(), theme.outline(), 1, 4);
  else panel(8, 36, 304, 53);
}

void Painter::previewSidebar()
{
  const int height = ListMetrics::plainRows(design) * ListMetrics::step - 2;
  const int y = plainListY(0);
  if (design == Design::Native)
    box(202, y, 110, height, theme.panel(), theme.outline(), 1, 4);
  else
    panel(202, y, 110, height);
}

void Painter::plotFrame(int x, int y, int width, int height)
{
  if (design == Design::Native)
    box(x, y, width, height, theme.surface(), theme.outline(), 1, 2);
  else
    panel(x, y, width, height);
  line(x + width / 2, y + 2, x + width / 2, y + height - 2, theme.outline());
  line(x + 2, y + height / 2, x + width - 2, y + height / 2, theme.outline());
  if (design == Design::Atlas || design == Design::Vector || design == Design::Pulse) {
    for (int step : {1, 3}) {
      const int xx = x + step * width / 4;
      const int yy = y + step * height / 4;
      const int grid = design == Design::Atlas ? 6 : 3;
      line(xx, y + height / 2 - grid, xx, y + height / 2 + grid, theme.outline());
      line(x + width / 2 - grid, yy, x + width / 2 + grid, yy, theme.outline());
    }
  }
}

void Painter::bevel(int x, int y, int w, int h, lv_color_t fill, int cut)
{
  box(x, y + cut, w, h - 2 * cut, fill, fill);
  for (int i = 0; i < cut; ++i) {
    box(x + cut - i, y + i, w - cut + i, 1, fill, fill);
    box(x, y + h - cut + i, w - i - 1, 1, fill, fill);
  }
}

void Painter::menuTile(int x, int y, bool focused, DesignIcon icon,
                       const char* name, const char* detail)
{
  bevel(x, y, 142, 43, focused ? theme.header() : theme.panel());
  menuIcon(x + 15, y + 14, icon, focused ? theme.accent() : theme.muted());
  label(x + 44, y + 7, 94, 19, name, focused ? theme.text() : theme.muted(),
        FONT(STD));
  label(x + 44, y + 26, 94, 13, detail, theme.muted(), FONT(XXS));
  if (focused) {
    line(x + 8, y, x + 51, y, theme.text());
    line(x + 100, y + 42, x + 133, y + 42, theme.accent());
  }
}

void Painter::battery(int x, int y, const char* voltage, int bars, bool warning)
{
  const auto ink = warning ? theme.warm() : theme.accent();
  const auto fill = theme.panel();
  box(x, y, 90, 34, fill, ink, 1);
  box(x + 90, y + 10, 5, 14, ink, ink);
  for (int i = 0; i < 10; ++i) {
    if (i < bars) box(x + 5 + i * 8, y + 4, 7, 26, ink, ink);
  }
  box(x + 13, y + 8, 64, 18, fill, fill);
  label(x + 13, y + 8, 64, 18, voltage, theme.text(), FONT(STD),
        LV_TEXT_ALIGN_CENTER);
}

void Painter::batteryRange(int y, const RadioBatteryRange& range, unsigned centivolts,
                           BatteryEndpoint focus, bool editing)
{
  const bool low = centivolts && centivolts <= unsigned(std::max(0, range.warning) * 10);
  const auto currentInk = low ? theme.warm() : theme.accent();
  if (design == Design::Native)
    box(8, y, 304, ListMetrics::step * 2 - 2, theme.panel(), theme.outline(), 1, 3);
  else
    panel(8, y, 304, ListMetrics::step * 2 - 2);
  box(17, y + 6, 15, 9, theme.surface(), currentInk, 1, 2);
  box(32, y + 8, 3, 5, currentInk, currentInk);
  label(41, y + 4, 97, 14, "BATTERY RANGE", theme.muted(), FONT(XXS));

  char warning[20], live[20];
  snprintf(warning, sizeof(warning), "WARN %d.%d V", range.warning / 10, range.warning % 10);
  label(145, y + 4, 75, 14, warning, low ? theme.warm() : theme.muted(), FONT(XXS),
        LV_TEXT_ALIGN_CENTER);
  if (centivolts)
    snprintf(live, sizeof(live), "%s %u.%02u V", low ? "LOW" : "LIVE",
             centivolts / 100, centivolts % 100);
  else
    snprintf(live, sizeof(live), "LIVE --");
  label(222, y + 3, 81, 16, live, currentInk, FONT(XXS), LV_TEXT_ALIGN_RIGHT);

  const auto endpoint = [&](int x, const char* name, int voltage, BatteryEndpoint end) {
    const bool active = focus == end;
    const auto ink = active ? (editing ? theme.warm() : theme.accent()) : theme.text();
    if (design == Design::Native)
      box(x, y + 20, 84, 16, active ? theme.header() : theme.surface(),
          active ? ink : theme.outline(), 1, 2);
    else
      detailTab(x, y + 20, 84, 16, active);
    char text[24];
    snprintf(text, sizeof(text), "%s %s%d.%d V", name, voltage < 0 ? "-" : "",
             std::abs(voltage) / 10, std::abs(voltage) % 10);
    label(x + 3, y + 21, 78, 14, text, ink, FONT(XXS), LV_TEXT_ALIGN_CENTER);
  };
  endpoint(16, "MIN", range.minimum, BatteryEndpoint::Minimum);
  endpoint(220, "MAX", range.maximum, BatteryEndpoint::Maximum);

  constexpr int start = 107, end = 213;
  const int trackY = y + 28;
  line(start, trackY, end, trackY, theme.outline());
  line(start, trackY - 3, start, trackY + 3, theme.muted());
  line(end, trackY - 3, end, trackY + 3, theme.muted());
  if (range.maximum <= range.minimum) return;
  const auto position = [&](int cv) {
    const int min = range.minimum * 10;
    const int max = range.maximum * 10;
    return start + (std::clamp(cv, min, max) - min) * (end - start) / (max - min);
  };
  if (centivolts) {
    const int marker = position(centivolts);
    line(start, trackY, marker, trackY, currentInk);
    box(marker - 2, trackY - 2, 5, 5, currentInk, currentInk, 0, 2);
  }
  if (range.warning > range.minimum && range.warning < range.maximum) {
    const int mark = position(range.warning * 10);
    line(mark, trackY + 3, mark, trackY + 6, theme.warm());
  }
}

void Painter::signalTrack(int x, int y, int width, int percent, int limit,
                          std::optional<int> reference)
{
  const auto position = [&](int value) {
    return x + (std::clamp(value, -limit, limit) + limit) * (width - 1) / (2 * limit);
  };
  const int middle = position(0);
  const int live = position(percent);
  const auto ink = theme.accent();
  line(x, y, x + width - 1, y, theme.outline());
  line(middle, y - 3, middle, y + 3, theme.muted());
  line(std::min(middle, live), y, std::max(middle, live), y, ink);
  line(live, y - 2, live, y + 2, ink);
  if (reference) {
    const int marker = position(*reference);
    line(marker - 2, y + 5, marker, y + 3, theme.muted());
    line(marker, y + 3, marker + 2, y + 5, theme.muted());
  }
}

void Painter::outputLane(int x, int y, int channel, int raw)
{
  char name[8];
  snprintf(name, sizeof(name), "CH%02d", channel + 1);
  const auto value = channelValueText(channel, raw);
  const int percent = calcRESXto100(raw);
  label(x, y, 39, 13, name, theme.muted(), FONT(XXS));
  label(x + 40, y - 2, 56, 16, value.c_str(), theme.text(), FONT(XS),
        LV_TEXT_ALIGN_RIGHT);
  const int marker = divRoundClosest(7 * std::clamp(percent, -100, 100), 100);
  for (int i = -7; i <= 7; ++i) {
    const bool lit = i >= std::min(marker, 0) && i <= std::max(marker, 0);
    const auto ink = lit ? theme.accent() : theme.outline();
    const int size = i == marker ? 4 : 2;
    box(x + 47 + i * 6 - size / 2, y + 19 - size / 2, size, size, ink, ink);
  }
}

void Painter::editorTab(int x, const char* title, bool focused)
{
  if (focused)
    box(x, 32, 54, 18, theme.header(), theme.header(), 0, 8);
  label(x + 2, 35, 50, 14, title, focused ? theme.accent() : theme.muted(),
        FONT(XXS), LV_TEXT_ALIGN_CENTER);
}

void Painter::dotTime(int x, int y, const char* value)
{
  static constexpr uint8_t digits[][5] = {
      {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7},
      {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7},
      {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7},
      {7, 5, 7, 1, 7}};
  int width = 0;
  for (const char* ch = value; *ch; ++ch) width += *ch == ':' ? 2 : 4;
  const int pitch = width > 27 ? 4 : 7;
  const auto ink = theme.accent();
  for (const char* ch = value; *ch; ++ch) {
    if (*ch == ':') {
      box(x, y + pitch, pitch - 1, pitch - 1, ink, ink);
      box(x, y + 3 * pitch, pitch - 1, pitch - 1, ink, ink);
      x += 2 * pitch;
      continue;
    }
    if (*ch == '-')
      box(x, y + 2 * pitch, 3 * pitch - 1, pitch - 1, ink, ink);
    if (*ch >= '0' && *ch <= '9') {
      for (int row = 0; row < 5; ++row)
        for (int col = 0; col < 3; ++col)
          if (digits[*ch - '0'][row] & (4 >> col))
            box(x + col * pitch, y + row * pitch, pitch - 1, pitch - 1, ink, ink);
    }
    x += 4 * pitch;
  }
}

void Painter::inspectorRow(int y, bool focused, const char* name,
                           const char* value, bool editing, bool opensPage)
{
  detailField(174, y, 138, name, value, focused, editing, opensPage);
}

void Painter::row(int y, bool focused, int x, int width, int height)
{
  if (design != Design::Native) {
    detailRow(x, y, width, focused, height);
    return;
  }
  if (focused) {
    bevel(x, y, width, height, theme.header(), 4);
    box(x, y + 4, 2, height - 8, theme.accent(), theme.accent());
  } else {
    line(x + 4, y + height - 1, x + width - 5, y + height - 1, theme.outline());
  }
}

void Painter::insertionMarker(int y)
{
  const auto ink = theme.accent();
  line(14, y, 309, y, ink);
  line(9, y - 2, 14, y, ink);
  line(9, y + 2, 14, y, ink);
  box(308, y - 1, 3, 3, ink, ink);
}

void Painter::glyph(int x, int y, int type, lv_color_t ink)
{
  if (type == 0) {
    box(x + 1, y + 1, 13, 3, ink, ink);
    box(x + 1, y + 6, 13, 3, ink, ink);
    box(x + 1, y + 11, 13, 3, ink, ink);
  } else if (type == 1) {
    box(x + 2, y + 1, 2, 14, ink, ink);
    box(x + 7, y + 1, 2, 14, ink, ink);
    box(x + 12, y + 1, 2, 14, ink, ink);
    box(x, y + 4, 6, 3, ink, ink);
    box(x + 5, y + 10, 6, 3, ink, ink);
    box(x + 10, y + 5, 6, 3, ink, ink);
  } else if (type == 2) {
    box(x + 7, y + 7, 2, 8, ink, ink);
    box(x + 3, y + 13, 10, 2, ink, ink);
    box(x + 4, y + 5, 2, 4, ink, ink);
    box(x + 10, y + 5, 2, 4, ink, ink);
    box(x + 1, y + 2, 2, 4, ink, ink);
    box(x + 13, y + 2, 2, 4, ink, ink);
  } else if (type == 3) {
    box(x + 1, y + 1, 6, 6, ink, ink);
    box(x + 9, y + 1, 6, 6, ink, ink);
    box(x + 1, y + 9, 6, 6, ink, ink);
    box(x + 9, y + 9, 6, 6, ink, ink);
  } else {
    box(x + 6, y + 1, 4, 14, ink, ink);
    box(x + 1, y + 6, 14, 4, ink, ink);
  }
}

void Painter::valueRow(int y, bool focused, const char* name,
                       const char* value, bool editing, bool opensPage, int indent)
{
  if (design != Design::Native) {
    detailField(8 + indent, y, 304 - indent, name, value, focused, editing, opensPage);
    return;
  }
  row(y, focused, 8 + indent, 304 - indent);
  label(19 + indent, y + 2, 153 - indent, 15, name, focused ? theme.text() : theme.muted(), FONT(XS));
  label(174, y + 2, 119, 16, value,
        focused ? (editing ? theme.warm() : theme.accent()) : theme.text(), FONT(XS),
        LV_TEXT_ALIGN_RIGHT);
  if (opensPage)
    label(298, y + 2, 11, 15, ">", theme.accent(), FONT(XS));
}

void Painter::colorRow(int y, bool focused, const char* name, uint32_t rgb)
{
  row(y, focused);
  label(19, y + 2, 194, 15, name, focused ? theme.text() : theme.muted(), FONT(XS));
  char text[8];
  snprintf(text, sizeof(text), "#%06lX", static_cast<unsigned long>(rgb & 0xFFFFFFu));
  label(213, y + 3, 54, 14, text, focused ? theme.accent() : theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
  box(275, y + 3, 19, 13, lv_color_hex(rgb), theme.outline(), 1, 2);
  label(298, y + 2, 11, 15, ">", theme.accent(), FONT(XS));
}

void Painter::checkRow(int y, bool focused, const char* name, bool checked, bool active)
{
  row(y, focused);
  label(21, y + 2, 242, 15, name, active || focused ? theme.text() : theme.muted(),
        active ? FONT(BOLD) : FONT(XS));
  if (design != Design::Native) detailTab(274, y + 2, 23, 15, checked);
  if (checked) {
    line(280, y + 9, 284, y + 13, theme.accent());
    line(284, y + 13, 291, y + 5, theme.accent());
  } else {
    line(283, y + 9, 290, y + 9, theme.outline());
  }
}

void Painter::actionRow(int y, bool focused, const char* name,
                        const char* detail, bool enabled)
{
  if (design != Design::Native && enabled) {
    detailField(8, y, 304, name, detail ? detail : "", focused, false, true, FONT(XXS));
    return;
  }
  row(y, focused);
  label(21, y + 2, detail ? 181 : 250, 15, name,
        enabled && focused ? theme.text() : theme.muted(), FONT(XS));
  if (detail)
    label(202, y + 3, 91, 13, detail, theme.muted(), FONT(XXS),
          LV_TEXT_ALIGN_RIGHT);
  if (enabled)
    label(296, y + 2, 12, 15, ">", theme.accent(), FONT(XS));
}

void Painter::splitRow(int y, bool focused, const char* name, const char* value,
                       bool editing, bool opensPage, int trailingSpace)
{
  if (design != Design::Native) {
    detailField(8, y, 184, name, value, focused, editing, opensPage, FONT(XXS), trailingSpace);
    return;
  }
  row(y, focused, 8, 184);
  label(18, y + 2, *value ? 85 : 156, 15, name, focused ? theme.text() : theme.muted());
  label(103, y + 3, 70, 14, value, editing ? theme.warm() : theme.text(),
        FONT(XXS), LV_TEXT_ALIGN_RIGHT);
  if (opensPage) label(178, y + 2, 11, 15, ">", theme.accent());
}

void Painter::editorRow(int y, bool focused, const char* name, const char* value,
                        bool editing, bool opensPage)
{
  constexpr int left = 18, arrow = 185, gap = 6;
  const int right = opensPage ? arrow - 4 : 191;
  const int width = right - left - gap;
  const int naturalName = textWidth(name, nativeFont(FONT(XS)));
  const bool showValue = *value != '\0';
  const int nameWidth = showValue ? std::clamp(naturalName, 55, 96) : width;
  const int valueWidth = width - nameWidth;
  const auto font = textWidth(value, nativeFont(FONT(XS))) <= valueWidth ? FONT(XS) : FONT(XXS);
  const auto ink = focused ? (editing ? theme.warm() : theme.accent()) : theme.text();
  row(y, focused, 8, 188);
  label(left, y + 2, nameWidth, 15, name, focused ? theme.text() : theme.muted());
  if (showValue)
    label(left + nameWidth + gap, y + 2, valueWidth, 15, value, ink, font, LV_TEXT_ALIGN_RIGHT);
  if (opensPage) label(arrow, y + 2, 10, 15, ">", theme.accent());
  if (focused && (naturalName > nameWidth ||
                  (showValue && textWidth(value, nativeFont(font)) > valueWidth))) {
    std::string fullText(name);
    if (showValue) fullText += std::string("  /  ") + value;
    if (design == Design::Fusion) {
      if (!editing) {
        focusDetail = std::move(fullText);
        focusDetailY = y;
      }
    }
    else label(left, 35, 285, 14, fullText.c_str(), ink, FONT(XXS));
  }
}

void Painter::overlayFrame(int y, const char* heading, const char* indicator,
                           bool caution, int headingWidth)
{
  panel(8, y, 304, 216 - y, caution);
  if (design == Design::Native)
    line(16, y, 304, y, caution ? theme.warm() : theme.accent());
  label(17, y + 5, headingWidth, 16, heading, theme.text(), FONT(XS));
  if (indicator && *indicator)
    label(242, y + 7, 61, 13, indicator, theme.muted(), FONT(XXS),
          LV_TEXT_ALIGN_RIGHT);
}

void Painter::choiceOverlay(const char* heading,
                            const std::vector<std::string>& choices,
                            int focused, int offset,
                            const std::vector<bool>& enabled, const char* message, int width, bool dense)
{
  char position[24];
  snprintf(position, sizeof(position), "%d/%d", choices.empty() ? 0 : focused + 1,
           static_cast<int>(choices.size()));
  const bool fusion = design == Design::Fusion;
  const int count = choices.size();
  const int rows = dense ? std::min(count, ListMetrics::denseChoiceRows) : ListMetrics::choiceRows(design);
  const int top = dense ? 218 - rows * ListMetrics::height : choiceListY(0, std::max(1, count));
  overlayFrame(dense || fusion ? top - 24 : 72, heading, position);
  for (int i = 0; i < rows; ++i) {
    int index = offset + i;
    if (index >= static_cast<int>(choices.size())) break;
    const int y = dense ? top + i * ListMetrics::height : choiceListY(i, count);
    row(y, index == focused, 16, width);
    const bool disabled = !enabled.empty() && !enabled[index];
    label(27, y + 2, width - 18, 15, choices[index].c_str(),
          disabled ? (fusion ? theme.muted() : theme.outline()) :
          index == focused ? (fusion ? theme.accent() : theme.text()) :
          dense ? theme.text() : theme.muted(), FONT(XS));
  }
  if (fusion && message && *message) notice(message);
  else footer(message && *message ? message : "WHEEL  SELECT / EXIT  BACK", "ENTER  SELECT");
}

void Painter::numberOverlay(const char* heading, const char* const labels[3],
                            const int values[3], int focused)
{
  overlayFrame(115, heading);
  for (int i = 0; i < 3; ++i) {
    int x = 28 + i * 89;
    label(x, 143, 82, 13, labels[i], theme.muted(), FONT(XXS),
          LV_TEXT_ALIGN_CENTER);
    if (design != Design::Native) {
      detailTab(x, 158, 82, 31, i == focused);
    } else if (i == focused) {
      bevel(x, 158, 82, 31, theme.header(), 5);
      box(x, 158, 3, 31, theme.accent(), theme.accent());
    } else {
      box(x, 188, 82, 1, theme.outline(), theme.outline());
    }
    char text[12];
    snprintf(text, sizeof(text), i == 0 ? "%04d" : "%02d", values[i]);
    label(x + 3, 160, 76, 25, text, theme.text(), FONT(STD),
          LV_TEXT_ALIGN_CENTER);
  }
  label(28, 196, 250, 13, "WHEEL  VALUE / L/R  FIELD",
        theme.muted(), FONT(XXS));
  footer("EXIT  CANCEL", "ENTER  SAVE");
}

void Painter::confirmation(const char* heading, const char* prompt,
                           const char* detail, const char* note,
                           const char* action, int focused, bool caution)
{
  overlayFrame(96, heading, nullptr, caution);
  label(18, 122, 282, 23, prompt, theme.text(), FONT(XS));
  if (detail && *detail)
    label(18, 147, 282, 15, detail, theme.muted(), FONT(XXS));
  if (note && *note)
    label(18, 164, 282, 14, note, theme.warm(), FONT(XXS));
  const char* choices[] = {"Cancel", action};
  for (int i = 0; i < 2; ++i) {
    const int x = 16 + i * 147;
    if (design == Design::Native)
      bevel(x, 181, 141, 27, i == focused ? theme.header() : theme.surface(), 5);
    else
      detailTab(x, 181, 141, 27, i == focused);
    if (i == focused)
      line(x + 6, 181, x + 47, 181, i == 1 && caution ? theme.warm() : theme.accent());
    label(x + 5, 186, 131, 17, choices[i], i == focused ? theme.text() : theme.muted(),
          FONT(XS), LV_TEXT_ALIGN_CENTER);
  }
  footer("EXIT  CANCEL", "ENTER  APPLY");
}

int wrapListIndex(int index, int count)
{
  if (count <= 0) return 0;
  const int remainder = index % count;
  return remainder < 0 ? remainder + count : remainder;
}

void ListCursor::move(int delta)
{
  const int current = std::clamp(selected, 0, std::max(0, itemCount - 1));
  select(wrapListIndex(current + delta, itemCount));
}

void ListCursor::select(int index)
{
  selected = std::clamp(index, 0, std::max(0, itemCount - 1));
  const int visible = std::max(1, visibleCount);
  offset = std::clamp(offset, std::max(0, selected - visible + 1),
                     std::min(selected, std::max(0, itemCount - visible)));
}

ImageCache::~ImageCache()
{
  for (auto& slot : slots) {
    lv_img_cache_invalidate_src(&slot.descriptor);
    delete slot.bitmap;
  }
}

void ImageCache::draw(lv_draw_ctx_t* ctx, int index, const char* filename,
                      int x, int y)
{
  draw(ctx, index, filename, x, y, 93, 58);
}

bool ImageCache::draw(lv_draw_ctx_t* ctx, int index, const char* filename,
                      int x, int y, int width, int height)
{
  if (!filename[0] || index < 0 || index >= int(std::size(slots))) return false;
  auto& slot = slots[index];
  const std::string name = filename;
  if (slot.filename != name || slot.width != width || slot.height != height) {
    lv_img_cache_invalidate_src(&slot.descriptor);
    delete slot.bitmap;
    slot.bitmap = nullptr;
    slot.filename = name;
    slot.width = width;
    slot.height = height;

    const std::string path = std::string(BITMAPS_PATH) + "/" + name;
    slot.bitmap = BitmapBuffer::loadBitmap(path.c_str(), BMP_ARGB4444);
    if (slot.bitmap) {
      const int inset = width == LCD_W && height == LCD_H ? 0 : 2;
      slot.bitmap->resizeToLVGL(width - inset, height - inset);
      slot.descriptor.header.always_zero = 0;
      slot.descriptor.header.w = slot.bitmap->width();
      slot.descriptor.header.h = slot.bitmap->height();
      slot.descriptor.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
      slot.descriptor.data_size = slot.bitmap->width() *
                                  slot.bitmap->height() * 3;
      slot.descriptor.data =
          reinterpret_cast<const uint8_t*>(slot.bitmap->getData());
    }
  }

  if (!slot.bitmap) return false;
  const int w = slot.bitmap->width();
  const int h = slot.bitmap->height();
  lv_area_t area = {(lv_coord_t)(x + (width - w) / 2),
                    (lv_coord_t)(y + (height - h) / 2),
                    (lv_coord_t)(x + (width - w) / 2 + w - 1),
                    (lv_coord_t)(y + (height - h) / 2 + h - 1)};
  lv_draw_img_dsc_t dsc;
  lv_draw_img_dsc_init(&dsc);
  lv_draw_img(ctx, &dsc, &area, &slot.descriptor);
  return true;
}

}  // namespace v12
