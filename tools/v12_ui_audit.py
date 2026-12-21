#!/usr/bin/env python3
# V12 Fusion project. Distributed under the GNU GPL version 2. See LICENSE.
"""Compare named actions and their control definitions in the two V12 UIs."""

from argparse import ArgumentParser
from dataclasses import dataclass
from functools import cache
import json
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
UI = "radio/src/gui/colorlcd/"
NATIVE = UI + "v12/"


@dataclass(frozen=True)
class Probe:
    file: str
    pattern: str
    alternatives: tuple["Probe", ...] = ()

    def matches(self, revision):
        return bool(re.search(self.pattern, source(self.file, revision), re.MULTILINE)) or any(
            probe.matches(revision) for probe in self.alternatives
        )

    def definitions(self):
        yield self
        for option in self.alternatives:
            yield from option.definitions()


@dataclass(frozen=True)
class Action:
    label: str
    standard: tuple[Probe, ...]
    native: tuple[Probe, ...]
    handlers: tuple[Probe, ...] = ()
    shortcut: bool = False


@cache
def source(file, revision):
    if revision:
        result = subprocess.run(
            ["git", "show", f"{revision}:{file}"], cwd=ROOT, capture_output=True, text=True
        )
        if result.returncode:
            # An absent source in a historical revision is an absent control.
            return ""
        code = result.stdout
    else:
        path = ROOT / file
        code = path.read_text(encoding="utf-8") if path.is_file() else ""
    # Keep string literals including // in URLs. Strip out commented examples.
    return re.sub(r'"(?:\\.|[^"\\])*"|//[^\n]*|/\*[\s\S]*?\*/',
                  lambda match: match[0] if match[0].startswith('"') else " ",
                  code)


def stock(file, identifier):
    return Probe(UI + "model/" + file, rf"\baddLine\(\s*{identifier}\s*,")


def text(file, literal):
    return Probe(NATIVE + file, '"' + re.escape(literal) + '"')


def code(fragment, file="native_ui.cpp"):
    return Probe(NATIVE + file, re.escape(fragment))


def button(file, identifier):
    return Probe(UI + "model/" + file, rf"\bnew TextButton\([^;]+?\b{identifier}\b")


def context(file, name, standard, native, handler=None):
    return Action(name, (stock(file, standard),),
                  (text("native_ui_draw.cpp", native),),
                  (code(handler),) if handler else ())


def line_actions(file, edit_screen, mix=False):
    names = (
        ("Insert before", "STR_INSERT_BEFORE", "InsertBefore"),
        ("Insert after", "STR_INSERT_AFTER", "InsertAfter"),
        ("Copy", "STR_COPY", "Copy"),
        ("Move", "STR_MOVE", "Move"),
    )
    native_menu = "MixActions" if mix else "InputActions"
    menu = code(f"screen = Screen::{native_menu};")
    actions = [Action("Edit", (stock(file, "STR_EDIT"),),
                      (code(f"screen = Screen::{edit_screen};"),),
                      (code(f"if (screen == Screen::{edit_screen})"),))]
    for label, token, legacy in [
        ("Paste before", "STR_PASTE_BEFORE", "PasteBefore"),
        ("Paste after", "STR_PASTE_AFTER", "PasteAfter"),
    ]:
        controls = Probe(NATIVE + "native_ui_draw.cpp", r'"(?:TURN  POSITION|(?:PAGE|L/R)  BEFORE / AFTER)"',
                         (text("native_ui.h", label),))
        handler = Probe(NATIVE + "native_ui.cpp", re.escape("changePlacementSide(direction);"),
                        (code("linePlacement.after = direction > 0;"),
                         code(f"case LineAction::{legacy}:")))
        actions.append(Action(label, (stock(file, token),), (controls,), (handler,)))
    actions.extend(
        Action(label, (stock(file, original),), (text("native_ui.h", label),),
               (menu, code(f"case LineAction::{operation}:")))
        for label, original, operation in names
    )
    actions.append(
        Action("Delete", (stock(file, "STR_DELETE"),),
               (line_control("Delete", mix),))
    )
    actions.append(
        Action("Duplicate", (), (line_control("Duplicate", mix),), shortcut=True)
    )
    if mix:
        for label in ("Move up", "Move down"):
            actions.append(Action(label, (), (line_control(label, mix),), (menu,), shortcut=True))
        actions.append(
            Action("Live mixer monitors", (Probe(UI + "model/" + file, r"\bSTR_SHOW_MIXER_MONITORS\b"),),
                   (text("native_ui.h", "Show mixer monitors"),), (code("case LineAction::ToggleMonitors:"),))
        )
    return actions


