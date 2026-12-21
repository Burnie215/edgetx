/* HelloRadio V12 shortcuts and favorites. GPLv2 or later. */
#include "native_ui.h"

#include <algorithm>
#include <array>
#include <initializer_list>

#include "edgetx.h"
#include "radio_tools.h"
#include "storage/modelslist.h"
#include "view_text.h"

namespace {

using Icon = v12::DesignIcon;
constexpr struct {
  QMPage page;
  const char* name;
  Icon icon;
} destinations[] = {
    {QM_OPEN_QUICK_MENU, "System menu", Icon::Table},
    {QM_MANAGE_MODELS, "Model library", Icon::Model},
    {QM_MODEL_SETUP, "Model Basics", Icon::Settings},
    {QM_MODEL_INPUTS, "Inputs", Icon::Channels},
    {QM_MODEL_MIXES, "Mixes", Icon::Mixer},
    {QM_MODEL_OUTPUTS, "Outputs", Icon::Output},
    {QM_MODEL_FLIGHTMODES, "Flight modes", Icon::Flight},
    {QM_MODEL_GVARS, "Global variables", Icon::Variable},
    {QM_MODEL_CURVES, "Curves", Icon::Curve},
    {QM_MODEL_LS, "Logical switches", Icon::Logic},
    {QM_MODEL_SF, "Special functions", Icon::Script},
#if defined(LUA_MODEL_SCRIPTS)
    {QM_MODEL_SCRIPTS, "Mixer scripts", Icon::Script},
#endif
    {QM_MODEL_TELEMETRY, "Telemetry sensors", Icon::Scope},
    {QM_MODEL_NOTES, "Model notes", Icon::Note},
    {QM_RADIO_SETUP, "General", Icon::Settings},
    {QM_RADIO_HARDWARE, "Radio hardware", Icon::Radio},
    {QM_RADIO_GF, "Global functions", Icon::Script},
    {QM_RADIO_TRAINER, "Radio trainer", Icon::Trainer},
    {QM_RADIO_VERSION, "Firmware", Icon::Info},
    {QM_UI_THEMES, "Appearance", Icon::Appearance},
    {QM_UI_SETUP, "Custom screens", Icon::Widget},
    {QM_TOOLS_APPS, "Lua tools", Icon::Script},
    {QM_TOOLS_STORAGE, "SD card", Icon::Storage},
    {QM_TOOLS_RESET, "Reset", Icon::Reset},
    {QM_TOOLS_CHAN_MON, "Channel monitor", Icon::Output},
    {QM_TOOLS_LS_MON, "Logical switch monitor", Icon::Logic},
    {QM_TOOLS_STATS, "Statistics", Icon::Clock},
    {QM_TOOLS_DEBUG, "Diagnostics", Icon::Scope},
};

const auto* findDestination(int page)
{
  const auto* entry = std::find_if(std::begin(destinations), std::end(destinations),
                                   [page](const auto& item) { return item.page == page; });
  return entry == std::end(destinations) ? nullptr : entry;
}

Icon destinationIcon(int page)
{
  if (page == QM_APP) return Icon::Script;
  if (page == QM_NONE || page == QM_UI_ADD_PG) return Icon::Plus;
  if (page >= QM_UI_SCREEN1 && page <= QM_UI_SCREEN10) return Icon::Screen;
  const auto* entry = findDestination(page);
  return entry ? entry->icon : Icon::Warning;
}

constexpr std::array<QMPage, MAX_KEY_SHORTCUTS> defaults = {
    QM_MANAGE_MODELS, QM_OPEN_QUICK_MENU, QM_NONE,
    QM_MODEL_SETUP, QM_TOOLS_APPS, QM_TOOLS_CHAN_MON,
};
constexpr const char* keyLabels[] = {
    "MDL / press", "SYS / press", "TELE / press",
    "MDL / hold", "SYS / hold", "TELE / hold",
};

constexpr int systemRows = 7;

constexpr QMPage modelPages[] = {
    QM_MANAGE_MODELS, QM_MODEL_SETUP, QM_MODEL_FLIGHTMODES, QM_MODEL_INPUTS,
    QM_MODEL_MIXES, QM_MODEL_OUTPUTS, QM_MODEL_CURVES, QM_MODEL_GVARS, QM_MODEL_LS,
    QM_MODEL_SF,
#if defined(LUA_MODEL_SCRIPTS)
    QM_MODEL_SCRIPTS,
#endif
    QM_MODEL_TELEMETRY, QM_MODEL_NOTES,
};

bool isSectionDestination(int page)
{
  return page != QM_OPEN_QUICK_MENU && page != QM_APP &&
         page != QM_MODEL_NOTES && page != QM_UI_ADD_PG;
}

std::string destinationLabel(int page, const std::string& tool, bool favorite)
{
  if (page == QM_NONE) return favorite ? "Empty" : "V12 default";
  if (page == QM_APP) return tool.empty() ? "Lua tool unavailable" : tool;
  if (page >= QM_UI_SCREEN1 && page <= QM_UI_SCREEN10)
    return "Model screen " + std::to_string(page - QM_UI_SCREEN1 + 1);
  if (page == QM_UI_ADD_PG) return "Add model screen";
  if (const auto* entry = findDestination(page)) return entry->name;
  return "Unavailable";
}

bool destinationAvailable(int page)
{
  switch (page) {
    case QM_MODEL_FLIGHTMODES: return modelFMEnabled();
    case QM_MODEL_GVARS: return modelGVEnabled();
    case QM_MODEL_CURVES: return modelCurvesEnabled();
    case QM_MODEL_LS: return modelLSEnabled();
    case QM_MODEL_SF: return modelSFEnabled();
    case QM_MODEL_SCRIPTS: return modelCustomScriptsEnabled();
    case QM_MODEL_TELEMETRY: return modelTelemetryEnabled();
    case QM_MODEL_NOTES: return modelHasNotes();
    case QM_RADIO_GF: return radioGFEnabled();
    case QM_RADIO_TRAINER: return radioTrainerEnabled();
    case QM_UI_THEMES: return radioThemesEnabled();
    default: return true;
  }
}

}  // namespace

