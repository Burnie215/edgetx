/* Visual RGB/HSV editor for the HelloRadio V12. GPLv2 or later. */
#include "native_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "colors.h"

namespace {

constexpr int componentCount = 3;
constexpr int modeButton = componentCount;
constexpr int hexButton = modeButton + 1;
constexpr int applyButton = hexButton + 1;

std::array<int, componentCount> colorComponents(uint32_t rgb, bool rgbMode)
{
  const auto r = GET_RED32(rgb), g = GET_GREEN32(rgb), b = GET_BLUE32(rgb);
  if (rgbMode) return {int(r), int(g), int(b)};

  float hue, saturation, brightness;
  RGBtoHSV(r, g, b, hue, saturation, brightness);
  return {int(std::lround(hue)) % 360, int(std::lround(100 * saturation)), int(std::lround(100 * brightness))};
}

uint32_t colorValue(const std::array<int, componentCount>& components, bool rgbMode)
{
  const auto [first, second, third] = components;
  return rgbMode ? RGB32(first, second, third) : HSVtoRGB32(first, second, third);
}

int componentMaximum(int component, bool rgbMode)
{
  return rgbMode ? 255 : component == 0 ? 359 : 100;
}

std::string colorText(uint32_t color)
{
  char text[7];
  snprintf(text, sizeof(text), "%06lX", static_cast<unsigned long>(color & 0xFFFFFFu));
  return text;
}

}  // namespace

int V12NativeUI::colorWheelStep(int direction)
{
  constexpr uint32_t rapidClickGapMs = 180;
  constexpr int maxStep = 10;
  const uint32_t now = lv_tick_get();
  if (direction == colorWheel.direction && now - colorWheel.lastClick <= rapidClickGapMs)
    colorWheel.rapidClicks = std::min(colorWheel.rapidClicks + 1, maxStep);
  else
    colorWheel.rapidClicks = 0;
  colorWheel.lastClick = now;
  colorWheel.direction = direction;
  return std::max(1, colorWheel.rapidClicks);
}

void V12NativeUI::openColorPicker(std::string title, uint32_t rgb, std::function<void(uint32_t)> apply)
{
  colorPicker = {};
  colorPicker.title = std::move(title);
  colorPicker.apply = std::move(apply);
  colorPicker.original = colorPicker.preview = rgb & 0xFFFFFFu;
  colorPicker.components = colorComponents(rgb, false);
  colorWheel = {};
  overlayBaseScreen = screen;
  overlayBaseSelection = selection;
  overlayBaseScroll = scroll;
  screen = Screen::ColorPicker;
  selection = scroll = 0;
  actionMessage.clear();
}

void V12NativeUI::closeColorPicker(bool apply)
{
  screen = overlayBaseScreen;
  selection = overlayBaseSelection;
  scroll = overlayBaseScroll;
  if (apply && colorPicker.preview != colorPicker.original && colorPicker.apply)
    colorPicker.apply(colorPicker.preview);
  colorPicker = {};
}

void V12NativeUI::adjustColorPicker(int delta)
{
  auto& value = colorPicker.components[selection];
  const int maximum = componentMaximum(selection, colorPicker.rgbMode);
  const int next = !colorPicker.rgbMode && selection == 0 ? (value + delta + 360) % 360 :
                                                         std::clamp(value + delta, 0, maximum);
  if (next == value) return;
  value = next;
  colorPicker.preview = colorValue(colorPicker.components, colorPicker.rgbMode);
}

void V12NativeUI::moveColorPicker(int direction)
{
  if (colorPicker.editing) adjustColorPicker(direction * colorWheelStep(direction));
  else selection = v12::wrapListIndex(selection + direction, applyButton + 1);
}

void V12NativeUI::colorPickerKey(event_t event)
{
  if (event == EVT_KEY_BREAK(KEY_EXIT)) {
    if (colorPicker.editing) {
      colorPicker.components = colorPicker.editStart;
      colorPicker.preview = colorPicker.editStartRgb;
      colorPicker.editing = false;
    } else closeColorPicker(false);
  } else if (event == EVT_KEY_BREAK(KEY_ENTER)) {
    if (selection < componentCount) {
      colorPicker.editing = !colorPicker.editing;
      if (colorPicker.editing) {
        colorPicker.editStart = colorPicker.components;
        colorPicker.editStartRgb = colorPicker.preview;
        colorWheel = {};
      }
    } else if (selection == modeButton) {
      colorPicker.rgbMode = !colorPicker.rgbMode;
      colorPicker.components = colorComponents(colorPicker.preview, colorPicker.rgbMode);
      selection = 0;
    } else if (selection == hexButton) {
      editBuffer = colorText(colorPicker.preview);
      openTextKeyboard();
    } else closeColorPicker(true);
  } else if (event == EVT_KEY_BREAK(KEY_PAGEUP) || event == EVT_KEY_BREAK(KEY_PAGEDN)) {
    const int direction = event == EVT_KEY_BREAK(KEY_PAGEDN) ? 1 : -1;
    if (selection < componentCount) adjustColorPicker(direction);
    else selection = std::clamp(selection + direction, modeButton, applyButton);
  } else {
    return;
  }
  redraw();
}

