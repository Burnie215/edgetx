#!/usr/bin/env python3
# V12 Fusion project. Distributed under the GNU GPL version 2. See LICENSE.
"""Capture comparable V12 screens through the simulator and build a visual report."""

from argparse import ArgumentParser
from pathlib import Path
import re
import shutil
import struct
from tempfile import TemporaryDirectory
import time

from PIL import Image, ImageChops, ImageDraw, ImageFont

from v12_ui_sim_test import (
    THEMES, Simulator, current_model, select_theme, set_system_fixture, set_widget_fixture,
)


SCREENS = {
    "custom-screens": "Modellbildschirme",
    "screen-setup": "Bildschirmdefinition",
    "layout-picker": "Layout-Auswahl",
    "widget-zone": "Widget-Zone",
    "flight-modes": "Flugphasen",
    "curves": "Kurvenübersicht",
    "logical-switches": "Logische Schalter",
    "output-settings": "Kanalausgänge",
    "timers": "Modelltimer",
    "switch-warnings": "Schalterwarnungen",
    "pot-warnings": "Potiwarnungen",
    "telemetry-sensors": "Telemetriesensoren",
    "radio-controls": "Senderbedienelemente",
    "sd-browser": "SD-Dateibrowser",
}
EDITORS = {
    "input-response": "Input-Editor",
    "mix-response": "Mixer-Editor",
    "flight-mode-detail": "Flugphase einstellen",
    "flight-trim": "Trim-Verknüpfung",
    "gvar-ranges": "Globale Variablen",
    "gvar-phase-link": "GV-Verknüpfung",
    "curve-preset": "Kurven-Preset",
    "logical-gate": "Logischen Schalter einstellen",
    "sensor-detail": "Sensor einstellen",
    "timer-detail": "Timer einstellen",
}
DIAGNOSTICS = {
    "diagnostics-power": "Diagnose · Versorgung",
    "diagnostics-analog": "Diagnose · Analogeingänge",
    "diagnostics-range": "Diagnose · ADC-Messbereich",
    "diagnostics-keys": "Diagnose · Tasten und Trimmungen",
    "diagnostics-switches": "Diagnose · Funktionsschalter",
    "diagnostics-performance": "Diagnose · Performance",
}
DETAILS = {
    "model-menu": "Modellmenü",
    "model-basics": "Modellstammdaten",
    "model-image": "Modellbild",
    "radio-hardware": "Senderhardware",
    "radio-controls": "Senderbedienelemente",
    **DIAGNOSTICS,
    "output-actions": "Ausgangsaktionen",
    "output-confirm": "Aktion bestätigen",
    "sd-preview": "Dateivorschau",
    "version": "Firmware",
}
MAIN = {
    "cockpit": "Cockpit",
    "system": "Systemmenü",
    "models-table": "Modelltabelle",
    "models-grid": "Modellraster",
    "mixer": "Mixer",
    "mix-editor": "Mixer einstellen",
    "keyboard": "EdgeTX-Tastatur",
}


