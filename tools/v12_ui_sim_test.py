#!/usr/bin/env python3
"""Exercise and count V12 controls using the simulator's normal key input."""

from argparse import ArgumentParser
from contextlib import contextmanager, ExitStack
import ctypes
from datetime import datetime, timezone
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
from tempfile import TemporaryDirectory
import time


THEMES = ("native", "orbit", "vector", "pulse", "atlas", "stack", "rail", "fusion")


def layout_record(theme, generation=1, library_views=0, version=3):
    checksum = (generation * 16777619) ^ (theme + 0x10371471) ^ (library_views * 0x9E3779B9)
    if version == 3:
        checksum ^= 0x56313233
    fields = [f"V12D{version}", generation, theme]
    if version != 1:
        fields.append(library_views)
    fields.append(checksum & 0xFFFFFFFF)
    return " ".join(map(str, fields)) + "\n"


def select_theme(settings, theme):
    sd_themes = settings / "THEMES"
    sd_themes.mkdir(exist_ok=True)
    for path in sd_themes.glob("v12-design-?.txt"):
        path.unlink()
    (sd_themes / "v12-design-a.txt").write_text(layout_record(theme))


class Simulator:
    def __init__(self, binary, root, settings):
        self.binary = binary
        self.root = root
        self.settings = settings
        self.design = 0
        self.xvfb = None
        self.process = None
        symbols = subprocess.check_output(["nm", "-S", str(binary)], text=True)
        self.lcd_offset = int(re.search(r"^([0-9a-f]+)\s+0*8 B simuLcdBuf$", symbols, re.M)[1], 16)
        self.trims_offset = int(re.search(r"^([0-9a-f]+)\s+[0-9a-f]+ B trimsStates$",
                                          symbols, re.M)[1], 16)
        self.pots_offset = int(re.search(r"^([0-9a-f]+)\s+[0-9a-f]+ B pots$", symbols, re.M)[1], 16)
        self.ui_pointer_offset = int(re.search(r"^([0-9a-f]+)\s+0*8 B _ZN11V12NativeUI7currentE$",
                                               symbols, re.M)[1], 16)
        self.cursor_offsets = None

    def start(self):
        reader, writer = os.pipe()
        try:
            self.xvfb = subprocess.Popen(
                ["Xvfb", "-displayfd", str(writer), "-screen", "0", "1280x800x24", "-nolisten", "tcp"],
                pass_fds=(writer,), stdout=subprocess.DEVNULL,
            )
        finally:
            os.close(writer)
        with os.fdopen(reader) as display:
            address = ":" + display.readline().strip()
        self.x11 = ctypes.CDLL("libX11.so.6")
        self.xtst = ctypes.CDLL("libXtst.so.6")
        self.x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
        self.x11.XOpenDisplay.restype = ctypes.c_void_p
        self.x11.XStringToKeysym.argtypes = [ctypes.c_char_p]
        self.x11.XStringToKeysym.restype = ctypes.c_ulong
        self.x11.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        self.x11.XKeysymToKeycode.restype = ctypes.c_uint
        self.x11.XFlush.argtypes = [ctypes.c_void_p]
        self.x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
        self.xtst.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
        self.display = self.x11.XOpenDisplay(address.encode())
        if not self.display:
            raise RuntimeError(f"Unable to open {address}")
        storage = self.root / "sd"
        storage.mkdir(exist_ok=True)
        with (self.root / "simulator.log").open("w") as log:
            self.process = subprocess.Popen(
                [str(self.binary), "--storage", str(storage), "--settings", str(self.settings)],
                cwd=self.root, env=dict(os.environ, DISPLAY=address, SDL_VIDEODRIVER="x11",
                                        LP_NUM_THREADS="2", SDL_AUDIODRIVER="dummy"),
                stdout=log, stderr=subprocess.STDOUT,
            )

    def stop(self):
        if self.process and self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(timeout=5)
        if getattr(self, "display", None):
            self.x11.XCloseDisplay(self.display)
        if self.xvfb:
            self.xvfb.terminate()
            self.xvfb.wait(timeout=5)

    def keys(self, *keys):
        for name in keys:
            pressed_for = 0.14
            if name.startswith("hold-"):
                name = name.removeprefix("hold-")
                pressed_for = 0.95
            with self.held_key(name, pressed_for):
                pass
            time.sleep(0.20)

    def turn_wheel(self, direction, clicks):
        for _ in range(clicks):
            with self.held_key(direction, 0.03):
                pass
            time.sleep(0.03)

    @contextmanager
    def held_key(self, name, pressed_for=0.25):
        key = self.x11.XKeysymToKeycode(self.display, self.x11.XStringToKeysym(name.encode()))
        if not key:
            raise RuntimeError(f"No key code for {name}")
        self.xtst.XTestFakeKeyEvent(self.display, key, 1, 0)
        self.x11.XFlush(self.display)
        try:
            time.sleep(pressed_for)
            yield
        finally:
            self.xtst.XTestFakeKeyEvent(self.display, key, 0, 0)
            self.x11.XFlush(self.display)

    @contextmanager
    def held_gimbal(self, start, end, settle=0.30):
        self.xtst.XTestFakeMotionEvent.argtypes = [ctypes.c_void_p, ctypes.c_int,
                                                  ctypes.c_int, ctypes.c_int, ctypes.c_ulong]
        self.xtst.XTestFakeButtonEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint,
                                                  ctypes.c_int, ctypes.c_ulong]
        def move(point):
            self.xtst.XTestFakeMotionEvent(self.display, 0, *point, 0)
            self.x11.XFlush(self.display)

        move(start)
        time.sleep(0.15)
        self.xtst.XTestFakeButtonEvent(self.display, 1, 1, 0)
        self.x11.XFlush(self.display)
        try:
            time.sleep(0.15)
            move(end)
            time.sleep(settle)
            yield move
        finally:
            self.xtst.XTestFakeButtonEvent(self.display, 1, 0, 0)
            self.x11.XFlush(self.display)

    def process_base(self):
        pid = self.process.pid
        if self.process.poll() is not None:
            raise RuntimeError(f"The simulator exited with status {self.process.returncode}")
        mapped_binary = os.readlink(f"/proc/{pid}/exe")
        maps = Path(f"/proc/{pid}/maps").read_text().splitlines()
        return next(int(line.split("-")[0], 16) for line in maps
                    if " 00000000 " in line and line.endswith(mapped_binary))

    @contextmanager
    def held_trim(self, axis, positive, pressed_for=0.12):
        # SDL has no trim buttons. Use the same input state as simuSetTrim.
        address = self.process_base() + self.trims_offset + 2 * axis + positive
        with open(f"/proc/{self.process.pid}/mem", "r+b", buffering=0) as memory:
            os.pwrite(memory.fileno(), b"\x01", address)
            try:
                time.sleep(pressed_for)
                yield
            finally:
                os.pwrite(memory.fileno(), b"\x00", address)
        time.sleep(0.16)

    def click_trim(self, axis, positive):
        with self.held_trim(axis, positive):
            pass

    @contextmanager
    def held_pot(self, index, value):
        # Feed the same input as the SDL knobs without depending on ImGui widget coordinates.
        address = self.process_base() + self.pots_offset + 4 * index
        with open(f"/proc/{self.process.pid}/mem", "r+b", buffering=0) as memory:
            previous = os.pread(memory.fileno(), 4, address)
            os.pwrite(memory.fileno(), struct.pack("<i", value), address)
            try:
                time.sleep(0.15)
                yield
            finally:
                os.pwrite(memory.fileno(), previous, address)
        time.sleep(0.15)

    def screen(self):
        base = self.process_base()
        pid = self.process.pid
        with open(f"/proc/{pid}/mem", "rb", buffering=0) as memory:
            addr, = struct.unpack("<Q", os.pread(memory.fileno(), 8, base + self.lcd_offset))
            frame = os.pread(memory.fileno(), 320 * 240 * 2, addr)
        if len(frame) != 320 * 240 * 2:
            raise RuntimeError("The V12 frame is not 320 × 240 RGB565")
        return frame

    def open_setup(self, item="name"):
        routes = {"name": 1, "outputs": 5, "mixes": 4, "inputs": 3, "gvars": 7,
                  "telemetry": self.telemetry_row()}
        self.focus_system_entry(1, routes[item])
        self.keys("Return")
        if item == "name":
            self.focus_list_row(0)

    def telemetry_row(self):
        field = "modelCustomScriptsDisabled"
        model = current_model(self.settings).read_text()
        radio = (self.settings / "RADIO" / "radio.yml").read_text()
        override = re.search(rf"^{field}:\s*(\w+)", model, re.M)
        default = re.search(rf"^{field}:\s*(-?\d+)", radio, re.M)
        custom_scripts = override and override[1] == "ON" or (
            (not override or override[1] == "GLOBAL") and (not default or default[1] == "0"))
        return 10 + int(bool(custom_scripts))

    def active_tab(self, y, centers):
        frame = self.screen()
        # All inactive tabs share a background. The active underline uses the accent.
        pixels = [frame[(y * 320 + x) * 2:(y * 320 + x) * 2 + 2] for x in centers]
        active = [index for index, pixel in enumerate(pixels) if pixels.count(pixel) == 1]
        if len(active) != 1:
            raise AssertionError("The menu needs exactly one highlighted tab")
        return active[0]

    def system_tab(self):
        selectors = {
            1: (50, range(18, 318, 60)),
            2: (49, range(17, 322, 61)),
            3: (51, range(18, 318, 60)),
            4: (34, range(130, 325, 39)),
            5: (44, range(40, 340, 60)),
            6: (30, range(106, 331, 45)),
            7: (25, range(222, 312, 20)),
        }
        if self.design in selectors:
            return self.active_tab(*selectors[self.design])
        return self.active_tab(64, range(32, 273, 60))

    def radio_tab(self):
        if self.design == THEMES.index("fusion"):
            return self.active_tab(25, range(162, 312, 20))
        return self.active_tab(47, range(32, 283, 50))

    def open_system_tab(self, target):
        # From the dashboard the first press can resume a Radio page.
        self.keys("s", "s")
        active = self.system_tab()
        steps = (target - active) % 5
        self.keys(*(["Next"] * steps if steps <= 2 else ["Prior"] * (5 - steps)))
        if self.system_tab() != target:
            raise AssertionError("SYS did not open the requested system tab")

    def focus_system_entry(self, tab, row):
        self.open_system_tab(tab)
        self.focus_list_row(max(0, row))
        if row < 0:
            self.keys(*["Up"] * -row)

    def list_cursor(self):
        if self.cursor_offsets is None:
            candidates = ["llvm-dwarfdump", *(f"llvm-dwarfdump-{v}" for v in range(22, 10, -1))]
            dumper = next((path for name in candidates if (path := shutil.which(name))), None)
            if not dumper:
                raise RuntimeError("List navigation tests require llvm-dwarfdump and simulator debug symbols")
            debug = subprocess.check_output([dumper, "--name=V12NativeUI", "--show-children",
                                             "--recurse-depth=1", str(self.binary)], text=True)
            offsets = {}
            for entry in re.split(r"^0x[\da-f]+:", debug, flags=re.M):
                if not entry.lstrip().startswith("DW_TAG_member"):
                    continue
                name = re.search(r'DW_AT_name\s+\("(selection|scroll)"\)', entry)
                offset = re.search(r"DW_AT_data_member_location\s+\((0x[\da-f]+)\)", entry)
                if name and offset:
                    offsets[name[1]] = int(offset[1], 16)
            self.cursor_offsets = offsets["selection"], offsets["scroll"]
        address = self.process_base() + self.ui_pointer_offset
        with open(f"/proc/{self.process.pid}/mem", "rb", buffering=0) as memory:
            current, = struct.unpack("<Q", os.pread(memory.fileno(), 8, address))
            return tuple(struct.unpack("<i", os.pread(memory.fileno(), 4, current + offset))[0]
                         for offset in self.cursor_offsets)

    def focus_list_row(self, row):
        seen = set()
        selected, _ = self.list_cursor()
        while selected != row and selected not in seen:
            seen.add(selected)
            self.keys("Up" if selected > row else "Down")
            selected, _ = self.list_cursor()
        if selected != row:
            raise AssertionError(f"List cursor did not reach row {row}: {sorted(seen)}")

    def count_rows(self, expected, menu):
        first, _ = self.list_cursor()
        for count in range(1, expected + 3):
            self.keys("Down")
            if self.list_cursor()[0] == first:
                if count != expected:
                    raise AssertionError(f"{menu}: expected {expected} reachable rows, got {count}")
                self.keys("Up")
                print(f"{menu}: {count} reachable rows", flush=True)
                return
        raise AssertionError(f"{menu}: did not cycle after {expected} rows")


def yaml_entries(model, key):
    text = model.read_text()
    part = re.search(rf"^{key}:\s*\n(.*?)(?=^[^ \n]|\Z)", text, re.S | re.M)
    return re.split(r"^ +- *\n", part[1], flags=re.M)[1:] if part else []


def sensor_count(model):
    part = re.search(r"^telemetrySensors:\s*\n(.*?)(?=^[^ \n]|\Z)",
                     model.read_text(), re.S | re.M)
    return len(re.findall(r"^ {3}\d+:\s*$", part[1], re.M)) if part else 0


def current_model(settings):
    radio = (settings / "RADIO" / "radio.yml").read_text()
    match = re.search(r'^currModelFilename:\s*"?([^"\s]+)', radio, re.M)
    return settings / "MODELS" / match[1]


def wait_for_model_write(model, matches):
    deadline = time.monotonic() + 3
    while True:
        content = model.read_text()
        if matches(content) or time.monotonic() >= deadline:
            return content
        time.sleep(0.1)


def verify_fusion_mixer_insertion(initial, before, after):
    def color(frame, x, y):
        offset = (y * 320 + x) * 2
        return frame[offset:offset + 2]

    accent = color(initial, 8, 52)
    # The second row occupies y=71..89. Keep its focus and both insertion gaps distinct.
    for frame, marker_y in ((before, 69), (after, 90)):
        if color(frame, 8, 73) != accent:
            raise AssertionError("Fusion lost the leading highlight while placing a mixer line")
        if color(frame, 100, marker_y) != accent or color(frame, 100, marker_y + 1) != accent:
            raise AssertionError("Fusion mixer insertion marker did not stay in the row gap")
        if color(frame, 100, 71) == accent or color(frame, 100, 89) == accent:
            raise AssertionError("Fusion drew the insertion marker on the selected row")


def set_mixer_preview_fixture(settings):
    model = current_model(settings)
    mixes = yaml_entries(model, "mixData")
    line = mixes[1]
    adjusted = re.sub(r"^   (?:curve|offset|swtch):[^\n]*\n(?: {6}[^\n]*\n)*", "", line, flags=re.M)
    adjusted += '   offset: 24\n   swtch: "SA0"\n   curve:\n      type: 1\n      value: 63\n'
    text = re.sub(r"^checksum:[^\n]*\n", "", model.read_text(), count=1, flags=re.M)
    text = text.replace(line, adjusted, 1)
    for row, source, weight, offset in ((2, "MAX", 100, 0), (3, "MIN", 50, 20)):
        original = mixes[row]
        fixed = re.sub(r"^   (?:srcRaw|weight|offset|swtch|curve):[^\n]*\n(?: {6}[^\n]*\n)*",
                       "", original, flags=re.M)
        fixed += f'   srcRaw: "{source}"\n   weight: {weight}\n   offset: {offset}\n   swtch: "NONE"\n'
        text = text.replace(original, fixed, 1)
    model.write_text(text)


def verify_fusion_mixer_preview(sim, capture=lambda name: None):
    def region(frame, x, y, width, height):
        return b"".join(frame[2 * (row * 320 + x):2 * (row * 320 + x + width)]
                        for row in range(y, y + height))

    sim.open_setup("mixes")
    first = sim.screen()
    capture("Mixes-Linear")

    def rgb(x, y):
        value = struct.unpack_from("<H", first, 2 * (y * 320 + x))[0]
        return value >> 11, (value >> 5) & 63, value & 31

    background = rgb(202, 60)
    accent_direction = tuple(a - b for a, b in zip(rgb(8, 54), background))
    for x in range(203, 300):
        # Skip grid intersections and the live marker when measuring the trace center.
        if any(abs(x - grid) <= 5 for grid in (224, 251, 277)):
            continue
        expected = 172 - (x - 198) * 120 / 106
        weights = []
        for y in range(int(expected) - 2, int(expected) + 4):
            weight = max(0, sum(d * (p - b) for d, p, b in zip(accent_direction, rgb(x, y), background)))
            weights.append((y, weight))
        total = sum(weight for _, weight in weights)
        if not total or abs(sum(y * weight for y, weight in weights) / total - expected) > 0.25:
            raise AssertionError(f"The linear mixer trace drifts from its diagonal at x={x}")

    sim.keys("Down")
    second = sim.screen()
    for name, bounds in (("curve", (198, 52, 107, 121)), ("OFS value", (199, 201, 38, 15)),
                         ("SW value", (265, 201, 42, 15))):
        if region(first, *bounds) == region(second, *bounds):
            raise AssertionError(f"Selecting the second mix did not update its {name}")
    capture("Mixes-Expo")
    sim.keys("Up")
    if region(sim.screen(), 168, 32, 144, 188) != region(first, 168, 32, 144, 188):
        raise AssertionError("Returning to the first mix did not restore its preview")
    with sim.held_gimbal((532, 170), (573, 151)):
        if region(sim.screen(), 198, 52, 107, 121) == region(first, 198, 52, 107, 121):
            raise AssertionError("The mix preview did not update its live marker")

    accent = region(first, 8, 54, 1, 1)

    def flat_curve(frame, y, name):
        width = 64
        if region(frame, 218, y, width, 1) != accent * width:
            raise AssertionError(f"{name} did not draw a flat trace at its calculated output")

    sim.keys("Down", "Down")
    maximum = sim.screen()
    capture("Mixes-MAX")
    flat_curve(maximum, 52, "MAX at +100%")
    with sim.held_gimbal((532, 170), (573, 151)):
        if region(sim.screen(), 198, 52, 107, 121) != region(maximum, 198, 52, 107, 121):
            raise AssertionError("Moving a stick changed the constant MAX preview")
    sim.keys("Return")
    flat_curve(sim.screen(), 61, "MAX in the editor")
    capture("Mixer-Editor-MAX")
    sim.keys("Down", "Down", "Down", "Return", *["Up"] * 10)
    flat_curve(sim.screen(), 66, "MAX with a 90% draft weight")
    sim.keys("Escape")
    flat_curve(sim.screen(), 61, "MAX after canceling the weight draft")
    sim.keys("Escape", "Down")
    minimum = sim.screen()
    capture("Mixes-MIN")
    flat_curve(minimum, 129, "MIN with 50% weight and +20% offset")
    sim.keys("Up", "Up", "Up")

    mix_count = len(yaml_entries(current_model(sim.settings), "mixData"))
    sim.keys(*["Down"] * mix_count)
    add_row = sim.screen()
    if len(set(struct.iter_unpack("<H", region(add_row, 168, 32, 144, 188)))) != 1:
        raise AssertionError("Add mix shows a stale curve or values")
    sim.keys(*["Up"] * mix_count)
    sim.keys("hold-Return", *["Down"] * 8, "Return")
    monitor = sim.screen()
    if region(monitor, 14, 34, 220, 14) == region(first, 14, 34, 220, 14):
        raise AssertionError("The optional live mix and output columns did not open")
    sim.keys("hold-Return", *["Down"] * 8, "Return")
    if region(sim.screen(), 168, 32, 144, 188) != region(first, 168, 32, 144, 188):
        raise AssertionError("Turning off live monitors did not restore the split layout")
    print("Fusion Mixes: variable and fixed sources, live marker, draft weight, OFS, SW, Add and monitor passed",
          flush=True)


def set_mixer_group_fixture(settings):
    model = current_model(settings)
    original = yaml_entries(model, "mixData")[1]
    line = re.sub(r"^   (?:destCh|srcRaw|weight|offset|swtch|curve):[^\n]*\n(?: {6}[^\n]*\n)*",
                  "", original, flags=re.M)
    line += '   destCh: 0\n   srcRaw: "MAX"\n   weight: 50\n   offset: 0\n   swtch: "SA0"\n'
    text = re.sub(r"^checksum:[^\n]*\n", "", model.read_text(), count=1, flags=re.M)
    model.write_text(text.replace(original, line, 1))


