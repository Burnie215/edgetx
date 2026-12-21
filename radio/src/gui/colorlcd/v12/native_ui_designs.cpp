/*
 * V12 reference layouts connected to the radio's existing screen actions.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "native_ui.h"
#include "design_pages.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>


#include "edgetx.h"
#include "hal/adc_driver.h"
#include "mixes.h"
#include "sdcard.h"
#include "storage/modelslist.h"
#include "setup_menus/quick_menu_def.h"

namespace {

using v12::Design;
using v12::DesignBox;
using v12::DesignCanvas;
using v12::DesignFont;
using v12::DesignIcon;
using v12::theme;
constexpr auto small = DesignFont::Small;
constexpr auto label = DesignFont::Label;
constexpr auto bold = DesignFont::Bold;
constexpr auto right = LV_TEXT_ALIGN_RIGHT;
constexpr auto center = LV_TEXT_ALIGN_CENTER;

std::string channelName(int index)
{
  return std::string(index < 9 ? "CH0" : "CH") + std::to_string(index + 1);
}

DesignCanvas surface(lv_draw_ctx_t* ctx, Design design)
{
  return {ctx, design, theme};
}

void channelTrack(DesignCanvas& ui, int x, int y, int width, int mix, int output, int limit)
{
  const auto point = [=](int value) {
    return x + (std::clamp(value, -limit, limit) + limit) * (width - 1) / (2 * limit);
  };
  const int midpoint = point(0);
  const int endpoint = point(output);
  const int marker = point(mix);
  ui.fill({x, y, width, 3}, ui.rule);
  ui.fill({std::min(midpoint, endpoint), y, std::abs(endpoint - midpoint) + 1, 3}, ui.accent);
  ui.line(midpoint, y - 2, midpoint, y + 4, ui.muted);
  ui.line(marker, y - 4, marker, y + 5, ui.ink);
}

void actionRow(DesignCanvas& ui, int y, bool focused, const char* heading,
               const char* detail, DesignIcon icon, bool enabled = true)
{
  ui.selectionRow({8, y, 304, 21}, focused);
  ui.icon(icon, 17, y + 4, focused && enabled ? ui.accent : ui.muted);
  ui.text(36, y + 3, 133, heading, enabled ? ui.ink : ui.muted, label);
  ui.text(174, y + 4, 127, detail, focused && enabled ? ui.accent : ui.muted, small, right);
}

DesignIcon designIcon(Design design)
{
  switch (design) {
    case Design::Orbit: return DesignIcon::Radio;
    case Design::Vector: return DesignIcon::Flight;
    case Design::Pulse: return DesignIcon::Logic;
    case Design::Atlas: return DesignIcon::Screen;
    case Design::Stack: return DesignIcon::Table;
    case Design::Rail: return DesignIcon::Channels;
    case Design::Fusion: return DesignIcon::Scope;
    default: return DesignIcon::Widget;
  }
}

void sampleLayout(DesignCanvas& ui, Design design)
{
  constexpr DesignBox display{166, 68, 143, 111};
  ui.frame(display);
  ui.icon(designIcon(design), display.x + 6, display.y + 6, ui.accent);
  ui.text(display.x + 22, display.y + 5, 111, v12::designName(design), ui.ink, bold);
  ui.line(display.x + 7, display.y + 23, display.right() - 7, display.y + 23, ui.rule);
  switch (design) {
    case Design::Orbit:
      for (int x : {190, 237, 284}) {
        ui.arc(x, 129, 18, 0, 360, ui.rule);
        ui.arc(x, 129, 15, 170, 335, ui.accent, 2);
        ui.dot(x, 129, 2, ui.ink);
      }
      break;
    case Design::Vector:
      ui.fill({191, 104, 92, 26}, lv_color_make(35, 92, 142));
      ui.fill({191, 130, 92, 29}, lv_color_make(111, 73, 41));
      ui.line(203, 121, 272, 138, ui.ink);
      ui.line(177, 108, 177, 156, ui.rule);
      ui.line(298, 108, 298, 156, ui.rule);
      break;
    case Design::Pulse:
      ui.matrixClock(175, 101, 83, "04:32");
      ui.gauge({259, 108, 41, 5}, 79, true, ui.accent);
      ui.line(176, 154, 302, 154, ui.rule);
      for (int i = 0; i < 13; ++i)
        ui.line(177 + 9 * i, 153 - (i * 13) % 17, 186 + 9 * i, 153 - ((i + 1) * 13) % 17, ui.accent);
      break;
    case Design::Atlas:
      for (int i = 0; i < 12; ++i)
        ui.dot(181 + 6 * i, 154 - (i * i) / 4, 1, ui.accent);
      ui.border({252, 119, 8, 8}, ui.warning);
      for (int i = 0; i < 3; ++i) ui.line(270, 110 + 18 * i, 300, 110 + 18 * i, ui.rule);
      break;
    case Design::Rail:
      ui.line(210, 97, 210, 167, ui.rule);
      ui.gauge({174, 123, 30, 3}, 73, true, ui.accent);
      ui.text(174, 102, 34, "04:32", ui.ink, small);
      for (int i = 0; i < 9; ++i)
        ui.line(218 + 9 * i, 149 - ((i + 2) * 7) % 21,
                227 + 9 * i, 149 - ((i + 3) * 7) % 21, ui.accent);
      break;
    case Design::Fusion:
      ui.matrixClock(174, 105, 47, "04:32");
      ui.frame({224, 97, 77, 42});
      ui.line(227, 119, 297, 119, ui.accent);
      ui.line(250, 116, 275, 116, ui.ink);
      ui.line(175, 166, 301, 166, ui.rule);
      for (int i = 0; i < 10; ++i)
        ui.line(177 + 12 * i, 160 - (i * 13) % 14, 189 + 12 * i, 160 - ((i + 1) * 13) % 14, ui.accent);
      break;
    default:
      for (int i = 0; i < 3; ++i) {
        ui.text(175, 100 + i * 22, 65, i == 0 ? "04:32" : i == 1 ? "CH01" : "CH02",
                ui.ink, small);
        ui.gauge({241, 104 + i * 22, 58, 4}, 43 + i * 13, false, ui.accent);
      }
      break;
  }
}

}  // namespace

bool V12NativeUI::drawDesignPage(lv_draw_ctx_t* ctx)
{
  const auto active = design.active();
  const bool fusion = active == Design::Fusion;
  DesignCanvas ui(ctx, active, theme, isMainView());
  if (screen == Screen::Palette) {
    const auto tabs = sectionTabs();
    if (fusion) {
      ui.header("APPEARANCE", "", v12::DesignTabs::forSections(tabs));
    } else {
      ui.header("APPEARANCE", tabs.count ? "" : v12::designName(active));
      ui.pageTabs(tabs.icons.data(), tabs.count, tabs.active, tabs.count, 6);
    }
    const int top = fusion ? 34 : 43;
    constexpr int rowHeight = 19;
    ui.selectionRow({8, top, 304, rowHeight - 1}, selection == int(AppearanceRow::Layout));
    ui.icon(designIcon(active), 17, top + 3, selection == int(AppearanceRow::Layout) ? ui.accent : ui.muted);
    ui.text(36, top + 3, 139, "Interface layout", ui.ink, bold);
    ui.text(178, top + 3, 123, std::string(v12::designName(active)) + "  >", ui.accent, label, right);

    const int modeY = top + rowHeight;
    ui.selectionRow({8, modeY, 304, rowHeight - 1}, selection == int(AppearanceRow::Mode));
    ui.text(17, modeY + 3, 139, "Color mode", ui.ink);
    ui.text(218, modeY + 3, 83, theme.light ? "Light" : "Dark", ui.accent, label, right);

    constexpr const char* properties[] = {"Hue", "Saturation", "Brightness"};
    static_assert(DIM(properties) == appearancePropertyCount);
    const int heading = top + rowHeight * 2 + 3;
    const int firstRow = heading + 18;
    constexpr int firstColumn = 96;
    constexpr int columnWidth = 71;
    const int colorRowHeight = fusion ? 18 : 17;
    if (editingColor) {
      const auto& color = appearanceColors[(selection - int(AppearanceRow::FirstColor)) /
                                          appearancePropertyCount];
      const DesignBox preview{14, heading, 18, 18};
      ui.fill(preview, (theme.*color.preview)());
      ui.border(preview, ui.rule);
      ui.text(38, heading + 3, 54, "Preview", ui.muted, small);
    }
    for (int property = 0; property < appearancePropertyCount; ++property) {
      ui.text(firstColumn + property * columnWidth, heading + 3, columnWidth,
              properties[property], ui.ink, small, center);
    }
    ui.line(10, firstRow - 1, 309, firstRow - 1, ui.rule);
    for (int group = 0; group < int(DIM(appearanceColors)); ++group) {
      const auto& color = appearanceColors[group];
      const int y = firstRow + group * colorRowHeight;
      const DesignBox swatch{14, y + 6, 12, 12};
      ui.fill(swatch, (theme.*color.preview)());
      ui.border(swatch, ui.rule);
      ui.text(32, y + 5, firstColumn - 35, color.label, ui.ink, small);
      for (int property = 0; property < appearancePropertyCount; ++property) {
        const int row = int(AppearanceRow::FirstColor) + group * appearancePropertyCount + property;
        const int cell = firstColumn + property * columnWidth;
        const bool focused = selection == row;
        const bool hue = property == int(ColorProperty::Hue);
        const auto setting = color.values[property];
        const int value = theme.*setting;
        if (focused) ui.selectionRow({cell, y, columnWidth - 1, colorRowHeight}, true);
        ui.text(cell + 39, y + 5, 28, std::to_string(value) + (hue ? "°" : "%"), ui.ink, small, right);

        constexpr int length = 33, segments = 11;
        const int start = cell + 5;
        for (int part = 0; part < segments; ++part) {
          const int hueValue = theme.*color.values[int(ColorProperty::Hue)];
          const int saturation = theme.*color.values[int(ColorProperty::Saturation)];
          const int percent = 100 * part / (segments - 1);
          const auto shade = hue ? v12::Theme::color(359 * part / (segments - 1), 100, 50) :
              property == int(ColorProperty::Saturation) ? v12::Theme::color(hueValue, percent, 50) :
              v12::Theme::color(hueValue, saturation, percent);
          ui.fill({start + part * length / segments, y + 8, length / segments, 6}, shade);
        }
        ui.border({start - 1, y + 7, length + 2, 8}, ui.rule);
        const int marker = start + (length - 1) * value / (hue ? 359 : 100);
        ui.line(marker, y + 5, marker, y + 16, editingColor && focused ? ui.accent : ui.ink);
      }
      ui.line(10, y + colorRowHeight - 1, 309, y + colorRowHeight - 1, ui.rule);
    }
    const int headerY = firstRow + int(DIM(appearanceColors)) * colorRowHeight;
    const int optionHeight = fusion ? 18 : 16;
    ui.selectionRow({8, headerY, 304, optionHeight}, selection == appearanceDashboardHeader);
    ui.text(17, headerY + 2, 145, "Dashboard top bar", ui.ink);
    ui.text(177, headerY + 2, 124,
            v12::dashboardHeaderChoices[int(theme.dashboardHeader)], ui.accent, label, right);
    const int splashY = headerY + optionHeight;
    ui.selectionRow({8, splashY, 304, optionHeight}, selection == appearanceSplashScreen);
    ui.text(17, splashY + 2, 240, "Splash screen", ui.ink);
    ui.text(280, splashY + 2, 21, ">", ui.accent, label, right);
    const int libraryY = splashY + optionHeight;
    ui.selectionRow({8, libraryY, 304, optionHeight}, selection == appearanceSdThemes);
    ui.text(17, libraryY + 2, 240, "SD themes", ui.ink);
    ui.text(280, libraryY + 2, 21, ">", ui.accent, label, right);
    ui.footer(paletteSaveError ? "SD SAVE FAILED" : editingColor ? "WHEEL  CHANGE" : "WHEEL  SELECT",
              editingColor ? "ENTER  SAVE" : selection == int(AppearanceRow::Mode) ? "ENTER  TOGGLE" :
              selection == int(AppearanceRow::Layout) || selection == appearanceSdThemes ||
              selection == appearanceDashboardHeader || selection == appearanceSplashScreen ?
                  "ENTER  OPEN" : "ENTER  EDIT");
    return true;
  }
  if (screen == Screen::DesignPicker) {
    auto preview = surface(ctx, static_cast<Design>(selection));
    preview.header("INTERFACE LAYOUT", selection == int(Design::Fusion) ? "" : v12::designName(active));
    for (int i = 0; i < int(Design::Count); ++i) {
      const int y = 48 + 21 * i;
      const auto style = static_cast<Design>(i);
      preview.selectionRow({8, y, 146, 20}, i == selection);
      preview.icon(designIcon(style), 15, y + 3, i == selection ? preview.accent : preview.muted);
      preview.text(36, y + 3, 92, v12::designName(style), preview.ink, label);
      if (style == active) preview.dot(143, y + 10, 2, preview.accent);
    }
    sampleLayout(preview, static_cast<Design>(selection));
    preview.footer("EXIT  APPEARANCE", "ENTER  APPLY");
    return true;
  }
  if (active == Design::Native) return false;

  if (screen == Screen::Home) {
    const auto* attitudeArea = v12::flightAttitudeArea(active);
    if (attitudeArea && _lv_area_is_in(ctx->clip_area, attitudeArea, 0)) {
      v12::drawFlightAttitude(ui, flightAttitude);
      return true;
    }
    const auto* model = modelCellManager.getCurrentModel();
    v12::drawDesignFlight(ui, model ? model->modelName : "NO MODEL", designHistory, mainViewCount(),
                         flightVtx.channel(), flightAttitude);
    return true;
  }
  if (screen == Screen::ChannelMonitor || screen == Screen::LogicalMonitor) {
    const bool channels = screen == Screen::ChannelMonitor;
    v12::pagesFor(active).header(ui, channels ? "CHANNELS" : "LOGICAL SWITCHES",
        fusion ? std::string{} : std::to_string(selection + 1) + "/" +
        std::to_string(channels ? MAX_OUTPUT_CHANNELS : MAX_LOGICAL_SWITCHES),
        channels ? v12::mainViewTabs(mainViewCount(), mainViewIndex(), fusion) : v12::DesignTabs{});
    const int heading = fusion ? v12::ListMetrics::plainTop : 54;
    ui.text(15, heading, 91, fusion ? "NAME" : channels ? "CHANNEL" : "SWITCH", ui.muted, small);
    const bool mixMicroseconds = g_eeGeneral.ppmunit == PPM_US;
    if (channels) {
      ui.text(121, heading, 85, "LIVE SIGNAL", ui.muted, small);
      ui.text(216, heading, 40, mixMicroseconds ? std::string("MIX ") + STR_US : "MIX",
              ui.muted, small, right);
      ui.text(259, heading, 43, std::string("OUT ") + STR_US, ui.muted, small, right);
    } else if (fusion) {
      ui.text(250, heading, 52, "STATE", ui.muted, small, right);
    }
    const int count = channels ? MAX_OUTPUT_CHANNELS : MAX_LOGICAL_SWITCHES;
    const int visible = visibleRows(screen);
    for (int row = 0; row < visible && scroll + row < count; ++row) {
      const int index = scroll + row;
      const int y = fusion ? v12::ListMetrics::tableTop + row * v12::ListMetrics::height : 68 + row * 18;
      ui.selectionRow({8, y, 304, fusion ? v12::ListMetrics::height : 17}, index == selection);
      if (channels) {
        const int mix = calcRESXto100(ex_chans[index]);
        const int out = calcRESXto100(channelOutputs[index]);
        const int limit = g_model.extendedLimits ? LIMIT_EXT_PERCENT : LIMIT_STD_PERCENT;
        ui.text(17, y + 3, 96, getSourceString(MIXSRC_FIRST_CH + index), ui.ink);
        channelTrack(ui, 120, y + 9, 94, mix, out, limit);
        const auto mixed = mixMicroseconds ? v12::channelMicrosecondsText(index, ex_chans[index], false) :
                                             v12::channelValueText(index, ex_chans[index]);
        const auto output = v12::channelMicrosecondsText(index, channelOutputs[index], false);
        ui.text(216, y + 3, 40, mixed, ui.muted, fusion ? label : small, right);
        ui.text(259, y + 3, 43, output, ui.ink, fusion ? label : small, right);
      } else {
        const bool on = getSwitch(SWSRC_FIRST_LOGICAL_SWITCH + index);
        ui.text(17, y + 3, 92, std::string("L") + std::to_string(index + 1), ui.ink);
        ui.icon(DesignIcon::Logic, 250, y + 3, on ? ui.accent : ui.muted);
        ui.text(270, y + 3, 31, on ? "ON" : "OFF", on ? ui.accent : ui.muted, label, right);
      }
    }
    if (fusion) ui.scrollTrack(v12::ListMetrics::tableTop, count, scroll, visible);
    else ui.footer(channels ? "L/R  VIEWS" : "EXIT  BACK", "WHEEL  SCROLL");
    return true;
  }
  if (screen == Screen::Menu) {
    constexpr const char* labels[] = {"Favorites", "Model", "Radio", "Screens", "Tools"};
    static_assert(std::size(labels) == int(SystemTab::Count));
    const auto* model = modelCellManager.getCurrentModel();
    v12::DesignSystem data;
    data.model = model ? model->modelName : "";
    data.message = actionMessage;
    data.position = selection + 1;
    data.first = scroll;
    data.tabs = {systemIcons, labels, int(std::size(systemIcons)), int(SystemTab::Count), int(systemTab)};
    data.category = labels[int(systemTab)];
    data.count = systemMenuEntries.size();
    const int visible = fusion ? v12::ListMetrics::plainVisible : 7;
    data.rows.reserve(visible);
    for (int i = scroll; i < std::min(scroll + visible, data.count); ++i) {
      const auto& entry = systemMenuEntries[i];
      std::string detail;
      switch (entry.destination) {
        case QM_MANAGE_MODELS: detail = std::to_string(modelCellManager.size()) + " models"; break;
        case QM_MODEL_SETUP: detail = data.model; break;
        case QM_MODEL_MIXES: detail = std::to_string(getMixCount()) + " mappings"; break;
        case QM_MODEL_OUTPUTS: detail = "Endpoints / subtrim"; break;
        case QM_MODEL_INPUTS: detail = "Sources / rates"; break;
        case QM_RADIO_HARDWARE: detail = "Inputs / power"; break;
        case QM_RADIO_GF: detail = "Radio-wide actions"; break;
        case QM_UI_THEMES: detail = v12::designName(active); break;
        case QM_UI_SETUP: detail = std::to_string(mainViewCount() - 3) + " model views"; break;
        case QM_TOOLS_CHAN_MON: detail = "Mix / output"; break;
        case QM_TOOLS_LS_MON: detail = "Switch states"; break;
        default: break;
      }
      data.rows.push_back({entry.label, std::move(detail), i == selection, i + 1, false, entry.icon});
    }
    v12::pagesFor(active).system(ui, data);
    return true;
  }
  if (screen == Screen::ModelsTable || screen == Screen::ModelsGrid) {
    drawDesignModels(ctx, ui);
    return true;
  }
  if (screen == Screen::LibraryOptions) {
    v12::pagesFor(active).header(ui, fusion ? "LIBRARY OPTIONS" : "LIBRARY", "", {});
    const int top = fusion ? v12::ListMetrics::plainTop : 48;
    const int step = fusion ? v12::ListMetrics::step : 25;
    actionRow(ui, top, selection == 0, "Switch view",
              previousScreen == Screen::ModelsTable ? "IMAGE GRID" : "TABLE",
              previousScreen == Screen::ModelsTable ? DesignIcon::Grid : DesignIcon::Table);
    actionRow(ui, top + step, selection == 1, "Sort models", fusion ? "" : "NAME / RECENT", DesignIcon::Table);
    actionRow(ui, top + 2 * step, selection == 2, "Filter by labels", fusion ? "" : "LABELS", DesignIcon::Label);
    ui.footer("EXIT  LIBRARY", "ENTER  OPEN");
    return true;
  }
  if (screen == Screen::ModelActions) {
    const auto models = libraryModels();
    if (modelSelection >= int(models.size())) return false;
    const auto* model = models[modelSelection];
    const bool loaded = model == modelCellManager.getCurrentModel();
    v12::pagesFor(active).header(ui, fusion ? "MODEL ACTIONS" : "MODEL", model->modelName, {});
    if (!fusion) ui.text(17, 35, 285, loaded ? "ACTIVE MODEL" : "SAVED MODEL", ui.muted, small);
    constexpr const char* actions[] = {"Select", "Duplicate", "Labels", "Save template", "Delete"};
    constexpr DesignIcon icons[] = {
        DesignIcon::Model, DesignIcon::Plus, DesignIcon::Label, DesignIcon::Note, DesignIcon::Warning};
    static_assert(std::size(actions) == std::size(icons));
    for (int i = 0; i < int(std::size(actions)); ++i) {
      const int y = fusion ? v12::ListMetrics::plainTop + i * v12::ListMetrics::step : 52 + i * 23;
      actionRow(ui, y, selection == i, actions[i], fusion && i == 0 && loaded ? "CURRENT" : "",
                icons[i], i != 4 || !loaded);
    }
    ui.footer(actionMessage.empty() ? "EXIT  LIBRARY" : actionMessage, "ENTER  CHOOSE");
    return true;
  }
  if (screen == Screen::Mixes || screen == Screen::MixDetails) {
    drawDesignMixer(ui, screen == Screen::MixDetails);
    return true;
  }
  return false;
}

void V12NativeUI::drawDesignModels(lv_draw_ctx_t* ctx, DesignCanvas& ui)
{
  const auto models = libraryModels();
  const auto* active = modelCellManager.getCurrentModel();
  const int count = models.size();
  const bool grid = screen == Screen::ModelsGrid;
  const bool filtered = libraryFiltered();
  const bool showFileInfo = !grid && (ui.style == Design::Atlas || ui.style == Design::Stack || ui.style == Design::Fusion);
  v12::DesignLibrary data{ctx, images, grid, filtered, scroll, count};
  data.sections = sectionTabs();
  data.rows.reserve(visibleRows(screen));
  data.selected = selection < count ? models[selection] : nullptr;
  data.selectedIsLoaded = data.selected && data.selected == active;
  for (int i = scroll; i <= count && i < scroll + visibleRows(screen); ++i) {
    auto* model = i < count ? models[i] : nullptr;
    auto& row = data.rows.emplace_back();
    row.model = model;
    row.focused = i == selection;
    row.loaded = model && model == active;
    if (!model) continue;
    const auto labels = model->getLabels();
    if (!labels.empty()) row.label = labels.front();
    if (!showFileInfo) continue;
    const std::string filename = model->modelFilename;
    auto saved = std::find_if(designModelFiles.begin(), designModelFiles.end(),
                              [&](const auto& entry) { return entry.filename == filename; });
    if (saved == designModelFiles.end()) {
      saved = designModelFiles.begin() + designFileCursor;
      designFileCursor = (designFileCursor + 1) % designModelFiles.size();
      *saved = {filename, "--", "--"};
      const std::string path = std::string(MODELS_PATH) + "/" + filename;
      FILINFO file{};
      if (f_stat(path.c_str(), &file) == FR_OK) {
        saved->size = std::to_string(file.fsize / 1024 + (file.fsize % 1024 != 0)) + " KB";
        if (file.fdate) {
          char date[16];
          const auto year = unsigned(1980 + (file.fdate >> 9));
          const auto month = unsigned((file.fdate >> 5) & 15);
          const auto day = unsigned(file.fdate & 31);
          snprintf(date, sizeof(date), "%04u-%02u-%02u", year, month, day);
          saved->date = date;
        }
      }
    }
    row.size = saved->size;
    row.date = saved->date;
  }
  v12::pagesFor(ui.style).library(ui, data);
}

namespace {
v12::DesignMixRow mixRow(int index, int mappings)
{
  const auto* mix = mixAddress(index);
  const int channel = mix->destCh;
  const char* operations[] = {"+", "*", "="};
  v12::DesignMixRow result;
  result.number = index + 1;
  result.mappings = mappings;
  result.active = isMixActive(index);
  result.channel = channelName(channel) + operations[std::min<int>(mix->mltpx, 2)];
  result.source = getSourceString(mix->srcRaw);
  result.weight = v12::mixFieldText(0, index);
  result.offset = v12::mixFieldText(1, index);
  result.name.assign(mix->name, strnlen(mix->name, LEN_EXPOMIX_NAME));
  result.sw = mix->swtch ? getSwitchPositionName(mix->swtch) : "--";
  result.modes = mix->flightModes ? std::to_string(v12::lineFlightModeCount(false, index)) : "ALL";
  char curve[20] = "LIN";
  if (mix->curve.value && isCurveValid(mix->curve)) getCurveRefString(curve, sizeof(curve), mix->curve);
  result.curve = curve;
  result.output = v12::channelValueText(channel, channelOutputs[channel]);
  result.mixed = v12::channelValueText(channel, ex_chans[channel]);
  return result;
}
}  // namespace

void V12NativeUI::drawDesignMixer(DesignCanvas& ui, bool editor)
{
  v12::DesignMixer data;
  data.editor = editor;
  data.sections = sectionTabs();
  data.editing = mixEditing && editor;
  data.monitor = showMixMonitors;
  const int count = getMixCount();
  std::array<int, MAX_OUTPUT_CHANNELS> mappings{};
  if (!editor) {
    for (int i = 0; i < count; ++i) ++mappings[mixAddress(i)->destCh];
  }
  const bool placing = !editor && linePlacementPending(false);
  data.placing = placing;
  const int index = editor ? mixIndex : placing ? linePlacement.rows[selection].line : selection;
  if (index >= 0 && index < count) {
    const auto* mix = mixAddress(index);
    const int channel = mix->destCh;
    const auto row = mixRow(index, 0);
    data.channel = channelName(channel);
    data.name = row.name;
    data.source = row.source;
    data.curve = row.curve;
    data.weight = row.weight;
    data.offset = row.offset;
    data.sw = row.sw;
    data.modes = row.modes;
    data.outputMicroseconds = v12::channelMicrosecondsText(channel, channelOutputs[channel]);
    data.hasCurve = editor || ui.style == Design::Atlas || ui.style == Design::Stack ||
                    (ui.style == Design::Fusion && !data.monitor);
    if (data.hasCurve && mappings[channel] > 1) {
      data.groupSamples = std::max(1, mixHistoryCount);
      const int first = v12::mixPlotPoints - mixHistoryCount;
      for (int i = first; i < v12::mixPlotPoints; ++i) {
        const int historyIndex = (nextMixSample + i) % v12::mixPlotPoints;
        data.samples[i] = mixHistory[historyIndex][channel];
      }
      data.samples.back() = ex_chans[channel];
      data.output = calcRESXto100(data.samples.back());
    } else {
      data.output = calcRESXto100(channelOutputs[channel]);
      bool valid = true;
      const int input = getValue(mix->srcRaw, &valid);
      if (valid) data.input = input;
      data.live = row.active;
      data.status = data.live ? "ACTIVE" : "IDLE";
      if (data.hasCurve) data.samples = mixSamples(index);
    }
  }
  if (editor) {
    const int fields = v12::mixFieldCount() + 4;
    const int visible = visibleRows(screen);
    data.listPosition = v12::visibleListRange(fields, scroll, visible);
    data.fields.reserve(visible);
    for (int field = scroll; field < std::min(fields, scroll + visible); ++field) {
      const bool focused = field == selection;
      v12::DesignRow row{{}, {}, focused, field + 1};
      if (field == 0) { row.label = "Name"; row.value = data.name.empty() ? "--" : data.name; }
      else if (field == 1) { row.label = "Source"; row.value = data.source; }
      else if (field == 2) {
        row.label = "Switch";
        row.value = getSwitchPositionName(mixAddress(index)->swtch);
      } else if (field == fields - 1) {
        row.label = "Flight modes";
        row.value = std::to_string(v12::lineFlightModeCount(false, index)) + " active";
      } else {
        row.label = v12::mixField(field - 3).label;
        row.value = v12::mixFieldText(field - 3, index);
      }
      if (focused) data.fieldLabel = row.label + "  " + row.value;
      data.fields.push_back(std::move(row));
    }
    int sourceIndex = 0;
    data.help = data.editing ? (ui.style == Design::Fusion ? "TURN / EXIT UNDO" : "WHEEL  CHANGE / EXIT  UNDO") : numberSourceField(sourceIndex) ?
                "HOLD ENTER  SOURCE" : "WHEEL  SELECT";
    data.action = data.editing ? "ENTER  SAVE" : "ENTER  EDIT";
  } else {
    const int visible = visibleRows(screen);
    const int rows = lineListCount(false);
    const bool after = placing && linePlacement.targets[linePlacement.target].after;
    data.listPosition = v12::visibleListRange(placing ? rows : count, scroll, visible);
    data.status = data.monitor ? "LIVE" : std::to_string(count) + " LINES";
    if (placing) {
      const char* verb = linePlacement.edit == LineEdit::Copy ? "COPY" :
                         linePlacement.edit == LineEdit::Move ? "MOVE" : "INSERT";
      data.status = std::string(verb) + " " + channelName(mixAddress(linePlacement.source)->destCh);
      if (ui.style == Design::Fusion) {
        const auto origin = channelName(mixAddress(linePlacement.source)->destCh);
        const auto target = channelName(linePlacement.rows[selection].channel);
        data.status = verb;
        data.listPosition = origin + " > " + target;
      }
    }
    data.help = placing ? "TURN  POSITION" :
                actionMessage.empty() ? "HOLD ENTER  ACTIONS" : actionMessage;
    data.action = placing ? "ENTER  PLACE" : "ENTER  EDIT";
    data.lines.reserve(visible);
    for (int i = scroll; i < scroll + visible && i < rows; ++i) {
      v12::DesignMixRow row;
      const int line = placing ? linePlacement.rows[i].line : i;
      if (line >= 0 && line < count) {
        const auto channel = mixAddress(line)->destCh;
        row = mixRow(line, mappings[channel]);
        row.groupStart = i == scroll || line == 0 || mixAddress(line - 1)->destCh != channel;
        row.groupEnd = line + 1 == count || mixAddress(line + 1)->destCh != channel;
      } else {
        row.isAction = true;
        if (placing) {
          row.channel = channelName(linePlacement.rows[i].channel);
          row.name = row.channel + "   Empty channel";
        } else {
          row.name = count >= MAX_MIXERS ? "Mixer is full" : "+ Add mix";
        }
      }
      row.focused = i == selection;
      row.picked = placing && line == linePlacement.source;
      if (placing && row.focused && line >= 0) row.placement = after ? 1 : -1;
      data.lines.push_back(std::move(row));
    }
  }
  v12::pagesFor(ui.style).mixer(ui, data);
}

void V12NativeUI::drawDesignChoice(lv_draw_ctx_t* ctx, const char* heading,
                                  const std::vector<std::string>& choices,
                                  const std::vector<bool>& enabled)
{
  const int visible = visibleRows(screen);
  const int first = std::clamp(scroll, std::max(0, selection - visible + 1),
                               std::max(0, selection));
  if (design.active() == Design::Fusion) {
    const int offset = std::min(first, std::max(0, int(choices.size()) - visible));
    detailPainter(ctx).choiceOverlay(heading, choices, selection, offset, enabled, actionMessage.c_str());
    return;
  }
  auto ui = surface(ctx, design.active());
  ui.fill({4, 66, 312, 154}, ui.background);
  ui.frame({7, 68, 306, 147});
  ui.text(16, 73, 218, heading, ui.ink, bold);
  ui.text(240, 73, 64, std::to_string(choices.empty() ? 0 : selection + 1) + "/" +
          std::to_string(choices.size()), ui.muted, small, right);
  for (int row = 0; row < visible && first + row < int(choices.size()); ++row) {
    const int index = first + row;
    const int y = 92 + row * 23;
    const bool selectable = enabled.empty() || enabled[index];
    const bool focused = index == selection;
    const bool outlineFocus = focused && !selectable;
    const v12::DesignBox item{12, y, 296, 21};
    ui.selectionRow(item, focused && !outlineFocus);
    ui.text(19, y + 3, 279, choices[index], selectable ?
            focused ? ui.accent : ui.ink : ui.muted);
    if (outlineFocus) ui.focus(item);
  }
  ui.footer(actionMessage.empty() ? "WHEEL  SELECT    EXIT  BACK" : actionMessage, "ENTER  APPLY");
}