std::vector<V12NativeUI::SystemEntry> V12NativeUI::buildSystemEntries(
    SystemTab tab, bool includeModelNotes) const
{
  std::vector<SystemEntry> entries;
  const auto addPage = [&](QMPage page) {
    if (destinationAvailable(page))
      entries.push_back({destinationLabel(page, "", false), destinationIcon(page), page});
  };
  const auto add = [&](std::initializer_list<QMPage> pages) {
    entries.reserve(entries.size() + pages.size());
    for (const auto page : pages) addPage(page);
  };
  const auto direct = [&](const char* label, Icon icon, Screen screen, int argument = 0) {
    entries.push_back({label, icon, QM_NONE, screen, {}, argument});
  };
  switch (tab) {
    case SystemTab::Favorites:
      entries.reserve(MAX_QM_FAVORITES + 1);
      for (int slot = 0; slot < MAX_QM_FAVORITES; ++slot) {
        const auto page = g_eeGeneral.qmFavorites[slot].shortcut;
        if (page == QM_NONE) continue;
        const auto tool = page == QM_APP ? g_eeGeneral.getFavoriteToolName(slot) : "";
        entries.push_back({destinationLabel(page, tool, true), destinationIcon(page),
                           page, Screen::Home, tool});
      }
      entries.push_back({"Edit favorites", Icon::Star, QM_NONE, Screen::Favorites});
      break;
    case SystemTab::Model:
      entries.reserve(std::size(modelPages) + 3);
      for (auto page : modelPages) {
        if (includeModelNotes || page != QM_MODEL_NOTES) addPage(page);
      }
      if (modelTelemetryEnabled()) direct("Telemetry settings", Icon::Settings, Screen::ModelSettings, 3);
#if defined(HELI)
      if (modelHeliEnabled()) direct("Helicopter", Icon::Flight, Screen::ModelSettings, 4);
#endif
#if defined(FUNCTION_SWITCHES)
      direct("Function switches", Icon::Logic, Screen::ControlsList, 1);
#endif
      break;
    case SystemTab::Radio:
      addPage(QM_RADIO_SETUP);
      direct("Audio", Icon::Sound, Screen::RadioSettings, int(v12::RadioPage::Audio));
      direct("Display", Icon::Screen, Screen::RadioSettings, int(v12::RadioPage::Display));
      direct("Warnings", Icon::Warning, Screen::RadioSettings, int(v12::RadioPage::Warnings));
      addPage(QM_RADIO_HARDWARE);
      add({QM_RADIO_GF, QM_RADIO_TRAINER});
      direct("Controls", Icon::Channels, Screen::ControlsList);
      direct("Key shortcuts", Icon::Key, Screen::KeyShortcuts);
      addPage(QM_RADIO_VERSION);
      break;
    case SystemTab::Screens:
      entries.push_back({"Cockpit", Icon::Flight, QM_NONE});
      add({QM_UI_SETUP, QM_UI_THEMES});
      for (int view = QM_UI_SCREEN1; view <= QM_UI_SCREEN10; ++view) {
        const int slot = view - QM_UI_SCREEN1;
        if (g_model.hasScreenData(slot) && *g_model.getScreenLayoutId(slot))
          entries.push_back({destinationLabel(view, "", false), destinationIcon(view), view});
      }
      break;
    case SystemTab::Tools:
      add({QM_TOOLS_APPS, QM_TOOLS_STORAGE, QM_TOOLS_CHAN_MON, QM_TOOLS_LS_MON,
           QM_TOOLS_STATS, QM_TOOLS_DEBUG});
      entries.push_back({"Device tools", Icon::Tools, QM_NONE, Screen::DeviceTools});
      entries.push_back({"Calibration", Icon::Target, QM_NONE, Screen::Calibration});
      add({QM_TOOLS_RESET});
      break;
    case SystemTab::Count: break;
  }
  return entries;
}

