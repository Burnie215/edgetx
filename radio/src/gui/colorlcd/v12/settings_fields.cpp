/*
 * HelloRadio V12 reusable value-field descriptors.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "settings_fields.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "edgetx.h"
#include "strhelpers.h"

namespace v12 {

namespace {

std::string formatValue(int value, int minimum, const char* suffix,
                        const char* const* choices)
{
  if (choices) return choices[value - minimum];
  if (suffix && std::string(suffix) == " dV") {
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%d.%d V", value / 10, value % 10);
    return buffer;
  }
  if (suffix && std::string(suffix) == " d%") {
    char buffer[20];
    snprintf(buffer, sizeof(buffer), "%s%d.%d%%", value < 0 ? "-" : "",
             std::abs(value) / 10,
             std::abs(value % 10));
    return buffer;
  }
  return std::to_string(value) + (suffix ? suffix : "");
}

}  // namespace

std::string settingFieldText(const SettingField& field, std::optional<int> draft)
{
  int value = std::clamp(draft ? *draft : field.read(), field.minimum, field.maximum);
  if (field.display) return field.display(value);
  return formatValue(value, field.minimum, field.suffix, field.choices);
}

std::string settingFieldText(const IndexedSettingField& field, int index, std::optional<int> draft)
{
  if (!draft) {
    if (int source = settingFieldSource(field, index)) return getSourceString(source);
  }
  int value = std::clamp(draft ? *draft : field.read(index), field.minimum, field.maximum);
  if (field.display) return field.display(index, value);
  return formatValue(value, field.minimum, field.suffix, field.choices);
}

std::string channelMicrosecondsText(int channel, int rawValue, bool withUnit)
{
  return formatNumberAsString(PPM_CH_CENTER(channel) + rawValue / 2, 0, 0, "",
                              withUnit ? STR_US : "");
}

std::string channelValueText(int channel, int rawValue)
{
  if (g_eeGeneral.ppmunit == PPM_US)
    return channelMicrosecondsText(channel, rawValue);
  if (g_eeGeneral.ppmunit == PPM_PERCENT_PREC1)
    return formatNumberAsString(calcRESXto1000(rawValue), PREC1, 0, "", "%");
  return formatNumberAsString(calcRESXto100(rawValue), 0, 0, "", "%");
}

std::string outputLimitText(int, int value)
{
  if (g_eeGeneral.ppmunit == PPM_US)
    return formatNumberAsString(value * 128 / 25, PREC1, 0, "", STR_US);
  return formatValue(value, 0, " d%", nullptr);
}

int settingFieldSource(const IndexedSettingField& field, int index)
{
  if (!field.source || (field.source->available && !field.source->available(index))) return 0;
  SourceNumVal value;
  value.rawValue = field.source->read(index);
  return value.isSource ? value.value : 0;
}

}  // namespace v12