void V12NativeUI::finishColorPickerHex(bool apply)
{
  const std::string hex = lv_textarea_get_text(textArea);
  if (apply && (hex.size() != 6 || hex.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos)) {
    actionMessage = "ENTER SIX HEX DIGITS";
    redraw();
    return;
  }
  if (apply) {
    colorPicker.preview = std::strtoul(hex.c_str(), nullptr, 16);
    colorPicker.components = colorComponents(colorPicker.preview, colorPicker.rgbMode);
  }
  actionMessage.clear();
  closeTextKeyboard();
  redraw();
}

void V12NativeUI::drawColorPicker(lv_draw_ctx_t* ctx) const
{
  using namespace v12;
  constexpr auto center = LV_TEXT_ALIGN_CENTER;
  constexpr auto right = LV_TEXT_ALIGN_RIGHT;
  DesignCanvas ui(ctx, design.active(), theme);
  const DesignBox panel{8, 32, 304, 202};
  ui.fill(panel, ui.surface, 4);
  ui.border(panel, ui.rule, 4);
  ui.text(17, 38, 285, colorPicker.title, ui.ink, DesignFont::Bold);

  const auto swatch = [&](int x, const char* label, uint32_t rgb) {
    const auto color = lv_color_hex(rgb);
    const DesignBox box{x, 68, 139, 26};
    ui.text(x, 54, box.w, label, ui.muted, DesignFont::Small);
    ui.fill(box, color, 3);
    ui.border(box, ui.rule, 3);
    ui.text(x + 2, 73, box.w - 4, "#" + colorText(rgb), Theme::textOn(color), DesignFont::Label, center);
  };
  swatch(17, "Current", colorPicker.original);
  swatch(164, "Preview", colorPicker.preview);

  constexpr const char* labels[][componentCount] = {{"Hue", "Saturation", "Brightness"},
                                                   {"Red", "Green", "Blue"}};
  constexpr int trackX = 21, trackWidth = 278, segments = 48;
  const bool rgbMode = colorPicker.rgbMode;
  for (int component = 0; component < componentCount; ++component) {
    const int y = 101 + component * 32;
    const bool focused = selection == component;
    if (focused) ui.selectionRow({14, y, 292, 29}, true);
    const int value = colorPicker.components[component];
    const int maximum = componentMaximum(component, rgbMode);
    const int trackY = y + 18;
    ui.text(21, y + 2, 158, labels[rgbMode][component], ui.ink, DesignFont::Label);
    ui.text(235, y + 2, 64, std::to_string(value) + (rgbMode ? "" : component == 0 ? "°" : "%"),
            focused && colorPicker.editing ? ui.accent : ui.ink, DesignFont::Label, right);
    auto gradient = colorPicker.components;
    if (!rgbMode && component == 0) gradient[1] = gradient[2] = 100;
    for (int i = 0; i < segments; ++i) {
      gradient[component] = i * maximum / (segments - 1);
      const int x = i * trackWidth / segments;
      ui.fill({trackX + x, trackY, (i + 1) * trackWidth / segments - x, 7},
              lv_color_hex(colorValue(gradient, rgbMode)));
    }
    const int mark = trackX + value * (trackWidth - 1) / maximum;
    ui.fill({mark - 2, trackY - 2, 5, 11}, lv_color_black(), 1);
    ui.fill({mark - 1, trackY - 1, 3, 9}, lv_color_white(), 1);
  }

  const auto button = [&](int item, int x, int w, const char* label) {
    const DesignBox box{x, 203, w, 24};
    const bool focused = item == selection;
    ui.fill(box, focused ? ui.selected : ui.background, 3);
    ui.border(box, focused ? ui.accent : ui.rule, 3);
    ui.text(x + 3, 207, w - 6, label, focused ? ui.accent : ui.ink, DesignFont::Label, center);
  };
  button(modeButton, 17, 84, rgbMode ? "HSV" : "RGB");
  button(hexButton, 108, 84, "Hex");
  button(applyButton, 199, 104, "Apply");
}
