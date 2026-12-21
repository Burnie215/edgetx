/*
 * HelloRadio V12 independent keyboard UI.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <lvgl/lvgl.h>
#include <array>
#include <functional>
#include <string>
#include <vector>
#include "dataconstants.h"
#include "keys.h"
#include "ui_components.h"
#include "design_canvas.h"
#include "design_cockpit.h"
#include "flight_vtx.h"
#include "design_pages.h"
#include "radio_fields.h"
#include "model_fields.h"
#include "model_mixes_fields.h"
#include "model_logical.h"
#include "model_preflight.h"
#include "model_special.h"
#include "model_telemetry.h"
#include "model_rf.h"

class ModelCell;
class LayoutFactory;
class WidgetFactory;
class Window;
namespace v12 {
class Painter;
}

class V12NativeUI
{
 public:
  static V12NativeUI* instance();
  static void create(lv_obj_t* parent);
  static void destroy();
  static void requestMainView(uint8_t view);
  static v12::Design surfaceDesign();

  void onKey(event_t event);
  void onRotate(int16_t steps);
  void openCalibration(bool startup);
  void updateDashboardScripts();

 private:
  explicit V12NativeUI(lv_obj_t* parent);
  static void drawEvent(lv_event_t* event);
  static void destroyEvent(lv_event_t* event);
  void draw(lv_draw_ctx_t* ctx);
  void drawPage(lv_draw_ctx_t* ctx);
  v12::Painter detailPainter(lv_draw_ctx_t* ctx, v12::PagePosition pages = {}) const
  {
    return v12::Painter(ctx, design.active(), pages, pages.count ? v12::SectionTabs{} : sectionTabs(),
                        isMainView());
  }
  bool drawDesignPage(lv_draw_ctx_t* ctx);
  void drawDesignModels(lv_draw_ctx_t* ctx, v12::DesignCanvas& ui);
  std::array<int, v12::mixPlotPoints> mixSamples(int index) const;
  void drawDesignMixer(v12::DesignCanvas& ui, bool editor);
  void drawDesignChoice(lv_draw_ctx_t* ctx, const char* heading,
                        const std::vector<std::string>& choices,
                        const std::vector<bool>& enabled = {});
  void openTextKeyboard();
  void closeTextKeyboard();
  void textKeyboardKey(event_t event);
  void moveTextKeyboard(char direction);
  void finishTextKeyboard(bool apply);
  int textCapacity() const;
  int controlTextCapacity() const;
  int mainViewCount() const;
  void drawConfirmation(lv_draw_ctx_t* ctx);
  void drawInlineOverlay(lv_draw_ctx_t* ctx);
  void redraw();
  void move(int direction);
  void changeSection(int direction);
  int listItemCount() const;
  const v12::IndexedSettingField* numberSourceField(int& index) const;
  bool openNumberSourcePicker();
  void closeNumberSourcePicker(bool apply);
  bool openFieldChoice(const char* label, int current, int minimum, int maximum,
                       const std::function<std::string(int)>& text, std::function<void(int)> apply,
                       const std::function<bool(int)>& available = {}, int step = 1);
  bool openFieldChoice(const v12::SettingField& field);
  bool openFieldChoice(const v12::IndexedSettingField& field, int index);
  void closeFieldChoice(bool apply);
  bool editingValue() const;
  void activate();
  void back();
  void backPage();
  void openNewModelSources();
  void scanTemplateFolders();
  void scanTemplateFiles();
  void createNewModel();
  void saveModelTemplate(ModelCell* model);
  void finishLabelEntry();
  void finishLabelRename();
  void finishModelNameEntry();
  void finishOutputNameEntry();
  void finishMixNameEntry();
  void scanMixSources();
  void scanInputSources();
  void finishInputNameEntry();
  void finishFlightNameEntry();
  void scanTrimModes();
  std::string trimModeText(int mode) const;
  void finishGVarNameEntry();
  static std::string gvarValueText(int index, int phase, bool showUnit = true);
  static int gvarReferenceTarget(int index, int phase);
  void captureFailsafeOutputs();
  void gvarSetReference(int phase, int target);
  int curvePointCount() const;
  int curvePointX(int point) const;
  int curvePresetY(int point, int angle) const;
  void drawCurvePresetGraph(v12::Painter& ui, int x, int y, int width, int height) const;
  bool changeCurvePointCount(int count);
  bool changeCurveType(int type);
  void applyCurvePreset(int angle);
  void finishCurveNameEntry();
  void openCurveActions(bool fromEditor);
  void returnFromCurveActions();
  void openCurveFormula();
  void moveCurveFormula(int direction);
  void activateCurveFormula();
  void finishCurveFormulaEntry(const std::string& value);
  void drawCurveFormula(v12::Painter& ui) const;
  bool curvePointXEditable() const;
  void scanLogicalChoices();
  void scanTelemetrySensors();
  void refreshSensorDiscovery();
  void finishTimerNameEntry();
  void scanTimerSwitches();
  bool openTimerChoice();
  static const char* timerChoiceText(int row, int value);
  static const char* trimChoiceText(int row, int value);
  std::vector<ModelCell*> libraryModels();
  bool libraryFiltered() const;
  std::vector<std::string> activeFilterNames() const;
  void setFilterNames(const std::vector<std::string>& names);
  void scanBitmapFiles(size_t nameLimit = LEN_BITMAP_NAME);
  void openSplashPicker();
  void selectSplashImage();
  void closeSplashPicker();
  void openLibraryOptions();
  void openSort();
  void applySort();
  void drawBitmapImage(lv_draw_ctx_t* ctx, int slot, const char* filename,
                       int x, int y);
  void drawModelImage(lv_draw_ctx_t* ctx, int slot, ModelCell* model,
                      int x, int y, int width = 93, int height = 58);
  void scanSdDirectory();
  void openSpecialFilePicker();
  void sampleCalibration();
  void advanceCalibration();
  void closeCalibration();
  void drawCalibration(lv_draw_ctx_t* ctx);
  void openTrainer(bool model);
  void moveTrainer(int direction);
  void activateTrainer();
  void backTrainer();
  void drawTrainer(lv_draw_ctx_t* ctx);
  void openLuaTools(bool fromMenu);
  void runLuaToolAtSelection();
  void drawStatistics(lv_draw_ctx_t* ctx);
  void openDiagnostics();
  void moveDiagnostics(int direction);
  void activateDiagnostics();
  bool handleDiagnosticKey(event_t event);
  void sampleDiagnostics();
  void drawDiagnostics(lv_draw_ctx_t* ctx);
  void drawDiagnosticPower(v12::Painter& ui);
  void drawDiagnosticAnalog(v12::Painter& ui, bool range);
  void drawDiagnosticInputs(v12::Painter& ui);
  void drawDiagnosticFunctionSwitches(v12::Painter& ui);
  void drawDiagnosticPerformance(v12::Painter& ui);
  void openUsbJoystick();
  bool moveUsbJoystick(int direction);
  bool activateUsbJoystick();
  bool backUsbJoystick();
  bool drawUsbJoystick(lv_draw_ctx_t* ctx);
  void openControls(bool forModel);
  bool moveControls(int direction);
  bool activateControls();
  bool backControls();
  bool drawControls(lv_draw_ctx_t* ctx);
  bool moveDeviceTools(int direction, bool horizontal = false);
  bool activateDeviceTools();
  bool backDeviceTools(bool close = false);
  bool drawDeviceTools(lv_draw_ctx_t* ctx);
  void refreshDeviceTools();
#if defined(AFHDS3)
  void openAfhds(bool sensors);
  void moveAfhds(int direction);
  void activateAfhds();
  void backAfhds();
  void drawAfhds(lv_draw_ctx_t* ctx);
#endif
  void openMixerScripts();
  bool moveMixerScripts(int direction);
  bool activateMixerScripts();
  bool backMixerScripts();
  bool drawMixerScripts(lv_draw_ctx_t* ctx);
  static std::vector<std::string> filesByExtension(const std::string& path, const char* extensions, size_t limit);
  bool isMainView() const;
  int mainViewIndex() const;
  void drawMainViewPages(v12::Painter& ui);
  void openDashboardSetup(bool showList);
  bool moveDashboard(int direction);
  void drawControlMonitor(lv_draw_ctx_t* ctx);
  void sampleControlGimbals();
  uint32_t lastDashboardHeaderRefresh = 0;
  struct GimbalTrail {
    static constexpr unsigned capacity = 24;
    struct Sample {
      lv_point_t position;
      uint32_t time;
    };
    std::array<Sample, capacity> samples{};
    unsigned next = 0;
    unsigned count = 0;
    void clear() { next = count = 0; }
    void add(lv_point_t position, uint32_t time);
    const Sample& at(unsigned index) const;
  };
  static void drawControlGimbal(lv_draw_ctx_t* ctx, v12::Painter& ui, int x, int y, int size,
                                lv_point_t current, const GimbalTrail& trail);
  static bool physicalTrimPressed(int trim, bool positive);
  void changeMainView(int direction);
  bool activateDashboard();
  bool backDashboard();
  bool drawDashboardPage(lv_draw_ctx_t* ctx);
  void drawDashboardLayoutChoices(v12::Painter& ui, int first);
  void pollMainViewRequest();
  void closeDashboardScripts();
  void drawDashboardWidget(lv_draw_ctx_t* ctx, int modelScreen, int zone,
                           int x, int y, int width, int height);
  void openSdEntry();
  void openSdParent();
  int sdItemCount() const;
  void openSdActions();
  void applySdAction();
  void saveSdName();
  void finishSdAction(const char* status);
  std::string sdFullPath(const std::string& name) const;

  enum class Screen : uint8_t { Home, Menu, ModelsTable, ModelsGrid,
                                ModelActions, Confirm, Palette, DesignPicker,
                                NewModelSources, TemplateFiles,
                                Labels, LabelEntry, SortModels,
                                ModelBasics, ModelNameEntry, BitmapPicker, SplashPicker,
                                TrimSettings, TrimResetConfirm, LibraryOptions, FilterLabels,
                                LabelActions, LabelRenameEntry,
                                LabelDeleteConfirm, TimerList, TimerDetail,
                                TimerNameEntry, TimerTimeEdit,
                                TimerSwitchPicker,
                                RadioSettings, RadioClock, Tools,
                                Diagnostics, Calibration, TrainerModel, TrainerRadio,
                                LuaTools, Statistics, Version, ModuleVersions, BuildOptions, CockpitActions, Reset,
                                Favorites, KeyShortcuts, NavigationPicker,
                                SdBrowser, SdPreview, SdActions,
                                SdNameEntry,
                                ModelSettings, Outputs, OutputSettings, OutputActions, NumberSourcePicker,
                                OutputNameEntry, Mixes, MixDetails,
                                MixNameEntry, MixSourcePicker,
                                MixSwitchPicker, MixChannelPicker,
                                MixActions, MixDeleteConfirm,
                                Inputs, InputDetails,
                                InputGroupNameEntry, InputLineNameEntry,
                                InputSourcePicker, InputSwitchPicker,
                                InputChannelPicker, InputActions,
                                InputDeleteConfirm, FlightModes,
                                FlightDetails, FlightNameEntry,
                                FlightSwitchPicker, FlightTrim,
                                FlightTrimModePicker, FlightGVars, GVars, GVarActions, GVarDetails,
                                GVarNameEntry, GVarPhaseValue,
                                GVarReferencePicker, Curves, CurveDetails,
                                CurveNameEntry, CurvePointEdit, CurveFormula, CurveFormulaEntry,
                                CurveActions, CurvePresetPicker,
                                CurveClearConfirm, LogicalSwitches,
                                LogicalDetails, LogicalChoicePicker,
                                LogicalActions, LogicalClearConfirm,
                                SwitchWarnings, PotWarnings,
                                MixFlightModes, InputFlightModes,
                                SpecialFunctions, SpecialDetails,
                                SpecialPicker, SpecialFilePicker,
                                SpecialActions, SpecialClearConfirm,
                                TelemetryLive, TelemetrySensors, SensorDetails,
                                SensorPicker, SensorNameEntry,
                                SensorActions, SensorDeleteConfirm,
                                RfModule, RfPicker, RfFailsafe,
                                RfFailsafeValue, Dashboard, ChannelMonitor,
                                LogicalMonitor, UsbJoystick, UsbChannel, DashboardList, DashboardSetup,
                                DashboardZone, DashboardChoice, DashboardText, DashboardApps,
                                ControlsList, ControlsEditor, ControlsText,
                                DeviceTools, Locator, Spectrum, GhostMenu, Afhds,
                                MixerScriptList, MixerScriptEdit, MixerScriptChoice, MixerScriptName,
                                ControlMonitor, FieldChoice,
                                ColorPicker, SdThemeList, SdThemeActions, SdThemeEditor, SdThemeText,
                                LibraryLabelEntry };
  enum class Action : uint8_t { None, Select, Duplicate, Delete, New,
                                SaveTemplate };
  enum class PreviewPlacement { None, Top, Right };
  static bool isMainView(Screen page);
  static PreviewPlacement previewPlacement(Screen value);
  int visibleRows(Screen value) const;
  enum class LineAction : uint8_t {
    Duplicate, InsertBefore, InsertAfter, Copy, Move, Delete, MoveUp, MoveDown,
    ToggleMonitors
  };
  enum class LineEdit { None, Copy, Move, Insert };
  struct PlacementRow {
    int channel;
    int line;
  };
  struct PlacementTarget {
    int row;
    int insertion;
    bool after;
  };
  struct LinePlacement {
    LineEdit edit = LineEdit::None;
    int source = -1;
    int sourceScroll = 0;
    bool input = false;
    std::string model;
    std::vector<PlacementRow> rows;
    std::vector<PlacementTarget> targets;
    int target = 0;
  };
  static constexpr const char* lineActionNames[] = {
      "Duplicate", "Insert before", "Insert after", "Copy", "Move",
      "Delete", "Move up", "Move down", "Show mixer monitors"};
  bool lineActionEnabled(bool input, LineAction action) const;
  bool linePlacementPending(bool input) const;
  int lineListCount(bool input) const;
  void beginLinePlacement(bool input, LineEdit edit, int source, bool after);
  void selectPlacementTarget(int target);
  void changePlacementSide(int direction);
  void commitLinePlacement(bool input);
  void openLineActions(bool input);
  void activateLineAction(bool input);
  void placeLine(bool input, int target, int channel, int offset);
  void showLineList(bool input, int row, int offset);
  LinePlacement linePlacement;
  static bool isKeyboardScreen(Screen value);
  static bool isChoiceOverlayScreen(Screen value);
  static bool isConfirmationScreen(Screen value);
  static bool isInlineOverlayScreen(Screen value);
  Screen screen = Screen::Home;
  struct ControlSelection {
    Screen screen = Screen::Home;
    v12::ControlChoice kind = v12::ControlChoice::None;
    const std::vector<int>* values = nullptr;
    std::array<int16_t, MAX_CALIB_ANALOG_INPUTS> analogs{};
    std::array<int8_t, MAX_SWITCHES> switches{};
    std::array<uint8_t, MAX_POTS> potPositions{};
    std::array<bool, MAX_TRIMS * 2> trimKeys{};
  };
  ControlSelection controlSelection;
  void beginControlSelection(v12::ControlChoice kind, const std::vector<int>& values);
  bool sampleControlSelection(bool initial = false);
  static std::string sourceChoiceText(int value);
  static std::string switchChoiceText(int value);
  enum class DiagnosticPage { Power, Analog, Range, Inputs, Switches, Performance, Count };
  struct AnalogDiagnosticSample {
    std::array<int, 8> latest{};
    int low = 0;
    int high = 0;
  };
  DiagnosticPage diagnosticPage = DiagnosticPage::Power;
  bool diagnosticKeyTest = false;
  unsigned diagnosticSampleIndex = 0;
  unsigned diagnosticSampleCount = 0;
  std::array<AnalogDiagnosticSample, MAX_CALIB_ANALOG_INPUTS> diagnosticAnalogs{};
  Screen overlayBaseScreen = Screen::Home;
  std::string fieldChoiceHeading;
  std::vector<std::string> fieldChoiceLabels;
  std::vector<int> fieldChoiceValues;
  std::function<void(int)> fieldChoiceApply;
  int overlayBaseSelection = 0;
  int overlayBaseScroll = 0;
  Screen previousScreen = Screen::ModelsTable;
  Screen labelsReturn = Screen::ModelActions;
  Screen newModelReturn = Screen::NewModelSources;
  Action pendingAction = Action::None;
  lv_obj_t* canvas = nullptr;
  lv_timer_t* refreshTimer = nullptr;
  lv_timer_t* flightAttitudeTimer = nullptr;
  v12::FlightAttitude flightAttitude;
  int selection = 0;
  int scroll = 0;
  int modelSelection = 0;
  enum class SystemTab { Favorites, Model, Radio, Screens, Tools, Count };
  static constexpr v12::DesignIcon systemIcons[] = {
      v12::DesignIcon::Star, v12::DesignIcon::Model, v12::DesignIcon::Radio,
      v12::DesignIcon::Screen, v12::DesignIcon::Tools};
  static_assert(std::size(systemIcons) == static_cast<int>(SystemTab::Count));
  static constexpr v12::DesignIcon radioIcons[] = {
      v12::DesignIcon::Settings, v12::DesignIcon::Sound, v12::DesignIcon::Screen,
      v12::DesignIcon::Warning, v12::DesignIcon::Radio};
  static_assert(std::size(radioIcons) == static_cast<int>(v12::RadioPage::Count));
  struct TabPosition {
    int selection = 0;
    int scroll = 0;
  };
  struct ListReturn {
    Screen parent;
    Screen child;
    TabPosition position;
  };
  std::vector<ListReturn> listReturns;
  std::vector<std::pair<Screen, TabPosition>> modelPositions;
  std::string positionModel;
  struct SystemEntry {
    std::string label;
    v12::DesignIcon icon;
    int destination;
    Screen screen = Screen::Home;
    std::string tool{};
    int argument = 0;
  };
  SystemTab systemTab = SystemTab::Model;
  std::array<TabPosition, static_cast<int>(SystemTab::Count)> systemPositions{};
  std::vector<SystemEntry> systemMenuEntries;
  Screen systemReturnScreen = Screen::Home;
  std::string lastRadioMenu;
  v12::RadioPage radioPage = v12::RadioPage::General;
  std::array<TabPosition, static_cast<int>(v12::RadioPage::Count)> radioPositions{};
  std::array<bool, int(v12::RadioFold::Count)> openRadioGroups{};
  std::vector<v12::RadioRow> radioRows;
  int modelSectionIndex = 0;
  enum class ModelBasicsRow {
    Name, Image, Labels, Trims, Timers, Safety, Behavior, Overrides,
    SwitchWarnings, PotWarnings, InternalRf, ExternalRf, Trainer,
#if defined(USBJ_EX)
    UsbJoystick,
#endif
    Count
  };
  struct ModelBasicsEntry {
    const char* label;
    v12::DesignIcon icon;
    Screen screen;
    int argument;
  };
  static constexpr ModelBasicsEntry modelBasicsEntries[] = {
      {"Model name", v12::DesignIcon::Key, Screen::ModelNameEntry, 0},
      {"Model image", v12::DesignIcon::Image, Screen::BitmapPicker, 0},
      {"Labels", v12::DesignIcon::Label, Screen::Labels, 0},
      {"Trim settings", v12::DesignIcon::Channels, Screen::TrimSettings, 0},
      {"Timers", v12::DesignIcon::Clock, Screen::TimerList, 0},
      {"Safety", v12::DesignIcon::Shield, Screen::ModelSettings, 0},
      {"Behavior", v12::DesignIcon::Settings, Screen::ModelSettings, 1},
      {"Overrides", v12::DesignIcon::Tools, Screen::ModelSettings, 2},
      {"Switch warnings", v12::DesignIcon::Warning, Screen::SwitchWarnings, 0},
      {"Pot warnings", v12::DesignIcon::Target, Screen::PotWarnings, 0},
      {"Internal RF", v12::DesignIcon::Radio, Screen::RfModule, INTERNAL_MODULE},
      {"External RF", v12::DesignIcon::Scope, Screen::RfModule, EXTERNAL_MODULE},
      {"Model trainer", v12::DesignIcon::Trainer, Screen::TrainerModel, 0},
#if defined(USBJ_EX)
      {"USB joystick", v12::DesignIcon::Gimbals, Screen::UsbJoystick, 0},
#endif
  };
  static_assert(std::size(modelBasicsEntries) == int(ModelBasicsRow::Count));
  bool radioEditing = false;
  bool modelEditing = false;
  int radioDraftValue = 0;
  int modelOriginalValue = 0;
  int outputIndex = 0;
  enum class OutputAction : uint8_t {
    Edit, Reset, SticksToOffset, TrimsToOffset, CopyLimits, ExtendedLimits, AllTrims
  };
  static constexpr const char* outputActions[] = {
      "Edit output", "Reset output", "Copy sticks to offset",
      "Copy trims to offset", "Copy min/max to all outputs", "Extended limits",
      "Add all trims to subtrims"};
  int outputOriginalValue = 0;
  bool outputEditing = false;
  int mixIndex = 0;
  bool showMixMonitors = false;
  std::array<std::array<int16_t, MAX_OUTPUT_CHANNELS>, v12::mixPlotPoints> mixHistory{};
  int nextMixSample = 0;
  int mixHistoryCount = 0;
  int mixOriginalValue = 0;
  bool mixEditing = false;
  std::vector<int> mixSources;
  std::vector<int> numberSources;
  int inputIndex = 0;
  int inputOriginalValue = 0;
  bool inputEditing = false;
  int flightIndex = 0;
  static constexpr int flightModeRowHeight = 24;
  static constexpr int flightGVarsRow = 4;
  static int flightTrimStartRow();
  int flightOriginalValue = 0;
  bool flightEditing = false;
  int trimIndex = 0;
  int trimOriginalValue = 0;
  bool trimEditing = false;
  static constexpr int latchingTrimChoice = -1;
  static constexpr int toggleTrimChoice = -2;
  static constexpr int twoPositionTrimChoice = -3;
  static constexpr int dualToggleTrimChoice = -4;
  static int flightTrimMode(int phase, int trim);
  std::vector<int> trimModes;
  int gvarIndex = 0;
  static constexpr const char* gvarActions[] = {
      "Edit global variable", "Clear values in all phases", "Reset links to base phase"};
  int gvarPhaseIndex = 0;
  Screen gvarPhaseReturn = Screen::GVarDetails;
  int gvarOriginalValue = 0;
  int gvarValueOriginal = 0;
  bool gvarEditing = false;
  bool gvarValueEditing = false;
  enum class CurveRow { Formula, Points, Samples, Spacing, Interpolation, Name, Actions, Count };
  enum class CurveFormulaRow { Expression, Square, Double, Samples, Apply, Count };
  static constexpr int formulaCapacity = 48;
  static constexpr int formulaSampleCounts[] = {5, 9, 17};
  int curveIndex = 0;
  int curvePointIndex = 0;
  int curveDraftCount = 0;
  int curvePointOriginalValue = 0;
  bool curveEditing = false;
  bool curvePointEditing = false;
  bool curveActionsFromEditor = false;
  bool formulaCountEditing = false;
  bool formulaClips = false;
  int formulaCountIndex = 0;
  int formulaOriginalCount = 0;
  std::string curveExpression;
  std::array<int8_t, formulaSampleCounts[2]> formulaPoints{};
  int logicalIndex = 0;
  int logicalPickerRow = 0;
  int logicalOriginalValue = 0;
  bool logicalEditing = false;
  std::vector<int> logicalChoices;
  std::vector<uint8_t> logicalClipboard;
  std::vector<int> preflightSwitches;
  std::vector<int> preflightPots;
  int specialIndex = 0;
  bool globalFunctions = false;
  bool specialDeleteSlot = false;
  int specialPickerRow = 0;
  int specialOriginalValue = 0;
  bool specialEditing = false;
  std::vector<int> specialChoices;
  std::vector<uint8_t> specialClipboard;
  std::vector<int> telemetrySlots;
  bool deleteAllSensors = false;
  std::vector<int> sensorChoices;
  int sensorIndex = 0;
  int sensorPickerRow = 0;
  int sensorOriginalValue = 0;
  bool sensorEditing = false;
  int rfModule = 0;
  bool afhdsSensors = false;
  int afhdsParentRow = 0;
  int afhdsValue = 0;
  std::string afhdsEditLabel;
  v12::RfField rfPickerField = {v12::RfKey::Type, v12::RfKind::Choice, "Module type"};
  int rfPickerRow = 0;
  int rfOriginalValue = 0;
  bool rfEditing = false;
  std::vector<int> rfChoices;
  int rfChannel = 0;
  int rfChannelOriginal = 0;
  bool rfChannelEditing = false;
  enum class ClockField { Year, Month, Day, Hour, Minute, Second, Save };
  int clockParts[6] = {};
  void openRadioClock();
  void closeRadioClock(bool save);
  void drawRadioClock(lv_draw_ctx_t* ctx);
  int folderSelection = 0;
  int timerIndex = 0;
  int timerTimeParts[3] = {0, 0, 0};
  int timerTimeField = 0;
  bool editingTimerField = false;
  std::vector<int> timerSwitches;
  int libraryReturnScroll = 0;
  ModelCell* sortFocusedModel = nullptr;
  ModelCell* libraryReturnModel = nullptr;
  ModelCell* labelModel = nullptr;
  std::string selectedLabel;
  bool libraryUseLabelFilters = false;
  bool unlabeledFilter = false;
  int newModelReturnSelection = 0;
  int newModelReturnScroll = 0;
  std::vector<std::string> templateFolders;
  std::vector<std::string> templateFiles;
  std::vector<std::string> bitmapFiles;
  std::string selectedTemplateFolder;
  std::string selectedTemplateFile;
  std::string editBuffer;
  lv_obj_t* textPanel = nullptr;
  lv_obj_t* textArea = nullptr;
  lv_obj_t* textKeys = nullptr;
  lv_obj_t* textStatus = nullptr;
  enum class TextResult { None, Save, Cancel };
  TextResult textResult = TextResult::None;
  std::string actionMessage;
  int navigationSlot = 0;
  int navigationScroll = 0;
  bool navigationFavorite = false;
  std::vector<std::pair<int, std::string>> navigationChoices;
  struct SdEntry {
    std::string name;
    bool directory = false;
    uint32_t size = 0;
  };
  std::string sdPath = "/";
  std::string previewName;
  std::vector<SdEntry> sdEntries;
  std::vector<std::string> previewLines;
  enum class SdAction { Play, AssignImage, RunScript, Copy, Cut, Paste, Rename, NewFolder, Delete,
                        FlashMulti, FlashElrs, FlashFrsky, FlashSport, FlashFrskyInternal };
  struct SdCommand {
    SdAction action;
    const char* label;
  };
  std::vector<SdCommand> sdCommands;
  SdAction sdNameAction = SdAction::NewFolder;
  SdEntry sdTarget;
  std::string sdClipboardPath;
  std::string sdClipboardName;
  std::string sdBitmapPreview;
  bool sdClipboardMove = false;
  int sdBrowserSelection = 0;
  int sdBrowserScroll = 0;
  std::vector<std::string> specialFiles;
  std::vector<uint8_t> calibrationBackup;
  bool startupCalibration = false;
  bool trainerEditing = false;
  bool trainerReturnToModel = false;
  int trainerValue = 0;
  std::vector<std::string> luaToolNames;
  bool luaToolsFromMenu = false;
  bool telemetryFromLive = false;
  enum class DashboardChoice { Layout, Widget, Value, TopbarWidth };
  DashboardChoice dashboardChoice = DashboardChoice::Layout;
  std::vector<std::string> dashboardChoiceLabels;
  std::vector<int> dashboardChoiceValues;
  std::vector<const LayoutFactory*> dashboardLayoutOptions;
  std::vector<const WidgetFactory*> dashboardWidgetOptions;
  int dashboardView = 0;
  int dashboardSlot = 0;
  int dashboardZone = 0;
  int dashboardWidgetField = 0;
  int dashboardNumber = 0;
  bool dashboardEditing = false;
  Screen dashboardOrigin = Screen::Home;
  std::vector<Window*> dashboardScriptHosts;
  Window* dashboardTopbarHost = nullptr;
  const ModelCell* dashboardScriptModel = nullptr;
  unsigned dashboardScriptRevision = 0;
  bool dashboardScriptExpanded = false;
  int dashboardLaunchZone = -1;
  std::array<GimbalTrail, 2> controlTrails;
  int usbChannel = 0;
  int usbDraftValue = 0;
  bool usbEditing = false;
  bool modelControls = false;
  int controlRow = 0;
  int controlDraftValue = 0;
  bool controlEditing = false;
  int locatorFormat = 0;
  int32_t locatorLatitude = 0;
  int32_t locatorLongitude = 0;
  bool locatorAvailable = false;
  int mixerScriptSlot = 0;
  int mixerScriptInput = 0;
  int mixerScriptDraft = 0;
  bool mixerScriptEditing = false;
  bool mixerScriptChoiceIsFile = false;
  std::vector<std::string> mixerScriptChoices;
  std::vector<int> mixerScriptSources;
  bool editingColor = false;
  struct {
    uint32_t lastClick = 0;
    int direction = 0;
    int rapidClicks = 0;
  } colorWheel;
  int colorWheelStep(int direction);
  void openColorPicker(std::string title, uint32_t rgb, std::function<void(uint32_t)> apply);
  void drawColorPicker(lv_draw_ctx_t* ctx) const;
  void colorPickerKey(event_t event);
  void moveColorPicker(int direction);
  void adjustColorPicker(int delta);
  void finishColorPickerHex(bool apply);
  void closeColorPicker(bool apply);
  struct {
    std::string title;
    std::function<void(uint32_t)> apply;
    std::array<int, 3> components{}, editStart{};
    uint32_t original = 0, preview = 0, editStartRgb = 0;
    bool rgbMode = false, editing = false;
  } colorPicker;
  enum class AppearanceRow { Layout, Mode, FirstColor };
  enum class ColorProperty { Hue, Saturation, Brightness, Count };
  static constexpr int appearancePropertyCount = int(ColorProperty::Count);
  struct AppearanceColor {
    const char* label;
    uint16_t v12::Theme::*values[appearancePropertyCount];
    lv_color_t (v12::Theme::*preview)() const;
  };
  static constexpr AppearanceColor appearanceColors[] = {
      {"Menus", {&v12::Theme::menuHue, &v12::Theme::menuSaturation,
                 &v12::Theme::menuBrightness}, &v12::Theme::background},
      {"Dashboards", {&v12::Theme::backgroundHue, &v12::Theme::backgroundSaturation,
                      &v12::Theme::backgroundBrightness}, &v12::Theme::dashboardBackground},
      {"Boxes", {&v12::Theme::surfaceHue, &v12::Theme::surfaceSaturation,
                 &v12::Theme::surfaceBrightness}, &v12::Theme::panel},
      {"Accent", {&v12::Theme::accentHue, &v12::Theme::accentSaturation,
                  &v12::Theme::accentBrightness}, &v12::Theme::accent},
  };
  static constexpr int appearanceDashboardHeader =
      int(AppearanceRow::FirstColor) + appearancePropertyCount * int(std::size(appearanceColors));
  static constexpr int appearanceSplashScreen = appearanceDashboardHeader + 1;
  static constexpr int appearanceSdThemes = appearanceSplashScreen + 1;

  enum class SdThemeAction { Activate, Edit, Duplicate, Delete };
  bool onSdThemePage() const;
  void openSdThemes();
  void moveSdTheme(int direction);
  void activateSdTheme();
  void backSdTheme();
  bool drawSdThemes(lv_draw_ctx_t* ctx);
  int sdThemeTextCapacity() const;
  const char* sdThemeTextLabel() const;
  std::vector<SdThemeAction> sdThemeActions() const;
  void makeSdThemeDraft(bool duplicate);
  void saveSdTheme();
  void importSdTheme();
  std::vector<std::string> sdThemes;
  std::array<std::string, 3> sdThemeMetadata;
  std::vector<uint16_t> sdThemeColors;
  int sdThemeIndex = 0;
  int sdThemeEditRow = 0;
  int sdThemeEditScroll = 0;
  bool sdThemeDuplicate = false;
  bool paletteSaveError = false;
  v12::DesignSelection design;
  v12::DesignFlightHistory designHistory;
  v12::FlightVtx flightVtx;
  void performAction();
  void openModels();
  std::vector<SystemEntry> buildSystemEntries(SystemTab tab, bool includeModelNotes = true) const;
  int modelSectionPage() const;
  void rememberModelPosition();
  void restoreModelPosition();
  bool atSystemDestination() const;
  bool moveSystemDestination(int direction);
  v12::SectionTabs sectionTabs() const;
  void openSystemMenu();
  void openRadioFromDashboard();
  void moveSystemMenu(int direction, bool byPage);
  void activateSystemMenu();
  void closeModelPage();
  ModelBasicsRow activeModelBasicsPage() const;
  void openModelBasicsPage(ModelBasicsRow row);
  bool moveModelBasicsPage(int direction);
  void closeModelBasicsPage();
  void drawSystemMenu(lv_draw_ctx_t* ctx);
  void openRadioPage(v12::RadioPage page);
  void buildRadioRows();
  void moveRadioCursor(int direction);
  void activateRadioRow();
  void closeRadioPage();
  void drawRadioPage(lv_draw_ctx_t* ctx);
  void openNavigationPicker();
  bool moveNavigation(int direction);
  bool activateNavigation();
  bool backNavigation();
  bool drawNavigation(lv_draw_ctx_t* ctx);
  bool runShortcut(event_t event);
  bool openDestination(int page, const std::string& tool);
  void selectLibraryModel();
  v12::ImageCache images;
  struct DesignModelFile {
    std::string filename;
    std::string size;
    std::string date;
  };
  std::array<DesignModelFile, 12> designModelFiles;
  size_t designFileCursor = 0;
  static V12NativeUI* current;
};