void V12NativeUI::openSystemMenu()
{
  screen = Screen::Menu;
  systemReturnScreen = Screen::Home;
  systemMenuEntries = buildSystemEntries(systemTab);
  moveSystemMenu(0, false);
}

void V12NativeUI::openRadioFromDashboard()
{
  systemTab = SystemTab::Radio;
  openSystemMenu();
  const auto last = std::find_if(systemMenuEntries.begin(), systemMenuEntries.end(),
                                [this](const auto& entry) { return entry.label == lastRadioMenu; });
  if (last == systemMenuEntries.end()) return;
  moveSystemMenu(int(last - systemMenuEntries.begin()) - selection, false);
  activateSystemMenu();
}

void V12NativeUI::moveSystemMenu(int direction, bool byPage)
{
  if (byPage) {
    const auto count = static_cast<int>(SystemTab::Count);
    systemTab = static_cast<SystemTab>((static_cast<int>(systemTab) + direction + count) % count);
    systemMenuEntries = buildSystemEntries(systemTab);
    direction = 0;
  }
  auto& position = systemPositions[static_cast<int>(systemTab)];
  const int count = systemMenuEntries.size();
  const int visible = design.active() == v12::Design::Fusion ? v12::ListMetrics::plainVisible : systemRows;
  position.scroll = std::min(position.scroll, std::max(0, count - visible));
  v12::ListCursor cursor(position.selection, position.scroll, count, visible);
  cursor.move(direction);
  selection = position.selection;
  scroll = position.scroll;
  actionMessage.clear();
}

void V12NativeUI::activateSystemMenu()
{
  if (selection >= static_cast<int>(systemMenuEntries.size())) return;
  const auto& entry = systemMenuEntries[selection];
  if (entry.destination != QM_NONE) {
    if (!openDestination(entry.destination, entry.tool)) {
      actionMessage = "DESTINATION UNAVAILABLE";
      return;
    }
  } else {
    if (screen == Screen::RfModule) v12::rfStop(rfModule);
    if (screen == Screen::TelemetrySensors) allowNewSensors = false;
    actionMessage.clear();
    switch (entry.screen) {
      case Screen::Calibration:
        openCalibration(false);
        break;
      case Screen::ControlsList:
        openControls(entry.argument != 0);
        break;
      case Screen::RadioSettings:
        openRadioPage(static_cast<v12::RadioPage>(entry.argument));
        break;
      case Screen::ModelSettings:
        modelSectionIndex = entry.argument;
        modelEditing = false;
        screen = entry.screen;
        selection = scroll = 0;
        break;
      default:
        screen = entry.screen;
        selection = scroll = 0;
        break;
    }
  }
  if (screen != Screen::Menu) {
    if (systemTab == SystemTab::Radio) lastRadioMenu = entry.label;
    restoreModelPosition();
    systemReturnScreen = screen;
  }
}

int V12NativeUI::modelSectionPage() const
{
  switch (screen) {
    case Screen::ModelsTable: case Screen::ModelsGrid: return QM_MANAGE_MODELS;
    case Screen::ModelBasics: return QM_MODEL_SETUP;
    case Screen::FlightModes: return QM_MODEL_FLIGHTMODES;
    case Screen::Inputs: return QM_MODEL_INPUTS;
    case Screen::Mixes: return QM_MODEL_MIXES;
    case Screen::Outputs: return QM_MODEL_OUTPUTS;
    case Screen::Curves: return QM_MODEL_CURVES;
    case Screen::GVars: return QM_MODEL_GVARS;
    case Screen::LogicalSwitches: return QM_MODEL_LS;
    case Screen::SpecialFunctions: return globalFunctions ? QM_NONE : QM_MODEL_SF;
    case Screen::MixerScriptList: return QM_MODEL_SCRIPTS;
    case Screen::TelemetrySensors: return QM_MODEL_TELEMETRY;
    default: return QM_NONE;
  }
}

void V12NativeUI::rememberModelPosition()
{
  if (design.active() != v12::Design::Fusion || modelSectionPage() == QM_NONE) return;
  if (positionModel != g_eeGeneral.currModelFilename) {
    positionModel = g_eeGeneral.currModelFilename;
    modelPositions.clear();
  }
  const auto saved = std::find_if(modelPositions.begin(), modelPositions.end(),
                                 [this](const auto& entry) { return entry.first == screen; });
  if (saved == modelPositions.end()) modelPositions.emplace_back(screen, TabPosition{selection, scroll});
  else saved->second = {selection, scroll};
}

void V12NativeUI::restoreModelPosition()
{
  if (design.active() != v12::Design::Fusion || positionModel != g_eeGeneral.currModelFilename) return;
  const auto saved = std::find_if(modelPositions.begin(), modelPositions.end(),
                                 [this](const auto& entry) { return entry.first == screen; });
  if (saved == modelPositions.end()) return;
  const bool library = screen == Screen::ModelsTable || screen == Screen::ModelsGrid;
  const int count = library ? libraryModels().size() + 1 : listItemCount();
  if (count < 0) return;
  selection = saved->second.selection;
  if (screen == Screen::ModelsGrid) {
    scroll = saved->second.scroll;
    return;
  }
  scroll = std::min(saved->second.scroll, std::max(0, count - visibleRows(screen)));
  v12::ListCursor(selection, scroll, count, visibleRows(screen)).move(0);
}

