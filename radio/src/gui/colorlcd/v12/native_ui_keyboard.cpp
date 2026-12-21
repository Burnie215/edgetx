/*
 * EdgeTX text keyboard hosted by the V12 interface.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "native_ui.h"

#include "edgetx.h"
#include "etx_lv_theme.h"
#include "fonts.h"
#include "keyboard_base.h"

namespace {
constexpr int keyboardHeight = LCD_H * 2 / 5;
constexpr int panelTop = 87;
constexpr int fieldHeight = 24;
constexpr int letterButton = 1;
const char* formulaKeys[] = {
    "7", "8", "9", "/", "^", "(", ")", "\n",
    "4", "5", "6", "*", "-", "+", "x", "\n",
    "1", "2", "3", "0", ".", "=", LV_SYMBOL_BACKSPACE, "\n",
    "abs(", "sqrt(", LV_SYMBOL_CLOSE, LV_SYMBOL_OK, ""
};
const lv_btnmatrix_ctrl_t formulaKeyWidths[] = {
    1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1,
    2, 2, 1, 2
};

void colorKeys(lv_obj_t* keys, lv_color_t background, lv_color_t surface,
               lv_color_t rule, lv_color_t ink, lv_color_t accent)
{
  lv_obj_set_style_bg_color(keys, background, LV_PART_MAIN);
  lv_obj_set_style_bg_color(keys, surface, LV_PART_ITEMS);
  lv_obj_set_style_border_color(keys, rule, LV_PART_ITEMS);
  lv_obj_set_style_text_color(keys, ink, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(keys, lv_color_mix(accent, background, 56), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(keys, accent, LV_PART_ITEMS | LV_STATE_EDITED);
  lv_obj_set_style_text_color(keys, background, LV_PART_ITEMS | LV_STATE_EDITED);
  lv_obj_set_style_border_color(keys, accent, LV_PART_ITEMS | LV_STATE_EDITED);
  lv_obj_add_state(keys, LV_STATE_EDITED);
}
}  // namespace

int V12NativeUI::textCapacity() const
{
  switch (screen) {
    case Screen::ModelNameEntry: return LEN_MODEL_NAME;
    case Screen::TimerNameEntry: return LEN_TIMER_NAME;
    case Screen::OutputNameEntry: return LEN_CHANNEL_NAME;
    case Screen::MixNameEntry:
    case Screen::InputLineNameEntry: return LEN_EXPOMIX_NAME;
    case Screen::InputGroupNameEntry: return LEN_INPUT_NAME;
    case Screen::FlightNameEntry: return LEN_FLIGHT_MODE_NAME;
    case Screen::GVarNameEntry: return LEN_GVAR_NAME;
    case Screen::CurveNameEntry: return LEN_CURVE_NAME;
    case Screen::CurveFormulaEntry: return formulaCapacity;
    case Screen::SensorNameEntry: return TELEM_LABEL_LEN;
    case Screen::SdNameEntry: return FF_MAX_LFN;
    case Screen::SdThemeText: return sdThemeTextCapacity();
    case Screen::DashboardText: return 48;
    case Screen::ColorPicker: return 6;
    case Screen::ControlsText: return controlTextCapacity();
    case Screen::MixerScriptName: return LEN_SCRIPT_NAME;
    default: return LABEL_LENGTH;
  }
}

void V12NativeUI::openTextKeyboard()
{
  if (textPanel) return;
  const char* heading = [this] {
    switch (screen) {
      case Screen::ModelNameEntry: return "MODEL NAME";
      case Screen::TimerNameEntry: return "TIMER NAME";
      case Screen::OutputNameEntry: return "OUTPUT NAME";
      case Screen::MixNameEntry: return "MIX NAME";
      case Screen::InputGroupNameEntry: return "INPUT NAME";
      case Screen::InputLineNameEntry: return "LINE NAME";
      case Screen::FlightNameEntry: return "FLIGHT MODE NAME";
      case Screen::GVarNameEntry: return "GVAR NAME";
      case Screen::CurveNameEntry: return "CURVE NAME";
      case Screen::CurveFormulaEntry: return "FORMULA";
      case Screen::SensorNameEntry: return "SENSOR NAME";
      case Screen::SdNameEntry: return sdNameAction == SdAction::Rename ? "RENAME" : "NEW FOLDER";
      case Screen::SdThemeText: return sdThemeTextLabel();
      case Screen::DashboardText: return "WIDGET VALUE";
      case Screen::ColorPicker: return "HEX COLOR";
      case Screen::ControlsText: return "CONTROL VALUE";
      case Screen::MixerScriptName: return "SCRIPT NAME";
      case Screen::LabelRenameEntry: return "RENAME LABEL";
      default: return "NEW LABEL";
    }
  }();
  const v12::DesignCanvas colors(nullptr, design.active(), v12::theme);
  const bool native = design.active() == v12::Design::Native;
  const auto background = colors.background;
  const auto surface = native ? v12::theme.surface() : colors.surface;
  const auto rule = native ? v12::theme.outline() : colors.rule;
  const auto ink = native ? v12::theme.text() : colors.ink;
  const auto accent = native ? v12::theme.accent() : colors.accent;

  textPanel = lv_obj_create(canvas);
  lv_obj_remove_style_all(textPanel);
  lv_obj_clear_flag(textPanel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(textPanel, 0, panelTop);
  lv_obj_set_size(textPanel, LCD_W, LCD_H - panelTop);
  lv_obj_set_style_bg_opa(textPanel, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(textPanel, background, LV_PART_MAIN);
  lv_obj_set_style_border_color(textPanel, rule, LV_PART_MAIN);
  lv_obj_set_style_border_width(textPanel, 1, LV_PART_MAIN);
  lv_obj_set_style_border_side(textPanel, LV_BORDER_SIDE_TOP, LV_PART_MAIN);

  auto* title = lv_label_create(textPanel);
  lv_obj_set_style_text_font(title, getFont(FONT(XS)), LV_PART_MAIN);
  lv_obj_set_style_text_color(title, ink, LV_PART_MAIN);
  lv_obj_set_pos(title, 8, 4);
  lv_label_set_text(title, heading);

  textStatus = lv_label_create(textPanel);
  lv_obj_set_style_text_font(textStatus, getFont(FONT(XS)), LV_PART_MAIN);
  lv_obj_set_style_text_color(textStatus, colors.muted, LV_PART_MAIN);
  lv_obj_set_width(textStatus, 173);
  lv_label_set_long_mode(textStatus, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(textStatus, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
  lv_obj_set_pos(textStatus, LCD_W - 181, 4);

  textArea = etx_textarea_create(textPanel);
  lv_textarea_set_one_line(textArea, true);
  lv_obj_set_pos(textArea, 7, 23);
  lv_obj_set_size(textArea, LCD_W - 14, fieldHeight);
  lv_obj_set_style_bg_color(textArea, surface, LV_PART_MAIN);
  lv_obj_set_style_border_color(textArea, accent, LV_PART_MAIN | LV_STATE_FOCUSED);
  lv_obj_set_style_outline_color(textArea, accent, LV_PART_MAIN | LV_STATE_FOCUSED);
  lv_obj_set_style_text_color(textArea, ink, LV_PART_MAIN);
  lv_obj_set_style_text_font(textArea, getFont(FONT(STD)), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(textArea, 2, LV_PART_MAIN);
  lv_obj_set_style_border_color(textArea, accent, LV_PART_CURSOR);
  lv_obj_set_style_bg_color(textArea, accent, LV_PART_CURSOR);
  lv_textarea_set_text(textArea, editBuffer.c_str());
  lv_textarea_set_max_length(textArea, textCapacity());
  lv_textarea_set_cursor_pos(textArea, LV_TEXTAREA_CURSOR_LAST);
  lv_obj_add_state(textArea, LV_STATE_FOCUSED);

  textKeys = Keyboard::createWidget(textPanel);
  lv_obj_set_size(textKeys, LCD_W, keyboardHeight);
  lv_obj_align(textKeys, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(textKeys, textArea);
  if (screen == Screen::CurveFormulaEntry) {
    lv_keyboard_set_map(textKeys, LV_KEYBOARD_MODE_USER_1, formulaKeys, formulaKeyWidths);
    lv_keyboard_set_mode(textKeys, LV_KEYBOARD_MODE_USER_1);
    lv_btnmatrix_set_selected_btn(textKeys, 13);
  } else {
    lv_keyboard_set_mode(textKeys, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_btnmatrix_set_selected_btn(textKeys, letterButton);
  }
  colorKeys(textKeys, background, surface, rule, ink, accent);
  const auto result = [](lv_event_t* event) {
    auto* ui = static_cast<V12NativeUI*>(lv_event_get_user_data(event));
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_READY) ui->textResult = TextResult::Save;
    else if (code == LV_EVENT_CANCEL) ui->textResult = TextResult::Cancel;
  };
  lv_obj_add_event_cb(textKeys, result, LV_EVENT_READY, this);
  lv_obj_add_event_cb(textKeys, result, LV_EVENT_CANCEL, this);
  lv_obj_add_event_cb(textArea, result, LV_EVENT_READY, this);
}

void V12NativeUI::closeTextKeyboard()
{
  lv_obj_del(textPanel);
  textPanel = textKeys = textArea = textStatus = nullptr;
  textResult = TextResult::None;
}

void V12NativeUI::moveTextKeyboard(char direction)
{
  lv_event_send(textKeys, LV_EVENT_KEY, &direction);
}

void V12NativeUI::finishTextKeyboard(bool apply)
{
  textResult = TextResult::None;
  if (!textArea) return;
  if (screen == Screen::ColorPicker) {
    finishColorPickerHex(apply);
    return;
  }
  if (!apply) {
    back();
    return;
  }
  std::string value = lv_textarea_get_text(textArea);
  if (value.size() > size_t(textCapacity())) {
    actionMessage = "NAME IS FULL";
    redraw();
    return;
  }
  if (screen == Screen::CurveFormulaEntry) {
    editBuffer = std::move(value);
    finishCurveFormulaEntry(editBuffer);
    return;
  }
  editBuffer = std::move(value);
  actionMessage.clear();
  activate();
}

void V12NativeUI::textKeyboardKey(event_t event)
{
  if (event == EVT_KEY_BREAK(KEY_ENTER)) {
    const auto button = lv_btnmatrix_get_selected_btn(textKeys);
    const auto previous = lv_keyboard_get_mode(textKeys);
    lv_event_send(textKeys, LV_EVENT_VALUE_CHANGED, nullptr);
    const auto mode = lv_keyboard_get_mode(textKeys);
    if (previous != mode || button == LV_BTNMATRIX_BTN_NONE)
      lv_btnmatrix_set_selected_btn(textKeys, mode == LV_KEYBOARD_MODE_SPECIAL ? 0 : letterButton);
    if (textResult != TextResult::None) finishTextKeyboard(textResult == TextResult::Save);
  } else if (event == EVT_KEY_LONG(KEY_ENTER)) {
    killEvents(KEY_ENTER);
    finishTextKeyboard(true);
  } else if (event == EVT_KEY_BREAK(KEY_EXIT)) {
    finishTextKeyboard(false);
  } else if (event == EVT_KEY_BREAK(KEY_PAGEUP) || event == EVT_KEY_BREAK(KEY_PAGEDN)) {
    moveTextKeyboard(event == EVT_KEY_BREAK(KEY_PAGEUP) ? LV_KEY_UP : LV_KEY_DOWN);
  } else if (event == EVT_KEY_LONG(KEY_PAGEUP)) {
    killEvents(KEY_PAGEUP);
    lv_textarea_cursor_left(textArea);
  } else if (event == EVT_KEY_LONG(KEY_PAGEDN)) {
    killEvents(KEY_PAGEDN);
    lv_textarea_cursor_right(textArea);
  } else if (event == EVT_KEY_BREAK(KEY_SYS) && screen != Screen::CurveFormulaEntry) {
    const auto current = lv_keyboard_get_mode(textKeys);
    const auto mode = current == LV_KEYBOARD_MODE_TEXT_LOWER ? LV_KEYBOARD_MODE_TEXT_UPPER :
                      current == LV_KEYBOARD_MODE_TEXT_UPPER ? LV_KEYBOARD_MODE_SPECIAL :
                                                                LV_KEYBOARD_MODE_TEXT_LOWER;
    lv_keyboard_set_mode(textKeys, mode);
    lv_btnmatrix_set_selected_btn(textKeys, mode == LV_KEYBOARD_MODE_SPECIAL ? 0 : letterButton);
  } else if (event == EVT_KEY_BREAK(KEY_MODEL)) {
    lv_textarea_del_char(textArea);
  }
  if (textStatus && !actionMessage.empty() &&
      (event == EVT_KEY_BREAK(KEY_ENTER) || event == EVT_KEY_BREAK(KEY_MODEL)) &&
      lv_textarea_get_text(textArea) != editBuffer) {
    actionMessage.clear();
    redraw();
  }
}