def set_channel_readouts_fixture(settings):
    model = current_model(settings)
    text = re.sub(r"^(?:checksum|extendedLimits|limitData|mixData):[^\n]*\n(?: +[^\n]*\n)*",
                  "", model.read_text(), flags=re.M)
    mixes = [
        ("MIN", 100), ("MAX", 0), ("MAX", 100),
        ("MAX", 100), ("MIN", 100), ("MAX", 100),
    ]
    lines = "".join(f' -\n   destCh: {index}\n   srcRaw: "{source}"\n   weight: {weight}\n'
                    for index, (source, weight) in enumerate(mixes))
    model.write_text(text.rstrip() + "\nextendedLimits: 1\nmixData:\n" + lines +
                     "limitData:\n   3:\n      ppmCenter: 37\n      revert: 1\n"
                     "   4:\n      min: -172\n   5:\n      max: 172\n")
    radio = settings / "RADIO" / "radio.yml"
    text = re.sub(r"^ppmunit:[^\n]*\n", "", radio.read_text(), flags=re.M)
    radio.write_text(text.rstrip() + "\nppmunit: 0\n")


def verify_channel_readouts(sim, capture=lambda name: None):
    def region(frame, x, y, width, height):
        return b"".join(frame[2 * (row * 320 + x):2 * (row * 320 + x + width)]
                        for row in range(y, y + height))

    def visible_values(frame, x, y, width):
        values = [region(frame, x, y + 19 * row, width, 15) for row in range(6)]
        if len(set(values)) != 6 or any(len(set(struct.iter_unpack("<H", value))) < 3
                                       for value in values):
            raise AssertionError("The live column did not show six distinct channel values")

    sim.open_setup("outputs")
    symbols = subprocess.check_output(["nm", "-S", str(sim.binary)], text=True)
    outputs = int(re.search(r"^([0-9a-f]+)\s+[0-9a-f]+ B channelOutputs$", symbols, re.M)[1], 16)
    with open(f"/proc/{sim.process.pid}/mem", "rb", buffering=0) as memory:
        values = struct.unpack("<6h", os.pread(memory.fileno(), 12, sim.process_base() + outputs))
    centres = (1500, 1500, 1500, 1537, 1500, 1500)
    pulses = tuple(centre + int(value / 2) for centre, value in zip(centres, values))
    assert pulses == (988, 1500, 2012, 1025, 900, 2100), (values, pulses)
    visible_values(sim.screen(), 260, 49, 45)
    capture("Outputs-Microseconds")

    sim.focus_system_entry(3, 0)
    sim.keys("Return", "Right")
    visible_values(sim.screen(), 259, 49, 43)
    capture("Channels-Microseconds")

    sim.open_setup("mixes")
    sim.focus_list_row(2)
    standard = sim.screen()
    sim.focus_list_row(5)
    extended = sim.screen()
    if region(standard, 198, 52, 107, 121) != region(extended, 198, 52, 107, 121):
        raise AssertionError("Changing output limits modified two identical MAX response curves")
    readout = region(extended, 215, 221, 92, 15)
    if len(set(struct.iter_unpack("<H", readout))) < 3 or readout == region(standard, 215, 221, 92, 15):
        raise AssertionError("The mixer footer did not report the different post-limit output values")
    capture("Mixer-Extended-Microseconds")
    print("Channel readouts: 988/1500/2012 µs, reverse with centre offset, 900/2100 µs limits and mixer footer passed",
          flush=True)


def verify_fusion_mixer_group(sim, capture=lambda name: None):
    symbols = subprocess.check_output(["nm", "-S", str(sim.binary)], text=True)
    base = sim.process_base()
    addresses = {name: base + int(re.search(rf"^([0-9a-f]+)\s+[0-9a-f]+ B {name}$",
                 symbols, re.M)[1], 16) for name in ("ex_chans", "channelOutputs")}

    def channel_value(name):
        with open(f"/proc/{sim.process.pid}/mem", "rb", buffering=0) as memory:
            return struct.unpack("<h", os.pread(memory.fileno(), 2, addresses[name]))[0]

    def pixel(frame, x, y):
        start = 2 * (y * 320 + x)
        return frame[start:start + 2]

    def weight_ink(frame, row):
        top = 50 + row * 21
        return sum(pixel(frame, x, y) != pixel(frame, 159, y)
                   for x in range(120, 158) for y in range(top + 2, top + 16))

    def row_labels(frame, row):
        top = 50 + row * 21
        return b"".join(frame[2 * (y * 320 + 15):2 * (y * 320 + 119)]
                        for y in range(top + 2, top + 16))

    def plot(frame):
        return b"".join(frame[2 * (y * 320 + 168):2 * (y * 320 + 312)] for y in range(32, 193))

    sim.open_setup("mixes")
    raw = channel_value("ex_chans")
    if not 480 <= raw <= 540:
        raise AssertionError(f"The active MAX line did not add its half-range contribution: {raw}")
    history_y = 52 + (1024 - raw) * 120 // 2048
    for _ in range(60):
        first = sim.screen()
        accent = pixel(first, 8, 54)
        if pixel(first, 198, history_y) == accent:
            break
        time.sleep(0.1)
    else:
        raise AssertionError("The group graph did not fill its history window")

    def live_point(frame, raw, scale):
        y = 52 + (scale - raw) * 120 // (2 * scale)
        if pixel(frame, 304, y) != accent:
            raise AssertionError(f"Group graph has no point for the live mix value {raw} at y={y}")

    live_point(first, raw, 1024)
    capture("Mixer-Group-First-Line")
    sim.keys("Down")
    second = sim.screen()
    capture("Mixer-Group-Second-Line")
    if plot(second) != plot(first) or first == second:
        raise AssertionError("Selecting a sibling mix changed the shared graph or did not change row focus")

    with sim.held_gimbal((257, 124), (257, 155)):
        switched = channel_value("ex_chans")
        if abs(raw - switched - 512) > 3:
            raise AssertionError("The group graph fixture did not deactivate the MAX line")
        frame = sim.screen()
        live_point(frame, switched, 1024)
        if weight_ink(second, 1) <= weight_ink(frame, 1):
            raise AssertionError("The active weight did not return from bold to normal with focus held")
        if row_labels(second, 1) != row_labels(frame, 1):
            raise AssertionError("The channel or source lettering changed when only the weight should")
        if weight_ink(second, 0) != weight_ink(frame, 0):
            raise AssertionError("Switching the MAX row altered its always-active sibling's weight")
        if pixel(frame, 225, history_y) != accent:
            raise AssertionError("The group graph did not retain the pre-switch history")
        capture("Mixer-Group-Switch-Live")

    with sim.held_gimbal((257, 155), (257, 124)):
        pass
    with sim.held_gimbal((532, 170), (573, 170)):
        combined = channel_value("ex_chans")
        if combined <= 1024 or combined <= channel_value("channelOutputs"):
            raise AssertionError("The fixture did not produce a group sum above the output limit")
        scale = (combined + 255) // 256 * 256
        live_point(sim.screen(), combined, scale)
        capture("Mixer-Group-Live-Sum")

    sim.keys("Down")
    if plot(sim.screen()) == plot(first):
        raise AssertionError("A single mix retained the previous group's history")
    print("Fusion Mixes: shared channel trace, weight-only emphasis, pre-limit sum and single-line return passed",
          flush=True)


def placement_wheel_steps(channels, source, channel, insertion):
    slots = []
    for candidate in range(32):
        first = sum(value < candidate for value in channels)
        amount = channels.count(candidate)
        slots.extend((candidate, index) for index in range(first, first + amount + 1))
    delta = slots.index((channel, insertion)) - slots.index((channels[source], source))
    return ["Down" if delta > 0 else "Up"] * abs(delta)


def verify_mixer_gaps(sim, capture=lambda name: None):
    model = current_model(sim.settings)
    original = yaml_entries(model, "mixData")
    channel_pattern = r"^ +destCh: +(\d+)"
    channels = [int(re.search(channel_pattern, line, re.M)[1]) for line in original]
    source = channels[0]
    destination = 2 if 2 in channels and source != 2 else channels[-1]
    boundary = sum(channel <= destination for channel in channels)
    if source == destination or channels.count(source) != 1:
        raise AssertionError("The mixer fixture needs a single first-channel line and a later channel")
    sim.open_setup("mixes")
    sim.focus_list_row(0)
    sim.keys("hold-Return", *["Down"] * 4, "Return")
    sim.keys(*placement_wheel_steps(channels, 0, destination, boundary), "Escape")
    if yaml_entries(model, "mixData") != original:
        raise AssertionError("Canceling Move changed the order of the mixer lines")

    sim.keys("hold-Return", *["Down"] * 4, "Return",
             *placement_wheel_steps(channels, 0, destination, boundary))
    capture("Mixer-After-Thr")
    sim.keys("Return")
    moved = yaml_entries(model, "mixData")
    moved_line = re.sub(channel_pattern, f"   destCh: {destination}", original[0], flags=re.M)
    if moved != [*original[1:boundary], moved_line, *original[boundary:]]:
        raise AssertionError("The mixer did not move the first line behind the last line in its target channel")

    moved_channels = [*channels[1:boundary], destination, *channels[boundary:]]
    sim.keys("hold-Return", *["Down"] * 4, "Return",
             *placement_wheel_steps(moved_channels, boundary - 1, source, 0))
    capture("Mixer-Empty-CH01")
    sim.keys("Return")
    if yaml_entries(model, "mixData") != original:
        raise AssertionError("The moved mix could not return to its now-empty original channel")
    sim.keys("hold-Return", *["Down"] * 3, "Return",
             *placement_wheel_steps(channels, 0, destination, boundary), "Return")
    if yaml_entries(model, "mixData") != [*original[:boundary], moved_line, *original[boundary:]]:
        raise AssertionError("Copy after did not append the mix while preserving its source line")
    sim.keys("hold-Return", *["Down"] * 5, "Return", "Down", "Return")
    if yaml_entries(model, "mixData") != original:
        raise AssertionError("Deleting the copy changed another mixer line")
    print("Mixer: cancel, Move and Copy after the destination line, and Move back to the empty channel passed",
          flush=True)


def verify_list_edit(sim, model, key, item, controls):
    original = yaml_entries(model, key)
    if len(original) < 2:
        raise AssertionError(f"The seed model needs two or more {key} entries")
    sim.open_setup(item)
    sim.focus_list_row(0)
    sim.keys("hold-Return")
    sim.count_rows(controls, key + " action menu")
    channel_key = "destCh" if key == "mixData" else "chn"
    channel_pattern = rf"^ +{channel_key}: +(\d+)"
    channels = [int(re.search(channel_pattern, line, re.M)[1]) for line in original]
    first_channel, target_channel = channels[:2]
    if first_channel == target_channel:
        raise AssertionError(f"The first two {key} entries need different channels")

    sim.keys("Escape")
    initial = sim.screen()
    sim.keys("hold-Return", *["Down"] * 4, "Return",
             *placement_wheel_steps(channels, 0, target_channel, 1))
    insertion = sim.screen()
    sim.keys("Next")
    after_marker = sim.screen()
    if after_marker == insertion:
        raise AssertionError(f"{key}: PAGE did not move the insertion marker")
    if (item == "mixes" and sim.design == THEMES.index("fusion")
            and (first_channel, target_channel) == (0, 1) and channels.count(target_channel) == 1):
        verify_fusion_mixer_insertion(initial, insertion, after_marker)
    sim.keys("Prior")
    if sim.screen() != insertion:
        raise AssertionError(f"{key}: PAGE did not restore the insertion marker")
    sim.keys("Return")
    moved = yaml_entries(model, key)
    expected_line = re.sub(channel_pattern, f"   {channel_key}: {target_channel}", original[0], flags=re.M)
    if moved != [expected_line, *original[1:]]:
        raise AssertionError(f"{key}: Move before a neighboring channel did not preserve the line")
    if item == "mixes":
        current = sim.screen()
        badge_x = {0: 41, 1: 61, 2: 62, 3: 57, 4: 51, 5: 39, 6: 132, 7: 57}[sim.design]
        badge = [slice((y * 320 + badge_x) * 2, (y * 320 + badge_x + 13) * 2)
                 for y in range(55, 67)]
        if all(initial[span] == current[span] for span in badge):
            raise AssertionError("The mixer did not mark the channel with two mappings")
    print(f"{key}: move persisted channel {first_channel} → {target_channel}", flush=True)

    sim.keys("hold-Return", "Down", "Down", "Down", "Return")
    sim.keys("Down", "Return")
    after = yaml_entries(model, key)
    if after != [moved[0], moved[0], *moved[1:]]:
        raise AssertionError(f"{key}: Copy and Paste before did not duplicate the original line")
    print(f"{key}: paste persisted {len(moved)} → {len(after)} lines", flush=True)

    sim.keys("hold-Return", *["Down"] * 5, "Return", "Escape")
    if yaml_entries(model, key) != after:
        raise AssertionError(f"{key}: canceling deletion changed the saved lines")
    sim.keys("Return", "Down", "Return")
    if yaml_entries(model, key) != moved:
        raise AssertionError(f"{key}: confirming deletion did not remove the pasted line")

    sim.keys("hold-Return", "Return", "Return")
    duplicate = yaml_entries(model, key)
    if duplicate != [moved[0], moved[1], moved[1], *moved[2:]]:
        raise AssertionError(f"{key}: Duplicate did not copy the selected line next to itself")

    sim.keys("hold-Return", "Down", "Return", "Return")
    before = yaml_entries(model, key)
    if len(before) != len(duplicate) + 1 or before[:2] != duplicate[:2] or before[3:] != duplicate[2:]:
        raise AssertionError(f"{key}: Insert before did not insert at the selected position")
    sim.keys("hold-Return", "Down", "Down", "Return", "Return")
    after = yaml_entries(model, key)
    if len(after) != len(before) + 1 or after[:3] != before[:3] or after[4:] != before[3:]:
        raise AssertionError(f"{key}: Insert after did not insert at the selected position")
    print(f"{key}: duplicate, insert before/after and cancel/confirm deletion passed", flush=True)

    channels = [int(re.search(channel_pattern, line, re.M)[1]) for line in after]
    empty_channel = next((channel for channel in range(32) if channel not in channels), None)
    if empty_channel is None:
        raise AssertionError(f"The seed model needs an empty {channel_key}")
    expected_position = sum(channel < empty_channel for channel in channels)
    sim.keys("hold-Return", *["Down"] * 3, "Return",
             *placement_wheel_steps(channels, 3, empty_channel, expected_position), "Return")
    with_empty_channel = yaml_entries(model, key)
    if len(with_empty_channel) != len(after) + 1 or not re.search(
        rf"^ +{channel_key}: +{empty_channel}$", with_empty_channel[expected_position], re.M
    ) or with_empty_channel[:expected_position] + with_empty_channel[expected_position + 1:] != after:
        raise AssertionError(f"{key}: placing on an empty channel did not add the expected line")
    print(f"{key}: placement into empty channel {empty_channel + 1} passed", flush=True)


def verify_keyboard(sim, model):
    sim.open_setup()
    sim.keys("Return")
    first_row = sim.screen()
    sim.keys("Up", "Up")
    bottom = 216 * 320 * 2
    if sim.screen()[bottom:] == first_row[bottom:]:
        raise AssertionError("The bottom row of the EdgeTX keyboard is off screen")
    sim.keys("Down", "Down")
    sim.keys("Next")
    if sim.screen() == first_row:
        raise AssertionError("PAGE did not move focus to the next keyboard row")
    sim.keys("Escape", "Return")
    sim.keys("Return", "s", "Return", "s", "Return")
    sim.keys("hold-Prior", "m", "hold-Return")
    if not re.search(r'^ +name: "Probeq1"$', model.read_text(), re.M):
        raise AssertionError("Keyboard did not save the expected mixed-case edit after cursor deletion")
    sim.keys("Return", "Return", "Up", "Up", "Return")
    if not re.search(r'^ +name: "Probeq1q"$', model.read_text(), re.M):
        raise AssertionError("The original keyboard's confirmation key did not save the edit")
    sim.keys("Return", "Return", "Escape")
    if not re.search(r'^ +name: "Probeq1q"$', model.read_text(), re.M):
        raise AssertionError("Exit committed a canceled keyboard edit")
    print("EdgeTX keyboard: wheel focus, Shift, digit, cursor, deletion, save and cancel passed", flush=True)


def switch_color_entry(text, field):
    entry = re.search(rf"^   SW1:[^\n]*\n(?: {{6}}[^\n]*\n)*?^ {{6}}{field}:[^\n]*\n"
                      r"((?: {9}[^\n]*\n){3})", text, re.M)
    return entry, tuple(int(value) for value in re.findall(r"[rgb]:\s*(\d+)", entry[1]))


def set_color_picker_fixture(settings):
    for path, field, values in ((current_model(settings), "onColor", (242, 145, 42)),
                                (settings / "RADIO" / "radio.yml", "offColor", (41, 106, 232))):
        text = re.sub(r"^checksum:[^\n]*\n", "", path.read_text(), count=1, flags=re.M)
        entry, _ = switch_color_entry(text, field)
        edited = "".join(f"         {channel}: {value}\n" for channel, value in zip("rgb", values))
        path.write_text(text[:entry.start(1)] + edited + text[entry.end(1):])


def verify_color_picker(sim, capture=lambda name: None):
    def swatch(frame, x):
        start = (74 * 320 + x) * 2
        return frame[start:start + 2]

    model = current_model(sim.settings)
    radio = sim.settings / "RADIO" / "radio.yml"
    model_color = lambda: switch_color_entry(model.read_text(), "onColor")[1]
    radio_color = lambda: switch_color_entry(radio.read_text(), "offColor")[1]
    original_model, original_radio = model_color(), radio_color()

    sim.focus_system_entry(1, -1)
    sim.keys("Return", "Return", *["Down"] * 4)
    editor = sim.screen()
    sim.keys("Return")
    first = sim.screen()
    current = swatch(first, 25)
    assert current == swatch(first, 173), "Opening the picker changed the original color"
    capture("Model-Switch-HSV")
    for channel in ("Hue", "Saturation", "Brightness"):
        sim.keys("Return", *["Left"] * 8)
        draft = sim.screen()
        if swatch(draft, 173) == current or swatch(draft, 25) != current:
            raise AssertionError(f"{channel} did not update only the preview swatch")
        assert model_color() == original_model, "A draft color was saved before Apply"
        capture(f"Model-Switch-{channel}")
        sim.keys("Escape")
        assert swatch(sim.screen(), 173) == current, f"Cancel did not restore {channel}"
        sim.keys("Down")

    sim.keys("Down", "Return", "m", "hold-Return")
    capture("Color-Hex")
    assert model_color() == original_model, "An incomplete hex value was accepted"
    sim.keys("Escape", "Escape")
    assert sim.screen() == editor, "Cancel did not return to the original color row"

    sim.keys("Return", *["Down"] * 3, "Return", "Left", "Left")
    capture("Model-Switch-RGB")
    sim.keys(*["Down"] * 5, "Return")
    assert model_color() == (original_model[0] - 2, *original_model[1:]), "RGB failed to save the exact channel values"
    assert radio_color() == original_radio, "A model color edit changed the radio-wide color"

    sim.focus_system_entry(2, 7)
    sim.keys("Return", *["Down"] * 10, "Return", *["Down"] * 3, "Return")
    capture("Radio-Switch-HSV")
    sim.keys(*["Down"] * 3, "Return", "Right", *["Down"] * 5, "Return")
    assert radio_color() == (original_radio[0] + 1, *original_radio[1:]), "Radio switch color did not save"
    assert model_color() == (original_model[0] - 2, *original_model[1:]), "Radio color changed the model color"
    print("Color picker: HSV preview and undo, hex validation, exact RGB, model and radio storage passed", flush=True)


