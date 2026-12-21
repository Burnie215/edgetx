/* HelloRadio V12 AFHDS3 receiver and sensor settings. GPLv2 or later. */
#include "native_ui.h"

#include <algorithm>

#include "edgetx.h"
#include "pulses/afhds3.h"
#include "pulses/afhds3_config.h"
#include "strhelpers.h"

namespace {

enum class Option { Preset, Frequency, Sync, Analog, Bus, Port, Signal, Calibrate, Voltage };

struct ReceiverRow {
  std::string label;
  Option option;
  int index = 0;
};

using afhds3::DirtyConfig;

std::vector<ReceiverRow> receiverRows(int module, bool sensors)
{
  const auto* cfg = afhds3::getConfig(module);
  std::vector<ReceiverRow> rows;
  if (sensors) {
    if (!afhds3::isIbus2Mode(cfg)) return rows;
    const auto online = cfg->others.sensorOnLine;
    if (online & (1 << afhds3::IBUS2_SENSOR_GPS)) {
      rows.push_back({"IMU calibration", Option::Calibrate, DirtyConfig::DC_RX_CMD_CALIB_GYRO});
      rows.push_back({"Reset distance", Option::Calibrate, DirtyConfig::DC_RX_CMD_CALIB_DIST});
    }
    if (online & ((1 << afhds3::IBUS2_SENSOR_GPS) | (1 << afhds3::IBUS2_SENSOR_PRES)))
      rows.push_back({"Reset altitude", Option::Calibrate, DirtyConfig::DC_RX_CMD_CALIB_ALT});
    if (online & (1 << afhds3::IBUS2_SENSOR_IBC))
      rows.push_back({"IBC01 voltage", Option::Voltage});
    return rows;
  }

  const int channels = afhds3::getPhyModeChannels(cfg->v1.PhyMode);
  if (cfg->version == 0) {
    rows = {{"PWM preset", Option::Preset}, {"PWM frequency", Option::Frequency},
            {"PWM synchronization", Option::Sync}, {"CH 1 signal", Option::Analog},
            {"Serial bus", Option::Bus}};
  } else {
    for (int channel = 0; channel < channels; ++channel) {
      const auto name = "CH " + std::to_string(channel + 1);
      rows.push_back({name + " preset", Option::Preset, channel});
      rows.push_back({name + " frequency", Option::Frequency, channel});
      rows.push_back({name + " synchronization", Option::Sync, channel});
    }
    for (int port = 0; port < SES_NPT_NB_MAX_PORTS; ++port)
      rows.push_back({std::string("NP") + char('A' + port), Option::Port, port});
  }
  rows.push_back({"Signal output", Option::Signal});
  return rows;
}

int readOption(int module, const ReceiverRow& row)
{
  const auto* cfg = afhds3::getConfig(module);
  switch (row.option) {
    case Option::Preset: return afhds3::getPwmFreqPreset(module, row.index);
    case Option::Frequency: return afhds3::getPwmCustomFreq(module, row.index);
    case Option::Sync: return cfg->version == 0 ? cfg->v0.PWMFrequency.Synchronized :
                              (cfg->v1.PWMFrequenciesV1.Synchronized >> row.index) & 1;
    case Option::Analog: return cfg->v0.AnalogOutput;
    case Option::Bus: return cfg->others.ExternalBusType;
    case Option::Port: return afhds3::getDisplayPortType(cfg->v1.NewPortTypes[row.index]);
    case Option::Signal: return afhds3::getSignalOutput(cfg);
    case Option::Voltage: return cfg->others.calibData[afhds3::IBUS2_SENSOR_IBC];
    default: return 0;
  }
}

void writeOption(int module, const ReceiverRow& row, int value)
{
  auto* cfg = afhds3::getConfig(module);
  switch (row.option) {
    case Option::Preset: afhds3::setPwmFreqPreset(module, row.index, value); break;
    case Option::Frequency: afhds3::setPwmCustomFreq(module, row.index, value); break;
    case Option::Sync:
      if (cfg->version == 0) {
        cfg->v0.PWMFrequency.Synchronized = value;
        DIRTY_CMD(cfg, DirtyConfig::DC_RX_CMD_FREQUENCY_V0);
      } else {
        const auto bit = uint32_t(1) << row.index;
        const auto mask = cfg->v1.PWMFrequenciesV1.Synchronized;
        cfg->v1.PWMFrequenciesV1.Synchronized = value ? mask | bit : mask & ~bit;
        DIRTY_CMD(cfg, DirtyConfig::DC_RX_CMD_FREQUENCY_V1);
      }
      break;
    case Option::Analog:
      cfg->v0.AnalogOutput = value;
      DIRTY_CMD(cfg, DirtyConfig::DC_RX_CMD_OUT_PWM_PPM_MODE);
      break;
    case Option::Bus:
      cfg->others.ExternalBusType = value;
      DIRTY_CMD(cfg, DirtyConfig::DC_RX_CMD_BUS_TYPE_V0);
      break;
    case Option::Port: afhds3::setPortType(cfg, row.index, value); break;
    case Option::Signal: afhds3::setSignalOutput(cfg, value); break;
    case Option::Calibrate: DIRTY_CMD(cfg, row.index); break;
    case Option::Voltage: cfg->others.calibData[afhds3::IBUS2_SENSOR_IBC] = value; break;
  }
}

int stepOption(int module, const ReceiverRow& row, int current, int direction)
{
  auto* cfg = afhds3::getConfig(module);
  const int next = current + direction;
  switch (row.option) {
    case Option::Preset:
      return std::clamp(next, 0, cfg->version == 0 ? int(afhds3::PWM_PRESET_V0_CUSTOM) :
                                                   int(afhds3::PWM_PRESET_V1_CUSTOM));
    case Option::Frequency: return std::clamp<int>(next, AFHDS3_PWM_FREQ_MIN, AFHDS3_PWM_FREQ_MAX);
    case Option::Analog: return std::clamp<int>(next, afhds3::SES_ANALOG_OUTPUT_PWM, afhds3::SES_ANALOG_OUTPUT_PPM);
    case Option::Bus: return std::clamp(next, 0, 2);
    case Option::Port:
      for (int port = next; port >= afhds3::SES_NPT_PWM && port <= afhds3::SES_NPT_IBUS2; port += direction)
        if (afhds3::isPortTypeAllowed(cfg, row.index, port) || port == readOption(module, row))
          return port;
      return current;
    case Option::Signal: return std::clamp<int>(next, 0, afhds3::getPhyModeChannels(cfg->v1.PhyMode));
    case Option::Voltage: return std::clamp(next, 0, 120);
    default: return current;
  }
}

std::string optionText(int module, const ReceiverRow& row, int value)
{
  switch (row.option) {
    case Option::Preset:
      return getStringAtIndex(afhds3::getConfig(module)->version == 0 ?
                              STR_AFHDS3_PWM_FREQS_V0 : STR_AFHDS3_PWM_FREQS_V1, value);
    case Option::Frequency:
      return afhds3::isPwmFreqCustom(module, row.index) ? std::to_string(value) + " Hz" : "--";
    case Option::Sync: return value ? "ON" : "OFF";
    case Option::Analog: return getStringAtIndex(STR_FLYSKY_PULSE_PROTO, value);
    case Option::Bus: return getStringAtIndex(STR_AFHDS3_BUS_TYPES_V0, value);
    case Option::Port: return getStringAtIndex(STR_AFHDS3_PORT_TYPES_V1, value);
    case Option::Signal: return value ? "CH " + std::to_string(value) : "OFF";
    case Option::Calibrate: return "RUN";
    case Option::Voltage: return std::to_string(value / 10) + "." + std::to_string(value % 10) + " V";
  }
  return {};
}
}  // namespace

