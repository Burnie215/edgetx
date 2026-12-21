/* HelloRadio V12 USB joystick settings. GPLv2 or later. */
#include "native_ui.h"

#include <algorithm>
#include <cstring>

#include "edgetx.h"
#include "native_modal.h"
#include "strhelpers.h"
#include "usb_joystick.h"

namespace {

constexpr int firstChannelRow = 4;
enum class UsbKey { Ext, Interface, Cut, Mode, Reverse, Param, Positions, Button };

struct UsbField {
  UsbKey key;
  const char* text;
  int max;
  const char* const* names = nullptr;
};

int usbSetupCount()
{
  return usbJoystickExtMode() ? firstChannelRow + USBJ_MAX_JOYSTICK_CHANNELS : 2;
}

int usbChannelFieldCount(USBJoystickChData& channel)
{
  if (channel.mode == USBJOYS_CH_BUTTON) return 5;
  return channel.mode == USBJOYS_CH_AXIS || channel.mode == USBJOYS_CH_SIM ? 3 : 2;
}

UsbField usbField(bool channelPage, int row, USBJoystickChData& channel)
{
  if (!channelPage) {
    if (row == 0) return {UsbKey::Ext, STR_USBJOYSTICK_EXTMODE, 1, STR_VUSBJOYSTICK_EXTMODE};
    if (row == 1) return {UsbKey::Interface, STR_USBJOYSTICK_IF_MODE, USBJOYS_LAST, STR_VUSBJOYSTICK_IF_MODE};
    return {UsbKey::Cut, STR_USBJOYSTICK_CIRC_COUTOUT, USBJOYS_CC_LAST, STR_VUSBJOYSTICK_CIRC_COUTOUT};
  }
  if (row == 0) return {UsbKey::Mode, STR_USBJOYSTICK_CH_MODE, USBJOYS_CH_LAST, STR_VUSBJOYSTICK_CH_MODE};
  if (row == 1) return {UsbKey::Reverse, STR_USBJOYSTICK_CH_INVERSION, 1};
  if (channel.mode == USBJOYS_CH_AXIS)
    return {UsbKey::Param, STR_USBJOYSTICK_CH_AXIS, USBJOYS_AXIS_LAST, STR_VUSBJOYSTICK_CH_AXIS};
  if (channel.mode == USBJOYS_CH_SIM)
    return {UsbKey::Param, STR_USBJOYSTICK_CH_SIM, USBJOYS_SIM_LAST, STR_VUSBJOYSTICK_CH_SIM};
  if (row == 2) return {UsbKey::Param, STR_USBJOYSTICK_CH_BTNMODE, USBJOYS_BTN_MODE_LAST, STR_VUSBJOYSTICK_CH_BTNMODE};
  if (row == 3) return {UsbKey::Positions, STR_USBJOYSTICK_CH_SWPOS, 7, STR_VUSBJOYSTICK_CH_SWPOS};
  return {UsbKey::Button, STR_USBJOYSTICK_CH_BTNNUM, USBJ_BUTTON_SIZE - 1};
}

int usbRead(UsbKey key, USBJoystickChData& channel)
{
  switch (key) {
    case UsbKey::Ext: return g_model.usbJoystickExtMode;
    case UsbKey::Interface: return g_model.usbJoystickIfMode;
    case UsbKey::Cut: return g_model.usbJoystickCircularCut;
    case UsbKey::Mode: return channel.mode;
    case UsbKey::Reverse: return channel.inversion;
    case UsbKey::Param: return channel.param;
    case UsbKey::Positions: return channel.switch_npos;
    case UsbKey::Button: return channel.btn_num;
  }
  return 0;
}

void flushUsbSettings()
{
  storageDirty(EE_MODEL);
  storageCheck(true);
}

void usbWrite(UsbKey key, USBJoystickChData& channel, int value)
{
  switch (key) {
    case UsbKey::Ext: g_model.usbJoystickExtMode = value; break;
    case UsbKey::Interface: g_model.usbJoystickIfMode = value; break;
    case UsbKey::Cut: g_model.usbJoystickCircularCut = value; break;
    case UsbKey::Mode:
      if (channel.mode != value) {
        channel.mode = value;
        channel.param = 0;
      }
      break;
    case UsbKey::Reverse: channel.inversion = value; break;
    case UsbKey::Param:
      channel.param = value;
      if (channel.mode == USBJOYS_CH_BUTTON) {
        if (value == USBJOYS_BTN_MODE_SW_EMU) channel.switch_npos = 0;
        if (value == USBJOYS_BTN_MODE_DELTA) channel.switch_npos = 1;
      }
      break;
    case UsbKey::Positions: channel.switch_npos = value; break;
    case UsbKey::Button: channel.btn_num = value; break;
  }
  flushUsbSettings();
}

bool usbPositionEditable(USBJoystickChData& channel)
{
  return channel.param != USBJOYS_BTN_MODE_SW_EMU && channel.param != USBJOYS_BTN_MODE_DELTA;
}

bool usbCollision(int index, USBJoystickChData& ch)
{
  return ch.mode == USBJOYS_CH_BUTTON ? isUSBBtnNumCollision(index) :
         ch.mode == USBJOYS_CH_AXIS ? isUSBAxisCollision(index) :
         ch.mode == USBJOYS_CH_SIM ? isUSBSimCollision(index) : false;
}

}  // namespace

void V12NativeUI::openUsbJoystick()
{
  screen = Screen::UsbJoystick;
  selection = scroll = 0;
  usbEditing = false;
}