def line_control(label, mix):
    # Treat a historical label and its replacement as one logical placement.
    screen = "MixActions" if mix else "InputActions"
    return Probe(NATIVE + "native_ui.h",
                 rf'lineActionNames\[\][^}}]+?"{re.escape(label)}"',
                 (Probe(NATIVE + "native_ui_draw.cpp",
                        rf'if \(screen == Screen::{screen}\) \{{(?:(?!^  \}})[\s\S])*?"{re.escape(label)}"'),))


def output_action(label, original, native, handler):
    return Action(label, (stock("model_outputs.cpp", original),),
                  (text("native_ui.h", native),), (code(handler),))


def diagnostic(label, standard, native, *handlers):
    return Action(label, tuple(Probe(UI + file, pattern) for file, pattern in standard),
                  (text("native_ui_diagnostics.cpp", native),),
                  tuple(code(handler, "native_ui_diagnostics.cpp") for handler in handlers))


AREAS = {
    "Model library": [
        context("model_select.cpp", "Select", "STR_SELECT_MODEL", "Select", "selectLibraryModel();"),
        context("model_select.cpp", "Duplicate", "STR_DUPLICATE_MODEL", "Duplicate", "pendingAction == Action::Duplicate"),
        context("model_select.cpp", "Assign labels", "STR_LABEL_MODEL", "Labels", "screen = Screen::Labels;"),
        context("model_select.cpp", "Save template", "STR_SAVE_TEMPLATE", "Save template", "pendingAction == Action::SaveTemplate"),
        context("model_select.cpp", "Delete", "STR_DELETE_MODEL", "Delete", "pendingAction == Action::Delete"),
        Action("Create model", (stock("model_select.cpp", "STR_NEW_MODEL"),),
               (text("native_ui_draw.cpp", "Create new model"), text("native_ui_draw.cpp", "New model")),
               (code("openNewModelSources();"),)),
        Action("Choose layout", (Probe(UI + "model/model_select.cpp", r"\bnew ModelLayoutButton\("),),
               (text("native_ui_draw.cpp", "Switch view"),),
               (code("g_eeGeneral.modelSelectLayout = grid ? 1 : 3;"),)),
        Action("Sort", (Probe(UI + "model/model_select.cpp", r"\bSTR_SORT_MODELS_BY\b"),),
               (text("native_ui_draw.cpp", "Sort models"),), (code("openSort();"),)),
    ],
    "Inputs": line_actions("model_inputs.cpp", "InputDetails"),
    "Mixes": line_actions("model_mixes.cpp", "MixDetails", mix=True),
    "Outputs": [
        Action("Edit", (stock("model_outputs.cpp", "STR_EDIT"),),
               (code("screen = Screen::OutputSettings;"), text("native_ui.h", "Edit output"))),
        output_action("Reset", "STR_RESET", "Reset output", "output->min = output->max = output->offset"),
        output_action("Sticks to offset", "STR_COPY_STICKS_TO_OFS", "Copy sticks to offset", "copySticksToOffset(outputIndex);"),
        output_action("Trims to offset", "STR_COPY_TRIMS_TO_OFS", "Copy trims to offset", "copyTrimsToOffset(outputIndex);"),
        output_action("Copy min/max", "STR_COPY_MIN_MAX_TO_OUTPUTS", "Copy min/max to all outputs", "copyMinMaxToOutputs(outputIndex);"),
        Action("Extended limits", (Probe(UI + "model/model_outputs.cpp", r"\bSTR_ELIMITS\b"),),
               (text("native_ui.h", "Extended limits"), text("model_fields.cpp", "Extended limits"))),
        Action("All trims to subtrims", (button("model_outputs.cpp", "STR_ADD_ALL_TRIMS_TO_SUBTRIMS"),),
               (text("native_ui.h", "Add all trims to subtrims"),), (code("moveTrimsToOffsets();"),)),
    ],
    "Global variables": [
        Action("Edit", (stock("model_gvars.cpp", "STR_EDIT"),),
               (code("screen = Screen::GVarDetails;"),)),
        Action("Clear values", (stock("model_gvars.cpp", "STR_CLEAR"),),
               (text("native_ui.h", "Clear values in all phases"),),
               (code("flight.gvars[gvarIndex] = selection == 1 ? 0"),)),
        Action("Reset links", (stock("model_gvars.cpp", "STR_SF_RESET"),),
               (text("native_ui.h", "Reset links to base phase"),),
               (code("flight.gvars[gvarIndex] = selection == 1 ? 0 : GVAR_MAX + 1;"),)),
    ],
    "Trims": [
        Action("Reset all", (button("model_setup.cpp", "STR_RESET_BTN"),),
               (text("native_ui_draw.cpp", "Reset all trims"),),
               (code("screen = Screen::TrimResetConfirm;"), code("memclear(&flight.trim, sizeof(flight.trim));"))),
        *(
            Action(label, (Probe(UI + "model/model_setup.cpp", rf"STR_DEF\({identifier}\)"),),
                   (text("native_ui_draw.cpp", label),))
            for label, identifier in [
                ("Trim step", "STR_TRIMINC"), ("Extended trims", "STR_ETRIMS"),
                ("Display trims", "STR_DISPLAY_TRIMS"),
            ]
        ),
    ],
    "Telemetry sensors": [
        *(
            Action(label, (button("model_telemetry.cpp", original),),
                   (text("native_ui_draw.cpp", native),), (code(handler),))
            for label, original, native, handler in [
                ("Discover", "STR_DISCOVER_SENSORS", "Discover sensors", "allowNewSensors = !allowNewSensors;"),
                ("New sensor", "STR_TELEMETRY_NEWSENSOR", "+ New sensor", "v12::sensorCreate(index);"),
                ("Delete all", "STR_DELETE_ALL_SENSORS", "Delete all sensors", "delTelemetryIndex(index);"),
            ]
        ),
        Action("Show IDs", (Probe(UI + "model/model_telemetry.cpp", r"\bSTR_SHOW_INSTANCE_ID\b"),),
               (text("model_fields.cpp", "Show sensor IDs"),)),
        context("model_telemetry.cpp", "Copy one", "STR_COPY", "Copy sensor", "v12::sensorCopy(sensorIndex, target);"),
        context("model_telemetry.cpp", "Delete one", "STR_DELETE", "Delete sensor", "v12::sensorDelete(sensorIndex);"),
    ],
    "Curves": [
        Action("Edit", (stock("model_curves.cpp", "STR_EDIT"),),
               (code("screen = Screen::CurveDetails;"),)),
        context("model_curves.cpp", "Preset", "STR_CURVE_PRESET", "Apply preset", "screen = Screen::CurvePresetPicker;"),
        context("model_curves.cpp", "Mirror", "STR_MIRROR", "Mirror vertically", "curveMirror(curveIndex);"),
        context("model_curves.cpp", "Clear", "STR_CLEAR", "Clear curve", "curveClear(curveIndex);"),
        Action("Generate from formula", (), (text("native_ui_draw.cpp", "Apply to curve"),),
               (code("sampleFormula(value,", "native_ui_curve.cpp"),
                code("std::copy_n(formulaPoints.begin(), count, curveAddress(curveIndex));",
                     "native_ui_curve.cpp")), shortcut=True),
    ],
    "Logical switches": [
        Action("Create or edit", (stock("model_logical_switches.cpp", "STR_EDIT"),
                                  stock("model_logical_switches.cpp", "STR_NEW")),
               (code("screen = Screen::LogicalDetails;"),)),
        context("model_logical_switches.cpp", "Copy", "STR_COPY", "Copy switch", "logicalClipboard.assign("),
        context("model_logical_switches.cpp", "Paste", "STR_PASTE", "Paste switch", "logicalClipboard.data()"),
        context("model_logical_switches.cpp", "Clear", "STR_CLEAR", "Clear switch", "screen = Screen::LogicalClearConfirm;"),
    ],
    "Special functions": [
        Action("Create or edit", (stock("special_functions.cpp", "STR_EDIT"),
                                  stock("special_functions.cpp", "STR_NEW")),
               (code("screen = Screen::SpecialDetails;"),)),
        context("special_functions.cpp", "Copy", "STR_COPY", "Copy function", "v12::specialSnapshot("),
        context("special_functions.cpp", "Paste", "STR_PASTE", "Paste function", "v12::specialPaste("),
        context("special_functions.cpp", "Clear", "STR_CLEAR", "Clear function", "v12::specialClear("),
        context("special_functions.cpp", "Insert", "STR_INSERT", "Insert function", "v12::specialInsert("),
        context("special_functions.cpp", "Delete", "STR_DELETE", "Delete and shift", "v12::specialDelete("),
        Action("Enable or disable", (stock("special_functions.cpp", "STR_ENABLE"),
                                     stock("special_functions.cpp", "STR_DISABLE")),
               (text("model_special.cpp", "Enabled"),),
               (code("case SpecialKey::Active: CFN_ACTIVE(cfn) = value", "model_special.cpp"),)),
    ],
    "Timers": [
        Action(label,
               (Probe(UI + "model/timer_setup.cpp", rf"\b{identifier}\b"),),
               (Probe(NATIVE + "native_ui_draw.cpp",
                      rf'if \(screen == Screen::TimerDetail\) \{{(?:(?!^  \}})[\s\S])*?"{label}"'),))
        for label, identifier in [
            ("Name", "STR_NAME"), ("Mode", "STR_TIMER_MODES"),
            ("Switch", "STR_SWITCH"), ("Start", "STR_START"),
            ("Direction", "STR_TIMER_DIR"), ("Minute beep", "STR_MINUTEBEEP"),
            ("Countdown", "STR_VBEEPCOUNTDOWN"),
            ("Countdown from", "STR_COUNTDOWNVALUES"), ("Persistent", "STR_VPERSISTENT"),
        ]
    ],
    "Stock feature parity": [
        Action("Check flight-mode trims",
               (button("model_flightmodes.cpp", "STR_CHECKTRIMS"),),
               (text("native_ui_draw.cpp", "Check FM trims"),),
               (code("trimsCheckTimer = trimsCheckTimer ? 0 : 200;"),)),
        Action("Flight-mode trim and fade overview",
               (Probe(UI + "model/model_flightmodes.cpp", r"fmTrimMode\[i\] ="),
                Probe(UI + "model/model_flightmodes.cpp", r"fmFadeIn =")),
               (code("trimColumn(trim)", "native_ui_draw.cpp"),
                code("seconds(flight.fadeIn)", "native_ui_draw.cpp")),
               (code("getTrimValue(index, trim)", "native_ui_draw.cpp"),)),
        Action("Global variable flight-mode matrix",
               (Probe(UI + "model/model_gvars.cpp", r"labelTexts\[flightMode\] ="),),
               (code("gvarValueText(index, phase, false)", "native_ui_draw.cpp"),),
               (code("gvarReferenceTarget(index, phase)", "native_ui_data.cpp"),)),
        Action("Firmware module versions and build options",
               (Probe(UI + "radio/radio_version.cpp", r"new VersionDialog\("),
                Probe(UI + "radio/radio_version.cpp", r"version \+= \"OPTS:")),
               (text("native_ui_draw.cpp", "Modules / RX version"),
                text("native_ui_draw.cpp", "Build options")),
               (code("info.queryCompleted", "native_ui_draw.cpp"),
                code("options[scroll + i]", "native_ui_draw.cpp"))),
        Action("Script and RGB repeat modes",
               (Probe(UI + "model/special_functions.cpp", r"std::string\(\"On\"\) : std::string\(\"1x\"\)"),),
               (code("scriptRepeat ? SpecialKind::Choice", "model_special.cpp"),),
               (code('return value ? "Once" : "While on";', "model_special.cpp"),)),
        Action("Function switch targets",
               (Probe(UI + "model/special_functions.cpp", r"choice->setAvailableHandler\(switchIsCustomSwitch\)"),),
               (code("SpecialKey::FunctionSwitch, SpecialKind::Choice", "model_special.cpp"),),
               (code("switchGetSwitchFromCustomIdx(value) >= switchGetMaxSwitches()", "model_special.cpp"),)),
        Action("Capture all outputs in custom failsafe",
               (Probe(UI + "module/custom_failsafe.cpp", r"\bSTR_CHANNELS2FAILSAFE\b"),),
               (text("native_ui_draw.cpp", "Capture all outputs"),),
               (code("setCustomFailsafe(rfModule);"), code("captureFailsafeOutputs();"))),
        Action("Internal module flash target for S.Port files",
               (Probe(UI + "radio/radio_sdmanager.cpp", r"FrSkyFirmwareUpdate\(fullpath, INTERNAL_MODULE\)"),),
               (text("native_ui_tools.cpp", "Flash internal module"),),
               (code("command == SdAction::FlashFrskyInternal ? INTERNAL_MODULE", "native_ui_tools.cpp"),)),
        Action("Internal RF type",
               (Probe(UI + "radio/hw_intmodule.cpp", r"setModuleType\(type\)"),),
               (text("radio_fields.cpp", "Internal RF type"),),
               (code("g_eeGeneral.internalModule = value;", "radio_fields.cpp"),)),
        Action("Radio and per-model antenna",
               (Probe(UI + "radio/hw_intmodule.cpp", r"setAntennaModeWithConfirm\("),
                Probe(UI + "module/ext_antenna_settings.cpp", r"setAntennaModeWithConfirm\(")),
               (text("radio_fields.cpp", "Internal RF antenna"), text("model_rf.cpp", "Antenna")),
               (code("setAntennaModeWithConfirm(value, EE_GENERAL,", "radio_fields.cpp"),
                code("setAntennaModeWithConfirm(value, EE_MODEL,", "model_rf.cpp"))),
        Action("R9M ACCST power and telemetry",
               (Probe(UI + "module/module_setup.cpp", r"\bSTR_RF_POWER\b"),
                Probe(UI + "module/module_setup.cpp", r"\bSTR_MODULE_TELEMETRY\b")),
               (code("RfKey::R9mPower, RfKind::Choice", "model_rf.cpp"),
                code("RfKey::ModuleTelemetry, RfKind::ReadOnly", "model_rf.cpp")),
               (code("data.pxx.power = value", "model_rf.cpp"),
                code("modulePortHasRx(module)", "model_rf.cpp"))),
        Action("Custom failsafe channel range and fine steps",
               (Probe(UI + "module/custom_failsafe.cpp", r"maxModuleChannels\(moduleIdx\)"),),
               (Probe(NATIVE + "native_ui.cpp", r"case Screen::RfFailsafe: return (?:1 \+ )?v12::failsafeChannelCount\(rfModule\);"),),
               (code("calc1000toRESX(tenths)", "model_rf.cpp"),
                code("maxModuleChannels(module)", "model_rf.cpp"))),
        Action("Output and monitor units",
               (Probe(UI + "model/output_edit.cpp", r"\bg_eeGeneral.ppmunit == PPM_US\b"),),
               (code("channelValueText(index, channelOutputs[index])", "native_ui_draw.cpp"),
                code("channelValueText(i,", "native_ui_designs.cpp")),
               (code("g_eeGeneral.ppmunit == PPM_PERCENT_PREC1", "settings_fields.cpp"),
                code("value * 128 / 25", "settings_fields.cpp"))),
        Action("Mixer script name and parameters",
               (Probe(UI + "model/model_mixer_scripts.cpp", r"\bSTR_NAME\b"),),
               (code("count = editorRows(mixerScriptSlot)", "native_ui_mixer_scripts.cpp"),),
               (code("screen = Screen::MixerScriptName;", "native_ui_mixer_scripts.cpp"),
                code("script.inputs[mixerScriptInput].value = mixerScriptDraft - input.def",
                     "native_ui_mixer_scripts.cpp"))),
        Action("Template overwrite confirmation",
               (Probe(UI + "model/model_select.cpp", r"\bSTR_ASK_OVERWRITE\b"),),
               (code("v12::confirm(STR_FILE_EXISTS, STR_ASK_OVERWRITE", "native_ui_data.cpp"),),
               (code("isFileAvailable(destination.c_str(), true)", "native_ui_data.cpp"),)),
        Action("Topbar zone width",
               (Probe(UI + "mainview/screen_user_interface.cpp", r"\bg_model.topbarWidgetWidth\["),),
               (text("native_ui_dashboard.cpp", "Width"),),
               (code("g_model.topbarWidgetWidth[zone] = width", "native_ui_dashboard.cpp"),
                code("const auto widths = topbarWidths();", "native_ui_dashboard.cpp"))),
        Action("Radio Info widget indicators",
               tuple(Probe(UI + "widgets/radio_info.cpp", re.escape(reading))
                     for reading in ("getSelectedUsbMode()", "GET_TXBATT_BARS(",
                                     "TELEMETRY_RSSI()", "usbChargerLed()",
                                     "isFunctionActive(FUNCTION_LOGS)", "requiredSpeakerVolume",
                                     "isExternalAntennaEnabled()")),
               (code("drawRadioInfo(ui,", "native_ui_dashboard.cpp"),),
               tuple(code(reading, "native_ui_dashboard.cpp")
                     for reading in ("getSelectedUsbMode()", "GET_TXBATT_BARS(",
                                     "TELEMETRY_RSSI()", "usbChargerLed()",
                                     "isFunctionActive(FUNCTION_LOGS)", "requiredSpeakerVolume",
                                     "isExternalAntennaEnabled()"))),
        Action("SD theme library and color editor",
               tuple(Probe(UI + "radio/radio_theme.cpp", re.escape(operation))
                     for operation in ("setDefaultTheme(", "createNewTheme(",
                                       "deleteThemeByIndex(", "theme->serialize()")),
               (text("native_ui_designs.cpp", "SD themes"),
                text("native_ui_color.cpp", "RGB"), text("native_ui_color.cpp", "HSV")),
               tuple(code(operation, "native_ui_sd_themes.cpp")
                     for operation in ("setDefaultTheme(", "createNewTheme(",
                                       "deleteThemeByIndex(", "draft.serialize()", "openColorPicker("))),
        Action("Create an unassigned label",
               (stock("model_select.cpp", "STR_NEW_LABEL"),),
               (text("native_ui_draw.cpp", "Create label"),),
               (code("screen = Screen::LibraryLabelEntry;"),
                code("if (screen == Screen::LibraryLabelEntry)", "native_ui_data.cpp"))),
    ],
    "Diagnostics and statistics": [
        diagnostic("Calibrated, raw and filtered analog values",
                   [("radio/radio_diaganas.cpp", rf"PageGroupItem\({page}\)")
                    for page in ("STR_ANADIAGS_CALIB", "STR_ANADIAGS_UNFILTRAW",
                                 "STR_ANADIAGS_FILTRAWDEV")],
                   "ANALOG", "calibratedAnalogs[i]", "getAnalogValue(i)", "anaIn_diag(i)"),
        diagnostic("ADC range and deviation",
                   [("radio/radio_diaganas.cpp", r"PageGroupItem\(STR_ANADIAGS_MINMAX\)")],
                   "ADC RANGE", "sample.high - sample.low", "std::abs(*it - mean)"),
        diagnostic("Key, switch and trim state",
                   [("radio/radio_hardware.cpp", r"\bSTR_KEYS_BTN\b")],
                   "KEYS & TRIMS", "keysGetState(key)", "keysGetTrimState(", "switchTrack("),
        diagnostic("Function switches and RGB LEDs",
                   [("radio/radio_hardware.cpp", r"\bSTR_FS_BTN\b")],
                   "FUNCTION SWITCHES", "getFSPhysicalState(i)", "g_model.cfsState(i)",
                   "getFSLedRGBColor(row)"),
        diagnostic("Performance and memory",
                   [("setup_menus/quick_menu_data.cpp", r"\bQM_TOOLS_DEBUG\b")],
                   "PERFORMANCE", "maxMixerDuration", "availableMemory()",
                   "luaGetMemUsed(", "task_get_stack_usage("),
        diagnostic("Reset performance peaks",
                   [("mainview/view_statistics.cpp",
                     r"STR_MENUTORESET[^}]+maxMixerDuration = 0;")],
                   "ENTER  RESET PEAKS", "maxMixerDuration = 0;", "maxLuaDuration = maxLuaInterval = 0;"),
        Action("Statistics and throttle history",
               (Probe(UI + "setup_menus/quick_menu_data.cpp", r"\bQM_TOOLS_STATS\b"),),
               (Probe(NATIVE + "native_ui_diagnostics.cpp", r'"THROTTLE HISTORY"',
                      (text("native_ui_tools.cpp", "STATISTICS"),)),),
               tuple(Probe(NATIVE + "native_ui_diagnostics.cpp", re.escape(reading),
                           (code(reading, "native_ui_tools.cpp"),))
                     for reading in ("s_traceBuf[", "g_eeGeneral.globalTimer", "timersStates[i].val"))),
        Action("Reset transmitter statistics",
               (Probe(UI + "mainview/view_statistics.cpp",
                      r"STR_MENUTORESET[^}]+s_traceWr = 0;"),),
               (text("native_ui.cpp", "RESET STATISTICS"),),
               (code("RESET_THR_TRACE();"),)),
    ],
}


