/* HelloRadio V12 RF module data adapter. GPLv2 or later. */
#include "model_rf.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "edgetx.h"
#include "gui_common.h"
#include "mixer_scheduler.h"
#include "pulses/modules_helpers.h"
#include "settings_fields.h"
#include "storage/modelslist.h"
#include "strhelpers.h"
#if defined(MULTIMODULE)
#include "io/multi_protolist.h"
#endif
#if defined(AFHDS3)
#include "pulses/afhds3.h"
#include "pulses/afhds3_config.h"
#include "pulses/flysky.h"
#endif

namespace v12 {

namespace {

const char* typeName(int type)
{
  static const char* names[] = {
    "Off", "PPM", "XJT", "ISRM", "DSM2", "Crossfire", "Multi",
    "R9M", "R9M ACCESS", "R9M Lite", "R9M Lite ACCESS", "Ghost",
    "R9M Lite Pro", "SBUS", "XJT Lite", "AFHDS2A", "AFHDS3", "DSMP"
  };
  return type >= 0 && type < static_cast<int>(sizeof(names) / sizeof(*names))
             ? names[type] : "Unknown";
}

const char* subtypeName(int module, int value)
{
  if (isModuleXJT(module)) {
    static const char* names[] = {"ACCST D16", "ACCST D8", "LR12"};
    return value >= 0 && value <= 2 ? names[value] : "Unknown";
  }
  if (isModuleISRM(module)) {
    static const char* names[] = {"ACCESS", "ACCST D16"};
    return value >= 0 && value <= 1 ? names[value] : "Unknown";
  }
  if (isModuleDSM2(module)) {
    static const char* names[] = {"LP45", "DSM2", "DSMX"};
    return value >= 0 && value <= 2 ? names[value] : "Unknown";
  }
  if (isModulePPM(module))
    return value == PPM_PROTO_TLM_NONE ? "No telemetry" :
           value == PPM_PROTO_TLM_MLINK ? "M-Link" : "S.Port";
  if (isModuleSBUS(module))
    return value == SBUS_PROTO_TLM_NONE ? "No telemetry" : "S.Port";
  if (isModuleR9MNonAccess(module)) {
    static const char* names[] = {"FCC", "EU", "EU+", "AU+"};
    return value >= 0 && value <= 3 ? names[value] : "Unknown";
  }
  return "Protocol";
}

}  // namespace

std::vector<RfField> rfFields(int module)
{
  std::vector<RfField> fields = {{RfKey::Type, RfKind::Choice, "Module type"}};
  if (g_model.moduleData[module].type == MODULE_TYPE_NONE) return fields;
  if (isModuleXJT(module) || isModuleISRM(module) || isModuleDSM2(module) ||
      isModulePPM(module) || isModuleSBUS(module) || isModuleR9MNonAccess(module))
    fields.push_back({RfKey::SubType, RfKind::Choice, "Protocol"});
#if defined(EXTERNAL_ANTENNA)
  if (module == INTERNAL_MODULE && g_eeGeneral.antennaMode == ANTENNA_MODE_PER_MODEL
#if !defined(INTMODULE_ANTSEL_GPIO)
      && isModuleXJT(module)
#endif
  ) fields.push_back({RfKey::Antenna, RfKind::Choice, "Antenna"});
#endif
  if (!IS_RX_MULTI(module)) {
    fields.push_back({RfKey::FirstChannel, RfKind::Number, "First channel", 1,
                      MAX_OUTPUT_CHANNELS});
    if (minModuleChannels(module) < maxModuleChannels(module))
      fields.push_back({RfKey::LastChannel, RfKind::Number, "Last channel", 1,
                        MAX_OUTPUT_CHANNELS});
  }
  if (isModuleModelIndexAvailable(module))
    fields.push_back({RfKey::ReceiverId, RfKind::Number, "Receiver ID", 0,
                      getMaxRxNum(module)});
  if (isModuleFailsafeAvailable(module)) {
    fields.push_back({RfKey::Failsafe, RfKind::Choice, "Failsafe"});
    if (g_model.moduleData[module].failsafeMode == FAILSAFE_CUSTOM) {
      fields.push_back({RfKey::CustomFailsafe, RfKind::Action, "Channel values"});
      fields.push_back({RfKey::CaptureFailsafe, RfKind::Action, "Capture outputs"});
    }
  }
  if (isModulePPM(module)) {
    fields.push_back({RfKey::PpmFrame, RfKind::Number, "PPM frame", -40, 100});
    fields.push_back({RfKey::PpmDelay, RfKind::Number, "PPM delay", -20, 20});
    fields.push_back({RfKey::PpmPolarity, RfKind::Toggle, "PPM polarity"});
    fields.push_back({RfKey::PpmOutput, RfKind::Toggle, "PPM output"});
  }
  if (isModuleSBUS(module)) {
    fields.push_back({RfKey::SbusRefresh, RfKind::Number, "SBUS refresh", -40, 40});
    fields.push_back({RfKey::SbusInverted, RfKind::Toggle, "SBUS inverted"});
  }
  if (isModuleGhost(module))
    fields.push_back({RfKey::GhostRaw12, RfKind::Toggle, "Raw 12 bits"});
#if defined(DSMP)
  if (isModuleDSMP(module)) {
    fields.push_back({RfKey::Status, RfKind::ReadOnly, "Module status"});
    fields.push_back({RfKey::DsmpAetr, RfKind::Toggle, "Enable AETR order"});
  }
#endif
#if defined(AFHDS3)
  if (isModuleAFHDS3(module)) {
    fields.push_back({RfKey::Status, RfKind::ReadOnly, "Module status"});
    const auto kind = afhds3::getConfig(module)->others.isConnected ? RfKind::ReadOnly : RfKind::Choice;
    fields.push_back({RfKey::AfhdsPhy, kind, "Air interface", 0, afhds3::PHYMODE_MAX});
    fields.push_back({RfKey::AfhdsRegion, kind, "Region", afhds3::LNK_ES_CE, afhds3::LNK_ES_FCC});
    if (module == EXTERNAL_MODULE)
      fields.push_back({RfKey::AfhdsPower, RfKind::Choice, "RF power", 0, AFHDS3_FRM303_POWER_MAX});
    fields.push_back({RfKey::AfhdsReceiver, RfKind::Action, "Receiver outputs"});
    fields.push_back({RfKey::AfhdsSensors, RfKind::Action, "Receiver sensors"});
  }
#endif
#if defined(CROSSFIRE)
  if (isModuleCrossfire(module)) {
    fields.push_back({RfKey::Status, RfKind::ReadOnly, "Refresh rate"});
    if (module == EXTERNAL_MODULE)
      fields.push_back({RfKey::CrsfBaud, RfKind::Choice, "Baud rate"});
    const bool arming = CRSF_ELRS_MIN_VER(module, 4, 0);
    fields.push_back({RfKey::CrsfArmingMode, arming ? RfKind::Choice : RfKind::ReadOnly, "Arming mode"});
    fields.push_back({RfKey::CrsfArmingSwitch,
        arming && g_model.moduleData[module].crsf.crsfArmingMode == ARMING_MODE_SWITCH ?
        RfKind::Choice : RfKind::ReadOnly, "Arming switch"});
  }
#endif
#if defined(MULTIMODULE)
  if (isModuleMultimodule(module)) {
    const auto& data = g_model.moduleData[module];
    fields.push_back({RfKey::Status, RfKind::ReadOnly, "Module status"});
    fields.push_back({RfKey::MultiProtocol, RfKind::Choice, "RF protocol"});
    const auto* protocol = MultiRfProtocols::instance(module)->getProto(data.multi.rfProtocol);
    if (protocol && !protocol->subProtos.empty())
      fields.push_back({RfKey::MultiSubtype, RfKind::Choice, "Subtype"});
    if (protocol && getMultiOptionTitleStatic(module)) {
      int8_t minimum, maximum;
      getMultiOptionValues(protocol->proto, minimum, maximum);
      fields.push_back({RfKey::MultiOption, RfKind::Number, getMultiOptionTitleStatic(module), minimum, maximum});
    }
    if (isModuleMultimoduleDSM2(module))
      fields.push_back({RfKey::MultiServoRate, RfKind::Toggle, "11 ms servo rate"});
    else if (!IS_RX_MULTI(module))
      fields.push_back({RfKey::MultiAutobind, RfKind::Toggle, "Auto bind"});
    if (isMultiProtocolDSMCloneAvailable(module))
      fields.push_back({RfKey::MultiClone, RfKind::Toggle, "DSM clone"});
    fields.push_back({RfKey::MultiLowPower, RfKind::Toggle, "Low power"});
    fields.push_back({RfKey::MultiTelemetryOff, RfKind::Toggle, "Disable telemetry"});
    if (protocol && protocol->supportsDisableMapping())
      fields.push_back({RfKey::MultiMappingOff, RfKind::Toggle, "Disable channel map"});
  }
#endif
  if (isModuleBindRangeAvailable(module) || isModuleCrossfire(module))
    fields.push_back({RfKey::Bind, RfKind::Action, "Bind receiver"});
  if (isModuleRangeAvailable(module))
    fields.push_back({RfKey::Range, RfKind::Action, "Range check"});
  if (isModuleR9MNonAccess(module)) {
    fields.push_back({RfKey::R9mPower, RfKind::Choice, "RF power"});
    fields.push_back({RfKey::ModuleTelemetry, RfKind::ReadOnly, "Module telemetry"});
  }
  return fields;
}

std::vector<int> rfChoices(int module, const RfField& field)
{
  std::vector<int> result;
  if (field.key == RfKey::Type) {
    for (int type = MODULE_TYPE_NONE; type < MODULE_TYPE_COUNT; ++type)
      if (type == MODULE_TYPE_NONE ||
          (module == INTERNAL_MODULE ? isInternalModuleAvailable(type)
                                     : isExternalModuleAvailable(type)))
        result.push_back(type);
  } else if (field.key == RfKey::Failsafe) {
    for (int mode = FAILSAFE_NOT_SET; mode <= FAILSAFE_LAST; ++mode)
      result.push_back(mode);
  } else if (field.key == RfKey::Antenna) {
    result = {ANTENNA_MODE_INTERNAL, ANTENNA_MODE_ASK, ANTENNA_MODE_EXTERNAL};
  } else if (field.key == RfKey::R9mPower) {
    const int last = isModuleR9M_LBT(module) ? int(R9M_LBT_POWER_MAX) : int(R9M_FCC_POWER_MAX);
    for (int power = 0; power <= last; ++power) result.push_back(power);
  } else if (field.key == RfKey::SubType) {
    int last = isModuleXJT(module) ? MODULE_SUBTYPE_PXX1_LAST :
               isModuleISRM(module) ? MODULE_SUBTYPE_ISRM_PXX2_ACCST_D16 :
               isModuleDSM2(module) ? DSM2_PROTO_DSMX :
               isModulePPM(module) ? PPM_PROTO_TLM_SPORT :
               isModuleSBUS(module) ? SBUS_PROTO_TLM_SPORT :
               isModuleR9MNonAccess(module) ? MODULE_SUBTYPE_R9M_LAST : 0;
    for (int i = 0; i <= last; ++i) result.push_back(i);
  } else if (field.key == RfKey::BindMode) {
    const bool telemetry = isTelemAllowedOnBind(module);
    if (telemetry) result.push_back(0);
    result.push_back(1);
    if (isBindCh9To16Allowed(module)) {
      if (telemetry) result.push_back(2);
      result.push_back(3);
    }
#if defined(AFHDS3)
  } else if (field.key == RfKey::AfhdsPhy || field.key == RfKey::AfhdsRegion ||
             field.key == RfKey::AfhdsPower) {
    for (int i = field.minimum; i <= field.maximum; ++i) result.push_back(i);
#endif
#if defined(CROSSFIRE)
  } else if (field.key == RfKey::CrsfBaud) {
    for (int i = 0; i <= int(CROSSFIRE_MAX_EXTERNAL_BAUDRATE); ++i) result.push_back(i);
  } else if (field.key == RfKey::CrsfArmingMode) {
    result = {ARMING_MODE_CH5, ARMING_MODE_SWITCH};
  } else if (field.key == RfKey::CrsfArmingSwitch) {
    for (int i = SWSRC_FIRST; i <= SWSRC_LAST; ++i)
      if (isSwitchAvailableForArming(i)) result.push_back(i);
#endif
#if defined(MULTIMODULE)
  } else if (field.key == RfKey::MultiProtocol) {
    MultiRfProtocols::instance(module)->fillList([&](const MultiRfProtocols::RfProto& proto) {
      result.push_back(proto.proto);
    });
  } else if (field.key == RfKey::MultiSubtype) {
    const auto* proto = MultiRfProtocols::instance(module)->getProto(g_model.moduleData[module].multi.rfProtocol);
    if (proto)
      for (int i = 0; i < static_cast<int>(proto->subProtos.size()); ++i) result.push_back(i);
#endif
  }
  return result;
}

int rfRead(int module, RfKey key)
{
  auto& data = g_model.moduleData[module];
  switch (key) {
    case RfKey::Type: return data.type;
    case RfKey::SubType: return data.subType;
    case RfKey::FirstChannel: return data.channelsStart + 1;
    case RfKey::LastChannel: return data.channelsStart + sentModuleChannels(module);
    case RfKey::ReceiverId: return g_model.header.modelId[module];
    case RfKey::Failsafe: return data.failsafeMode;
    case RfKey::Antenna:
      return data.antennaMode == ANTENNA_MODE_PER_MODEL ? ANTENNA_MODE_INTERNAL : data.antennaMode;
    case RfKey::R9mPower: return data.pxx.power;
    case RfKey::PpmFrame: return data.ppm.frameLength;
    case RfKey::PpmDelay: return data.ppm.delay;
    case RfKey::PpmPolarity: return data.ppm.pulsePol;
    case RfKey::PpmOutput: return data.ppm.outputType;
    case RfKey::SbusRefresh: return data.sbus.refreshRate;
    case RfKey::SbusInverted: return !data.sbus.noninverted;
    case RfKey::GhostRaw12: return data.ghost.raw12bits;
#if defined(DSMP)
    case RfKey::DsmpAetr: return data.dsmp.enableAETR;
#endif
#if defined(AFHDS3)
    case RfKey::AfhdsPhy: return data.afhds3.phyMode;
    case RfKey::AfhdsRegion: return data.afhds3.emi;
    case RfKey::AfhdsPower: return data.afhds3.rfPower;
#endif
#if defined(CROSSFIRE)
    case RfKey::CrsfBaud: return CROSSFIRE_STORE_TO_INDEX(data.crsf.telemetryBaudrate);
    case RfKey::CrsfArmingMode: return data.crsf.crsfArmingMode;
    case RfKey::CrsfArmingSwitch: return data.crsf.crsfArmingTrigger;
#endif
#if defined(MULTIMODULE)
    case RfKey::MultiProtocol: return data.multi.rfProtocol;
    case RfKey::MultiSubtype: return data.subType;
    case RfKey::MultiOption: return data.multi.optionValue;
    case RfKey::MultiAutobind: return data.multi.autoBindMode;
    case RfKey::MultiLowPower: return data.multi.lowPowerMode;
    case RfKey::MultiTelemetryOff: return data.multi.disableTelemetry;
    case RfKey::MultiMappingOff: return data.multi.disableMapping;
    case RfKey::MultiServoRate: return (data.multi.optionValue & 2) != 0;
    case RfKey::MultiClone: return (data.multi.optionValue & 4) != 0;
#endif
    default: return 0;
  }
}

void rfWrite(int module, RfKey key, int value)
{
  auto& data = g_model.moduleData[module];
  switch (key) {
    case RfKey::Type: setModuleType(module, value); break;
    case RfKey::SubType:
      data.subType = value;
      if (isModuleXJT(module)) {
        data.channelsStart = 0;
        data.channelsCount = defaultModuleChannels_M8(module);
      }
      break;
    case RfKey::FirstChannel:
      data.channelsStart = std::clamp(value - 1, 0,
                                      MAX_OUTPUT_CHANNELS - sentModuleChannels(module));
      break;
    case RfKey::LastChannel:
      data.channelsCount = std::clamp(value - data.channelsStart - 8,
                                      minModuleChannels(module) - 8,
                                      std::min<int>(maxModuleChannels(module),
                                               MAX_OUTPUT_CHANNELS - data.channelsStart) - 8);
      if (isModulePPM(module)) data.ppm.frameLength = 4 * std::max<int>(0, data.channelsCount);
      break;
    case RfKey::ReceiverId:
      g_model.header.modelId[module] = value;
      modelCellManager.updateCurrentModelCell();
#if defined(CROSSFIRE)
      if (isModuleCrossfire(module)) moduleState[module].counter = CRSF_FRAME_MODELID;
#endif
      break;
    case RfKey::Failsafe: data.failsafeMode = value; break;
    case RfKey::R9mPower: data.pxx.power = value; break;
#if defined(EXTERNAL_ANTENNA)
    case RfKey::Antenna:
      setAntennaModeWithConfirm(value, EE_MODEL, [&data](int8_t mode) { data.antennaMode = mode; });
      return;
#endif
    case RfKey::PpmFrame: data.ppm.frameLength = value; break;
    case RfKey::PpmDelay: data.ppm.delay = value; break;
    case RfKey::PpmPolarity: data.ppm.pulsePol = value; break;
    case RfKey::PpmOutput: data.ppm.outputType = value; break;
    case RfKey::SbusRefresh: data.sbus.refreshRate = value; break;
    case RfKey::SbusInverted: data.sbus.noninverted = !value; break;
    case RfKey::GhostRaw12: data.ghost.raw12bits = value; break;
#if defined(DSMP)
    case RfKey::DsmpAetr: data.dsmp.enableAETR = value; break;
#endif
#if defined(AFHDS3)
    case RfKey::AfhdsPhy: data.afhds3.phyMode = value; break;
    case RfKey::AfhdsRegion: data.afhds3.emi = value; break;
    case RfKey::AfhdsPower:
      data.afhds3.rfPower = value;
      afhds3::getConfig(module)->others.dirtyFlag |= uint32_t(1) << afhds3::DirtyConfig::DC_RX_CMD_TX_PWR;
      break;
#endif
#if defined(CROSSFIRE)
    case RfKey::CrsfBaud:
      data.crsf.telemetryBaudrate = CROSSFIRE_INDEX_TO_STORE(value);
      restartModule(module);
      break;
    case RfKey::CrsfArmingMode: data.crsf.crsfArmingMode = value; break;
    case RfKey::CrsfArmingSwitch: data.crsf.crsfArmingTrigger = value; break;
#endif
#if defined(MULTIMODULE)
    case RfKey::MultiProtocol:
      if (data.multi.rfProtocol == value) return;
      data.multi.rfProtocol = value;
      data.subType = 0;
      resetMultiProtocolsOptions(module);
      getMultiModuleStatus(module).invalidate();
      break;
    case RfKey::MultiSubtype:
      if (data.subType == value) return;
      data.subType = value;
      resetMultiProtocolsOptions(module);
      break;
    case RfKey::MultiOption: data.multi.optionValue = value; break;
    case RfKey::MultiAutobind: data.multi.autoBindMode = value; break;
    case RfKey::MultiLowPower: data.multi.lowPowerMode = value; break;
    case RfKey::MultiTelemetryOff: data.multi.disableTelemetry = value; break;
    case RfKey::MultiMappingOff: data.multi.disableMapping = value; break;
    case RfKey::MultiServoRate:
      data.multi.optionValue = (data.multi.optionValue & ~2) | (value << 1);
      break;
    case RfKey::MultiClone:
      data.multi.optionValue = (data.multi.optionValue & ~4) | (value << 2);
      break;
#endif
    default: return;
  }
  storageDirty(EE_MODEL);
}

std::string rfText(int module, const RfField& field)
{
  int value = rfRead(module, field.key);
  if (field.kind == RfKind::Choice) return rfChoiceText(module, field.key, value);
  if (field.kind == RfKind::ReadOnly) {
    if (field.key == RfKey::ModuleTelemetry)
      return modulePortHasRx(module) ? STR_MODULE_TELEM_ON : STR_DISABLE_INTERNAL;
#if defined(AFHDS3)
    if (field.key == RfKey::AfhdsPhy || field.key == RfKey::AfhdsRegion)
      return rfChoiceText(module, field.key, value);
#endif
    if (field.key == RfKey::Status) {
      if (isModuleCrossfire(module)) {
        const auto period = getMixerSchedulerPeriod();
        return period ? std::to_string(1000000 / period) + " Hz" : "--";
      }
      char status[64] = {};
      getModuleStatusString(module, status);
      return status;
    }
    return CRSF_ELRS_MIN_VER(module, 4, 0) ? "CH5 mode" : "Requires ELRS 4+";
  }
  if (field.kind == RfKind::Action) {
    if (field.key == RfKey::Bind || field.key == RfKey::Range)
      return rfActive(module) ? "STOP" : "START";
    return "OPEN";
  }
  if (field.kind == RfKind::Toggle) return value ? "ON" : "OFF";
  if (field.key == RfKey::FirstChannel || field.key == RfKey::LastChannel)
    return "CH" + std::to_string(value);
  return std::to_string(value);
}

std::string rfChoiceText(int module, RfKey key, int value)
{
  switch (key) {
    case RfKey::Type: return typeName(value);
    case RfKey::SubType: return subtypeName(module, value);
    case RfKey::Antenna: return getStringAtIndex(STR_ANTENNA_MODES, value - ANTENNA_MODE_INTERNAL);
    case RfKey::R9mPower:
      if (isModuleR9M_LBT(module))
        return getStringAtIndex(STR_R9M_LBT_POWER_VALUES, std::clamp<int>(value, 0, R9M_LBT_POWER_MAX));
      return getStringAtIndex(STR_R9M_FCC_POWER_VALUES, std::clamp<int>(value, 0, R9M_FCC_POWER_MAX));
    case RfKey::BindMode: {
      const char* names[] = {STR_BINDING_CH1_8_TELEM_ON, STR_BINDING_CH1_8_TELEM_OFF,
                                    STR_BINDING_CH9_16_TELEM_ON, STR_BINDING_CH9_16_TELEM_OFF};
      return names[std::clamp(value, 0, 3)];
    }
#if defined(AFHDS3)
    case RfKey::AfhdsPhy: return getStringAtIndex(STR_AFHDS3_PHY_MODES, value);
    case RfKey::AfhdsRegion:
      return getStringAtIndex(STR_AFHDS3_REGIONS,
          std::clamp<int>(value, afhds3::LNK_ES_CE, afhds3::LNK_ES_FCC) - afhds3::LNK_ES_CE);
    case RfKey::AfhdsPower: return getStringAtIndex(STR_AFHDS3_POWERS, value);
#endif
    case RfKey::Failsafe: {
      static const char* names[] = {"Not set", "Hold", "Custom", "No pulses", "Receiver"};
      return value >= 0 && value <= FAILSAFE_LAST ? names[value] : "Unknown";
    }
#if defined(CROSSFIRE)
    case RfKey::CrsfBaud: return getStringAtIndex(STR_CRSF_BAUDRATE, value);
    case RfKey::CrsfArmingMode: return getStringAtIndex(STR_CRSF_ARMING_MODES, value);
    case RfKey::CrsfArmingSwitch: return getSwitchPositionName(value);
#endif
#if defined(MULTIMODULE)
    case RfKey::MultiProtocol: return MultiRfProtocols::instance(module)->getProtoLabel(value);
    case RfKey::MultiSubtype: {
      const auto* proto = MultiRfProtocols::instance(module)->getProto(g_model.moduleData[module].multi.rfProtocol);
      if (proto && value >= 0 && value < static_cast<int>(proto->subProtos.size()))
        return proto->subProtos[value];
      return "Unknown";
    }
#endif
    default: return "";
  }
}

bool rfActive(int module)
{
  return moduleState[module].mode == MODULE_MODE_BIND ||
         moduleState[module].mode == MODULE_MODE_RANGECHECK;
}

void rfStop(int module)
{
  if (!rfActive(module)) return;
  moduleState[module].mode = MODULE_MODE_NORMAL;
#if defined(MULTIMODULE)
  if (isModuleMultimodule(module)) setMultiBindStatus(module, MULTI_BIND_NONE);
#endif
  if (isModuleDSMP(module)) restartModule(module);
}

void rfStart(int module, RfKey action)
{
  const bool bind = action == RfKey::Bind;
#if defined(MULTIMODULE)
  if (bind && isModuleMultimodule(module)) setMultiBindStatus(module, MULTI_BIND_INITIATED);
#endif
  moduleState[module].mode = bind ? MODULE_MODE_BIND : MODULE_MODE_RANGECHECK;
  if (bind && isModuleELRS(module)) AUDIO_PLAY(AU_SPECIAL_SOUND_CHEEP);
}

bool rfBindNeedsOptions(int module)
{
  return isModuleD16(module) || isModuleR9MNonAccess(module) || IS_R9_MULTI(module);
}

void rfStartBindMode(int module, int mode)
{
  const bool telemetryOff = mode & 1;
  const bool highChannels = mode & 2;
  auto& config = g_model.moduleData[module];
#if defined(MULTIMODULE)
  if (isModuleMultimodule(module)) {
    config.multi.receiverTelemetryOff = telemetryOff;
    config.multi.receiverHigherChannels = highChannels;
  } else
#endif
  {
    config.pxx.receiverTelemetryOff = telemetryOff;
    config.pxx.receiverHigherChannels = highChannels;
  }
  rfStart(module, RfKey::Bind);
}

void rfPoll(int module)
{
#if defined(MULTIMODULE)
  if (isModuleMultimodule(module) && getMultiBindStatus(module) == MULTI_BIND_FINISHED)
    rfStop(module);
#endif
}

std::string failsafeChannelText(int channel)
{
  int value = g_model.failsafeChannels[channel];
  if (value == FAILSAFE_CHANNEL_HOLD) return "HOLD";
  if (value == FAILSAFE_CHANNEL_NOPULSE) return "NO PULSE";
  return channelValueText(channel, value);
}

int failsafeFirstChannel(int module)
{
  return std::min<int>(g_model.moduleData[module].channelsStart, MAX_OUTPUT_CHANNELS - 1);
}

int failsafeChannelCount(int module)
{
  return std::clamp<int>(maxModuleChannels(module), 1, MAX_OUTPUT_CHANNELS - failsafeFirstChannel(module));
}

FailsafeChannelMode failsafeChannelMode(int channel)
{
  const int value = g_model.failsafeChannels[channel];
  if (value == FAILSAFE_CHANNEL_HOLD) return FailsafeChannelMode::Hold;
  if (value == FAILSAFE_CHANNEL_NOPULSE) return FailsafeChannelMode::NoPulse;
  return FailsafeChannelMode::Value;
}

void setFailsafeChannelMode(int channel, FailsafeChannelMode mode)
{
  if (mode == failsafeChannelMode(channel)) return;
  g_model.failsafeChannels[channel] = mode == FailsafeChannelMode::Hold ? FAILSAFE_CHANNEL_HOLD :
                                      mode == FailsafeChannelMode::NoPulse ? FAILSAFE_CHANNEL_NOPULSE : 0;
  storageDirty(EE_MODEL);
}

void failsafeChannelSet(int channel, int tenths)
{
  g_model.failsafeChannels[channel] = calc1000toRESX(tenths);
  storageDirty(EE_MODEL);
}

void failsafeChannelCapture(int channel)
{
  g_model.failsafeChannels[channel] = channelOutputs[channel];
  storageDirty(EE_MODEL);
}

}  // namespace v12
