/*
 * HelloRadio V12 independent keyboard UI.
 * License GPLv2 or later, matching EdgeTX.
 */

#include "native_ui.h"
#include "design_pages.h"
#include <algorithm>
#include <cstdio>
#include <string>

#include "edgetx.h"
#include "gui_common.h"
#include "storage/modelslist.h"
#include "strhelpers.h"
#include "timers.h"
#include "mixes.h"
#include "curves.h"
#include "telemetry/telemetry.h"
#include "telemetry/telemetry_sensors.h"
#include "pulses/modules_helpers.h"
#include "native_modal.h"
#include "options.h"
#include "view_text.h"
// Only the model and storage backends are shared with EdgeTX. The V12 pages,
// navigation, focus and drawing remain independent from its widget library.

V12NativeUI* V12NativeUI::current = nullptr;

V12NativeUI* V12NativeUI::instance() { return current; }

v12::Design V12NativeUI::surfaceDesign()
{
  if (current) return current->design.active();
  v12::DesignSelection saved;
  if (sdMounted()) saved.load();
  return saved.active();
}

void V12NativeUI::create(lv_obj_t* parent)
{
  if (!current) current = new V12NativeUI(parent);
}

void V12NativeUI::destroy()
{
  if (current) lv_obj_del(current->canvas);
}