def set_widget_fixture(settings):
    directory = settings / "WIDGETS" / "V12Edges"
    directory.mkdir(parents=True, exist_ok=True)
    (directory / "main.lua").write_text("""
local function create(zone)
  return {zone = zone}
end
local function refresh(widget)
  local z = widget.zone
  lcd.drawFilledRectangle(0, 0, z.w, z.h, WHITE)
  lcd.drawText(8, 8, string.format("%dx%d at %d,%d", z.w, z.h, z.xabs, z.yabs), BLACK)
end
return {name = "V12Edges", create = create, refresh = refresh, options = {}}
""")
    model = current_model(settings)
    original = model.read_text()
    updated = re.sub(r'^(header:\s*\n +name:).*$', r'\1 "Probe"', original, count=1, flags=re.M)
    if original == updated and '"Probe"' not in original:
        raise AssertionError("The test model needs a header name")
    updated = re.sub(r"^screenData:[^\n]*\n.*?(?=^[^ \n]|\Z)", "", updated, flags=re.M | re.S)
    options = "".join(
        f"            {i}:\n               type: Bool\n               value:\n"
        f"                  boolValue: {int(i < 4)}\n" for i in range(5)
    )
    screen_data = ""
    for i, layout in enumerate(("Layout2P1", "Layout1x1AM", "Layout1x1")):
        zone = 1 if i == 0 else 0
        screen_data += (
            f"   {i}:\n      LayoutId: {layout}\n      layoutData:\n"
            f"         zones:\n            {zone}:\n"
            '               widgetName: "V12Edges"\n               widgetData:\n'
        )
        if i == 2:
            screen_data += "         options:\n" + options
    model.write_text(updated.rstrip() + "\nscreenData:\n" + screen_data)


def set_system_fixture(settings):
    radio = settings / "RADIO" / "radio.yml"
    content = re.sub(r"^checksum:[^\n]*\n", "", radio.read_text(), count=1, flags=re.M)
    content = re.sub(r"^qmFavorites:[^\n]*\n(?:[ \t]+[^\n]*\n)*", "", content, flags=re.M)
    radio.write_text(content.rstrip() + "\nqmFavorites:\n   0:\n      shortcut: MODEL_MIXES\n"
                     "   2:\n      shortcut: RADIO_HARDWARE\n")


def set_curve_fixture(settings):
    model = current_model(settings)
    content = re.sub(r"^checksum:[^\n]*\n", "", model.read_text(), count=1, flags=re.M)
    content = re.sub(r"^(?:curves|points):[^\n]*\n(?: +[^\n]*\n)*", "", content, flags=re.M)
    points = (-100, -50, 0, 50, 100, -40, 10, 30)
    point_data = "".join(f"   {i}:\n      val: {value}\n" for i, value in enumerate(points))
    model.write_text(content.rstrip() + "\ncurves:\n   0:\n      name: Tst\n"
                     "   1:\n      name: Ref\n      points: -2\npoints:\n" + point_data)


def set_flight_gvars_fixture(settings):
    model = current_model(settings)
    content = re.sub(r"^(?:checksum|flightModeData|modelFMDisabled|modelGVDisabled):[^\n]*\n"
                     r"(?: +[^\n]*\n)*", "", model.read_text(), flags=re.M)
    model.write_text(content.rstrip() + "\nmodelFMDisabled: ON\nmodelGVDisabled: ON\n"
                     "flightModeData:\n   0:\n      gvars:\n         0:\n            val: 11\n"
                     "   1:\n      gvars:\n         0:\n            val: 23\n")


def verify_flight_gvars(sim, capture=lambda name: None):
    model = current_model(sim.settings)

    def saved_values(content):
        block = re.search(r"^flightModeData:[ \t]*\n((?: +[^\n]*\n)+)", content, re.M)
        if not block:
            return {}
        phases = re.split(r"^ {3}(\d+):[ \t]*\n", block[1], flags=re.M)
        values = {}
        for phase, data in zip(phases[1::2], phases[2::2]):
            value = re.search(r"^ {6}gvars:[ \t]*\n {9}0:[ \t]*\n {12}val: (-?\d+)", data, re.M)
            if value:
                values[int(phase)] = int(value[1])
        return {phase: values.get(phase, 0) for phase in (0, 1)}

    sim.focus_system_entry(1, 2)
    sim.keys("Return")
    sim.focus_list_row(1)
    sim.keys("Return")
    sim.focus_list_row(4)
    mode = sim.screen()
    capture("flight-mode-fm1")
    sim.keys("Return")
    gvars = sim.screen()
    capture("flight-mode-fm1-global-variables")
    sim.keys("Return")
    capture("flight-mode-fm1-edit-gv01")
    assert sim.list_cursor()[0] == 1, "Open the value for the selected variable directly"
    sim.keys("Return", "Down", "Return")
    expected = {0: 11, 1: 24}
    saved = wait_for_model_write(model, lambda text: saved_values(text) == expected)
    assert saved_values(saved) == expected, f"Edit GV01 in inactive FM1 only, got {saved_values(saved)}"
    sim.keys("Return", "Down", "Escape")
    saved = wait_for_model_write(model, lambda text: saved_values(text) == expected)
    assert saved_values(saved) == expected, "EXIT must undo an unconfirmed GV edit"
    sim.keys("Escape")
    assert sim.list_cursor() == (0, 0), "EXIT must restore the GV row"
    assert sim.screen() != gvars, "The new value must be visible in the list"
    sim.keys("Escape")
    assert sim.screen() == mode, "EXIT from the GV list must restore the flight mode row"
    sim.keys("Down", "Return", "Escape")
    assert sim.list_cursor()[0] == 5, "Trim 1 must still open and restore its row"
    print("Flight Modes: contextual GV values, isolated save, undo and return focus passed", flush=True)


def set_trim_latch_fixture(settings):
    set_flight_gvars_fixture(settings)
    model = current_model(settings)
    text = re.sub(r"^(?:mixData|disableThrottleWarning|switchWarning|modelLSDisabled|logicalSw):[^\n]*\n"
                  r"(?: +[^\n]*\n)*", "", model.read_text(), flags=re.M)
    text = text.replace("flightModeData:\n   0:\n",
                        "flightModeData:\n   0:\n      trim:\n         0:\n            value: 17\n            mode: 0\n")
    text = text.replace("   1:\n      gvars:\n         0:\n            val: 23",
                        '   1:\n      swtch: "TrimEleUp"\n      gvars:\n         0:\n            val: 23')
    text += ('\ndisableThrottleWarning: 1\nmodelLSDisabled: ON\n'
             'logicalSw:\n   0:\n      func: FUNC_STICKY\n      def: "SD2,SD2"\n'
             '      andsw: "NONE"\nmixData:\n')
    for channel, source, trigger in ((0, "T1", "NONE"), (1, "MAX", "TrimRudRight"),
                                     (2, "MAX", "TrimRudLeft"), (3, "MAX", "L1"),
                                     (4, "DT1-", "NONE"), (5, "DT1+", "NONE"), (6, "MAX", "NONE")):
        text += (f' -\n   destCh: {channel}\n   srcRaw: "{source}"\n   carryTrim: 1\n'
                 f'   weight: 100\n   swtch: "{trigger}"\n')
    for entry in model.parent.glob("model*.yml"):
        if entry != model:
            entry.unlink()
    (model.parent / "labels.yml").unlink(missing_ok=True)
    model.write_text(text)
    other = model.with_name("model99.yml")
    configured = text.replace("value: 17\n            mode: 0", "value: 17\n            mode: 18", 1)
    other.write_text(configured.replace("flightModeData:\n   0:\n",
                                        "flightModeData:\n   0:\n      trimLatchMask: 1\n", 1))
    radio = settings / "RADIO" / "radio.yml"
    config = re.sub(r"^(?:modelQuickSelect|disableRtcWarning):[^\n]*\n", "", radio.read_text(), flags=re.M)
    radio.write_text(config.rstrip() + "\nmodelQuickSelect: 1\ndisableRtcWarning: 1\n")


def verify_trim_latch(sim, capture=lambda name: None):
    model = current_model(sim.settings)
    symbols = subprocess.check_output(["nm", "-S", str(sim.binary)], text=True)
    outputs = int(re.search(r"^([0-9a-f]+)\s+[0-9a-f]+ B channelOutputs$", symbols, re.M)[1], 16)
    flight_mode = int(re.search(r"^([0-9a-f]+)\s+[0-9a-f]+ B mixerCurrentFlightMode$", symbols, re.M)[1], 16)
    mixer_started = int(re.search(r"^([0-9a-f]+)\s+[0-9a-f]+ B s_mixer_first_run_done$", symbols, re.M)[1], 16)
    release_samples = int(re.search(r"^([0-9a-f]+)\s+[0-9a-f]+ b \S*trimLatchReleaseSamples\S*$",
                                    symbols, re.M)[1], 16)

    def read(offset, size):
        with open(f"/proc/{sim.process.pid}/mem", "rb", buffering=0) as memory:
            return os.pread(memory.fileno(), size, sim.process_base() + offset)

    def expect(position, timeout=0):
        expected = (1024 * position, 1024 * (position > 0), 1024 * (position < 0))
        deadline = time.monotonic() + timeout
        while True:
            measured = struct.unpack("<3h", read(outputs, 6))
            if measured == expected:
                return
            assert time.monotonic() < deadline, (
                f"At position {position}, expected channels {expected}, got {measured}")
            time.sleep(0.03)

    def wait_for_release():
        deadline = time.monotonic() + 3
        while read(release_samples, 1)[0] < 3:
            assert time.monotonic() < deadline, "The mixer did not see a stable trim release"
            time.sleep(0.03)

    def open_rudder_trim():
        sim.focus_system_entry(1, 2)
        sim.keys("Return", "Return")
        sim.focus_list_row(5)
        sim.keys("Return", "Return")

    def switch_models(target):
        sim.focus_system_entry(1, 0)
        sim.keys("Return")
        row, _ = sim.list_cursor()
        sim.focus_list_row(1 - row)
        sim.keys("Return")
        radio = sim.settings / "RADIO" / "radio.yml"
        selected = re.compile(rf'^currModelFilename:\s*"?{re.escape(target)}"?\s*$', re.M)
        assert selected.search(wait_for_model_write(radio, selected.search)), f"Model switch did not select {target}"

    def restart_with_trim_held(position, dual=False):
        sim.stop()
        sim.start()
        time.sleep(0.4)
        with sim.held_trim(0, True):
            deadline = time.monotonic() + 15
            while read(mixer_started, 1) == b"\x00" and time.monotonic() < deadline:
                time.sleep(0.1)
            assert read(mixer_started, 1) == b"\x01", "The mixer did not start"
            time.sleep(0.15)
            expect(position)
        if not dual:
            wait_for_release()

    open_rudder_trim()
    sim.focus_list_row(1)  # Existing momentary 3P
    sim.keys("Return")
    with sim.held_trim(0, True):
        expect(1)
    expect(0)
    sim.keys("Return")
    sim.focus_list_row(2)  # New latching 3P
    capture("trim-mode-picker")
    sim.keys("Return")
    matches = re.compile(r"^ {6}trimLatchMask: 1$", re.M)
    assert matches.search(wait_for_model_write(model, matches.search))
    assert re.search(r"value: 17\s+mode: 18", model.read_text()), "Original trim value was lost"
    wait_for_release()
    expect(0)
    with sim.held_trim(0, True, 1.1):
        expect(1)
    expect(1)
    sim.click_trim(0, True)
    expect(1)
    with sim.held_trim(0, False, 1.1):
        expect(0)
    expect(0)
    sim.click_trim(0, False)
    expect(-1)
    sim.click_trim(0, False)
    expect(-1)
    capture("trim-latched-negative")
    sim.click_trim(0, True)
    expect(0)
    sim.click_trim(0, True)
    expect(1)

    for axis in (1, 2, 3):
        with ExitStack() as held:
            with sim.held_trim(axis, True):
                activated = read(flight_mode, 1)[0] == 1
                if activated:
                    held.enter_context(sim.held_trim(0, False))
                    assert abs(struct.unpack("<h", read(outputs, 2))[0]) < 1024
            if activated:
                expect(1)  # Return to FM0 with the opposite trim still held.
                break
    else:
        raise AssertionError("The test could not switch to the normal-trim flight mode")
    expect(1)
    print("Trim latch: all positions, release, long holds, endpoint clamping and flight mode return passed", flush=True)

    sim.focus_system_entry(3, 0)
    sim.keys("Return", "Right", "Right")
    assert sim.active_tab(25, range(140, 260, 20)) == 2, "Controls did not open"

    def rudder_rail():
        frame = sim.screen()
        return b"".join(frame[2 * (y * 320 + 32):2 * (y * 320 + 118)] for y in range(174, 185))

    positive = rudder_rail()
    capture("controls-latched-positive")
    sim.click_trim(0, False)
    expect(0)
    assert rudder_rail() != positive, "Controls did not redraw the latched position"
    sim.click_trim(0, True)
    expect(1)
    assert rudder_rail() == positive, "Controls did not retain the position after release"

    open_rudder_trim()
    sim.focus_list_row(3)  # Two-position toggle
    capture("trim-toggle-picker")
    sim.keys("Return")
    saved_toggle = re.compile(r"value: 17\s+mode: 31")
    saved = wait_for_model_write(model, saved_toggle.search)
    assert saved_toggle.search(saved) and matches.search(saved), "Toggle mode or original trim value was lost"
    expect(-1, timeout=3)
    wait_for_release()
    with sim.held_trim(0, True, 1.1):
        expect(1)
    expect(1)
    capture("trim-toggle-on")
    sim.click_trim(0, True)
    expect(-1)
    with sim.held_trim(0, False, 1.1):
        expect(1)
    expect(1)
    sim.click_trim(0, False)
    expect(-1)
    capture("trim-toggle-off")

    sim.focus_system_entry(3, 0)
    sim.keys("Return", "Right", "Right")
    assert sim.active_tab(25, range(140, 260, 20)) == 2, "Controls did not open"
    off_rail = rudder_rail()
    sim.click_trim(0, True)
    expect(1)
    assert rudder_rail() != off_rail, "Controls did not redraw the toggle position"
    capture("controls-trim-toggle-on")

    switch_models("model99.yml")
    expect(0, timeout=3)  # The previous mixer outputs stay visible until the new model runs.
    wait_for_release()
    sim.click_trim(0, False)
    expect(-1)

    restart_with_trim_held(0)
    sim.click_trim(0, True)
    expect(1)
    print("Trim latch: centered on model load and cold boot, including a trim held at startup", flush=True)

    sim.keys("Escape", "Escape", "Escape")
    switch_models(model.name)
    expect(-1, timeout=3)
    wait_for_release()
    sim.click_trim(0, True)
    expect(1)
    restart_with_trim_held(-1)
    sim.click_trim(0, True)
    expect(1)
    print("Trim toggle: both directions, long holds, Controls, source and switches, model load and cold boot passed",
          flush=True)

    def expect_sd(on):
        actual = struct.unpack("<h", read(outputs + 6, 2))[0]
        assert actual == (1024 if on else 0), f"Sticky switched by SD should be {'on' if on else 'off'}, got {actual}"

    expect_sd(False)
    for on in (True, False):
        with sim.held_gimbal((323, 124), (323, 155)):
            expect_sd(on)
        with sim.held_gimbal((323, 155), (323, 124)):
            expect_sd(on)
    print("SD: a Sticky logical switch with SD down on both inputs toggled only on the press", flush=True)

    def choose_extended_mode(row, stock_mode):
        open_rudder_trim()
        sim.focus_list_row(row)
        sim.keys("Return")
        pattern = re.compile(rf"value: 17\s+mode: {stock_mode}\b")
        def mode_saved(text):
            return (pattern.search(text) and matches.search(text) and
                    re.search(r"^ {6}trimExtendedLatchMask: 1$", text, re.M))
        assert mode_saved(wait_for_model_write(model, mode_saved)), "The extended trim mode did not save"

    choose_extended_mode(4, 18)
    wait_for_release()
    sim.click_trim(0, False)
    expect(-1)
    sim.click_trim(0, False)
    expect(-1)
    with sim.held_trim(0, True, 1.1):
        expect(1)
    sim.click_trim(0, True)
    expect(1)
    capture("trim-two-position-on")
    sim.click_trim(0, False)
    expect(-1)
    print("Two-position latching: each direction sets its own endpoint, including repeat presses", flush=True)

    def expect_dual(minus, plus):
        combined, sw_plus, sw_minus = struct.unpack("<3h", read(outputs, 6))
        left, right = struct.unpack("<2h", read(outputs + 8, 4))
        assert (combined, sw_minus, sw_plus, left, right) == (
            1024 * (plus - minus), 1024 * minus, 1024 * plus,
            1024 if minus else -1024, 1024 if plus else -1024,
        ), f"Expected independent trim states {minus, plus}, got {combined, sw_minus, sw_plus, left, right}"

    choose_extended_mode(5, 31)
    time.sleep(0.15)
    expect_dual(False, False)
    with sim.held_trim(0, False):
        expect_dual(True, False)
        with sim.held_trim(0, True, 1.1):
            expect_dual(True, True)
        expect_dual(True, True)
    expect_dual(True, True)
    capture("trim-dual-both-on")
    sim.click_trim(0, False)
    expect_dual(False, True)
    sim.click_trim(0, True)
    expect_dual(False, False)

    sim.open_setup("mixes")
    sim.focus_list_row(6)
    sim.keys("Return")
    sim.focus_list_row(1)
    sim.keys("Return")
    sim.click_trim(0, True)
    capture("trim-dual-source")
    sim.keys("Return")
    def positive_source_saved(text):
        return 'srcRaw: "DT1+"' in yaml_entries(model, "mixData")[6]
    assert positive_source_saved(wait_for_model_write(model, positive_source_saved)), (
        "Moving the positive trim should select its independent mix source")
    expect_dual(False, True)

    switch_models("model99.yml")
    expect(0, timeout=3)
    switch_models(model.name)
    time.sleep(0.4)
    expect_dual(False, False)
    sim.click_trim(0, False)
    expect_dual(True, False)
    restart_with_trim_held(0, dual=True)
    expect_dual(False, False)
    sim.click_trim(0, True)
    expect_dual(False, True)
    print("Dual trim toggles: all four states, overlapping presses, source selection, switches, model load and restart passed",
          flush=True)


def set_control_selection_fixture(settings):
    model = current_model(settings)
    text = re.sub(r"^(?:checksum|mixData|logicalSw|modelLSDisabled):[^\n]*\n(?: +[^\n]*\n)*", "",
                  model.read_text(), flags=re.M)
    model.write_text(text.rstrip() + '\nmixData:\n -\n   destCh: 0\n   srcRaw: "MAX"\n'
                     '   weight: 100\n   swtch: "NONE"\n'
                     'modelLSDisabled: ON\nlogicalSw:\n   0:\n      func: FUNC_AND\n'
                     '      def: "NONE,NONE"\n      andsw: "NONE"\n')