bool V12NativeUI::atSystemDestination() const
{
  switch (screen) {
    // These screens have their own horizontal controls.
    case Screen::Home: case Screen::Dashboard:
    case Screen::ChannelMonitor: case Screen::LogicalMonitor: case Screen::ControlMonitor:
    case Screen::Diagnostics:
    case Screen::Calibration:
      return false;
    case Screen::RadioSettings:
      return systemTab == SystemTab::Radio && screen == systemReturnScreen;
    case Screen::SdBrowser:
      if (sdPath != "/") return false;
      break;
    default:
      break;
  }
  return screen == systemReturnScreen;
}

bool V12NativeUI::moveSystemDestination(int direction)
{
  const int modelPage = modelSectionPage();
  if (modelPage == QM_NONE && !atSystemDestination()) return false;
  const auto tab = modelPage != QM_NONE ? SystemTab::Model : systemTab;
  auto entries = buildSystemEntries(tab);
  const auto& position = systemPositions[static_cast<int>(tab)];
  int from = position.selection;
  if (modelPage != QM_NONE) {
    const auto item = std::find_if(entries.begin(), entries.end(),
        [modelPage](const auto& entry) { return entry.destination == modelPage; });
    if (item == entries.end()) return false;
    from = item - entries.begin();
  } else {
    if (from >= static_cast<int>(systemMenuEntries.size())) return false;
    const auto& current = systemMenuEntries[from];
    const auto item = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
      return entry.destination == current.destination && entry.screen == current.screen &&
             entry.tool == current.tool && entry.label == current.label;
    });
    if (item == entries.end()) return false;
    from = item - entries.begin();
  }
  const int count = entries.size();
  for (int step = 1; step < count; ++step) {
    const int target = (from + direction * step + count) % count;
    if (!isSectionDestination(entries[target].destination)) continue;
    rememberModelPosition();
    listReturns.clear();
    systemTab = tab;
    systemMenuEntries = std::move(entries);
    auto& next = systemPositions[static_cast<int>(tab)];
    const int visible = design.active() == v12::Design::Fusion ? v12::ListMetrics::plainVisible : systemRows;
    v12::ListCursor cursor(next.selection, next.scroll, systemMenuEntries.size(), visible);
    cursor.select(target);
    selection = next.selection;
    scroll = next.scroll;
    activateSystemMenu();
    return true;
  }
  return false;
}

v12::SectionTabs V12NativeUI::sectionTabs() const
{
  const auto basicsPage = activeModelBasicsPage();
  std::array<Icon, MAX_QM_FAVORITES + std::size(modelPages)> icons;
  int count = 0, current = -1;
  if (basicsPage != ModelBasicsRow::Count) {
    for (int i = int(ModelBasicsRow::Image); i < int(ModelBasicsRow::Count); ++i) {
      if (i == int(basicsPage)) current = count;
      icons[count++] = modelBasicsEntries[i].icon;
    }
  } else {
    const int modelPage = modelSectionPage();
    if (modelPage == QM_NONE && !atSystemDestination()) return {};
    const auto modelEntries = modelPage != QM_NONE ? buildSystemEntries(SystemTab::Model, false) :
                                                      std::vector<SystemEntry>{};
    const auto& entries = modelPage != QM_NONE ? modelEntries : systemMenuEntries;
    const auto& position = systemPositions[static_cast<int>(systemTab)];
    for (int i = 0; i < int(entries.size()); ++i) {
      const auto& entry = entries[i];
      if (!isSectionDestination(entry.destination)) continue;
      if (modelPage != QM_NONE ? entry.destination == modelPage : i == position.selection)
        current = count;
      icons[count++] = entry.icon;
    }
  }
  if (current < 0 || count < 2) return {};
  v12::SectionTabs result;
  const bool fusion = design.active() == v12::Design::Fusion;
  result.count = std::min(count, fusion ? int(result.icons.size()) : 4);
  const int first = std::clamp(current - (fusion ? result.count - 1 : 1), 0, count - result.count);
  result.active = current - first;
  std::copy_n(icons.begin() + first, result.count, result.icons.begin());
  return result;
}

