/* HelloRadio V12 special-function data adapter. GPLv2 or later. */
#pragma once

#include <string>
#include <cstdint>
#include <vector>

namespace v12 {

struct SpecialSlot {
  int index;
  bool global;
};

enum class SpecialKey {
  Switch, Function, Channel, Value, Source, File, Timer, Module,
  Reset, Sound, GVar, GVarMode, Repeat, Active, FunctionSwitch
};
enum class SpecialKind { Switch, Function, Source, Choice, Number, File, Toggle };

struct SpecialField {
  SpecialKey key;
  SpecialKind kind;
  const char* label;
  int minimum;
  int maximum;
};

std::vector<SpecialField> specialFields(SpecialSlot slot);
std::vector<int> specialChoices(bool global, const SpecialField& field);
int specialRead(SpecialSlot slot, SpecialKey key);
void specialWrite(SpecialSlot slot, SpecialKey key, int value);
std::string specialFieldText(SpecialSlot slot, const SpecialField& field);
std::string specialParameters(SpecialSlot slot);
std::string specialValueText(SpecialSlot slot, const SpecialField& field, int value);
std::string specialFileName(SpecialSlot slot);
std::string specialFileDirectory(SpecialSlot slot);
const char* specialFileExtensions(SpecialSlot slot);
size_t specialFileNameLimit(SpecialSlot slot);
void specialSetFileName(SpecialSlot slot, const std::string& value);
void specialClear(SpecialSlot slot);
std::vector<uint8_t> specialSnapshot(SpecialSlot slot);
bool specialPaste(SpecialSlot slot, const std::vector<uint8_t>& snapshot);
bool specialInsert(SpecialSlot slot);
void specialDelete(SpecialSlot slot);

}  // namespace v12