void V12NativeUI::openAfhds(bool sensors)
{
  afhdsSensors = sensors;
  afhdsParentRow = selection;
  rfEditing = false;
  if (!sensors) {
    afhds3::applyModelConfig(rfModule);
    afhds3::resetPwmFreqPresets(rfModule);
  }
  v12::rfStop(rfModule);
  screen = Screen::Afhds;
  selection = scroll = 0;
  actionMessage.clear();
}

void V12NativeUI::moveAfhds(int direction)
{
  const auto rows = receiverRows(rfModule, afhdsSensors);
  if (rows.empty()) return;
  if (rfEditing) {
    if (selection < int(rows.size()) && rows[selection].label == afhdsEditLabel)
      afhdsValue = stepOption(rfModule, rows[selection], afhdsValue, direction);
    return;
  }
  v12::ListCursor cursor(selection, scroll, rows.size(), visibleRows(screen));
  cursor.move(direction);
}

void V12NativeUI::activateAfhds()
{
  const auto rows = receiverRows(rfModule, afhdsSensors);
  if (selection >= int(rows.size())) {
    rfEditing = false;
    return;
  }
  const auto& row = rows[selection];
  if (row.option == Option::Frequency && !afhds3::isPwmFreqCustom(rfModule, row.index)) return;
  if (rfEditing) {
    if (row.label == afhdsEditLabel) writeOption(rfModule, row, afhdsValue);
    rfEditing = false;
  } else if (row.option == Option::Calibrate) {
    writeOption(rfModule, row, 0);
    actionMessage = "COMMAND QUEUED";
  } else if (row.option == Option::Sync) {
    writeOption(rfModule, row, !readOption(rfModule, row));
  } else {
    afhdsValue = readOption(rfModule, row);
    const int module = rfModule;
    const auto* cfg = afhds3::getConfig(module);
    int minimum = 0;
    int maximum = 0;
    switch (row.option) {
      case Option::Preset:
        maximum = cfg->version == 0 ? int(afhds3::PWM_PRESET_V0_CUSTOM) : int(afhds3::PWM_PRESET_V1_CUSTOM);
        break;
      case Option::Bus: maximum = 2; break;
      case Option::Signal: maximum = afhds3::getPhyModeChannels(cfg->v1.PhyMode); break;
      case Option::Port:
        minimum = afhds3::SES_NPT_PWM;
        maximum = afhds3::SES_NPT_IBUS2;
        break;
      default: break;
    }
    const auto allowed = [module, row](int option) {
      return row.option != Option::Port || option == readOption(module, row) ||
             afhds3::isPortTypeAllowed(afhds3::getConfig(module), row.index, option);
    };
    if (openFieldChoice(row.label.c_str(), afhdsValue, minimum, maximum,
                        [module, row](int option) { return optionText(module, row, option); },
                        [module, row, allowed](int option) { if (allowed(option)) writeOption(module, row, option); },
                        allowed)) return;
    afhdsEditLabel = row.label;
    rfEditing = true;
  }
}