def check_new_stock_actions():
    files = ("model_inputs.cpp", "model_mixes.cpp", "model_outputs.cpp", "model_gvars.cpp",
             "model_curves.cpp", "model_logical_switches.cpp", "special_functions.cpp")
    registered = re.compile(r"\baddLine\(\s*(STR_[A-Z0-9_]+)\s*,")
    declared = [probe for area in AREAS.values() for action in area
                for entry in action.standard for probe in entry.definitions()]
    errors = []
    for file in files:
        path = UI + "model/" + file
        for identifier in sorted(set(registered.findall(source(path, None)))):
            if stock(file, identifier) not in declared:
                errors.append(f"{path}: unmapped stock menu control {identifier}")
    return errors


def audit(revision):
    areas = []
    errors = check_new_stock_actions()
    for area, actions in AREAS.items():
        rows = []
        for action in actions:
            standard_counts = [probe.matches(None) for probe in action.standard]
            native_counts = [probe.matches(revision) for probe in action.native]
            handlers = all(probe.matches(revision) for probe in action.handlers)
            for probe, count in zip(action.standard, standard_counts):
                if not count:
                    errors.append(f"{area} / {action.label}: standard control changed in {probe.file}")
            rows.append({
                "function": action.label,
                "standard_controls": sum(standard_counts),
                "native_controls": sum(native_counts),
                "native_handler": handlers,
                "shortcut": action.shortcut,
            })
        areas.append({"area": area, "checks": rows})
    return areas, errors


