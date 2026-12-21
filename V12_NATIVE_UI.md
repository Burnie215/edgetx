# HelloRadio V12 native UI

The V12 interface uses a 320 × 240 display and the 5D wheel. Its visual
composition draws from BF Settings Vector, Pulse and Rates. Compact rows,
aligned data columns, clipped cards, custom glyphs and consistent wheel focus
carry the design across screens.

## Architecture

- `ui_components.{h,cpp}` owns the native palette, painter, list cursor
  and image cache. `ListMetrics` defines the eight-row editor layout.
- `native_ui_keyboard.cpp` hosts the EdgeTX keyboard widget over the
  originating page. It uses the original key maps and text editing
  callbacks. The current layout supplies the keyboard colors. Values
  are committed through the existing V12 editors.
- `native_ui.{h,cpp}` owns navigation and editor state. `native_ui_draw.cpp`
  composes the active layout's detail controls. The trainer, receiver,
  USB, file browser and widget editors use the same drawing entry point.
- `native_ui_navigation.cpp` uses the existing shortcut destinations for
  the System tabs and remembers the selection and scroll offset on each tab.
  Each destination carries its icon alongside its label. The System lists,
  favorites, shortcut picker and themed layouts draw those same symbols.
- `settings_fields.{h,cpp}` defines reusable setting descriptors. The model
  and radio adapters read and write the standard EdgeTX fields and call
  the existing firmware services.
- `native_modal.{h,cpp}` owns alerts, confirmations, progress and document
  reading. The existing preflight checks and shutdown code remain the sources
  of their conditions and actions.
- The Lua host displays selected user scripts through the existing Lua API.
  The native dashboard renders its own built-in widgets and reads existing
  layout and widget configuration.

## Interface layouts

Open System → Screens → Appearance → Interface layout. Fusion is the
default on a new SD card and when opening a card with an older layout
record. A layout chosen on this firmware is saved and restored on
subsequent boots. Each alternative layout has its
own header, System pages, mixer list and editor, model table, and image
grid. The original EdgeTX text keyboard takes its colors from the
selected layout. All layouts read the same EdgeTX model and setup
fields and use the same wheel actions.

| Layout | Cockpit |
|---|---|
| Orbit | Round timer, link and battery instruments |
| Vector | Live horizon, altitude tape and status strip |
| Pulse | Dot-matrix timer and recent link readings |
| Atlas | GPS breadcrumb trail, distance scale and live readings |
| Stack | Speed and altitude scales, timer band and cell data |
| Rail | Side status column and altitude history |
| Fusion | Dot-matrix timer, artificial horizon, altitude strip, flight battery and GPS |

Fusion follows the comparison selections. It combines Rail's compact header
and forms with Stack's full-width lists and split mixer editor. The mixer
list uses the full width for channel mappings and shows the live curve in
the editor. The library starts in table view and also offers a 12-card grid.
Its cockpit brings together the Vector horizon, altitude strip and GPS readout
with the Pulse timer and a dedicated link card. The battery card displays the
average flight cell voltage and transmitter battery side by side, with the
remaining charge when available.

Fusion draws its topbar through the same component on the main pages, editors,
setup screens and diagnostics. Lists and compact tables use the available
height for up to ten rows. Inputs and Mixer show up to nine rows and leave space
between them for the insertion marker. A narrow scroll indicator marks the
visible part of long lists. Messages and clipped values appear on demand.
Choice overlays show up to seven rows and shrink for shorter lists.

`design_atlas`, `design_orbit`, `design_pulse`, `design_rail`,
`design_stack` and `design_vector` compose the main pages.
`native_ui_designs` supplies live data, selection, editing state and
available actions. `design_details` defines each layout's forms, page
tabs, action prompts, instruments and preview frames. Its drawing
entry point carries the active layout through all secondary native
screens. Orbit uses inset fields and rounded frames, Vector uses
angled frames and right-aligned instrument readings, Pulse uses open
brackets with readings above their labels, Atlas uses ruled columns,
Stack uses horizontal bands and Rail uses a leading focus column.
`design_cockpit` reads telemetry and keeps up to 64 samples in memory.
Atlas uses the first received GPS position for the current model in
that session as the origin.

Preflight, progress and power surfaces use the active layout. The
dashboard uses the full physical display for fullscreen zones and
Lua apps. User splash images, widget and Lua drawing coordinates are
preserved.

Orbit shows eight model cards. Vector, Pulse and Rail show twelve.
Atlas and Stack open their tables by default and show the selected
line's live transfer curve in the mixer list. The chosen model-library
view is saved per layout in alternating slots under `/THEMES`. Existing
library view preferences are read on upgrade. Surface and accent hues are adjustable
in Appearance.

The implementation lives in `radio/src/gui/colorlcd/v12/`. The upstream
call sites are guarded with `V12_NATIVE_UI`. To carry the branch forward,
rebase onto the intended EdgeTX commit, review changes to those call sites
and backend APIs, then rebuild and run the checks in
[V12_FUNCTION_PARITY.md](V12_FUNCTION_PARITY.md).