def prepare_settings(settings):
    set_system_fixture(settings)
    set_widget_fixture(settings)
    model = current_model(settings)
    content = model.read_text()

    def replace(name, value):
        nonlocal content
        pattern = rf"^{name}:[^\n]*\n(?:[ \t]+[^\n]*\n)*"
        content = re.sub(pattern, "", content, flags=re.M)
        content += value.rstrip() + "\n"

    replace("switchWarning", """switchWarning:
   SA:
      pos: down
   SB:
      pos: up
   SC:
      pos: up
""")
    replace("logicalSw", """logicalSw:
   0:
      func: FUNC_AND
      def: "SA0,NONE"
      andsw: "NONE"
   1:
      func: FUNC_OR
      def: "SA2,SB2"
      andsw: "NONE"
""")
    replace("telemetrySensors", """telemetrySensors:
   0:
      id1:
         id: 0
      id2:
         formula: FORMULA_CELL
      label: "Cell"
      type: TYPE_CALCULATED
      unit: 1
      prec: 2
      cfg:
         cell:
            source: 0
            index: 0
   1:
      id1:
         id: 528
      id2:
         instance: 0
      label: "Volt"
      type: TYPE_CUSTOM
      unit: 1
      prec: 2
""")
    replace("timers", """timers:
   0:
      start: 300
      mode: ON
      showElapsed: 0
      name: "Flight"
   1:
      start: 480
      mode: THR
      showElapsed: 1
      name: "Motor"
""")
    replace("potsWarnMode", "potsWarnMode: WARN_MANUAL")
    replace("potsWarnEnabled", "potsWarnEnabled: 1")
    replace("potsWarnPosition", "potsWarnPosition:\n   0:\n      val: 24")
    replace("flightModeData", """flightModeData:
   0:
      name: "Cruise"
      swtch: "NONE"
   1:
      name: "Launch"
      swtch: "SA0"
      fadeIn: 5
   2:
      name: "Landing"
      swtch: "SA2"
      fadeIn: 10
""")
    replace("limitData", """limitData:
   0:
      min: 180
      max: -90
      name: "Ail"
""")
    replace("curves", """curves:
   0:
      type: 0
      smooth: 1
      points: 0
      name: "RAT"
   1:
      type: 0
      smooth: 0
      points: 0
      name: "THR"
""")
    samples = (-100, -29, 0, 29, 100, -100, -70, -34, 30, 100)
    replace("points", "points:\n" + "".join(
        f"   {index}:\n      val: {value}\n" for index, value in enumerate(samples)))
    model.write_text(content)
    for filename, data in {"MODEL-NOTES.txt": b"Model notes\n",
                           "TELEMETRY.csv": b"Time,RSSI\n",
                           "EXAMPLE.lua": b"return {}\n",
                           "SAMPLE.yml": b"model: Probe\n"}.items():
        (settings / filename).write_bytes(data)
    Image.new("RGB", (16, 16), "#255b76").save(settings / "AIRFRAME.png")


def prepare_editor_settings(settings):
    model = current_model(settings)
    content = model.read_text()
    content = re.sub(r"^flightModeData:[^\n]*\n(?:[ \t]+[^\n]*\n)*", "", content, flags=re.M)
    content += """flightModeData:
   0:
      name: "Cruise"
      trim:
         0:
            value: 31
            mode: 0
      gvars:
         0:
            val: 38
   1:
      name: "Launch"
      swtch: "SA0"
      fadeIn: 6
      fadeOut: 14
      trim:
         0:
            value: -12
            mode: 1
      gvars:
         0:
            val: 1025
"""
    content = re.sub(r"^gvars:[^\n]*\n(?:[ \t]+[^\n]*\n)*", "", content, flags=re.M)
    content += """gvars:
   0:
      name: "RAT"
      min: 974
      max: 944
      unit: 1
"""
    for key, weight, offset, expo in (("expoData", 85, 8, 42), ("mixData", 90, 15, 30)):
        pattern = rf"(^ *- *\n[\s\S]*?)(?=^ +- *\n|^[^ \n]|\Z)"
        start = re.search(rf"^{key}:[^\n]*\n", content, re.M).end()
        line = re.match(pattern, content[start:], re.M)
        first = line[0]
        first = re.sub(r"^ +weight: .*$", f"   weight: {weight}", first, count=1, flags=re.M)
        first = re.sub(r"^ +offset: .*$", f"   offset: {offset}", first, count=1, flags=re.M)
        first, changed = re.subn(r"^   curve:.*\n(?:^      [^\n]*\n)+",
                                  f"   curve:\n      type: 1\n      value: {expo}\n",
                                  first, count=1, flags=re.M)
        if not changed:
            first += f"   curve:\n      type: 1\n      value: {expo}\n"
        content = content[:start] + first + content[start + len(line[0]):]
    content = content.replace("      mode: ON\n      showElapsed: 0",
                              "      mode: ON\n      countdownBeep: 1\n      countdownStart: 0\n"
                              "      showElapsed: 0", 1)
    model.write_text(content)


