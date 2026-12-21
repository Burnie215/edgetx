/* Modified by the V12 Fusion project for release r64 (2026-12-21). */
/*
 * HelloRadio V12 model, library and SD operations.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "native_ui.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <set>
#include <string>

#include "edgetx.h"
#include "bitmapbuffer.h"
#include "native_modal.h"
#include "storage/modelslist.h"
#include "storage/sdcard_common.h"
#include "strhelpers.h"
#include "timers.h"
#include "mixes.h"
#include "curves.h"
#include "hal/adc_driver.h"
#include "input_mapping.h"
#include "telemetry/telemetry.h"
#include "standalone_lua.h"
#if defined(USBJ_EX) && defined(STM32) && !defined(SIMU)
#include "usb_joystick.h"
#endif

std::string V12NativeUI::sourceChoiceText(int value)
{
  const int source = std::abs(value);
  if (source >= MIXSRC_FIRST_DUAL_TRIM && source <= MIXSRC_LAST_DUAL_TRIM) {
    const int key = source - MIXSRC_FIRST_DUAL_TRIM;
    return std::string(value < 0 ? "-Trim " : "Trim ") + getTrimLabel(key / 2) + (key % 2 ? "+" : "-");
  }
  if (source < MIXSRC_FIRST_TRIM || source > MIXSRC_LAST_TRIM)
    return getSourceString(value);
  return std::string(value < 0 ? "-Trim " : "Trim ") + getTrimLabel(source - MIXSRC_FIRST_TRIM);
}

std::string V12NativeUI::switchChoiceText(int value)
{
  const int sw = std::abs(value);
  if (sw < SWSRC_FIRST_TRIM || sw > SWSRC_LAST_TRIM)
    return getSwitchPositionName(value);
  const int trim = sw - SWSRC_FIRST_TRIM;
  return std::string(value < 0 ? "!Trim " : "Trim ") + getTrimLabel(trim / 2) +
         (trim % 2 ? "+" : "-");
}

void V12NativeUI::beginControlSelection(v12::ControlChoice kind, const std::vector<int>& values)
{
  if (kind == v12::ControlChoice::None || values.empty()) return;
  controlSelection.screen = screen;
  controlSelection.kind = kind;
  controlSelection.values = &values;
  sampleControlSelection(true);
}

bool V12NativeUI::sampleControlSelection(bool initial)
{
  auto& capture = controlSelection;
  if (!capture.values || capture.screen != screen) return false;
  const auto& values = *capture.values;
  const bool source = capture.kind == v12::ControlChoice::Source;
  const bool inverted = values[selection] < 0;
  int candidate = selection;
  const auto focus = [&](int value) {
    auto match = values.end();
    if (inverted) match = std::find(values.begin(), values.end(), -value);
    if (match == values.end()) match = std::find(values.begin(), values.end(), value);
    if (match == values.end()) return false;
    candidate = match - values.begin();
    return true;
  };

  if (source) {
    constexpr int movementThreshold = RESX / 5;
    int strongest = movementThreshold;
    const auto sampleAnalog = [&](int sourceId, int index) {
      const auto value = getValue(sourceId);
      auto& previous = capture.analogs[index];
      const int movement = std::abs(value - previous);
      if (!initial && movement < movementThreshold) return;
      previous = value;
      if (!initial && movement >= strongest && focus(sourceId)) strongest = movement;
    };
    for (int i = 0; i < adcGetMaxInputs(ADC_INPUT_MAIN); ++i)
      sampleAnalog(MIXSRC_FIRST_STICK + i, i);
    for (int i = 0; i < adcGetMaxInputs(ADC_INPUT_FLEX); ++i)
      if (IS_POT_SLIDER_AVAILABLE(i)) sampleAnalog(MIXSRC_FIRST_POT + i, MAX_STICKS + i);
  }

  for (int i = 0; i < switchGetMaxAllSwitches(); ++i) {
    if (!SWITCH_EXISTS(i)) continue;
    // The mixer uses -RESX, 0 and RESX for the three detents.
    const int position = 1 + getValue(MIXSRC_FIRST_SWITCH + i) / RESX;
    auto& previous = capture.switches[i];
    if (!initial && position != previous && (!IS_CONFIG_TOGGLE(i) || position != 0))
      focus(source ? MIXSRC_FIRST_SWITCH + i : SWSRC_FIRST_SWITCH + 3 * i + position);
    previous = position;
  }

  for (int i = 0; i < adcGetMaxInputs(ADC_INPUT_FLEX); ++i) {
    if (!IS_POT_MULTIPOS(i)) continue;
    const int position = getXPotPosition(i);
    auto& previous = capture.potPositions[i];
    if (!initial && position != previous)
      focus(source ? MIXSRC_FIRST_POT + i : SWSRC_FIRST_MULTIPOS_SWITCH + i * XPOTS_MULTIPOS_COUNT + position);
    previous = position;
  }

  for (int i = 0; i < keysGetMaxTrims(); ++i) {
    const int physical = 2 * inputMappingConvertMode(i);
    const bool separate = i < V12_DUAL_TRIM_COUNT &&
        getTrimLatchMode(mixerCurrentFlightMode, i) == TrimLatchMode::DualToggle;
    for (int direction = 0; direction < 2; ++direction) {
      auto& previous = capture.trimKeys[2 * i + direction];
      const bool pressed = trimDown(physical + direction);
      if (!initial && pressed && !previous) {
        const int trimSource = separate ? MIXSRC_FIRST_DUAL_TRIM + 2 * i + direction : MIXSRC_FIRST_TRIM + i;
        focus(source ? trimSource : SWSRC_FIRST_TRIM + 2 * i + direction);
      }
      previous = pressed;
    }
  }

  if (candidate == selection) return false;
  selection = candidate;
  const int visible = visibleRows(screen);
  scroll = std::clamp(scroll, std::max(0, selection - visible + 1),
                      std::min(selection, std::max(0, int(values.size()) - visible)));
  return true;
}

void V12NativeUI::scanTelemetrySensors()
{
  telemetrySlots.clear();
  for (int index = 0; index < MAX_TELEMETRY_SENSORS; ++index)
    if (g_model.telemetrySensors[index].isAvailable())
      telemetrySlots.push_back(index);
}

void V12NativeUI::refreshSensorDiscovery()
{
  const int count = telemetrySlots.size();
  const bool controls = selection < 2;
  const bool deleteAll = selection == count + 2;
  const int focusedSensor = controls || deleteAll ? -1 : telemetrySlots[selection - 2];
  scanTelemetrySensors();
  if (deleteAll) {
    selection = telemetrySlots.size() + 2;
  } else if (focusedSensor >= 0) {
    const auto selected = std::find(telemetrySlots.begin(), telemetrySlots.end(), focusedSensor);
    selection = selected == telemetrySlots.end() ? 1 :
                2 + (selected - telemetrySlots.begin());
  }
  if (count != int(telemetrySlots.size())) {
    v12::ListCursor cursor(selection, scroll, listItemCount(), v12::ListMetrics::visible);
    cursor.move(0);
    redraw();
  }
}

void V12NativeUI::scanLogicalChoices()
{
  logicalChoices.clear();
  auto field = v12::logicalField(logicalIndex, logicalPickerRow);
  for (int value = field.minimum; value <= field.maximum; ++value) {
    if (field.kind == v12::LogicalValueKind::Source && value != 0 &&
        !isSourceAvailable(value)) continue;
    if (field.kind == v12::LogicalValueKind::Switch && value != 0 &&
        !isSwitchAvailableInLogicalSwitches(value)) continue;
    logicalChoices.push_back(value);
  }
}

void V12NativeUI::scanTemplateFolders()
{
  templateFolders.clear();
  DIR dir;
  if (f_opendir(&dir, TEMPLATES_PATH) != FR_OK) return;
  FILINFO entry;
  while (f_readdir(&dir, &entry) == FR_OK && entry.fname[0]) {
    if (entry.fname[0] == '.' ||
        (entry.fattrib & (AM_HID | AM_SYS)) ||
        !(entry.fattrib & AM_DIR)) continue;
    templateFolders.emplace_back(entry.fname);
  }
  f_closedir(&dir);
  std::sort(templateFolders.begin(), templateFolders.end());
}

void V12NativeUI::scanTemplateFiles()
{
  templateFiles.clear();
  char path[FF_MAX_LFN + 1];
  if (snprintf(path, sizeof(path), "%s/%s", TEMPLATES_PATH,
               selectedTemplateFolder.c_str()) >= static_cast<int>(sizeof(path)))
    return;
  DIR dir;
  if (f_opendir(&dir, path) != FR_OK) return;
  FILINFO entry;
  while (f_readdir(&dir, &entry) == FR_OK && entry.fname[0]) {
    if (entry.fname[0] == '.' ||
        (entry.fattrib & (AM_DIR | AM_HID | AM_SYS))) continue;
    std::string name(entry.fname);
    if (name.size() > 4 && name.compare(name.size() - 4, 4, YAML_EXT) == 0)
      templateFiles.push_back(name.substr(0, name.size() - 4));
  }
  f_closedir(&dir);
  std::sort(templateFiles.begin(), templateFiles.end());
}

void V12NativeUI::openNewModelSources()
{
  scanTemplateFolders();
  selectedTemplateFile.clear();
  actionMessage.clear();
  screen = Screen::NewModelSources;
  selection = 0;
  scroll = 0;
}

void V12NativeUI::createNewModel()
{
  if (TELEMETRY_STREAMING() && !g_eeGeneral.disableRssiPoweroffAlarm) {
    AUDIO_ERROR_MESSAGE(AU_MODEL_STILL_POWERED);
    actionMessage = "POWER OFF RECEIVER";
    redraw();
    return;
  }

  char candidate[LEN_MODEL_FILENAME + 1] = MODEL_FILENAME_PATTERN;
  if (!findNextFileIndex(candidate, LEN_MODEL_FILENAME, MODELS_PATH)) {
    TRACE("V12: no free model filename");
    actionMessage = "NO FREE MODEL SLOT";
    redraw();
    return;
  }

  storageFlushCurrentModel();
  storageCheck(true);
  auto* cell = modelCellManager.addModel("", false);
  modelCellManager.setCurrentModel(cell);
  createModel();

  bool templateFailed = false;
  std::string wizard;
  if (!selectedTemplateFile.empty()) {
    std::string path = std::string(TEMPLATES_PATH) + "/" +
                       selectedTemplateFolder;
    std::string filename = selectedTemplateFile + YAML_EXT;
    templateFailed = loadModel(filename.c_str(), false, path.c_str()) != nullptr;
    if (!templateFailed) wizard = path + "/" + selectedTemplateFile + SCRIPT_EXT;
    storageDirty(EE_MODEL);
    storageCheck(true);
    modelCellManager.updateCurrentModelCell();
  }

#if defined(USBJ_EX) && defined(STM32) && !defined(SIMU)
  onUSBJoystickModelChanged();
#endif
  storageCheck(true);
  actionMessage = templateFailed ? "TEMPLATE FAILED" : "";
  pendingAction = Action::None;
  screen = Screen::Home;
  redraw();
#if defined(LUA)
  if (!wizard.empty() && isFileAvailable(wizard.c_str(), true))
    luaExecStandalone(wizard.c_str());
#endif
}

void V12NativeUI::saveModelTemplate(ModelCell* model)
{
  storageFlushCurrentModel();
  storageCheck(true);
  if (sdCheckAndCreateDirectory(TEMPLATES_PATH)) {
    actionMessage = "TEMPLATE FOLDER ERROR";
    return;
  }
  const char* folder = nullptr;
  if (isFileAvailable(PERS_TEMPL_PATH))
    folder = PERS_TEMPL_PATH;
  else if (isFileAvailable(PERS_TEMPL_PATH_OLD))
    folder = PERS_TEMPL_PATH_OLD;
  else {
    folder = PERS_TEMPL_PATH;
    if (sdCheckAndCreateDirectory(folder)) {
      actionMessage = "TEMPLATE FOLDER ERROR";
      return;
    }
  }
  char filename[LEN_MODEL_NAME + sizeof(YAML_EXT) + 1];
  snprintf(filename, sizeof(filename), "%s%s", model->modelName, YAML_EXT);
  const std::string destination = std::string(folder) + "/" + filename;
  if (isFileAvailable(destination.c_str(), true) &&
      !v12::confirm(STR_FILE_EXISTS, STR_ASK_OVERWRITE, true, {})) {
    actionMessage.clear();
    return;
  }
  const char* error = sdCopyFile(model->modelFilename, MODELS_PATH,
                                 filename, folder);
  actionMessage = error ? "TEMPLATE SAVE FAILED" : "TEMPLATE SAVED";
}

void V12NativeUI::finishLabelEntry()
{
  if (editBuffer.empty()) {
    actionMessage = "ENTER A LABEL NAME";
    return;
  }
  int index = modelCellManager.addLabel(editBuffer);
  if (index < 0) {
    actionMessage = "INVALID LABEL";
    return;
  }
  if (screen == Screen::LibraryLabelEntry) {
    screen = Screen::LibraryOptions;
    selection = 3;
    scroll = 0;
    actionMessage.clear();
    return;
  }
  auto* model = labelModel;
  if (!model) return;
  if (!model->hasLabel(editBuffer) &&
      modelCellManager.addLabelToModel(editBuffer, model)) {
    actionMessage = "TOO MANY LABELS";
    return;
  }
  actionMessage.clear();
  screen = Screen::Labels;
  selection = index;
  scroll = std::max(0, selection - 4);
}

std::vector<std::string> V12NativeUI::activeFilterNames() const
{
  std::vector<std::string> names;
  const auto& labels = modelCellManager.getLabels();
  for (uint32_t index : modelCellManager.filteredLabels())
    if (index < labels.size()) names.push_back(labels[index]);
  return names;
}

void V12NativeUI::setFilterNames(const std::vector<std::string>& names)
{
  std::set<uint32_t> indices;
  for (const auto& name : names) {
    int index = modelCellManager.getIndexByLabel(name);
    if (index >= 0) indices.insert(index);
  }
  modelCellManager.setFilteredLabels(std::move(indices));
  storageCheck(true);
}

std::vector<ModelCell*> V12NativeUI::libraryModels()
{
  if (unlabeledFilter) return modelCellManager.getUnlabeledModels();
  // labels.yml can contain a filter selected in the stock model picker.
  // Start the library with all models until a filter is chosen here.
  const auto names = libraryUseLabelFilters ? activeFilterNames() : std::vector<std::string>{};
  if (names.empty()) return modelCellManager.getAllModels();
  return modelCellManager.getFilteredModelList(names);
}

bool V12NativeUI::libraryFiltered() const
{
  return unlabeledFilter || (libraryUseLabelFilters && !activeFilterNames().empty());
}

void V12NativeUI::finishLabelRename()
{
  if (editBuffer.find_first_not_of(' ') == std::string::npos) {
    actionMessage = "ENTER A LABEL NAME";
    return;
  }
  if (editBuffer == selectedLabel) {
    screen = Screen::Labels;
    selection = modelCellManager.getIndexByLabel(selectedLabel);
    return;
  }
  auto filters = activeFilterNames();
  const std::string oldName = selectedLabel;
  modelCellManager.renameLabel(oldName, editBuffer);
  if (modelCellManager.getIndexByLabel(oldName) >= 0) {
    actionMessage = "RENAME FAILED";
    return;
  }
  for (auto& name : filters)
    if (name == oldName) name = editBuffer;
  setFilterNames(filters);
  selectedLabel = editBuffer;
  actionMessage.clear();
  screen = Screen::Labels;
  selection = std::max(0, modelCellManager.getIndexByLabel(selectedLabel));
  scroll = std::max(0, selection - 4);
}

void V12NativeUI::finishModelNameEntry()
{
  if (editBuffer.find_first_not_of(' ') == std::string::npos) {
    actionMessage = "ENTER A MODEL NAME";
    return;
  }
  memset(g_model.header.name, 0, sizeof(g_model.header.name));
  memcpy(g_model.header.name, editBuffer.data(),
         std::min(editBuffer.size(), sizeof(g_model.header.name)));
  storageDirty(EE_MODEL);
  modelCellManager.updateCurrentModelCell();
  storageCheck(true);
  actionMessage.clear();
  screen = Screen::ModelBasics;
  selection = scroll = 0;
}

void V12NativeUI::finishOutputNameEntry()
{
  auto* output = limitAddress(outputIndex);
  memset(output->name, 0, sizeof(output->name));
  memcpy(output->name, editBuffer.data(),
         std::min(editBuffer.size(), sizeof(output->name)));
  storageDirty(EE_MODEL);
  storageCheck(true);
  actionMessage.clear();
  screen = Screen::OutputSettings;
  selection = 0;
  scroll = 0;
}

void V12NativeUI::finishMixNameEntry()
{
  auto* mix = mixAddress(mixIndex);
  memset(mix->name, 0, sizeof(mix->name));
  memcpy(mix->name, editBuffer.data(),
         std::min(editBuffer.size(), sizeof(mix->name)));
  storageDirty(EE_MODEL);
  storageCheck(true);
  actionMessage.clear();
  screen = Screen::MixDetails;
  selection = 0;
  scroll = 0;
}

void V12NativeUI::scanMixSources()
{
  mixSources.clear();
  mixSources.push_back(0);
  for (int source = 1; source <= MIXSRC_LAST; ++source)
    if (isSourceAvailable(source)) mixSources.push_back(source);
}

void V12NativeUI::scanInputSources()
{
  mixSources.clear();
  for (int source = INPUTSRC_FIRST; source <= INPUTSRC_LAST; ++source)
    if (isSourceAvailable(source)) mixSources.push_back(source);
}

void V12NativeUI::finishInputNameEntry()
{
  const bool groupName = screen == Screen::InputGroupNameEntry;
  auto* expo = expoAddress(inputIndex);
  char* name = groupName ? g_model.inputNames[expo->chn] : expo->name;
  const size_t size = groupName ? LEN_INPUT_NAME : LEN_EXPOMIX_NAME;
  memset(name, 0, size);
  memcpy(name, editBuffer.data(), std::min(editBuffer.size(), size));
  storageDirty(EE_MODEL);
  storageCheck(true);
  actionMessage.clear();
  screen = Screen::InputDetails;
  selection = groupName ? 0 : 1;
  scroll = 0;
}

void V12NativeUI::finishFlightNameEntry()
{
  auto& flight = g_model.flightModeData[flightIndex];
  memset(flight.name, 0, sizeof(flight.name));
  memcpy(flight.name, editBuffer.data(),
         std::min(editBuffer.size(), sizeof(flight.name)));
  storageDirty(EE_MODEL);
  storageCheck(true);
  actionMessage.clear();
  screen = Screen::FlightDetails;
  selection = 0;
  scroll = 0;
}

void V12NativeUI::scanTrimModes()
{
  trimModes.clear();
  for (int mode = 0; mode <= TRIM_MODE_3POS; ++mode) {
    if (flightIndex == 0 && mode != 0 && mode != TRIM_MODE_3POS) continue;
    if (flightIndex > 0 && (mode & 1) &&
        (mode >> 1) == flightIndex && mode != TRIM_MODE_3POS) continue;
    trimModes.push_back(mode);
  }
  if (trimIndex < trimLatchMaskWidth) {
    trimModes.push_back(latchingTrimChoice);
    trimModes.push_back(toggleTrimChoice);
    trimModes.push_back(twoPositionTrimChoice);
    if (trimIndex < V12_DUAL_TRIM_COUNT) trimModes.push_back(dualToggleTrimChoice);
  }
  trimModes.push_back(TRIM_MODE_NONE);
}

int V12NativeUI::flightTrimMode(int phase, int trim)
{
  switch (getTrimLatchMode(phase, trim)) {
    case TrimLatchMode::Toggle: return toggleTrimChoice;
    case TrimLatchMode::TwoPosition: return twoPositionTrimChoice;
    case TrimLatchMode::DualToggle: return dualToggleTrimChoice;
    case TrimLatchMode::ThreePosition: return latchingTrimChoice;
    default: return getRawTrimValue(phase, trim).mode;
  }
}

std::string V12NativeUI::trimModeText(int mode) const
{
  if (mode == TRIM_MODE_NONE) return "Disabled";
  if (mode == TRIM_MODE_3POS) return "3-position";
  if (mode == latchingTrimChoice) return "3-position latching";
  if (mode == toggleTrimChoice) return "2-position toggle";
  if (mode == twoPositionTrimChoice) return "2-position latching";
  if (mode == dualToggleTrimChoice) return "2x2-position toggle";
  if (flightIndex == 0) return "Own";
  return std::string(mode & 1 ? "+ FM" : "= FM") +
         std::to_string(mode >> 1);
}

void V12NativeUI::finishGVarNameEntry()
{
  auto& variable = g_model.gvars[gvarIndex];
  memset(variable.name, 0, sizeof(variable.name));
  memcpy(variable.name, editBuffer.data(),
         std::min(editBuffer.size(), sizeof(variable.name)));
  storageDirty(EE_MODEL);
  storageCheck(true);
  actionMessage.clear();
  screen = Screen::GVarDetails;
  selection = 0;
  scroll = 0;
}

int V12NativeUI::gvarReferenceTarget(int index, int phase)
{
  int value = g_model.flightModeData[phase].gvars[index];
  if (value <= GVAR_MAX) return -1;
  int target = value - GVAR_MAX - 1;
  if (target >= phase) ++target;
  return target;
}

void V12NativeUI::gvarSetReference(int phase, int target)
{
  if (phase <= 0 || target == phase || target < 0 ||
      target >= MAX_FLIGHT_MODES) return;
  int encoded = GVAR_MAX + 1 + target - (target > phase ? 1 : 0);
  g_model.flightModeData[phase].gvars[gvarIndex] = encoded;
  storageDirty(EE_MODEL);
}

std::string V12NativeUI::gvarValueText(int index, int phase, bool showUnit)
{
  int target = gvarReferenceTarget(index, phase);
  if (target >= 0) return "FM" + std::to_string(target);
  int value = g_model.flightModeData[phase].gvars[index];
  const auto& variable = g_model.gvars[index];
  std::string text;
  if (variable.prec) {
    text = std::string(value < 0 ? "-" : "") +
           std::to_string(std::abs(value) / 10) + "." +
           std::to_string(std::abs(value) % 10);
  } else {
    text = std::to_string(value);
  }
  if (showUnit && variable.unit == 1) text += "%";
  return text;
}

int V12NativeUI::curvePointCount() const
{
  return 5 + g_model.curves[curveIndex].points;
}

int V12NativeUI::curvePointX(int point) const
{
  const int count = curvePointCount();
  if (point == 0) return -100;
  if (point == count - 1) return 100;
  return g_model.curves[curveIndex].type == CURVE_TYPE_CUSTOM ?
      curveAddress(curveIndex)[count + point - 1] : getCurveX(count, point);
}

int V12NativeUI::curvePresetY(int point, int angle) const
{
  return std::clamp(angle * curvePointX(point) / 45, -100, 100);
}

bool V12NativeUI::curvePointXEditable() const
{
  return g_model.curves[curveIndex].type == CURVE_TYPE_CUSTOM &&
         curvePointIndex > 0 && curvePointIndex < curvePointCount() - 1;
}

bool V12NativeUI::changeCurveType(int type)
{
  auto& curve = g_model.curves[curveIndex];
  if (type == curve.type) return true;
  int count = curvePointCount();
  int shift = type == CURVE_TYPE_CUSTOM ? count - 2 : 2 - count;
  if (!moveCurve(curveIndex, shift)) return false;
  curve.type = type;
  if (type == CURVE_TYPE_CUSTOM)
    resetCustomCurveX(curveAddress(curveIndex), count);
  storageDirty(EE_MODEL);
  storageCheck(true);
  return true;
}

bool V12NativeUI::changeCurvePointCount(int count)
{
  auto& curve = g_model.curves[curveIndex];
  int previous = curvePointCount();
  if (count == previous) return true;
  std::vector<int8_t> sampled(count);
  for (int i = 0; i < count; ++i) {
    int x = getCurveX(count, i);
    sampled[i] = std::clamp<int>(
        calcRESXto100(applyCustomCurve(calc100toRESX(x), curveIndex)),
        -100, 100);
  }
  int shift = (count - previous) *
              (curve.type == CURVE_TYPE_CUSTOM ? 2 : 1);
  if (!moveCurve(curveIndex, shift)) return false;
  curve.points = count - 5;
  auto* points = curveAddress(curveIndex);
  for (int i = 0; i < count; ++i) points[i] = sampled[i];
  if (curve.type == CURVE_TYPE_CUSTOM)
    resetCustomCurveX(points, count);
  storageDirty(EE_MODEL);
  storageCheck(true);
  return true;
}

void V12NativeUI::applyCurvePreset(int angle)
{
  auto* points = curveAddress(curveIndex);
  const int count = curvePointCount();
  for (int i = 0; i < count; ++i)
    points[i] = curvePresetY(i, angle);
  storageDirty(EE_MODEL);
  storageCheck(true);
}

void V12NativeUI::finishCurveNameEntry()
{
  auto& curve = g_model.curves[curveIndex];
  memset(curve.name, 0, sizeof(curve.name));
  memcpy(curve.name, editBuffer.data(),
         std::min(editBuffer.size(), sizeof(curve.name)));
  storageDirty(EE_MODEL);
  storageCheck(true);
  actionMessage.clear();
  screen = Screen::CurveDetails;
  selection = int(CurveRow::Name);
  scroll = 0;
}

void V12NativeUI::finishTimerNameEntry()
{
  auto& timer = g_model.timers[timerIndex];
  memset(timer.name, 0, sizeof(timer.name));
  memcpy(timer.name, editBuffer.data(),
         std::min(editBuffer.size(), sizeof(timer.name)));
  storageDirty(EE_MODEL);
  storageCheck(true);
  actionMessage.clear();
  screen = Screen::TimerDetail;
  selection = 0;
}

void V12NativeUI::scanTimerSwitches()
{
  timerSwitches.clear();
  timerSwitches.push_back(SWSRC_NONE);
  for (int value = 1; value <= SWSRC_LAST; ++value) {
    if (isSwitchAvailableInMixes(value)) timerSwitches.push_back(value);
    if (isSwitchAvailableInMixes(-value)) timerSwitches.push_back(-value);
  }
}

const char* V12NativeUI::timerChoiceText(int row, int value)
{
  static constexpr const char* modes[] = {"Off", "On", "Switch start", "Throttle",
                                          "Throttle %", "Throttle start"};
  static constexpr const char* countdowns[] = {"Silent", "Beeps", "Voice", "Haptic",
                                               "Beeps + haptic", "Voice + haptic"};
  static constexpr const char* starts[] = {"5 sec", "10 sec", "20 sec", "30 sec"};
  static constexpr const char* persist[] = {"Off", "Flight", "Manual reset"};
  switch (row) {
    case 1: return modes[std::clamp(value, int(TMRMODE_OFF), int(TMRMODE_MAX))];
    case 6: return countdowns[std::clamp(value, 0, COUNTDOWN_COUNT - 1)];
    case 7: return starts[std::clamp(value + 2, 0, 3)];
    case 8: return persist[std::clamp(value, 0, 2)];
    default: return "";
  }
}

bool V12NativeUI::openTimerChoice()
{
  const int row = selection;
  auto* timer = &g_model.timers[timerIndex];
  const auto text = [row](int value) { return std::string(timerChoiceText(row, value)); };
  const auto show = [&](const char* label, int current, int low, int high) {
    return openFieldChoice(label, current, low, high, text, [timer, row](int value) {
      switch (row) {
        case 1: timer->mode = value; break;
        case 6:
          timer->extraHaptic = value > COUNTDOWN_NON_HAPTIC_LAST + 1;
          timer->countdownBeep = timer->extraHaptic ? value - (COUNTDOWN_NON_HAPTIC_LAST + 1) : value;
          break;
        case 7: timer->countdownStart = value; break;
        case 8: timer->persistent = value; break;
      }
      storageDirty(EE_MODEL);
    });
  };
  switch (row) {
    case 1: return show("Mode", timer->mode, TMRMODE_OFF, TMRMODE_MAX);
    case 6: return show("Countdown", timer->countdownBeep +
                        (timer->extraHaptic ? COUNTDOWN_NON_HAPTIC_LAST + 1 : 0),
                        COUNTDOWN_SILENT, COUNTDOWN_COUNT - 1);
    case 7: return show("Countdown from", timer->countdownStart, -2, 1);
    case 8: return show("Persistent", timer->persistent, 0, 2);
    default: return false;
  }
}

const char* V12NativeUI::trimChoiceText(int row, int value)
{
  static constexpr const char* steps[] = {"Exponential", "Extra fine", "Fine", "Medium", "Coarse"};
  static constexpr const char* display[] = {"No", "On change", "Yes"};
  return row == 0 ? steps[std::clamp(value + 2, 0, 4)] : display[std::clamp(value, 0, 2)];
}

void V12NativeUI::scanBitmapFiles(size_t nameLimit)
{
  bitmapFiles.clear();
  DIR dir;
  if (f_opendir(&dir, BITMAPS_PATH) != FR_OK) return;
  FILINFO entry;
  while (f_readdir(&dir, &entry) == FR_OK && entry.fname[0]) {
    if (entry.fname[0] == '.' ||
        (entry.fattrib & (AM_DIR | AM_HID | AM_SYS))) continue;
    std::string name(entry.fname);
    if (name.size() > nameLimit) continue;
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return std::tolower(ch); });
    auto suffix = [&lower](const char* ext) {
      const size_t length = strlen(ext);
      return lower.size() >= length &&
             lower.compare(lower.size() - length, length, ext) == 0;
    };
    const bool image = suffix(".bmp") || suffix(".png") ||
                       suffix(".jpg") || suffix(".jpeg");
    if (image) bitmapFiles.push_back(name);
  }
  f_closedir(&dir);
  std::sort(bitmapFiles.begin(), bitmapFiles.end());
}

void V12NativeUI::openSplashPicker()
{
  scanBitmapFiles(FF_MAX_LFN);
  const auto current = v12::loadSplashImage();
  const auto match = std::find(bitmapFiles.begin(), bitmapFiles.end(), current);
  screen = Screen::SplashPicker;
  selection = match == bitmapFiles.end() ? 0 : match - bitmapFiles.begin() + 1;
  scroll = std::max(0, selection - visibleRows(screen) + 1);
  actionMessage.clear();
}

void V12NativeUI::selectSplashImage()
{
  const std::string name = selection == 0 ? "" : bitmapFiles[selection - 1];
  if (!name.empty()) {
    const std::string path = BITMAPS_PATH "/" + name;
    const std::unique_ptr<BitmapBuffer> image(BitmapBuffer::loadBitmap(path.c_str()));
    if (!image) {
      actionMessage = "IMAGE COULD NOT BE OPENED";
      return;
    }
  }
  if (!v12::saveSplashImage(name)) {
    actionMessage = "SD SAVE FAILED";
    return;
  }
  closeSplashPicker();
}

void V12NativeUI::closeSplashPicker()
{
  screen = Screen::Palette;
  selection = appearanceSplashScreen;
  scroll = 0;
  actionMessage.clear();
}

void V12NativeUI::openLibraryOptions()
{
  previousScreen = screen;
  libraryReturnScroll = scroll;
  auto models = libraryModels();
  libraryReturnModel = selection < static_cast<int>(models.size()) ?
                       models[selection] : nullptr;
  screen = Screen::LibraryOptions;
  selection = 0;
  scroll = 0;
  redraw();
}

void V12NativeUI::openSort()
{
  sortFocusedModel = libraryReturnModel;
  screen = Screen::SortModels;
  selection = std::clamp<int>(modelCellManager.sortOrder() - NAME_ASC, 0, 3);
  scroll = 0;
  redraw();
}

void V12NativeUI::applySort()
{
  modelCellManager.setSortOrder(static_cast<ModelsSortBy>(NAME_ASC + selection));
  storageCheck(true);
  auto models = libraryModels();
  auto position = std::find(models.begin(), models.end(), sortFocusedModel);
  selection = position == models.end() ? models.size() : position - models.begin();
  scroll = std::max(0, selection - 5);
  screen = previousScreen;
  redraw();
}

void V12NativeUI::drawBitmapImage(lv_draw_ctx_t* ctx, int slot,
                                  const char* filename, int x, int y)
{
  images.draw(ctx, slot, filename, x, y);
}

void V12NativeUI::drawModelImage(lv_draw_ctx_t* ctx, int slot,
                                 ModelCell* model, int x, int y,
                                 int width, int height)
{
  images.draw(ctx, slot, model->modelBitmap, x, y, width, height);
}