def verify_control_selection(sim, capture=lambda name: None):
    model = current_model(sim.settings)

    def saved(field, value, section="mixData"):
        expected = f'{field}: "{value}"'
        return expected in yaml_entries(model, section)[0]

    def expect_saved(field, value, section="mixData"):
        wait_for_model_write(model, lambda _: saved(field, value, section))
        assert saved(field, value, section), f"Expected {section} to save {field}={value}"

    sim.open_setup("mixes")
    sim.focus_list_row(0)
    sim.keys("Return")
    sim.focus_list_row(1)
    sim.keys("Return")
    original, _ = sim.list_cursor()
    with sim.held_pot(0, 100):
        assert sim.list_cursor()[0] != original, "S1 did not focus a source"
        assert saved("srcRaw", "MAX"), "Moving a pot must only focus the source"
        sim.keys("Escape")
    assert saved("srcRaw", "MAX"), "Cancel must preserve the previous source"

    sim.keys("Return")
    with sim.held_pot(0, 100):
        sim.keys("Return")
    expect_saved("srcRaw", "P1")

    sim.keys("Return")
    with sim.held_gimbal((532, 170), (573, 170)):
        sim.keys("Return")
    expect_saved("srcRaw", "Rud")

    sim.keys("Return")
    with sim.held_gimbal((279, 124), (279, 141)):
        sim.keys("Return")
    expect_saved("srcRaw", "SB")

    sim.keys("Return")
    sim.click_trim(0, True)
    capture("source-trim")
    sim.keys("Return")
    expect_saved("srcRaw", "T1")

    sim.focus_list_row(2)
    sim.keys("Return")
    initial, _ = sim.list_cursor()
    time.sleep(0.15)
    assert sim.list_cursor()[0] == initial, "Opening the picker must preserve focus at rest"
    with sim.held_gimbal((279, 141), (279, 155)):
        sim.keys("Return")
    expect_saved("swtch", "SB2")
    sim.keys("Return")
    with sim.held_gimbal((279, 155), (279, 141)):
        sim.keys("Return")
    expect_saved("swtch", "SB1")

    sim.keys("Return")
    with sim.held_trim(0, False):
        trim_row, _ = sim.list_cursor()
        sim.keys("Down", "Down")
        time.sleep(0.12)
        assert sim.list_cursor()[0] != trim_row, "A held trim must leave manual selection available"
    sim.click_trim(0, False)
    capture("switch-trim")
    sim.keys("Return")
    expect_saved("swtch", "TrimRudLeft")

    sim.open_setup("inputs")
    sim.focus_list_row(0)
    sim.keys("Return")
    sim.focus_list_row(2)
    sim.keys("Return")
    sim.click_trim(0, True)
    sim.keys("Return")
    expect_saved("srcRaw", "T1", "expoData")
    assert "trimSource: 1" in yaml_entries(model, "expoData")[0], (
        "Changing a stick input to a trim source must clear implicit stick trim")
    sim.focus_list_row(7)
    sim.keys("Return")
    sim.count_rows(5, "Input trim (Off and four explicit trims)")
    sim.focus_list_row(1)
    capture("input-trim")
    sim.keys("Return")
    wait_for_model_write(model, lambda _: "trimSource: -1" in yaml_entries(model, "expoData")[0])
    assert "trimSource: -1" in yaml_entries(model, "expoData")[0], (
        "Inputs must save the selected explicit trim")

    sim.focus_system_entry(1, 8)
    sim.keys("Return")
    sim.focus_list_row(0)
    sim.keys("Return")
    sim.focus_list_row(1)
    sim.keys("Return")
    sim.click_trim(0, True)
    sim.keys("Return")
    logical_match = re.compile(r'def: "TrimRudRight,NONE"')
    assert logical_match.search(wait_for_model_write(model, logical_match.search)), (
        "Logical switches must save an automatically selected trim direction")
    print("Control pickers: pot, gimbal, switch source, switch detents, trim source and direction, "
          "input trim assignment, logical switch, manual override and cancel passed", flush=True)


def set_parity_routes_fixture(settings):
    set_flight_gvars_fixture(settings)
    model = current_model(settings)
    content = re.sub(r"^(?:customFn|moduleData|failsafeChannels|gvars):[^\n]*\n(?: +[^\n]*\n)*",
                     "", model.read_text(), flags=re.M)
    base_value = "      gvars:\n         0:\n            val: 11\n"
    content = content.replace(base_value, base_value + "         1:\n            val: -1024\n", 1)
    model.write_text(content.rstrip() + '\ncustomFn:\n'
                     '   0:\n      swtch: "SA2"\n      func: PLAY_SCRIPT\n      def: "Demo,0,On"\n'
                     '   1:\n      swtch: "SA2"\n      func: PUSH_CUST_SWITCH\n      def: "0,0,0"\n'
                     '   2:\n      swtch: "SA2"\n      func: RGB_LED\n      def: "Demo,0,1x"\n'
                     'moduleData:\n   1:\n      type: TYPE_XJT_PXX1\n      subType: 0\n'
                     '      channelsStart: 0\n      channelsCount: 8\n      failsafeMode: CUSTOM\n'
                     'failsafeChannels:\n   0:\n      val: 321\n   1:\n      val: 654\n'
                     'gvars:\n   1:\n      name: Lim\n      prec: 1\n      unit: 1\n')
    for folder in ("FUNCTIONS", "RGBLED"):
        script = settings / "SCRIPTS" / folder / "Demo.lua"
        script.parent.mkdir(parents=True, exist_ok=True)
        script.write_text("return {run = function() end}\n")
    (settings / "zz-parity.frk").write_bytes(b"menu fixture only\n")


def verify_parity_routes(sim, capture=lambda name: None):
    model = current_model(sim.settings)
    header = slice(320 * 27 * 2)

    def open_entry(tab, row):
        sim.focus_system_entry(tab, row)
        sim.keys("Return")

    open_entry(1, 2)
    capture("flight-modes-overview")
    sim.count_rows(10, "Flight Modes with the trim check")
    sim.focus_list_row(9)
    idle = sim.screen()
    sim.keys("Return")
    active = sim.screen()
    assert active[header] == idle[header] and active != idle, "Trim check must run in Flight Modes"
    capture("flight-modes-trim-check")
    sim.keys("Return")
    assert sim.screen() == idle, "Pressing the trim check again must cancel it"
    sim.keys("Return")
    time.sleep(2.1)
    assert sim.screen() == idle, "The trim check must expire automatically"

    sim.open_setup("gvars")
    sim.focus_list_row(0)
    matrix = sim.screen()
    capture("global-variables-matrix")
    verify_flight_gvars(sim)
    sim.open_setup("gvars")
    sim.focus_list_row(0)
    after_edit = sim.screen()
    row_y = 47
    def cell(frame, phase):
        left = 49 + 29 * phase
        return b"".join(frame[2 * (y * 320 + left):2 * (y * 320 + left + 29)]
                        for y in range(row_y + 3, row_y + 16))
    assert cell(matrix, 0) == cell(after_edit, 0), "FM0 matrix cell changed after editing FM1"
    assert cell(matrix, 1) != cell(after_edit, 1), "FM1 matrix cell did not show the saved value"

    open_entry(2, -1)
    firmware = sim.screen()[header]
    for row, name in enumerate(("module-versions", "build-options")):
        sim.focus_list_row(row)
        sim.keys("Return")
        assert sim.screen()[header] != firmware, f"Firmware entry did not open {name}"
        capture(name)
        sim.keys("Escape")
        assert sim.screen()[header] == firmware and sim.list_cursor()[0] == row

    open_entry(1, 9)
    for row, function, initial, key, saved in ((0, "PLAY_SCRIPT", 0, "Down", "1x"),
                                               (2, "RGB_LED", 1, "Up", "On")):
        sim.focus_list_row(row)
        sim.keys("Return")
        sim.focus_list_row(3)
        sim.keys("Return")
        assert sim.list_cursor()[0] == initial, "Script repeat choice must match its stored mode"
        sim.count_rows(2, "Script repeat options")
        sim.focus_list_row(initial)
        capture(f"script-repeat-{row}")
        sim.keys(key, "Return", "Escape")
        repeat = re.compile(rf'func: {function}\s+def: "Demo,0,{saved}"')
        assert repeat.search(wait_for_model_write(model, repeat.search))
    sim.focus_list_row(1)
    sim.keys("Return")
    sim.focus_list_row(2)
    sim.keys("Return")
    sim.count_rows(6, "V12 function switch options")
    capture("function-switch-options")
    sim.focus_list_row(5)
    sim.keys("Return")
    switch = re.compile(r'func: PUSH_CUST_SWITCH\s+def: "5,0,0"')
    assert switch.search(wait_for_model_write(model, switch.search)), "SW6 must save its function-switch index"

    open_entry(1, 1)
    sim.focus_list_row(11)
    sim.keys("Return")
    sim.focus_list_row(6)
    sim.keys("Return")
    assert sim.list_cursor()[0] == 0
    symbols = subprocess.check_output(["nm", "-S", str(sim.binary)], text=True)
    outputs = int(re.search(r"^([0-9a-f]+)\s+[0-9a-f]+ B channelOutputs$", symbols, re.M)[1], 16)
    with open(f"/proc/{sim.process.pid}/mem", "rb", buffering=0) as memory:
        expected = struct.unpack("<8h", os.pread(memory.fileno(), 16, sim.process_base() + outputs))
    assert any(expected), "The failsafe fixture needs a live channel away from center"
    sim.keys("Return")

    def saved_targets(content):
        failsafe = re.search(r"^failsafeChannels:[ \t]*\n((?: +[^\n]*\n)*)", content, re.M)
        values = {int(i): int(value) for i, value in
                  re.findall(r"^ {3}(\d+):[ \t]*\n {6}val: (-?\d+)", failsafe[1], re.M)} if failsafe else {}
        return tuple(values.get(i, 0) for i in range(8))

    saved = wait_for_model_write(model, lambda text: saved_targets(text) == expected)
    assert saved_targets(saved) == expected, f"Capture all outputs should save {expected}, got {saved_targets(saved)}"
    capture("failsafe-capture")
    sim.keys("Down", "Return", "Escape")
    assert sim.list_cursor()[0] == 1, "CH1 must keep its focus after returning from the editor"

    open_entry(4, 1)
    sim.focus_list_row(0)
    sim.keys("Up", "hold-Return")
    capture("sd-flash-options")
    sd_actions = sim.screen()
    sim.keys("Return")
    assert sim.screen() != sd_actions, "Flash action must ask for confirmation"
    sim.keys("Escape")
    print("Stock parity routes: trim check, GV matrix, version pages, special functions, "
          "failsafe capture and SD flash confirmation passed", flush=True)


def verify_curve_editor(sim, capture=lambda name: None):
    model = current_model(sim.settings)

    def saved_points():
        content = model.read_text()
        block = re.search(r"^points:[ \t]*\n((?: +[^\n]*\n)+)", content, re.M)
        if not block:
            raise AssertionError("The saved model has no curve point table")
        points = {int(index): int(value)
                  for index, value in re.findall(r"^ +(\d+):[ \t]*\n +val: (-?\d+)", block[1], re.M)}
        return [points.get(i, 0) for i in range(20)]

    before = model.read_bytes()
    sim.focus_system_entry(1, 6)
    sim.keys("Return", "Return")
    capture("Curves-Editor")
    sim.keys("Return")
    graph = slice(55 * 320 * 2, 184 * 320 * 2)
    square = sim.screen()[graph]
    capture("Curves-Formula-Square")
    sim.keys("Down", "Down", "Return")
    if sim.screen()[graph] == square or model.read_bytes() != before:
        raise AssertionError("A formula preset should change the preview and leave the model untouched")
    capture("Curves-Formula-Double")
    sim.keys("Escape", "Return", "Return")
    capture("Curves-Formula-Keyboard")
    sim.keys(*["m"] * 5, "Return", "Left", "Up", "Up", "Up", "Return",
             "Right", "Right", "Return", "hold-Return")
    if model.read_bytes() != before:
        raise AssertionError("An undefined formula wrote to the model")
    capture("Curves-Formula-Error")
    sim.keys("m", "m", "hold-Return", *["Down"] * 4, "Return")
    expected = [int(value + (0.5 if value >= 0 else -0.5))
                for value in (i * 12.5 - 100 for i in range(17))]
    if saved_points() != expected + [-40, 10, 30]:
        raise AssertionError(f"Saving x did not preserve the neighbouring curve: {saved_points()}")

    sim.keys("Return", "Down", "Return", *["Down"] * 3, "Return")
    expected = [100, 77, 56, 39, 25, 14, 6, 2, 0, 2, 6, 14, 25, 39, 56, 77, 100]
    if saved_points() != expected + [-40, 10, 30]:
        raise AssertionError(f"Saving x^2 produced unexpected points: {saved_points()}")
    sim.keys("Down", "Return", "Right", "Right")
    capture("Curves-Points")
    sim.keys("Return", "Down", "Escape")
    if saved_points() != expected + [-40, 10, 30]:
        raise AssertionError("Point edit undo wrote a changed value")
    sim.keys("Return", "Down", "Return")
    expected[2] += 1
    if saved_points() != expected + [-40, 10, 30]:
        raise AssertionError("Right did not move to the third point or Y did not save")
    sim.keys("Escape", "Up", "Return", "Down", "Down", "Return", "Down", "Down", "Return")
    expected = [max(-100, min(100, i * 25 - 200)) for i in range(17)]
    if saved_points() != expected + [-40, 10, 30]:
        raise AssertionError(f"Saving 2*x did not clip at ±100%: {saved_points()}")
    print("Curves: formula input, undefined values, preview, saved points and point navigation passed",
          flush=True)


def verify_dashboard_sys(sim, capture=lambda name: None):
    sim.keys("s")
    if sim.system_tab() != 2:
        raise AssertionError("The first dashboard SYS press should show Radio")
    sim.keys("Down", "Return", "Down")
    audio = sim.screen()
    capture("SYS-Radio-Audio")
    sim.keys("Escape", "Escape", "m")
    model_library = sim.screen()
    if model_library == audio:
        raise AssertionError("MDL should open the model library")
    sim.keys("Escape", "Escape", "s")
    if sim.screen() != audio:
        raise AssertionError("Dashboard SYS did not return to Audio and its previous row")
    sim.keys("Right")
    display = sim.screen()
    if display == audio:
        raise AssertionError("Right did not switch from Audio to Display")
    sim.keys("Escape", "Escape", "Right", "s")
    if sim.screen() != display:
        raise AssertionError("SYS from another dashboard did not resume Display")
    print("Dashboard keys: Radio on first SYS, ordinary MDL and last Radio page passed", flush=True)


def verify_system_navigation(sim):
    sim.open_system_tab(1)
    tab_start, body_start = 31 * 320 * 2, 70 * 320 * 2
    header = sim.screen()[:tab_start]
    visited = set()
    for tab in (1, 2, 3, 4, 0):
        frame = sim.screen()
        if sim.system_tab() != tab or frame[:tab_start] != header:
            raise AssertionError("Right should change the category on the same system screen")
        visited.add(frame[body_start:])
        sim.keys("Right")
    if len(visited) != 5 or sim.system_tab() != 1:
        raise AssertionError("Expected five different submenus and a full tab cycle")

    sim.keys("Down")
    model_basics = sim.screen()
    sim.keys("Return", "Escape")
    if sim.screen() != model_basics:
        raise AssertionError("EXIT from Model Basics did not restore the system menu focus")
    sim.keys(*["Down"] * 5)
    last_visible = sim.screen()
    sim.keys("Down")
    scrolled = sim.screen()
    if scrolled[:body_start] != last_visible[:body_start]:
        raise AssertionError("Rotating the wheel changed the active tab")
    if scrolled[body_start:body_start + 21 * 320 * 2] == last_visible[body_start:body_start + 21 * 320 * 2]:
        raise AssertionError("The submenu did not scroll past its seventh row")
    sim.keys("Right", "Left")
    if sim.screen() != scrolled:
        raise AssertionError("Revisiting Model did not restore the scroll position")

    sim.open_system_tab(0)
    favorites = sim.screen()
    sim.keys("Return")
    if sim.screen()[:tab_start] == header:
        raise AssertionError("The pinned Mixes destination did not open")
    sim.keys("Escape")
    if sim.screen() != favorites:
        raise AssertionError("EXIT from a favorite did not return to the Favorites tab")
    for tab, row, name in ((0, 2, "Edit favorites"), (2, 0, "General"),
                           (3, 1, "Custom screens"), (4, 5, "Diagnostics")):
        sim.open_system_tab(tab)
        sim.keys(*["Down"] * row)
        before = sim.screen()
        sim.keys("Return")
        if sim.screen()[:tab_start] == header:
            raise AssertionError(f"{name} did not open")
        sim.keys("Escape")
        if sim.screen() != before:
            raise AssertionError(f"EXIT from {name} did not restore the selected submenu")

    # Leave the tabs used by the remaining tests at their first entries.
    sim.keys(*["Up"] * 5)
    sim.open_system_tab(3)
    sim.keys("Up")
    sim.open_system_tab(1)
    sim.keys(*["Up"] * 7, "Escape")
    print("System menu: 5 tabs, independent wheel focus, scrolling, restoration and 6 destinations passed",
          flush=True)


def verify_list_wrap(sim):
    def cycle(name, scrolls=False):
        sim.focus_list_row(0)
        top = sim.list_cursor()
        frame = sim.screen()
        sim.keys("Up")
        bottom = sim.list_cursor()
        assert bottom[0] > top[0] and (not scrolls or bottom[1] > top[1]), (name, top, bottom)
        sim.keys("Down")
        assert sim.list_cursor() == top and sim.screen() == frame, f"{name} did not return to the top"
        sim.keys("Up")
        assert sim.list_cursor() == bottom, f"{name} did not return to the bottom"
        return bottom[0]

    sim.focus_system_entry(1, 0)
    tab = sim.system_tab()
    cycle("System model submenu", scrolls=True)
    assert sim.system_tab() == tab, "Wheel navigation changed the system tab"

    sim.open_setup("outputs")
    last_output = cycle("Outputs", scrolls=True)
    assert last_output == 31, last_output
    sim.keys("hold-Return")
    cycle("Output action menu")

    sim.focus_system_entry(2, 1)
    sim.keys("Return")
    cycle("Grouped Audio menu", scrolls=True)
    sim.focus_list_row(2)
    sim.keys("Down")
    assert sim.list_cursor()[0] == 4, "The wheel selected the Beep group heading"

    sim.focus_system_entry(2, 4)
    sim.keys("Return")
    sim.focus_list_row(0)
    sim.keys(*["Down"] * 6, "Return")
    cycle("AUX serial options")

    sim.open_setup()
    cycle("Model Basics", scrolls=True)
    sim.focus_list_row(12)
    sim.keys("Return")
    cycle("Model trainer")
    sim.keys("Return")
    cycle("Radio trainer mix")

    sim.focus_system_entry(1, 0)
    sim.keys("Return")
    models = cycle("Model library")
    frame = sim.screen()
    sim.keys("hold-Right", "Return")
    assert sim.screen() != frame
    assert cycle("Alternate model library view") == models

    sim.focus_system_entry(4, 1)
    sim.keys("Return")
    cycle("SD browser")
    print("Wheel wrapping passed on short lists, long lists, grouped settings, dialogs, trainer, model views and SD browser",
          flush=True)


def verify_radio_tabs(sim):
    title = slice(320 * 28 * 2)
    menu_body = slice(320 * 28 * 2, None)
    pages = ("General", "Audio", "Display", "Warnings", "Radio hardware", "Global functions", "Radio trainer", "Controls", "Key shortcuts", "Firmware")
    headers = []
    sim.focus_system_entry(2, 0)
    for tab, name in enumerate(pages):
        before = sim.screen()[menu_body]
        sim.keys("Return")
        header = sim.screen()[title]
        if header in headers or sim.radio_tab() != min(tab, 7):
            raise AssertionError(f"{name} did not open with its own Radio tab")
        headers.append(header)
        sim.keys("Escape")
        if sim.screen()[menu_body] != before:
            raise AssertionError(f"EXIT from {name} lost its Radio menu row")
        if tab < len(pages) - 1:
            sim.keys("Down")

    sim.focus_system_entry(2, 0)
    sim.keys("Return")
    for direction, positions in (("Right", (*range(1, len(pages)), 0)),
                                 ("Left", (*range(len(pages) - 1, -1, -1),))):
        for tab in positions:
            sim.keys(direction)
            if sim.screen()[title] != headers[tab]:
                raise AssertionError(f"{direction} did not reach {pages[tab]} in Radio menu order")

    sim.focus_system_entry(2, 0)
    sim.keys("Return", "Down")
    general = sim.screen()
    sim.keys("Right", "Down")
    audio = sim.screen()
    sim.keys("Left")
    if sim.screen() != general:
        raise AssertionError("The General tab lost its row focus")
    sim.keys("Right")
    if sim.screen() != audio:
        raise AssertionError("The Audio tab lost its row focus")
    sim.keys("Escape", "Escape")
    print("Radio: ten direct destinations, both page cycles and return focus passed", flush=True)


