/* HelloRadio V12 trainer pages. GPLv2 or later. */
#include "native_ui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "edgetx.h"
#include "gui_common.h"
#include "hal/adc_driver.h"
#include "input_mapping.h"
#include "strhelpers.h"
#include "trainer.h"

namespace {

enum class FieldId { Mode, Start, End, Frame, Delay, Polarity, OpenRadio,
                     MixMode, MixChannel, MixWeight, Multiplier, Calibrate };

struct Field {
  FieldId key;
  const char* label;
  int low = 0;
  int high = 0;
};

int trainerChannelCount()
{
  return std::clamp<int>(8 + g_model.trainerData.channelsCount, MIN_TRAINER_CHANNELS,
                         MAX_TRAINER_CHANNELS);
}

int stickCount() { return adcGetMaxInputs(ADC_INPUT_MAIN); }

bool usesModuleSbus()
{
  return g_model.trainerData.mode == TRAINER_MODE_MASTER_SBUS_EXTERNAL_MODULE;
}

void drawModuleSbusStatus(v12::Painter& ui, int y)
{
  const char* profile = trainerModuleSbusProfile();
  const char* status = IS_EXTERNAL_MODULE_ENABLED() ? "External RF active" : "Searching...";
  ui.valueRow(y, false, "SBUS receiver", profile ? profile : status, false);
}

int size(bool model)
{
  if (model) return SLAVE_MODE() ? 7 : 2;
  if (SLAVE_MODE()) return 0;
  return stickCount() * 3 + 1 + (g_model.trainerData.mode == TRAINER_MODE_MASTER_TRAINER_JACK);
}

Field fieldForRow(bool model, int row)
{
  if (model) {
    if (row == 0) return {FieldId::Mode, "Trainer mode", TRAINER_MODE_MIN(), TRAINER_MODE_MAX()};
    if (!SLAVE_MODE() || row == 6) return {FieldId::OpenRadio, "Radio trainer mix"};
    const int first = std::clamp<int>(g_model.trainerData.channelsStart, 0,
                                      MAX_OUTPUT_CHANNELS - trainerChannelCount());
    switch (row) {
      case 1: return {FieldId::Start, "First channel", 1, MAX_OUTPUT_CHANNELS - trainerChannelCount() + 1};
      case 2: return {FieldId::End, "Last channel", first + MIN_TRAINER_CHANNELS,
                      std::min(first + MAX_TRAINER_CHANNELS, MAX_OUTPUT_CHANNELS)};
      case 3: return {FieldId::Frame, "PPM frame", (125 - PPM_DEF_PERIOD) / PPM_STEP_SIZE, 35};
      case 4: return {FieldId::Delay, "PPM pulse delay", -4, 10};
      default: return {FieldId::Polarity, "PPM polarity", 0, 1};
    }
  }
  if (row >= stickCount() * 3) {
    if (row == size(false) - 1) return {FieldId::Calibrate, "Capture trainer centers"};
    return {FieldId::Multiplier, "PPM multiplier", -10, 40};
  }
  switch (row % 3) {
    case 0: return {FieldId::MixMode, "Mode", 0, 2};
    case 1: return {FieldId::MixChannel, "Source", 0, 3};
    default: return {FieldId::MixWeight, "Weight", -125, 125};
  }
}

bool isAction(FieldId id) { return id == FieldId::OpenRadio || id == FieldId::Calibrate; }

int read(FieldId id, int row)
{
  const auto& trainer = g_model.trainerData;
  switch (id) {
    case FieldId::Mode: return trainer.mode;
    case FieldId::Start: return trainer.channelsStart + 1;
    case FieldId::End: return trainer.channelsStart + trainerChannelCount();
    case FieldId::Frame: return trainer.frameLength;
    case FieldId::Delay: return trainer.delay;
    case FieldId::Polarity: return trainer.pulsePol;
    case FieldId::Multiplier: return g_eeGeneral.PPM_Multiplier;
    default: break;
  }
  const auto& mix = g_eeGeneral.trainer.mix[inputMappingChannelOrder(row / 3)];
  switch (id) {
    case FieldId::MixMode: return mix.mode;
    case FieldId::MixChannel: return mix.srcChn;
    case FieldId::MixWeight: return mix.studWeight;
    default: return 0;
  }
}

void write(bool model, FieldId id, int row, int value)
{
  if (model) {
    auto& trainer = g_model.trainerData;
    switch (id) {
      case FieldId::Mode: trainer.mode = value; break;
      case FieldId::Start: trainer.channelsStart = value - 1; break;
      case FieldId::End:
        trainer.channelsCount = value - trainer.channelsStart - 8;
        trainer.frameLength = 4 * std::max<int>(0, trainer.channelsCount);
        break;
      case FieldId::Frame: trainer.frameLength = value; break;
      case FieldId::Delay: trainer.delay = value; break;
      case FieldId::Polarity: trainer.pulsePol = value; break;
      default: return;
    }
    storageDirty(EE_MODEL);
  } else {
    if (id == FieldId::Multiplier) {
      g_eeGeneral.PPM_Multiplier = value;
    } else {
      auto& mix = g_eeGeneral.trainer.mix[inputMappingChannelOrder(row / 3)];
      switch (id) {
        case FieldId::MixMode: mix.mode = value; break;
        case FieldId::MixChannel: mix.srcChn = value; break;
        case FieldId::MixWeight: mix.studWeight = value; break;
        default: return;
      }
    }
    storageDirty(EE_GENERAL);
  }
}

std::string valueText(FieldId id, int value)
{
  switch (id) {
    case FieldId::Mode: return getStringAtIndex(STR_VTRAINERMODES, value);
    case FieldId::MixMode: return getStringAtIndex(STR_TRNMODE, value);
    case FieldId::Polarity: return getStringAtIndex(STR_PPM_POL, value);
    case FieldId::MixChannel: return getStringAtIndex(STR_TRNCHN, value);
    case FieldId::Start: case FieldId::End: return "CH" + std::to_string(value);
    case FieldId::Frame:
      return formatNumberAsString(value * PPM_STEP_SIZE + PPM_DEF_PERIOD, PREC1) + " ms";
    case FieldId::Delay: return std::to_string(value * 50 + 300) + " us";
    case FieldId::Multiplier: return formatNumberAsString(value + 10, PREC1);
    case FieldId::MixWeight: return std::to_string(value) + "%";
    default: return "";
  }
}

void drawTrainerMix(v12::Painter& ui, int selection, bool editing, int draft)
{
  constexpr int columnX[] = {109, 176, 241};
  constexpr int columnWidth[] = {61, 58, 65};
  constexpr const char* heading[] = {"MODE", "SOURCE", "WEIGHT"};
  const int count = stickCount();
  const int settingsY = 62 + count * 18;
  const bool valid = isTrainerValid();
  ui.label(17, 43, 82, 14, "STICK", v12::theme.muted(), FONT(XXS));
  for (int i = 0; i < 3; ++i)
    ui.label(columnX[i], 43, columnWidth[i], 14, heading[i], v12::theme.muted(), FONT(XXS));

  for (int row = 0; row < count; ++row) {
    const int y = 58 + row * 18;
    ui.row(y, selection / 3 == row && selection < count * 3);
    ui.label(17, y + 3, 83, 14, getMainControlLabel(inputMappingChannelOrder(row)),
             v12::theme.text(), FONT(XXS));
    for (int col = 0; col < 3; ++col) {
      const int index = row * 3 + col;
      const auto field = fieldForRow(false, index);
      const bool focused = index == selection;
      const int value = focused && editing ? draft : std::clamp(read(field.key, index), field.low, field.high);
      if (focused) {
        ui.line(columnX[col], y + 16, columnX[col] + columnWidth[col] - 4, y + 16, v12::theme.accent());
      }
      ui.label(columnX[col], y + 3, columnWidth[col], 14, valueText(field.key, value).c_str(),
               focused ? v12::theme.accent() : v12::theme.text(), FONT(XXS));
    }
  }

  int liveY = settingsY + 3;
  if (g_model.trainerData.mode == TRAINER_MODE_MASTER_TRAINER_JACK) {
    const bool focused = selection == count * 3;
    const int multiplier = focused && editing ? draft : read(FieldId::Multiplier, selection);
    ui.valueRow(settingsY, focused, "PPM multiplier", valueText(FieldId::Multiplier, multiplier).c_str(),
                focused && editing);
    liveY += 19;
  }
  ui.label(16, liveY, 151, 14, "TRAINER INPUTS", v12::theme.muted(), FONT(XXS));
  ui.label(171, liveY, 132, 14, valid ? "SIGNAL" : "NO SIGNAL",
           valid ? v12::theme.accent() : v12::theme.muted(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
  for (int i = 0; i < 4; ++i) {
    const int x = 8 + i * 77;
    const int y = liveY + 14;
    ui.panel(x, y, 74, 26);
    char name[8];
    snprintf(name, sizeof(name), "CH%d", i + 1);
    ui.label(x + 5, y + 1, 26, 13, name, v12::theme.text(), FONT(XXS));
    if (valid) {
      const int value = 2 * (trainerInput[i] - g_eeGeneral.trainer.calib[i]);
      char reading[10];
      snprintf(reading, sizeof(reading), "%+d%%", calcRESXto100(value));
      ui.label(x + 31, y + 1, 37, 13, reading, v12::theme.text(), FONT(XXS), LV_TEXT_ALIGN_RIGHT);
      ui.positionTrack(x + 6, y + 19, 62, RESX, value);
    } else {
      ui.line(x + 6, y + 19, x + 67, y + 19, v12::theme.outline());
    }
  }
  ui.actionRow(liveY + 43, selection == size(false) - 1, "Capture trainer centers");
  if (usesModuleSbus()) drawModuleSbusStatus(ui, liveY + 63);
}

}  // namespace

void V12NativeUI::openTrainer(bool model)
{
  trainerReturnToModel = screen == Screen::TrainerModel;
  screen = model ? Screen::TrainerModel : Screen::TrainerRadio;
  trainerEditing = false;
  selection = scroll = 0;
  actionMessage.clear();
}

void V12NativeUI::moveTrainer(int direction)
{
  const bool model = screen == Screen::TrainerModel;
  if (trainerEditing) {
    const auto field = fieldForRow(model, selection);
    int candidate = trainerValue + direction;
    if (field.key == FieldId::Mode) {
      while (candidate >= field.low && candidate <= field.high && !isTrainerModeAvailable(candidate))
        candidate += direction;
    }
    if (candidate >= field.low && candidate <= field.high) trainerValue = candidate;
  } else if (model) {
    v12::ListCursor cursor(selection, scroll, size(model), visibleRows(screen));
    cursor.move(direction);
  } else if (size(false)) {
    selection = v12::wrapListIndex(selection + direction, size(false));
  }
}

void V12NativeUI::activateTrainer()
{
  const bool model = screen == Screen::TrainerModel;
  if (!size(model)) return;
  const auto field = fieldForRow(model, selection);
  if (field.key == FieldId::OpenRadio) {
    openTrainer(false);
  } else if (field.key == FieldId::Calibrate) {
    memcpy(g_eeGeneral.trainer.calib, trainerInput, sizeof(g_eeGeneral.trainer.calib));
    storageDirty(EE_GENERAL);
    storageCheck(true);
    actionMessage = "CENTERS CAPTURED";
  } else if (trainerEditing) {
    write(model, field.key, selection, trainerValue);
    storageCheck(true);
    trainerEditing = false;
  } else if ((field.key != FieldId::Mode && field.key != FieldId::MixMode && field.key != FieldId::MixChannel) ||
             !openFieldChoice(field.label, read(field.key, selection), field.low, field.high,
                              [field](int option) { return valueText(field.key, option); },
                              [model, field, row = selection](int option) { write(model, field.key, row, option); },
                              [field](int option) { return field.key != FieldId::Mode || isTrainerModeAvailable(option); })) {
    trainerValue = std::clamp(read(field.key, selection), field.low, field.high);
    trainerEditing = true;
    actionMessage.clear();
  }
}

void V12NativeUI::backTrainer()
{
  if (trainerEditing) {
    trainerEditing = false;
  } else if (screen == Screen::TrainerModel) {
    closeModelBasicsPage();
  } else if (trainerReturnToModel) {
    openTrainer(true);
    selection = size(true) - 1;
  } else {
    closeRadioPage();
  }
}

void V12NativeUI::drawTrainer(lv_draw_ctx_t* ctx)
{
  const bool model = screen == Screen::TrainerModel;
  const int count = size(model);
  auto ui = detailPainter(ctx);
  ui.title(model ? "MODEL TRAINER" : "RADIO TRAINER", nullptr);
  if (!model && count) {
    drawTrainerMix(ui, selection, trainerEditing, trainerValue);
    ui.footer(!actionMessage.empty() ? actionMessage.c_str() : trainerEditing ? "EXIT  CANCEL" : "EXIT  BACK",
              trainerEditing ? "ENTER  SAVE" : "ENTER  SELECT");
    return;
  }
  if (!count)
    ui.label(17, 58, 285, 25, STR_SLAVE, v12::theme.muted(), FONT(XS));
  if (ui.layout() != v12::Design::Fusion)
    ui.label(15, 38, 287, 13, actionMessage.empty() ? "SETTING" : actionMessage.c_str(),
             v12::theme.accent(), FONT(XXS));
  for (int i = 0; i < visibleRows(screen); ++i) {
    const int index = scroll + i;
    if (index >= count) break;
    const auto field = fieldForRow(model, index);
    const bool focused = index == selection;
    const int y = ui.plainListY(i);
    if (isAction(field.key)) {
      ui.actionRow(y, focused, field.label);
    } else {
      const bool editing = focused && trainerEditing;
      const int value = editing ? trainerValue : std::clamp(read(field.key, index), field.low, field.high);
      ui.valueRow(y, focused, field.label, valueText(field.key, value).c_str(), editing);
    }
  }
  if (model && usesModuleSbus()) drawModuleSbusStatus(ui, ui.plainListY(count));
  const bool fusion = ui.layout() == v12::Design::Fusion;
  ui.footer(fusion && !actionMessage.empty() ? actionMessage.c_str() :
            trainerEditing ? "EXIT  CANCEL" : "EXIT  BACK",
            trainerEditing ? "ENTER  SAVE" : "ENTER  SELECT",
            fusion && actionMessage.empty() ? v12::visibleListRange(count, scroll, visibleRows(screen)) :
                                              std::string{});
}