void V12NativeUI::drawSystemMenu(lv_draw_ctx_t* ctx)
{
  static constexpr const char* tabs[] = {"FAVORITES", "MODEL", "RADIO", "SCREENS", "TOOLS"};
  static_assert(std::size(tabs) == static_cast<int>(SystemTab::Count));
  auto ui = detailPainter(ctx);
  const auto* model = modelCellManager.getCurrentModel();
  ui.title("SYSTEM", model ? model->modelName : nullptr);
  for (int tab = 0; tab < static_cast<int>(std::size(tabs)); ++tab)
    ui.menuTab(12 + tab * 60, 31, 56, systemIcons[tab], tabs[tab],
               tab == static_cast<int>(systemTab));

  const int count = systemMenuEntries.size();
  constexpr int firstRow = 70;
  constexpr int rowStep = 21;
  for (int row = 0; row < systemRows && scroll + row < count; ++row) {
    const int index = scroll + row;
    const auto& entry = systemMenuEntries[index];
    ui.navigationRow(firstRow + row * rowStep, selection == index, entry.icon, entry.label.c_str());
  }
  ui.listScroll(firstRow, systemRows * rowStep - 2, count, scroll, systemRows);
  ui.footer(actionMessage.empty() ? "L/R  TAB    WHEEL  SELECT" : actionMessage.c_str(),
            "ENTER  OPEN");
}

void V12NativeUI::openRadioPage(v12::RadioPage page)
{
  radioPage = page;
  buildRadioRows();
  const auto& position = radioPositions[static_cast<int>(page)];
  selection = position.selection;
  scroll = position.scroll;
  radioEditing = false;
  screen = Screen::RadioSettings;
  v12::ListCursor(selection, scroll, radioRows.size(), visibleRows(screen)).move(0);
  if (scroll == 1 && radioPage == v12::RadioPage::Hardware)
    scroll = selection < visibleRows(screen) ? 0 : 2;
  const auto entries = buildSystemEntries(SystemTab::Radio);
  const auto entry = std::find_if(entries.begin(), entries.end(), [page](const auto& item) {
    if (item.destination == QM_RADIO_SETUP) return page == v12::RadioPage::General;
    if (item.destination == QM_RADIO_HARDWARE) return page == v12::RadioPage::Hardware;
    return item.screen == Screen::RadioSettings && item.argument == int(page);
  });
  if (entry != entries.end()) lastRadioMenu = entry->label;
}

void V12NativeUI::buildRadioRows()
{
  radioRows.clear();
  const auto& section = v12::radioSection(radioPage);
  for (int i = 0; i < section.count; ++i) {
    const auto& group = section.groups[i];
    if (group.heading) radioRows.push_back({&group, nullptr});
    if (group.fold != v12::RadioFold::None && !openRadioGroups[int(group.fold)]) continue;
    for (int field = 0; field < group.count; ++field)
      radioRows.push_back({&group, &group.fields[field]});
  }
}

void V12NativeUI::moveRadioCursor(int direction)
{
  const int count = radioRows.size();
  const int pageSize = visibleRows(screen);
  int next = selection;
  for (int attempt = 0; attempt < count; ++attempt) {
    next = v12::wrapListIndex(next + direction, count);
    if (!radioRows[next].selectable()) continue;
    v12::ListCursor(selection, scroll, count, pageSize).select(next);
    if (scroll == 1 && radioPage == v12::RadioPage::Hardware) {
      // Keep both focus targets of the battery range on the same page.
      scroll = selection < pageSize ? 0 : 2;
    }
    radioPositions[int(radioPage)] = {selection, scroll};
    return;
  }
}

void V12NativeUI::activateRadioRow()
{
  const auto& row = radioRows[selection];
  if (!row.field) {
    if (!row.selectable()) return;
    auto& open = openRadioGroups[int(row.group->fold)];
    open = !open;
    buildRadioRows();
    if (open && selection == scroll + visibleRows(screen) - 1) {
      ++scroll;
      if (scroll == 1 && radioPage == v12::RadioPage::Hardware) scroll = 2;
    }
    radioPositions[int(radioPage)] = {selection, scroll};
    return;
  }
  if (radioPage == v12::RadioPage::General && selection == v12::radioClockRow) {
    openRadioClock();
    return;
  }
  const auto& field = *row.field;
  if (radioEditing) {
    field.write(radioDraftValue);
    radioEditing = false;
    storageCheck(true);
  } else if (field.minimum == 0 && field.maximum == 1 && !field.available) {
    field.write(!field.read());
    storageCheck(true);
  } else if (!openFieldChoice(field)) {
    radioDraftValue = std::clamp(field.read(), field.minimum, field.maximum);
    radioEditing = true;
  }
}

void V12NativeUI::closeRadioPage()
{
  const bool settings = screen == Screen::RadioSettings;
  if (systemReturnScreen == Screen::Home) systemTab = SystemTab::Radio;
  openSystemMenu();
  if (!settings || systemTab != SystemTab::Radio) return;
  const auto current = std::find_if(systemMenuEntries.begin(), systemMenuEntries.end(),
      [this](const SystemEntry& entry) {
        if (entry.destination == QM_RADIO_SETUP) return radioPage == v12::RadioPage::General;
        if (entry.destination == QM_RADIO_HARDWARE) return radioPage == v12::RadioPage::Hardware;
        return entry.screen == Screen::RadioSettings &&
               entry.argument == int(radioPage);
      });
  if (current != systemMenuEntries.end())
    moveSystemMenu(int(current - systemMenuEntries.begin()) - selection, false);
}