def verify_radio_groups(sim, capture=lambda name: None):
    def open_radio(row):
        sim.focus_system_entry(2, row)
        sim.keys("Return")
        sim.focus_list_row(0)

    def verify_fold(page, name):
        open_radio(page)
        sim.keys("Up")
        collapsed = sim.screen()
        capture(name + "-Collapsed")
        sim.keys("Return")
        expanded = sim.screen()
        if expanded == collapsed or expanded[:25 * 320 * 2] != collapsed[:25 * 320 * 2]:
            raise AssertionError(f"{name} did not expand in its radio page")
        capture(name + "-Expanded")
        sim.keys("Down")
        if sim.screen() == expanded:
            raise AssertionError(f"The wheel did not enter the {name} group")
        capture(name + "-Child")
        sim.keys("Up", "Return")
        if sim.screen() != collapsed:
            raise AssertionError(f"{name} did not collapse back to its original position")

    verify_fold(0, "Radio-General")
    verify_fold(4, "Radio-Hardware")
    open_radio(1)
    capture("Radio-Audio-Top")
    sim.keys("Down", "Down", "Down")
    frame = sim.screen()
    # Three ungrouped fields are followed by a heading and the first Beep field.
    accent = frame[2 * (25 * 320 + 182):2 * (25 * 320 + 182) + 2]
    highlight = 2 * ((31 + 4 * 21 + 4) * 320 + 21)
    if sim.list_cursor() != (4, 0) or frame[highlight:highlight + 2] != accent:
        raise AssertionError("The wheel did not skip the Beep heading to the indented first field")
    sim.focus_list_row(0)
    sim.count_rows(16, "Radio Audio fields")
    capture("Radio-Audio-Bottom")

    open_radio(2)
    capture("Radio-Display-Top")
    sim.count_rows(12, "Radio Display fields")
    capture("Radio-Display-Bottom")
    print("Radio: both disclosures, fixed group headings and every Audio/Display field passed", flush=True)


def set_splash_fixture(settings):
    def bitmap(left, right):
        row = bytes(reversed(left)) * 160 + bytes(reversed(right)) * 160
        data = row * 240
        return (b"BM" + struct.pack("<IHHI", 54 + len(data), 0, 0, 54) +
                struct.pack("<IiiHHIIiiII", 40, 320, 240, 1, 24, 0, len(data), 0, 0, 0, 0) + data)

    images = settings / "IMAGES"
    images.mkdir(exist_ok=True)
    (images / "splash.png").write_bytes(bitmap((255, 0, 0), (0, 0, 255)))
    (images / "00-My Startup Image.bmp").write_bytes(bitmap((0, 255, 0), (255, 255, 255)))
    (images / "01-Broken.bmp").write_bytes(b"not a bitmap")
    for extension in ("txt", "tmp", "bak"):
        (settings / "THEMES" / f"v12-splash.{extension}").unlink(missing_ok=True)


def verify_splash_picker(sim, capture=lambda name, frame: None):
    record = sim.settings / "THEMES" / "v12-splash.txt"
    image = sim.settings / "IMAGES" / "00-My Startup Image.bmp"
    legacy = sim.settings / "IMAGES" / "splash.png"

    def pixel(frame, x, y):
        offset = 2 * (y * 320 + x)
        return frame[offset:offset + 2]

    def during_boot(when):
        for _ in range(60):
            try:
                frame = sim.screen()
            except OSError:
                time.sleep(0.05)
                continue
            if when(frame):
                return frame
            time.sleep(0.05)
        raise AssertionError("The selected splash did not appear during boot")

    def corners(frame, left, right):
        return all(pixel(frame, 0, y) == left and pixel(frame, 319, y) == right for y in (0, 239))

    def animation(frame):
        background = pixel(frame, 0, 0)
        return pixel(frame, 135, 56) != background and pixel(frame, 38, 204) != background

    def finish_boot():
        time.sleep(9)
        sim.keys("Escape", "Escape", "Escape")

    def open_picker():
        sim.focus_system_entry(3, 2)
        sim.keys("Return")
        sim.focus_list_row(15)
        capture("Appearance-Splash-Screen", sim.screen())
        sim.keys("Return")

    def reboot():
        sim.stop()
        sim.start()

    legacy_data = legacy.read_bytes()
    during_boot(lambda frame: corners(frame, b"\x00\xf8", b"\x1f\x00"))
    finish_boot()
    open_picker()
    sim.focus_list_row(0)
    sim.keys("Down", "Down", "Return")
    if record.exists():
        raise AssertionError("Applying a corrupt image saved a startup selection")
    sim.keys("Escape")
    if record.exists():
        raise AssertionError("Canceling the picker modified the startup selection")

    sim.keys("Return")
    sim.focus_list_row(0)
    sim.keys("Down")
    capture("Splash-Image-Picker", sim.screen())
    sim.keys("Return")
    if record.read_text() != image.name + "\n" or legacy.read_bytes() != legacy_data:
        raise AssertionError("Saving a named image did not preserve the legacy splash file")
    reboot()
    custom = during_boot(lambda frame: corners(frame, b"\xe0\x07", b"\xff\xff"))
    capture("Splash-Custom-Boot", custom)
    sim.stop()
    image_data = image.read_bytes()
    image.unlink()
    sim.start()
    during_boot(animation)
    image.write_bytes(image_data)
    finish_boot()
    open_picker()
    picker = sim.screen()
    if pixel(picker, 8, 56) == pixel(picker, 319, 56) or pixel(picker, 8, 35) != pixel(picker, 319, 35):
        raise AssertionError("The saved splash is not selected in the picker")
    sim.keys("Up", "Return")
    if record.read_text() != "\n":
        raise AssertionError("Applying the default did not save the built-in animation")
    reboot()
    capture("Splash-Animation-Boot", during_boot(animation))
    print("Splash: legacy image, corrupt and missing images, cancel, saved image and built-in restart passed",
          flush=True)


def set_flight_batteries_fixture(settings):
    model = current_model(settings)
    data = model.read_text()
    data = re.sub(r"^checksum:[^\n]*\n", "", data, count=1, flags=re.M)
    data = re.sub(r"^telemetrySensors:[^\n]*\n(?:[ \t]+[^\n]*\n)*", "", data, flags=re.M)
    model.write_text(data.rstrip() + """
telemetrySensors:
   0:
      id1:
         id: 528
      id2:
         instance: 0
      label: "VFAS"
      type: TYPE_CUSTOM
      unit: 1
      prec: 2
   1:
      id1:
         id: 529
      id2:
         instance: 0
      label: "Bat%"
      type: TYPE_CUSTOM
      unit: 13
      prec: 0
   2:
      id1:
         id: 8
      id2:
         instance: 0
      label: "RxBt"
      type: TYPE_CUSTOM
      unit: 1
      prec: 2
   3:
      id1:
         id: 768
      id2:
         instance: 0
      label: "Cels"
      type: TYPE_CUSTOM
      unit: 38
      prec: 2
""")


def verify_flight_batteries(sim, capture=lambda name: None):
    symbols = subprocess.check_output(["nm", "-S", str(sim.binary)], text=True)
    address, size = re.search(r"^([0-9a-f]+)\s+([0-9a-f]+) B telemetryItems$", symbols, re.M).groups()
    streaming = re.search(r"^([0-9a-f]+)\s+0*1 B telemetryStreaming$", symbols, re.M)[1]
    process_base = sim.process_base()
    base = process_base + int(address, 16)
    streaming_address = process_base + int(streaming, 16)
    # The V12 simulator uses 99 TelemetryItems. The packed cell values follow a
    # one-byte count at offset 16, with the highest bit indicating a valid reading.
    stride = int(size, 16) // 99

    def sensors(voltage, percentage, rx_voltage, cells=(), timeout=125):
        with open(f"/proc/{sim.process.pid}/mem", "r+b", buffering=0) as memory:
            os.pwrite(memory.fileno(), bytes([255]), streaming_address)
            for index, value in enumerate((voltage, percentage, rx_voltage)):
                os.pwrite(memory.fileno(), struct.pack("<iiib", value, value, value, timeout), base + index * stride)
            available = timeout if cells else -2
            packed = [0x8000 | cell if cell is not None else 0 for cell in cells]
            packed += [0] * (8 - len(cells))
            os.pwrite(memory.fileno(), struct.pack("<iiib3xB8H", 0, 0, 0, available, len(cells), *packed),
                      base + 3 * stride)
        time.sleep(0.25)

    def region(frame, x, y, width, height):
        return b"".join(frame[2 * (row * 320 + x):2 * (row * 320 + x + width)] for row in range(y, y + height))

    sim.focus_system_entry(3, 0)
    sim.keys("Return")
    initial = sim.screen()
    capture("Flight-Batteries-No-Telemetry")
    unavailable = region(initial, 110, 189, 46, 17)
    sensors(1680, 100, 1680, (420, None, 420, 420))
    if region(sim.screen(), 110, 189, 46, 17) != unavailable:
        raise AssertionError("Pack voltage or an incomplete set of cells appeared as the average")

    for expected, percentage, cells in ((420, 100, (421, 418, 425, 415)), (373, 36, (372, 376, 374, 371))):
        sensors(sum(cells), percentage, expected)
        upstream = sim.screen()
        if region(upstream, 110, 189, 46, 17) == unavailable:
            raise AssertionError("RxBt per-cell voltage did not appear")
        sensors(sum(cells), percentage, 390, cells)
        measured = sim.screen()
        if region(measured, 110, 189, 46, 36) != region(upstream, 110, 189, 46, 36):
            raise AssertionError("Measured cell average did not match the same voltage reported by RxBt")
        background = region(measured, 106, 215, 1, 1)
        for column in (110, 161):
            if region(measured, column + 17, 212, 4, 12) != background * 48:
                raise AssertionError("There is no clear gap between the battery icon and its percentage")
        if region(measured, 156, 212, 5, 12) != background * 60:
            raise AssertionError("The two battery readings run into each other")
        if region(measured, 161, 189, 46, 36) != region(initial, 161, 189, 46, 36):
            raise AssertionError("Flight telemetry affected the radio battery")
        capture(f"Flight-Cell-{expected}")

    sensors(1493, 36, 373, (372, 376, 374, 371), timeout=-1)
    if region(sim.screen(), 110, 189, 97, 36) != region(initial, 110, 189, 97, 36):
        raise AssertionError("Stale flight telemetry affected the radio battery or stayed on screen")
    print("Flight batteries: rounded cell average, RxBt fallback, stale and incomplete readings, icon spacing passed",
          flush=True)


def set_flight_attitude_fixture(settings):
    model = current_model(settings)
    text = re.sub(r"^checksum:[^\n]*\n", "", model.read_text(), count=1, flags=re.M)
    text = re.sub(r"^telemetrySensors:[^\n]*\n(?:[ \t]+[^\n]*\n)*", "", text, flags=re.M)
    sensors = """
telemetrySensors:
   0:
      id1:
         id: 30
      id2:
         instance: 1
      label: "Roll"
      type: TYPE_CUSTOM
      unit: 20
      prec: 1
   1:
      id1:
         id: 30
      id2:
         instance: 0
      label: "Ptch"
      type: TYPE_CUSTOM
      unit: 21
      prec: 3
   2:
      id1:
         id: 30
      id2:
         instance: 0
      label: "Yaw"
      type: TYPE_CUSTOM
      unit: 21
      prec: 3
"""
    for index, (label, unit) in enumerate(
            (("FM", 42), ("RQly", 13), ("1RSS", 29), ("2RSS", 29),
             ("RSNR", 17), ("TPWR", 16), ("VChn", 0), ("VFrq", 0), ("VBan", 42)), 3):
        sensors += (f'   {index}:\n      id1:\n         id: {index + 100}\n'
                    f'      id2:\n         instance: 0\n      label: "{label}"\n'
                    f'      type: TYPE_CUSTOM\n      unit: {unit}\n      prec: 0\n')
    model.write_text(text.rstrip() + "\n" + sensors)


def verify_flight_attitude(sim, capture=lambda name: None):
    symbols = subprocess.check_output(["nm", "-S", str(sim.binary)], text=True)
    address, size = re.search(r"^([0-9a-f]+)\s+([0-9a-f]+) B telemetryItems$", symbols, re.M).groups()
    streaming = re.search(r"^([0-9a-f]+)\s+0*1 B telemetryStreaming$", symbols, re.M)[1]
    process_base = sim.process_base()
    base = process_base + int(address, 16)
    streaming_address = process_base + int(streaming, 16)
    stride = int(size, 16) // 99
    cx, cy = 181, 98

    def write_attitude(roll, pitch, yaw=-35, timeout=125):
        with open(f"/proc/{sim.process.pid}/mem", "r+b", buffering=0) as memory:
            os.pwrite(memory.fileno(), bytes([255]), streaming_address)
            readings = (round(roll * 10), round(math.radians(pitch) * 1000),
                        round(math.radians(yaw) * 1000))
            for index, value in enumerate(readings):
                os.pwrite(memory.fileno(), struct.pack("<iiib", value, value, value, timeout),
                          base + index * stride)
    def sensor_frame(roll, pitch, yaw=-35, timeout=125):
        write_attitude(roll, pitch, yaw, timeout)
        time.sleep(0.30)
        return sim.screen()

    def pixel(frame, x, y):
        return struct.unpack_from("<H", frame, 2 * (y * 320 + x))[0]

    def surface(frame, x, y):
        rgb565 = pixel(frame, x, y)
        red = (rgb565 >> 11) * 255 // 31
        green = ((rgb565 >> 5) & 63) * 255 // 63
        blue = (rgb565 & 31) * 255 // 31
        if blue > green + 6 and green > red:
            return "sky"
        if green > blue + 6 and blue > red:
            return "ground"
        return "panel"

    def region(frame, x, y, width, height):
        return b"".join(frame[2 * (row * 320 + x):2 * (row * 320 + x + width)]
                        for row in range(y, y + height))

    sim.focus_system_entry(3, 0)
    sim.keys("Return")
    unavailable = sim.screen()
    latency_ms = []
    for i in range(16):
        time.sleep(0.017 + i % 5 * 0.006)
        pitch, expected = (25, "ground") if i % 2 == 0 else (-25, "sky")
        start = time.monotonic()
        write_attitude(25 if i % 2 == 0 else -25, pitch)
        while surface(sim.screen(), 122, 82) != expected:
            if time.monotonic() - start > 0.4:
                raise AssertionError("The live horizon did not follow new attitude telemetry")
            time.sleep(0.003)
        latency_ms.append((time.monotonic() - start) * 1000)
    p90 = sorted(latency_ms)[math.ceil(len(latency_ms) * .9) - 1]
    print(f"Flight horizon telemetry-to-framebuffer latency: p90 {p90:.1f} ms, "
          f"worst {max(latency_ms):.1f} ms over {len(latency_ms)} samples", flush=True)
    if p90 > 80:
        raise AssertionError("Flight horizon exceeded 80 ms at p90")
    flat = sensor_frame(0, 0)
    capture("Flight-Attitude-Level")
    reticle = pixel(flat, cx - 15, cy)
    if surface(flat, 121, 82) != "sky" or surface(flat, 121, 140) != "ground":
        raise AssertionError("Level attitude did not show distinct sky and ground")
    if pixel(flat, 121, 61) == pixel(flat, 121, 91):
        raise AssertionError("The sky lost its horizon-relative shading")
    if region(unavailable, 14, 186, 79, 16) != region(flat, 14, 186, 79, 16):
        raise AssertionError("Attitude telemetry changed the fallback flight mode")
    if region(flat, 200, 39, 49, 13) == region(unavailable, 200, 39, 49, 13):
        raise AssertionError("The live yaw readout did not appear")
    turned = sensor_frame(0, 0, yaw=145)
    if region(turned, 200, 39, 49, 13) == region(flat, 200, 39, 49, 13):
        raise AssertionError("The yaw readout did not follow new telemetry")

    for roll, pitch in ((45, 18), (-45, -18), (90, 12), (-90, -12), (180, 0)):
        frame = sensor_frame(roll, pitch)
        if roll == 45:
            capture("Flight-Attitude-Roll-And-Pitch")
        if roll == 180:
            capture("Flight-Attitude-Inverted")
        if pixel(frame, cx - 15, cy) != reticle:
            raise AssertionError(f"The aircraft reference moved at roll={roll}, pitch={pitch}")
        bank = -math.radians(roll)
        offset = -2 * pitch

        def at(along, normal):
            return (round(cx + along * math.cos(bank) - normal * math.sin(bank)),
                    round(cy + along * math.sin(bank) + normal * math.cos(bank)))

        along = 20 if abs(roll) == 45 else 35
        for across in (-along, along):
            if (surface(frame, *at(across, offset - 3)) != "sky" or
                    surface(frame, *at(across, offset + 3)) != "ground"):
                raise AssertionError(f"Horizon and background disagree at roll={roll}, pitch={pitch}")
            for step in range(-2, 3):
                x, y = at(across, offset + step)
                if y != cy and surface(frame, x, y) == "panel":
                    raise AssertionError(f"Gap in the horizon at roll={roll}, pitch={pitch}")
        if roll == 45 and (region(frame, 140, 147, 36, 16) == region(flat, 140, 147, 36, 16) or
                           region(frame, 215, 147, 34, 16) == region(flat, 215, 147, 34, 16)):
            raise AssertionError("The roll and pitch readouts did not follow the combined movement")

    for pitch, background in ((-60, "sky"), (60, "ground")):
        steep = sensor_frame(0, pitch)
        if surface(steep, 121, 139) != background or pixel(steep, cx - 15, cy) != reticle:
            raise AssertionError(f"Incorrect attitude instrument at pitch={pitch}")
    stale = sensor_frame(0, 0, timeout=-1)
    if region(stale, 110, 39, 141, 122) != region(unavailable, 110, 39, 141, 122):
        raise AssertionError("The attitude panel retained stale telemetry")
    attitude = sensor_frame(-20, -8, 145)
    with open(f"/proc/{sim.process.pid}/mem", "r+b", buffering=0) as memory:
        os.pwrite(memory.fileno(), bytes([255]), streaming_address)
        for index, value in enumerate((b"ANGLE*", 96, 91, 83, 7, 100, 5, 5806, b"Race"), 3):
            if isinstance(value, bytes):
                item = struct.pack("<iiib3x16s", 0, 0, 0, 125, value)
            else:
                item = struct.pack("<iiib", value, value, value, 125)
            os.pwrite(memory.fileno(), item, base + index * stride)
    time.sleep(0.30)
    linked = sim.screen()
    for caption, bounds in (("FC flight mode", (14, 186, 79, 16)),
                            ("Link details", (14, 115, 79, 44)),
                            ("Analog VTX", (14, 203, 79, 28))):
        if region(linked, *bounds) == region(attitude, *bounds):
            raise AssertionError(f"{caption} did not reflect live telemetry")
    capture("Flight-Link-Mode-And-VTX")
    print("Flight attitude: fixed reticle, live roll/pitch/yaw, vertical, inverted, steep pitch and stale telemetry passed",
          flush=True)
    print("Flight dashboard: fallback phase, FC mode, link metrics and analog video telemetry passed", flush=True)