def summarize(areas):
    totals = [0] * 5
    lines = []
    for area in areas:
        rows = area["checks"]
        missing = [row["function"] for row in rows
                   if row["standard_controls"] and (not row["native_controls"] or not row["native_handler"])]
        counts = [
            sum(bool(row["standard_controls"]) for row in rows),
            sum(bool(row["native_controls"]) and row["native_handler"] and not row["shortcut"]
                for row in rows),
            sum(row["standard_controls"] for row in rows),
            sum(row["native_controls"] for row in rows),
            len(missing),
        ]
        lines.append((area["area"], counts, missing))
        totals = [total + count for total, count in zip(totals, counts)]
    return lines, totals


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--native-ref", help="audit native sources at an older Git revision")
    parser.add_argument("--json", action="store_true", help="include each control and handler check in JSON")
    parser.add_argument("--report-only", action="store_true", help="report missing native functions without failing")
    args = parser.parse_args()
    if args.native_ref:
        subprocess.run(["git", "rev-parse", "--verify", f"{args.native_ref}^{{commit}}"],
                       cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    areas, errors = audit(args.native_ref)
    lines, totals = summarize(areas)
    if args.json:
        print(json.dumps({"areas": areas, "totals": dict(zip(
            ("standard_functions", "native_functions", "standard_controls", "native_controls", "missing"),
            totals)), "errors": errors}, indent=2))
    else:
        print("| Area | Stock functions | V12 functions | Stock controls | V12 controls | Missing in V12 |")
        print("|---|---:|---:|---:|---:|---|")
        for area, counts, missing in lines:
            print(f"| {area} | {' | '.join(map(str, counts[:4]))} | {', '.join(missing) or '—'} |")
        print(f"| **Total** | {' | '.join(map(str, totals))} |")
        for error in errors:
            print(error, file=sys.stderr)
    return int(bool(errors or (totals[-1] and not args.report_only)))


if __name__ == "__main__":
    sys.exit(main())