V12NativeUI::ModelBasicsRow V12NativeUI::activeModelBasicsPage() const
{
  if (screen == Screen::Labels && labelsReturn != Screen::ModelBasics)
    return ModelBasicsRow::Count;
  const int argument = screen == Screen::ModelSettings ? modelSectionIndex :
                       screen == Screen::RfModule ? rfModule : 0;
  for (int i = int(ModelBasicsRow::Image); i < int(ModelBasicsRow::Count); ++i) {
    const auto& entry = modelBasicsEntries[i];
    if (entry.screen == screen && entry.argument == argument)
      return static_cast<ModelBasicsRow>(i);
  }
  return ModelBasicsRow::Count;
}

void V12NativeUI::openModelBasicsPage(ModelBasicsRow row)
{
  const auto& entry = modelBasicsEntries[int(row)];
  if (screen == Screen::RfModule) v12::rfStop(rfModule);
  if (entry.screen == Screen::TrainerModel) {
    openTrainer(true);
    return;
  }
  screen = entry.screen;
  selection = scroll = 0;
  actionMessage.clear();
  switch (screen) {
    case Screen::ModelNameEntry: {
      const auto* model = modelCellManager.getCurrentModel();
      editBuffer = model ? model->modelName : "";
      break;
    }
    case Screen::BitmapPicker: {
      scanBitmapFiles();
      const auto* model = modelCellManager.getCurrentModel();
      const auto image = model ? std::find(bitmapFiles.begin(), bitmapFiles.end(), model->modelBitmap) :
                                 bitmapFiles.end();
      selection = image == bitmapFiles.end() ? 0 : image - bitmapFiles.begin() + 1;
      scroll = std::max(0, selection - visibleRows(screen) + 1);
      break;
    }
    case Screen::Labels:
      labelsReturn = Screen::ModelBasics;
      labelModel = modelCellManager.getCurrentModel();
      break;
    case Screen::ModelSettings:
      modelSectionIndex = entry.argument;
      modelEditing = false;
      break;
    case Screen::SwitchWarnings:
      preflightSwitches = v12::warningSwitches();
      break;
    case Screen::PotWarnings:
      preflightPots = v12::warningPots();
      break;
    case Screen::RfModule:
      rfModule = entry.argument;
      rfEditing = false;
      break;
#if defined(USBJ_EX)
    case Screen::UsbJoystick:
      openUsbJoystick();
      break;
#endif
    default:
      break;
  }
}

bool V12NativeUI::moveModelBasicsPage(int direction)
{
  const auto current = activeModelBasicsPage();
  if (current == ModelBasicsRow::Count) return false;
  constexpr int first = int(ModelBasicsRow::Image);
  constexpr int count = int(ModelBasicsRow::Count) - first;
  const int next = first + (int(current) - first + direction + count) % count;
  listReturns.clear();
  openModelBasicsPage(static_cast<ModelBasicsRow>(next));
  return true;
}

void V12NativeUI::closeModelBasicsPage()
{
  selection = int(activeModelBasicsPage());
  screen = Screen::ModelBasics;
  scroll = std::max(0, selection - visibleRows(screen) + 1);
  actionMessage.clear();
}

void V12NativeUI::closeModelPage()
{
  const int page = modelSectionPage();
  const bool fromSection = systemReturnScreen == screen;
  if (!fromSection) systemTab = SystemTab::Model;
  openSystemMenu();
  if (fromSection || page == QM_NONE) return;
  const auto current = std::find_if(systemMenuEntries.begin(), systemMenuEntries.end(),
                                    [page](const SystemEntry& entry) { return entry.destination == page; });
  if (current != systemMenuEntries.end())
    moveSystemMenu(int(current - systemMenuEntries.begin()) - selection, false);
}