def verify_dashboard_header(sim, capture=lambda name: None):
    palette = sim.settings / "THEMES" / "v12-palette.txt"

    def cockpit():
        sim.focus_system_entry(3, 0)
        sim.keys("Return")

    def topbar_option():
        sim.focus_system_entry(3, 2)
        sim.keys("Return")
        sim.focus_list_row(14)
        capture("Appearance-Dashboard-Top-Bar")
        sim.keys("Return")
        capture("Appearance-Dashboard-Choices")

    def status():
        frame = sim.screen()
        return b"".join(frame[2 * (y * 320 + 260):2 * (y * 320 + 312)] for y in range(6, 22))

    cockpit()
    if sim.active_tab(25, range(140, 260, 20)) != 0:
        raise AssertionError("The dashboard did not start with the dedicated voltage area")
    voltage = status()
    capture("Dashboard-Voltage")
    topbar_option()
    sim.keys("Up", "Return")
    if palette.read_text().split()[14] != "1":
        raise AssertionError("The Time option was not saved")
    cockpit()
    if status() == voltage:
        raise AssertionError("The clock did not replace radio voltage in the dashboard status area")
    capture("Dashboard-Time")
    sim.keys("Right")
    if sim.active_tab(25, range(140, 260, 20)) != 1:
        raise AssertionError("Channels did not retain the dashboard status layout")
    old_time = status()
    symbols = subprocess.check_output(["nm", "-S", str(sim.binary)], text=True)
    rtc = int(re.search(r"^([0-9a-f]+)\s+0*8 B g_rtcTime$", symbols, re.M)[1], 16)
    with open(f"/proc/{sim.process.pid}/mem", "r+b", buffering=0) as memory:
        address = sim.process_base() + rtc
        previous, = struct.unpack("<q", os.pread(memory.fileno(), 8, address))
        os.pwrite(memory.fileno(), struct.pack("<q", previous + 120), address)
    time.sleep(0.65)
    if status() == old_time:
        raise AssertionError("The clock did not refresh on the Channels dashboard")

    topbar_option()
    sim.keys("Up", "Return")
    if palette.read_text().split()[14] != "0":
        raise AssertionError("The Extended tabs option was not saved")
    cockpit()
    sim.keys("Right", "Right")
    if sim.active_tab(25, range(202, 312, 20)) != 2:
        raise AssertionError("Controls did not extend its dashboard tabs to the right edge")
    capture("Controls-Extended")
    sim.keys("Right")
    if sim.active_tab(25, range(202, 312, 20)) != 3:
        raise AssertionError("The extended strip did not keep the first custom screen reachable")
    capture("Dashboard-Custom-Screen")
    print("Dashboard: radio voltage, live clock, extended tabs and SD save passed", flush=True)


def verify_radio_clock(sim, capture=lambda name: None):
    symbols = subprocess.check_output(["nm", "-S", str(sim.binary)], text=True)
    offset = int(re.search(r"^([0-9a-f]+)\s+0*8 B g_rtcTime$", symbols, re.M)[1], 16)

    def set_rtc(value):
        with open(f"/proc/{sim.process.pid}/mem", "r+b", buffering=0) as memory:
            os.pwrite(memory.fileno(), struct.pack("<q", value), sim.process_base() + offset)

    def read_rtc():
        with open(f"/proc/{sim.process.pid}/mem", "rb", buffering=0) as memory:
            return struct.unpack("<q", os.pread(memory.fileno(), 8, sim.process_base() + offset))[0]

    original = int(datetime(2024, 2, 29, 12, 34, 30, tzinfo=timezone.utc).timestamp())
    set_rtc(original)
    sim.focus_system_entry(2, 0)
    sim.keys("Return")
    sim.focus_list_row(0)
    base = sim.screen()
    sim.keys("Return")
    popup = sim.screen()
    title = 320 * 28 * 2
    assert base[:title] == popup[:title] and base != popup, "Date and time must open over General"
    capture("radio-clock-leap-day")

    sim.keys("Down", "Right")
    assert sim.screen()[:title] == base[:title], "Right must move within the clock popup"
    assert sim.screen() != popup, "Changing the year and moving focus must update the popup"
    sim.keys("Escape")
    assert sim.screen() == base, "Cancel must restore General and its selected row"
    assert 0 <= read_rtc() - original < 30, "Cancel wrote the year draft"

    sim.keys("Return", "Down", "Return", "Return", "Return", "Down", "Return", "Down", "Return", "Down")
    capture("radio-clock-seconds")
    sim.keys("Return")
    capture("radio-clock-set")
    sim.keys("Return")
    confirmed = datetime.fromtimestamp(read_rtc(), tz=timezone.utc)
    assert (confirmed.year, confirmed.month, confirmed.day) == (2025, 2, 28), confirmed
    assert (confirmed.hour, confirmed.minute) == (13, 35), confirmed
    assert sim.screen()[:title] == base[:title] and sim.screen() != popup
    print("Clock: General overlay, leap-year clamp, sequential adjustment, cancel and commit passed", flush=True)


def verify_diagnostics(sim):
    sim.focus_system_entry(4, 5)
    menu = sim.screen()
    sim.keys("Return")

    def active_tab():
        return sim.active_tab(47, range(32, 288, 51))

    if active_tab() != 0:
        raise AssertionError("Diagnostics did not open on Power")
    bodies = set()
    for tab in range(6):
        if active_tab() != tab:
            raise AssertionError(f"Right on Diagnostics did not highlight page {tab + 1}")
        bodies.add(sim.screen()[50 * 320 * 2:220 * 320 * 2])
        sim.keys("Right")
    if active_tab() != 0 or len(bodies) != 6:
        raise AssertionError("Diagnostics must cycle through six distinct pages")
    sim.keys("Left")
    if active_tab() != 5:
        raise AssertionError("Left did not wrap to Performance")
    sim.keys("Left", "Left", "Return")
    if active_tab() != 3:
        raise AssertionError("Key test did not start on the Keys page")

    keys_panel = slice(72 * 320 * 2, 198 * 320 * 2)
    idle_keys = sim.screen()[keys_panel]
    with sim.held_key("s"):
        if sim.screen()[keys_panel] == idle_keys:
            raise AssertionError("The live key indicator did not respond to SYS")
    sim.keys("Right", "Escape")
    if active_tab() != 3:
        raise AssertionError("A tested key navigated away from the test")
    sim.keys("hold-Escape", "Left")
    if active_tab() != 2:
        raise AssertionError("Holding EXIT did not end the key test")
    range_table = slice(72 * 320 * 2, 195 * 320 * 2)
    sim.keys("Return")
    centered = sim.screen()[range_table]
    # SDL centers the 800x600 controls on the 1280x800 test display.
    with sim.held_gimbal((532, 170), (573, 170)):
        if sim.screen()[range_table] == centered:
            raise AssertionError("ADC range did not follow the gimbal")
    time.sleep(1.0)
    if sim.screen()[range_table] == centered:
        raise AssertionError("ADC range did not retain the movement after release")
    sim.keys("Return")
    if sim.screen()[range_table] != centered:
        raise AssertionError("ENTER did not clear the measured ADC range")
    sim.keys("Escape")
    if sim.screen() != menu:
        raise AssertionError("EXIT from Diagnostics did not restore Tools focus")
    sim.keys(*["Up"] * 5, "Escape")
    print("Diagnostics: 6 tabs, wraparound, live SYS, gimbal range capture/reset and Tools return passed",
          flush=True)


def verify_widgets(sim):
    sim.focus_system_entry(3, 0)
    sim.keys("Return", "Next", "Next", "Next")
    corners = (0, 319, 320 * 239, 320 * 240 - 1)

    def covers_display():
        frame = sim.screen()
        return all(frame[2 * pixel:2 * pixel + 2] == b"\xff\xff" for pixel in corners)

    if covers_display():
        raise AssertionError("A normal widget used pixels outside its dashboard cell")
    if sim.design == THEMES.index("fusion"):
        start = (72 * 320 + 12) * 2
        if sim.screen()[start:start + 2] != b"\xff\xff":
            raise AssertionError("The normal Lua widget did not expand into the available dashboard area")
    sim.keys("Return")
    if not covers_display():
        raise AssertionError("An opened fullscreen widget did not draw all four display corners")
    sim.keys("hold-Escape")
    if covers_display():
        raise AssertionError("Exiting fullscreen did not restore the dashboard cell")
    for name in ("App mode", "Fullscreen layout with legacy decorations enabled"):
        sim.keys("Next")
        if not covers_display():
            raise AssertionError(f"{name} did not draw all four display corners")
    print("Widget: cell, fullscreen, return, App mode and legacy fullscreen configuration passed", flush=True)


def verify_control_monitor(sim):
    sim.focus_system_entry(3, 0)
    sim.keys("Return", "Right", "Right")
    if sim.active_tab(25, range(140, 260, 20)) != 2:
        raise AssertionError("The third cockpit view did not open")
    idle = sim.screen()

    sim.keys("Down", "Down")
    if sim.screen() != idle:
        raise AssertionError("The physical control monitor scrolls or changes page")

    def color(frame, x, y):
        start = (y * 320 + x) * 2
        return frame[start:start + 2]

    plot_top, plot_size, switch_middle, trim_y = 76, 86, 135, 179
    accent = color(idle, 122, switch_middle - 16)
    for index, field_x in enumerate((8, 162)):
        def slider_position(frame):
            points = [x for x in range(field_x + 28, field_x + 107) if color(frame, x, 43) == accent]
            if not points:
                raise AssertionError(f"S{index + 1} has no slider marker")
            return (points[0] + points[-1]) // 2

        fill = color(idle, field_x + 50, 35)
        background = color(idle, 319, 58)
        if fill == background or color(idle, field_x + 50, 58) != background:
            raise AssertionError(f"S{index + 1} has no independent upper panel with space below it")
        if abs(slider_position(idle) - (field_x + 67)) > 1:
            raise AssertionError(f"S{index + 1} is not centered on its 75-pixel track")
        for value, endpoint in ((-100, field_x + 30), (100, field_x + 104)):
            with sim.held_pot(index, value):
                adjusted = sim.screen()
                if abs(slider_position(adjusted) - endpoint) > 2:
                    raise AssertionError(f"S{index + 1} slider did not reach its expected endpoint")
                unchanged_x = 170 - field_x
                for y in range(33, 53):
                    start = (y * 320 + unchanged_x) * 2
                    if adjusted[start:start + 302] != idle[start:start + 302]:
                        raise AssertionError(f"S{index + 1} moved the opposite position indicator")
                gimbals = slice(320 * plot_top * 2, 320 * (plot_top + plot_size) * 2)
                if adjusted[gimbals] != idle[gimbals]:
                    raise AssertionError(f"S{index + 1} changed the gimbal plots")

    for x, start, end in ((32, (532, 170), (573, 151)), (202, (660, 170), (693, 143))):
        def plot(frame):
            return b"".join(frame[(y * 320 + x) * 2:(y * 320 + x + plot_size) * 2]
                            for y in range(plot_top, plot_top + plot_size))

        with sim.held_gimbal(start, end, settle=0.10):
            moving = plot(sim.screen())
            time.sleep(0.14)
            fading = plot(sim.screen())
            time.sleep(0.50)
            settled = plot(sim.screen())

        def trail_pixels(frame):
            return sum(frame[i:i + 2] != settled[i:i + 2] for i in range(0, len(frame), 2))

        if not trail_pixels(moving) > trail_pixels(fading) > 0 or settled == plot(idle):
            raise AssertionError("The gimbal did not show a tapering trail and a persistent live marker")

    rails = ([(x, trim_y) for x in range(32, 32 + plot_size)],
             [(19, y) for y in range(plot_top, plot_top + plot_size)],
             [(306, y) for y in range(plot_top, plot_top + plot_size)],
             [(x, trim_y) for x in range(202, 202 + plot_size)])
    for axis, rail in enumerate(rails):
        def marker():
            frame = sim.screen()
            pixels = [i for i, (x, y) in enumerate(rail) if color(frame, x, y) == accent]
            if not pixels:
                raise AssertionError(f"Trim {axis + 1} has no position marker")
            return (pixels[0] + pixels[-1]) // 2

        neutral = marker()
        direction = -1 if axis in (1, 2) else 1
        for positive in (True, False):
            sim.click_trim(axis, positive)
            if (marker() - neutral) * direction * (1 if positive else -1) <= 0:
                raise AssertionError(f"Trim {axis + 1} did not retain its position after one click")
            sim.click_trim(axis, not positive)
            if marker() != neutral:
                raise AssertionError(f"Trim {axis + 1} did not return to neutral")

    # Host sliders SA–SD map to four left-to-right columns on the radio.
    for switch, (host_x, column, positions) in enumerate((
            (257, 128, (0, 2)), (279, 149, (0, 1, 2)),
            (301, 170, (0, 1, 2)), (323, 191, (0, 2)))):
        name = f"S{'ABCD'[switch]}"
        host_positions = (124, 141, 155)
        starts = [(320 * (switch_middle + offset) + column - 6) * 2 for offset in (-16, 0, 16)]
        accent = idle[starts[0]:starts[0] + 2]
        middle = (320 * switch_middle + column) * 2
        has_middle = idle[middle:middle + 2] != idle[starts[1]:starts[1] + 2]
        if has_middle != (1 in positions):
            raise AssertionError(f"{name} has the wrong number of available detents")
        previous = 0
        for position in (*positions[1:], 0):
            with sim.held_gimbal((host_x, host_positions[previous]), (host_x, host_positions[position])):
                frame = sim.screen()
                active = [i for i, start in enumerate(starts) if frame[start:start + 2] == accent]
                if active != [position]:
                    raise AssertionError(f"{name} at {position}: active detents in column {column}: {active}")
            previous = position

    sim.focus_system_entry(4, 3)
    sim.keys("Return")
    first = sim.screen()
    sim.keys(*["Down"] * 10)
    scrolled = sim.screen()
    header = slice(24 * 320 * 2)
    title = b"".join(first[(y * 320 + 28) * 2:(y * 320 + 145) * 2] for y in range(4, 23))
    after_title = b"".join(scrolled[(y * 320 + 28) * 2:(y * 320 + 145) * 2] for y in range(4, 23))
    if first[header] == idle[header] or scrolled == first or title != after_title:
        raise AssertionError("Tools lost its separate scrollable logical switch monitor")
    print("Controls: upper S1/S2 sliders, both tapering trails, all four trim rails, "
          "every SA–SD detent and separate logical monitor passed", flush=True)


def verify_aux_serial_overlay(sim):
    sim.focus_system_entry(2, 4)
    sim.keys("Return")
    sim.focus_list_row(0)
    sim.keys(*["Down"] * 6)
    original = sim.screen()
    list_start = 100 * 320 * 2
    title = slice(320 * 28 * 2)
    sim.keys("Return")
    overlay = sim.screen()
    if overlay[title] != original[title] or overlay[list_start:] == original[list_start:]:
        raise AssertionError("AUX serial options did not open over Radio Hardware")
    sim.keys("Down", "Escape")
    if sim.screen() != original:
        raise AssertionError("Cancel should restore both the serial mode and its row focus")

    sim.keys("Up", "Up", "Up")
    before = sim.screen()
    footer = slice(223 * 320 * 2, None)
    sim.keys("Return")
    after = sim.screen()
    if before == after or before[footer] != after[footer]:
        raise AssertionError("The ADC jitter filter should toggle without an options overlay")
    sim.keys("Return")
    if sim.screen() != before:
        raise AssertionError("Toggling the filter twice should restore its original state")
    print("Radio Hardware: AUX choices, cancellation, and inline ADC filter passed", flush=True)


def verify_aux_gps_mode(sim, capture=lambda name: None):
    radio = sim.settings / "RADIO" / "radio.yml"

    def mode(port):
        serial = re.search(r"^serialPort:[ \t]*\n((?: +[^\n]*\n)+)", radio.read_text(), re.M)
        match = re.search(rf"^ +{port}:[ \t]*\n +mode: (\w+)", serial[1], re.M) if serial else None
        return match[1] if match else "NONE"

    def open_aux_row():
        sim.focus_system_entry(2, 4)
        sim.keys("Return")
        sim.focus_list_row(0)
        sim.keys(*["Down"] * 6)

    original, usb = mode("AUX1"), mode("VCP")
    open_aux_row()
    sim.keys("Return")
    sim.focus_list_row(0)
    sim.keys("Up")
    capture("AUX-Serial-GPS")
    sim.keys("Escape")
    if mode("AUX1") != original:
        raise AssertionError("Cancel changed the saved AUX1 mode")

    sim.keys("Return")
    sim.focus_list_row(0)
    sim.keys("Up", "Return")
    if mode("AUX1") != "GPS" or mode("VCP") != usb:
        raise AssertionError("Choosing GPS did not save it on AUX1 independently of USB")
    selected = sim.screen()
    capture("Radio-Hardware-GPS")

    sim.stop()
    sim.start()
    time.sleep(13)
    sim.keys("Escape", "Escape", "Escape")
    open_aux_row()
    # Compare the Radio Hardware fields without header indicators.
    body = slice(31 * 320 * 2, 222 * 320 * 2)
    if mode("AUX1") != "GPS" or sim.screen()[body] != selected[body]:
        raise AssertionError("The GPS selection was not restored on startup")

    sim.keys("Return")
    sim.focus_list_row(1)
    sim.keys("Return")
    if mode("AUX1") != "TELEMETRY_MIRROR":
        raise AssertionError("Telemetry Mirror is no longer available on AUX1")
    print("AUX1: GPS selectable, cancel, save, cold boot, USB independence and Telemetry Mirror passed",
          flush=True)


def verify_section_navigation(sim, capture=lambda name: None):
    header = slice(320 * 27 * 2)

    def open_model(entry):
        sim.focus_system_entry(1, entry)
        sim.keys("Return")
        return sim.screen()[header]

    setup = open_model(1)
    modes = open_model(2)
    inputs = open_model(3)
    outputs = open_model(5)
    curves = open_model(6)
    if len({setup, modes, inputs, outputs, curves}) != 5:
        raise AssertionError("The reference model destinations did not open")

    open_model(2)
    capture("flight-modes")
    sim.keys("hold-Right")
    if sim.screen()[header] != modes:
        raise AssertionError("A long press in Flight Modes was interpreted as a click")
    sim.keys("Left")
    if sim.screen()[header] != setup:
        raise AssertionError("Left from Flight Modes did not open Model Basics")
    capture("model-basics")
    sim.keys("Right")
    if sim.screen()[header] != modes:
        raise AssertionError("Right from Model Basics did not open Flight Modes")
    sim.keys("Right")
    if sim.screen()[header] != inputs:
        raise AssertionError("Right from Flight Modes did not open Inputs")
    capture("inputs")
    sim.keys("Left", "Left")
    if sim.screen()[header] != setup:
        raise AssertionError("Left did not traverse back through the model sections")

    open_model(5)
    body = slice(320 * 52 * 2, 320 * 217 * 2)
    first = sim.screen()[body]
    capture("outputs")
    sim.keys(*["Down"] * 9)
    scrolled = sim.screen()[body]
    if sim.screen()[header] != outputs or scrolled == first:
        raise AssertionError("The wheel did not scroll Outputs within its own section")
    capture("outputs-scrolled")
    sim.keys("Right")
    if sim.screen()[header] != curves:
        raise AssertionError("Right from scrolled Outputs did not open Curves")
    capture("curves")
    sim.keys("Left")
    if sim.design == THEMES.index("fusion"):
        if sim.screen()[body] != scrolled:
            raise AssertionError("Returning from Curves lost the Outputs list position")
        sim.keys("Return", "Escape")
        if sim.screen()[body] != scrolled:
            raise AssertionError("EXIT from the output editor lost the Outputs list position")
    sim.keys("Escape")
    returned = sim.screen()
    sim.keys("Return")
    if sim.screen()[header] != outputs:
        raise AssertionError("EXIT did not leave the System cursor on Outputs")
    if sim.screen() == returned:
        raise AssertionError("Outputs did not reopen from System")
    print(f"{THEMES[sim.design]}: model section order, wheel scrolling and System return passed",
          flush=True)


def set_model_library_fixture(settings):
    model = current_model(settings)
    data = re.sub(r"^checksum:[^\n]*\n", "", model.read_text(), count=1, flags=re.M)
    header = re.search(r"^header:[^\n]*\n(?: +[^\n]*\n)+", data, re.M)
    text = re.sub(r"^ +labels:[^\n]*\n", "", header[0], flags=re.M)
    model.write_text(data[:header.start()] + text + '   labels: "LibraryTest"\n' + data[header.end():])
    (settings / "MODELS" / "labels.yml").write_text('Labels:\n  "LibraryTest":\n    selected: true\nSort: 1\nModels:\n')


def verify_model_library(sim):
    count = len(list((sim.settings / "MODELS").glob("model[0-9]*.yml")))
    if count < 2:
        raise AssertionError("The library test needs at least two model files")

    def open_library():
        sim.focus_system_entry(1, 0)
        sim.keys("Return")
        sim.focus_list_row(0)

    def open_filter():
        sim.keys("hold-Right", "Down", "Down", "Return")

    open_library()
    sim.count_rows(count + 1, "Library opened with all models")
    labels = sim.settings / "MODELS" / "labels.yml"
    if "selected: true" not in labels.read_text():
        raise AssertionError("Opening the library overwrote the inherited filter")
    open_filter()
    sim.keys("Down", "Return", "Escape", "Up")
    sim.count_rows(2, "Library with explicitly selected label")
    open_filter()
    sim.keys("Return", "Escape")
    sim.focus_list_row(0)
    sim.count_rows(count + 1, "Library after clearing the filter")