bool V12NativeUI::moveUsbJoystick(int direction)
{
  const bool channelPage = screen == Screen::UsbChannel;
  if (!channelPage && screen != Screen::UsbJoystick) return false;
  auto& channel = *usbJChAddress(usbChannel);
  if (usbEditing) {
    usbDraftValue = std::clamp(usbDraftValue + direction, 0, usbField(channelPage, selection, channel).max);
  } else {
    const int count = channelPage ? usbChannelFieldCount(channel) + 1 : usbSetupCount();
    v12::ListCursor cursor(selection, scroll, count, visibleRows(screen));
    cursor.move(direction);
  }
  return true;
}

bool V12NativeUI::activateUsbJoystick()
{
  const bool channelPage = screen == Screen::UsbChannel;
  if (!channelPage && screen != Screen::UsbJoystick) return false;
  auto& channel = *usbJChAddress(usbChannel);
  if (!channelPage && selection >= firstChannelRow) {
    usbChannel = selection - firstChannelRow;
    screen = Screen::UsbChannel;
    selection = scroll = 0;
  } else if (!channelPage && (selection == 3 || (!usbJoystickExtMode() && selection == 1))) {
    if (usbJoystickSettingsChanged()) onUSBJoystickModelChanged();
  } else if (channelPage && selection == usbChannelFieldCount(channel)) {
    if (v12::confirm("CLEAR USB CHANNEL", "Clear the USB assignment for this channel?", true, {})) {
      memset(&channel, 0, sizeof(channel));
      flushUsbSettings();
      selection = scroll = 0;
    }
  } else {
    const auto field = usbField(channelPage, selection, channel);
    if (field.key == UsbKey::Positions && !usbPositionEditable(channel)) return true;
    if (field.key == UsbKey::Reverse) {
      usbWrite(field.key, channel, !channel.inversion);
    } else if (usbEditing) {
      usbWrite(field.key, channel, usbDraftValue);
      usbEditing = false;
    } else if (!field.names ||
               !openFieldChoice(field.text, usbRead(field.key, channel), 0, field.max,
                                [field](int option) { return std::string(getStringAtIndex(field.names, option)); },
                                [field, index = usbChannel](int option) { usbWrite(field.key, *usbJChAddress(index), option); })) {
      usbDraftValue = std::clamp(usbRead(field.key, channel), 0, field.max);
      usbEditing = true;
    }
  }
  return true;
}

bool V12NativeUI::backUsbJoystick()
{
  if (screen != Screen::UsbJoystick && screen != Screen::UsbChannel) return false;
  if (usbEditing) {
    usbEditing = false;
  } else if (screen == Screen::UsbChannel) {
    screen = Screen::UsbJoystick;
    selection = firstChannelRow + usbChannel;
    scroll = std::max(0, selection - visibleRows(screen) + 1);
  } else {
    closeModelBasicsPage();
  }
  return true;
}

bool V12NativeUI::drawUsbJoystick(lv_draw_ctx_t* ctx)
{
  const bool channelPage = screen == Screen::UsbChannel;
  if (!channelPage && screen != Screen::UsbJoystick) return false;
  auto& channel = *usbJChAddress(usbChannel);
  const std::string name = channelPage ? getSourceString(MIXSRC_FIRST_CH + usbChannel) : "";
  const int count = channelPage ? usbChannelFieldCount(channel) + 1 : usbSetupCount();
  auto ui = detailPainter(ctx);
  ui.title("USB JOYSTICK", name.c_str());
  const bool collision = channelPage && usbCollision(usbChannel, channel);
  if (ui.layout() != v12::Design::Fusion)
    ui.label(15, 38, 287, 13, collision ? "ASSIGNMENT CONFLICT" : "SETTING", v12::theme.accent(), FONT(XXS));
  for (int i = 0; i < visibleRows(screen); ++i) {
    const int row = scroll + i;
    if (row >= count) break;
    const int y = collision && ui.layout() != v12::Design::Fusion ?
                  v12::ListMetrics::y(i) : ui.plainListY(i);
    const bool focused = selection == row;
    if (!channelPage && row >= firstChannelRow) {
      const auto index = row - firstChannelRow;
      auto& ch = *usbJChAddress(index);
      const std::string label = getSourceString(MIXSRC_FIRST_CH + index);
      auto mode = getStringAtIndex(STR_VUSBJOYSTICK_CH_MODE, std::clamp<int>(ch.mode, 0, USBJOYS_CH_LAST));
      if (usbCollision(index, ch)) mode += " !";
      ui.valueRow(y, focused, label.c_str(), mode.c_str(), false, true);
    } else if (!channelPage && (row == 3 || (!usbJoystickExtMode() && row == 1))) {
      ui.actionRow(y, focused, STR_USBJOYSTICK_APPLY_CHANGES, nullptr, usbJoystickSettingsChanged());
    } else if (channelPage && row == usbChannelFieldCount(channel)) {
      ui.actionRow(y, focused, "Clear assignment");
    } else {
      const auto field = usbField(channelPage, row, channel);
      const int val = usbEditing && focused ? usbDraftValue : std::clamp(usbRead(field.key, channel), 0, field.max);
      if (field.key == UsbKey::Reverse) {
        ui.checkRow(y, focused, field.text, val != 0);
      } else {
        const auto value = field.names ? getStringAtIndex(field.names, val) : std::to_string(val);
        ui.valueRow(y, focused, field.text, value.c_str(), usbEditing && focused);
      }
    }
  }
  if (!usbEditing && collision && ui.layout() == v12::Design::Fusion) ui.notice("ASSIGNMENT CONFLICT");
  ui.footer(usbEditing ? "EXIT  CANCEL" : "EXIT  BACK", usbEditing ? "ENTER  SAVE" : "ENTER  EDIT");
  return true;
}