bool V12NativeUI::openDestination(int page, const std::string& tool)
{
  if (page == QM_NONE || !destinationAvailable(page)) return false;

  if (screen == Screen::Spectrum || screen == Screen::GhostMenu) backDeviceTools(true);
  if (screen == Screen::RfModule || screen == Screen::RfPicker ||
      screen == Screen::RfFailsafe || screen == Screen::RfFailsafeValue || screen == Screen::Afhds) {
    v12::rfStop(rfModule);
    rfEditing = false;
  }
  if (screen == Screen::TelemetrySensors) allowNewSensors = false;

  if (page >= QM_UI_SCREEN1 && page <= QM_UI_SCREEN10) {
    const int view = page - QM_UI_SCREEN1;
    if (!g_model.hasScreenData(view) || !*g_model.getScreenLayoutId(view)) return false;
    screen = Screen::Home;
    requestMainView(view);
    pollMainViewRequest();
    return true;
  }

  switch (page) {
    case QM_OPEN_QUICK_MENU:
      openSystemMenu();
      return true;
    case QM_MANAGE_MODELS: openModels(); return true;
    case QM_MODEL_SETUP: screen = Screen::ModelBasics; break;
    case QM_MODEL_FLIGHTMODES: screen = Screen::FlightModes; break;
    case QM_MODEL_INPUTS: screen = Screen::Inputs; break;
    case QM_MODEL_MIXES: screen = Screen::Mixes; break;
    case QM_MODEL_OUTPUTS: screen = Screen::Outputs; break;
    case QM_MODEL_CURVES: screen = Screen::Curves; break;
    case QM_MODEL_GVARS: screen = Screen::GVars; break;
    case QM_MODEL_LS: screen = Screen::LogicalSwitches; break;
    case QM_MODEL_SF:
      globalFunctions = false;
      screen = Screen::SpecialFunctions;
      break;
#if defined(LUA_MODEL_SCRIPTS)
    case QM_MODEL_SCRIPTS: openMixerScripts(); return true;
#endif
    case QM_MODEL_TELEMETRY:
      scanTelemetrySensors();
      telemetryFromLive = false;
      screen = Screen::TelemetrySensors;
      break;
    case QM_MODEL_NOTES:
      readModelNotes(true);
      return true;
    case QM_RADIO_SETUP:
      openRadioPage(v12::RadioPage::General);
      return true;
    case QM_RADIO_GF:
      lastRadioMenu = destinationLabel(page, "", false);
      globalFunctions = true;
      screen = Screen::SpecialFunctions;
      break;
    case QM_RADIO_TRAINER:
      lastRadioMenu = destinationLabel(page, "", false);
      openTrainer(false);
      return true;
    case QM_RADIO_HARDWARE:
      openRadioPage(v12::RadioPage::Hardware);
      return true;
    case QM_RADIO_VERSION:
      lastRadioMenu = destinationLabel(page, "", false);
      screen = Screen::Version;
      break;
    case QM_UI_THEMES: screen = Screen::Palette; editingColor = false; break;
    case QM_UI_SETUP:
    case QM_UI_ADD_PG:
      screen = Screen::Home;
      openDashboardSetup(true);
      return true;
    case QM_TOOLS_APPS: openLuaTools(true); return true;
    case QM_TOOLS_STORAGE:
      screen = Screen::Tools;
      selection = 1;
      activate();
      return true;
    case QM_TOOLS_RESET: screen = Screen::Reset; break;
    case QM_TOOLS_CHAN_MON: screen = Screen::ChannelMonitor; break;
    case QM_TOOLS_LS_MON: screen = Screen::LogicalMonitor; break;
    case QM_TOOLS_STATS: screen = Screen::Statistics; break;
    case QM_TOOLS_DEBUG: openDiagnostics(); return true;
#if defined(LUA)
    case QM_APP:
      loadLuaTools();
      if (getLuaToolId(tool) < 0) return false;
      runLuaTool(tool);
      return true;
#endif
    default: return false;
  }
  selection = scroll = 0;
  actionMessage.clear();
  return true;
}

bool V12NativeUI::runShortcut(event_t event)
{
  const auto slot = g_eeGeneral.getKeyShortcutNum(event);
  if (slot < 0) return false;
  auto page = g_eeGeneral.getKeyShortcut(event);
  if (page == QM_NONE) page = defaults[slot];
  const bool opened = openDestination(page, page == QM_APP ? g_eeGeneral.getKeyToolName(event) : "");
  if (opened) restoreModelPosition();
  return opened;
}

void V12NativeUI::openNavigationPicker()
{
  navigationFavorite = screen == Screen::Favorites;
  navigationSlot = selection;
  navigationScroll = scroll;
  const auto event = g_eeGeneral.getKeyShortcutEvent(navigationSlot);
  const int page = navigationFavorite ? g_eeGeneral.qmFavorites[navigationSlot].shortcut :
                                        g_eeGeneral.getKeyShortcut(event);
  const auto tool = navigationFavorite ? g_eeGeneral.getFavoriteToolName(navigationSlot) :
                                         g_eeGeneral.getKeyToolName(event);
  navigationChoices = {{QM_NONE, destinationLabel(QM_NONE, "", navigationFavorite)}};
  for (const auto& destination : destinations)
    navigationChoices.emplace_back(destination.page, destination.name);
  for (int view = QM_UI_SCREEN1; view <= QM_UI_SCREEN10; ++view)
    navigationChoices.emplace_back(view, destinationLabel(view, "", navigationFavorite));
  if (navigationFavorite) navigationChoices.emplace_back(QM_UI_ADD_PG, "Add model screen");
#if defined(LUA)
  loadLuaTools();
  for (int i = 0; const auto* entry = getLuaTool(i); ++i)
    navigationChoices.emplace_back(QM_APP, entry->label);
#endif
  const auto pick = std::find_if(navigationChoices.begin(), navigationChoices.end(),
      [&](const auto& item) { return item.first == page && (page != QM_APP || item.second == tool); });
  screen = Screen::NavigationPicker;
  selection = pick == navigationChoices.end() ? 0 : pick - navigationChoices.begin();
  scroll = std::max(0, selection - visibleRows(screen) + 1);
}