def verify_model_navigation(sim, capture=lambda name: None):
    header = slice(320 * 27 * 2)
    list_and_footer = slice(28 * 320 * 2, None)
    root_pages = ("Telemetry settings", "Helicopter", "Function switches")
    sim.focus_system_entry(1, -len(root_pages))
    root_headers = {}
    for label in root_pages:
        before = sim.screen()
        sim.keys("Return")
        page_header = sim.screen()[header]
        if page_header == before[header] or page_header in root_headers.values():
            raise AssertionError(f"{label} needs its own destination in Model")
        root_headers[label] = page_header
        capture(label.lower().replace(" ", "-"))
        sim.keys("Escape")
        if sim.screen()[list_and_footer] != before[list_and_footer]:
            raise AssertionError(f"EXIT from {label} did not restore its position in Model")
        if label != root_pages[-1]:
            sim.keys("Down")

    sim.focus_system_entry(1, 0)
    sim.keys("Return")
    library = sim.screen()[header]
    sim.keys("Left")
    assert sim.screen()[header] == root_headers["Function switches"], "Model must wrap left from Models"
    sim.keys("Right")
    assert sim.screen()[header] == library, "Model must wrap right from Function switches"
    print("Model: direct pages, exact return focus and wraparound in both directions passed", flush=True)

    sim.open_setup()
    basics = sim.screen()
    radio = (sim.settings / "RADIO" / "radio.yml").read_text()
    legacy_on_press = re.search(r"(?m)^keyShortcuts:\s*\n +0:\s*\n +shortcut: MODEL_SETUP", radio)
    sim.keys("Escape", "Escape", "m" if legacy_on_press else "hold-m")
    if sim.screen()[header] != basics[header]:
        raise AssertionError("The legacy model setup shortcut did not open Model Basics")
    sim.focus_list_row(0)

    pages = ("Model image", "Labels", "Trim settings", "Timers", "Safety", "Behavior",
             "Overrides", "Switch warnings", "Pot warnings", "Internal RF", "External RF",
             "Model trainer", "USB joystick")
    headers, overview_rows = [], []

    def check_tab(index):
        assert sim.active_tab(25, range(162, 312, 20)) == min(index, 7), pages[index]

    for index, label in enumerate(pages):
        sim.keys("Down")
        overview_rows.append(sim.screen())
        sim.keys("Return")
        page_header = sim.screen()[header]
        if page_header == basics[header] or page_header in headers:
            raise AssertionError(f"{label} needs its own page in Model Basics")
        headers.append(page_header)
        check_tab(index)
        capture("basics-" + label.lower().replace(" ", "-"))
        sim.keys("Escape")
        if sim.screen() != overview_rows[-1]:
            raise AssertionError(f"EXIT from {label} did not restore its Model Basics row")

    sim.keys("Return")  # USB joystick is the final Model Basics page.
    for direction, order in (
        ("Right", range(len(pages))),
        ("Left", range(len(pages) - 2, -1, -1)),
        ("Left", (len(pages) - 1, len(pages) - 2)),
    ):
        for index in order:
            sim.keys(direction)
            for _ in range(20):
                if sim.screen()[header] == headers[index]:
                    break
                time.sleep(0.05)
            else:
                raise AssertionError(f"{direction} did not reach {pages[index]}")
            check_tab(index)

    sim.keys("Escape")
    assert sim.screen() == overview_rows[-2], "EXIT after paging must focus Model trainer"
    print("Model Basics: thirteen subpages, highlighted tabs, both page cycles and return focus passed",
          flush=True)


def verify_page_backgrounds(sim, capture=lambda name: None):
    def color(frame, x, y):
        start = 2 * (y * 320 + x)
        return frame[start:start + 2]

    def open_appearance():
        sim.focus_system_entry(3, 2)
        sim.keys("Return")
        sim.focus_list_row(0)

    def flip_mode():
        open_appearance()
        sim.keys("Down", "Return")

    open_appearance()
    initial = color(sim.screen(), 319, 140)
    palette = sim.settings / "THEMES" / "v12-palette.txt"
    saved = palette.read_text().split() if palette.exists() else []
    initial_light = len(saved) >= 5 and saved[4] == "1"

    def brightness(pixel):
        value = int.from_bytes(pixel, "little")
        red, green, blue = value >> 11, (value >> 5) & 63, value & 31
        return 6 * red + 4 * green + 2 * blue

    for mode in range(2):
        light = initial_light != bool(mode)
        menu = color(sim.screen(), 319, 140)
        if mode and initial == menu:
            raise AssertionError("Switching Dark/Light did not update the page background")

        def verify(name, expected=menu):
            frame = sim.screen()
            for y in (8, 52, 97, 140, 202, 232):
                actual = color(frame, 319, y)
                if actual != expected:
                    raise AssertionError(f"{name} row {y}: {actual.hex()} differs from background {expected.hex()}")
            capture(f"{name}-{mode}")

        verify("appearance")
        box = color(sim.screen(), 19, 140)
        if (brightness(box) - brightness(menu)) * (-1 if light else 1) <= 0:
            raise AssertionError("Appearance boxes do not reverse their brightness relative to the menu")
        sim.focus_system_entry(1, 1)
        verify("system")
        sim.keys("Return")
        sim.focus_list_row(0)
        verify("model-basics")
        sim.keys("Return")
        verify("keyboard")
        sim.keys("Escape")
        sim.open_setup("mixes")
        verify("mixer")
        sim.keys("Return")
        verify("mixer-editor")
        sim.focus_system_entry(2, 0)
        sim.keys("Return")
        verify("radio")
        sim.focus_system_entry(3, 0)
        sim.keys("Return")
        dashboard = color(sim.screen(), 319, 140)
        verify("cockpit", dashboard)
        cockpit_box = color(sim.screen(), 12, 48)
        if cockpit_box != box or (brightness(cockpit_box) - brightness(dashboard)) * (-1 if light else 1) <= 0:
            raise AssertionError("Flight boxes do not share the inverted box tone")
        sim.keys("Right")
        verify("channels", dashboard)
        sim.keys("Right")
        verify("controls", dashboard)
        flip_mode()

    if color(sim.screen(), 319, 140) != initial:
        raise AssertionError("Restoring the original color mode did not restore its background")
    print("Fusion: consistent RGB565 backgrounds across menu pages and dashboards in both modes", flush=True)


def verify_appearance_saturation(sim):
    palette = sim.settings / "THEMES" / "v12-palette.txt"

    def colors():
        frame = sim.screen()
        offsets = [2 * (y * 320 + x) for x, y in
                   ((319, 140), (19, 105), (19, 123), (19, 141), (19, 159))]
        return [frame[offset:offset + 2] for offset in offsets]

    def adjust_saturation(current):
        target = 100 if current < 50 else 0
        step = "Down" if target == 100 else "Up"
        sim.keys("Return")
        sim.turn_wheel(step, 20)
        return target

    sim.focus_system_entry(3, 2)
    sim.keys("Return")
    sim.focus_list_row(0)
    saved = [int(value) for value in palette.read_text().split()]
    if len(saved) != 15 or saved[13] != 2:
        raise AssertionError("The previous palette was not saved in the current format")
    for label, field, changed in (("Menus", 11, [True, True, False, False, False]),
                                  ("Dashboards", 8, [False, False, True, False, False]),
                                  ("Boxes", 5, [False, False, False, True, False]),
                                  ("Accent", 6, [False, False, False, False, True])):
        sim.keys(*["Down"] * 3)
        before = colors()
        saved[field] = adjust_saturation(saved[field])
        if [a != b for a, b in zip(before, colors())] != changed:
            raise AssertionError(f"{label} saturation did not update only its own color")
        sim.keys("Return")
        if [int(value) for value in palette.read_text().split()] != saved:
            raise AssertionError(f"{label} saturation did not save independently")
    print("Appearance: independent Menus, Dashboards, Boxes and Accent preview and SD save passed", flush=True)


def verify_appearance_range(sim):
    palette = sim.settings / "THEMES" / "v12-palette.txt"
    color_fields = ((10, 11, 12), (7, 8, 9), (0, 5, 2), (1, 6, 3))
    black, white = b"\x00\x00", b"\xff\xff"

    def swatches():
        frame = sim.screen()
        return [pixel(frame, 19, 105 + 18 * row) for row in range(len(color_fields))]

    def pixel(frame, x, y):
        start = 2 * (y * 320 + x)
        return frame[start:start + 2]

    def settings():
        for _ in range(20):
            values = [int(value) for value in palette.read_text().split()]
            if len(values) == 15:
                return values
            time.sleep(0.05)
        raise AssertionError("The simulator did not finish saving the palette")

    def check_preview(row, message):
        for _ in range(20):
            frame = sim.screen()
            visible = pixel(frame, 14, 75) != pixel(frame, 319, 75)
            if row is None and not visible:
                return
            if row is not None and visible and pixel(frame, 22, 83) == pixel(frame, 19, 105 + 18 * row):
                return
            time.sleep(0.05)
        raise AssertionError(message)

    def change(direction, clicks, row=0, fast=False):
        sim.keys("Return")
        check_preview(row, "Preview did not show the selected color")
        if fast:
            sim.turn_wheel(direction, clicks)
        else:
            sim.keys(*[direction] * clicks)
        check_preview(row, "Preview did not follow the live color")
        sim.keys("Return")
        check_preview(None, "Preview remained after editing")

    time.sleep(11)
    sim.keys("Escape", "Escape", "Escape")
    sim.focus_system_entry(3, 2)
    sim.keys("Return")
    time.sleep(0.25)
    initial = swatches()
    assert len(set(initial)) == 1 and initial[0] not in (black, white), initial

    # Read the gradient away from the cursor even when it is on an endpoint.
    frame = sim.screen()
    for row in range(len(color_fields)):
        y = 104 + 18 * row
        assert pixel(frame, 244, y) == black and pixel(frame, 274, y) == white

    sim.keys("Down", "Down")
    menu_hue, menu_saturation, menu_brightness = color_fields[0]
    change("Up", 1)
    assert settings()[menu_hue] == 353, "One click should change Hue by one degree"
    change("Up", 12, fast=True)
    # First two detents are 1 each, then 2 through 10, with the last also 10.
    assert settings()[menu_hue] == 287, "Fast edits should ramp up and cap at ten"

    sim.keys("Return")
    sim.turn_wheel("Down", 4)
    sim.turn_wheel("Up", 1)
    sim.keys("Return")
    assert settings()[menu_hue] == 293, "Reversing the wheel should reset the step to one"

    sim.keys("Return")
    sim.turn_wheel("Down", 4)
    time.sleep(0.25)
    sim.turn_wheel("Down", 1)
    sim.keys("Return")
    assert settings()[menu_hue] == 301, "Pausing should reset the step to one"
    print("Appearance: single clicks, the ten-step limit, direction reversal and pause passed", flush=True)

    for row, fields in enumerate(color_fields):
        for field, target in zip(fields, (359, 100, 100)):
            if field in (menu_saturation, menu_brightness):
                change("Down", 1, row)
                assert settings()[field] == 96, "One click should change the setting by one percentage point"
            change("Down", 14, row, fast=True)
            assert settings()[field] == target, (row, field, settings())
            sim.keys("Down")
    assert swatches() == [white] * len(color_fields)

    sim.keys(*["Up"] * 13, "Return")
    assert swatches() == [black] * len(color_fields)
    saved = settings()
    assert saved[4] == 1 and all(saved[b] == 0 for _, _, b in color_fields)

    sim.keys("Down")
    change("Up", 45, fast=True)
    assert settings()[10] == 0
    sim.keys("Down")
    change("Up", 20, fast=True)
    assert settings()[11] == 0
    sim.keys("Down")
    change("Down", 10, fast=True)
    gray = swatches()[0]
    assert gray not in (black, white)
    rgb565 = int.from_bytes(gray, "little")
    assert abs((rgb565 >> 11) - (rgb565 & 31)) <= 1

    print("Appearance: all four roles share one scale, show a live edit preview, and invert together", flush=True)


def verify_detail_theme(sim):
    time.sleep(8)
    sim.keys("Escape", "Escape", "Escape")
    sim.open_setup("name")
    sim.count_rows(14, "Model Basics")
    verify_section_navigation(sim)
    header = slice(320 * 28 * 2)
    sim.keys("hold-Return")
    sim.count_rows(7, "Output action menu")
    menu = sim.screen()
    sim.keys("Return")
    if sim.screen() == menu:
        raise AssertionError("Moving all trims did not ask for confirmation")
    sim.keys("Escape")
    if sim.screen() != menu:
        raise AssertionError("Canceling Move all trims did not restore the output menu")

    sim.focus_system_entry(2, 4)
    sim.keys("Return")
    hardware = sim.screen()[header]
    sim.keys("Right")
    if sim.screen()[header] == hardware:
        raise AssertionError("Right did not navigate away from Radio Hardware")
    sim.keys("Left")
    if sim.screen()[header] != hardware:
        raise AssertionError("Left did not restore Radio Hardware")

    sim.focus_system_entry(4, 5)
    sim.keys("Return")
    first = sim.screen()[header]
    titles = {first}
    for _ in range(5):
        sim.keys("Right")
        titles.add(sim.screen()[header])
    sim.keys("Right")
    if len(titles) != 6 or sim.screen()[header] != first:
        raise AssertionError("The six Diagnostics pages did not cycle with Right")
    verify_widgets(sim)
    if sim.design == THEMES.index("fusion"):
        verify_control_monitor(sim)
        verify_mixer_gaps(sim)
        verify_aux_serial_overlay(sim)
        verify_model_navigation(sim)
        verify_radio_tabs(sim)
        verify_radio_groups(sim)
        verify_radio_clock(sim)
        verify_fusion_topbar(sim)
        verify_fusion_list_layout(sim)
        verify_battery_range(sim)
        verify_page_backgrounds(sim)
        verify_appearance_saturation(sim)
        verify_dashboard_header(sim)
    print(f"{THEMES[sim.design]}: model, outputs, radio hardware, diagnostics and fullscreen passed",
          flush=True)


def verify_fusion_topbar(sim, capture=lambda name: None):
    def title_pixels(frame, width):
        return b"".join(frame[(y * 320 + 29) * 2:(y * 320 + 29 + width) * 2]
                        for y in range(4, 24))

    def icons(frame):
        # Compare each glyph with its own tab background to include antialiased edges.
        shapes = []
        for x in range(156, 312, 20):
            background = (6 * 320 + x + 14) * 2
            shapes.append(tuple(frame[start:start + 2] != frame[background:background + 2]
                                for y in range(6, 20)
                                for start in range((y * 320 + x) * 2, (y * 320 + x + 13) * 2, 2)))
        return shapes

    centers = range(162, 312, 20)

    def empty_status(frame, first, last):
        background = frame[(6 * 320 + 319) * 2:(6 * 320 + 320) * 2]
        if any(frame[(y * 320 + first) * 2:(y * 320 + last) * 2] != background * (last - first)
               for y in range(5, 23)):
            raise AssertionError("The header still reserves the title gap for a voltage or count")

    sim.open_system_tab(1)
    empty_status(sim.screen(), 92, 212)
    capture("System-Topbar")
    sim.focus_system_entry(1, 0)
    sim.keys("Return")
    empty_status(sim.screen(), 92, 152)
    capture("Model-Library-Topbar")
    sim.keys("hold-Right", "Down", "Down", "Return")
    empty_status(sim.screen(), 145, 312)
    capture("Model-Filter-Topbar")
    sim.open_setup("name")
    model_icons = icons(sim.screen())
    if not all(any(icon) for icon in model_icons) or sim.active_tab(25, centers) != 1:
        raise AssertionError("Fusion Model Basics needs the expanded strip with its own tab selected")
    sim.open_setup("mixes")
    if icons(sim.screen()) != model_icons or sim.active_tab(25, centers) != 4:
        raise AssertionError("Fusion moved or redrew its model section icons when opening the mixer")
    empty_status(sim.screen(), 92, 152)
    capture("Mixer-Topbar")
    sim.keys("Return")
    frame = sim.screen()
    above_fields = b"".join(frame[(y * 320 + 12) * 2:(y * 320 + 160) * 2] for y in range(28, 31))
    if len(set(struct.iter_unpack("<H", above_fields))) != 1:
        raise AssertionError("Fusion drew a second heading above the mixer editor fields")

    sim.focus_system_entry(2, 0)
    sim.keys("Return")
    # General always opens its own page, even after visiting Hardware directly.
    radio_icons = icons(sim.screen())
    capture("Radio-Topbar-Eight-Icons")
    general_initial = title_pixels(sim.screen(), 8)
    for tab in range(5):
        if icons(sim.screen()) != radio_icons or sim.radio_tab() != tab:
            raise AssertionError(f"Fusion moved the radio tabs or highlighted the wrong one on page {tab}")
        sim.keys("Right")
    if title_pixels(sim.screen(), 8) != general_initial:
        raise AssertionError("The Global Functions heading does not use the same bold G as General")
    sim.open_setup("gvars")
    if title_pixels(sim.screen(), 8) != general_initial:
        raise AssertionError("The Global Variables heading does not use the same bold G as General")

    sim.focus_system_entry(2, 7)
    sim.keys("Return")
    radio_controls_title = title_pixels(sim.screen(), 102)
    sim.focus_system_entry(3, 0)
    sim.keys("Return", "Right", "Right")
    if title_pixels(sim.screen(), 102) != radio_controls_title:
        raise AssertionError("The compact Radio Controls heading should read CONTROLS in bold")
    print("Fusion: eight icons, bold headings, clean title gaps and single mixer editor heading passed", flush=True)


def verify_fusion_list_layout(sim):
    sim.open_setup("name")
    first = sim.screen()

    def color(frame, x, y):
        offset = (y * 320 + x) * 2
        return frame[offset:offset + 2]

    accent = color(first, 8, 33)
    sim.keys(*["Down"] * 9)
    tenth = sim.screen()
    if color(tenth, 8, 222) != accent or color(tenth, 8, 33) == accent:
        raise AssertionError("The tenth item of Model Basics was not reachable on the first screen")
    sim.keys("Down")
    scrolled = sim.screen()
    body = slice(31 * 320 * 2, 50 * 320 * 2)
    if scrolled[body] == tenth[body]:
        raise AssertionError("The list did not scroll after the tenth row")

    print("Fusion: the tenth row fits and the wheel scrolls through the remaining rows", flush=True)


def verify_navigation_icons(sim, capture=lambda name: None):
    # Crop the 13 × 14 symbol itself, excluding text, focus borders and arrows.
    positions = (
        (19, 73, 21), (17, 80, 19), (19, 81, 19), (18, 80, 19),
        (19, 61, 22), (21, 56, 23), (97, 46, 24), (16, 35, 21),
    )
    x, top, step = positions[sim.design]

    def symbols(frame, count):
        signatures = []
        for row in range(count):
            bits = []
            for y in range(top + step * row, top + step * row + 14):
                start = 2 * (y * 320 + x)
                for pixel, in struct.iter_unpack("<H", frame[start:start + 26]):
                    bits.append((pixel >> 11) >= 13 and ((pixel >> 5) & 63) >= 15)
            if sum(bits) < 7 or sum(bits) > 85:
                raise AssertionError(f"{THEMES[sim.design]}: no distinct icon in row {row + 1}")
            signatures.append(tuple(bits))
        return signatures

    counts = (
        ("favorites", 3, 3), ("model", 7, 7), ("radio", 7, 7),
        ("screens", 6, 4), ("tools", 7, 7),
    )
    for tab, (name, count, distinct) in enumerate(counts):
        sim.open_system_tab(tab)
        frame = sim.screen()
        icons = symbols(frame, count)
        if len(set(icons)) != distinct:
            raise AssertionError(f"{THEMES[sim.design]}: {name} has {len(set(icons))} different icons, expected {distinct}")
        capture(name)

    def focused_icon(tab, row):
        sim.focus_system_entry(tab, row)
        return symbols(sim.screen(), row + 1)[row]

    if focused_icon(0, 0) != focused_icon(1, 4):
        raise AssertionError("A mixer favorite must reuse the model menu's mixer icon")
    if focused_icon(0, 1) != focused_icon(2, 4):
        raise AssertionError("A hardware favorite must reuse the radio menu's hardware icon")

    sim.open_system_tab(0)
    sim.keys("Down", "Return")
    capture("edit-favorites")
    sim.keys("hold-Return")
    capture("choose-destination")
    sim.keys("Escape", "Escape")
    sim.focus_system_entry(1, 1)
    capture("model-menu")
    sim.keys("Return")
    capture("model-basics")
    sim.open_system_tab(3)
    sim.keys("Down", "Return")
    capture("custom-screens")
    sim.keys("Down", "Return")
    capture("screen-setup")
    sim.focus_system_entry(2, 7)
    sim.keys("Return")
    capture("radio-controls")
    sim.open_system_tab(4)
    sim.keys(*["Down"] * 6, "Return")
    capture("device-tools")
    print(f"{THEMES[sim.design]}: 30 icon rows in five System tabs and two reused favorites passed",
          flush=True)