void V12NativeUI::backAfhds()
{
  if (rfEditing) {
    rfEditing = false;
    return;
  }
  screen = Screen::RfModule;
  selection = afhdsParentRow;
  scroll = std::max(0, selection - visibleRows(screen) + 1);
  actionMessage.clear();
}

void V12NativeUI::drawAfhds(lv_draw_ctx_t* ctx)
{
  const auto rows = receiverRows(rfModule, afhdsSensors);
  auto ui = detailPainter(ctx);
  ui.title(afhdsSensors ? "AFHDS3 SENSORS" : "AFHDS3 RECEIVER",
           rfModule == INTERNAL_MODULE ? "INTERNAL RF" : "EXTERNAL RF");
  if (rows.empty()) {
    ui.label(15, 55, 285, 24, afhds3::isIbus2Mode(afhds3::getConfig(rfModule)) ?
             "No configurable sensors detected" : "iBUS2 is required", v12::theme.muted());
  }
  for (int i = 0; i < visibleRows(screen) && scroll + i < int(rows.size()); ++i) {
    const int index = scroll + i;
    const auto& row = rows[index];
    const bool edit = rfEditing && selection == index && row.label == afhdsEditLabel;
    const auto value = optionText(rfModule, row, edit ? afhdsValue : readOption(rfModule, row));
    ui.valueRow(ui.plainListY(i), selection == index, row.label.c_str(),
                value.c_str(), edit, row.option == Option::Calibrate);
  }
  ui.footer(actionMessage.empty() ? (rfEditing ? "EXIT  CANCEL" : "EXIT  RF") : actionMessage.c_str(),
            rfEditing ? "ENTER  SAVE" : "ENTER  EDIT");
}
