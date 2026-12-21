/* HelloRadio V12 preflight data adapter. GPLv2 or later. */
#include "model_preflight.h"

#include "edgetx.h"
#include "strhelpers.h"
#include "switches.h"

namespace v12 {

std::vector<int> warningSwitches()
{
  std::vector<int> result;
  for (int i = 0; i < switchGetMaxAllSwitches(); ++i)
    if (SWITCH_WARNING_ALLOWED(i)) result.push_back(i);
  return result;
}

std::vector<int> warningPots()
{
  std::vector<int> result;
  for (int i = 0; i < MAX_POTS; ++i)
    if (IS_POT_AVAILABLE(i)) result.push_back(i);
  return result;
}

int liveSwitchPosition(int index)
{
  bool available = true;
  const auto value = getValue(MIXSRC_FIRST_SWITCH + index, &available);
  if (!available) return 0;
  return value < 0 ? 1 : value > 0 ? 3 : 2;
}

std::string warningSwitchText(int index)
{
  int state = g_model.getSwitchWarning(index);
  return state == 0 ? "OFF" :
         std::string(switchGetDefaultName(index)) + getSwitchWarnSymbol(state);
}

std::string warningPotText(int index)
{
  return (g_model.potsWarnEnabled & (1 << index)) ? "ON" : "OFF";
}

void setSwitchWarning(int index, int position)
{
  g_model.setSwitchWarning(index, position);
  storageDirty(EE_MODEL);
}

void captureSwitchWarnings()
{
  setAllPreflightSwitchStates();
  storageDirty(EE_MODEL);
}

void togglePotWarning(int index)
{
  g_model.potsWarnEnabled ^= (1 << index);
  if (g_model.potsWarnMode == POTS_WARN_MANUAL &&
      (g_model.potsWarnEnabled & (1 << index)))
    SAVE_POT_POSITION(index);
  storageDirty(EE_MODEL);
}

void setPotWarningMode(int mode)
{
  g_model.potsWarnMode = mode;
  storageDirty(EE_MODEL);
}

}  // namespace v12
