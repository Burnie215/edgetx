/*
 * HelloRadio V12 native SD browser and tool data.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "native_ui.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "edgetx.h"
#include "gui_common.h"
#include "hal/adc_driver.h"
#include "hal/module_port.h"
#include "io/frsky_firmware_update.h"
#include "io/multi_firmware_update.h"
#include "lib_file.h"
#include "menus.h"
#include "native_modal.h"
#include "os/sleep.h"
#include "pulses/modules_helpers.h"
#include "radio_tools.h"
#include "sdcard.h"
#include "standalone_lua.h"
#include "strhelpers.h"
#include "timers.h"
#include "telemetry/ghost.h"
#include "telemetry/telemetry_sensors.h"
#include "thirdparty/lvgl/src/extra/libs/qrcode/qrcodegen.h"

namespace {

constexpr const char* locatorNames[] = {"Geo URI", "Android search", "Google Maps",
                                       "Apple Maps", "CoMaps", "Guru Maps"};
constexpr const char* locatorPrefixes[] = {
  "geo:", "geo:0,0?q=", "https://www.google.com/maps/search/?api=1&query=",
  "https://maps.apple.com/place?coordinate=", "cm://map?ll=", "guru://show?place="
};

std::string degrees(int32_t value)
{
  const uint32_t magnitude = value < 0 ? -uint32_t(value) : uint32_t(value);
  char text[18];
  snprintf(text, sizeof(text), "%s%lu.%06lu", value < 0 ? "-" : "",
           static_cast<unsigned long>(magnitude / 1000000), static_cast<unsigned long>(magnitude % 1000000));
  return text;
}

#if defined(GHOST)
void sendGhostControl(uint8_t action, uint8_t button)
{
  reusableBuffer.ghostMenu.menuAction = action;
  reusableBuffer.ghostMenu.buttonAction = button;
  moduleState[EXTERNAL_MODULE].counter = GHST_MENU_CONTROL;
}
#endif

}  // namespace

bool V12NativeUI::moveDeviceTools(int direction, bool horizontal)
{
  if (screen == Screen::DeviceTools) {
    v12::ListCursor cursor(selection, scroll, 3, v12::ListMetrics::visible);
    cursor.move(direction);
  } else if (screen == Screen::Locator) {
    locatorFormat = std::clamp(locatorFormat + direction, 0, int(std::size(locatorNames)) - 1);
  } else if (screen == Screen::Spectrum) {
    auto& spectrum = reusableBuffer.spectrumAnalyser;
    const uint32_t low = (spectrum.freq - spectrum.span / 2) / 1000000;
    const uint32_t high = (spectrum.freq + spectrum.span / 2) / 1000000;
    spectrum.track = std::clamp<int>(spectrum.track / 1000000 + direction * (horizontal ? 10 : 1), low, high) * 1000000u;
#if defined(GHOST)
  } else if (screen == Screen::GhostMenu) {
    sendGhostControl(GHST_MENU_CTRL_NONE, direction < 0 ? GHST_BTN_JOYUP : GHST_BTN_JOYDOWN);
#endif
  } else {
    return false;
  }
  return true;
}

bool V12NativeUI::activateDeviceTools()
{
  if (screen == Screen::DeviceTools) {
    if (selection == 0) {
      screen = Screen::Locator;
    } else if (selection == 1) {
#if defined(MULTIMODULE)
      if (isModuleMultimodule(EXTERNAL_MODULE)) {
        auto& spectrum = reusableBuffer.spectrumAnalyser;
        memset(&spectrum, 0, sizeof(spectrum));
        spectrum.freqDefault = 2440;
        spectrum.freqMin = 2400;
        spectrum.freqMax = 2485;
        spectrum.spanDefault = spectrum.spanMax = 80;
        spectrum.span = 80000000u;
        spectrum.freq = spectrum.track = 2440000000u;
        spectrum.step = spectrum.span / LCD_W;
        spectrum.dirty = true;
        moduleState[EXTERNAL_MODULE].mode = MODULE_MODE_SPECTRUM_ANALYSER;
        screen = Screen::Spectrum;
      }
#endif
      return true;
    } else {
#if defined(GHOST)
      if (isModuleGhost(EXTERNAL_MODULE)) {
        memset(&reusableBuffer.ghostMenu, 0, sizeof(reusableBuffer.ghostMenu));
        sendGhostControl(GHST_MENU_CTRL_OPEN, GHST_BTN_NONE);
        screen = Screen::GhostMenu;
      }
#endif
      return true;
    }
  }
  if (screen == Screen::Locator) {
    locatorAvailable = false;
    for (int i = 0; i < MAX_TELEMETRY_SENSORS; ++i) {
      auto& item = telemetryItems[i];
      if (!isGPSSensor(i + 1) || !item.isAvailable()) continue;
      locatorLatitude = item.gps.latitude;
      locatorLongitude = item.gps.longitude;
      locatorAvailable = true;
      break;
    }
    return true;
  }
#if defined(GHOST)
  if (screen == Screen::GhostMenu) {
    sendGhostControl(GHST_MENU_CTRL_NONE, GHST_BTN_JOYPRESS);
    return true;
  }
#endif
  return screen == Screen::Spectrum;
}

bool V12NativeUI::backDeviceTools(bool close)
{
  if (screen == Screen::DeviceTools) {
    screen = Screen::Tools;
    selection = 6;
  } else if (screen == Screen::Locator) {
    screen = Screen::DeviceTools;
    selection = scroll = 0;
  } else if (screen == Screen::Spectrum) {
    if (moduleState[EXTERNAL_MODULE].mode == MODULE_MODE_SPECTRUM_ANALYSER)
      moduleState[EXTERNAL_MODULE].mode = MODULE_MODE_NORMAL;
    screen = Screen::DeviceTools;
    selection = 1;
    scroll = 0;
#if defined(GHOST)
  } else if (screen == Screen::GhostMenu) {
    if (!close) {
      sendGhostControl(GHST_MENU_CTRL_NONE, GHST_BTN_JOYLEFT);
    } else {
      sendGhostControl(GHST_MENU_CTRL_CLOSE, GHST_BTN_NONE);
      sleep_ms(10);
      screen = Screen::DeviceTools;
      selection = 2;
      scroll = 0;
    }
#endif
  } else {
    return false;
  }
  return true;
}

void V12NativeUI::refreshDeviceTools()
{
#if defined(GHOST)
  if (screen == Screen::GhostMenu) {
    if (reusableBuffer.ghostMenu.menuStatus == GHST_MENU_STATUS_UNOPENED)
      sendGhostControl(GHST_MENU_CTRL_OPEN, GHST_BTN_NONE);
    else if (reusableBuffer.ghostMenu.menuStatus == GHST_MENU_STATUS_CLOSING)
      backDeviceTools(true);
    redraw();
  }
#endif
  if (screen == Screen::Spectrum) redraw();
}

bool V12NativeUI::drawDeviceTools(lv_draw_ctx_t* ctx)
{
  auto ui = detailPainter(ctx);
  if (screen == Screen::DeviceTools) {
    using Icon = v12::DesignIcon;
    ui.title("DEVICE TOOLS", nullptr);
    ui.navigationRow(ui.plainListY(0), selection == 0, Icon::Pin, "GPS model locator");
    ui.navigationRow(ui.plainListY(1), selection == 1, Icon::Scope, "Spectrum analyser", "MULTI",
                     isModuleMultimodule(EXTERNAL_MODULE));
    ui.navigationRow(ui.plainListY(2), selection == 2, Icon::Radio, "Ghost module", "",
                     isModuleGhost(EXTERNAL_MODULE));
    ui.footer("EXIT  TOOLS", "ENTER  OPEN");
  } else if (screen == Screen::Locator) {
    auto ui = detailPainter(ctx, {std::size(locatorNames), locatorFormat});
    ui.title(ui.layout() == v12::Design::Fusion ? "GPS LOCATOR" : "GPS MODEL LOCATOR",
             locatorNames[locatorFormat]);
    if (locatorAvailable) {
      const auto coordinates = degrees(locatorLatitude) + "," + degrees(locatorLongitude);
      const auto uri = locatorPrefixes[locatorFormat] + coordinates;
      ui.label(12, 39, 296, 18, coordinates.c_str(), v12::theme.text(), FONT(XS), LV_TEXT_ALIGN_CENTER);
      uint8_t scratch[qrcodegen_BUFFER_LEN_FOR_VERSION(7)];
      uint8_t encoded[qrcodegen_BUFFER_LEN_FOR_VERSION(7)];
      if (qrcodegen_encodeText(uri.c_str(), scratch, encoded, qrcodegen_Ecc_LOW,
                              1, 7, qrcodegen_Mask_AUTO, true)) {
        const int size = qrcodegen_getSize(encoded);
        const int unit = 146 / (size + 8);
        const int side = (size + 8) * unit;
        const int left = (LCD_W - side) / 2;
        const int top = 60 + (146 - side) / 2;
        ui.box(left, top, side, side, lv_color_white(), lv_color_white());
        for (int j = 0; j < size; ++j) {
          int i = 0;
          while (i < size) {
            if (!qrcodegen_getModule(encoded, i, j)) { ++i; continue; }
            const int start = i++;
            while (i < size && qrcodegen_getModule(encoded, i, j)) ++i;
            ui.box(left + (start + 4) * unit, top + (j + 4) * unit,
                   (i - start) * unit, unit, lv_color_black(), lv_color_black());
          }
        }
      }
    } else {
      ui.label(15, 63, 287, 26, STR_NODATA, v12::theme.muted());
    }
    ui.footer("ROTATE  MAP FORMAT", "ENTER  REFRESH");
  } else if (screen == Screen::Spectrum) {
    ui.title("SPECTRUM ANALYSER", "2.4 GHz / MULTI");
    const auto& spectrum = reusableBuffer.spectrumAnalyser;
    constexpr int baseline = 194;
    for (int x = 0; x < LCD_W; ++x) {
      const int height = std::min<int>(spectrum.bars[x], 90) * 145 / 90;
      if (height) ui.line(x, baseline, x, baseline - height, v12::theme.accent());
    }
    ui.line(0, baseline, LCD_W - 1, baseline, v12::theme.outline());
    if (spectrum.step) {
      const int track = std::clamp<int>((spectrum.track - (spectrum.freq - spectrum.span / 2)) / spectrum.step, 0, LCD_W - 1);
      ui.line(track, 34, track, baseline, v12::theme.warm());
    }
    const auto freq = std::to_string(spectrum.track / 1000000u) + " MHz";
    ui.label(12, 201, 296, 14, freq.c_str(), v12::theme.text(), FONT(XXS));
    ui.footer("EXIT  STOP", "ROTATE  TRACK");
#if defined(GHOST)
  } else if (screen == Screen::GhostMenu) {
    ui.title("GHOST MODULE", nullptr);
    for (int i = 0; i < GHST_MENU_LINES; ++i) {
      const auto line = reusableBuffer.ghostMenu.line[i];
      const int length = strnlen(line.menuText, sizeof(line.menuText));
      const int split = std::clamp<int>(line.splitLine, 0, length);
      const std::string label(line.menuText, split ? split : length);
      const bool focused = line.lineFlags & (GHST_LINE_FLAGS_LABEL_SELECT | GHST_LINE_FLAGS_VALUE_SELECT);
      const bool editing = line.lineFlags & GHST_LINE_FLAGS_VALUE_EDIT;
      ui.valueRow(ui.plainListY(i), focused, label.c_str(), split ? line.menuText + split : "", editing);
    }
    ui.footer("HOLD EXIT  CLOSE", "ENTER  SELECT");
#endif
  } else {
    return false;
  }
  return true;
}

void V12NativeUI::openLuaTools(bool fromMenu)
{
  luaToolsFromMenu = fromMenu;
  luaToolNames.clear();
#if defined(LUA)
  unloadLuaTools();
  loadLuaTools();
  for (int i = 0; const auto* entry = getLuaTool(i); ++i)
    luaToolNames.push_back(entry->label);
#endif
  screen = Screen::LuaTools;
  selection = scroll = 0;
  actionMessage.clear();
}

void V12NativeUI::runLuaToolAtSelection()
{
#if defined(LUA)
  if (const auto* entry = getLuaTool(selection)) {
    entry->exec(entry->path);
    actionMessage = StandaloneLuaWindow::instance() ? "" : "SCRIPT COULD NOT START";
  }
#endif
}

void V12NativeUI::openCalibration(bool startup)
{
  startupCalibration = startup;
  screen = Screen::Calibration;
  selection = scroll = 0;
  menuCalibrationState = CALIB_START;
  lv_timer_set_period(refreshTimer, 10);
  redraw();
}

void V12NativeUI::sampleCalibration()
{
  if (menuCalibrationState == CALIB_MOVE_STICKS) adcCalibSetMinMax();
}

void V12NativeUI::advanceCalibration()
{
  switch (menuCalibrationState) {
    case CALIB_START:
      menuCalibrationState = CALIB_SET_MIDPOINT;
      break;
    case CALIB_SET_MIDPOINT: {
      const auto* data = reinterpret_cast<const uint8_t*>(g_eeGeneral.calib);
      calibrationBackup.assign(data, data + sizeof(g_eeGeneral.calib));
      adcCalibSetMidPoint();
      menuCalibrationState = CALIB_MOVE_STICKS;
      break;
    }
    case CALIB_MOVE_STICKS:
      adcCalibStore();
      storageCheck(true);
      calibrationBackup.clear();
      menuCalibrationState = CALIB_STORE;
      break;
    case CALIB_STORE:
      closeCalibration();
      break;
  }
}

void V12NativeUI::closeCalibration()
{
  if (!calibrationBackup.empty()) {
    memcpy(g_eeGeneral.calib, calibrationBackup.data(), calibrationBackup.size());
    calibrationBackup.clear();
  }
  menuCalibrationState = CALIB_START;
  lv_timer_set_period(refreshTimer, 100);
  if (systemReturnScreen == Screen::Calibration) {
    openSystemMenu();
    return;
  }
  screen = startupCalibration ? Screen::Home : Screen::Tools;
  selection = startupCalibration ? 0 : 2;
}

void V12NativeUI::drawCalibration(lv_draw_ctx_t* ctx)
{
  auto ui = detailPainter(ctx);
  ui.title(STR_MENUCALIBRATION, nullptr);
  const char* instruction = menuCalibrationState == CALIB_SET_MIDPOINT ? STR_SETMIDPOINT :
      menuCalibrationState == CALIB_MOVE_STICKS ? STR_MOVESTICKSPOTS :
      menuCalibrationState == CALIB_STORE ? STR_CALIB_DONE : "Calibrate sticks and pots";
  ui.label(12, 39, 290, 30, instruction, v12::theme.text(), FONT(XS));
  const int stickCount = adcGetMaxInputs(ADC_INPUT_MAIN);
  const int potCount = adcGetMaxInputs(ADC_INPUT_FLEX);
  const int potOffset = adcGetInputOffset(ADC_INPUT_FLEX);
  for (int i = 0; i < stickCount + potCount; ++i) {
    const int x = 12 + (i % 2) * 154;
    const int y = 81 + (i / 2) * 25;
    const int input = i < stickCount ? i : potOffset + i - stickCount;
    const int percent = std::clamp(calcRESXto100(calibratedAnalogs[input]), -100, 100);
    ui.label(x, y, 34, 15, i < stickCount ? getMainControlLabel(i) : getPotLabel(i - stickCount),
             v12::theme.muted(), FONT(XXS));
    ui.line(x + 36, y + 7, x + 141, y + 7, v12::theme.outline());
    ui.line(x + 88, y + 3, x + 88, y + 11, v12::theme.muted());
    const int mark = x + 88 + percent / 2;
    ui.box(mark - 2, y + 4, 5, 7, v12::theme.accent(), v12::theme.accent());
  }
  const char* next = menuCalibrationState == CALIB_START ? "ENTER  START" :
      menuCalibrationState == CALIB_MOVE_STICKS ? "ENTER  SAVE" :
      menuCalibrationState == CALIB_STORE ? "ENTER  DONE" : "ENTER  NEXT";
  if (ui.layout() == v12::Design::Fusion)
    ui.label(12, 88 + ((stickCount + potCount + 1) / 2) * 25, 290, 19, next, v12::theme.accent());
  else ui.footer(menuCalibrationState == CALIB_STORE ? "EXIT" : "EXIT  CANCEL", next);
}

std::vector<std::string> V12NativeUI::filesByExtension(const std::string& path,
                                                       const char* extensions, size_t limit)
{
  std::vector<std::string> files;
  DIR directory;
  if (f_opendir(&directory, path.c_str()) == FR_OK) {
    FILINFO entry;
    while (f_readdir(&directory, &entry) == FR_OK && entry.fname[0]) {
      if (entry.fname[0] == '.' || (entry.fattrib & (AM_DIR | AM_HID | AM_SYS)))
        continue;
      const char* extension = getFileExtension(entry.fname);
      if (!extension || !isExtensionMatching(extension, extensions)) continue;
      const size_t length = extension - entry.fname;
      if (length && length <= limit) files.emplace_back(entry.fname, length);
    }
    f_closedir(&directory);
  }
  std::sort(files.begin(), files.end());
  files.erase(std::unique(files.begin(), files.end()), files.end());
  return files;
}

void V12NativeUI::openSpecialFilePicker()
{
  const v12::SpecialSlot slot{specialIndex, globalFunctions};
  specialFiles = filesByExtension(v12::specialFileDirectory(slot),
                                 v12::specialFileExtensions(slot),
                                 v12::specialFileNameLimit(slot));
  specialPickerRow = selection;
  const auto name = v12::specialFileName({specialIndex, globalFunctions});
  const auto match = std::find(specialFiles.begin(), specialFiles.end(), name);
  selection = match == specialFiles.end() ? 0 : match - specialFiles.begin() + 1;
  scroll = std::max(0, selection - v12::ListMetrics::choices + 1);
  screen = Screen::SpecialFilePicker;
}

int V12NativeUI::sdItemCount() const
{
  return sdEntries.size() + (sdPath == "/" ? 0 : 1);
}

std::string V12NativeUI::sdFullPath(const std::string& name) const
{
  return sdPath == "/" ? "/" + name : sdPath + "/" + name;
}

namespace {

bool destAvailable(const std::string& path)
{
  return path.size() <= FF_MAX_LFN && !isFileAvailable(path.c_str());
}

bool copyNewFile(const std::string& from, const std::string& to)
{
  FIL source, target;
  if (f_open(&source, from.c_str(), FA_READ) != FR_OK) return false;
  if (f_open(&target, to.c_str(), FA_CREATE_NEW | FA_WRITE) != FR_OK) {
    f_close(&source);
    return false;
  }
  bool success = true;
  UINT count = 0;
  char data[512];
  do {
    UINT written = 0;
    success = f_read(&source, data, sizeof(data), &count) == FR_OK &&
              (!count || (f_write(&target, data, count, &written) == FR_OK && written == count));
    WDG_RESET();
  } while (success && count == sizeof(data));
  success = f_close(&target) == FR_OK && success;
  f_close(&source);
  if (!success) f_unlink(to.c_str());
  return success;
}

}  // namespace

void V12NativeUI::openSdActions()
{
  sdCommands.clear();
  sdTarget = {};
  const int index = selection - (sdPath == "/" ? 0 : 1);
  if (index >= 0 && index < static_cast<int>(sdEntries.size())) {
    sdTarget = sdEntries[index];
    if (!sdTarget.directory) {
      const auto* ext = getFileExtension(sdTarget.name.c_str());
      if (ext && isExtensionMatching(ext, SOUNDS_EXT))
        sdCommands.push_back({SdAction::Play, "Play audio"});
#if defined(LUA)
      if (ext && isExtensionMatching(ext, SCRIPTS_EXT))
        sdCommands.push_back({SdAction::RunScript, "Run Lua script"});
#endif
      if (ext && sdPath == BITMAPS_PATH && sdTarget.name.size() <= LEN_BITMAP_NAME &&
          isExtensionMatching(ext, BITMAPS_EXT))
        sdCommands.push_back({SdAction::AssignImage, "Use as model image"});
      const auto path = sdFullPath(sdTarget.name);
#if defined(MULTIMODULE) && !defined(DISABLE_MULTI_UPDATE)
      if (ext && isExtensionMatching(ext, MULTI_FIRMWARE_EXT)) {
        MultiFirmwareInformation info;
        if (!info.readMultiFirmwareInformation(path.c_str()) && info.isMultiExternalFirmware())
          sdCommands.push_back({SdAction::FlashMulti, "Flash external MULTI"});
      } else if (ext && isExtensionMatching(ext, ELRS_FIRMWARE_EXT)) {
        sdCommands.push_back({SdAction::FlashElrs, "Flash external ELRS"});
      }
#endif
#if defined(HARDWARE_EXTERNAL_MODULE)
      if (ext && isExtensionMatching(ext, SPORT_FIRMWARE_EXT)) {
        const auto* sport = modulePortGetModuleDescription(SPORT_MODULE);
        if (sport && sport->set_pwr) sdCommands.push_back({SdAction::FlashSport, "Flash S.Port device"});
#if defined(HARDWARE_INTERNAL_MODULE)
        sdCommands.push_back({SdAction::FlashFrskyInternal, "Flash internal module"});
#endif
        sdCommands.push_back({SdAction::FlashFrsky, "Flash external FrSky"});
      } else if (ext && isExtensionMatching(ext, FRSKY_FIRMWARE_EXT)) {
        FrSkyFirmwareInformation info;
        if (!readFrSkyFirmwareInformation(path.c_str(), info)) {
#if defined(INTERNAL_MODULE_PXX1) || defined(INTERNAL_MODULE_PXX2)
          sdCommands.push_back({SdAction::FlashFrskyInternal, "Flash internal module"});
#endif
          if (info.productFamily == FIRMWARE_FAMILY_EXTERNAL_MODULE)
            sdCommands.push_back({SdAction::FlashFrsky, "Flash external FrSky"});
          if (info.productFamily == FIRMWARE_FAMILY_RECEIVER || info.productFamily == FIRMWARE_FAMILY_SENSOR) {
            const auto* sport = modulePortGetModuleDescription(SPORT_MODULE);
            sdCommands.push_back(sport && sport->set_pwr ?
                SdCommand{SdAction::FlashSport, "Flash S.Port device"} :
                SdCommand{SdAction::FlashFrsky, "Flash external FrSky"});
          }
        }
      }
#endif
      sdCommands.push_back({SdAction::Copy, "Copy file"});
      sdCommands.push_back({SdAction::Cut, "Cut file"});
    }
    sdCommands.push_back({SdAction::Rename, "Rename"});
    sdCommands.push_back({SdAction::Delete, "Delete"});
  }
  if (!sdClipboardPath.empty()) sdCommands.push_back({SdAction::Paste, "Paste here"});
  sdCommands.push_back({SdAction::NewFolder, "New folder"});
  sdBrowserSelection = selection;
  sdBrowserScroll = scroll;
  overlayBaseScreen = screen;
  overlayBaseSelection = selection;
  overlayBaseScroll = scroll;
  selection = scroll = 0;
  screen = Screen::SdActions;
}

void V12NativeUI::finishSdAction(const char* status)
{
  screen = Screen::SdBrowser;
  selection = std::clamp(sdBrowserSelection, 0, std::max(0, sdItemCount() - 1));
  scroll = std::min(sdBrowserScroll, selection);
  actionMessage = status;
}

void V12NativeUI::applySdAction()
{
  if (selection < 0 || selection >= static_cast<int>(sdCommands.size())) return;
  const auto command = sdCommands[selection].action;
  const auto path = sdFullPath(sdTarget.name);
  if (!sdTarget.name.empty() && path.size() > FF_MAX_LFN &&
      command != SdAction::NewFolder && command != SdAction::Paste) {
    finishSdAction("PATH TOO LONG");
    return;
  }
  switch (command) {
    case SdAction::Play:
      audioQueue.stopAll();
      audioQueue.playFile(path.c_str(), 0, ID_PLAY_FROM_SD_MANAGER);
      finishSdAction("PLAYING AUDIO");
      break;
    case SdAction::AssignImage:
      memset(g_model.header.bitmap, 0, sizeof(g_model.header.bitmap));
      memcpy(g_model.header.bitmap, sdTarget.name.data(), sdTarget.name.size());
      storageDirty(EE_MODEL);
      storageCheck(true);
      finishSdAction("MODEL IMAGE ASSIGNED");
      break;
    case SdAction::RunScript:
#if defined(LUA)
      luaExecStandalone(path.c_str());
      finishSdAction(StandaloneLuaWindow::instance() ? "" : "SCRIPT COULD NOT START");
#endif
      break;
    case SdAction::FlashMulti:
    case SdAction::FlashElrs:
    case SdAction::FlashFrsky:
    case SdAction::FlashFrskyInternal:
    case SdAction::FlashSport: {
      if (v12::confirm(sdCommands[selection].label, sdTarget.name.c_str(), true, {})) {
        v12::runProgress([&](const ProgressHandler& progress) {
#if defined(MULTIMODULE) && !defined(DISABLE_MULTI_UPDATE)
          if (command == SdAction::FlashMulti || command == SdAction::FlashElrs) {
            MultiDeviceFirmwareUpdate device(EXTERNAL_MODULE,
                command == SdAction::FlashMulti ? MULTI_TYPE_MULTIMODULE : MULTI_TYPE_ELRS);
            device.flashFirmware(path.c_str(), progress);
            return;
          }
#endif
#if defined(HARDWARE_EXTERNAL_MODULE)
          const auto module = command == SdAction::FlashSport ? SPORT_MODULE :
                              command == SdAction::FlashFrskyInternal ? INTERNAL_MODULE : EXTERNAL_MODULE;
          FrskyDeviceFirmwareUpdate device(module);
          device.flashFirmware(path.c_str(), progress);
#endif
        });
      }
      finishSdAction("");
      break;
    }
    case SdAction::Copy:
    case SdAction::Cut:
      sdClipboardPath = path;
      sdClipboardName = sdTarget.name;
      sdClipboardMove = command == SdAction::Cut;
      finishSdAction(sdClipboardMove ? "FILE CUT" : "FILE COPIED");
      break;
    case SdAction::Paste: {
      const auto target = sdFullPath(sdClipboardName);
      if (!destAvailable(target)) {
        finishSdAction("DESTINATION UNAVAILABLE");
        break;
      }
      const bool ok = sdClipboardMove ? f_rename(sdClipboardPath.c_str(), target.c_str()) == FR_OK :
                                        copyNewFile(sdClipboardPath, target);
      if (ok) {
        if (sdClipboardMove) sdClipboardPath.clear();
        scanSdDirectory();
      }
      finishSdAction(ok ? "FILE PASTED" : "PASTE FAILED");
      break;
    }
    case SdAction::Rename:
    case SdAction::NewFolder: {
      sdNameAction = command;
      const auto* ext = sdTarget.directory ? nullptr : getFileExtension(sdTarget.name.c_str());
      editBuffer = command == SdAction::NewFolder ? "" :
          sdTarget.name.substr(0, ext ? ext - sdTarget.name.c_str() : std::string::npos);
      actionMessage.clear();
      selection = 0;
      screen = Screen::SdNameEntry;
      break;
    }
    case SdAction::Delete:
      if (v12::confirm("DELETE SD ENTRY", sdTarget.name.c_str(), true, {})) {
        const auto result = f_unlink(path.c_str());
        if (result == FR_OK) scanSdDirectory();
        finishSdAction(result == FR_OK ? "ENTRY DELETED" : "DELETE FAILED / FOLDER MUST BE EMPTY");
      } else {
        finishSdAction("");
      }
      break;
  }
}

void V12NativeUI::saveSdName()
{
  if (editBuffer.empty() || editBuffer.front() == '.' || editBuffer.back() == ' ' ||
      editBuffer.find_first_of("\\/:*?\"<>|") != std::string::npos) {
    actionMessage = "ENTER A VALID NAME";
    return;
  }
  const bool rename = sdNameAction == SdAction::Rename;
  const auto* ext = rename && !sdTarget.directory ? getFileExtension(sdTarget.name.c_str()) : nullptr;
  const auto name = editBuffer + (ext ? ext : "");
  if (rename && name == sdTarget.name) {
    finishSdAction("");
    return;
  }
  const auto target = sdFullPath(name);
  if (!destAvailable(target)) {
    actionMessage = "NAME IN USE OR UNAVAILABLE";
    return;
  }
  const auto result = rename ? f_rename(sdFullPath(sdTarget.name).c_str(), target.c_str()) :
                               f_mkdir(target.c_str());
  if (result != FR_OK) {
    actionMessage = rename ? "RENAME FAILED" : "CREATE FAILED";
    return;
  }
  scanSdDirectory();
  const auto match = std::find_if(sdEntries.begin(), sdEntries.end(),
      [&](const SdEntry& entry) { return entry.name == name; });
  if (match != sdEntries.end()) {
    sdBrowserSelection = match - sdEntries.begin() + (sdPath == "/" ? 0 : 1);
    sdBrowserScroll = std::max(0, sdBrowserSelection - v12::ListMetrics::visible + 1);
  }
  finishSdAction(rename ? "ENTRY RENAMED" : "FOLDER CREATED");
}

void V12NativeUI::scanSdDirectory()
{
  sdEntries.clear();
  actionMessage.clear();
  DIR directory;
  if (f_opendir(&directory, sdPath.c_str()) != FR_OK) {
    actionMessage = "SD DIRECTORY ERROR";
    return;
  }
  FILINFO entry;
  while (f_readdir(&directory, &entry) == FR_OK && entry.fname[0]) {
    if (entry.fname[0] == '.' || (entry.fattrib & (AM_HID | AM_SYS)))
      continue;
    sdEntries.push_back({entry.fname, bool(entry.fattrib & AM_DIR),
                         static_cast<uint32_t>(entry.fsize)});
  }
  f_closedir(&directory);
  std::sort(sdEntries.begin(), sdEntries.end(),
            [](const SdEntry& left, const SdEntry& right) {
              if (left.directory != right.directory) return left.directory;
              return left.name < right.name;
            });
}

void V12NativeUI::openSdParent()
{
  if (sdPath == "/") {
    screen = Screen::Tools;
    selection = 1;
    scroll = 0;
    return;
  }
  auto slash = sdPath.rfind('/');
  sdPath = slash == 0 ? "/" : sdPath.substr(0, slash);
  scanSdDirectory();
  selection = 0;
  scroll = 0;
}

void V12NativeUI::openSdEntry()
{
  if (sdPath != "/" && selection == 0) {
    openSdParent();
    return;
  }
  int index = selection - (sdPath == "/" ? 0 : 1);
  if (index < 0 || index >= static_cast<int>(sdEntries.size())) return;
  const auto& entry = sdEntries[index];
  const auto fullPath = sdFullPath(entry.name);
  if (fullPath.size() > FF_MAX_LFN) {
    actionMessage = "PATH TOO LONG";
    return;
  }
  if (entry.directory) {
    sdPath = fullPath;
    scanSdDirectory();
    selection = 0;
    scroll = 0;
    return;
  }

  previewName = entry.name;
  sdBitmapPreview.clear();
  previewLines.clear();
  const auto* ext = getFileExtension(entry.name.c_str());
  if (ext && isExtensionMatching(ext, BITMAPS_EXT)) {
    sdBitmapPreview = fullPath;
    screen = Screen::SdPreview;
    scroll = 0;
    return;
  }
  if (ext && (isExtensionMatching(ext, TEXT_EXT) || isExtensionMatching(ext, LOGS_EXT) ||
              isExtensionMatching(ext, SCRIPT_EXT) || isExtensionMatching(ext, YAML_EXT))) {
    v12::showDocument(fullPath, previewName.c_str(), false);
    return;
  }
  FIL file;
  if (f_open(&file, fullPath.c_str(), FA_READ) != FR_OK) {
    previewLines.push_back("Cannot open file");
  } else {
    char bytes[2049] = {};
    UINT length = 0;
    FRESULT result = f_read(&file, bytes, sizeof(bytes) - 1, &length);
    f_close(&file);
    if (result != FR_OK) {
      previewLines.push_back("Cannot read file");
    } else {
      int controls = 0;
      for (UINT i = 0; i < length; ++i)
        if (bytes[i] == 0 ||
            (static_cast<unsigned char>(bytes[i]) < 32 &&
             bytes[i] != '\n' && bytes[i] != '\r' && bytes[i] != '\t'))
          ++controls;
      if (controls > 8) {
        previewLines.push_back("Binary file - no text preview");
      } else {
        std::string line;
        for (UINT i = 0; i < length && previewLines.size() < 96; ++i) {
          const unsigned char character = bytes[i];
          if (character == '\r') continue;
          if (character == '\n' || line.size() >= 47) {
            previewLines.push_back(line);
            line.clear();
            if (character == '\n') continue;
          }
          line.push_back(character == '\t' ? ' ' :
                         (std::isprint(character) ? character : '.'));
        }
        if (!line.empty() && previewLines.size() < 96)
          previewLines.push_back(line);
        if (previewLines.empty()) previewLines.push_back("Empty file");
      }
    }
  }
  screen = Screen::SdPreview;
  scroll = 0;
}
