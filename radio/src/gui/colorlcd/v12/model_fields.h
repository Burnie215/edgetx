/*
 * HelloRadio V12 model-settings descriptors.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <vector>
#include "settings_fields.h"

namespace v12 {

int modelSectionCount();
const SettingSection& modelSection(int index);
std::vector<int> modelCenterBeeps();
int modelOutputFieldCount();
const IndexedSettingField& modelOutputField(int index);
int flightFieldCount();
const IndexedSettingField& flightField(int index);
int gvarFieldCount();
const IndexedSettingField& gvarField(int index);

}  // namespace v12