V12NativeUI::V12NativeUI(lv_obj_t* parent)
{
  v12::theme.load();
  design.load();
  canvas = lv_obj_create(parent);
  lv_obj_set_pos(canvas, 0, 0);
  lv_obj_set_size(canvas, LCD_W, LCD_H);
  lv_obj_set_style_pad_all(canvas, 0, LV_PART_MAIN);
  lv_obj_set_style_border_width(canvas, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(canvas, 0, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(canvas, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(canvas, v12::theme.dashboardBackground(), LV_PART_MAIN);
  lv_obj_clear_flag(canvas, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_clear_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(canvas, drawEvent, LV_EVENT_DRAW_MAIN, this);
  lv_obj_add_event_cb(canvas, destroyEvent, LV_EVENT_DELETE, this);
  // Keep alerts and user scripts above the page surface.
  lv_obj_move_background(canvas);
  flightAttitudeTimer = lv_timer_create(
      [](lv_timer_t* timer) {
        auto* ui = static_cast<V12NativeUI*>(timer->user_data);
        const auto layout = ui->design.active();
        const auto* area = v12::flightAttitudeArea(layout);
        if (ui->screen != Screen::Home || !area) return;
        const auto attitude = v12::readFlightAttitude(layout);
        if (attitude == ui->flightAttitude) return;
        ui->flightAttitude = attitude;
        lv_obj_invalidate_area(ui->canvas, area);
      }, 20, this);
  if (!v12::flightAttitudeArea(design.active())) lv_timer_pause(flightAttitudeTimer);
  refreshTimer = lv_timer_create(
      [](lv_timer_t* timer) {
        auto* ui = static_cast<V12NativeUI*>(timer->user_data);
        ui->pollMainViewRequest();
        if (ui->sampleControlSelection()) ui->redraw();
        if (ui->textResult != TextResult::None)
          ui->finishTextKeyboard(ui->textResult == TextResult::Save);
#if defined(LUA)
        ui->flightVtx.update(ui->design.active() == v12::Design::Fusion);
#endif
        if (ui->design.active() != v12::Design::Native) ui->designHistory.sample();
        const auto page = ui->isInlineOverlayScreen(ui->screen) ? ui->overlayBaseScreen : ui->screen;
        if (page == Screen::Mixes) {
          std::copy_n(ex_chans, MAX_OUTPUT_CHANNELS, ui->mixHistory[ui->nextMixSample].begin());
          ui->nextMixSample = (ui->nextMixSample + 1) % v12::mixPlotPoints;
          ui->mixHistoryCount = std::min(ui->mixHistoryCount + 1, v12::mixPlotPoints);
        }
        if (ui->screen == Screen::ControlMonitor) {
          ui->sampleControlGimbals();
          lv_obj_invalidate(ui->canvas);
          return;
        }
        if (ui->screen == Screen::ChannelMonitor) {
          // Update the meters and readings without repainting the static title and footer.
          const lv_area_t liveRows{112, v12::ListMetrics::tableTop, LCD_W - 1,
                                   static_cast<lv_coord_t>(ui->design.active() == v12::Design::Fusion ?
                                       v12::ListMetrics::contentEnd : 219)};
          lv_obj_invalidate_area(ui->canvas, &liveRows);
          const uint32_t now = lv_tick_get();
          if (ui->design.active() == v12::Design::Fusion &&
              v12::theme.dashboardHeader != v12::DashboardHeader::Extended &&
              now - ui->lastDashboardHeaderRefresh >= 500) {
            const lv_area_t status{256, 0, LCD_W - 1, 27};
            lv_obj_invalidate_area(ui->canvas, &status);
            ui->lastDashboardHeaderRefresh = now;
          }
          return;
        }
        ui->refreshDeviceTools();
        if (ui->screen == Screen::TelemetrySensors && allowNewSensors)
          ui->refreshSensorDiscovery();
        if (ui->screen == Screen::Calibration) ui->sampleCalibration();
        if (ui->screen == Screen::Diagnostics) ui->sampleDiagnostics();
        if (ui->screen == Screen::RfModule) v12::rfPoll(ui->rfModule);
        const bool showingBatteryRange = ui->screen == Screen::RadioSettings && ui->scroll == 0 &&
            ui->radioPage == v12::RadioPage::Hardware;
        const bool showingLiveSettings =
            ui->screen == Screen::Inputs || ui->screen == Screen::Mixes ||
            ui->screen == Screen::FlightModes || ui->screen == Screen::LogicalSwitches ||
            ui->screen == Screen::LogicalMonitor || ui->screen == Screen::SpecialFunctions ||
            ui->screen == Screen::OutputSettings || ui->screen == Screen::TimerList ||
            ui->screen == Screen::SwitchWarnings || ui->screen == Screen::PotWarnings ||
            ui->screen == Screen::ControlsList || ui->screen == Screen::TelemetrySensors ||
            ui->screen == Screen::RfFailsafe || ui->screen == Screen::RfFailsafeValue ||
            ui->screen == Screen::GVars || ui->screen == Screen::FlightGVars ||
            ui->screen == Screen::GVarPhaseValue ||
            ui->screen == Screen::FlightTrim || previewPlacement(ui->screen) != PreviewPlacement::None;
        if (ui->isMainView() || ui->screen == Screen::Diagnostics ||
            ui->screen == Screen::TrainerRadio || ui->screen == Screen::TrainerModel ||
            ui->screen == Screen::RfModule || ui->screen == Screen::ModuleVersions ||
            ui->screen == Screen::TelemetryLive || ui->screen == Screen::Statistics ||
            ui->screen == Screen::Outputs || showingBatteryRange || showingLiveSettings ||
            ui->screen == Screen::Calibration || ui->screen == Screen::Afhds) ui->redraw();
      },
      100, this);
}

void V12NativeUI::drawEvent(lv_event_t* event)
{
  auto* ui = static_cast<V12NativeUI*>(lv_event_get_user_data(event));
  if (ui) ui->draw(lv_event_get_draw_ctx(event));
}

void V12NativeUI::destroyEvent(lv_event_t* event)
{
  auto* ui = static_cast<V12NativeUI*>(lv_event_get_user_data(event));
  if (!ui) return;
  ui->closeDashboardScripts();
  if (ui->screen == Screen::Spectrum || ui->screen == Screen::GhostMenu)
    ui->backDeviceTools(true);
  if (ui->screen == Screen::Calibration) ui->closeCalibration();
  current = nullptr;
  lv_timer_del(ui->flightAttitudeTimer);
  lv_timer_del(ui->refreshTimer);
  delete ui;
}

void V12NativeUI::redraw()
{
  const bool liveMonitor = screen == Screen::ControlMonitor || screen == Screen::ChannelMonitor;
  if (controlSelection.screen != screen) controlSelection.values = nullptr;
  if (refreshTimer) lv_timer_set_period(refreshTimer,
      liveMonitor || controlSelection.values ? 20 : v12::mixHistoryIntervalMs);
  if (screen != Screen::ControlMonitor)
    for (auto& trail : controlTrails) trail.clear();
  if ((screen == Screen::Labels || screen == Screen::LabelEntry ||
       screen == Screen::LabelRenameEntry) && !labelModel) {
    screen = previousScreen;
  } else if (screen == Screen::ModelNameEntry &&
             !modelCellManager.getCurrentModel()) {
    screen = previousScreen;
  }
  if (textPanel) {
    if (!isKeyboardScreen(screen) && screen != Screen::ColorPicker) closeTextKeyboard();
    else lv_label_set_text(textStatus, actionMessage.empty() ? "L/R  ROW     HOLD ENTER  SAVE" :
                                                                actionMessage.c_str());
  }
  if ((screen == Screen::ModelActions ||
       (screen == Screen::Confirm && pendingAction != Action::New)) &&
      modelSelection >= static_cast<int>(libraryModels().size())) {
    screen = previousScreen;
  }
  if (screen == Screen::ModelsTable || screen == Screen::ModelsGrid) {
    int last = libraryModels().size();
    selection = std::min(selection, last);
    if (design.active() != v12::Design::Native) {
      const int visible = visibleRows(screen);
      if (screen == Screen::ModelsGrid) {
        const int columns = v12::pagesFor(design.active()).gridColumns;
        const int row = selection / columns;
        scroll = columns * std::clamp(scroll / columns,
            std::max(0, row - visible / columns + 1), row);
      } else {
        scroll = std::clamp(scroll, std::max(0, selection - visible + 1), selection);
      }
    }
  }
  if (screen == Screen::Tools && selection == 3 && !radioTrainerEnabled()) selection = 2;
  if (previewPlacement(screen) == PreviewPlacement::Top) {
    const int count = listItemCount();
    const int visible = visibleRows(screen);
    selection = std::clamp(selection, 0, std::max(0, count - 1));
    scroll = std::clamp(scroll, std::max(0, selection - visible + 1),
                        std::min(selection, std::max(0, count - visible)));
  }
  const int visible = visibleRows(screen);
  if (design.active() == v12::Design::Fusion &&
      (visible == v12::ListMetrics::plainVisible || isChoiceOverlayScreen(screen))) {
    const int count = listItemCount();
    if (selection >= 0 && selection < count) {
      scroll = std::clamp(scroll, std::max(0, selection - visible + 1),
                          std::min(selection, std::max(0, count - visible)));
    }
  }
  const auto page = isInlineOverlayScreen(screen) ? overlayBaseScreen : screen;
  if (screen == Screen::Home && v12::flightAttitudeArea(design.active())) {
    if (flightAttitudeTimer->paused) {
      flightAttitude = v12::readFlightAttitude(design.active());
      lv_timer_resume(flightAttitudeTimer);
    }
  } else {
    lv_timer_pause(flightAttitudeTimer);
  }
  if (page != Screen::Mixes) nextMixSample = mixHistoryCount = 0;
  const auto background = isMainView(page) ? v12::theme.dashboardBackground() : v12::theme.background();
  if (lv_obj_get_style_bg_color(canvas, LV_PART_MAIN).full != background.full)
    lv_obj_set_style_bg_color(canvas, background, LV_PART_MAIN);
  lv_obj_invalidate(canvas);
}

V12NativeUI::PreviewPlacement V12NativeUI::previewPlacement(Screen value)
{
  switch (value) {
    case Screen::MixDetails:
    case Screen::InputDetails:
    case Screen::FlightDetails:
    case Screen::SensorDetails:
    case Screen::TimerDetail:
      return PreviewPlacement::Right;
    case Screen::LogicalDetails:
      return PreviewPlacement::Top;
    default: return PreviewPlacement::None;
  }
}

int V12NativeUI::visibleRows(Screen value) const
{
  using Metrics = v12::ListMetrics;
  const auto layout = design.active();
  if (design.active() != v12::Design::Native) {
    const auto& pages = v12::pagesFor(layout);
    if (value == Screen::ModelsGrid) return pages.gridColumns * pages.gridRows;
    if (value == Screen::ModelsTable) return pages.tableRows;
    if (value == Screen::RadioSettings && design.active() != v12::Design::Fusion &&
        radioPage != v12::RadioPage::Hardware) return 7;
  }
  if (value == Screen::FieldChoice) return Metrics::denseChoiceRows;
  if (value == Screen::FlightModes) {
    const bool fusion = layout == v12::Design::Fusion;
    return ((fusion ? Metrics::contentEnd : 220) - (fusion ? Metrics::tableTop : Metrics::top)) /
           flightModeRowHeight;
  }
  if ((value == Screen::Mixes || value == Screen::Inputs) && layout == v12::Design::Fusion)
    return 1 + (Metrics::contentEnd - 50 - Metrics::height) / Metrics::step;
  if (isChoiceOverlayScreen(value)) return Metrics::choiceRows(layout);
  if (previewPlacement(value) == PreviewPlacement::Top) return v12::PreviewMetrics::visible;
  switch (value) {
    case Screen::ModelBasics: case Screen::ModelSettings:
    case Screen::InputDetails: case Screen::MixDetails:
    case Screen::FlightDetails: case Screen::SensorDetails: case Screen::TimerDetail:
    case Screen::RadioSettings: case Screen::SdBrowser:
    case Screen::UsbJoystick: case Screen::UsbChannel:
    case Screen::TrainerModel: case Screen::TrainerRadio:
    case Screen::Favorites: case Screen::NavigationPicker:
    case Screen::DashboardList: case Screen::DashboardSetup: case Screen::DashboardApps:
    case Screen::ControlsEditor: case Screen::Afhds:
    case Screen::MixerScriptList: case Screen::MixerScriptEdit:
    case Screen::SpecialDetails: case Screen::BuildOptions:
    case Screen::LuaTools: case Screen::FilterLabels: case Screen::Labels:
    case Screen::GVarDetails: case Screen::RfModule: case Screen::TrimSettings:
    case Screen::BitmapPicker: case Screen::SplashPicker:
    case Screen::MixFlightModes: case Screen::InputFlightModes:
      return Metrics::plainRows(layout);
    case Screen::Outputs: case Screen::GVars: case Screen::Curves:
    case Screen::FlightGVars: case Screen::RfFailsafe:
    case Screen::LogicalSwitches: case Screen::SpecialFunctions:
    case Screen::TelemetrySensors: case Screen::TelemetryLive:
    case Screen::SwitchWarnings: case Screen::PotWarnings: case Screen::ControlsList:
    case Screen::ChannelMonitor: case Screen::LogicalMonitor:
      return layout == v12::Design::Fusion ? Metrics::tableVisible : Metrics::visible;
    default:
      return Metrics::visible;
  }
}

bool V12NativeUI::editingValue() const
{
  switch (screen) {
    case Screen::RadioSettings: return radioEditing;
    case Screen::TrainerModel: case Screen::TrainerRadio: return trainerEditing;
    case Screen::DashboardZone: return dashboardEditing;
    case Screen::UsbJoystick: case Screen::UsbChannel: return usbEditing;
    case Screen::ControlsEditor: return controlEditing;
    case Screen::MixerScriptEdit: return mixerScriptEditing;
    case Screen::Palette: return editingColor;
    case Screen::ModelSettings: return modelEditing;
    case Screen::OutputSettings: return outputEditing;
    case Screen::MixDetails: return mixEditing;
    case Screen::InputDetails: return inputEditing;
    case Screen::FlightDetails: return flightEditing;
    case Screen::FlightTrim: return trimEditing;
    case Screen::GVarDetails: return gvarEditing;
    case Screen::GVarPhaseValue: return gvarValueEditing;
    case Screen::CurveDetails: return curveEditing;
    case Screen::CurvePointEdit: return curvePointEditing;
    case Screen::CurveFormula: return formulaCountEditing;
    case Screen::LogicalDetails: return logicalEditing;
    case Screen::SpecialDetails: return specialEditing;
    case Screen::SensorDetails: return sensorEditing;
    case Screen::RfModule: case Screen::Afhds: return rfEditing;
    case Screen::RfFailsafeValue: return rfChannelEditing;
    case Screen::TimerDetail: return editingTimerField;
    default: return false;
  }
}

int V12NativeUI::flightTrimStartRow()
{
  return flightGVarsRow + modelGVEnabled();
}

void V12NativeUI::captureFailsafeOutputs()
{
  setCustomFailsafe(rfModule);
  AUDIO_WARNING1();
  actionMessage = "OUTPUTS CAPTURED";
  storageCheck(true);
}

int V12NativeUI::listItemCount() const
{
  switch (screen) {
    case Screen::CockpitActions: return 7;
    case Screen::Reset: return TIMERS + 2;
    case Screen::LuaTools: return luaToolNames.size();
    case Screen::SdBrowser: return sdItemCount();
    case Screen::SdActions: return sdCommands.size();
    case Screen::ModelBasics: return int(ModelBasicsRow::Count);
    case Screen::RadioSettings: return radioRows.size();
    case Screen::Version: return 2;
    case Screen::BuildOptions: return std::size(options) - 1;
    case Screen::FilterLabels: return modelCellManager.getLabels().size() + 2;
    case Screen::ModelSettings: return v12::modelSection(modelSectionIndex).count;
    case Screen::Outputs:
    case Screen::MixChannelPicker: return MAX_OUTPUT_CHANNELS;
    case Screen::RfFailsafe: return 1 + v12::failsafeChannelCount(rfModule);
    case Screen::NumberSourcePicker: return numberSources.size();
    case Screen::FieldChoice: return fieldChoiceValues.size();
    case Screen::OutputSettings: return v12::modelOutputFieldCount() + 1;
    case Screen::Mixes: return lineListCount(false);
    case Screen::MixDetails: return v12::mixFieldCount() + 4;
    case Screen::MixFlightModes:
    case Screen::InputFlightModes: return MAX_FLIGHT_MODES;
    case Screen::FlightModes: return MAX_FLIGHT_MODES + 1;
    case Screen::MixSourcePicker:
    case Screen::InputSourcePicker: return mixSources.size();
    case Screen::MixSwitchPicker:
    case Screen::InputSwitchPicker:
    case Screen::FlightSwitchPicker:
    case Screen::TimerSwitchPicker: return timerSwitches.size();
    case Screen::Inputs: return lineListCount(true);
    case Screen::InputDetails: return v12::inputFieldCount() + 5;
    case Screen::InputChannelPicker: return MAX_INPUTS;
    case Screen::MixActions: return std::size(lineActionNames);
    case Screen::InputActions: return int(LineAction::Delete) + 1;
    case Screen::FlightDetails: return flightTrimStartRow() + keysGetMaxTrims();
    case Screen::FlightTrim: return isTrimLatching(flightIndex, trimIndex) ? 1 : 2;
    case Screen::FlightTrimModePicker: return trimModes.size();
    case Screen::GVars: case Screen::FlightGVars: return MAX_GVARS;
    case Screen::GVarDetails: return 6 + MAX_FLIGHT_MODES;
    case Screen::GVarReferencePicker: return MAX_FLIGHT_MODES - 1;
    case Screen::Curves: return MAX_CURVES;
    case Screen::CurvePresetPicker: return 7;
    case Screen::LogicalSwitches: return MAX_LOGICAL_SWITCHES;
    case Screen::LogicalDetails: return v12::logicalFieldCount(logicalIndex);
    case Screen::LogicalChoicePicker: return logicalChoices.size();
    case Screen::SwitchWarnings: return preflightSwitches.size();
    case Screen::PotWarnings: return preflightPots.size() + 1;
    case Screen::SpecialFunctions: return MAX_SPECIAL_FUNCTIONS;
    case Screen::SpecialDetails:
      return v12::specialFields({specialIndex, globalFunctions}).size();
    case Screen::SpecialPicker: return specialChoices.size();
    case Screen::SpecialFilePicker: return specialFiles.size() + 1;
    case Screen::SpecialActions: return 5;
    case Screen::TelemetryLive: return telemetrySlots.size() + 1;
    case Screen::TelemetrySensors: return telemetrySlots.size() + 3;
    case Screen::SensorDetails: return v12::sensorFields(sensorIndex).size() + 1;
    case Screen::SensorPicker: return sensorChoices.size();
    case Screen::RfModule: return v12::rfFields(rfModule).size();
    case Screen::RfPicker: return rfChoices.size();
    case Screen::TimerDetail: return 9;
    case Screen::TrimSettings: return 4 + v12::modelCenterBeeps().size();
    case Screen::Labels: return modelCellManager.getLabels().size() + 1;
    case Screen::BitmapPicker: case Screen::SplashPicker: return bitmapFiles.size() + 1;
    case Screen::NewModelSources: return templateFolders.size() + 1;
    case Screen::TemplateFiles: return templateFiles.size();
    default: return -1;
  }
}

void V12NativeUI::changeSection(int direction)
{
  if (editingValue()) return;
  if (screen == Screen::Menu) {
    moveSystemMenu(direction, true);
  } else if (screen == Screen::Diagnostics) {
    if (diagnosticKeyTest) return;
    moveDiagnostics(direction);
    return;
  } else if (screen == Screen::RadioClock) {
    selection = std::clamp(selection + direction, 0, int(ClockField::Save));
  } else if (screen == Screen::RadioSettings &&
             !(systemTab == SystemTab::Radio && atSystemDestination())) {
    const int count = static_cast<int>(v12::RadioPage::Count);
    const int target = (static_cast<int>(radioPage) + direction + count) % count;
    openRadioPage(static_cast<v12::RadioPage>(target));
  } else if ((screen == Screen::Inputs && linePlacementPending(true)) ||
             (screen == Screen::Mixes && linePlacementPending(false))) {
    changePlacementSide(direction);
  } else if (screen == Screen::TimerTimeEdit) {
    timerTimeField = std::clamp(timerTimeField + direction, 0, 2);
  } else if (screen == Screen::CurvePointEdit) {
    curvePointIndex = std::clamp(curvePointIndex + direction, 0, curvePointCount() - 1);
    if (!curvePointXEditable()) selection = 1;
  } else if (screen == Screen::Locator || screen == Screen::Spectrum) {
    moveDeviceTools(direction, true);
  } else if (isMainView()) {
    changeMainView(direction);
  } else if (!moveModelBasicsPage(direction) && !moveSystemDestination(direction)) {
    return;
  }
  redraw();
}

void V12NativeUI::move(int direction)
{
  if (onSdThemePage()) {
    moveSdTheme(direction);
    redraw();
    return;
  }
  if (screen == Screen::Diagnostics) return;
  if (screen == Screen::Menu) {
    moveSystemMenu(direction, false);
    redraw();
    return;
  }
  if ((screen == Screen::Mixes || screen == Screen::Inputs) &&
      linePlacementPending(screen == Screen::Inputs)) {
    selectPlacementTarget(v12::wrapListIndex(linePlacement.target + direction,
                                        linePlacement.targets.size()));
    redraw();
    return;
  }
  if (moveNavigation(direction)) {
    redraw();
    return;
  }
#if defined(AFHDS3)
  if (screen == Screen::Afhds) {
    moveAfhds(direction);
    redraw();
    return;
  }
#endif
#if defined(LUA_MODEL_SCRIPTS)
  if (moveMixerScripts(direction)) {
    redraw();
    return;
  }
#endif
  if (moveDeviceTools(direction)) {
    redraw();
    return;
  }
  if (moveControls(direction)) {
    redraw();
    return;
  }
#if defined(USBJ_EX)
  if (moveUsbJoystick(direction)) {
    redraw();
    return;
  }
#endif
  if (moveDashboard(direction)) {
    redraw();
    return;
  }
  const int pageSize = visibleRows(screen);
  const auto navigateList = [&](int count, int& offset) {
    v12::ListCursor cursor(selection, offset, count, pageSize);
    cursor.move(direction);
  };
  if (screen == Screen::Tools) {
    selection = v12::wrapListIndex(selection + direction, 8);
    if (selection == 3 && !radioTrainerEnabled()) selection += direction;
  } else if (screen == Screen::TrainerModel || screen == Screen::TrainerRadio) {
    moveTrainer(direction);
  } else if (screen == Screen::SdPreview) {
    const int lines = previewLines.size();
    scroll = v12::wrapListIndex(scroll + direction, std::max(1, lines - pageSize + 1));
  } else if (screen == Screen::RadioSettings) {
    if (radioEditing) {
      const auto& field = *radioRows[selection].field;
      int value = radioDraftValue + direction * field.step;
      while (value >= field.minimum && value <= field.maximum && field.available &&
             !field.available(value)) value += direction * field.step;
      if (value >= field.minimum && value <= field.maximum) radioDraftValue = value;
    } else {
      moveRadioCursor(direction);
    }
  } else if (screen == Screen::RadioClock) {
    if (selection < int(ClockField::Save)) {
      constexpr int minimum[] = {v12::radioClockMinYear, 1, 1, 0, 0, 0};
      const int maximum[] = {v12::radioClockMaxYear, 12,
          v12::radioClockDays(clockParts[0], clockParts[1]), 23, 59, 59};
      int& part = clockParts[selection];
      if (selection == int(ClockField::Year)) {
        part = std::clamp(part + direction, minimum[selection], maximum[selection]);
      } else {
        const int range = maximum[selection] - minimum[selection] + 1;
        part = minimum[selection] + (part - minimum[selection] + direction + range) % range;
      }
      clockParts[2] = std::min(clockParts[2], v12::radioClockDays(clockParts[0], clockParts[1]));
    }
  } else if (screen == Screen::Palette) {
    constexpr int firstColor = int(AppearanceRow::FirstColor);
    if (editingColor) {
      const int index = selection - firstColor;
      const int property = index % appearancePropertyCount;
      const auto& color = appearanceColors[index / appearancePropertyCount];
      auto& value = v12::theme.*color.values[property];
      const int step = colorWheelStep(direction);
      const int maximum = property == int(ColorProperty::Hue) ? 359 : 100;
      value = std::clamp(value + direction * step, 0, maximum);
    } else {
      selection = v12::wrapListIndex(selection + direction, appearanceSdThemes + 1);
    }
  } else if (screen == Screen::DesignPicker) {
    selection = v12::wrapListIndex(selection + direction, int(v12::Design::Count));
  } else if (screen == Screen::ModelActions) {
    selection = v12::wrapListIndex(selection + direction, 5);
  } else if (screen == Screen::LibraryOptions) {
    selection = v12::wrapListIndex(selection + direction, 4);
  } else if (screen == Screen::LabelActions) {
    selection = v12::wrapListIndex(selection + direction, 5);
  } else if (screen == Screen::LabelDeleteConfirm) {
    selection = v12::wrapListIndex(selection + direction, 2);
  } else if (screen == Screen::ModelSettings) {
    const auto& section = v12::modelSection(modelSectionIndex);
    if (modelEditing) {
      const auto& field = section.fields[selection];
      int value = field.read() + direction * field.step;
      while (value >= field.minimum && value <= field.maximum &&
             field.available && !field.available(value))
        value += direction * field.step;
      if (value >= field.minimum && value <= field.maximum)
        field.write(value);
    } else {
      navigateList(listItemCount(), scroll);
    }
  } else if (screen == Screen::OutputSettings) {
    if (outputEditing) {
      const auto& field = v12::modelOutputField(selection - 1);
      int low = field.lowerBound ? field.lowerBound(outputIndex) : field.minimum;
      int high = field.upperBound ? field.upperBound(outputIndex) : field.maximum;
      int value = std::clamp(field.read(outputIndex) + direction * field.step,
                             low, high);
      field.write(outputIndex, value);
    } else {
      navigateList(listItemCount(), scroll);
    }
  } else if (screen == Screen::OutputActions) {
    selection = v12::wrapListIndex(selection + direction, int(std::size(outputActions)));
  } else if (screen == Screen::MixDetails) {
    if (mixEditing) {
      const auto& field = v12::mixField(selection - 3);
      int low = field.lowerBound ? field.lowerBound(mixIndex) : field.minimum;
      int high = field.upperBound ? field.upperBound(mixIndex) : field.maximum;
      int value = std::clamp(field.read(mixIndex) + direction * field.step,
                             low, high);
      field.write(mixIndex, value);
    } else {
      navigateList(listItemCount(), scroll);
    }
  } else if (screen == Screen::MixDeleteConfirm) {
    selection = v12::wrapListIndex(selection + direction, 2);
  } else if (screen == Screen::InputDetails) {
    if (inputEditing) {
      const auto& field = v12::inputField(selection - 4);
      int low = field.lowerBound ? field.lowerBound(inputIndex) : field.minimum;
      int high = field.upperBound ? field.upperBound(inputIndex) : field.maximum;
      int value = std::clamp(field.read(inputIndex) + direction * field.step,
                             low, high);
      field.write(inputIndex, value);
    } else {
      navigateList(listItemCount(), scroll);
    }
  } else if (screen == Screen::InputDeleteConfirm) {
    selection = v12::wrapListIndex(selection + direction, 2);
  } else if (screen == Screen::FlightDetails) {
    if (flightEditing) {
      const auto& field = v12::flightField(selection - 2);
      int value = std::clamp(field.read(flightIndex) + direction * field.step,
                             field.minimum, field.maximum);
      field.write(flightIndex, value);
    } else {
      navigateList(listItemCount(), scroll);
    }
  } else if (screen == Screen::FlightTrim) {
    if (trimEditing) {
      auto& trim = g_model.flightModeData[flightIndex].trim[trimIndex];
      int limit = g_model.extendedTrims ? TRIM_EXTENDED_MAX : TRIM_MAX;
      trim.value = std::clamp<int>(trim.value + direction, -limit, limit);
      storageDirty(EE_MODEL);
    } else {
      selection = v12::wrapListIndex(selection + direction, listItemCount());
    }
  } else if (screen == Screen::GVarActions) {
    selection = v12::wrapListIndex(selection + direction, int(std::size(gvarActions)));
  } else if (screen == Screen::GVarDetails) {
    if (gvarEditing) {
      const auto& field = v12::gvarField(selection - 1);
      int low = field.lowerBound ? field.lowerBound(gvarIndex) : field.minimum;
      int high = field.upperBound ? field.upperBound(gvarIndex) : field.maximum;
      int value = std::clamp(field.read(gvarIndex) + direction * field.step,
                             low, high);
      field.write(gvarIndex, value);
    } else {
      navigateList(listItemCount(), scroll);
    }
  } else if (screen == Screen::GVarPhaseValue) {
    if (gvarValueEditing) {
      int value = g_model.flightModeData[gvarPhaseIndex].gvars[gvarIndex];
      const auto& variable = g_model.gvars[gvarIndex];
      int low = GVAR_MIN + variable.min;
      int high = GVAR_MAX - variable.max;
      value = std::clamp<int>(value + direction, low, high);
      g_model.flightModeData[gvarPhaseIndex].gvars[gvarIndex] = value;
      storageDirty(EE_MODEL);
    } else {
      selection = v12::wrapListIndex(selection + direction, 2);
    }
  } else if (screen == Screen::CurveDetails) {
    if (curveEditing) {
      curveDraftCount = std::clamp(curveDraftCount + direction, 2, MAX_POINTS_PER_CURVE);
    } else {
      selection = v12::wrapListIndex(selection + direction, int(CurveRow::Count));
    }
    actionMessage.clear();
  } else if (screen == Screen::CurveFormula) {
    moveCurveFormula(direction);
  } else if (screen == Screen::CurvePointEdit) {
    if (curvePointEditing) {
      int count = curvePointCount();
      int8_t* points = curveAddress(curveIndex);
      if (selection == 0) {
        if (curvePointXEditable()) {
          int previous = curvePointIndex == 1 ? -100 :
                         points[count + curvePointIndex - 2];
          int next = curvePointIndex == count - 2 ? 100 :
                     points[count + curvePointIndex];
          if (previous + 1 <= next - 1) {
            points[count + curvePointIndex - 1] =
                std::clamp<int>(points[count + curvePointIndex - 1] + direction,
                                previous + 1, next - 1);
            storageDirty(EE_MODEL);
          }
        }
      } else {
        points[curvePointIndex] = std::clamp<int>(
            points[curvePointIndex] + direction, -100, 100);
        storageDirty(EE_MODEL);
      }
    } else {
      selection = curvePointXEditable() ? v12::wrapListIndex(selection + direction, 2) : 1;
    }
  } else if (screen == Screen::CurveActions) {
    selection = v12::wrapListIndex(selection + direction, 3);
  } else if (screen == Screen::CurveClearConfirm) {
    selection = v12::wrapListIndex(selection + direction, 2);
  } else if (screen == Screen::LogicalDetails) {
    if (logicalEditing) {
      auto field = v12::logicalField(logicalIndex, selection);
      v12::logicalWrite(logicalIndex, field.key,
          std::clamp(v12::logicalRead(logicalIndex, field.key) + direction,
                     field.minimum, field.maximum));
    } else {
      navigateList(listItemCount(), scroll);
    }
  } else if (screen == Screen::LogicalActions) {
    selection = v12::wrapListIndex(selection + direction, 3);
  } else if (screen == Screen::LogicalClearConfirm) {
    selection = v12::wrapListIndex(selection + direction, 2);
  } else if (screen == Screen::SpecialDetails) {
    auto fields = v12::specialFields({specialIndex, globalFunctions});
    if (specialEditing) {
      auto field = fields[selection];
      v12::specialWrite({specialIndex, globalFunctions}, field.key,
          std::clamp(v12::specialRead({specialIndex, globalFunctions}, field.key) + direction,
                     field.minimum, field.maximum));
    } else {
      navigateList(fields.size(), scroll);
    }
  } else if (screen == Screen::SpecialClearConfirm) {
    selection = v12::wrapListIndex(selection + direction, 2);
  } else if (screen == Screen::SensorDetails) {
    auto fields = v12::sensorFields(sensorIndex);
    if (sensorEditing) {
      auto field = fields[selection - 1];
      v12::sensorWrite(sensorIndex, field.key,
          std::clamp(v12::sensorRead(sensorIndex, field.key) + direction,
                     field.minimum, field.maximum));
    } else {
      navigateList(fields.size() + 1, scroll);
    }
  } else if (screen == Screen::SensorActions ||
             screen == Screen::SensorDeleteConfirm) {
    selection = v12::wrapListIndex(selection + direction, 2);
  } else if (screen == Screen::RfModule) {
    auto fields = v12::rfFields(rfModule);
    if (selection >= static_cast<int>(fields.size())) selection = fields.size() - 1;
    if (rfEditing) {
      auto field = fields[selection];
      int low = field.minimum;
      int high = field.maximum;
      if (field.key == v12::RfKey::FirstChannel)
        high = MAX_OUTPUT_CHANNELS - sentModuleChannels(rfModule) + 1;
      if (field.key == v12::RfKey::LastChannel) {
        low = g_model.moduleData[rfModule].channelsStart +
              minModuleChannels(rfModule);
        high = std::min<int>(MAX_OUTPUT_CHANNELS,
              g_model.moduleData[rfModule].channelsStart +
              maxModuleChannels(rfModule));
      }
      v12::rfWrite(rfModule, field.key,
                   std::clamp(v12::rfRead(rfModule, field.key) + direction,
                              low, high));
    } else {
      navigateList(fields.size(), scroll);
    }
  } else if (screen == Screen::RfFailsafeValue) {
    if (rfChannelEditing) {
      const int limit = g_model.extendedLimits ? LIMIT_EXT_PERCENT * 10 : LIMIT_STD_PERCENT * 10;
      v12::failsafeChannelSet(rfChannel,
          std::clamp(calcRESXto1000(g_model.failsafeChannels[rfChannel]) + direction,
                     -limit, limit));
    } else {
      selection = v12::wrapListIndex(selection + direction, 3);
    }
  } else if (screen == Screen::TimerList) {
    selection = v12::wrapListIndex(selection + direction, MAX_TIMERS);
  } else if (screen == Screen::TimerDetail) {
    if (editingTimerField) {
      g_model.timers[timerIndex].showElapsed = direction > 0;
      storageDirty(EE_MODEL);
    } else {
      navigateList(listItemCount(), scroll);
    }
  } else if (screen == Screen::TimerTimeEdit) {
    int old = timerTimeParts[timerTimeField];
    int maximum = timerTimeField == 0 ?
        std::min<int>(TIMER_MAX, (1 << 22) - 1) / 3600 : 59;
    timerTimeParts[timerTimeField] =
        std::clamp(old + direction, 0, maximum);
    int total = timerTimeParts[0] * 3600 + timerTimeParts[1] * 60 +
                timerTimeParts[2];
    if (total > std::min<int>(TIMER_MAX, (1 << 22) - 1))
      timerTimeParts[timerTimeField] = old;
  } else if (screen == Screen::SortModels) {
    selection = v12::wrapListIndex(selection + direction, 4);
  } else if (screen == Screen::Confirm || screen == Screen::TrimResetConfirm) {
    selection = v12::wrapListIndex(selection + direction, 2);
  } else if (screen == Screen::ModelsTable || screen == Screen::ModelsGrid) {
    const int count = libraryModels().size() + 1;
    navigateList(count, scroll);
  } else if (const int count = listItemCount(); count >= 0) {
    navigateList(count, scroll);
  }
  redraw();
}

void V12NativeUI::openModels()
{
  designModelFiles = {};
  designFileCursor = 0;
  const bool grid = design.active() == v12::Design::Native ?
                    g_eeGeneral.modelSelectLayout < 2 : design.libraryGrid();
  screen = grid ? Screen::ModelsGrid : Screen::ModelsTable;
  auto models = libraryModels();
  auto position = std::find(models.begin(), models.end(),
                            modelCellManager.getCurrentModel());
  selection = position == models.end() ? 0 : position - models.begin();
  scroll = std::max(0, selection - 5);
}

void V12NativeUI::selectLibraryModel()
{
  const auto models = libraryModels();
  if (modelSelection >= int(models.size())) return;
  pendingAction = Action::Select;
  if (models[modelSelection] != modelCellManager.getCurrentModel() &&
      TELEMETRY_STREAMING() && !g_eeGeneral.disableRssiPoweroffAlarm) {
    AUDIO_ERROR_MESSAGE(AU_MODEL_STILL_POWERED);
    screen = Screen::Confirm;
    selection = 0;
  } else {
    performAction();
  }
}

void V12NativeUI::performAction()
{
  if (pendingAction == Action::New) {
    createNewModel();
    return;
  }
  auto models = libraryModels();
  if (modelSelection >= static_cast<int>(models.size())) return;
  ModelCell* model = models[modelSelection];
  if (pendingAction == Action::Select) {
    if (model != modelCellManager.getCurrentModel()) {
      if (TELEMETRY_STREAMING() && !g_eeGeneral.disableRssiPoweroffAlarm) {
        AUDIO_ERROR_MESSAGE(AU_MODEL_STILL_POWERED);
        return;
      }
      storageFlushCurrentModel();
      storageCheck(true);
      memcpy(g_eeGeneral.currModelFilename, model->modelFilename,
             LEN_MODEL_FILENAME);
      loadModel(g_eeGeneral.currModelFilename, true);
      modelCellManager.setCurrentModel(model);
      storageDirty(EE_GENERAL);
      storageCheck(true);
    }
    screen = Screen::Home;
    actionMessage.clear();
  } else if (pendingAction == Action::Duplicate) {
    storageFlushCurrentModel();
    storageCheck(true);
    char filename[LEN_MODEL_FILENAME + 1];
    memcpy(filename, model->modelFilename, sizeof(filename));
    if (findNextFileIndex(filename, LEN_MODEL_FILENAME, MODELS_PATH)) {
      if (sdCopyFile(model->modelFilename, MODELS_PATH, filename,
                     MODELS_PATH)) {
        actionMessage = "COPY FAILED";
        screen = Screen::ModelActions;
        selection = 1;
      } else {
        auto* copy = modelCellManager.addModel(filename, true, model);
        copy->setUniqueName();
        copy->updateModelFile();
        auto updated = libraryModels();
        auto position = std::find(updated.begin(), updated.end(), copy);
        selection = position == updated.end() ? 0 : position - updated.begin();
        screen = previousScreen;
      }
    } else {
      actionMessage = "NO FREE MODEL SLOT";
      screen = Screen::ModelActions;
      selection = 1;
    }
  } else if (pendingAction == Action::Delete &&
             model != modelCellManager.getCurrentModel()) {
    if (modelCellManager.removeModel(model)) {
      // The backend removes the pointer before moving its file. Keep the
      // library intact if that move fails.
      modelCellManager.push_back(model);
      actionMessage = "DELETE FAILED";
      screen = Screen::ModelActions;
      selection = 4;
    } else {
      auto updated = libraryModels();
      selection = std::min<int>(modelSelection,
                                std::max<int>(0, updated.size() - 1));
      screen = previousScreen;
    }
  } else if (pendingAction == Action::SaveTemplate) {
    saveModelTemplate(model);
    screen = Screen::ModelActions;
    selection = 3;
  }
  pendingAction = Action::None;
  redraw();
}

bool V12NativeUI::lineActionEnabled(bool input, LineAction action) const
{
  return action >= LineAction::Move ||
         (input ? v12::inputLineCount() < MAX_EXPOS : getMixCount() < MAX_MIXERS);
}

bool V12NativeUI::linePlacementPending(bool input) const
{
  const int count = input ? v12::inputLineCount() : getMixCount();
  return linePlacement.edit != LineEdit::None && linePlacement.input == input &&
         linePlacement.model == g_eeGeneral.currModelFilename &&
         linePlacement.source >= 0 && linePlacement.source < count &&
         !linePlacement.targets.empty() &&
         lineActionEnabled(input, linePlacement.edit == LineEdit::Move ? LineAction::Move
                                                                         : LineAction::Copy);
}

int V12NativeUI::lineListCount(bool input) const
{
  if (linePlacementPending(input)) return linePlacement.rows.size();
  return (input ? v12::inputLineCount() : getMixCount()) + 1;
}

void V12NativeUI::beginLinePlacement(bool input, LineEdit edit, int source, bool after)
{
  auto& draft = linePlacement;
  draft = {};
  draft.edit = edit;
  draft.input = input;
  draft.source = source;
  draft.sourceScroll = overlayBaseScroll;
  draft.model = g_eeGeneral.currModelFilename;
  const int count = input ? v12::inputLineCount() : getMixCount();
  const int channels = input ? MAX_INPUTS : MAX_OUTPUT_CHANNELS;
  const auto channelAt = [input](int line) {
    return input ? expoAddress(line)->chn : mixAddress(line)->destCh;
  };

  // Insertion slots belong to a channel even when two channels share an array index.
  int line = 0;
  for (int channel = 0; channel < channels; ++channel) {
    const int first = line;
    while (line < count && channelAt(line) == channel) {
      draft.targets.push_back({int(draft.rows.size()), line, false});
      draft.rows.push_back({channel, line++});
    }
    if (line == first) {
      draft.targets.push_back({int(draft.rows.size()), line, false});
      draft.rows.push_back({channel, -1});
    } else {
      draft.targets.push_back({int(draft.rows.size()) - 1, line, true});
    }
  }
  const int insertion = source + after;
  const int channel = channelAt(source);
  const auto target = std::find_if(draft.targets.begin(), draft.targets.end(), [&](const auto& slot) {
    return slot.insertion == insertion && draft.rows[slot.row].channel == channel;
  });
  if (target == draft.targets.end()) {
    showLineList(input, source, draft.sourceScroll);
    draft = {};
    actionMessage = "PLACEMENT UNAVAILABLE";
    return;
  }
  const int index = target - draft.targets.begin();
  screen = input ? Screen::Inputs : Screen::Mixes;
  scroll = std::max(0, target->row - (source - draft.sourceScroll));
  selectPlacementTarget(index);
}

void V12NativeUI::selectPlacementTarget(int target)
{
  auto& draft = linePlacement;
  draft.target = std::clamp(target, 0, int(draft.targets.size()) - 1);
  selection = draft.targets[draft.target].row;
  v12::ListCursor(selection, scroll, draft.rows.size(), visibleRows(screen)).move(0);
}

void V12NativeUI::changePlacementSide(int direction)
{
  const auto& draft = linePlacement;
  const int next = draft.target + direction;
  if (next >= 0 && next < int(draft.targets.size()) &&
      draft.rows[draft.targets[next].row].channel == draft.rows[selection].channel)
    selectPlacementTarget(next);
}

void V12NativeUI::commitLinePlacement(bool input)
{
  const auto target = linePlacement.targets[linePlacement.target];
  const int channel = linePlacement.rows[target.row].channel;
  placeLine(input, target.insertion, channel, linePlacement.sourceScroll);
}

void V12NativeUI::showLineList(bool input, int row, int offset)
{
  screen = input ? Screen::Inputs : Screen::Mixes;
  selection = std::clamp(row, 0, input ? v12::inputLineCount() : int(getMixCount()));
  scroll = std::clamp(offset, std::max(0, selection - v12::ListMetrics::visible + 1), selection);
}

void V12NativeUI::openLineActions(bool input)
{
  overlayBaseScreen = screen;
  overlayBaseSelection = selection;
  overlayBaseScroll = scroll;
  if (input) {
    inputIndex = selection;
    screen = Screen::InputActions;
  } else {
    mixIndex = selection;
    screen = Screen::MixActions;
  }
  selection = scroll = 0;
  actionMessage.clear();
}

void V12NativeUI::placeLine(bool input, int target, int channel, int offset)
{
  const auto edit = linePlacement.edit;
  const int source = linePlacement.source;
  if (!linePlacementPending(input)) {
    linePlacement = {};
    actionMessage = "PLACEMENT UNAVAILABLE";
    showLineList(input, target, offset);
    return;
  }
  const int sourceChannel = input ? expoAddress(source)->chn : mixAddress(source)->destCh;
  if (edit == LineEdit::Move && sourceChannel == channel &&
      (target == source || target == source + 1)) {
    linePlacement = {};
    actionMessage = "POSITION UNCHANGED";
    showLineList(input, source, offset);
    return;
  }

  if (edit == LineEdit::Move) {
    if (source < target) --target;
    if (input) v12::moveInputLine(source, target, channel);
    else v12::moveMixLine(source, target, channel);
  } else if (edit == LineEdit::Insert) {
    if (input) v12::insertInputLine(target, channel);
    else insertMix(target, channel);
  } else {
    if (input) v12::copyInputLine(source, target, channel);
    else copyMix(source, target, channel);
  }

  linePlacement = {};
  storageCheck(true);
  actionMessage = edit == LineEdit::Move ? "MOVED" :
                  edit == LineEdit::Insert ? "INSERTED" : "COPIED";
  showLineList(input, target, offset);
}

void V12NativeUI::activateLineAction(bool input)
{
  const auto action = static_cast<LineAction>(selection);
  if (!lineActionEnabled(input, action)) {
    actionMessage = "NO FREE SLOT";
    return;
  }
  int& index = input ? inputIndex : mixIndex;
  actionMessage.clear();
  switch (action) {
    case LineAction::Duplicate:
    case LineAction::Copy:
    case LineAction::Move:
    case LineAction::InsertBefore:
    case LineAction::InsertAfter:
      beginLinePlacement(input, action == LineAction::Move ? LineEdit::Move :
                         action == LineAction::InsertBefore || action == LineAction::InsertAfter ?
                         LineEdit::Insert : LineEdit::Copy, index,
                         action == LineAction::Duplicate || action == LineAction::InsertAfter);
      return;
    case LineAction::Delete:
      screen = input ? Screen::InputDeleteConfirm : Screen::MixDeleteConfirm;
      selection = 0;
      return;
    case LineAction::MoveUp:
    case LineAction::MoveDown:
      index = moveMix(index, action == LineAction::MoveUp);
      storageCheck(true);
      break;
    case LineAction::ToggleMonitors:
      showMixMonitors = !showMixMonitors;
      break;
  }
  showLineList(input, index, overlayBaseScroll);
}

void V12NativeUI::activate()
{
  if (onSdThemePage()) {
    activateSdTheme();
    redraw();
    return;
  }
  if (activateNavigation()) {
    redraw();
    return;
  }
#if defined(LUA_MODEL_SCRIPTS)
  if (activateMixerScripts()) {
    redraw();
    return;
  }
#endif
  if (activateDeviceTools()) {
    redraw();
    return;
  }
  if (activateControls()) {
    redraw();
    return;
  }
#if defined(USBJ_EX)
  if (activateUsbJoystick()) {
    redraw();
    return;
  }
#endif
  if (activateDashboard()) {
    redraw();
    return;
  }
  if (screen == Screen::Home) {
    openSystemMenu();
  } else if (screen == Screen::Menu) {
    activateSystemMenu();
  } else if (screen == Screen::Tools) {
    if (selection == 0) {
      openDiagnostics();
    } else if (selection == 1) {
      sdPath = "/";
      scanSdDirectory();
      screen = Screen::SdBrowser;
      selection = 0;
      scroll = 0;
    } else if (selection == 2) {
      openCalibration(false);
    } else if (selection == 3) {
      openTrainer(false);
    } else if (selection == 4) {
      openLuaTools(false);
    } else if (selection == 5) {
      screen = Screen::Statistics;
    } else if (selection == 6) {
      screen = Screen::DeviceTools;
      selection = scroll = 0;
    } else {
      screen = Screen::Version;
      selection = scroll = 0;
    }
  } else if (screen == Screen::Version) {
    screen = selection == 0 ? Screen::ModuleVersions : Screen::BuildOptions;
    selection = scroll = 0;
  } else if (screen == Screen::CockpitActions) {
    if (selection == 0) {
      openDashboardSetup(true);
      dashboardOrigin = Screen::Home;
    } else if (selection == 1) {
      screen = Screen::ChannelMonitor;
      selection = scroll = 0;
    } else if (selection == 2) {
      screen = Screen::LogicalMonitor;
      selection = scroll = 0;
    } else if (selection == 3) {
      if (modelHasNotes()) readModelNotes(true);
      else actionMessage = "NO MODEL NOTES";
    } else if (selection == 4) {
      screen = Screen::Reset;
      selection = scroll = 0;
    } else {
      screen = selection == 5 ? Screen::Favorites : Screen::KeyShortcuts;
      selection = scroll = 0;
    }
  } else if (screen == Screen::Reset) {
    if (selection == 0) flightReset();
    else if (selection <= TIMERS) timerReset(selection - 1);
    else telemetryReset();
    actionMessage = "RESET COMPLETE";
  } else if (screen == Screen::Calibration) {
    advanceCalibration();
  } else if (screen == Screen::Diagnostics) {
    activateDiagnostics();
  } else if (screen == Screen::TrainerModel || screen == Screen::TrainerRadio) {
    activateTrainer();
  } else if (screen == Screen::LuaTools) {
    runLuaToolAtSelection();
  } else if (screen == Screen::Statistics) {
    if (v12::confirm("RESET STATISTICS", "Reset session and transmitter statistics?", true, {})) {
      g_eeGeneral.globalTimer = 0;
      sessionTimer = 0;
      RESET_THR_TRACE();
      storageDirty(EE_GENERAL);
      storageCheck(true);
    }
  } else if (screen == Screen::SdBrowser) {
    openSdEntry();
  } else if (screen == Screen::SdActions) {
    applySdAction();
  } else if (screen == Screen::SdNameEntry) {
    saveSdName();
  } else if (screen == Screen::RadioSettings) {
    activateRadioRow();
  } else if (screen == Screen::RadioClock) {
    if (selection == int(ClockField::Save))
      closeRadioClock(true);
    else
      ++selection;
  } else if (screen == Screen::Palette) {
    if (selection == int(AppearanceRow::Layout)) {
      selection = int(design.active());
      screen = Screen::DesignPicker;
    } else if (selection == int(AppearanceRow::Mode)) {
      v12::theme.toggleMode();
      paletteSaveError = !v12::theme.save();
    } else if (selection == appearanceDashboardHeader) {
      using Header = v12::DashboardHeader;
      openFieldChoice("Dashboard top bar", int(v12::theme.dashboardHeader), 0,
                      int(Header::Count) - 1,
                      [](int value) { return v12::dashboardHeaderChoices[value]; },
                      [this](int value) {
                        v12::theme.dashboardHeader = static_cast<Header>(value);
                        paletteSaveError = !v12::theme.save();
                      });
    } else if (selection == appearanceSplashScreen) {
      openSplashPicker();
    } else if (selection == appearanceSdThemes) {
      openSdThemes();
    } else {
      editingColor = !editingColor;
      if (editingColor)
        colorWheel = {};
      else
        paletteSaveError = !v12::theme.save();
    }
  } else if (screen == Screen::DesignPicker) {
    paletteSaveError = !design.choose(static_cast<v12::Design>(selection));
    screen = Screen::Palette;
    selection = 0;
  } else if (screen == Screen::LibraryOptions) {
    if (selection == 0) {
      const bool grid = previousScreen == Screen::ModelsTable;
      previousScreen = grid ? Screen::ModelsGrid : Screen::ModelsTable;
      if (design.active() == v12::Design::Native) {
        g_eeGeneral.modelSelectLayout = grid ? 1 : 3;
        storageDirty(EE_GENERAL);
        storageCheck(true);
      } else {
        paletteSaveError = !design.setLibraryGrid(grid);
      }
      back();
    } else if (selection == 1) {
      openSort();
    } else if (selection == 2) {
      screen = Screen::FilterLabels;
      selection = scroll = 0;
    } else {
      screen = Screen::LibraryLabelEntry;
      editBuffer.clear();
      actionMessage.clear();
    }
  } else if (screen == Screen::FilterLabels) {
    const auto& labels = modelCellManager.getLabels();
    if (selection == 0) {
      libraryUseLabelFilters = false;
      unlabeledFilter = false;
      setFilterNames({});
    } else if (selection == static_cast<int>(labels.size()) + 1) {
      libraryUseLabelFilters = false;
      setFilterNames({});
      unlabeledFilter = true;
    } else {
      auto names = libraryUseLabelFilters ? activeFilterNames() : std::vector<std::string>{};
      unlabeledFilter = false;
      const auto& name = labels[selection - 1];
      auto position = std::find(names.begin(), names.end(), name);
      if (position == names.end()) {
        if (g_eeGeneral.labelSingleSelect) names.clear();
        names.push_back(name);
      } else {
        names.erase(position);
      }
      libraryUseLabelFilters = !names.empty();
      setFilterNames(names);
    }
  } else if (screen == Screen::LabelActions) {
    if (selection == 0) {
      editBuffer = selectedLabel;
      screen = Screen::LabelRenameEntry;
      selection = 0;
      actionMessage.clear();
    } else if (selection == 1) {
      screen = Screen::LabelDeleteConfirm;
      selection = 0;
    } else if (selection == 2 || selection == 3) {
      int index = modelCellManager.getIndexByLabel(selectedLabel);
      const int direction = selection == 2 ? -1 : 1;
      const int target = index + direction;
      if (index >= 0 && target >= 0 && target < int(modelCellManager.getLabels().size())) {
        auto filters = activeFilterNames();
        modelCellManager.moveLabelUp(std::max(index, target));
        setFilterNames(filters);
        screen = Screen::Labels;
        selection = target;
        scroll = std::max(0, selection - 7);
      }
    } else {
      screen = Screen::Labels;
      selection = std::max(0, modelCellManager.getIndexByLabel(selectedLabel));
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::LabelDeleteConfirm) {
    if (selection == 1) {
      auto filters = activeFilterNames();
      filters.erase(std::remove(filters.begin(), filters.end(), selectedLabel),
                    filters.end());
      int index = modelCellManager.getIndexByLabel(selectedLabel);
      modelCellManager.removeLabel(selectedLabel);
      setFilterNames(filters);
      screen = Screen::Labels;
      selection = std::clamp(index, 0,
          static_cast<int>(modelCellManager.getLabels().size()));
      scroll = std::max(0, selection - 7);
      actionMessage.clear();
    } else {
      screen = Screen::LabelActions;
      selection = 1;
    }
  } else if (screen == Screen::ModelBasics) {
    openModelBasicsPage(static_cast<ModelBasicsRow>(selection));
  } else if (screen == Screen::ModelSettings) {
    const auto& field = v12::modelSection(modelSectionIndex).fields[selection];
    if (modelEditing) {
      modelEditing = false;
      storageCheck(true);
    } else if (field.minimum == 0 && field.maximum == 1) {
      field.write(!field.read());
      storageCheck(true);
    } else if (!openFieldChoice(field)) {
      modelOriginalValue = field.read();
      modelEditing = true;
    }
  } else if (screen == Screen::Outputs) {
    outputIndex = selection;
    screen = Screen::OutputSettings;
    selection = 0;
    scroll = 0;
    outputEditing = false;
  } else if (screen == Screen::OutputActions) {
    const auto action = static_cast<OutputAction>(selection);
    if (action == OutputAction::Edit) {
      screen = Screen::OutputSettings;
      selection = scroll = 0;
      outputEditing = false;
    } else if (action == OutputAction::ExtendedLimits) {
      g_model.extendedLimits = !g_model.extendedLimits;
      storageDirty(EE_MODEL);
      storageCheck(true);
    } else {
      if (action == OutputAction::Reset) {
        auto* output = limitAddress(outputIndex);
        output->min = output->max = output->offset = output->ppmCenter = 0;
        output->revert = output->curve = output->symetrical = 0;
      } else if (action == OutputAction::SticksToOffset) {
        copySticksToOffset(outputIndex);
      } else if (action == OutputAction::TrimsToOffset) {
        copyTrimsToOffset(outputIndex);
      } else if (action == OutputAction::CopyLimits) {
        copyMinMaxToOutputs(outputIndex);
      } else if (action == OutputAction::AllTrims) {
        if (!v12::confirm("MOVE ALL TRIMS", "Add all trims to output subtrims?", false, {})) return;
        moveTrimsToOffsets();
      }
      storageDirty(EE_MODEL);
      storageCheck(true);
      actionMessage = action == OutputAction::Reset ? "OUTPUT RESET" : "COPIED";
      screen = Screen::Outputs;
      selection = outputIndex;
      scroll = std::max(0, selection - v12::ListMetrics::visible + 1);
    }
  } else if (screen == Screen::NumberSourcePicker) {
    closeNumberSourcePicker(true);
  } else if (screen == Screen::FieldChoice) {
    closeFieldChoice(true);
  } else if (screen == Screen::OutputSettings) {
    if (selection == 0) {
      auto* output = limitAddress(outputIndex);
      editBuffer.assign(output->name, strnlen(output->name, sizeof(output->name)));
      actionMessage.clear();
      screen = Screen::OutputNameEntry;
      selection = 0;
      redraw();
      return;
    }
    const auto& field = v12::modelOutputField(selection - 1);
    if (outputEditing) {
      outputEditing = false;
      storageCheck(true);
    } else if (field.minimum == 0 && field.maximum == 1) {
      field.write(outputIndex, !field.read(outputIndex));
      storageCheck(true);
    } else if (v12::settingFieldSource(field, outputIndex)) {
      openNumberSourcePicker();
    } else if (!openFieldChoice(field, outputIndex)) {
      outputOriginalValue = field.read(outputIndex);
      outputEditing = true;
    }
  } else if (screen == Screen::Mixes) {
    if (linePlacementPending(false)) {
      commitLinePlacement(false);
    } else if (selection == getMixCount()) {
      if (getMixCount() >= MAX_MIXERS) {
        actionMessage = "NO FREE MIX SLOT";
      } else {
        screen = Screen::MixChannelPicker;
        selection = 0;
        scroll = 0;
      }
    } else {
      mixIndex = selection;
      screen = Screen::MixDetails;
      selection = 0;
      scroll = 0;
      mixEditing = false;
    }
  } else if (screen == Screen::MixChannelPicker) {
    const int channel = selection;
    int index = 0;
    while (index < getMixCount() &&
           mixAddress(index)->destCh <= channel) ++index;
    insertMix(index, channel);
    storageCheck(true);
    mixIndex = index;
    screen = Screen::MixDetails;
    selection = 0;
    scroll = 0;
    mixEditing = false;
  } else if (screen == Screen::MixDetails) {
    if (selection == 0) {
      auto* mix = mixAddress(mixIndex);
      editBuffer.assign(mix->name, strnlen(mix->name, sizeof(mix->name)));
      screen = Screen::MixNameEntry;
      selection = 0;
      actionMessage.clear();
    } else if (selection == 1) {
      scanMixSources();
      auto it = std::find(mixSources.begin(), mixSources.end(),
                          mixAddress(mixIndex)->srcRaw);
      selection = it == mixSources.end() ? 0 : it - mixSources.begin();
      screen = Screen::MixSourcePicker;
      beginControlSelection(v12::ControlChoice::Source, mixSources);
      scroll = std::max(0, selection - 7);
    } else if (selection == 2) {
      scanTimerSwitches();
      auto it = std::find(timerSwitches.begin(), timerSwitches.end(),
                          mixAddress(mixIndex)->swtch);
      selection = it == timerSwitches.end() ? 0 : it - timerSwitches.begin();
      screen = Screen::MixSwitchPicker;
      beginControlSelection(v12::ControlChoice::Switch, timerSwitches);
      scroll = std::max(0, selection - 7);
    } else if (selection == v12::mixFieldCount() + 3) {
      screen = Screen::MixFlightModes;
      selection = 0;
      scroll = 0;
    } else {
      const auto& field = v12::mixField(selection - 3);
      if (mixEditing) {
        mixEditing = false;
        storageCheck(true);
      } else if (field.minimum == 0 && field.maximum == 1) {
        field.write(mixIndex, !field.read(mixIndex));
        storageCheck(true);
      } else if (v12::settingFieldSource(field, mixIndex)) {
        openNumberSourcePicker();
      } else if (!openFieldChoice(field, mixIndex)) {
        mixOriginalValue = field.read(mixIndex);
        mixEditing = true;
      }
    }
  } else if (screen == Screen::MixSourcePicker) {
    mixAddress(mixIndex)->srcRaw = mixSources[selection];
    storageDirty(EE_MODEL);
    storageCheck(true);
    screen = Screen::MixDetails;
    selection = 1;
    scroll = 0;
  } else if (screen == Screen::MixSwitchPicker) {
    mixAddress(mixIndex)->swtch = timerSwitches[selection];
    storageDirty(EE_MODEL);
    storageCheck(true);
    screen = Screen::MixDetails;
    selection = 2;
    scroll = 0;
  } else if (screen == Screen::MixFlightModes) {
    v12::toggleLineFlightMode(false, mixIndex, selection);
    storageCheck(true);
  } else if (screen == Screen::MixActions) {
    activateLineAction(false);
  } else if (screen == Screen::MixDeleteConfirm) {
    if (selection == 1) {
      deleteMix(mixIndex);
      storageCheck(true);
    }
    screen = Screen::Mixes;
    selection = std::min<int>(mixIndex, getMixCount());
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::Inputs) {
    if (linePlacementPending(true)) {
      commitLinePlacement(true);
    } else if (selection == v12::inputLineCount()) {
      if (v12::inputLineCount() >= MAX_EXPOS) {
        actionMessage = "NO FREE INPUT SLOT";
      } else {
        screen = Screen::InputChannelPicker;
        selection = 0;
        scroll = 0;
      }
    } else {
      inputIndex = selection;
      screen = Screen::InputDetails;
      selection = 0;
      scroll = 0;
      inputEditing = false;
    }
  } else if (screen == Screen::InputChannelPicker) {
    const int channel = selection;
    int index = 0;
    while (index < v12::inputLineCount() &&
           expoAddress(index)->chn <= channel) ++index;
    v12::insertInputLine(index, channel);
    storageCheck(true);
    inputIndex = index;
    screen = Screen::InputDetails;
    selection = 0;
    scroll = 0;
    inputEditing = false;
  } else if (screen == Screen::InputDetails) {
    auto* expo = expoAddress(inputIndex);
    if (selection == 0 || selection == 1) {
      const bool groupName = selection == 0;
      const char* name = groupName ? g_model.inputNames[expo->chn] : expo->name;
      const size_t size = groupName ? LEN_INPUT_NAME : LEN_EXPOMIX_NAME;
      editBuffer.assign(name, strnlen(name, size));
      screen = groupName ? Screen::InputGroupNameEntry :
                           Screen::InputLineNameEntry;
      selection = 0;
      actionMessage.clear();
    } else if (selection == 2) {
      scanInputSources();
      auto it = std::find(mixSources.begin(), mixSources.end(), expo->srcRaw);
      selection = it == mixSources.end() ? 0 : it - mixSources.begin();
      screen = Screen::InputSourcePicker;
      beginControlSelection(v12::ControlChoice::Source, mixSources);
      scroll = std::max(0, selection - 7);
    } else if (selection == 3) {
      scanTimerSwitches();
      auto it = std::find(timerSwitches.begin(), timerSwitches.end(),
                          expo->swtch);
      selection = it == timerSwitches.end() ? 0 : it - timerSwitches.begin();
      screen = Screen::InputSwitchPicker;
      beginControlSelection(v12::ControlChoice::Switch, timerSwitches);
      scroll = std::max(0, selection - 7);
    } else if (selection == v12::inputFieldCount() + 4) {
      screen = Screen::InputFlightModes;
      selection = 0;
      scroll = 0;
    } else {
      const auto& field = v12::inputField(selection - 4);
      if (inputEditing) {
        inputEditing = false;
        storageCheck(true);
      } else if (v12::settingFieldSource(field, inputIndex)) {
        openNumberSourcePicker();
      } else if (!openFieldChoice(field, inputIndex)) {
        inputOriginalValue = field.read(inputIndex);
        inputEditing = true;
      }
    }
  } else if (screen == Screen::InputSourcePicker) {
    auto* input = expoAddress(inputIndex);
    input->srcRaw = mixSources[selection];
    const int source = std::abs(input->srcRaw);
    if (input->trimSource == TRIM_ON && (source < MIXSRC_FIRST_STICK || source > MIXSRC_LAST_STICK))
      input->trimSource = TRIM_OFF;
    storageDirty(EE_MODEL);
    storageCheck(true);
    screen = Screen::InputDetails;
    selection = 2;
    scroll = 0;
  } else if (screen == Screen::InputSwitchPicker) {
    expoAddress(inputIndex)->swtch = timerSwitches[selection];
    storageDirty(EE_MODEL);
    storageCheck(true);
    screen = Screen::InputDetails;
    selection = 3;
    scroll = 0;
  } else if (screen == Screen::InputFlightModes) {
    v12::toggleLineFlightMode(true, inputIndex, selection);
    storageCheck(true);
  } else if (screen == Screen::InputActions) {
    activateLineAction(true);
  } else if (screen == Screen::InputDeleteConfirm) {
    if (selection == 1) {
      v12::deleteInputLine(inputIndex);
      storageCheck(true);
    }
    screen = Screen::Inputs;
    selection = std::min<int>(inputIndex, v12::inputLineCount());
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::FlightModes) {
    if (selection == MAX_FLIGHT_MODES) {
      trimsCheckTimer = trimsCheckTimer ? 0 : 200;
    } else {
      flightIndex = selection;
      screen = Screen::FlightDetails;
      selection = scroll = 0;
      flightEditing = false;
    }
  } else if (screen == Screen::FlightDetails) {
    auto& flight = g_model.flightModeData[flightIndex];
    if (selection == 0) {
      editBuffer.assign(flight.name,
                        strnlen(flight.name, sizeof(flight.name)));
      screen = Screen::FlightNameEntry;
      selection = 0;
      actionMessage.clear();
    } else if (selection == 1) {
      if (flightIndex > 0) {
        scanTimerSwitches();
        auto it = std::find(timerSwitches.begin(), timerSwitches.end(),
                            flight.swtch);
        selection = it == timerSwitches.end() ? 0 :
                    it - timerSwitches.begin();
        screen = Screen::FlightSwitchPicker;
        beginControlSelection(v12::ControlChoice::Switch, timerSwitches);
        scroll = std::max(0, selection - 7);
      }
    } else if (selection <= 3) {
      const auto& field = v12::flightField(selection - 2);
      if (flightEditing) {
        flightEditing = false;
        storageCheck(true);
      } else {
        flightOriginalValue = field.read(flightIndex);
        flightEditing = true;
      }
    } else if (selection < flightTrimStartRow()) {
      screen = Screen::FlightGVars;
      selection = scroll = 0;
    } else {
      trimIndex = selection - flightTrimStartRow();
      screen = Screen::FlightTrim;
      selection = 0;
      trimEditing = false;
    }
  } else if (screen == Screen::FlightSwitchPicker) {
    g_model.flightModeData[flightIndex].swtch = timerSwitches[selection];
    storageDirty(EE_MODEL);
    storageCheck(true);
    screen = Screen::FlightDetails;
    selection = 1;
    scroll = 0;
  } else if (screen == Screen::FlightTrim) {
    auto& trim = g_model.flightModeData[flightIndex].trim[trimIndex];
    if (selection == 0) {
      scanTrimModes();
      auto it = std::find(trimModes.begin(), trimModes.end(), flightTrimMode(flightIndex, trimIndex));
      selection = it == trimModes.end() ? 0 : it - trimModes.begin();
      screen = Screen::FlightTrimModePicker;
      scroll = std::max(0, selection - 7);
    } else if (isTrimLatching(flightIndex, trimIndex)) {
      return;
    } else if (trimEditing) {
      trimEditing = false;
      storageCheck(true);
    } else {
      trimOriginalValue = trim.value;
      trimEditing = true;
    }
  } else if (screen == Screen::FlightTrimModePicker) {
    auto& flight = g_model.flightModeData[flightIndex];
    const int mode = trimModes[selection];
    const auto bit = 1u << trimIndex;
    const bool extended = mode == twoPositionTrimChoice || mode == dualToggleTrimChoice;
    const bool latching = extended || mode == latchingTrimChoice || mode == toggleTrimChoice;
    const bool stickPosition = mode == latchingTrimChoice || mode == twoPositionTrimChoice;
    flight.trim[trimIndex].mode = latching ? (stickPosition ? TRIM_MODE_3POS : TRIM_MODE_NONE) : mode;
    if (latching) flight.trimLatchMask |= bit;
    else flight.trimLatchMask &= ~bit;
    if (extended) flight.trimExtendedLatchMask |= bit;
    else flight.trimExtendedLatchMask &= ~bit;
    storageDirty(EE_MODEL);
    storageCheck(true);
    screen = Screen::FlightTrim;
    selection = 0;
    scroll = 0;
  } else if (screen == Screen::GVarActions) {
    if (selection == 0) {
      screen = Screen::GVarDetails;
      selection = scroll = 0;
      gvarEditing = false;
    } else {
      for (auto& flight : g_model.flightModeData)
        flight.gvars[gvarIndex] = selection == 1 ? 0 : GVAR_MAX + 1;
      g_model.flightModeData[0].gvars[gvarIndex] = 0;
      storageDirty(EE_MODEL);
      storageCheck(true);
      actionMessage = selection == 1 ? "VALUES CLEARED" : "BASE LINKS RESTORED";
      screen = Screen::GVars;
      selection = gvarIndex;
      scroll = std::max(0, selection - v12::ListMetrics::visible + 1);
    }
  } else if (screen == Screen::FlightGVars) {
    gvarIndex = selection;
    gvarPhaseIndex = flightIndex;
    gvarPhaseReturn = Screen::FlightGVars;
    screen = Screen::GVarPhaseValue;
    selection = 1;
    scroll = 0;
    gvarValueEditing = false;
  } else if (screen == Screen::GVars) {
    gvarIndex = selection;
    screen = Screen::GVarDetails;
    selection = 0;
    scroll = 0;
    gvarEditing = false;
  } else if (screen == Screen::GVarDetails) {
    if (selection == 0) {
      auto& variable = g_model.gvars[gvarIndex];
      editBuffer.assign(variable.name,
                        strnlen(variable.name, sizeof(variable.name)));
      screen = Screen::GVarNameEntry;
      selection = 0;
      actionMessage.clear();
    } else if (selection <= 5) {
      const auto& field = v12::gvarField(selection - 1);
      if (gvarEditing) {
        gvarEditing = false;
        storageCheck(true);
      } else if (field.minimum == 0 && field.maximum == 1) {
        field.write(gvarIndex, !field.read(gvarIndex));
        storageCheck(true);
      } else {
        gvarOriginalValue = field.read(gvarIndex);
        gvarEditing = true;
      }
    } else {
      gvarPhaseIndex = selection - 6;
      gvarPhaseReturn = Screen::GVarDetails;
      screen = Screen::GVarPhaseValue;
      selection = 0;
      gvarValueEditing = false;
    }
  } else if (screen == Screen::GVarPhaseValue) {
    int value = g_model.flightModeData[gvarPhaseIndex].gvars[gvarIndex];
    const int target = gvarReferenceTarget(gvarIndex, gvarPhaseIndex);
    if (selection == 0) {
      if (gvarPhaseIndex > 0) {
        if (target >= 0)
          g_model.flightModeData[gvarPhaseIndex].gvars[gvarIndex] = 0;
        else gvarSetReference(gvarPhaseIndex, 0);
        storageDirty(EE_MODEL);
        storageCheck(true);
      }
    } else if (target >= 0) {
      screen = Screen::GVarReferencePicker;
      selection = target > gvarPhaseIndex ? target - 1 : target;
      scroll = std::max(0, selection - 7);
    } else if (gvarValueEditing) {
      gvarValueEditing = false;
      storageCheck(true);
    } else {
      gvarValueOriginal = value;
      gvarValueEditing = true;
    }
  } else if (screen == Screen::GVarReferencePicker) {
    int target = selection >= gvarPhaseIndex ? selection + 1 : selection;
    gvarSetReference(gvarPhaseIndex, target);
    storageCheck(true);
    screen = Screen::GVarPhaseValue;
    selection = 1;
    scroll = 0;
  } else if (screen == Screen::Curves) {
    curveIndex = selection;
    screen = Screen::CurveDetails;
    selection = int(CurveRow::Formula);
    scroll = 0;
    curveEditing = false;
    actionMessage.clear();
  } else if (screen == Screen::CurveDetails) {
    auto& curve = g_model.curves[curveIndex];
    actionMessage.clear();
    switch (static_cast<CurveRow>(selection)) {
      case CurveRow::Formula: openCurveFormula(); break;
      case CurveRow::Points:
        curvePointIndex = 0;
        screen = Screen::CurvePointEdit;
        selection = 1;
        curvePointEditing = false;
        break;
      case CurveRow::Samples:
        if (!curveEditing) curveDraftCount = curvePointCount();
        else if (!changeCurvePointCount(curveDraftCount)) actionMessage = "Curve memory full";
        curveEditing = !curveEditing;
        break;
      case CurveRow::Spacing:
        if (!changeCurveType(curve.type == CURVE_TYPE_STANDARD ?
                             CURVE_TYPE_CUSTOM : CURVE_TYPE_STANDARD))
          actionMessage = "Curve memory full";
        break;
      case CurveRow::Interpolation:
        curve.smooth = !curve.smooth;
        storageDirty(EE_MODEL);
        storageCheck(true);
        break;
      case CurveRow::Name:
        editBuffer.assign(curve.name, strnlen(curve.name, sizeof(curve.name)));
        screen = Screen::CurveNameEntry;
        selection = 0;
        break;
      case CurveRow::Actions: openCurveActions(true); break;
      case CurveRow::Count: break;
    }
  } else if (screen == Screen::CurveFormula) {
    activateCurveFormula();
  } else if (screen == Screen::CurvePointEdit) {
    int count = curvePointCount();
    if (selection == 0 && !curvePointXEditable()) return;
    int8_t* points = curveAddress(curveIndex);
    int point = selection == 0 ? count + curvePointIndex - 1 :
                                 curvePointIndex;
    if (curvePointEditing) {
      curvePointEditing = false;
      storageCheck(true);
    } else {
      curvePointOriginalValue = points[point];
      curvePointEditing = true;
    }
  } else if (screen == Screen::CurveActions) {
    if (selection == 0) {
      curveMirror(curveIndex);
      storageDirty(EE_MODEL);
      storageCheck(true);
      returnFromCurveActions();
    } else if (selection == 1) {
      screen = Screen::CurvePresetPicker;
      selection = 3;
    } else {
      screen = Screen::CurveClearConfirm;
      selection = 0;
    }
  } else if (screen == Screen::CurvePresetPicker) {
    applyCurvePreset(-45 + selection * 15);
    returnFromCurveActions();
  } else if (screen == Screen::CurveClearConfirm) {
    if (selection == 1) {
      curveClear(curveIndex);
      storageDirty(EE_MODEL);
      storageCheck(true);
    }
    returnFromCurveActions();
  } else if (screen == Screen::LogicalSwitches) {
    logicalIndex = selection;
    screen = Screen::LogicalDetails;
    selection = 0;
    scroll = 0;
    logicalEditing = false;
  } else if (screen == Screen::LogicalDetails) {
    auto field = v12::logicalField(logicalIndex, selection);
    if (logicalEditing) {
      logicalEditing = false;
      storageCheck(true);
    } else if (field.kind == v12::LogicalValueKind::Toggle) {
      v12::logicalWrite(logicalIndex, field.key,
                        !v12::logicalRead(logicalIndex, field.key));
      storageCheck(true);
    } else if (field.kind == v12::LogicalValueKind::Number) {
      logicalOriginalValue = v12::logicalRead(logicalIndex, field.key);
      logicalEditing = true;
    } else {
      logicalPickerRow = selection;
      scanLogicalChoices();
      int value = v12::logicalRead(logicalIndex, field.key);
      auto match = std::find(logicalChoices.begin(), logicalChoices.end(), value);
      selection = match == logicalChoices.end() ? 0 :
                  static_cast<int>(match - logicalChoices.begin());
      scroll = std::max(0, selection - 7);
      screen = Screen::LogicalChoicePicker;
      if (field.kind == v12::LogicalValueKind::Source)
        beginControlSelection(v12::ControlChoice::Source, logicalChoices);
      else if (field.kind == v12::LogicalValueKind::Switch)
        beginControlSelection(v12::ControlChoice::Switch, logicalChoices);
    }
  } else if (screen == Screen::LogicalChoicePicker) {
    if (!logicalChoices.empty()) {
      auto field = v12::logicalField(logicalIndex, logicalPickerRow);
      v12::logicalWrite(logicalIndex, field.key, logicalChoices[selection]);
      storageCheck(true);
    }
    screen = Screen::LogicalDetails;
    selection = logicalPickerRow;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::LogicalActions) {
    auto* value = lswAddress(logicalIndex);
    if (selection == 0) {
      logicalClipboard.assign(reinterpret_cast<const uint8_t*>(value),
                              reinterpret_cast<const uint8_t*>(value) +
                                  sizeof(*value));
      actionMessage = "COPIED";
    } else if (selection == 1) {
      if (logicalClipboard.size() == sizeof(*value)) {
        memcpy(value, logicalClipboard.data(), sizeof(*value));
        storageDirty(EE_MODEL);
        storageCheck(true);
        actionMessage = "PASTED";
      } else {
        actionMessage = "COPY A SWITCH FIRST";
      }
    } else {
      screen = Screen::LogicalClearConfirm;
      selection = 0;
      return;
    }
    screen = Screen::LogicalSwitches;
    selection = logicalIndex;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::LogicalClearConfirm) {
    if (selection == 1) {
      memset(lswAddress(logicalIndex), 0, sizeof(LogicalSwitchData));
      storageDirty(EE_MODEL);
      storageCheck(true);
      actionMessage = "CLEARED";
    }
    screen = Screen::LogicalSwitches;
    selection = logicalIndex;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::SwitchWarnings) {
    if (!preflightSwitches.empty()) {
      const int index = preflightSwitches[selection];
      openFieldChoice(switchGetDefaultName(index), g_model.getSwitchWarning(index), 0, 3,
                      [](int value) -> std::string {
                        constexpr const char* names[] = {"Off", "Up", "Middle", "Down"};
                        return names[value];
                      },
                      [index](int value) { v12::setSwitchWarning(index, value); },
                      [index](int value) { return value != 2 || g_model.getSwitchType(index) == SWITCH_3POS; });
    }
  } else if (screen == Screen::PotWarnings) {
    if (selection == 0) {
      openFieldChoice("Pot warning mode", g_model.potsWarnMode, POTS_WARN_OFF, POTS_WARN_AUTO,
                      [](int value) -> std::string {
                        constexpr const char* names[] = {"Off", "Manual", "Auto"};
                        return names[value];
                      }, v12::setPotWarningMode);
    } else {
      v12::togglePotWarning(preflightPots[selection - 1]);
      storageCheck(true);
    }
  } else if (screen == Screen::SpecialFunctions) {
    specialIndex = selection;
    screen = Screen::SpecialDetails;
    selection = 0;
    scroll = 0;
    specialEditing = false;
    actionMessage.clear();
  } else if (screen == Screen::SpecialDetails) {
    auto fields = v12::specialFields({specialIndex, globalFunctions});
    auto field = fields[selection];
    if (specialEditing) {
      specialEditing = false;
      storageCheck(true);
    } else if (field.kind == v12::SpecialKind::Toggle) {
      v12::specialWrite({specialIndex, globalFunctions}, field.key,
                        !v12::specialRead({specialIndex, globalFunctions}, field.key));
      storageCheck(true);
    } else if (field.kind == v12::SpecialKind::Number) {
      specialOriginalValue = v12::specialRead({specialIndex, globalFunctions}, field.key);
      specialEditing = true;
    } else if (field.kind == v12::SpecialKind::File) {
      openSpecialFilePicker();
    } else {
      specialPickerRow = selection;
      specialChoices = v12::specialChoices(globalFunctions, field);
      if (specialChoices.empty()) {
        actionMessage = "NO AVAILABLE OPTION";
      } else {
        int value = v12::specialRead({specialIndex, globalFunctions}, field.key);
        auto match = std::find(specialChoices.begin(),
                               specialChoices.end(), value);
        selection = match == specialChoices.end() ? 0 :
                    static_cast<int>(match - specialChoices.begin());
        scroll = std::max(0, selection - 7);
        screen = Screen::SpecialPicker;
        if (field.kind == v12::SpecialKind::Source)
          beginControlSelection(v12::ControlChoice::Source, specialChoices);
        else if (field.kind == v12::SpecialKind::Switch)
          beginControlSelection(v12::ControlChoice::Switch, specialChoices);
      }
    }
  } else if (screen == Screen::SpecialFilePicker) {
    v12::specialSetFileName({specialIndex, globalFunctions}, selection ? specialFiles[selection - 1] : "");
    storageCheck(true);
    back();
  } else if (screen == Screen::SpecialPicker) {
    auto field = v12::specialFields({specialIndex, globalFunctions})[specialPickerRow];
    v12::specialWrite({specialIndex, globalFunctions}, field.key, specialChoices[selection]);
    storageCheck(true);
    screen = Screen::SpecialDetails;
    selection = specialPickerRow;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::SpecialActions) {
    if (selection == 0) {
      specialClipboard = v12::specialSnapshot({specialIndex, globalFunctions});
      actionMessage = "COPIED";
    } else if (selection == 1) {
      if (v12::specialPaste({specialIndex, globalFunctions}, specialClipboard)) {
        storageCheck(true);
        actionMessage = "PASTED";
      } else {
        actionMessage = specialClipboard.empty() ? "COPY A FUNCTION FIRST" : "FUNCTION NOT AVAILABLE HERE";
      }
    } else if (selection == 3) {
      if (v12::specialInsert({specialIndex, globalFunctions})) {
        storageCheck(true);
        screen = Screen::SpecialDetails;
        selection = scroll = 0;
        specialEditing = false;
        actionMessage.clear();
        return;
      }
      actionMessage = "NO FREE FUNCTION SLOT";
    } else {
      specialDeleteSlot = selection == 4;
      screen = Screen::SpecialClearConfirm;
      selection = 0;
      return;
    }
    screen = Screen::SpecialFunctions;
    selection = specialIndex;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::SpecialClearConfirm) {
    if (selection == 1) {
      if (specialDeleteSlot) v12::specialDelete({specialIndex, globalFunctions});
      else v12::specialClear({specialIndex, globalFunctions});
      storageCheck(true);
      actionMessage = specialDeleteSlot ? "DELETED" : "CLEARED";
    }
    screen = Screen::SpecialFunctions;
    selection = specialIndex;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::TelemetryLive) {
    if (selection == 0) {
      screen = Screen::TelemetrySensors;
      telemetryFromLive = true;
      selection = scroll = 0;
      actionMessage.clear();
    }
  } else if (screen == Screen::TelemetrySensors) {
    if (selection == 0) {
      allowNewSensors = !allowNewSensors;
      actionMessage = allowNewSensors ? "DISCOVERY ON" : "DISCOVERY OFF";
    } else if (selection == 1) {
      int index = availableTelemetryIndex();
      if (index < 0) {
        actionMessage = "SENSOR LIST FULL";
      } else {
        sensorIndex = index;
        v12::sensorCreate(index);
        storageCheck(true);
        scanTelemetrySensors();
        screen = Screen::SensorDetails;
        selection = 0;
        scroll = 0;
        sensorEditing = false;
      }
    } else if (selection == int(telemetrySlots.size()) + 2) {
      if (!telemetrySlots.empty()) {
        deleteAllSensors = true;
        screen = Screen::SensorDeleteConfirm;
        selection = 0;
      }
    } else {
      sensorIndex = telemetrySlots[selection - 2];
      screen = Screen::SensorDetails;
      selection = 0;
      scroll = 0;
      sensorEditing = false;
    }
  } else if (screen == Screen::SensorDetails) {
    if (selection == 0) {
      editBuffer = v12::sensorName(sensorIndex);
      screen = Screen::SensorNameEntry;
      selection = 0;
      actionMessage.clear();
    } else {
      auto field = v12::sensorFields(sensorIndex)[selection - 1];
      if (sensorEditing) {
        sensorEditing = false;
        storageCheck(true);
      } else if (field.kind == v12::SensorKind::Toggle) {
        v12::sensorWrite(sensorIndex, field.key,
                         !v12::sensorRead(sensorIndex, field.key));
        storageCheck(true);
      } else if (field.kind == v12::SensorKind::Number) {
        sensorOriginalValue = v12::sensorRead(sensorIndex, field.key);
        sensorEditing = true;
      } else {
        sensorPickerRow = selection;
        sensorChoices = v12::sensorChoices(sensorIndex, field);
        if (sensorChoices.empty()) {
          actionMessage = "NO AVAILABLE OPTION";
        } else {
          int value = v12::sensorRead(sensorIndex, field.key);
          auto match = std::find(sensorChoices.begin(),
                                 sensorChoices.end(), value);
          selection = match == sensorChoices.end() ? 0 :
                      static_cast<int>(match - sensorChoices.begin());
          scroll = std::max(0, selection - 7);
          screen = Screen::SensorPicker;
        }
      }
    }
  } else if (screen == Screen::SensorPicker) {
    auto field = v12::sensorFields(sensorIndex)[sensorPickerRow - 1];
    v12::sensorWrite(sensorIndex, field.key, sensorChoices[selection]);
    storageCheck(true);
    screen = Screen::SensorDetails;
    selection = sensorPickerRow;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::SensorActions) {
    if (selection == 0) {
      int target = availableTelemetryIndex();
      if (target < 0) {
        actionMessage = "SENSOR LIST FULL";
      } else {
        v12::sensorCopy(sensorIndex, target);
        storageCheck(true);
        sensorIndex = target;
        actionMessage = "COPIED";
      }
      scanTelemetrySensors();
      screen = Screen::TelemetrySensors;
      auto match = std::find(telemetrySlots.begin(),
                             telemetrySlots.end(), sensorIndex);
      selection = match == telemetrySlots.end() ? 1 :
                  static_cast<int>(match - telemetrySlots.begin()) + 2;
      scroll = std::max(0, selection - 7);
    } else {
      deleteAllSensors = false;
      screen = Screen::SensorDeleteConfirm;
      selection = 0;
    }
  } else if (screen == Screen::SensorDeleteConfirm) {
    if (selection == 0) {
      back();
      return;
    }
    const auto sensor = std::find(telemetrySlots.begin(), telemetrySlots.end(), sensorIndex);
    const int row = deleteAllSensors ? 0 : 2 + (sensor - telemetrySlots.begin());
    if (deleteAllSensors) {
      allowNewSensors = false;
      for (int index = 0; index < MAX_TELEMETRY_SENSORS; ++index)
        delTelemetryIndex(index);
      actionMessage = "ALL SENSORS DELETED";
    } else {
      v12::sensorDelete(sensorIndex);
      actionMessage = "SENSOR DELETED";
    }
    storageCheck(true);
    scanTelemetrySensors();
    screen = Screen::TelemetrySensors;
    selection = std::min<int>(row, telemetrySlots.size() + 1);
    scroll = std::max(0, selection - 7);
    deleteAllSensors = false;
#if defined(AFHDS3)
  } else if (screen == Screen::Afhds) {
    activateAfhds();
#endif
  } else if (screen == Screen::RfModule) {
    auto fields = v12::rfFields(rfModule);
    if (selection >= static_cast<int>(fields.size())) return;
    auto field = fields[selection];
    if (rfEditing) {
      rfEditing = false;
      storageCheck(true);
    } else if (field.kind == v12::RfKind::Toggle) {
      v12::rfWrite(rfModule, field.key, !v12::rfRead(rfModule, field.key));
      storageCheck(true);
    } else if (field.kind == v12::RfKind::Number) {
      rfOriginalValue = v12::rfRead(rfModule, field.key);
      rfEditing = true;
    } else if (field.kind == v12::RfKind::Choice) {
      rfPickerRow = selection;
      rfPickerField = field;
      rfChoices = v12::rfChoices(rfModule, field);
      if (rfChoices.empty()) {
        actionMessage = "NO AVAILABLE OPTION";
      } else {
        auto match = std::find(rfChoices.begin(), rfChoices.end(),
                               v12::rfRead(rfModule, field.key));
        selection = match == rfChoices.end() ? 0 :
                    static_cast<int>(match - rfChoices.begin());
        scroll = std::max(0, selection - 7);
        screen = Screen::RfPicker;
        if (field.key == v12::RfKey::CrsfArmingSwitch)
          beginControlSelection(v12::ControlChoice::Switch, rfChoices);
      }
#if defined(AFHDS3)
    } else if (field.key == v12::RfKey::AfhdsReceiver || field.key == v12::RfKey::AfhdsSensors) {
      openAfhds(field.key == v12::RfKey::AfhdsSensors);
#endif
    } else if (field.key == v12::RfKey::CustomFailsafe) {
      screen = Screen::RfFailsafe;
      selection = 0;
      scroll = 0;
      actionMessage.clear();
    } else if (field.key == v12::RfKey::CaptureFailsafe) {
      captureFailsafeOutputs();
    } else if (field.key == v12::RfKey::Bind ||
               field.key == v12::RfKey::Range) {
      auto mode = field.key == v12::RfKey::Bind ? MODULE_MODE_BIND :
                                                   MODULE_MODE_RANGECHECK;
      const bool stop = moduleState[rfModule].mode == mode;
      v12::rfStop(rfModule);
      if (!stop && field.key == v12::RfKey::Bind && v12::rfBindNeedsOptions(rfModule)) {
        rfPickerRow = selection;
        rfPickerField = {v12::RfKey::BindMode, v12::RfKind::Choice, "BIND MODE"};
        rfChoices = v12::rfChoices(rfModule, rfPickerField);
        screen = Screen::RfPicker;
        selection = scroll = 0;
        return;
      }
      if (!stop) v12::rfStart(rfModule, field.key);
      actionMessage = moduleState[rfModule].mode == MODULE_MODE_NORMAL ?
                      "RF STOPPED" : "EXIT TO STOP";
    }
  } else if (screen == Screen::RfPicker) {
    if (rfPickerField.key == v12::RfKey::BindMode) {
      v12::rfStartBindMode(rfModule, rfChoices[selection]);
      actionMessage = "EXIT TO STOP";
    } else {
      const auto fields = v12::rfFields(rfModule);
      const auto field = std::find_if(fields.begin(), fields.end(), [&](const auto& item) {
        return item.key == rfPickerField.key && item.kind == v12::RfKind::Choice;
      });
      if (field != fields.end()) {
        const auto allowed = v12::rfChoices(rfModule, *field);
        const int value = rfChoices[selection];
        if (std::find(allowed.begin(), allowed.end(), value) != allowed.end()) {
          v12::rfWrite(rfModule, rfPickerField.key, value);
          storageCheck(true);
        }
      }
    }
    screen = Screen::RfModule;
    selection = std::min<int>(rfPickerRow, v12::rfFields(rfModule).size() - 1);
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::RfFailsafe) {
    if (selection == 0) {
      captureFailsafeOutputs();
    } else {
      rfChannel = v12::failsafeFirstChannel(rfModule) + selection - 1;
      screen = Screen::RfFailsafeValue;
      selection = scroll = 0;
      rfChannelEditing = false;
      actionMessage.clear();
    }
  } else if (screen == Screen::RfFailsafeValue) {
    if (rfChannelEditing) {
      rfChannelEditing = false;
      storageCheck(true);
    } else if (selection == 0) {
      using Mode = v12::FailsafeChannelMode;
      openFieldChoice("Failsafe mode", int(v12::failsafeChannelMode(rfChannel)), int(Mode::Value), int(Mode::NoPulse),
                      [](int value) -> std::string {
                        constexpr const char* names[] = {"Value", "Hold", "No pulse"};
                        return names[value];
                      },
                      [channel = rfChannel](int value) { v12::setFailsafeChannelMode(channel, static_cast<Mode>(value)); });
    } else if (selection == 1) {
      rfChannelOriginal = g_model.failsafeChannels[rfChannel];
      if (rfChannelOriginal == FAILSAFE_CHANNEL_HOLD ||
          rfChannelOriginal == FAILSAFE_CHANNEL_NOPULSE)
        v12::failsafeChannelSet(rfChannel, 0);
      rfChannelEditing = true;
    } else {
      v12::failsafeChannelCapture(rfChannel);
      storageCheck(true);
    }
  } else if (screen == Screen::TimerList) {
    timerIndex = selection;
    screen = Screen::TimerDetail;
    selection = 0;
    scroll = 0;
    editingTimerField = false;
  } else if (screen == Screen::TimerDetail) {
    auto& timer = g_model.timers[timerIndex];
    if (selection == 0) {
      char name[LEN_TIMER_NAME + 1] = {};
      memcpy(name, timer.name, LEN_TIMER_NAME);
      editBuffer = name;
      screen = Screen::TimerNameEntry;
      selection = 0;
      actionMessage.clear();
    } else if (selection == 2) {
      scanTimerSwitches();
      auto position = std::find(timerSwitches.begin(), timerSwitches.end(),
                                timer.swtch);
      selection = position == timerSwitches.end() ? 0 :
                  position - timerSwitches.begin();
      scroll = std::max(0, selection - 7);
      screen = Screen::TimerSwitchPicker;
      beginControlSelection(v12::ControlChoice::Switch, timerSwitches);
    } else if (selection == 3) {
      timerTimeParts[0] = timer.start / 3600;
      timerTimeParts[1] = (timer.start / 60) % 60;
      timerTimeParts[2] = timer.start % 60;
      timerTimeField = 0;
      screen = Screen::TimerTimeEdit;
    } else if (selection == 5) {
      timer.minuteBeep = !timer.minuteBeep;
      storageDirty(EE_MODEL);
    } else if (!openTimerChoice()) {
      editingTimerField = !editingTimerField;
      if (!editingTimerField) storageCheck(true);
    }
  } else if (screen == Screen::TimerTimeEdit) {
    int total = timerTimeParts[0] * 3600 + timerTimeParts[1] * 60 +
                timerTimeParts[2];
    g_model.timers[timerIndex].start = total;
    timerSet(timerIndex, total);
    storageDirty(EE_MODEL);
    storageCheck(true);
    screen = Screen::TimerDetail;
    selection = 3;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::TimerSwitchPicker) {
    g_model.timers[timerIndex].swtch = timerSwitches[selection];
    storageDirty(EE_MODEL);
    storageCheck(true);
    screen = Screen::TimerDetail;
    selection = 2;
    scroll = 0;
  } else if (screen == Screen::TrimSettings) {
    if (selection == 1) {
      g_model.extendedTrims = !g_model.extendedTrims;
      storageDirty(EE_MODEL);
      storageCheck(true);
    } else if (selection >= 3) {
      const auto inputs = v12::modelCenterBeeps();
      if (selection - 3 < int(inputs.size())) {
        BFBIT_FLIP(g_model.beepANACenter, bfBit<BeepANACenter>(inputs[selection - 3]));
        storageDirty(EE_MODEL);
        storageCheck(true);
      } else {
        screen = Screen::TrimResetConfirm;
        selection = 0;
      }
    } else {
      const int row = selection;
      const bool step = row == 0;
      openFieldChoice(step ? "Trim step" : "Display trims", step ? g_model.trimInc : g_model.displayTrims,
                      step ? -2 : 0, 2,
                      [row](int value) { return std::string(trimChoiceText(row, value)); },
                      [step](int value) {
                        if (step) g_model.trimInc = value;
                        else g_model.displayTrims = value;
                        storageDirty(EE_MODEL);
                      });
    }
  } else if (screen == Screen::TrimResetConfirm) {
    if (selection == 1) {
      for (auto& flight : g_model.flightModeData) {
        memclear(&flight.trim, sizeof(flight.trim));
        flight.trimLatchMask = 0;
        flight.trimExtendedLatchMask = 0;
      }
      resetLatchedTrims();
      storageDirty(EE_MODEL);
      storageCheck(true);
      AUDIO_WARNING1();
      actionMessage = "TRIMS RESET";
    }
    back();
  } else if (screen == Screen::SplashPicker) {
    selectSplashImage();
  } else if (screen == Screen::BitmapPicker) {
    const char* filename = selection == 0 ? "" :
                           bitmapFiles[selection - 1].c_str();
    memset(g_model.header.bitmap, 0, sizeof(g_model.header.bitmap));
    memcpy(g_model.header.bitmap, filename,
           std::min(strlen(filename), sizeof(g_model.header.bitmap)));
    storageDirty(EE_MODEL);
    modelCellManager.updateCurrentModelCell();
    storageCheck(true);
    actionMessage = "IMAGE SAVED";
    screen = Screen::ModelBasics;
    selection = int(ModelBasicsRow::Image);
    scroll = 0;
  } else if (screen == Screen::ModelsTable || screen == Screen::ModelsGrid) {
    previousScreen = screen;
    if (selection == static_cast<int>(libraryModels().size())) {
      openNewModelSources();
    } else {
      modelSelection = selection;
      screen = Screen::ModelActions;
      selection = 0;
      actionMessage.clear();
      if (g_eeGeneral.modelQuickSelect) selectLibraryModel();
    }
  } else if (screen == Screen::NewModelSources) {
    if (selection == 0) {
      selectedTemplateFile.clear();
      actionMessage.clear();
      pendingAction = Action::New;
      newModelReturn = screen;
      newModelReturnSelection = selection;
      newModelReturnScroll = scroll;
      screen = Screen::Confirm;
      selection = 0;
    } else {
      folderSelection = selection;
      selectedTemplateFolder = templateFolders[selection - 1];
      scanTemplateFiles();
      screen = Screen::TemplateFiles;
      selection = 0;
      scroll = 0;
    }
  } else if (screen == Screen::TemplateFiles) {
    if (!templateFiles.empty()) {
      selectedTemplateFile = templateFiles[selection];
      actionMessage.clear();
      pendingAction = Action::New;
      newModelReturn = screen;
      newModelReturnSelection = selection;
      newModelReturnScroll = scroll;
      screen = Screen::Confirm;
      selection = 0;
    }
  } else if (screen == Screen::Labels) {
    auto labels = modelCellManager.getLabels();
    if (selection == static_cast<int>(labels.size())) {
      screen = Screen::LabelEntry;
      selection = 0;
      editBuffer.clear();
      actionMessage.clear();
    } else {
      auto* model = labelModel;
      if (model) {
        if (model->hasLabel(labels[selection]))
          modelCellManager.removeLabelFromModel(labels[selection], model);
        else if (modelCellManager.addLabelToModel(labels[selection], model))
          actionMessage = "TOO MANY LABELS";
        else
          actionMessage.clear();
      }
    }
  } else if (screen == Screen::LabelEntry || screen == Screen::LibraryLabelEntry ||
             screen == Screen::LabelRenameEntry ||
             screen == Screen::TimerNameEntry ||
             screen == Screen::ModelNameEntry ||
             screen == Screen::OutputNameEntry ||
             screen == Screen::MixNameEntry ||
             screen == Screen::InputGroupNameEntry ||
             screen == Screen::InputLineNameEntry ||
             screen == Screen::FlightNameEntry ||
             screen == Screen::GVarNameEntry ||
             screen == Screen::CurveNameEntry ||
             screen == Screen::SensorNameEntry) {
    switch (screen) {
      case Screen::ModelNameEntry: finishModelNameEntry(); break;
      case Screen::TimerNameEntry: finishTimerNameEntry(); break;
      case Screen::OutputNameEntry: finishOutputNameEntry(); break;
      case Screen::MixNameEntry: finishMixNameEntry(); break;
      case Screen::InputGroupNameEntry:
      case Screen::InputLineNameEntry: finishInputNameEntry(); break;
      case Screen::FlightNameEntry: finishFlightNameEntry(); break;
      case Screen::GVarNameEntry: finishGVarNameEntry(); break;
      case Screen::CurveNameEntry: finishCurveNameEntry(); break;
      case Screen::SensorNameEntry:
        if (editBuffer.empty()) {
          actionMessage = "SENSOR NAME REQUIRED";
        } else {
          v12::sensorSetName(sensorIndex, editBuffer);
          storageCheck(true);
          scanTelemetrySensors();
          screen = Screen::SensorDetails;
          selection = scroll = 0;
          actionMessage.clear();
        }
        break;
      case Screen::LabelRenameEntry: finishLabelRename(); break;
      default: finishLabelEntry(); break;
    }
  } else if (screen == Screen::SortModels) {
    applySort();
  } else if (screen == Screen::ModelActions) {
    auto models = libraryModels();
    if (modelSelection < static_cast<int>(models.size())) {
      ModelCell* model = models[modelSelection];
      if (selection == 0) {
        selectLibraryModel();
      } else if (selection == 2) {
        labelsReturn = Screen::ModelActions;
        labelModel = model;
        screen = Screen::Labels;
        selection = 0;
        scroll = 0;
        actionMessage.clear();
      } else if (selection == 1 || selection == 3 ||
                 (selection == 4 && model != modelCellManager.getCurrentModel())) {
        pendingAction = selection == 1 ? Action::Duplicate :
                        selection == 3 ? Action::SaveTemplate : Action::Delete;
        screen = Screen::Confirm;
        selection = 0;
      }
    }
  } else if (screen == Screen::Confirm) {
    if (selection == 1) performAction();
    else {
      bool creating = pendingAction == Action::New;
      pendingAction = Action::None;
      if (creating) {
        screen = newModelReturn;
        selection = newModelReturnSelection;
        scroll = newModelReturnScroll;
      } else {
        screen = Screen::ModelActions;
        selection = 0;
      }
    }
  }
  redraw();
}

void V12NativeUI::back()
{
  const auto source = screen;
  const auto destination = systemReturnScreen;
  if (!linePlacementPending(false) && !linePlacementPending(true)) rememberModelPosition();
  backPage();
  if (screen != source && !listReturns.empty() && listReturns.back().child == source) {
    const auto parent = listReturns.back();
    listReturns.pop_back();
    if (screen == parent.parent &&
        (selection == parent.position.selection || screen == Screen::ModelBasics)) {
      selection = parent.position.selection;
      scroll = parent.position.scroll;
      redraw();
    }
  }
  const bool fromLibrary = source == Screen::ModelsTable || source == Screen::ModelsGrid;
  const bool openedLibrary = destination == Screen::ModelsTable || destination == Screen::ModelsGrid;
  if (destination != Screen::Home && screen != Screen::Menu && screen != source &&
      (source == destination || (fromLibrary && openedLibrary))) {
    openSystemMenu();
    redraw();
  }
}

void V12NativeUI::backPage()
{
  if (onSdThemePage()) {
    backSdTheme();
    redraw();
    return;
  }
  if (backNavigation()) {
    redraw();
    return;
  }
#if defined(AFHDS3)
  if (screen == Screen::Afhds) {
    backAfhds();
    redraw();
    return;
  }
#endif
#if defined(LUA_MODEL_SCRIPTS)
  if (backMixerScripts()) {
    redraw();
    return;
  }
#endif
  if (backDeviceTools()) {
    redraw();
    return;
  }
  if (backControls()) {
    redraw();
    return;
  }
#if defined(USBJ_EX)
  if (backUsbJoystick()) {
    redraw();
    return;
  }
#endif
  if (backDashboard()) {
    redraw();
    return;
  }
  if (screen == Screen::Home) return;
  if (screen == Screen::Menu) {
    screen = Screen::Home;
  } else if (screen == Screen::Tools) {
    openSystemMenu();
  } else if (screen == Screen::Diagnostics) {
    screen = Screen::Tools;
    selection = 0;
  } else if (screen == Screen::ModuleVersions || screen == Screen::BuildOptions) {
    selection = screen == Screen::ModuleVersions ? 0 : 1;
    screen = Screen::Version;
    scroll = 0;
  } else if (screen == Screen::Version) {
    screen = Screen::Tools;
    selection = 7;
  } else if (screen == Screen::Reset) {
    screen = Screen::CockpitActions;
    selection = 4;
    actionMessage.clear();
  } else if (screen == Screen::CockpitActions) {
    screen = Screen::Home;
  } else if (screen == Screen::LuaTools) {
    if (luaToolsFromMenu) {
      openSystemMenu();
    } else {
      screen = Screen::Tools;
      selection = 4;
    }
  } else if (screen == Screen::Statistics) {
    screen = Screen::Tools;
    selection = 5;
  } else if (screen == Screen::Calibration) {
    closeCalibration();
  } else if (screen == Screen::TrainerModel || screen == Screen::TrainerRadio) {
    backTrainer();
  } else if (screen == Screen::SdBrowser) {
    openSdParent();
  } else if (screen == Screen::SdActions || screen == Screen::SdNameEntry) {
    finishSdAction("");
  } else if (screen == Screen::SdPreview) {
    screen = Screen::SdBrowser;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::RadioClock) {
    closeRadioClock(false);
  } else if (screen == Screen::RadioSettings) {
    if (radioEditing)
      radioEditing = false;
    else
      closeRadioPage();
  } else if (screen == Screen::DesignPicker) {
    screen = Screen::Palette;
    selection = 0;
  } else if (screen == Screen::Palette) {
    if (editingColor) {
      editingColor = false;
      paletteSaveError = !v12::theme.save();
    } else {
      openSystemMenu();
    }
  } else if (screen == Screen::Confirm) {
    bool creating = pendingAction == Action::New;
    pendingAction = Action::None;
    screen = creating ? newModelReturn : Screen::ModelActions;
    selection = creating ? newModelReturnSelection : 0;
    scroll = creating ? newModelReturnScroll : scroll;
  } else if (screen == Screen::ModelActions) {
    screen = previousScreen;
    selection = modelSelection;
  } else if (screen == Screen::LibraryOptions ||
             screen == Screen::FilterLabels) {
    auto models = libraryModels();
    auto position = std::find(models.begin(), models.end(), libraryReturnModel);
    selection = position == models.end() ?
                (libraryReturnModel ? 0 : models.size()) :
                position - models.begin();
    scroll = std::clamp(libraryReturnScroll, 0, std::max(0, selection));
    screen = previousScreen;
  } else if (screen == Screen::LabelActions) {
    screen = Screen::Labels;
    selection = std::max(0, modelCellManager.getIndexByLabel(selectedLabel));
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::LabelDeleteConfirm) {
    screen = Screen::LabelActions;
    selection = 1;
  } else if (screen == Screen::LabelRenameEntry) {
    screen = Screen::LabelActions;
    selection = 0;
    actionMessage.clear();
  } else if (screen == Screen::ModelBasics) {
    closeModelPage();
  } else if (screen == Screen::ModelSettings) {
    if (modelEditing) {
      v12::modelSection(modelSectionIndex).fields[selection].write(
          modelOriginalValue);
      modelEditing = false;
      storageCheck(true);
    } else if (activeModelBasicsPage() != ModelBasicsRow::Count) {
      closeModelBasicsPage();
    } else {
      closeModelPage();
    }
  } else if (screen == Screen::Outputs) {
    closeModelPage();
  } else if (screen == Screen::NumberSourcePicker) {
    closeNumberSourcePicker(false);
  } else if (screen == Screen::FieldChoice) {
    closeFieldChoice(false);
  } else if (screen == Screen::OutputSettings) {
    if (outputEditing) {
      v12::modelOutputField(selection - 1).write(outputIndex, outputOriginalValue);
      outputEditing = false;
      storageCheck(true);
    } else {
      screen = Screen::Outputs;
      selection = outputIndex;
      scroll = std::max(0, outputIndex - 4);
    }
  } else if (screen == Screen::OutputActions) {
    screen = Screen::Outputs;
    selection = outputIndex;
    scroll = std::max(0, selection - v12::ListMetrics::visible + 1);
  } else if (screen == Screen::OutputNameEntry) {
    screen = Screen::OutputSettings;
    selection = 0;
    actionMessage.clear();
  } else if (screen == Screen::Mixes) {
    if (linePlacementPending(false)) {
      showLineList(false, linePlacement.source, linePlacement.sourceScroll);
      linePlacement = {};
      actionMessage = "PLACEMENT CANCELLED";
    } else {
      closeModelPage();
    }
  } else if (screen == Screen::MixDetails) {
    if (mixEditing) {
      v12::mixField(selection - 3).write(mixIndex, mixOriginalValue);
      mixEditing = false;
      storageCheck(true);
    } else {
      screen = Screen::Mixes;
      selection = mixIndex;
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::MixFlightModes) {
    screen = Screen::MixDetails;
    selection = v12::mixFieldCount() + 3;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::MixNameEntry) {
    screen = Screen::MixDetails;
    selection = 0;
    actionMessage.clear();
  } else if (screen == Screen::MixSourcePicker) {
    screen = Screen::MixDetails;
    selection = 1;
    scroll = 0;
  } else if (screen == Screen::MixSwitchPicker) {
    screen = Screen::MixDetails;
    selection = 2;
    scroll = 0;
  } else if (screen == Screen::MixChannelPicker) {
    screen = Screen::Mixes;
    selection = getMixCount();
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::MixActions) {
    showLineList(false, mixIndex, overlayBaseScroll);
  } else if (screen == Screen::MixDeleteConfirm) {
    screen = Screen::MixActions;
    selection = int(LineAction::Delete);
  } else if (screen == Screen::Inputs) {
    if (linePlacementPending(true)) {
      showLineList(true, linePlacement.source, linePlacement.sourceScroll);
      linePlacement = {};
      actionMessage = "PLACEMENT CANCELLED";
    } else {
      closeModelPage();
    }
  } else if (screen == Screen::InputDetails) {
    if (inputEditing) {
      v12::inputField(selection - 4).write(inputIndex, inputOriginalValue);
      inputEditing = false;
      storageCheck(true);
    } else {
      screen = Screen::Inputs;
      selection = inputIndex;
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::InputFlightModes) {
    screen = Screen::InputDetails;
    selection = v12::inputFieldCount() + 4;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::InputGroupNameEntry ||
             screen == Screen::InputLineNameEntry) {
    const bool groupName = screen == Screen::InputGroupNameEntry;
    screen = Screen::InputDetails;
    selection = groupName ? 0 : 1;
    actionMessage.clear();
  } else if (screen == Screen::InputSourcePicker) {
    screen = Screen::InputDetails;
    selection = 2;
    scroll = 0;
  } else if (screen == Screen::InputSwitchPicker) {
    screen = Screen::InputDetails;
    selection = 3;
    scroll = 0;
  } else if (screen == Screen::InputChannelPicker) {
    screen = Screen::Inputs;
    selection = v12::inputLineCount();
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::InputActions) {
    showLineList(true, inputIndex, overlayBaseScroll);
  } else if (screen == Screen::InputDeleteConfirm) {
    screen = Screen::InputActions;
    selection = int(LineAction::Delete);
  } else if (screen == Screen::FlightModes) {
    closeModelPage();
  } else if (screen == Screen::FlightDetails) {
    if (flightEditing) {
      v12::flightField(selection - 2).write(flightIndex, flightOriginalValue);
      flightEditing = false;
      storageCheck(true);
    } else {
      screen = Screen::FlightModes;
      selection = flightIndex;
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::FlightNameEntry) {
    screen = Screen::FlightDetails;
    selection = 0;
    actionMessage.clear();
  } else if (screen == Screen::FlightSwitchPicker) {
    screen = Screen::FlightDetails;
    selection = 1;
    scroll = 0;
  } else if (screen == Screen::FlightTrim) {
    if (trimEditing) {
      g_model.flightModeData[flightIndex].trim[trimIndex].value =
          trimOriginalValue;
      trimEditing = false;
      storageDirty(EE_MODEL);
      storageCheck(true);
    } else {
      screen = Screen::FlightDetails;
      selection = trimIndex + flightTrimStartRow();
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::FlightTrimModePicker) {
    screen = Screen::FlightTrim;
    selection = 0;
    scroll = 0;
  } else if (screen == Screen::FlightGVars) {
    screen = Screen::FlightDetails;
    selection = flightGVarsRow;
    scroll = 0;
  } else if (screen == Screen::GVars) {
    closeModelPage();
  } else if (screen == Screen::GVarActions) {
    screen = Screen::GVars;
    selection = gvarIndex;
    scroll = std::max(0, selection - v12::ListMetrics::visible + 1);
  } else if (screen == Screen::GVarDetails) {
    if (gvarEditing) {
      v12::gvarField(selection - 1).write(gvarIndex, gvarOriginalValue);
      gvarEditing = false;
      storageCheck(true);
    } else {
      screen = Screen::GVars;
      selection = gvarIndex;
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::GVarNameEntry) {
    screen = Screen::GVarDetails;
    selection = 0;
    actionMessage.clear();
  } else if (screen == Screen::GVarPhaseValue) {
    if (gvarValueEditing) {
      g_model.flightModeData[gvarPhaseIndex].gvars[gvarIndex] =
          gvarValueOriginal;
      gvarValueEditing = false;
      storageDirty(EE_MODEL);
      storageCheck(true);
    } else {
      screen = gvarPhaseReturn;
      selection = screen == Screen::FlightGVars ? gvarIndex : gvarPhaseIndex + 6;
      scroll = std::max(0, selection - visibleRows(screen) + 1);
    }
  } else if (screen == Screen::GVarReferencePicker) {
    screen = Screen::GVarPhaseValue;
    selection = 1;
  } else if (screen == Screen::Curves) {
    closeModelPage();
  } else if (screen == Screen::CurveDetails) {
    if (curveEditing) {
      curveEditing = false;
      actionMessage.clear();
    } else {
      screen = Screen::Curves;
      selection = curveIndex;
      scroll = std::max(0, selection - visibleRows(screen) + 1);
    }
  } else if (screen == Screen::CurveNameEntry) {
    screen = Screen::CurveDetails;
    selection = int(CurveRow::Name);
    actionMessage.clear();
  } else if (screen == Screen::CurveFormulaEntry) {
    screen = Screen::CurveFormula;
    selection = int(CurveFormulaRow::Expression);
    actionMessage.clear();
  } else if (screen == Screen::CurveFormula) {
    if (formulaCountEditing) {
      moveCurveFormula(formulaOriginalCount - formulaCountIndex);
      formulaCountEditing = false;
    } else {
      screen = Screen::CurveDetails;
      selection = int(CurveRow::Formula);
    }
    actionMessage.clear();
  } else if (screen == Screen::CurvePointEdit) {
    if (curvePointEditing) {
      int count = curvePointCount();
      int point = selection == 0 ? count + curvePointIndex - 1 :
                                   curvePointIndex;
      curveAddress(curveIndex)[point] = curvePointOriginalValue;
      curvePointEditing = false;
      storageDirty(EE_MODEL);
      storageCheck(true);
    } else {
      screen = Screen::CurveDetails;
      selection = int(CurveRow::Points);
      scroll = 0;
    }
  } else if (screen == Screen::CurveActions) {
    returnFromCurveActions();
  } else if (screen == Screen::CurvePresetPicker) {
    screen = Screen::CurveActions;
    selection = 1;
  } else if (screen == Screen::CurveClearConfirm) {
    screen = Screen::CurveActions;
    selection = 2;
  } else if (screen == Screen::LogicalSwitches) {
    closeModelPage();
  } else if (screen == Screen::LogicalDetails) {
    if (logicalEditing) {
      v12::logicalWrite(logicalIndex,
                        v12::logicalField(logicalIndex, selection).key,
                        logicalOriginalValue);
      logicalEditing = false;
      storageCheck(true);
    } else {
      screen = Screen::LogicalSwitches;
      selection = logicalIndex;
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::LogicalChoicePicker) {
    screen = Screen::LogicalDetails;
    selection = logicalPickerRow;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::LogicalActions) {
    screen = Screen::LogicalSwitches;
    selection = logicalIndex;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::LogicalClearConfirm) {
    screen = Screen::LogicalActions;
    selection = 2;
  } else if (screen == Screen::SwitchWarnings || screen == Screen::PotWarnings) {
    closeModelBasicsPage();
  } else if (screen == Screen::SpecialFunctions) {
    if (globalFunctions) {
      closeRadioPage();
    } else {
      closeModelPage();
    }
  } else if (screen == Screen::SpecialDetails) {
    if (specialEditing) {
      v12::specialWrite({specialIndex, globalFunctions},
          v12::specialFields({specialIndex, globalFunctions})[selection].key,
          specialOriginalValue);
      specialEditing = false;
      storageCheck(true);
    } else {
      screen = Screen::SpecialFunctions;
      selection = specialIndex;
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::SpecialPicker ||
             screen == Screen::SpecialFilePicker) {
    screen = Screen::SpecialDetails;
    selection = specialPickerRow;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::SpecialActions) {
    screen = Screen::SpecialFunctions;
    selection = specialIndex;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::SpecialClearConfirm) {
    screen = Screen::SpecialActions;
    selection = specialDeleteSlot ? 4 : 2;
  } else if (screen == Screen::TelemetryLive) {
    screen = Screen::Home;
  } else if (screen == Screen::TelemetrySensors) {
    allowNewSensors = false;
    if (telemetryFromLive) {
      screen = Screen::TelemetryLive;
      selection = scroll = 0;
    } else {
      closeModelPage();
    }
  } else if (screen == Screen::SensorDetails) {
    if (sensorEditing) {
      v12::sensorWrite(sensorIndex,
          v12::sensorFields(sensorIndex)[selection - 1].key,
          sensorOriginalValue);
      sensorEditing = false;
      storageCheck(true);
    } else {
      scanTelemetrySensors();
      screen = Screen::TelemetrySensors;
      auto match = std::find(telemetrySlots.begin(),
                             telemetrySlots.end(), sensorIndex);
      selection = match == telemetrySlots.end() ? 1 :
                  static_cast<int>(match - telemetrySlots.begin()) + 2;
      scroll = std::max(0, selection - 7);
    }
  } else if (screen == Screen::SensorPicker) {
    screen = Screen::SensorDetails;
    selection = sensorPickerRow;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::SensorNameEntry) {
    screen = Screen::SensorDetails;
    selection = 0;
    scroll = 0;
    actionMessage.clear();
  } else if (screen == Screen::SensorActions) {
    scanTelemetrySensors();
    screen = Screen::TelemetrySensors;
    auto match = std::find(telemetrySlots.begin(),
                           telemetrySlots.end(), sensorIndex);
    selection = match == telemetrySlots.end() ? 1 :
                static_cast<int>(match - telemetrySlots.begin()) + 2;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::SensorDeleteConfirm) {
    if (deleteAllSensors) {
      screen = Screen::TelemetrySensors;
      selection = telemetrySlots.size() + 2;
      scroll = std::max(0, selection - v12::ListMetrics::visible + 1);
      deleteAllSensors = false;
    } else {
      screen = Screen::SensorActions;
      selection = 1;
    }
  } else if (screen == Screen::RfModule) {
    if (rfEditing) {
      v12::rfWrite(rfModule, v12::rfFields(rfModule)[selection].key,
                   rfOriginalValue);
      rfEditing = false;
      storageCheck(true);
    } else {
      v12::rfStop(rfModule);
      closeModelBasicsPage();
    }
  } else if (screen == Screen::RfPicker) {
    screen = Screen::RfModule;
    selection = rfPickerRow;
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::RfFailsafe) {
    screen = Screen::RfModule;
    auto fields = v12::rfFields(rfModule);
    auto match = std::find_if(fields.begin(), fields.end(), [](const auto& field) {
      return field.key == v12::RfKey::CustomFailsafe;
    });
    selection = match == fields.end() ? 0 : match - fields.begin();
    scroll = std::max(0, selection - 7);
  } else if (screen == Screen::RfFailsafeValue) {
    if (rfChannelEditing) {
      g_model.failsafeChannels[rfChannel] = rfChannelOriginal;
      storageDirty(EE_MODEL);
      rfChannelEditing = false;
      storageCheck(true);
    } else {
      screen = Screen::RfFailsafe;
      selection = 1 + rfChannel - v12::failsafeFirstChannel(rfModule);
      scroll = std::max(0, selection - visibleRows(screen) + 1);
    }
  } else if (screen == Screen::TimerList) {
    closeModelBasicsPage();
  } else if (screen == Screen::TimerDetail) {
    if (editingTimerField) {
      editingTimerField = false;
      storageCheck(true);
    } else {
      screen = Screen::TimerList;
      selection = timerIndex;
      storageCheck(true);
    }
  } else if (screen == Screen::TimerNameEntry) {
    screen = Screen::TimerDetail;
    selection = 0;
    scroll = 0;
    actionMessage.clear();
  } else if (screen == Screen::TimerTimeEdit) {
    screen = Screen::TimerDetail;
    selection = 3;
    scroll = 0;
  } else if (screen == Screen::TimerSwitchPicker) {
    screen = Screen::TimerDetail;
    selection = 2;
    scroll = 0;
  } else if (screen == Screen::TrimSettings) {
    closeModelBasicsPage();
  } else if (screen == Screen::TrimResetConfirm) {
    screen = Screen::TrimSettings;
    selection = listItemCount() - 1;
    scroll = std::max(0, selection - v12::ListMetrics::visible + 1);
  } else if (screen == Screen::ModelNameEntry) {
    screen = Screen::ModelBasics;
    selection = scroll = 0;
    actionMessage.clear();
  } else if (screen == Screen::SplashPicker) {
    closeSplashPicker();
  } else if (screen == Screen::BitmapPicker) {
    closeModelBasicsPage();
  } else if (screen == Screen::Labels) {
    if (labelsReturn == Screen::ModelActions) {
      auto models = libraryModels();
      auto position = std::find(models.begin(), models.end(), labelModel);
      if (position == models.end()) {
        screen = previousScreen;
        selection = std::min<int>(modelSelection, models.size());
      } else {
        modelSelection = position - models.begin();
        screen = Screen::ModelActions;
        selection = 2;
      }
    } else {
      closeModelBasicsPage();
    }
    actionMessage.clear();
  } else if (screen == Screen::LibraryLabelEntry) {
    screen = Screen::LibraryOptions;
    selection = 3;
    scroll = 0;
    actionMessage.clear();
  } else if (screen == Screen::LabelEntry) {
    screen = Screen::Labels;
    selection = modelCellManager.getLabels().size();
    scroll = std::max(0, selection - 7);
    actionMessage.clear();
  } else if (screen == Screen::SortModels) {
    screen = Screen::LibraryOptions;
    selection = 0;
    scroll = 0;
  } else if (screen == Screen::TemplateFiles) {
    screen = Screen::NewModelSources;
    selection = folderSelection;
    scroll = std::max(0, folderSelection - 4);
  } else if (screen == Screen::NewModelSources) {
    screen = previousScreen;
    selection = libraryModels().size();
    scroll = std::max(0, selection - 5);
  } else {
    openSystemMenu();
  }
  redraw();
}

void V12NativeUI::openRadioClock()
{
  v12::readRadioClock(clockParts);
  clockParts[0] = std::clamp(clockParts[0], v12::radioClockMinYear, v12::radioClockMaxYear);
  clockParts[2] = std::min(clockParts[2], v12::radioClockDays(clockParts[0], clockParts[1]));
  screen = Screen::RadioClock;
  selection = scroll = 0;
}

void V12NativeUI::closeRadioClock(bool save)
{
  if (save) v12::writeRadioClock(clockParts);
  screen = overlayBaseScreen;
  selection = overlayBaseSelection;
  scroll = overlayBaseScroll;
}

void V12NativeUI::onRotate(int16_t steps)
{
  if (textKeys) {
    while (steps > 0) { moveTextKeyboard(LV_KEY_RIGHT); --steps; }
    while (steps < 0) { moveTextKeyboard(LV_KEY_LEFT); ++steps; }
    return;
  }
  if (screen == Screen::ColorPicker) {
    while (steps > 0) { moveColorPicker(1); --steps; }
    while (steps < 0) { moveColorPicker(-1); ++steps; }
    redraw();
    return;
  }
  while (steps > 0) { move(1); --steps; }
  while (steps < 0) { move(-1); ++steps; }
}

const v12::IndexedSettingField* V12NativeUI::numberSourceField(int& index) const
{
  const v12::IndexedSettingField* field = nullptr;
  if (screen == Screen::OutputSettings && selection > 0) {
    index = outputIndex;
    field = &v12::modelOutputField(selection - 1);
  } else if (screen == Screen::MixDetails && selection >= 3 && selection < v12::mixFieldCount() + 3) {
    index = mixIndex;
    field = &v12::mixField(selection - 3);
  } else if (screen == Screen::InputDetails && selection >= 4 && selection < v12::inputFieldCount() + 4) {
    index = inputIndex;
    field = &v12::inputField(selection - 4);
  }
  if (!field || !field->source || (field->source->available && !field->source->available(index)))
    return nullptr;
  return field;
}

bool V12NativeUI::openNumberSourcePicker()
{
  int index = 0;
  const auto* field = numberSourceField(index);
  if (!field || editingValue()) return false;

  numberSources.clear();
  numberSources.push_back(0);
  for (int source = MIXSRC_FIRST; source <= INPUTSRC_LAST; ++source) {
    if (!isSourceAvailable(source)) continue;
    numberSources.push_back(source);
    numberSources.push_back(-source);
  }
  const int currentSource = v12::settingFieldSource(*field, index);
  const auto match = std::find(numberSources.begin(), numberSources.end(), currentSource);
  overlayBaseScreen = screen;
  overlayBaseSelection = selection;
  overlayBaseScroll = scroll;
  screen = Screen::NumberSourcePicker;
  selection = match == numberSources.end() ? 0 : match - numberSources.begin();
  scroll = std::max(0, selection - visibleRows(screen) + 1);
  beginControlSelection(v12::ControlChoice::Source, numberSources);
  return true;
}

void V12NativeUI::closeNumberSourcePicker(bool apply)
{
  const int source = numberSources[selection];
  screen = overlayBaseScreen;
  selection = overlayBaseSelection;
  scroll = overlayBaseScroll;
  int index = 0;
  const auto* field = numberSourceField(index);
  if (!apply || !field) return;
  if (source) {
    field->source->write(index, source);
    storageDirty(EE_MODEL);
  } else if (v12::settingFieldSource(*field, index)) {
    const int low = field->lowerBound ? field->lowerBound(index) : field->minimum;
    const int high = field->upperBound ? field->upperBound(index) : field->maximum;
    field->write(index, std::clamp(field->read(index), low, high));
  }
  storageCheck(true);
}

bool V12NativeUI::openFieldChoice(const char* label, int current, int minimum, int maximum,
                                 const std::function<std::string(int)>& text,
                                 std::function<void(int)> apply,
                                 const std::function<bool(int)>& available, int step)
{
  if (maximum - minimum < 2 * step) return false;
  fieldChoiceLabels.clear();
  fieldChoiceValues.clear();
  for (int value = minimum; value <= maximum; value += step) {
    if (available && !available(value)) continue;
    fieldChoiceLabels.push_back(text(value));
    fieldChoiceValues.push_back(value);
  }
  if (fieldChoiceValues.size() < 2) return false;

  const auto match = std::find(fieldChoiceValues.begin(), fieldChoiceValues.end(), current);
  overlayBaseScreen = screen;
  overlayBaseSelection = selection;
  overlayBaseScroll = scroll;
  fieldChoiceHeading = label;
  fieldChoiceApply = std::move(apply);
  screen = Screen::FieldChoice;
  selection = match == fieldChoiceValues.end() ? 0 : match - fieldChoiceValues.begin();
  scroll = std::max(0, selection - visibleRows(screen) + 1);
  return true;
}

bool V12NativeUI::openFieldChoice(const v12::SettingField& field)
{
  if (!field.choices && !field.choice) return false;
  const bool opened = openFieldChoice(field.label, field.read(), field.minimum, field.maximum,
      [&field](int value) {
        if (field.controlChoice == v12::ControlChoice::Source) return sourceChoiceText(value);
        return v12::settingFieldText(field, value);
      }, field.write, field.available, field.step);
  if (opened) beginControlSelection(field.controlChoice, fieldChoiceValues);
  return opened;
}

bool V12NativeUI::openFieldChoice(const v12::IndexedSettingField& field, int index)
{
  if (!field.choices && (!field.choiceText || (field.hasChoices && !field.hasChoices(index)))) return false;
  const int low = field.lowerBound ? field.lowerBound(index) : field.minimum;
  const int high = field.upperBound ? field.upperBound(index) : field.maximum;
  return openFieldChoice(field.label, field.read(index), low, high,
                         [&field, index](int value) {
                           return field.choiceText ? field.choiceText(index, value) :
                                  v12::settingFieldText(field, index, value);
                         },
                         [field, index](int value) { field.write(index, value); },
                         [available = field.available, index](int value) {
                           return !available || available(index, value);
                         },
                         field.step);
}

void V12NativeUI::closeFieldChoice(bool apply)
{
  const int value = fieldChoiceValues[selection];
  screen = overlayBaseScreen;
  selection = overlayBaseSelection;
  scroll = overlayBaseScroll;
  auto write = std::move(fieldChoiceApply);
  if (apply && write) {
    write(value);
    storageCheck(true);
  }
}

void V12NativeUI::onKey(event_t event)
{
  if (textKeys) {
    textKeyboardKey(event);
    return;
  }
  if (screen == Screen::ColorPicker) {
    colorPickerKey(event);
    return;
  }
  if (screen == Screen::Diagnostics && handleDiagnosticKey(event)) return;
  if (screen == Screen::Calibration && event != EVT_KEY_BREAK(KEY_ENTER) &&
      event != EVT_KEY_BREAK(KEY_EXIT)) return;
  if (event == EVT_KEY_BREAK(KEY_SYS) || event == EVT_KEY_LONG(KEY_SYS) ||
      event == EVT_KEY_BREAK(KEY_MODEL) || event == EVT_KEY_LONG(KEY_MODEL) ||
      event == EVT_KEY_BREAK(KEY_TELE) || event == EVT_KEY_LONG(KEY_TELE)) {
    if (!linePlacementPending(false) && !linePlacementPending(true)) rememberModelPosition();
    listReturns.clear();
    linePlacement = {};
  }
  if (event == EVT_KEY_BREAK(KEY_SYS) && isMainView()) {
    openRadioFromDashboard();
    redraw();
    return;
  }
  if (runShortcut(event)) {
    systemReturnScreen = Screen::Home;
    if (screen != Screen::TelemetrySensors) allowNewSensors = false;
    if ((event & _MSK_KEY_FLAGS) == _MSK_KEY_LONG) killEvents(EVT_KEY_MASK(event));
    redraw();
    return;
  }
  if (event == EVT_KEY_LONG(KEY_EXIT) && screen == Screen::GhostMenu) {
    backDeviceTools(true);
    killEvents(KEY_EXIT);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && (screen == Screen::Home || screen == Screen::Dashboard)) {
    if (screen == Screen::Dashboard) openDashboardSetup(false);
    else {
      screen = Screen::CockpitActions;
      selection = scroll = 0;
      actionMessage.clear();
    }
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && openNumberSourcePicker()) {
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::Outputs) {
    outputIndex = selection;
    screen = Screen::OutputActions;
    selection = scroll = 0;
    actionMessage.clear();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::GVars) {
    gvarIndex = selection;
    screen = Screen::GVarActions;
    selection = scroll = 0;
    actionMessage.clear();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) &&
             (screen == Screen::ModelsTable || screen == Screen::ModelsGrid) &&
             selection < int(libraryModels().size())) {
    previousScreen = screen;
    modelSelection = selection;
    screen = Screen::ModelActions;
    selection = 0;
    actionMessage.clear();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::Favorites) {
    openNavigationPicker();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::SdBrowser) {
    openSdActions();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::TelemetrySensors &&
      selection >= 2 && selection - 2 < static_cast<int>(telemetrySlots.size())) {
    sensorIndex = telemetrySlots[selection - 2];
    screen = Screen::SensorActions;
    selection = 0;
    actionMessage.clear();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::SpecialFunctions) {
    specialIndex = selection;
    screen = Screen::SpecialActions;
    selection = scroll = 0;
    actionMessage.clear();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::SwitchWarnings) {
    v12::captureSwitchWarnings();
    storageCheck(true);
    actionMessage = "CURRENT STATES CAPTURED";
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::LogicalSwitches) {
    logicalIndex = selection;
    screen = Screen::LogicalActions;
    selection = 0;
    actionMessage.clear();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::Curves) {
    curveIndex = selection;
    openCurveActions(false);
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::Inputs &&
      (selection < v12::inputLineCount() || linePlacementPending(true))) {
    if (!linePlacementPending(true)) openLineActions(true);
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::Mixes &&
      (selection < getMixCount() || linePlacementPending(false))) {
    if (!linePlacementPending(false)) openLineActions(false);
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_ENTER) && screen == Screen::Labels &&
      selection < static_cast<int>(modelCellManager.getLabels().size())) {
    selectedLabel = modelCellManager.getLabels()[selection];
    screen = Screen::LabelActions;
    selection = 0;
    actionMessage.clear();
    killEvents(KEY_ENTER);
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_PAGEUP) || event == EVT_KEY_LONG(KEY_PAGEDN)) {
    if (screen == Screen::ModelsTable || screen == Screen::ModelsGrid) openLibraryOptions();
    killEvents(event == EVT_KEY_LONG(KEY_PAGEDN) ? KEY_PAGEDN : KEY_PAGEUP);
  } else if (event == EVT_KEY_BREAK(KEY_TELE)) {
    if (screen == Screen::Spectrum || screen == Screen::GhostMenu) backDeviceTools(true);
    if (screen == Screen::RfModule || screen == Screen::RfPicker ||
        screen == Screen::RfFailsafe || screen == Screen::RfFailsafeValue)
      v12::rfStop(rfModule);
    if (screen == Screen::TelemetrySensors) allowNewSensors = false;
    scanTelemetrySensors();
    screen = Screen::TelemetryLive;
    selection = scroll = 0;
    redraw();
  } else if (event == EVT_KEY_LONG(KEY_SYS)) {
    if (screen == Screen::Spectrum || screen == Screen::GhostMenu) backDeviceTools(true);
    if (screen == Screen::RfModule || screen == Screen::RfPicker ||
        screen == Screen::RfFailsafe || screen == Screen::RfFailsafeValue)
      v12::rfStop(rfModule);
    openLuaTools(true);
    killEvents(KEY_SYS);
    redraw();
  } else if (event == EVT_KEY_BREAK(KEY_SYS)) {
    if (screen == Screen::Spectrum || screen == Screen::GhostMenu) backDeviceTools(true);
    if (screen == Screen::RfModule || screen == Screen::RfPicker ||
        screen == Screen::RfFailsafe || screen == Screen::RfFailsafeValue)
      v12::rfStop(rfModule);
    openSystemMenu();
    redraw();
  } else if (event == EVT_KEY_BREAK(KEY_MODEL)) {
    if (screen == Screen::Spectrum || screen == Screen::GhostMenu) backDeviceTools(true);
    if (screen == Screen::RfModule || screen == Screen::RfPicker ||
        screen == Screen::RfFailsafe || screen == Screen::RfFailsafeValue)
      v12::rfStop(rfModule);
    openModels();
    redraw();
  } else if (event == EVT_KEY_BREAK(KEY_PAGEUP) ||
             event == EVT_KEY_BREAK(KEY_PAGEDN)) {
    changeSection(event == EVT_KEY_BREAK(KEY_PAGEDN) ? 1 : -1);
  } else if (event == EVT_KEY_BREAK(KEY_ENTER)) {
    const Screen source = screen;
    const int sourceSelection = selection;
    const int sourceScroll = scroll;
    activate();
    if (screen != source && design.active() == v12::Design::Fusion &&
        !isInlineOverlayScreen(source) && !isInlineOverlayScreen(screen)) {
      while (!listReturns.empty() && listReturns.back().child != source) listReturns.pop_back();
      const auto ancestor = std::find_if(listReturns.rbegin(), listReturns.rend(),
                                         [this](const auto& entry) { return entry.parent == screen; });
      if (ancestor == listReturns.rend()) {
        listReturns.push_back({source, screen, {sourceSelection, sourceScroll}});
      } else {
        listReturns.erase(ancestor.base() - 1, listReturns.end());
      }
    }
    if (screen != source && isInlineOverlayScreen(screen) &&
        source != Screen::SdActions && source != Screen::InputActions && source != Screen::MixActions) {
      overlayBaseScreen = source;
      overlayBaseSelection = sourceSelection;
      overlayBaseScroll = sourceScroll;
      if (isKeyboardScreen(screen)) openTextKeyboard();
      redraw();
    }
  } else if (event == EVT_KEY_BREAK(KEY_EXIT)) {
    back();
  }
}
