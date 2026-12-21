/* Modified by the V12 Fusion project for release r64 (2026-12-21). */
/* HelloRadio V12 dashboard and monitor pages. GPLv2 or later. */
#include "native_ui.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "edgetx.h"
#include "gui_common.h"
#include "gps.h"
#include "hal/adc_driver.h"
#include "hal/usb_driver.h"
#include "layout.h"
#include "mainwindow.h"
#include "native_modal.h"
#include "sdcard.h"
#include "storage/modelslist.h"
#include "strhelpers.h"
#include "switches.h"
#include "timers.h"
#include "widget.h"

namespace {

constexpr int firstCustomView = 3;
constexpr int dashboardContentTop(bool expanded) { return expanded ? 35 : 52; }
constexpr int dashboardContentEnd(bool expanded) { return expanded ? 236 : 218; }
constexpr int topbarSlot = -1;
constexpr rect_t displayRect{0, 0, LCD_W, LCD_H};
std::atomic<int> requestedView{-1};
unsigned widgetRevision = 0;

const LayoutFactory* layoutFor(int slot)
{
  if (slot < 0 || slot >= MAX_CUSTOM_SCREENS || !g_model.hasScreenData(slot)) return nullptr;
  const std::string_view id = g_model.getScreenLayoutId(slot);
  for (const auto* layout : LayoutFactory::getRegisteredLayouts())
    if (id == layout->getId()) return layout;
  return nullptr;
}

int dashboardCount()
{
  int count = 0;
  while (count < MAX_CUSTOM_SCREENS && g_model.hasScreenData(count) &&
         *g_model.getScreenLayoutId(count)) ++count;
  return count;
}

int dashboardListCount()
{
  return 1 + std::min<int>(MAX_CUSTOM_SCREENS, dashboardCount() + 1);
}

const char* zoneName(int slot, int zone)
{
  return slot == topbarSlot ? g_model.getTopbarData()->getWidgetName(zone) :
                              g_model.getScreenLayoutData(slot)->getWidgetName(zone);
}

const WidgetOption* widgetOptions(int slot, int zone)
{
  const auto* widget = WidgetFactory::getWidgetFactory(zoneName(slot, zone));
  return widget ? widget->getDefaultOptions() : nullptr;
}

bool isAppLayout(const LayoutFactory* layout)
{
  return layout && std::string_view(layout->getId()) == "Layout1x1AM";
}

bool dashboardFillsDisplay(const LayoutFactory* layout)
{
  return isAppLayout(layout) ||
      (layout && std::string_view(layout->getId()) == "Layout1x1");
}

int layoutOptionCount(const LayoutFactory* layout)
{
  int count = 0;
  if (layout && !dashboardFillsDisplay(layout) && layout->getLayoutOptions())
    while (count < MAX_LAYOUT_OPTIONS && layout->getLayoutOptions()[count].name) ++count;
  return count;
}

int widgetOptionCount(const WidgetOption* options)
{
  int count = 0;
  if (options) while (count < MAX_WIDGET_OPTIONS && options[count].name) ++count;
  return count;
}

void drawRadioInfo(v12::Painter& ui, int x, int y, int width, int height,
                   lv_color_t fill, lv_color_t batteryColor)
{
  const auto ink = v12::theme.text();
  const auto inactive = v12::theme.outline();
  const auto accent = v12::theme.accent();
  const int left = x + 3;
  const int top = y + 2;
  const int volts = getBatteryVoltage();
  char voltage[16];
  if (width < 90)
    snprintf(voltage, sizeof(voltage), "%d.%dV", volts / 100, volts / 10 % 10);
  else
    snprintf(voltage, sizeof(voltage), "%d.%02d V", volts / 100, volts % 100);
  ui.box(left, top + 2, 10, 7, fill, ink, 1);
  ui.box(left + 10, top + 4, 1, 3, ink, ink);
  const int bars = GET_TXBATT_BARS(6);
  ui.box(left + 2, top + 4, bars, 3, batteryColor, batteryColor);
  ui.label(left + 13, top, width - 32, 12, voltage, ink, FONT(XXS));

  constexpr int levels[] = {30, 40, 50, 60, 80};
  const int rssi = TELEMETRY_STREAMING() ? TELEMETRY_RSSI() : 0;
  for (int i = 0; i < int(std::size(levels)); ++i) {
    const auto color = rssi >= levels[i] ? accent : inactive;
    ui.box(x + width - 16 + 3 * i, top + 9 - (i + 2), 2, i + 2, color, color);
  }
  if (height < 20 || width < 46) return;

  const int base = y + 12;
  const int step = (width - 7) / 5;
  const bool usb = usbPlugged();
  const auto usbColor = usb ? (getSelectedUsbMode() == USB_UNSELECTED_MODE ? ink : accent) : inactive;
  ui.line(left + 2, base, left + 2, base + 5, usbColor);
  ui.line(left, base + 2, left + 4, base + 2, usbColor);
  ui.line(left, base + 2, left, base + 4, usbColor);
  ui.line(left + 4, base + 2, left + 4, base + 4, usbColor);

  const int log = left + step;
  const auto logColor = !usb && isFunctionActive(FUNCTION_LOGS) && BLINK_ON_PHASE ? accent : inactive;
  ui.box(log, base, 5, 6, fill, logColor, 1);
  ui.line(log + 1, base + 2, log + 3, base + 2, logColor);

  const int volume = left + 2 * step;
  const int level = g_eeGeneral.beepMode == e_mode_quiet ? 0 :
      std::clamp((int(requiredSpeakerVolume) + 5) / 6, 0, 4);
  for (int i = 0; i < 4; ++i) {
    const auto color = i < level ? accent : inactive;
    ui.line(volume + 2 * i, base + 5 - i, volume + 2 * i, base + 5, color);
  }

#if defined(USB_CHARGER)
  const int charge = left + 3 * step;
  const auto chargeColor = usbChargerLed() ? accent : inactive;
  ui.line(charge + 3, base, charge, base + 3, chargeColor);
  ui.line(charge, base + 3, charge + 4, base + 3, chargeColor);
  ui.line(charge + 4, base + 3, charge + 1, base + 6, chargeColor);
#endif
#if defined(EXTERNAL_ANTENNA)
  const int antenna = left + 4 * step;
  const auto antennaColor = isExternalAntennaEnabled() ? accent : inactive;
  ui.line(antenna + 3, base + 2, antenna + 3, base + 6, antennaColor);
  ui.line(antenna, base, antenna + 3, base + 3, antennaColor);
  ui.line(antenna + 6, base, antenna + 3, base + 3, antennaColor);
#endif
}

std::array<int, MAX_TOPBAR_ZONES> topbarWidths()
{
  std::array<int, MAX_TOPBAR_ZONES> widths{};
  int remaining = MAX_TOPBAR_ZONES;
  for (int zone = 0; zone < MAX_TOPBAR_ZONES && remaining; ++zone) {
    widths[zone] = std::clamp<int>(g_model.topbarWidgetWidth[zone], 1, remaining);
    remaining -= widths[zone];
  }
  return widths;
}

int topbarZoneCount()
{
  const auto widths = topbarWidths();
  return std::count_if(widths.begin(), widths.end(), [](int width) { return width > 0; });
}

int setupCount(int slot)
{
  if (slot == topbarSlot) return topbarZoneCount();
  const auto* layout = layoutFor(slot);
  return layout ? 2 + layoutOptionCount(layout) + layout->getZoneCount() : 1;
}

std::string screenName(int slot)
{
  return slot == topbarSlot ? "Top bar" : "Model screen " + std::to_string(slot + 1);
}

int optionNumber(WidgetPersistentData& data, const WidgetOption& option, int index)
{
  return data.hasOption(index) ? data.getSignedValue(index) : option.deflt.signedValue;
}

uint32_t optionColor(WidgetPersistentData& data, const WidgetOption& option, int index)
{
  const auto flags = data.hasOption(index) && data.getType(index) == WOV_Color ?
      data.getUnsignedValue(index) : option.deflt.unsignedValue;
  return v12::rgbFrom565(COLOR_VAL(colorToRGB(flags)));
}

std::string optionText(WidgetPersistentData& data, const WidgetOption& option, int index)
{
  const int value = optionNumber(data, option, index);
  switch (option.type) {
    case WidgetOption::Source: return getSourceString(value);
    case WidgetOption::Switch: return getSwitchPositionName(value);
    case WidgetOption::Bool: return value ? "ON" : "OFF";
    case WidgetOption::String: case WidgetOption::File: return data.getString(index);
    case WidgetOption::Timer: return "Timer " + std::to_string(value + 1);
    case WidgetOption::TextSize:
      return getStringAtIndex(STR_FONT_SIZES, std::clamp<int>(value, 0, FONTS_COUNT - 1));
    case WidgetOption::Align:
      return getStringAtIndex(STR_ALIGN_OPTS, std::clamp<int>(value, 0, ALIGN_COUNT - 1));
    case WidgetOption::Choice:
      return value > 0 && value <= static_cast<int>(option.choiceValues.size()) ?
             option.choiceValues[value - 1] : "--";
    default: return std::to_string(value);
  }
}

const char* optionLabel(const WidgetOption& option)
{
  return option.displayName ? option.displayName : option.name;
}

std::vector<std::string> filesIn(const std::string& path)
{
  std::vector<std::string> files;
  DIR dir;
  if (f_opendir(&dir, path.c_str()) != FR_OK) return files;
  FILINFO entry;
  while (f_readdir(&dir, &entry) == FR_OK && entry.fname[0]) {
    if (entry.fname[0] != '.' && !(entry.fattrib & (AM_DIR | AM_HID | AM_SYS)))
      files.emplace_back(entry.fname);
  }
  f_closedir(&dir);
  std::sort(files.begin(), files.end());
  return files;
}

void storeModelChange()
{
  ++widgetRevision;
  storageDirty(EE_MODEL);
  storageCheck(true);
}

bool layoutFlag(const LayoutFactory* layout, const LayoutPersistentData* data, int index)
{
  return index < layoutOptionCount(layout) && (data->options[index].type == LOV_Bool ?
         data->options[index].value.boolValue : layout->getLayoutOptions()[index].deflt.boolValue);
}

struct DashboardRegion {
  int slot;
  int zone;
  rect_t rect;
};

rect_t topbarZoneRect(int zone, bool expanded)
{
  const auto widths = topbarWidths();
  int units = 0;
  for (int i = 0; i < zone; ++i) units += widths[i];
  const int left = 300 * units / MAX_TOPBAR_ZONES;
  const int right = 300 * (units + widths[zone]) / MAX_TOPBAR_ZONES;
  return {coord_t(10 + left), coord_t(dashboardContentTop(expanded)), coord_t(right - left - 2), 20};
}

std::vector<DashboardRegion> topbarRegions(bool expanded)
{
  std::vector<DashboardRegion> regions;
  for (int zone = 0; zone < topbarZoneCount(); ++zone)
    if (*zoneName(topbarSlot, zone))
      regions.push_back({topbarSlot, zone, topbarZoneRect(zone, expanded)});
  return regions;
}

std::vector<DashboardRegion> dashboardRegions(int slot, const LayoutFactory* layout, bool expanded = false)
{
  const auto* data = g_model.getScreenLayoutData(slot);
  if (dashboardFillsDisplay(layout)) return {{slot, 0, displayRect}};
  const auto enabled = [&](int option) { return layoutFlag(layout, data, option); };
  std::vector<DashboardRegion> regions;
  int top = dashboardContentTop(expanded);
  if (enabled(LAYOUT_OPTION_TOPBAR)) {
    regions = topbarRegions(expanded);
    if (!regions.empty()) top += 22;
  }
  if (enabled(LAYOUT_OPTION_FM)) top += 14;
  const int height = dashboardContentEnd(expanded) - top - (enabled(LAYOUT_OPTION_TRIMS) ? 12 : 0) -
                     (enabled(LAYOUT_OPTION_SLIDERS) ? 12 : 0);
  const auto* map = layout->getZoneMap();
  for (int zone = 0; zone < layout->getZoneCount(); ++zone) {
    const auto* area = map + 4 * zone;
    const int width = 300 * area[2] / LAYOUT_MAP_DIV;
    int left = 300 * area[0] / LAYOUT_MAP_DIV;
    if (enabled(LAYOUT_OPTION_MIRRORED)) left = 300 - width - left;
    regions.push_back({slot, zone, {coord_t(10 + left), coord_t(top + height * area[1] / LAYOUT_MAP_DIV),
                       coord_t(width - 2), coord_t(height * area[3] / LAYOUT_MAP_DIV - 2)}});
  }
  return regions;
}

std::vector<DashboardRegion> diagramRegions(const LayoutFactory* layout, int slot, bool expanded = false)
{
  if (slot != topbarSlot && !layout) return {};
  if (slot >= 0) return dashboardRegions(slot, layout, expanded);
  std::vector<DashboardRegion> regions;
  if (slot == topbarSlot) {
    for (int zone = 0; zone < topbarZoneCount(); ++zone)
      regions.push_back({slot, zone, topbarZoneRect(zone, expanded)});
  } else {
    const auto* map = layout->getZoneMap();
    for (int zone = 0; zone < layout->getZoneCount(); ++zone) {
      const auto* area = map + 4 * zone;
      regions.push_back({slot, zone, {coord_t(LCD_W * area[0] / LAYOUT_MAP_DIV),
          coord_t(LCD_H * area[1] / LAYOUT_MAP_DIV),
          coord_t(LCD_W * area[2] / LAYOUT_MAP_DIV),
          coord_t(LCD_H * area[3] / LAYOUT_MAP_DIV)}});
    }
  }
  return regions;
}

void dashboardDiagram(v12::Painter& ui, int x, int y, int width, int height,
                      const std::vector<DashboardRegion>& regions, int selected = -1,
                      int selectedSlot = topbarSlot - 1)
{
  const bool numbered = width >= 80;
  ui.box(x, y, width, height, v12::theme.dashboardBackground(), v12::theme.outline(), 1, 2);
  for (const auto& region : regions) {
    const auto& rect = region.rect;
    const int left = x + 1 + rect.x * (width - 2) / LCD_W;
    const int top = y + 1 + rect.y * (height - 2) / LCD_H;
    const int w = std::max(1, x + (rect.x + rect.w) * (width - 2) / LCD_W - left);
    const int h = std::max(1, y + (rect.y + rect.h) * (height - 2) / LCD_H - top);
    const bool active = region.slot == selectedSlot && region.zone == selected;
    const bool assigned = region.slot >= topbarSlot && *zoneName(region.slot, region.zone);
    const auto ink = active ? v12::theme.accent() : assigned ? v12::theme.muted() :
                                                              v12::theme.outline();
    ui.zone(left, top, w, h, active, assigned);
    if (numbered && w >= 10 && h >= 12) {
      char number[8];
      snprintf(number, sizeof(number), "%d", region.zone + 1);
      ui.label(left, top + (h - 12) / 2, w, 12, number, ink,
               FONT(XXS), LV_TEXT_ALIGN_CENTER);
    }
  }
}

void dashboardInspector(v12::Painter& ui, const LayoutFactory* layout, int slot, int selected)
{
  const auto regions = diagramRegions(layout, slot, ui.layout() == v12::Design::Fusion);
  if (regions.empty()) return;
  const auto design = ui.layout();
  const bool readingFirst = design == v12::Design::Pulse || design == v12::Design::Stack;
  const bool inset = design == v12::Design::Orbit || design == v12::Design::Rail || design == v12::Design::Fusion;
  const int left = inset ? 209 : 201;
  const int width = inset ? 97 : 110;
  const int diagramTop = readingFirst ? 88 : 54;
  const int readingTop = readingFirst ? 52 : 141;
  if (design != v12::Design::Native) ui.panel(197, 50, 115, 128);
  ui.label(201, 37, 109, 13, slot == topbarSlot ? "TOP BAR POSITIONS" : "SCREEN PREVIEW",
           v12::theme.muted(), FONT(XXS), inset ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT);
  dashboardDiagram(ui, left, diagramTop, width, width * LCD_H / LCD_W, regions, selected, slot);
  const auto active = std::find_if(regions.begin(), regions.end(), [=](const auto& region) {
    return region.slot == slot && region.zone == selected;
  });
  if (active != regions.end()) {
    const auto& rect = active->rect;
    char name[16], size[20];
    snprintf(name, sizeof(name), "ZONE %d", selected + 1);
    snprintf(size, sizeof(size), "%d x %d px", rect.w, rect.h);
    ui.label(left, readingTop, width, 14, name, v12::theme.accent(), FONT(XXS));
    ui.label(left, readingTop + 17, width, 16, size, v12::theme.text());
  } else if (dashboardFillsDisplay(layout)) {
    ui.label(left, readingTop, width, 15, "320 x 240 px", v12::theme.text());
  }
}

std::vector<std::pair<int, std::string>> dashboardApps(int slot, const LayoutFactory* layout)
{
  std::vector<std::pair<int, std::string>> apps;
  if (!layout) return apps;
  const auto regions = dashboardRegions(slot, layout);
  for (unsigned index = 0; index < regions.size(); ++index) {
    const auto& region = regions[index];
    if (region.slot != slot) continue;
    const auto* factory = WidgetFactory::getWidgetFactory(zoneName(slot, region.zone));
    if (factory && factory->isLuaWidgetFactory())
      apps.emplace_back(index, factory->getDisplayName());
  }
  return apps;
}

#if defined(LUA)
class DashboardScriptHost final : public WidgetsContainer
{
 public:
  DashboardScriptHost(int slot, const LayoutFactory* layout, std::vector<DashboardRegion> regions)
      : WidgetsContainer(MainWindow::instance(), displayRect,
                         MAX_LAYOUT_ZONES + MAX_TOPBAR_ZONES),
        appMode(isAppLayout(layout)),
        regions(std::move(regions))
  {
    lv_obj_remove_style_all(getLvObj());
    setRect(displayRect);
    lv_obj_set_style_bg_color(getLvObj(), v12::theme.dashboardBackground(), LV_PART_MAIN);
    lv_obj_clear_flag(getLvObj(), LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    hide();
    for (unsigned i = 0; i < this->regions.size(); ++i) {
      const auto& region = this->regions[i];
      if (region.slot != slot) continue;
      const auto* factory = WidgetFactory::getWidgetFactory(zoneName(region.slot, region.zone));
      if (factory && factory->isLuaWidgetFactory()) createWidget(i, factory);
    }
  }

  bool fullscreen() const
  {
    for (unsigned index = 0; index < regions.size(); ++index)
      if (widgets[index] && widgets[index]->isFullscreen()) return true;
    return false;
  }

  void refresh(bool visible)
  {
    const bool opaque = visible && fullscreen();
    if (opaque) {
      const auto background = v12::theme.dashboardBackground();
      if (lv_obj_get_style_bg_color(getLvObj(), LV_PART_MAIN).full != background.full)
        lv_obj_set_style_bg_color(getLvObj(), background, LV_PART_MAIN);
    }
    if (opaque != opaqueBackground) {
      lv_obj_set_style_bg_opa(getLvObj(), opaque ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN);
      opaqueBackground = opaque;
    }
    if (visible != visibleHost) {
      show(visible);
      visibleHost = visible;
    }
    if (hasWidgets) refreshWidgets(visible);
  }

  unsigned getZonesCount() const override { return regions.size(); }
  rect_t getZone(unsigned index) const override { return regions[index].rect; }
  bool isAppMode() const override { return appMode; }

  Widget* createWidget(unsigned index, const WidgetFactory* factory) override
  {
    const auto& region = regions[index];
    auto* widget = factory->create(this, region.rect, region.slot, region.zone, false);
    if (widget) {
      widget->setNativeContainer(this);
      lv_obj_clear_flag(widget->getLvObj(), LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
      widgets[index] = widget;
      hasWidgets = true;
    }
    return widget;
  }

  const bool appMode;
  bool hasWidgets = false;

 private:
  std::vector<DashboardRegion> regions;
  bool opaqueBackground = false;
  bool visibleHost = false;
};
#endif

}  // namespace

void V12NativeUI::requestMainView(uint8_t view)
{
  requestedView.store(view, std::memory_order_relaxed);
}

void V12NativeUI::closeDashboardScripts()
{
  for (auto* host : dashboardScriptHosts)
    if (host) host->closeWindow();
  dashboardScriptHosts.clear();
  if (dashboardTopbarHost) dashboardTopbarHost->closeWindow();
  dashboardTopbarHost = nullptr;
}

void V12NativeUI::updateDashboardScripts()
{
#if defined(LUA)
  const int slot = dashboardView - firstCustomView;
  const auto* layout = screen == Screen::Dashboard ? layoutFor(slot) : nullptr;
  const auto* model = modelCellManager.getCurrentModel();
  const bool expanded = design.active() == v12::Design::Fusion;
  if (dashboardScriptModel != model || dashboardScriptRevision != widgetRevision ||
      dashboardScriptExpanded != expanded) {
    closeDashboardScripts();
    dashboardScriptModel = model;
    dashboardScriptRevision = widgetRevision;
    dashboardScriptExpanded = expanded;
    const int count = dashboardCount();
    dashboardScriptHosts.resize(count);
    for (int i = 0; i < count; ++i) {
      const auto* item = layoutFor(i);
      if (item && !dashboardApps(i, item).empty())
        dashboardScriptHosts[i] = new DashboardScriptHost(i, item, dashboardRegions(i, item, expanded));
    }
    auto topbar = topbarRegions(expanded);
    for (const auto& region : topbar) {
      const auto* factory = WidgetFactory::getWidgetFactory(zoneName(region.slot, region.zone));
      if (factory && factory->isLuaWidgetFactory()) {
        dashboardTopbarHost = new DashboardScriptHost(topbarSlot, nullptr, std::move(topbar));
        break;
      }
    }
  }
  auto* host = slot >= 0 && slot < int(dashboardScriptHosts.size()) ?
      static_cast<DashboardScriptHost*>(dashboardScriptHosts[slot]) : nullptr;
  if (dashboardLaunchZone >= 0 && !Window::topWindow()) {
    if (layout && host)
      if (auto* widget = host->getWidget(dashboardLaunchZone)) widget->setFullscreen(true);
    dashboardLaunchZone = -1;
  }
  for (auto* entry : dashboardScriptHosts)
    if (entry) static_cast<DashboardScriptHost*>(entry)->refresh(layout && entry == host);
  if (dashboardTopbarHost) {
    const bool showTopbar = layout && !dashboardFillsDisplay(layout) && (!host || !host->fullscreen()) &&
        layoutFlag(layout, g_model.getScreenLayoutData(slot), LAYOUT_OPTION_TOPBAR);
    static_cast<DashboardScriptHost*>(dashboardTopbarHost)->refresh(showTopbar);
  }
#endif
}

bool V12NativeUI::isMainView() const
{
  return isMainView(screen);
}

bool V12NativeUI::isMainView(Screen page)
{
  return page == Screen::Home || page == Screen::Dashboard ||
         page == Screen::ChannelMonitor || page == Screen::ControlMonitor;
}

void V12NativeUI::pollMainViewRequest()
{
  if (!isMainView()) return;
  const int view = requestedView.exchange(-1, std::memory_order_relaxed);
  if (view < 0 || view >= dashboardCount()) return;
  dashboardView = firstCustomView + view;
  screen = Screen::Dashboard;
  selection = scroll = 0;
  if (g_model.view != view) {
    g_model.view = view;
    storageDirty(EE_MODEL);
  }
}

void V12NativeUI::openDashboardSetup(bool showList)
{
  dashboardOrigin = screen;
  dashboardSlot = showList ? 0 : dashboardView - firstCustomView;
  screen = showList ? Screen::DashboardList : Screen::DashboardSetup;
  selection = scroll = 0;
  dashboardEditing = false;
  actionMessage.clear();
}

int V12NativeUI::mainViewIndex() const
{
  switch (screen) {
    case Screen::Home: return 0;
    case Screen::ChannelMonitor: return 1;
    case Screen::ControlMonitor: return 2;
    default: return dashboardView;
  }
}

int V12NativeUI::mainViewCount() const
{
  return firstCustomView + dashboardCount();
}

void V12NativeUI::drawMainViewPages(v12::Painter& ui)
{
  using Icon = v12::Painter::PageIcon;
  static constexpr Icon views[] = {Icon::Home, Icon::Channels, Icon::Controls};
  ui.pageStrip({firstCustomView + dashboardCount(), mainViewIndex()}, 309, 34,
               views, std::size(views));
}

void V12NativeUI::changeMainView(int direction)
{
  const int count = firstCustomView + dashboardCount();
  dashboardView = (mainViewIndex() + direction + count) % count;
  screen = dashboardView == 0 ? Screen::Home : dashboardView == 1 ? Screen::ChannelMonitor :
           dashboardView == 2 ? Screen::ControlMonitor : Screen::Dashboard;
  selection = scroll = 0;
  if (screen == Screen::Dashboard && g_model.view != dashboardView - firstCustomView) {
    g_model.view = dashboardView - firstCustomView;
    storageDirty(EE_MODEL);
  }
}

bool V12NativeUI::moveDashboard(int direction)
{
  int count = 0;
  switch (screen) {
    case Screen::DashboardApps: {
      const int slot = dashboardView - firstCustomView;
      count = dashboardApps(slot, layoutFor(slot)).size();
      break;
    }
    case Screen::ChannelMonitor: count = MAX_OUTPUT_CHANNELS; break;
    case Screen::ControlMonitor: return true;
    case Screen::LogicalMonitor: count = MAX_LOGICAL_SWITCHES; break;
    case Screen::DashboardList: count = dashboardListCount(); break;
    case Screen::DashboardSetup: count = setupCount(dashboardSlot); break;
    case Screen::DashboardZone: {
      const int first = dashboardSlot == topbarSlot ? 2 : 1;
      if (dashboardEditing) {
        const auto& option = widgetOptions(dashboardSlot, dashboardZone)[selection - first];
        dashboardNumber = std::clamp<int>(dashboardNumber + direction, option.min.signedValue,
                                         option.max.signedValue);
        return true;
      }
      count = first + widgetOptionCount(widgetOptions(dashboardSlot, dashboardZone));
      break;
    }
    case Screen::DashboardChoice: count = dashboardChoiceLabels.size(); break;
    default: return false;
  }
  v12::ListCursor cursor(selection, scroll, count, visibleRows(screen));
  cursor.move(direction);
  return true;
}

bool V12NativeUI::backDashboard()
{
  switch (screen) {
    case Screen::DashboardApps:
      screen = Screen::Dashboard;
      break;
    case Screen::Dashboard: case Screen::ChannelMonitor: case Screen::LogicalMonitor:
    case Screen::ControlMonitor:
      screen = Screen::Home;
      break;
    case Screen::DashboardList:
      screen = dashboardOrigin;
      if (screen == Screen::Dashboard && !layoutFor(dashboardView - firstCustomView)) screen = Screen::Home;
      break;
    case Screen::DashboardSetup:
      if (dashboardOrigin == Screen::Dashboard && layoutFor(dashboardView - firstCustomView)) {
        screen = Screen::Dashboard;
      } else {
        screen = Screen::DashboardList;
        selection = std::clamp(dashboardSlot + 1, 0, dashboardListCount() - 1);
        scroll = std::max(0, selection - visibleRows(screen) + 1);
      }
      break;
    case Screen::DashboardZone:
      if (dashboardEditing) {
        dashboardEditing = false;
      } else {
        selection = dashboardSlot == topbarSlot ? dashboardZone :
                    1 + layoutOptionCount(layoutFor(dashboardSlot)) + dashboardZone;
        scroll = std::max(0, selection - visibleRows(screen) + 1);
        screen = Screen::DashboardSetup;
      }
      break;
    case Screen::DashboardText: case Screen::DashboardChoice:
      screen = overlayBaseScreen;
      selection = overlayBaseSelection;
      scroll = overlayBaseScroll;
      break;
    default: return false;
  }
  return true;
}

bool V12NativeUI::activateDashboard()
{
  const auto enterChoices = [&](DashboardChoice kind, int active) {
    dashboardChoice = kind;
    screen = Screen::DashboardChoice;
    selection = std::clamp(active, 0, std::max(0, int(dashboardChoiceLabels.size()) - 1));
    scroll = std::max(0, selection - v12::ListMetrics::choices + 1);
  };
  if (screen == Screen::Dashboard) {
    const int slot = dashboardView - firstCustomView;
    const auto* layout = layoutFor(slot);
    const auto apps = dashboardApps(slot, layout);
    if (apps.empty()) {
      openSystemMenu();
    } else if (apps.size() == 1) {
      dashboardLaunchZone = apps.front().first;
    } else {
      screen = Screen::DashboardApps;
      selection = scroll = 0;
    }
  } else if (screen == Screen::DashboardApps) {
    const int slot = dashboardView - firstCustomView;
    const auto apps = dashboardApps(slot, layoutFor(slot));
    if (selection < int(apps.size())) dashboardLaunchZone = apps[selection].first;
    screen = Screen::Dashboard;
  } else if (screen == Screen::ChannelMonitor || screen == Screen::LogicalMonitor ||
             screen == Screen::ControlMonitor) {
    openSystemMenu();
  } else if (screen == Screen::DashboardList) {
    dashboardSlot = selection - 1;
    screen = Screen::DashboardSetup;
    selection = scroll = 0;
  } else if (screen == Screen::DashboardSetup) {
    const auto* layout = layoutFor(dashboardSlot);
    if (dashboardSlot == topbarSlot) {
      dashboardZone = selection;
      screen = Screen::DashboardZone;
      selection = scroll = 0;
    } else if (selection == 0) {
      dashboardLayoutOptions.clear();
      dashboardChoiceLabels.clear();
      int active = 0;
      for (const auto* item : LayoutFactory::getRegisteredLayouts()) {
        if (item == layout) active = dashboardLayoutOptions.size();
        dashboardLayoutOptions.push_back(item);
        dashboardChoiceLabels.emplace_back(item->getName());
      }
      if (!dashboardLayoutOptions.empty()) enterChoices(DashboardChoice::Layout, active);
    } else if (layout && selection <= layoutOptionCount(layout)) {
      const auto& option = layout->getLayoutOptions()[selection - 1];
      auto& value = g_model.getScreenLayoutData(dashboardSlot)->options[selection - 1];
      if (option.type == LayoutOption::Bool) {
        const bool current = value.type == LOV_Bool ? value.value.boolValue : option.deflt.boolValue;
        value.type = LOV_Bool;
        value.value.boolValue = !current;
        storeModelChange();
      }
    } else if (layout && selection == setupCount(dashboardSlot) - 1) {
      if (v12::confirm("REMOVE SCREEN", "Remove this model screen and its widgets?", true, {})) {
        g_model.removeScreenLayout(dashboardSlot);
        g_model.view = std::min<int>(g_model.view, std::max(0, dashboardCount() - 1));
        storeModelChange();
        screen = Screen::DashboardList;
        selection = scroll = 0;
      }
    } else if (layout) {
      dashboardZone = selection - layoutOptionCount(layout) - 1;
      screen = Screen::DashboardZone;
      selection = scroll = 0;
    }
  } else if (screen == Screen::DashboardZone && selection == 0) {
    dashboardChoiceLabels = {"None"};
    dashboardWidgetOptions = {nullptr};
    int active = 0;
    const std::string_view current = zoneName(dashboardSlot, dashboardZone);
    for (const auto* widget : WidgetFactory::getRegisteredWidgets()) {
      if (current == widget->getName()) active = dashboardWidgetOptions.size();
      dashboardWidgetOptions.push_back(widget);
      dashboardChoiceLabels.emplace_back(widget->getDisplayName());
    }
    enterChoices(DashboardChoice::Widget, active);
  } else if (screen == Screen::DashboardZone && dashboardSlot == topbarSlot && selection == 1) {
    const auto widths = topbarWidths();
    int remaining = MAX_TOPBAR_ZONES;
    for (int i = 0; i < dashboardZone; ++i) remaining -= widths[i];
    dashboardChoiceLabels.clear();
    for (int width = 1; width <= remaining; ++width)
      dashboardChoiceLabels.push_back(std::to_string(width) + " / " + std::to_string(MAX_TOPBAR_ZONES));
    enterChoices(DashboardChoice::TopbarWidth, widths[dashboardZone] - 1);
  } else if (screen == Screen::DashboardZone) {
    dashboardWidgetField = selection - (dashboardSlot == topbarSlot ? 2 : 1);
    auto* data = g_model.getWidgetData(dashboardSlot, dashboardZone);
    const auto& option = widgetOptions(dashboardSlot, dashboardZone)[dashboardWidgetField];
    if (option.type != WidgetOption::Color) data->setDefault(dashboardWidgetField, &option, false);
    const int current = optionNumber(*data, option, dashboardWidgetField);
    if (option.type == WidgetOption::Bool) {
      data->setBoolValue(dashboardWidgetField, !current);
      storeModelChange();
    } else if (option.type == WidgetOption::Integer || option.type == WidgetOption::Slider) {
      if (dashboardEditing) {
        data->setSignedValue(dashboardWidgetField, dashboardNumber);
        storeModelChange();
      } else {
        dashboardNumber = std::clamp<int>(current, option.min.signedValue, option.max.signedValue);
      }
      dashboardEditing = !dashboardEditing;
    } else if (option.type == WidgetOption::Color) {
      openColorPicker(optionLabel(option), optionColor(*data, option, dashboardWidgetField),
                      [this, slot = dashboardSlot, zone = dashboardZone, field = dashboardWidgetField](uint32_t color) {
        auto* widget = g_model.getWidgetData(slot, zone);
        widget->setType(field, WOV_Color);
        widget->setUnsignedValue(field, RGB2FLAGS(GET_RED32(color), GET_GREEN32(color), GET_BLUE32(color)));
        storeModelChange();
      });
    } else if (option.type == WidgetOption::String) {
      editBuffer = optionText(*data, option, dashboardWidgetField);
      screen = Screen::DashboardText;
      selection = 0;
    } else if (option.type == WidgetOption::File) {
      dashboardChoiceLabels = filesIn(option.fileSelectPath);
      dashboardChoiceLabels.insert(dashboardChoiceLabels.begin(), "None");
      const auto name = data->getString(dashboardWidgetField);
      const auto found = std::find(dashboardChoiceLabels.begin(), dashboardChoiceLabels.end(), name);
      enterChoices(DashboardChoice::Value, found == dashboardChoiceLabels.end() ? 0 :
                   found - dashboardChoiceLabels.begin());
    } else {
      dashboardChoiceLabels.clear();
      dashboardChoiceValues.clear();
      const auto append = [&](int value, std::string label) {
        dashboardChoiceValues.push_back(value);
        dashboardChoiceLabels.emplace_back(std::move(label));
      };
      switch (option.type) {
        case WidgetOption::Source:
          for (int i = 0; i <= MIXSRC_LAST_TELEM; ++i)
            if (isSourceAvailable(i)) append(i, sourceChoiceText(i));
          break;
        case WidgetOption::Switch:
          for (int i = option.min.signedValue; i <= option.max.signedValue; ++i)
            if (isSwitchAvailableInMixes(i)) append(i, switchChoiceText(i));
          break;
        case WidgetOption::Timer:
          for (int i = 0; i < TIMERS; ++i) append(i, "Timer " + std::to_string(i + 1));
          break;
        case WidgetOption::TextSize:
          for (int i = 0; i < FONTS_COUNT; ++i) append(i, getStringAtIndex(STR_FONT_SIZES, i));
          break;
        case WidgetOption::Align:
          for (int i = 0; i < ALIGN_COUNT; ++i) append(i, getStringAtIndex(STR_ALIGN_OPTS, i));
          break;
        case WidgetOption::Choice:
          for (size_t i = 0; i < option.choiceValues.size(); ++i) append(i + 1, option.choiceValues[i]);
          break;
        default: break;
      }
      if (!dashboardChoiceValues.empty()) {
        const auto found = std::find(dashboardChoiceValues.begin(), dashboardChoiceValues.end(), current);
        enterChoices(DashboardChoice::Value, found == dashboardChoiceValues.end() ? 0 :
                     found - dashboardChoiceValues.begin());
        if (option.type == WidgetOption::Source)
          beginControlSelection(v12::ControlChoice::Source, dashboardChoiceValues);
        else if (option.type == WidgetOption::Switch)
          beginControlSelection(v12::ControlChoice::Switch, dashboardChoiceValues);
      }
    }
  } else if (screen == Screen::DashboardChoice) {
    if (dashboardChoice == DashboardChoice::TopbarWidth) {
      const auto widths = topbarWidths();
      int remaining = MAX_TOPBAR_ZONES;
      for (int zone = 0; zone < MAX_TOPBAR_ZONES; ++zone) {
        const int requested = zone == dashboardZone ? selection + 1 : std::max(1, widths[zone]);
        const int width = std::min(requested, remaining);
        g_model.topbarWidgetWidth[zone] = width;
        remaining -= width;
      }
      storeModelChange();
    } else if (dashboardChoice == DashboardChoice::Layout) {
      const auto* layout = dashboardLayoutOptions[selection];
      if (layout != layoutFor(dashboardSlot)) {
        layout->initPersistentData(dashboardSlot, !g_model.hasScreenData(dashboardSlot));
        g_model.setScreenLayoutId(dashboardSlot, layout->getId());
        storeModelChange();
      }
    } else if (dashboardChoice == DashboardChoice::Widget) {
      const auto* widget = dashboardWidgetOptions[selection];
      const char* name = widget ? widget->getName() : "";
      if (std::string_view(zoneName(dashboardSlot, dashboardZone)) != name) {
        auto assign = [&](auto* layout) {
          layout->clearZone(dashboardZone);
          layout->setWidgetName(dashboardZone, name);
        };
        if (dashboardSlot == topbarSlot) assign(g_model.getTopbarData());
        else assign(g_model.getScreenLayoutData(dashboardSlot));
        if (widget) {
          widget->parseOptionDefaults();
          auto* data = g_model.getWidgetData(dashboardSlot, dashboardZone);
          const auto* options = widget->getDefaultOptions();
          for (int i = 0; i < widgetOptionCount(options); ++i) data->setDefault(i, &options[i], true);
        }
        storeModelChange();
      }
    } else {
      auto* data = g_model.getWidgetData(dashboardSlot, dashboardZone);
      const auto& option = widgetOptions(dashboardSlot, dashboardZone)[dashboardWidgetField];
      if (option.type == WidgetOption::File)
        data->setString(dashboardWidgetField, selection ? dashboardChoiceLabels[selection].c_str() : "");
      else
        data->setSignedValue(dashboardWidgetField, dashboardChoiceValues[selection]);
      storeModelChange();
    }
    backDashboard();
  } else if (screen == Screen::DashboardText) {
    auto* data = g_model.getWidgetData(dashboardSlot, dashboardZone);
    actionMessage.clear();
    data->setString(dashboardWidgetField, editBuffer.c_str());
    storeModelChange();
    backDashboard();
  } else {
    return false;
  }
  return true;
}

void V12NativeUI::drawDashboardWidget(lv_draw_ctx_t* ctx, int modelScreen, int zone,
                                      int x, int y, int width, int height)
{
  if (width < 18 || height < 12) return;
  const std::string_view kind = zoneName(modelScreen, zone);
  if (kind.empty()) return;
  const auto* factory = WidgetFactory::getWidgetFactory(kind.data());
  if (factory && factory->isLuaWidgetFactory()) return;
  auto* data = g_model.getWidgetData(modelScreen, zone);
  const auto* options = widgetOptions(modelScreen, zone);
  const auto number = [&](int slot) { return options ? optionNumber(*data, options[slot], slot) : 0; };
  const auto color = [&](int slot, bool background = false) {
    const unsigned flags = number(slot);
    if (!(flags & RGB_FLAG)) return background ? v12::theme.panel() : v12::theme.text();
    const auto rgb = COLOR_VAL(colorToRGB(flags));
    return lv_color_make(GET_RED(rgb), GET_GREEN(rgb), GET_BLUE(rgb));
  };
  const auto align = [](int alignment) {
    return alignment == ALIGN_CENTER ? LV_TEXT_ALIGN_CENTER :
           alignment == ALIGN_RIGHT ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT;
  };
  const auto size = [&](int index) {
    const auto font = LcdFlags(std::clamp<int>(index, 0, FONTS_COUNT - 1) << 8);
    return getFont(font)->line_height <= height - 4 ? font : FONT(XXS);
  };
  auto ui = detailPainter(ctx);
  const auto label = [&](const char* text, lv_color_t ink = v12::theme.text(), LcdFlags font = FONT(XS),
                         lv_text_align_t alignment = LV_TEXT_ALIGN_LEFT, int offset = 0) {
    ui.label(x + 5, y + 3 + offset, width - 10, std::max(1, height - 4 - offset),
             text, ink, font, alignment);
  };
  const bool modelBackground = kind == "ModelBmp" && number(2);
  const bool outputBackground = kind == "Outputs" && number(2);
  const auto fill = modelBackground || outputBackground ? color(3, true) : v12::theme.panel();
  if (x == 0 && y == 0 && width == LCD_W && height == LCD_H)
    ui.box(x, y, width, height, fill, fill);
  else
    ui.bevel(x, y, width, height, fill, 4);

  if (kind == "Text") {
    const std::string text = data->hasOption(0) ? data->getString(0) : options[0].deflt.stringValue;
    const auto font = size(number(2));
    if (number(3)) ui.label(x + 6, y + 4, width - 10, height - 4, text.c_str(), lv_color_black(), font, align(number(4)));
    label(text.c_str(), color(1), font, align(number(4)));
  } else if (kind == "Value" || kind == "Gauge") {
    const int source = number(0);
    if (source < -INPUTSRC_LAST || source > INPUTSRC_LAST) return;
    const std::string name = getSourceString(source);
    const int raw = getValue(source);
    const int sensor = (std::abs(source) - MIXSRC_FIRST_TELEM) / 3;
    std::string display = std::abs(source) >= MIXSRC_FIRST_TELEM && sensor < MAX_TELEMETRY_SENSORS ?
        v12::sensorLiveText(sensor) : getSourceCustomValueString(source, raw, 0);
    const bool gauge = kind == "Gauge";
    if (height >= 36) label(name.c_str(), v12::theme.muted(), FONT(XXS), gauge ? LV_TEXT_ALIGN_LEFT : align(number(3)));
    const auto font = height >= 70 ? FONT(L) : FONT(XXS);
    if (!gauge && number(2)) ui.label(x + 6, y + (height >= 36 ? 18 : 4), width - 10,
                                     height - 4, display.c_str(), lv_color_black(), font, align(number(4)));
    label(display.c_str(), gauge ? v12::theme.text() : color(1), font,
          gauge ? LV_TEXT_ALIGN_LEFT : align(number(4)), height >= 36 ? 14 : 0);
    if (gauge && height >= 26) {
      const int low = std::min(number(1), number(2));
      const int high = std::max(number(1), number(2));
      const int position = number(1) > number(2) ? high - std::clamp(raw, low, high) : std::clamp(raw, low, high) - low;
      const int fill = high > low ? (width - 10) * position / (high - low) : 0;
      ui.box(x + 5, y + height - 9, width - 10, 4, v12::theme.outline(), v12::theme.outline());
      if (fill) ui.box(x + 5, y + height - 9, fill, 4, color(3), color(3));
    }
  } else if (kind == "Timer") {
    const int timer = std::clamp<int>(number(0), 0, TIMERS - 1);
    std::string name(g_model.timers[timer].name, strnlen(g_model.timers[timer].name, LEN_TIMER_NAME));
    if (name.empty()) name = "Timer " + std::to_string(timer + 1);
    if (height >= 36) label(name.c_str(), v12::theme.muted(), FONT(XXS));
    label(getTimerString(timersStates[timer].val), v12::theme.text(),
          height >= 70 ? FONT(L) : FONT(XXS), LV_TEXT_ALIGN_LEFT, height >= 36 ? 13 : 0);
  } else if (kind == "ModelBmp") {
    auto* model = modelCellManager.getCurrentModel();
    if (!model) return;
    label(model->modelName, number(4) ? v12::theme.text() : color(0), size(number(1)));
    if (height > 28) drawModelImage(ctx, 0, model, x + 5, y + 22, width - 10, height - 25);
  } else if (kind == "Outputs") {
    const int start = std::clamp<int>(number(0), 1, MAX_OUTPUT_CHANNELS);
    const int last = std::clamp<int>(number(1), start, MAX_OUTPUT_CHANNELS);
    const int columns = std::max(1, width / 82);
    const int rows = (last - start + columns) / columns;
    const int step = std::clamp(height / std::max(1, rows), 5, 15);
    for (int channel = start; channel <= last; ++channel) {
      const int left = x + 5 + ((channel - start) % columns) * (width - 10) / columns;
      const int top = y + 3 + (channel - start) / columns * step;
      if (top + step >= y + height) break;
      const int lane = (width - 10) / columns;
      const int raw = channelOutputs[channel - 1];
      const int limit = g_model.extendedLimits ? LIMIT_EXT_PERCENT : LIMIT_STD_PERCENT;
      const int value = std::clamp(calcRESXto100(raw), -limit, limit);
      const bool showText = step >= 12 && lane >= 52;
      if (showText) {
        const std::string name = getSourceString(MIXSRC_FIRST_CH + channel - 1);
        const auto live = v12::channelValueText(channel - 1, raw);
        ui.label(left, top, lane - 40, step, name.c_str(), color(4), FONT(XXS));
        ui.label(left + lane - 40, top, 37, step, live.c_str(), color(4), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
      }
      const int middle = left + (lane - 4) / 2;
      const int mark = middle + value * (lane - 4) / (2 * limit);
      const int lineY = top + (showText ? step - 1 : step / 2);
      ui.line(left, lineY, left + lane - 4, lineY, v12::theme.outline());
      ui.line(middle, lineY, mark, lineY, color(5));
    }
  } else if (kind == "Radio Info") {
    const int bars = GET_TXBATT_BARS(100);
    const int level = bars >= 60 ? 2 : bars >= 30 ? 1 : 0;
    drawRadioInfo(ui, x, y, width, height, fill, color(level));
  } else if (kind == "Date Time") {
    int parts[6];
    v12::readRadioClock(parts);
    char time[24];
    snprintf(time, sizeof(time), "%02d:%02d", parts[3], parts[4]);
    label(time, color(0), height >= 50 ? FONT(L) : FONT(XXS));
    if (height >= 50) {
      char date[24];
      snprintf(date, sizeof(date), "%04d-%02d-%02d", parts[0], parts[1], parts[2]);
      label(date, color(0), FONT(XXS), LV_TEXT_ALIGN_LEFT, 26);
    }
#if defined(INTERNAL_GPS)
  } else if (kind == "Internal GPS") {
    const auto status = gpsData.fix ? std::to_string(gpsData.numSat) + " SAT" : "NO FIX";
    label(status.c_str(), gpsData.fix ? v12::theme.accent() : v12::theme.muted(), FONT(XXS));
#endif
  } else {
    label(kind.data(), v12::theme.muted(), FONT(XXS));
  }
}

void V12NativeUI::drawDashboardLayoutChoices(v12::Painter& ui, int first)
{
  constexpr int candidateSlot = topbarSlot - 1;
  for (int row = 0; row < visibleRows(screen) &&
                    first + row < static_cast<int>(dashboardLayoutOptions.size()); ++row) {
    const auto* layout = dashboardLayoutOptions[first + row];
    const auto regions = diagramRegions(layout, candidateSlot);
    dashboardDiagram(ui, 158, ui.choiceListY(row, dashboardLayoutOptions.size()) + 1, 24, 17, regions,
                     first + row == selection && dashboardFillsDisplay(layout) ? 0 : -1);
  }
  if (selection < static_cast<int>(dashboardLayoutOptions.size())) {
    const auto* layout = dashboardLayoutOptions[selection];
    const int y = ui.layout() == v12::Design::Fusion ? 72 : 96;
    const int height = 206 - y;
    ui.box(190, y, 114, height, v12::theme.panel(), v12::theme.outline(), 1, 3);
    dashboardDiagram(ui, 196, y + 6, 102, height - 33, diagramRegions(layout, candidateSlot));
    ui.label(196, 185, 102, 14, layout->getName(), v12::theme.text(),
             FONT(XXS), LV_TEXT_ALIGN_CENTER);
  }
}

bool V12NativeUI::drawDashboardPage(lv_draw_ctx_t* ctx)
{
  if (screen == Screen::ControlMonitor) {
    drawControlMonitor(ctx);
    return true;
  }
  auto ui = detailPainter(ctx);
  if (screen == Screen::ChannelMonitor || screen == Screen::LogicalMonitor) {
    const bool channels = screen == Screen::ChannelMonitor;
    ui.title(channels ? "CHANNEL MONITOR" : "LOGICAL SWITCHES", nullptr);
    ui.label(15, 38, 190, 13, channels ? "MIX MARKER / OUTPUT BAR" : "SWITCH / STATE",
             v12::theme.accent(), FONT(XXS));
    if (channels) drawMainViewPages(ui);
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int index = scroll + i;
      if (index >= (channels ? MAX_OUTPUT_CHANNELS : MAX_LOGICAL_SWITCHES)) break;
      const int y = v12::ListMetrics::y(i);
      if (channels) {
        const std::string name = getSourceString(MIXSRC_FIRST_CH + index);
        const int mix = calcRESXto100(ex_chans[index]);
        const int output = calcRESXto100(channelOutputs[index]);
        const auto mixText = v12::channelValueText(index, ex_chans[index]);
        const auto outputText = v12::channelMicrosecondsText(index, channelOutputs[index]);
        ui.row(y, selection == index);
        ui.label(17, y + 2, 91, 16, name.c_str(), v12::theme.text());
        ui.signalTrack(112, y + 8, 92, output,
                       g_model.extendedLimits ? LIMIT_EXT_PERCENT : LIMIT_STD_PERCENT, mix);
        ui.label(212, y + 2, 42, 16, mixText.c_str(), v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
        ui.label(262, y + 2, 42, 16, outputText.c_str(), v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
      } else {
        const auto label = "L" + std::to_string(index + 1);
        const bool active = getSwitch(SWSRC_FIRST_LOGICAL_SWITCH + index);
        ui.checkRow(y, selection == index, label.c_str(), active, active);
      }
    }
    ui.footer(channels ? "L/R  VIEWS" : "EXIT  BACK", "ROTATE  SCROLL");
  } else if (screen == Screen::Dashboard) {
    const int slot = dashboardView - firstCustomView;
    const auto* factory = layoutFor(slot);
    if (dashboardFillsDisplay(factory)) {
      drawDashboardWidget(ctx, slot, 0, displayRect.x, displayRect.y, displayRect.w, displayRect.h);
      return true;
    }
    auto* model = modelCellManager.getCurrentModel();
    if (ui.layout() == v12::Design::Fusion) {
      ui.title(model ? model->modelName : "CUSTOM SCREEN", "",
               v12::mainViewTabs(mainViewCount(), mainViewIndex(), true));
    } else {
      ui.title(model ? model->modelName : "CUSTOM SCREEN", screenName(slot).c_str());
      drawMainViewPages(ui);
    }
    if (factory) {
      const auto* data = g_model.getScreenLayoutData(slot);
      const auto enabled = [&](int option) { return layoutFlag(factory, data, option); };
      const bool expanded = ui.layout() == v12::Design::Fusion;
      const auto regions = dashboardRegions(slot, factory, expanded);
      if (enabled(LAYOUT_OPTION_FM)) {
        char mode[LEN_FLIGHT_MODE_NAME + 8] = {};
        const int top = dashboardContentTop(expanded) +
            (!regions.empty() && regions.front().slot == topbarSlot ? 22 : 0);
        ui.label(12, top, 290, 13, getFlightModeString(mode, getFlightMode()), v12::theme.muted(), FONT(XXS));
      }
      const bool trims = enabled(LAYOUT_OPTION_TRIMS);
      const bool pots = enabled(LAYOUT_OPTION_SLIDERS);
      const int bottomRail = dashboardContentEnd(expanded) - 5;
      for (const auto& region : regions)
        drawDashboardWidget(ctx, region.slot, region.zone, region.rect.x, region.rect.y, region.rect.w, region.rect.h);
      if (trims) {
        const int count = keysGetMaxTrims();
        const int width = 300 / std::max(1, count);
        const auto phase = mixerCurrentFlightMode;
        for (int i = 0; i < count; ++i) {
          const int x = 10 + i * width;
          const int y = pots ? bottomRail - 12 : bottomRail;
          const auto latch = getTrimLatchMode(phase, i);
          ui.line(x + 4, y, x + width - 4, y, v12::theme.outline());
          if (latch == TrimLatchMode::DualToggle) {
            const auto bits = latchedTrimToggleBits(i);
            if (bits & 1) ui.box(x + 4, y - 3, 3, 7, v12::theme.accent(), v12::theme.accent());
            if (bits & 2) ui.box(x + width - 6, y - 3, 3, 7, v12::theme.accent(), v12::theme.accent());
            continue;
          }
          const int value = latch != TrimLatchMode::None ? latchedTrimPosition(latch, i) * TRIM_MAX :
                            std::clamp<int>(getTrimValue(phase, i), -TRIM_MAX, TRIM_MAX);
          const int mark = x + width / 2 + value * (width - 10) / (2 * TRIM_MAX);
          ui.box(mark - 1, y - 3, 3, 7, v12::theme.accent(), v12::theme.accent());
        }
      }
      if (pots) {
        const int count = adcGetMaxInputs(ADC_INPUT_FLEX);
        const int offset = adcGetInputOffset(ADC_INPUT_FLEX);
        const int width = 300 / std::max(1, count);
        for (int i = 0; i < count; ++i) {
          const int x = 10 + i * width;
          const int value = std::clamp<int>(calibratedAnalogs[offset + i], -RESX, RESX);
          const int mark = x + width / 2 + value * (width - 10) / (2 * RESX);
          ui.line(x + 4, bottomRail, x + width - 4, bottomRail, v12::theme.outline());
          ui.box(mark - 1, bottomRail - 3, 3, 7, v12::theme.accent(), v12::theme.accent());
        }
      }
    }
    ui.footer(dashboardApps(slot, factory).empty() ? "L/R  VIEWS" : "ENTER  APPS / L/R  VIEWS",
              "HOLD ENTER  SETUP");
  } else if (screen == Screen::DashboardApps) {
    const int slot = dashboardView - firstCustomView;
    const auto apps = dashboardApps(slot, layoutFor(slot));
    auto ui = detailPainter(ctx);
    ui.title("WIDGET APPS", screenName(slot).c_str());
    for (int i = 0; i < visibleRows(screen) && scroll + i < int(apps.size()); ++i)
      ui.navigationRow(ui.plainListY(i), selection == scroll + i, v12::DesignIcon::Widget,
                       apps[scroll + i].second.c_str());
    ui.footer("EXIT  DASHBOARD", "ENTER  OPEN");
  } else if (screen == Screen::DashboardList) {
    const int count = dashboardListCount();
    auto ui = detailPainter(ctx);
    ui.title("CUSTOM SCREENS", nullptr);
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int index = scroll + i;
      if (index >= count) break;
      const int slot = index - 1;
      const auto* factory = layoutFor(slot);
      const int y = ui.plainListY(i);
      const auto icon = slot == topbarSlot ? v12::DesignIcon::Widget :
                        factory ? v12::DesignIcon::Screen : v12::DesignIcon::Plus;
      ui.previewRow(y, selection == index, icon, screenName(slot).c_str(),
                    slot == topbarSlot ? "" : factory ? factory->getName() : "ADD");
      if (slot == topbarSlot || factory)
        dashboardDiagram(ui, 171, y + 1, 24, 17,
                         diagramRegions(factory, slot, ui.layout() == v12::Design::Fusion));
    }
    ui.footer("EXIT  BACK", "ENTER  EDIT");
  } else if (screen == Screen::DashboardSetup) {
    const int count = setupCount(dashboardSlot);
    auto ui = detailPainter(ctx);
    ui.title(screenName(dashboardSlot).c_str(), nullptr);
    const auto* factory = layoutFor(dashboardSlot);
    const int optionCount = layoutOptionCount(factory);
    const int firstZone = dashboardSlot == topbarSlot ? 0 : optionCount + 1;
    dashboardInspector(ui, factory, dashboardSlot, selection - firstZone);
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int row = scroll + i;
      if (row >= count) break;
      const int y = ui.plainListY(i);
      if (dashboardSlot != topbarSlot && row == 0) {
        ui.navigationRow(y, selection == row, v12::DesignIcon::Grid, "Layout",
                         factory ? factory->getName() : "ADD", true, 184);
      } else if (dashboardSlot != topbarSlot && row <= optionCount) {
        const auto& value = g_model.getScreenLayoutData(dashboardSlot)->options[row - 1];
        const auto& option = factory->getLayoutOptions()[row - 1];
        const bool enabled = value.type == LOV_Bool ? value.value.boolValue : option.deflt.boolValue;
        ui.splitRow(y, selection == row, STR_VAL(option.name), enabled ? "On" : "Off",
                    false, false, 10);
        ui.statusDot(178, y + 6, enabled);
      } else if (dashboardSlot != topbarSlot && row == count - 1) {
        ui.splitRow(y, selection == row, "Remove screen", "");
      } else {
        const int zone = row - firstZone;
        const auto label = "Zone " + std::to_string(zone + 1);
        const auto* name = zoneName(dashboardSlot, zone);
        ui.navigationRow(y, selection == row, v12::DesignIcon::Widget, label.c_str(),
                         *name ? name : "None", true, 184);
      }
    }
    ui.footer("EXIT  BACK", "ENTER  EDIT");
  } else if (screen == Screen::DashboardZone) {
    const auto zone = "WIDGET / ZONE " + std::to_string(dashboardZone + 1);
    const auto* name = zoneName(dashboardSlot, dashboardZone);
    const auto* options = widgetOptions(dashboardSlot, dashboardZone);
    const int first = dashboardSlot == topbarSlot ? 2 : 1;
    const int count = first + widgetOptionCount(options);
    auto ui = detailPainter(ctx);
    ui.title(zone.c_str(), screenName(dashboardSlot).c_str());
    const auto* layout = layoutFor(dashboardSlot);
    if (count == 1) {
      dashboardInspector(ui, layout, dashboardSlot, dashboardZone);
      ui.navigationRow(v12::ListMetrics::top, true, v12::DesignIcon::Widget,
                       "Widget", *name ? name : "None", true, 184);
      ui.footer("EXIT  BACK", "ENTER  EDIT");
      return true;
    }
    dashboardDiagram(ui, 283, 34, 24, 17,
                     diagramRegions(layout, dashboardSlot, ui.layout() == v12::Design::Fusion),
                     dashboardZone, dashboardSlot);
    auto* data = g_model.getWidgetData(dashboardSlot, dashboardZone);
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int row = scroll + i;
      if (row >= count) break;
      const int y = v12::ListMetrics::y(i);
      if (row == 0) {
        ui.navigationRow(y, selection == row, v12::DesignIcon::Widget, "Widget", *name ? name : "None");
        continue;
      }
      if (row < first) {
        const auto width = std::to_string(topbarWidths()[dashboardZone]);
        ui.valueRow(y, selection == row, "Width", width.c_str(), false, true);
        continue;
      }
      const auto& option = options[row - first];
      if (option.type == WidgetOption::Color) {
        ui.colorRow(y, selection == row, optionLabel(option), optionColor(*data, option, row - first));
        continue;
      }
      const bool edited = dashboardEditing && selection == row;
      const auto value = edited ? std::to_string(dashboardNumber) : optionText(*data, option, row - first);
      ui.valueRow(y, selection == row, optionLabel(option), value.c_str(), edited);
    }
    ui.footer("EXIT  BACK", dashboardEditing ? "ENTER  SAVE" : "ENTER  EDIT");
  } else {
    return false;
  }
  return true;
}
