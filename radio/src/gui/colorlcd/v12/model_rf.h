/* HelloRadio V12 RF module data adapter. GPLv2 or later. */
#pragma once

#include <string>
#include <vector>

namespace v12 {

enum class RfKind { Choice, Number, Toggle, Action, ReadOnly };
enum class RfKey {
  Type, SubType, FirstChannel, LastChannel, ReceiverId, Failsafe, Antenna,
  R9mPower, ModuleTelemetry,
  PpmFrame, PpmDelay, PpmPolarity, PpmOutput,
  SbusRefresh, SbusInverted, GhostRaw12,
  CustomFailsafe, CaptureFailsafe, Bind, Range, Status,
  CrsfBaud, CrsfArmingMode, CrsfArmingSwitch, BindMode,
  MultiProtocol, MultiSubtype, MultiOption, MultiAutobind, MultiLowPower,
  MultiTelemetryOff, MultiMappingOff, MultiServoRate, MultiClone,
  DsmpAetr, AfhdsPhy, AfhdsRegion, AfhdsPower, AfhdsReceiver, AfhdsSensors
};

struct RfField {
  RfKey key;
  RfKind kind;
  const char* label;
  int minimum = 0;
  int maximum = 0;
};

std::vector<RfField> rfFields(int module);
std::vector<int> rfChoices(int module, const RfField& field);
int rfRead(int module, RfKey key);
void rfWrite(int module, RfKey key, int value);
std::string rfText(int module, const RfField& field);
std::string rfChoiceText(int module, RfKey key, int value);
bool rfActive(int module);
void rfStop(int module);
void rfStart(int module, RfKey action);
void rfPoll(int module);
bool rfBindNeedsOptions(int module);
void rfStartBindMode(int module, int mode);

std::string failsafeChannelText(int channel);
int failsafeFirstChannel(int module);
int failsafeChannelCount(int module);
enum class FailsafeChannelMode { Value, Hold, NoPulse };
FailsafeChannelMode failsafeChannelMode(int channel);
void setFailsafeChannelMode(int channel, FailsafeChannelMode mode);
void failsafeChannelSet(int channel, int tenths);
void failsafeChannelCapture(int channel);

}  // namespace v12
