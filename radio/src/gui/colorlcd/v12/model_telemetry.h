/* HelloRadio V12 telemetry-sensor data adapter. GPLv2 or later. */
#pragma once

#include <string>
#include <vector>

namespace v12 {

enum class SensorKind { Number, Choice, Toggle, Source };
enum class SensorKey {
  Type, Id, Instance, Formula, Unit, Precision,
  Source1, Source2, Source3, Source4, CellIndex,
  Ratio, Offset, AutoOffset, OnlyPositive, Filter, Persistent, Logs
};

struct SensorField {
  SensorKey key;
  SensorKind kind;
  const char* label;
  int minimum;
  int maximum;
};

std::vector<SensorField> sensorFields(int index);
std::vector<int> sensorChoices(int index, const SensorField& field);
int sensorRead(int index, SensorKey key);
void sensorWrite(int index, SensorKey key, int value);
std::string sensorValueText(int index, const SensorField& field, int value);
std::string sensorName(int index);
std::string sensorLiveText(int index);
void sensorSetName(int index, const std::string& value);
void sensorCreate(int index);
void sensorCopy(int source, int destination);
void sensorDelete(int index);

}  // namespace v12