## Controls

- Short and long presses of `SYS`, `MDL` and `TELE` use the saved
  EdgeTX assignments. Change them under System → Radio → Key shortcuts.
  Defaults can be restored from that page.
- By default, a short press of `SYS` opens System. Favorites, Model, Radio,
  Screens and Tools share the same screen. Press left or right to switch tabs
  and rotate to select an item in the tab's list. Returning from a destination
  restores the tab, selection and scroll offset.
- Radio opens General, Audio, Display, Warnings and Hardware directly.
  Date and time opens from General. Rotate to scroll the active list.
  Finish or cancel an edit before changing pages. Exit returns to the
  corresponding Radio entry. The existing Radio Setup shortcut opens General.
- Rotate to select an item or adjust a value. `ENTER` opens or applies it.
  `EXIT` goes back and cancels in-progress edits where offered.
- Short left and right clicks cycle between neighboring pages in System
  order. The last page wraps to the first, and the first wraps to the last.
  In Model, Function switches wraps to Model library. Model Basics, Flight
  Modes, Inputs, Mixes and Outputs follow one another. The icons above the
  content mark the active page. Rotate the wheel to scroll rows on that page.
  Cockpit and Diagnostics have their own view tabs. From System → Radio,
  left and right cycle through its ten destinations. EXIT returns to the
  current destination's row.
  Fusion restores the selected row and scroll position of a model section
  during the current session.
- The third cockpit view, Controls, shows both gimbals, physical switches
  SA–SD, function buttons SW1–SW6, pots and all four trim rails on one screen.
  The switch columns read SA, SB, SC and SD from left to right. The active
  position is highlighted. SA and SD show two positions, while SB and SC show
  three. Each trim rail shows the effective value and position for the
  current flight mode. End ticks light up on a press.
  Gimbal readings show calibrated inputs before model and trainer processing.
  A translucent trail fades after about half a second. The Channels monitor
  uses a 20 ms refresh timer for its live meters while its page is visible.
  The function button outline tracks the physical press, and its fill shows the
  model state. The logical switch monitor is available under System → Tools.
- Radio Trainer shows all four stick mappings and incoming channel levels on
  one page, with center calibration and the PPM multiplier where available.
- Logical Switches shows the condition, AND gate, delay, duration and live
  result per row. Special and Global Functions show the trigger, function,
  parameters and current state. Multi-option settings open a list over the
  current page. Switches with an on/off state stay on the page.
- In the EdgeTX QWERTY keyboard left and right move between rows. Hold either
  direction to move the text cursor. Rotate to select a key, press
  `ENTER` to type and hold `ENTER` to save. Press `SYS` to cycle through
  lowercase, uppercase and symbols, or `MDL` to delete a character.
  Press `EXIT` to discard the draft. In the timer start editor left or right
  selects hours, minutes or seconds.
- Hold left or right in the library for view, sort and filter
  options. The grid preserves the aspect ratio and alpha of model images.
- Hold `ENTER` for context actions on supported lists and for cockpit or
  dashboard setup. In text entry it saves the value. On a dashboard with
  a Lua widget, `ENTER` opens its app. Hold `EXIT` to leave the app.
  Use Favorites in Cockpit Actions to pin pages or Lua tools.
- Appearance uses the same range for Menus, Dashboards, Boxes and Accent.
  Hue runs from 0 to 359 degrees. Saturation and brightness run from 0 to
  100 percent. Brightness is HSL lightness, with black at 0 and white at 100.
  A wheel click changes the value by one degree or one percentage point.
  Turning quickly in one direction gradually raises the step to ten. Pausing
  or reversing direction restores single steps.
  Switching Dark or Light mirrors the four brightness values. The saved
  palette in `/THEMES/v12-palette.txt` records this scale. Older palettes are
  converted to approximate their previous appearance.
- SD themes in Appearance opens the EdgeTX theme library. Activate a theme
  to load its stock color table and import the corresponding four Fusion
  colors. Dark and Light still control Fusion's tone ordering. Edit or
  duplicate a theme to change its metadata and individual RGB or HSV colors,
  then select Save to SD. The built-in theme cannot be edited or deleted.
- Screens → Custom screens → Top bar lets you change each zone's width.
  Expanding a zone may hide following zones. Their widgets reappear when
  the width makes room for them again.
- Radio → General → Date and time opens a monthly calendar and a 24-hour
  time picker over General. Turn the wheel to change the focused value.
  Use left and right to move between fields or ENTER to advance in order.
  Select Set date & time to apply the complete draft. EXIT cancels.
- Radio → Hardware selects the internal RF type and antenna mode. Use the
  internal module page for a model-specific antenna when the radio is set
  to Per model. The same radio PPM units setting formats monitor, output
  and failsafe values.
- A Lua widget opened with `ENTER` fills the display. Hold `EXIT` to return
  to its original cell. The App mode and Full screen layouts always use the
  complete display, including when a saved layout has decoration settings.