bool V12NativeUI::moveNavigation(int direction)
{
  int count;
  if (screen == Screen::Favorites) count = MAX_QM_FAVORITES;
  else if (screen == Screen::KeyShortcuts) count = MAX_KEY_SHORTCUTS + 1;
  else if (screen == Screen::NavigationPicker) count = navigationChoices.size();
  else return false;
  v12::ListCursor cursor(selection, scroll, count, visibleRows(screen));
  cursor.move(direction);
  return true;
}

bool V12NativeUI::activateNavigation()
{
  if (screen == Screen::Favorites) {
    const auto page = g_eeGeneral.qmFavorites[selection].shortcut;
    if (page == QM_NONE) openNavigationPicker();
    else if (!openDestination(page, page == QM_APP ? g_eeGeneral.getFavoriteToolName(selection) : ""))
      actionMessage = "DESTINATION UNAVAILABLE";
  } else if (screen == Screen::KeyShortcuts) {
    if (selection < MAX_KEY_SHORTCUTS) openNavigationPicker();
    else {
      for (int slot = 0; slot < MAX_KEY_SHORTCUTS; ++slot) {
        const auto event = g_eeGeneral.getKeyShortcutEvent(slot);
        g_eeGeneral.setKeyShortcut(event, QM_NONE);
        g_eeGeneral.setKeyToolName(event, "");
      }
      storageDirty(EE_GENERAL);
      storageCheck(true);
      actionMessage = "DEFAULTS RESTORED";
    }
  } else if (screen == Screen::NavigationPicker) {
    const auto& choice = navigationChoices[selection];
    const auto tool = choice.first == QM_APP ? choice.second : "";
    if (navigationFavorite) {
      g_eeGeneral.qmFavorites[navigationSlot].shortcut = choice.first;
      g_eeGeneral.setFavoriteToolName(navigationSlot, tool);
    } else {
      const auto event = g_eeGeneral.getKeyShortcutEvent(navigationSlot);
      g_eeGeneral.setKeyShortcut(event, QMPage(choice.first));
      g_eeGeneral.setKeyToolName(event, tool);
    }
    storageDirty(EE_GENERAL);
    storageCheck(true);
    backNavigation();
  } else {
    return false;
  }
  return true;
}

bool V12NativeUI::backNavigation()
{
  if (screen == Screen::NavigationPicker) {
    screen = navigationFavorite ? Screen::Favorites : Screen::KeyShortcuts;
    selection = navigationSlot;
    scroll = navigationScroll;
  } else if (screen == Screen::Favorites || screen == Screen::KeyShortcuts) {
    selection = screen == Screen::Favorites ? 5 : 6;
    screen = Screen::CockpitActions;
    scroll = 0;
  } else {
    return false;
  }
  actionMessage.clear();
  return true;
}

bool V12NativeUI::drawNavigation(lv_draw_ctx_t* ctx)
{
  if (screen != Screen::Favorites && screen != Screen::KeyShortcuts &&
      screen != Screen::NavigationPicker) return false;
  const bool favorite = screen == Screen::Favorites;
  const bool picker = screen == Screen::NavigationPicker;
  const int count = picker ? int(navigationChoices.size()) :
                    favorite ? MAX_QM_FAVORITES : MAX_KEY_SHORTCUTS + 1;
  auto ui = detailPainter(ctx);
  ui.title(picker ? "SELECT DESTINATION" : favorite ? "FAVORITES" : "KEY SHORTCUTS",
           picker || ui.layout() == v12::Design::Fusion ? nullptr : favorite ? "QUICK MENU" : "SYS / MDL / TELE");
  for (int i = 0; i < visibleRows(screen) && scroll + i < count; ++i) {
    const int index = scroll + i;
    const int y = ui.plainListY(i);
    if (picker) {
      const auto& choice = navigationChoices[index];
      ui.navigationRow(y, selection == index, destinationIcon(choice.first), choice.second.c_str());
    } else if (favorite) {
      const auto page = g_eeGeneral.qmFavorites[index].shortcut;
      const auto name = "Favorite " + std::to_string(index + 1);
      const auto label = destinationLabel(page, g_eeGeneral.getFavoriteToolName(index), true);
      ui.navigationRow(y, selection == index, destinationIcon(page), name.c_str(), label.c_str());
    } else if (index == MAX_KEY_SHORTCUTS) {
      ui.actionRow(y, selection == index, "Restore V12 defaults");
    } else {
      const auto event = g_eeGeneral.getKeyShortcutEvent(index);
      const auto page = g_eeGeneral.getKeyShortcut(event);
      const auto name = destinationLabel(page, g_eeGeneral.getKeyToolName(event), false);
      ui.navigationRow(y, selection == index, destinationIcon(page == QM_NONE ? defaults[index] : page),
                       keyLabels[index], name.c_str());
    }
  }
  ui.footer(actionMessage.empty() ? (favorite ? "HOLD ENTER  ASSIGN" : "EXIT  BACK") : actionMessage.c_str(),
            picker ? "ENTER  ASSIGN" : favorite ? "ENTER  OPEN" : "ENTER  EDIT");
  return true;
}
