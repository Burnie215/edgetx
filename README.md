# EdgeTX V12 Fusion

V12 Fusion is a community fork of EdgeTX pre‑3.0 for the HelloRadioSky V12. It uses the 320 × 240 display and 5D wheel for compact, single-screen settings, direct page navigation and live readouts where they help you make an adjustment.

**Current release · r69**

[Download firmware](https://github.com/Burnie215/edgetx/releases/download/r69/EdgeTX-V12-Fusion-r69.uf2) · [Download source with build submodules](https://github.com/Burnie215/edgetx/releases/download/r69/EdgeTX-V12-Fusion-r69-source.tar.gz) · [Download patch](https://github.com/Burnie215/edgetx/releases/download/r69/EdgeTX-V12-Fusion-r69.patch) · [Release notes and checksums](https://github.com/Burnie215/edgetx/releases/tag/r69)

## Screenshots

The Flight dashboard image is from r69. The other gallery images are from r62, at the radio's native resolution. Model names, images and telemetry are demo data.

| Flight dashboard | Controls dashboard | Channel monitor |
| --- | --- | --- |
| ![Flight dashboard with attitude, altitude, GPS and battery readouts](docs/v12-fusion/screenshots/r69-flight-dark.png) | ![Physical switches, trims, pots and gimbal trails](docs/v12-fusion/screenshots/dashboard-controls.png) | ![Channels with live mix and output levels](docs/v12-fusion/screenshots/dashboard-channels.png) |

| Model menu | Radio hardware | Screen layouts |
| --- | --- | --- |
| ![Model menu with its section icons](docs/v12-fusion/screenshots/system-model.png) | ![Radio hardware page with battery indicators](docs/v12-fusion/screenshots/radio-hardware.png) | ![Widget screen layouts](docs/v12-fusion/screenshots/screen-layouts.png) |

| Model table | Model image grid | Appearance |
| --- | --- | --- |
| ![Model library table](docs/v12-fusion/screenshots/models-table.png) | ![Model library with compact image cards](docs/v12-fusion/screenshots/models-grid.png) | ![Appearance settings](docs/v12-fusion/screenshots/appearance.png) |

| Mixer | Flight modes | Model name editor |
| --- | --- | --- |
| ![Grouped mixer mappings and live output preview](docs/v12-fusion/screenshots/mixer.png) | ![Flight modes and their trim assignments](docs/v12-fusion/screenshots/flight-modes.png) | ![EdgeTX keyboard in the Fusion palette](docs/v12-fusion/screenshots/keyboard.png) |

[Mix editor](docs/v12-fusion/screenshots/mixer-editor.png) · [Switch picker focused on a trim](docs/v12-fusion/screenshots/switch-picker.png) · [r64 independent trim toggles](docs/v12-fusion/screenshots/r64-dual-trims.png)

## What changes in the UI

- **Wheel navigation.** Turn the wheel to scroll rows. Short left and right clicks change neighboring pages. Both lists and page groups wrap. Icon tabs show the current page. From a dashboard, SYS resumes Radio and MDL opens the model area.
- **Dashboards and model library.** Flight, Channels and Controls have dedicated views. Controls shows physical switch positions, four trims, both pots and gimbal trails. The library has a compact table and an image grid.
- **Editors and menus.** Inputs, mixers, outputs, flight modes, radio settings and system tools use compact native layouts. The mixer displays grouped channels and offers inline placement for move and copy. Multi-option fields use overlays. Moving a supported control in an open Source or Switch picker focuses its entry. Enter applies it. Inputs have a separate trim assignment.
- **Appearance and widgets.** Fusion is the default layout, with additional layouts, dark and light palettes and adjustable hue, saturation and brightness. The original EdgeTX text keyboard follows the active palette. Fullscreen widgets and Lua tools can use the full display.

## What changes in EdgeTX firmware

The interface uses the existing EdgeTX model fields, mixer, RF modules and Lua runtime. The fork also includes these changes to V12 firmware behavior.

| Area | Firmware behavior |
| --- | --- |
| Trim switches | A flight mode can assign a trim to three-position latching, a two-position toggle, two-position latching with dedicated Off and On directions, or two independent toggles. Each independent toggle can be selected as its own source or switch. The mode is saved with the model. The two-position states start Off after a restart or model load. |
| Module-bay SBUS trainer | In the module-bay SBUS trainer mode, with external RF disabled, the radio probes the S.Port and bay UART inputs and both polarities. It locks onto valid frames and displays the detected profile. |
| Transmitter GPS on AUX1 | The V12 build includes the GPS driver. Once AUX1 is set to GPS, it accepts u-blox UBX and NMEA and exposes reception status and satellite detail to Lua. |
| GPS model recovery | The firmware retains the last received model position and a short trail from GPS telemetry. The optional Sender GPS Lua tool shows the radio and model positions, direction, distance and offline map where map data is available. Model GPS history is stored per model on the SD card. |

[Native UI architecture](V12_NATIVE_UI.md) · [Functional coverage and simulator checks](V12_FUNCTION_PARITY.md) · [Sender GPS setup and map data](tools/v12_sender_gps/README.md)

## Install on the V12

Back up the radio settings and SD card first. With the radio off, hold both horizontal trims inward while pressing Power to enter the V12 bootloader. Connect USB and copy the r69 `.uf2` to the bootloader's UF2 drive. Wait for the update to finish. Verify your model settings and channel outputs on the bench before flying. [EdgeTX V12 bootloader instructions](https://manual.edgetx.org/edgetx-how-to/access-dfu-and-bootloader-mode#helloradiosky-v12)

The public build was compiled for V12 and exercised in the simulator. The release includes the tested r69 binary and its SHA-256 checksum. The binary reports development revision `729ab833` in its version string. The public tag pins the source snapshot used for that build. Receiver, RF and trainer behavior depend on the connected hardware.

## Build or apply the patch

The r69 patch is based on [EdgeTX commit `37f5423205ba857e60514640a6fd8a172b07067e`](https://github.com/EdgeTX/edgetx/commit/37f5423205ba857e60514640a6fd8a172b07067e). Apply the downloadable patch with `git apply EdgeTX-V12-Fusion-r69.patch` from that upstream commit. The patch contains the firmware changes, integration, optional Lua tool and tests. The release branch adds this README and its screenshots.

To build from the published tag, clone the r69 tag with its pinned submodules, or extract the source archive above. Install the upstream build dependencies and ARM toolchain first. [EdgeTX developer documentation](https://edgetx.org/edgetx/latest/)

```sh
git clone --branch r69 --recurse-submodules https://github.com/Burnie215/edgetx.git edgetx-v12
cd edgetx-v12
EDGETX_VERSION_SUFFIX=v12-fusion-r69 cmake -S . -B build/v12-firmware -G Ninja \
  -DEdgeTX_SUPERBUILD=OFF -DNATIVE_BUILD=OFF \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake \
  -DPCB=V12 -DV12_NATIVE_UI=ON -DBOOTLOADER=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build/v12-firmware --target firmware -j6
```

The output is `build/v12-firmware/firmware.uf2`. [Simulator build instructions](V12_NATIVE_UI.md#simulator-and-firmware)

## Credits and license

V12 Fusion builds on [EdgeTX](https://github.com/EdgeTX/edgetx) and its contributors. This fork distributes EdgeTX and the V12 Fusion code under the [GNU General Public License, version 2](LICENSE). Individual files and bundled components retain their applicable notices. The [license and attribution notices](NOTICE.md) identify the source packages for the published firmware.

Some upstream icon assets were provided by [Icons8](https://icons8.com/). The upstream Lua documentation is supported by [GitBook](https://www.gitbook.com/).