def verify_battery_range(sim):
    radio = sim.settings / "RADIO" / "radio.yml"

    def limits():
        return tuple(int(re.search(rf"^{key}: *(\d+)", radio.read_text(), re.M)[1])
                     for key in ("vBatMin", "vBatMax"))

    minimum, maximum = limits()
    if not 30 <= minimum < maximum - 1 or not 60 <= maximum < 160:
        raise AssertionError("The test radio needs a valid and adjustable battery range")

    sim.focus_system_entry(2, 4)
    sim.keys("Return")
    sim.focus_list_row(0)
    y = 31 if sim.design == THEMES.index("fusion") else 52
    card = slice(y * 320 * 2, (y + 40) * 320 * 2)
    panel = sim.screen()[card]
    sim.keys("Down")
    if sim.screen()[card] == panel:
        raise AssertionError("The battery card did not show focus moving from minimum to maximum")
    sim.keys("Up", "Return", "Down", "Escape")
    if limits() != (minimum, maximum):
        raise AssertionError("Canceling the battery minimum edit changed persisted settings")
    sim.keys("Return", "Down", "Return", "Down", "Return", "Down", "Return")
    if limits() != (minimum + 1, maximum + 1):
        raise AssertionError("The two battery endpoints did not save independently")
    if maximum <= 130:
        sim.keys("Up", "Return", *["Down"] * (maximum - minimum + 1), "Return")
        if limits() != (maximum, maximum + 1):
            raise AssertionError("The battery minimum could cross the maximum")
    print("Battery range: endpoint focus, cancel, saving and boundary passed", flush=True)


def verify_response_editor(sim, model, item, key, weight_row):
    fusion = sim.design == THEMES.index("fusion")
    visible = 9 if fusion else 8
    def plot():
        frame = sim.screen()
        return b"".join(frame[(y * 320 + 209) * 2:(y * 320 + 305) * 2]
                        for y in range(74, 144))

    def first_row():
        frame = sim.screen()
        top = 33 if fusion else 54
        return b"".join(frame[(y * 320 + 18) * 2:(y * 320 + 193) * 2]
                        for y in range(top, top + 15))

    original = yaml_entries(model, key)
    sim.open_setup(item)
    sim.keys("Return")
    header = sim.screen()[:320 * 26 * 2]
    sim.keys("Down")
    top_row = first_row()
    sim.keys(*["Down"] * (visible - 2))
    if first_row() != top_row:
        raise AssertionError(f"{item}: selecting the bottom row scrolled the first row out of view")
    sim.keys(*["Up"] * (visible - 1))
    original_plot = plot()
    original_editor = sim.screen()
    sim.keys("Right", "Left")
    if sim.screen() != original_editor:
        raise AssertionError(f"{item}: horizontal navigation changed the editor's scroll or selection")
    sim.keys(*["Down"] * visible)
    if first_row() == top_row or sim.screen()[:320 * 26 * 2] != header:
        raise AssertionError(f"{item}: the wheel did not scroll within the editor")
    if plot() != original_plot:
        raise AssertionError(f"{item}: the sidebar plot changed while scrolling through the settings")
    sim.keys(*["Up"] * visible)
    sim.keys(*["Down"] * weight_row)
    before = plot()
    sim.keys("Return", *["Up"] * 16)
    if plot() == before:
        raise AssertionError(f"{item}: the response plot did not follow the draft weight")
    sim.keys("Escape")
    if plot() != before or yaml_entries(model, key) != original:
        raise AssertionError(f"{item}: canceling a weight edit did not restore the line and plot")
    print(f"{item}: {visible} visible rows, persistent sidebar, response preview and cancel passed", flush=True)


def exercise(sim):
    time.sleep(7)
    sim.keys("Escape", "Escape", "Escape")
    verify_system_navigation(sim)
    verify_radio_tabs(sim)
    verify_diagnostics(sim)
    active = current_model(sim.settings)
    sim.open_setup("name")
    sim.count_rows(14, "Model Basics")
    verify_keyboard(sim, active)
    verify_widgets(sim)
    verify_battery_range(sim)
    verify_section_navigation(sim)
    sim.keys("hold-Return")
    sim.count_rows(7, "Output action menu")
    menu = sim.screen()
    sim.keys("Return")
    if sim.screen() == menu:
        raise AssertionError("Moving all trims did not ask for confirmation")
    sim.keys("Escape")
    if sim.screen() != menu:
        raise AssertionError("Canceling Move all trims did not restore the output menu")
    verify_response_editor(sim, active, "mixes", "mixData", 3)
    verify_response_editor(sim, active, "inputs", "expoData", 4)
    verify_list_edit(sim, active, "mixData", "mixes", 9)
    verify_list_edit(sim, active, "expoData", "inputs", 6)
    sim.open_setup("gvars")
    sim.keys("hold-Return")
    sim.count_rows(3, "Global variable action menu")
    sim.open_setup("telemetry")
    original = sensor_count(active)
    # Create one sensor and leave its editor with focus on the new sensor.
    sim.keys("Down", "Return", "Escape")
    created = sensor_count(active)
    if created != original + 1:
        raise AssertionError(f"Creating a sensor should add one entry ({original} → {created})")
    sim.keys(*["Down"] * (created + 1), "Return", "Escape")
    if sensor_count(active) != created:
        raise AssertionError("Canceling Delete all sensors changed the model")
    sim.keys("Return", "Down", "Return")
    if sensor_count(active):
        raise AssertionError("Delete all sensors still left sensors in the model")
    print(f"Telemetry sensors: cancel preserved {created}, confirm removed all", flush=True)


def verify_layout_upgrade(binary, root, settings):
    layout_directory = settings / "THEMES"
    layout_directory.mkdir(exist_ok=True)
    slots = [layout_directory / f"v12-design-{name}.txt" for name in ("a", "b")]
    for slot in slots:
        slot.unlink(missing_ok=True)

    native = THEMES.index("native")
    fusion = THEMES.index("fusion")
    library_views = 1 << (fusion * 2)

    def boot(expected_theme, choose_native=False):
        sim = Simulator(binary, root, settings)
        sim.design = expected_theme
        try:
            sim.start()
            time.sleep(8)
            sim.keys("Escape", "Escape", "Escape")
            sim.open_system_tab(3)
            if choose_native:
                sim.focus_list_row(2)
                sim.keys("Return", "Return")
                sim.keys(*["Up"] * fusion, "Return")
        finally:
            sim.stop()

    boot(fusion)
    if any(slot.exists() for slot in slots):
        raise AssertionError("Starting Fusion created a layout file before the user chose one")
    print("Default layout: Fusion opened without any layout files", flush=True)

    slots[0].write_text(layout_record(THEMES.index("rail"), generation=8, version=1))
    slots[1].write_text(layout_record(native, generation=9, library_views=library_views, version=2))
    boot(fusion, choose_native=True)
    if slots[0].read_text() != layout_record(native, generation=10, library_views=library_views):
        raise AssertionError("Legacy upgrade did not retain the library preference on saving Native")
    print("Layout upgrade: Fusion opened on a legacy SD card and kept its library preference", flush=True)

    boot(native)
    print("Layout persistence: cold boot restored the explicitly chosen Native layout", flush=True)


def verify_designs(sim):
    time.sleep(8)
    sim.keys("Escape", "Escape", "Escape")
    saved_layouts = sim.settings / "THEMES"
    headers = set()
    cockpits = set()
    current_name = None
    expected_views = 0
    for design in range(1, len(THEMES)):
        sim.focus_system_entry(3, 2)
        sim.keys("Return", "Return", "Down", "Return")
        records = [path.read_text().split() for path in saved_layouts.glob("v12-design-?.txt")]
        latest = max(records, key=lambda words: int(words[1]))
        if latest[0] != "V12D3" or int(latest[2]) != design:
            raise AssertionError(f"Expected theme {design} to be stored on the SD card, got {latest}")
        if int(latest[3]) != expected_views:
            raise AssertionError("Changing the layout changed another theme's library preference")
        sim.design = design
        sim.keys("Escape")
        header = sim.screen()[:29 * 320 * 2]
        headers.add(header)
        if sim.system_tab() != 3:
            raise AssertionError("Returning from Appearance lost the Screens tab")
        sim.keys("Right")
        if sim.system_tab() != 4:
            raise AssertionError("Right did not move to the next System tab")
        sim.keys("Escape")
        cockpits.add(sim.screen()[53 * 320 * 2:219 * 320 * 2])

        sim.focus_system_entry(2, 0)
        sim.keys("Return")
        radio_header = sim.screen()[:76 * 320 * 2]
        sim.keys("Right")
        if sim.screen()[:76 * 320 * 2] == radio_header:
            raise AssertionError(f"Theme {design}: Radio Setup did not change pages")
        sim.keys("Left")
        if sim.screen()[:76 * 320 * 2] != radio_header:
            raise AssertionError(f"Theme {design}: Radio Setup did not restore its first page")
        sim.keys("Left")
        if sim.screen()[:76 * 320 * 2] == radio_header:
            raise AssertionError(f"Theme {design}: Radio did not wrap from General to Firmware")
        sim.keys("Escape", "Escape")

        sim.open_setup("mixes")
        sim.keys("Return", "Down", "Down", "Down")
        # Exclude labels and page tabs. Only the transfer graph should react here.
        def chart():
            frame = sim.screen()
            return b"".join(frame[(y * 320 + 178) * 2:(y * 320 + 309) * 2]
                            for y in range(81, 146))

        initial = chart()
        sim.keys("Return", *["Down"] * 8)
        if chart() == initial:
            raise AssertionError(f"Theme {design}: editing mixer weight did not update the plot")
        sim.keys("Escape")
        if chart() != initial:
            raise AssertionError(f"Theme {design}: canceling mixer weight did not restore the plot")

        sim.focus_system_entry(1, 0)
        sim.keys("Return")
        library = sim.screen()
        sim.keys("hold-Next", "Return")
        if sim.screen() == library:
            raise AssertionError(f"Theme {design}: the table/grid toggle did not change the view")
        records = [path.read_text().split() for path in saved_layouts.glob("v12-design-?.txt")]
        latest = max(records, key=lambda words: int(words[1]))
        expected_views |= (1 if THEMES[design] in ("atlas", "stack", "fusion") else 2) << (2 * design)
        if int(latest[3]) != expected_views:
            raise AssertionError(f"Theme {design}: table/grid choice was not stored independently")
        if current_name is None:
            current_name = current_model(sim.settings)
        elif current_model(sim.settings) != current_name:
            raise AssertionError("Browsing the new layouts unexpectedly loaded a different model")
        print(f"Theme {design}: saved, wheel navigation, live graph, undo and library toggle passed",
              flush=True)
    if len(cockpits) != len(THEMES) - 1 or len(headers) < 4:
        raise AssertionError("The design backgrounds did not render distinctly")
    verify_keyboard(sim, current_name)
    verify_list_edit(sim, current_name, "mixData", "mixes", 9)

    def cockpit_layout():
        frame = sim.screen()
        # Compare the instrument borders. A running timer changes the digits during restart.
        return b"".join(frame[(y * 320 + x) * 2:(y * 320 + x + 3) * 2]
                        for y in range(35, 155) for x in (8, 104, 263))

    sim.keys("s", "Escape")
    last_layout = cockpit_layout()
    sim.stop()
    sim.start()
    time.sleep(8)
    sim.keys("Escape", "Escape", "Escape")
    if cockpit_layout() != last_layout:
        raise AssertionError(f"Cold boot did not restore the last saved {THEMES[sim.design]} layout")
    print(f"Layout persistence: cold boot restored {THEMES[sim.design]}", flush=True)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--simulator", type=Path, default=Path("build/native-ui/simu"))
    parser.add_argument("--settings", type=Path, required=True,
                        help="read-only seed copied for the test, with a working radio and a model containing inputs and mixes")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--aux-gps", action="store_true", help="verify the V12 AUX GPS menu and persistence")
    modes.add_argument("--list-wrap", action="store_true", help="verify both wheel wrap directions across the V12 UI")
    modes.add_argument("--curve-editor", action="store_true", help="verify formula curves and dashboard SYS navigation")
    modes.add_argument("--color-picker", action="store_true", help="verify the visual switch color picker and its saved values")
    modes.add_argument("--model-library", action="store_true", help="verify the model library on an SD card with a saved filter")
    modes.add_argument("--model-navigation", action="store_true", help="verify the Model and Model Basics page cycles")
    modes.add_argument("--flight-gvars", action="store_true", help="verify global variable editing from a flight mode")
    modes.add_argument("--trim-latch", action="store_true", help="verify the latching trim mode and its switch outputs")
    modes.add_argument("--control-selection", action="store_true", help="verify hardware selection in Source and Switch pickers")
    modes.add_argument("--parity-routes", action="store_true", help="verify the restored Stock parity controls")
    modes.add_argument("--radio-clock", action="store_true", help="verify the calendar and clock popup")
    modes.add_argument("--appearance-range", action="store_true", help="verify full Appearance color ranges")
    modes.add_argument("--mixer-preview", action="store_true", help="verify the Fusion mixer list and preview")
    modes.add_argument("--mixer-group", action="store_true", help="verify the live sum of grouped mixer lines")
    modes.add_argument("--channel-readouts", action="store_true", help="verify pulse widths on Outputs, Channels and Mixer")
    modes.add_argument("--flight-batteries", action="store_true", help="verify independent flight and radio battery readings")
    modes.add_argument("--flight-attitude", action="store_true", help="verify the live artificial horizon")
    modes.add_argument("--splash-picker", action="store_true", help="verify SD image selection and boot display")
    modes.add_argument("--designs", action="store_true", help="exercise the alternative layout paths")
    modes.add_argument("--layout-upgrade", action="store_true", help="verify the default layout and SD card migration")
    modes.add_argument("--detail-theme", choices=THEMES, help="verify themed secondary routes")
    modes.add_argument("--navigation-theme", choices=THEMES, help="verify and compare navigation icons")
    args = parser.parse_args()
    with TemporaryDirectory(prefix="v12-ui-test-") as directory:
        root = Path(directory)
        settings = root / "settings"
        shutil.copytree(args.settings, settings)
        set_system_fixture(settings)
        set_widget_fixture(settings)
        binary = args.simulator.resolve()
        if args.layout_upgrade:
            verify_layout_upgrade(binary, root, settings)
            return
        sim = Simulator(binary, root, settings)
        fusion_test = (args.appearance_range or args.radio_clock or args.model_navigation or args.model_library or
                       args.mixer_preview or args.mixer_group or args.channel_readouts or
                       args.flight_batteries or args.flight_attitude or
                       args.splash_picker or
                       args.color_picker or args.curve_editor or args.aux_gps or args.list_wrap or
                       args.flight_gvars or args.parity_routes or args.trim_latch or args.control_selection)
        theme = "fusion" if fusion_test else args.detail_theme or args.navigation_theme or "native"
        sim.design = THEMES.index(theme)
        select_theme(settings, sim.design)
        if args.color_picker:
            set_color_picker_fixture(settings)
        if args.curve_editor:
            set_curve_fixture(settings)
        if args.flight_gvars:
            set_flight_gvars_fixture(settings)
        if args.trim_latch:
            set_trim_latch_fixture(settings)
        if args.control_selection:
            set_control_selection_fixture(settings)
        if args.parity_routes:
            set_parity_routes_fixture(settings)
        if args.model_library:
            set_model_library_fixture(settings)
        if args.mixer_preview:
            set_mixer_preview_fixture(settings)
        if args.mixer_group:
            set_mixer_group_fixture(settings)
        if args.channel_readouts:
            set_channel_readouts_fixture(settings)
        if args.flight_batteries:
            set_flight_batteries_fixture(settings)
        if args.flight_attitude:
            set_flight_attitude_fixture(settings)
        if args.splash_picker:
            set_splash_fixture(settings)
        if args.appearance_range:
            (settings / "THEMES" / "v12-palette.txt").write_text(
                "354 354 95 95 0 95 95 354 95 95 354 95 95 2\n"
            )
        try:
            sim.start()
            if args.list_wrap:
                time.sleep(13)
                sim.keys("Escape", "Escape", "Escape")
                verify_list_wrap(sim)
            elif args.appearance_range:
                verify_appearance_range(sim)
            elif args.aux_gps:
                time.sleep(13)
                sim.keys("Escape", "Escape", "Escape")
                verify_aux_gps_mode(sim)
            elif args.curve_editor:
                time.sleep(13)
                sim.keys("Escape", "Escape", "Escape")
                verify_dashboard_sys(sim)
                verify_curve_editor(sim)
            elif args.color_picker:
                time.sleep(13)
                sim.keys("Escape", "Escape", "Escape")
                time.sleep(1)
                verify_color_picker(sim)
            elif args.splash_picker:
                verify_splash_picker(sim)
            elif args.mixer_preview:
                time.sleep(11)
                sim.keys("Escape", "Escape", "Escape")
                verify_fusion_mixer_preview(sim)
            elif args.mixer_group:
                time.sleep(11)
                sim.keys("Escape", "Escape", "Escape")
                verify_fusion_mixer_group(sim)
            elif args.channel_readouts:
                time.sleep(13)
                sim.keys("Escape", "Escape", "Escape")
                verify_channel_readouts(sim)
            elif args.flight_batteries:
                time.sleep(13)
                sim.keys("Escape", "Escape", "Escape")
                verify_flight_batteries(sim)
            elif args.flight_attitude:
                time.sleep(13)
                sim.keys("Escape", "Escape", "Escape")
                verify_flight_attitude(sim)
            elif args.model_library:
                time.sleep(13)
                sim.keys("Escape", "Escape", "Escape")
                verify_model_library(sim)
            elif args.model_navigation:
                time.sleep(11)
                sim.keys("Escape", "Escape", "Escape")
                verify_section_navigation(sim)
                verify_model_navigation(sim)
            elif args.flight_gvars or args.parity_routes:
                time.sleep(11)
                sim.keys("Escape", "Escape", "Escape")
                if args.parity_routes:
                    verify_parity_routes(sim)
                else:
                    verify_flight_gvars(sim)
            elif args.trim_latch:
                time.sleep(11)
                sim.keys("Escape", "Escape", "Escape")
                verify_trim_latch(sim)
            elif args.control_selection:
                time.sleep(11)
                sim.keys("Escape", "Escape", "Escape")
                verify_control_selection(sim)
            elif args.radio_clock:
                time.sleep(8)
                sim.keys("Escape", "Escape", "Escape")
                verify_radio_clock(sim)
            elif args.navigation_theme:
                time.sleep(11)
                sim.keys("Escape", "Escape", "Escape")
                verify_navigation_icons(sim)
            elif args.detail_theme:
                verify_detail_theme(sim)
            elif args.designs:
                verify_designs(sim)
            else:
                exercise(sim)
        except Exception:
            log = root / "simulator.log"
            if log.exists():
                print(log.read_text(errors="replace")[-2400:])
            raise
        finally:
            sim.stop()


if __name__ == "__main__":
    main()
