/*
 * HelloRadio V12 reusable value-field descriptors.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <string>
#include <cstdint>
#include <optional>

namespace v12 {

enum class ControlChoice { None, Source, Switch };

struct SettingField {
  const char* label;
  int minimum;
  int maximum;
  int step;
  const char* suffix;
  const char* const* choices;
  int (*read)();
  void (*write)(int);
  bool (*available)(int value) = nullptr;
  std::string (*display)(int value) = nullptr;
  bool choice = false;
  ControlChoice controlChoice = ControlChoice::None;
};

struct SettingSection {
  const char* title;
  const char* subtitle;
  const SettingField* fields;
  int count;
};

struct SourceBinding {
  uint16_t (*read)(int index);
  void (*write)(int index, int source);
  bool (*available)(int index) = nullptr;
};

struct IndexedSettingField {
  const char* label;
  int minimum;
  int maximum;
  int step;
  const char* suffix;
  const char* const* choices;
  int (*read)(int index);
  void (*write)(int index, int value);
  int (*lowerBound)(int index) = nullptr;
  int (*upperBound)(int index) = nullptr;
  const SourceBinding* source = nullptr;
  std::string (*choiceText)(int index, int value) = nullptr;
  bool (*hasChoices)(int index) = nullptr;
  std::string (*display)(int index, int value) = nullptr;
  bool (*available)(int index, int value) = nullptr;
};

std::string settingFieldText(const SettingField& field, std::optional<int> draft = {});
std::string settingFieldText(const IndexedSettingField& field, int index, std::optional<int> draft = {});
int settingFieldSource(const IndexedSettingField& field, int index);
std::string channelMicrosecondsText(int channel, int rawValue, bool withUnit = true);
std::string channelValueText(int channel, int rawValue);
std::string outputLimitText(int channel, int value);

}  // namespace v12
