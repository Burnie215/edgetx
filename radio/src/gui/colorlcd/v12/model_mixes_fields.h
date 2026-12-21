/*
 * HelloRadio V12 mixer-field descriptors.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include "settings_fields.h"

namespace v12 {

int mixFieldCount();
const IndexedSettingField& mixField(int index);
std::string mixFieldText(int fieldIndex, int mixIndex);
int inputFieldCount();
const IndexedSettingField& inputField(int index);
std::string inputFieldText(int fieldIndex, int inputIndex);
int inputLineCount();
void insertInputLine(int index, int channel);
void copyInputLine(int source, int destination, int channel);
void moveInputLine(int source, int destination, int channel);
void moveMixLine(int source, int destination, int channel);
void deleteInputLine(int index);
bool lineFlightModeEnabled(bool input, int index, int phase);
void toggleLineFlightMode(bool input, int index, int phase);
int lineFlightModeCount(bool input, int index);

}  // namespace v12