- Model Basics contains name, image, labels, trims, timers, safety, behavior,
  overrides, preflight warnings, both RF modules, Model Trainer and USB Joystick
  on supported hardware. Open a row to enter its page. Left and right then
  cycle through the Model Basics pages, with the active icon highlighted.
  EXIT takes you back to that page's row in Model Basics. Press ENTER on the name row to
  edit it with the keyboard. Existing Model Setup shortcuts and favorites
  open Model Basics.
- Hold `ENTER` on an input or mix to open its actions over the list. Move,
  Copy, Duplicate and Insert show the insertion gaps and empty channels
  directly in that list. Rotate to move through the gaps and channels. Left and
  right move the gap within the selected channel. Press `ENTER` to apply
  or `EXIT` to cancel.
- A bracket groups rows mapped to the same output in the Fusion mixer.
  The first visible row of each group shows the channel and mapping count.
- The battery range card shows the configured limits, warning threshold and
  live voltage together. In Hardware the two limits remain independently
  selectable. Diagnostics shows the same scale with read-only values.
- Output tables use a centered live bar alongside the numerical value. The
  channel monitor adds a marker for the mixer value on the same scale.

## Visual review

Replaying a simulator route with the same fixture captures each screen
at its native 320 × 240 pixels. Run the existing simulator checks with
`tools/v12_ui_sim_test.py --settings /path/to/settings`. The same script
with `--designs` exercises the alternative layouts and their controls.
`--detail-theme orbit` exercises the Orbit model forms, output
actions, hardware, diagnostics and fullscreen paths. Use any other
layout name to repeat those checks in it.
`--navigation-theme orbit` checks the icons on all five System tabs and
verifies that favorites reuse the icons of their original destinations.

| Area reviewed | Visual information |
|---|---|
| Startup, shutdown and preflight | Warning prompts and progress, plus live and expected switch and pot positions on their setup pages |
| System, shortcuts and model library | Icon tabs, shortcut labels, model images in image grids, and model metadata in the table |
| Model basics and timers | Timer cards with mode, running time, countdown progress and alert marks, plus trim, safety and override settings |
| Inputs, mixes and outputs | Channel grouping, placement markers, live channel bars and a travel scale with configured endpoints in the output editor |
| Flight modes, global variables and curves | Active flight mode and switch in the list, numeric global values by phase, and sampled curve previews in both the list and editor |
| Logical switches and special functions | Live logic state in the switch list, function names and assigned switches in their editors |
| RF, telemetry and receivers | Live failsafe comparisons, receiver alarm marks, sensor freshness and observed ranges, individual cell voltages and pack spread |
| Radio settings, trainer and calibration | Radio icon tabs, battery thresholds, live trainer and calibration values, and physical control positions in the control list |
| Custom screens and widgets | Layout diagrams in the list and picker, assigned widget regions and selected zone dimensions in setup |
| Files, scripts, diagnostics and tools | File type icons and sizes, image or text previews, battery diagnostics, spectrum plot and tool status |

The Input and Mix editors show the static response of the selected line
and the live readings from its source and destination. They use the same
curve evaluation and weight/offset arithmetic as the mixer. Their previews
and the flight-mode trim and transition preview sit beside the eight-row
settings list. Sensor and timer editors use the same eight-row layout.
Long focused settings can also be read under the title. The logic editor
places its diagram above six rows.
Flight trim and GVar editors show the value that results from phase links.

Use the same initialized radio settings for both captures. The capture tool
prepares a temporary model with representative timers, sensors and curves.
Use `--theme rail` on the capture commands to choose a layout. Use
`--editors` or `--details` on capture and compare to select the
editor or secondary-screen report. Repeat `--screen` to select
individual views.

```sh
python3 tools/v12_ui_visual_report.py capture --simulator /path/to/old/simu \
  --settings /path/to/settings --output before
python3 tools/v12_ui_visual_report.py capture --simulator build/native-ui/simu \
  --settings /path/to/settings --output after
python3 tools/v12_ui_visual_report.py compare --before before --after after --output report
```

## Simulator and firmware

The option is available for `PCB=V12`. It must be enabled explicitly.

```sh
cmake -S . -B build/native-ui -G Ninja \
  -DEdgeTX_SUPERBUILD=OFF -DNATIVE_BUILD=ON -DDISABLE_COMPANION=ON \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/native.cmake -DPCB=V12 \
  -DV12_NATIVE_UI=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build/native-ui --target simu -j4
build/native-ui/simu --storage /path/to/sd --settings /path/to/settings
```

With the EdgeTX ARM toolchain, build the V12 firmware with the same option.
The target produces `firmware.uf2` for the V12 bootloader.

```sh
EDGETX_VERSION_SUFFIX=v12-ui-verification cmake -S . -B build/v12-firmware -G Ninja \
  -DEdgeTX_SUPERBUILD=OFF -DNATIVE_BUILD=OFF \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake \
  -DPCB=V12 -DV12_NATIVE_UI=ON -DTEST_BUILD_WARNING=ON \
  -DBOOTLOADER=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build/v12-firmware --target firmware -j8
```