def frame_image(frame):
    result = Image.new("RGB", (320, 240))
    result.putdata([(((value >> 11) & 31) * 255 // 31, ((value >> 5) & 63) * 255 // 63,
                     (value & 31) * 255 // 31) for value, in struct.iter_unpack("<H", frame)])
    return result


def capture(binary, seed, output, editors=False, screens=(), theme="native", details=False,
            main_pages=False):
    output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="v12-visual-review-") as directory:
        root = Path(directory)
        settings = root / "settings"
        shutil.copytree(seed, settings)
        prepare_settings(settings)
        select_theme(settings, THEMES.index(theme))
        if editors:
            prepare_editor_settings(settings)
        sim = Simulator(binary.resolve(), root, settings)
        sim.design = THEMES.index(theme)

        def save(name):
            if screens and name not in screens:
                return
            frame_image(sim.screen()).save(output / f"{name}.png")
            print(f"Captured {name}", flush=True)

        def model(row, *keys):
            sim.focus_system_entry(1, row)
            sim.keys("Return", *keys)

        def basics(row):
            sim.open_setup()
            sim.keys(*["Down"] * row, "Return")

        try:
            sim.start()
            time.sleep(11)
            sim.keys("Escape", "Escape", "Escape")
            if main_pages:
                save("cockpit")
                sim.open_system_tab(1)
                save("system")
                sim.keys(*["Up"] * 9, "Return")
                grid_first = theme in ("orbit", "vector", "pulse", "rail")
                save("models-grid" if grid_first else "models-table")
                sim.keys("hold-Next", "Return")
                save("models-table" if grid_first else "models-grid")
                sim.open_setup("mixes")
                save("mixer")
                sim.keys("Return")
                save("mix-editor")
                sim.open_setup()
                sim.keys("Return")
                save("keyboard")
                return
            if details:
                sim.focus_system_entry(1, 1)
                save("model-menu")
                sim.keys("Return")
                save("model-basics")
                sim.keys("Down", "Return")
                save("model-image")
                sim.open_setup("outputs")
                sim.keys("hold-Return")
                save("output-actions")
                sim.keys(*["Down"] * 9, "Return")
                save("output-confirm")
                sim.keys("Escape", "Escape")
                sim.focus_system_entry(2, 4)
                sim.keys("Return")
                save("radio-hardware")
                sim.focus_system_entry(2, -1)
                sim.keys("Return")
                save("version")
                sim.focus_system_entry(2, 7)
                sim.keys("Return")
                save("radio-controls")
                sim.open_system_tab(4)
                sim.keys(*["Up"] * 9, *["Down"] * 5, "Return")
                for name in DIAGNOSTICS:
                    save(name)
                    sim.keys("Right")
                sim.open_system_tab(4)
                sim.keys(*["Up"] * 9, "Down", "Return", *["Down"] * 8, "Return")
                save("sd-preview")
                return
            if editors:
                model(2, "Down", "Return")
                save("flight-mode-detail")
                sim.keys(*["Down"] * 4, "Return")
                save("flight-trim")
                model(3, "Return")
                save("input-response")
                model(4, "Return")
                save("mix-response")
                model(6, "hold-Return", "Down", "Return", "Down", "Down")
                save("curve-preset")
                model(7)
                save("gvar-ranges")
                sim.keys("Return", *["Down"] * 7, "Return")
                save("gvar-phase-link")
                model(8, "Return")
                save("logical-gate")
                model(sim.telemetry_row(), "Down", "Down", "Return")
                save("sensor-detail")
                basics(4)
                sim.keys("Return")
                save("timer-detail")
                return
            sim.open_system_tab(3)
            sim.keys(*["Up"] * 9, "Down", "Return")
            save("custom-screens")
            sim.keys("Down", "Return")
            save("screen-setup")
            sim.keys("Return")
            save("layout-picker")
            sim.keys("Escape", *["Down"] * 7, "Return")
            save("widget-zone")

            model(2)
            save("flight-modes")
            model(5, "Return")
            save("output-settings")
            model(6)
            save("curves")
            model(8)
            save("logical-switches")
            model(sim.telemetry_row())
            save("telemetry-sensors")
            basics(4)
            save("timers")
            basics(8)
            save("switch-warnings")
            basics(9)
            save("pot-warnings")

            sim.focus_system_entry(2, 7)
            sim.keys("Return")
            save("radio-controls")
            sim.open_system_tab(4)
            sim.keys(*["Up"] * 9, "Down", "Return", *["Down"] * 8)
            save("sd-browser")
        except Exception:
            log = root / "simulator.log"
            if log.exists():
                print(log.read_text(errors="replace")[-2600:])
            raise
        finally:
            sim.stop()


def compare(before, after, output, pages, screens=()):
    output.mkdir(parents=True, exist_ok=True)
    captions = ImageFont.truetype("DejaVuSans.ttf", 17)
    heading = ImageFont.truetype("DejaVuSans-Bold.ttf", 24)
    pairs = []
    for slug, title in pages.items():
        if screens and slug not in screens:
            continue
        first = Image.open(before / f"{slug}.png").convert("RGB")
        second = Image.open(after / f"{slug}.png").convert("RGB")
        if ImageChops.difference(first, second).getbbox() is None:
            raise AssertionError(f"{title} did not change")
        pair = Image.new("RGB", (1328, 566), "#171e28")
        draw = ImageDraw.Draw(pair)
        draw.text((16, 10), title, font=heading, fill="#ffffff")
        draw.text((16, 46), "Vorher", font=captions, fill="#bccada")
        draw.text((672, 46), "Nachher", font=captions, fill="#bccada")
        for x, frame in ((16, first), (672, second)):
            pair.paste(frame.resize((640, 480), Image.Resampling.NEAREST), (x, 74))
        pair.save(output / f"{slug}.png")
        pairs.append(pair)
    for page, offset in enumerate(range(0, len(pairs), 4), 1):
        batch = pairs[offset:offset + 4]
        overview = Image.new("RGB", (1328, 566 * len(batch)), "#171e28")
        for row, pair in enumerate(batch):
            overview.paste(pair, (0, row * 566))
        overview.save(output / f"Vorher-Nachher-{page}.png")
    pairs[0].save(output / "V12-Vorher-Nachher.pdf", save_all=True,
                  append_images=pairs[1:], resolution=144.0)


def main():
    parser = ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    collect = commands.add_parser("capture")
    collect.add_argument("--simulator", type=Path, required=True)
    collect.add_argument("--settings", type=Path, required=True)
    collect.add_argument("--output", type=Path, required=True)
    collect.add_argument("--theme", choices=THEMES, default="native")
    render = commands.add_parser("compare")
    render.add_argument("--before", type=Path, required=True)
    render.add_argument("--after", type=Path, required=True)
    render.add_argument("--output", type=Path, required=True)
    for command in (collect, render):
        sections = command.add_mutually_exclusive_group()
        sections.add_argument("--editors", action="store_true")
        sections.add_argument("--details", action="store_true")
        sections.add_argument("--main-pages", action="store_true")
        command.add_argument("--screen", action="append", default=[],
                             choices=tuple(dict.fromkeys((*SCREENS, *EDITORS, *DETAILS, *MAIN))))
    args = parser.parse_args()
    pages = MAIN if args.main_pages else DETAILS if args.details else EDITORS if args.editors else SCREENS
    if set(args.screen) - pages.keys():
        parser.error("--screen must belong to the selected report")
    if args.command == "capture":
        capture(args.simulator, args.settings, args.output, args.editors, args.screen,
                args.theme, args.details, args.main_pages)
    else:
        compare(args.before, args.after, args.output, pages, args.screen)


if __name__ == "__main__":
    main()
