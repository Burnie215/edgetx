/* HelloRadio V12 preflight data adapter. GPLv2 or later. */
#pragma once

#include <string>
#include <vector>

namespace v12 {

std::vector<int> warningSwitches();
std::vector<int> warningPots();
int liveSwitchPosition(int index);
std::string warningSwitchText(int index);
std::string warningPotText(int index);
void setSwitchWarning(int index, int position);
void captureSwitchWarnings();
void togglePotWarning(int index);
void setPotWarningMode(int mode);

}  // namespace v12
