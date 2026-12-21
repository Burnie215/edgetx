/*
 * HelloRadio V12 radio-settings descriptors.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include "settings_fields.h"

namespace v12 {

using RadioField = SettingField;
enum class RadioPage { General, Audio, Display, Warnings, Hardware, Count };
enum class RadioFold { None, MenuVisibility, InternalRf, Count };

struct RadioGroup {
  const RadioField* fields;
  int count;
  const char* heading;
  RadioFold fold;
};

struct RadioSection {
  const char* title;
  const RadioGroup* groups;
  int count;
};

struct RadioRow {
  const RadioGroup* group;
  const RadioField* field;
  bool selectable() const { return field || group->fold != RadioFold::None; }
};
inline constexpr int radioClockRow = 0;
inline constexpr int radioClockMinYear = 2023;
inline constexpr int radioClockMaxYear = 2037;

struct RadioBatteryRange {
  int minimum;
  int maximum;
  int warning;
};

const RadioSection& radioSection(RadioPage page);
RadioBatteryRange radioBatteryRange();
void readRadioClock(int parts[6]);
void writeRadioClock(const int parts[6]);
int radioClockDays(int year, int month);
int radioClockFirstWeekday(int year, int month);

}  // namespace v12
