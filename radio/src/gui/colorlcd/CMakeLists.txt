# Modified by the V12 Fusion project for release r69 (2026-12-21).
# Modified by the V12 Fusion project for release r62 (2026-12-21).
if(HARDWARE_KEYS)
  add_definitions(-DHARDWARE_KEYS)
endif()

if(HARWARE_TOUCH)
  add_definitions(-DHARDWARE_TOUCH)
endif()

include_directories(
  ${RADIO_SRC_DIR}/gui/colorlcd
  ${RADIO_SRC_DIR}/gui/colorlcd/layouts
  ${RADIO_SRC_DIR}/gui/colorlcd/libui
  ${RADIO_SRC_DIR}/gui/colorlcd/model
  ${RADIO_SRC_DIR}/gui/colorlcd/radio
  ${RADIO_SRC_DIR}/gui/colorlcd/module
  ${RADIO_SRC_DIR}/gui/colorlcd/mainview
  ${RADIO_SRC_DIR}/gui/colorlcd/setup_menus
  ${RADIO_SRC_DIR}/gui/colorlcd/themes
  ${RADIO_SRC_DIR}/gui/colorlcd/controls
)

file(GLOB THEMES_SRC RELATIVE ${RADIO_SRC_DIR}/gui/colorlcd
  ${RADIO_SRC_DIR}/gui/colorlcd/themes/*.cpp)

file(GLOB LAYOUTS_SRC RELATIVE ${RADIO_SRC_DIR}/gui/colorlcd
  ${RADIO_SRC_DIR}/gui/colorlcd/layouts/*.cpp)

file(GLOB WIDGETS_SRC RELATIVE ${RADIO_SRC_DIR}/gui/colorlcd
  ${RADIO_SRC_DIR}/gui/colorlcd/widgets/*.cpp)

file(GLOB LIBUI_SRC RELATIVE ${RADIO_SRC_DIR}/gui/colorlcd
  ${RADIO_SRC_DIR}/gui/colorlcd/libui/*.cpp)

file(GLOB MAINVIEW_SRC RELATIVE ${RADIO_SRC_DIR}/gui/colorlcd
  ${RADIO_SRC_DIR}/gui/colorlcd/mainview/*.cpp)

file(GLOB MENUS_SRC RELATIVE ${RADIO_SRC_DIR}/gui/colorlcd
  ${RADIO_SRC_DIR}/gui/colorlcd/setup_menus/*.cpp)

file(GLOB CONTROLS_SRC RELATIVE ${RADIO_SRC_DIR}/gui/colorlcd
  ${RADIO_SRC_DIR}/gui/colorlcd/controls/*.cpp)

set(GUI_SRC
  ${GUI_SRC}
  ${LIBUI_SRC}
  ${THEMES_SRC}
  ${LAYOUTS_SRC}
  ${WIDGETS_SRC}
  ${MAINVIEW_SRC}
  ${MENUS_SRC}
  ${CONTROLS_SRC}
  bitmaps.cpp
  colors.cpp
  fonts.cpp
  lcd.cpp
  LvglWrapper.cpp
  startup_shutdown.cpp

  model/curveedit.cpp
  model/input_edit.cpp
  model/mixer_edit_adv.cpp
  model/mixer_edit.cpp
  model/model_curves.cpp
  model/model_flightmodes.cpp
  model/model_gvars.cpp
  model/model_inputs.cpp
  model/model_logical_switches.cpp
  model/model_mixes.cpp
  model/model_outputs.cpp
  model/model_select.cpp
  model/model_setup.cpp
  model/model_telemetry.cpp
  model/model_templates.cpp
  model/output_edit.cpp
  model/preflight_checks.cpp
  model/special_functions.cpp
  model/timer_setup.cpp
  model/trainer_setup.cpp

  module/bind_menu_d16.cpp
  module/custom_failsafe.cpp
  module/module_setup.cpp
  module/ppm_settings.cpp

  radio/hw_extmodule.cpp
  radio/hw_inputs.cpp
  radio/hw_intmodule.cpp
  radio/hw_serial.cpp
  radio/preview_window.cpp
  radio/radio_calibration.cpp
  radio/radio_diaganas.cpp
  radio/radio_diagkeys.cpp
  radio/radio_hardware.cpp
  radio/radio_sdmanager.cpp
  radio/radio_setup.cpp
  radio/radio_theme.cpp
  radio/radio_tools.cpp
  radio/radio_trainer.cpp
  radio/radio_version.cpp
  radio/radio_gps_tool.cpp
  radio/radio_mic_recorder.cpp
  )

macro(add_gui_src src)
  set(GUI_SRC
    ${GUI_SRC}
    ${src}
    )
endmacro(add_gui_src)

# The replacement V12 UI is kept separate from the shared EdgeTX widgets.
# It is opt-in until every firmware page has a native equivalent.
if(PCB STREQUAL "V12")
  if(V12_NATIVE_UI)
    add_definitions(-DV12_NATIVE_UI)
    include_directories(${RADIO_SRC_DIR}/gui/colorlcd/v12)
    add_gui_src(v12/native_ui.cpp)
    add_gui_src(v12/native_ui_data.cpp)
    add_gui_src(v12/native_ui_draw.cpp)
    add_gui_src(v12/design_canvas.cpp)
    add_gui_src(v12/design_cockpit.cpp)
    add_gui_src(v12/flight_vtx.cpp)
    add_gui_src(v12/design_pages.cpp)
    add_gui_src(v12/design_details.cpp)
    add_gui_src(v12/design_orbit.cpp)
    add_gui_src(v12/design_vector.cpp)
    add_gui_src(v12/design_pulse.cpp)
    add_gui_src(v12/design_atlas.cpp)
    add_gui_src(v12/design_stack.cpp)
    add_gui_src(v12/design_rail.cpp)
    add_gui_src(v12/design_fusion.cpp)
    add_gui_src(v12/native_ui_designs.cpp)
    add_gui_src(v12/native_ui_keyboard.cpp)
    add_gui_src(v12/ui_components.cpp)
    add_gui_src(v12/radio_fields.cpp)
    add_gui_src(v12/settings_fields.cpp)
    add_gui_src(v12/model_fields.cpp)
    add_gui_src(v12/model_mixes_fields.cpp)
    add_gui_src(v12/model_logical.cpp)
    add_gui_src(v12/model_preflight.cpp)
    add_gui_src(v12/model_special.cpp)
    add_gui_src(v12/model_telemetry.cpp)
    add_gui_src(v12/model_rf.cpp)
    add_gui_src(v12/native_ui_tools.cpp)
    add_gui_src(v12/native_ui_diagnostics.cpp)
    add_gui_src(v12/native_modal.cpp)
    add_gui_src(v12/native_ui_trainer.cpp)
    add_gui_src(v12/native_ui_dashboard.cpp)
    add_gui_src(v12/native_ui_sd_themes.cpp)
    add_gui_src(v12/native_ui_color.cpp)
    add_gui_src(v12/native_ui_curve.cpp)
    add_gui_src(v12/native_ui_controls.cpp)
    add_gui_src(v12/native_ui_navigation.cpp)
    if(AFHDS3)
      add_gui_src(v12/native_ui_afhds3.cpp)
    endif()
    if(LUA_MIXER)
      add_gui_src(v12/native_ui_mixer_scripts.cpp)
    endif()
    if(USBJ_EX)
      add_gui_src(v12/native_ui_usb.cpp)
    endif()
  endif()
endif()

if(DSMP)
   add_gui_src(module/dsmp_settings.cpp)
endif()

if(LUA)
  add_gui_src(standalone_lua.cpp)
  set(SRC ${SRC}
    lua/lua_widget.cpp
    lua/lua_widget_factory.cpp
    lua/widgets.cpp
    lua/lua_lvgl_widget.cpp
    )
endif()

if(LUA_MIXER)
  add_gui_src(model/model_mixer_scripts.cpp)
endif()

if(FUNCTION_SWITCHES)
  add_gui_src(model/function_switches.cpp)
  add_gui_src(radio/radio_cfs.cpp)
  add_gui_src(radio/radio_diagcustswitches.cpp)
endif()

if(GVARS)
  add_gui_src(model/model_gvars.cpp)
endif()

if(HELI)
  add_gui_src(model/model_heli.cpp)
endif()

if(MULTIMODULE)
  add_gui_src(radio/radio_spectrum_analyser.cpp)
endif()

if(CROSSFIRE)
  add_gui_src(module/crossfire_settings.cpp)
endif()

if(AFHDS2)
  add_gui_src(module/afhds2a_settings.cpp)
endif()

if(AFHDS3)
  add_gui_src(module/afhds3_settings.cpp)
  add_gui_src(module/afhds3_options.cpp)
endif()

if(MULTIMODULE)
  add_gui_src(module/mpm_settings.cpp)
  add_gui_src(module/multi_rfprotos.cpp)
endif()

if(INTERNAL_MODULE_PXX1 OR EXTERNAL_ANTENNA)
  add_gui_src(module/ext_antenna_settings.cpp)
endif()

if(PXX2)
  add_gui_src(module/access_settings.cpp)
endif()

if(GHOST)
  add_gui_src(radio/radio_ghost_module_config.cpp)
endif()

if(BLUETOOTH)
  add_gui_src(model/trainer_bluetooth.cpp)
  add_gui_src(radio/hw_bluetooth.cpp)
endif()

if(USBJ_EX)
  add_gui_src(model/model_usbjoystick.cpp)
endif()

option(UI_PERF_MONITOR "Draw frame rate and CPU usage" OFF)
if(UI_PERF_MONITOR)
  add_definitions(-DUI_PERF_MONITOR)
endif()

# include lvgl
include(${RADIO_SRC_DIR}/gui/colorlcd/CMakeListsLVGL.txt)

list(TRANSFORM LVGL_SOURCES_MINIMAL PREPEND ${RADIO_SRC_DIR}/)
list(TRANSFORM LVGL_FONT_SOURCES_MINIMAL PREPEND ${RADIO_SRC_DIR}/)

set(BOOTLOADER_SRC ${BOOTLOADER_SRC}
  ${LVGL_SOURCES_MINIMAL}
  ${LVGL_FONT_SOURCES_MINIMAL}
  ${RADIO_SRC_DIR}/gui/colorlcd/boot_lcd.cpp
  ${RADIO_SRC_DIR}/gui/colorlcd/fonts.cpp
  ${RADIO_SRC_DIR}/gui/colorlcd/colors.cpp
  ${RADIO_SRC_DIR}/gui/colorlcd/bitmaps.cpp
  ${RADIO_SRC_DIR}/gui/colorlcd/libui/bitmapbuffer.cpp
  ${RADIO_SRC_DIR}/thirdparty/lz4/lz4.c
)

set(SRC ${SRC}
  ${LVGL_SOURCES}
  ${LVGL_FONT_SOURCES}
  ${RADIO_SRC_DIR}/thirdparty/lz4/lz4.c
)

add_definitions(-DCOLORLCD)
