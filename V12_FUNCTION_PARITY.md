# HelloRadio V12 functional coverage

The V12 firmware uses its own dense, wheel-driven screens. Its editors act on
the existing EdgeTX radio and model data. Use this checklist when bringing
the branch forward to a new EdgeTX revision.

## Automated comparison

Run the source audit from the repository root.

```sh
python3 tools/v12_ui_audit.py
python3 tools/v12_ui_audit.py --native-ref bee6758 --report-only
python3 tools/v12_ui_audit.py --json
```

The audit compares named operations and registered controls in 13 areas.
It reports a missing operation when its native control or registered handler
is absent. The standard and native sources are in the same checkout. The
optional revision changes only which native sources are inspected. New
standard menu actions in the audited context menus fail the check until they
have a mapping. The JSON output includes each operation and the checks behind
the totals.

Controls count distinct menu entries and settings. An operation counts once
per area even if there are several ways to trigger it. Alternate actions such
as Duplicate and Move up/down count as controls. Repeated channel and model
rows count as one control definition per layout. Conditional entries count in
the source inventory. The resulting totals describe the audited areas only.

The simulator test opens the V12 interface through SDL keyboard input and
counts reachable rows in actual menus. It verifies all five System tabs,
independent list scrolling, focus restoration when changing tabs and when
returning from destinations, and both directions across the ten Radio
destinations. It exercises adjusting, canceling and saving the date and time
in the calendar popup in General. On Diagnostics it checks the six tabs,
wraparound, the live SYS indicator, key test exit, retained ADC range and
range reset. It also checks horizontal navigation between neighboring model
sections, wheel scrolling within a section, keyboard
save and cancel, the display boundaries of fullscreen widgets including old
layouts with decorations enabled, and both settings in the battery card.
It counts Model Setup and Model Basics and checks the mixer group badge,
the insertion marker and the saved model after moving, copying, inserting and
deleting inputs and mixes,
and after editing telemetry sensors. It runs under
Linux with Xvfb, libX11, libXtst and nm. Use an initialized simulator settings
directory with a model containing at least two inputs and mixes on different
channels and with the
standard V12 SYS destination. The test copies those settings before starting.

```sh
python3 tools/v12_ui_sim_test.py --settings /path/to/simulator/settings
python3 tools/v12_ui_sim_test.py --settings /path/to/simulator/settings --parity-routes
```

The parity routes exercise the temporary flight-mode trim check, the global
variable matrix, the firmware pages, script repeat and function-switch
choices, failsafe capture, and the SD flash confirmation. Flashing the
internal RF module requires a bench check with the applicable hardware.

## Coverage checklist

| Area | Native V12 coverage | Verification |
|---|---|---|
| Cockpit | Timer, battery, live channel and signal readouts, channel monitor, logical switches, notes, reset actions, favorites and SYS/MDL/TELE shortcuts | Simulator |
| Model library | Table, four-column image grid, select, duplicate, delete, labels, sort, filter, template save/create, Lua template wizards | Simulator with isolated SD settings |
| Model setup | Name, image, trims, timers, preflight, behavior, visibility overrides, outputs, inputs, mixes, flight modes, global variables, curves, logical switches, special functions, swashplate and USB joystick options | Simulator and V12 ARM build |
| Radio setup | Clock, audio, backlight, alerts, battery and ADC settings, serial options, stick and switch configuration, global functions, trainer and calibration | Simulator and V12 ARM build. Physical controls and calibration require a bench check. |
| RF and telemetry | Channel range and failsafe, bind and range check, protocol options, AFHDS3 receiver outputs and sensors, live telemetry, alarms, sensor discovery and editing | Simulator and V12 ARM build. Receiver transactions and range measurements require a bench check. |
| Custom screens | Existing model layouts, built-in widgets, top bar, widget configuration and fullscreen Lua widget host | Simulator with existing model files and a Lua widget fixture |
| Tools | SD browsing and file actions, text and image previews, Lua tools, V12 firmware information, reset and statistics, hardware diagnostics, GPS locator, MULTI spectrum and Ghost configuration | Simulator and V12 ARM build. Device tools require their corresponding hardware. |
| Startup and alerts | Startup and shutdown, checklist and document reader, calibration, preflight warnings, confirmation and progress | Simulator with isolated settings. Repeat the preflight cases on the V12 before release. |

Appearance offers full hue, saturation and brightness ranges for Menus,
Dashboards, Boxes and Accent. Imported Lua tools and widgets can draw their own interface through the EdgeTX Lua API.

Shortcut and favorite assignments use the existing EdgeTX fields. The
simulator exercises file-backed settings and menu behavior. Physical controls,
receiver transactions and USB behavior require verification on the radio.

## Standard V12 graphics and diagnostics

| Standard view | Native V12 coverage |
|---|---|
| Hardware analog diagnostics | Analog shows calibrated %, raw and filtered readings with live position bars. ADC Range shows min, max, span, recent deviation and measured intervals. |
| Hardware key diagnostics | Keys, switch positions, trims and encoder count. Enter starts the key test and holding Exit returns to page navigation. |
| Function switch diagnostics | Separate physical and model states with the firmware's RGB output for each switch. |
| Debug | Mixer peak and period with a budget bar, free memory, Lua timing and memory, and free task stack on the radio. Enter resets timing peaks. |
| Statistics | Session, transmitter and throttle times, model timers and the throttle trace. The graph uses the firmware's ten-second samples. |
| Custom failsafe | The channel list and detail editor compare live output with the stored target. The editor supports 0.1% steps, the radio's PPM unit and capturing the module outputs from its channel list. |
| Themes | Appearance includes the V12 layout palettes and the SD theme library with an RGB/HSV editor. |

This table tracks inspected views. Run the source audit for the current counts.
The audit and simulator tests cover the controls and routes they list. Receiver
transactions and RF protocol behavior require testing on the radio.
