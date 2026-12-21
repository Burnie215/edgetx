/*
 * HelloRadio V12 logical-switch data adapter.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <string>

namespace v12 {

enum class LogicalValueKind { Function, Source, Switch, Number, Toggle };
enum class LogicalFieldKey { Function, V1, V2, V3, And, Duration,
                             Delay, Persist };

struct LogicalField {
  LogicalFieldKey key;
  LogicalValueKind kind;
  const char* label;
  int minimum;
  int maximum;
};

int logicalFieldCount(int index);
LogicalField logicalField(int index, int row);
int logicalRead(int index, LogicalFieldKey key);
void logicalWrite(int index, LogicalFieldKey key, int value);
std::string logicalFieldText(int index, const LogicalField& field);
std::string logicalExpression(int index);
std::string logicalTiming(int index);
const char* logicalFunctionName(int function);

}  // namespace v12
