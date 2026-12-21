/* HelloRadio V12 telemetry-sensor data adapter. GPLv2 or later. */
#include "model_telemetry.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>

#include "edgetx.h"
#include "gui/gui_common.h"
#include "telemetry/telemetry.h"
#include "telemetry/telemetry_sensors.h"
#include "strhelpers.h"
#include "sdcard.h"

namespace v12 {

std::string sensorLiveText(int index)
{
  const auto& sensor = g_model.telemetrySensors[index];
  auto& value = telemetryItems[index];
  if (!value.isAvailable()) return "--";
  if (value.isOld()) return "STALE";
  switch (sensor.unit) {
    case UNIT_GPS: return getGPSSensorValue(value, 0);
    case UNIT_DATETIME: return getTelemTime(value);
    case UNIT_TEXT: return std::string(value.text, strnlen(value.text, sizeof(value.text)));
    default:
      return getValueWithUnit(value.value, sensor.unit,
          sensor.prec == 1 ? PREC1 : sensor.prec == 2 ? PREC2 : 0);
  }
}
namespace {

TelemetrySensor* sensor(int index)
{
  return &g_model.telemetrySensors[index];
}

bool genericCalcSource(const TelemetrySensor* item)
{
  return item->type == TELEM_TYPE_CALCULATED &&
         item->formula <= TELEM_FORMULA_MULTIPLY;
}

int sourceNumber(SensorKey key)
{
  return static_cast<int>(key) - static_cast<int>(SensorKey::Source1);
}

}  // namespace

std::vector<SensorField> sensorFields(int index)
{
  const auto* item = sensor(index);
  std::vector<SensorField> fields = {
      {SensorKey::Type, SensorKind::Choice, "Type", 0, 1}};
  auto add = [&](SensorKey key, SensorKind kind, const char* label,
                 int low, int high) {
    fields.push_back({key, kind, label, low, high});
  };
  if (item->type == TELEM_TYPE_CALCULATED)
    add(SensorKey::Formula, SensorKind::Choice, "Formula", 0,
        TELEM_FORMULA_LAST);
  else {
    add(SensorKey::Id, SensorKind::Number, "Sensor ID", 0, 0xFFFF);
    add(SensorKey::Instance, SensorKind::Number, "Instance", 0, 255);
  }
  if ((item->type == TELEM_TYPE_CALCULATED &&
       item->formula == TELEM_FORMULA_DIST) || item->isConfigurable())
    add(SensorKey::Unit, SensorKind::Choice, "Unit", 0, UNIT_MAX);
  if (item->isPrecConfigurable())
    add(SensorKey::Precision, SensorKind::Choice, "Precision", 0, 2);

  if (item->type == TELEM_TYPE_CALCULATED) {
    if (item->formula == TELEM_FORMULA_CELL) {
      add(SensorKey::Source1, SensorKind::Source, "Cells sensor", 0,
          MAX_TELEMETRY_SENSORS);
      add(SensorKey::CellIndex, SensorKind::Choice, "Cell index",
          TELEM_CELL_INDEX_LOWEST, TELEM_CELL_INDEX_LAST);
    } else if (item->formula == TELEM_FORMULA_DIST) {
      add(SensorKey::Source1, SensorKind::Source, "GPS sensor", 0,
          MAX_TELEMETRY_SENSORS);
      add(SensorKey::Source2, SensorKind::Source, "Altitude sensor", 0,
          MAX_TELEMETRY_SENSORS);
    } else if (item->formula == TELEM_FORMULA_CONSUMPTION ||
               item->formula == TELEM_FORMULA_TOTALIZE) {
      add(SensorKey::Source1, SensorKind::Source,
          item->formula == TELEM_FORMULA_CONSUMPTION ? "Current sensor" :
                                                      "Source",
          0, MAX_TELEMETRY_SENSORS);
    } else {
      const int limit = TELEM_CALC_SRC_GV1 + MAX_GVARS - 1;
      add(SensorKey::Source1, SensorKind::Source, "Source 1", -limit, limit);
      add(SensorKey::Source2, SensorKind::Source, "Source 2", -limit, limit);
      if (item->formula < TELEM_FORMULA_MULTIPLY) {
        add(SensorKey::Source3, SensorKind::Source, "Source 3", -limit, limit);
        add(SensorKey::Source4, SensorKind::Source, "Source 4", -limit, limit);
      }
    }
    add(SensorKey::Persistent, SensorKind::Toggle, "Persistent", 0, 1);
  } else {
    add(SensorKey::Ratio, SensorKind::Number,
        item->unit == UNIT_RPMS ? "Blades" : "Ratio",
        item->unit == UNIT_RPMS ? 1 : 0, MIXSRC_MAX_VALUE);
    add(SensorKey::Offset, SensorKind::Number,
        item->unit == UNIT_RPMS ? "Multiplier" : "Offset",
        item->unit == UNIT_RPMS ? 1 : -MIXSRC_MAX_VALUE,
        MIXSRC_MAX_VALUE);
    if (item->unit != UNIT_RPMS && item->isConfigurable())
      add(SensorKey::AutoOffset, SensorKind::Toggle, "Auto offset", 0, 1);
    if (item->isConfigurable()) {
      add(SensorKey::OnlyPositive, SensorKind::Toggle, "Positive only", 0, 1);
      add(SensorKey::Filter, SensorKind::Toggle, "Filter", 0, 1);
    }
  }
  add(SensorKey::Logs, SensorKind::Toggle, "Log sensor", 0, 1);
  return fields;
}

std::vector<int> sensorChoices(int index, const SensorField& field)
{
  std::vector<int> result;
  for (int value = field.minimum; value <= field.maximum; ++value) {
    if (field.kind == SensorKind::Source && value != 0) {
      const auto* item = sensor(index);
      if (genericCalcSource(item)) {
        if (calcSourceIsGVar(value)) {
          if (!modelGVEnabled() || calcSourceGVarIndex(value) >= MAX_GVARS)
            continue;
        } else if (std::abs(value) == index + 1 ||
                   !isSensorAvailable(std::abs(value))) continue;
      } else {
        if (value == index + 1 || !isSensorAvailable(value)) continue;
        if (item->formula == TELEM_FORMULA_CELL &&
            !isCellsSensor(value)) continue;
        if (item->formula == TELEM_FORMULA_DIST &&
            field.key == SensorKey::Source1 && !isGPSSensor(value)) continue;
        if (item->formula == TELEM_FORMULA_DIST &&
            field.key == SensorKey::Source2 && !isAltSensor(value)) continue;
      }
    }
    result.push_back(value);
  }
  return result;
}

int sensorRead(int index, SensorKey key)
{
  const auto* item = sensor(index);
  switch (key) {
    case SensorKey::Type: return item->type;
    case SensorKey::Id: return item->id;
    case SensorKey::Instance: return item->instance;
    case SensorKey::Formula: return item->formula;
    case SensorKey::Unit: return item->unit;
    case SensorKey::Precision: return item->prec;
    case SensorKey::Source1:
      if (genericCalcSource(item)) return item->calc.sources[0];
      if (item->formula == TELEM_FORMULA_CELL) return item->cell.source;
      if (item->formula == TELEM_FORMULA_DIST) return item->dist.gps;
      return item->consumption.source;
    case SensorKey::Source2:
      return genericCalcSource(item) ? item->calc.sources[1] : item->dist.alt;
    case SensorKey::Source3:
    case SensorKey::Source4: return item->calc.sources[sourceNumber(key)];
    case SensorKey::CellIndex: return item->cell.index;
    case SensorKey::Ratio: return item->custom.ratio;
    case SensorKey::Offset: return item->custom.offset;
    case SensorKey::AutoOffset: return item->autoOffset;
    case SensorKey::OnlyPositive: return item->onlyPositive;
    case SensorKey::Filter: return item->filter;
    case SensorKey::Persistent: return item->persistent;
    case SensorKey::Logs: return item->logs;
  }
  return 0;
}

void sensorWrite(int index, SensorKey key, int value)
{
  auto* item = sensor(index);
  switch (key) {
    case SensorKey::Type:
      item->type = value;
      item->instance = 0;
      if (value == TELEM_TYPE_CALCULATED) {
        item->param = 0;
        item->filter = 0;
        item->autoOffset = 0;
      }
      break;
    case SensorKey::Id: item->id = value; break;
    case SensorKey::Instance: item->instance = value; break;
    case SensorKey::Formula:
      item->formula = value;
      item->param = 0;
      if (value == TELEM_FORMULA_CELL) {
        item->unit = UNIT_VOLTS;
        item->prec = 2;
      } else if (value == TELEM_FORMULA_DIST) {
        item->unit = UNIT_DIST;
        item->prec = 0;
      } else if (value == TELEM_FORMULA_CONSUMPTION) {
        item->unit = UNIT_MAH;
        item->prec = 0;
      }
      break;
    case SensorKey::Unit: item->unit = value; break;
    case SensorKey::Precision: item->prec = value; break;
    case SensorKey::Source1:
      if (genericCalcSource(item)) item->calc.sources[0] = value;
      else if (item->formula == TELEM_FORMULA_CELL) item->cell.source = value;
      else if (item->formula == TELEM_FORMULA_DIST) item->dist.gps = value;
      else item->consumption.source = value;
      break;
    case SensorKey::Source2:
      if (genericCalcSource(item)) item->calc.sources[1] = value;
      else item->dist.alt = value;
      break;
    case SensorKey::Source3:
    case SensorKey::Source4: item->calc.sources[sourceNumber(key)] = value; break;
    case SensorKey::CellIndex: item->cell.index = value; break;
    case SensorKey::Ratio: item->custom.ratio = value; break;
    case SensorKey::Offset: item->custom.offset = value; break;
    case SensorKey::AutoOffset: item->autoOffset = value; break;
    case SensorKey::OnlyPositive: item->onlyPositive = value; break;
    case SensorKey::Filter: item->filter = value; break;
    case SensorKey::Persistent:
      item->persistent = value;
      if (!value) item->persistentValue = 0;
      break;
    case SensorKey::Logs:
      item->logs = value;
      logsClose();
      break;
  }
  telemetryItems[index].clear();
  storageDirty(EE_MODEL);
}

std::string sensorValueText(int index, const SensorField& field, int value)
{
  switch (field.key) {
    case SensorKey::Type: return value ? "Calculated" : "Custom";
    case SensorKey::Formula: {
      static const char* formulas[] = {"Add", "Average", "Minimum",
                                      "Maximum", "Multiply", "Totalize",
                                      "Cell", "Consumption", "Distance"};
      return formulas[std::clamp(value, 0, int(TELEM_FORMULA_LAST))];
    }
    case SensorKey::Unit: return STR_VTELEMUNIT[value];
    case SensorKey::Precision: return std::to_string(value) + " decimal";
    case SensorKey::Source1:
    case SensorKey::Source2:
    case SensorKey::Source3:
    case SensorKey::Source4:
      if (value == 0) return "None";
      if (genericCalcSource(sensor(index))) {
        bool inverted = value < 0;
        int source = std::abs(value);
        std::string label = calcSourceIsGVar(value) ?
            std::string("GV") + std::to_string(calcSourceGVarIndex(value) + 1) :
            std::string(sensor(source - 1)->label,
                        strnlen(sensor(source - 1)->label, TELEM_LABEL_LEN));
        return inverted ? "-" + label : label;
      }
      return std::string(sensor(value - 1)->label,
                         strnlen(sensor(value - 1)->label, TELEM_LABEL_LEN));
    case SensorKey::AutoOffset:
    case SensorKey::OnlyPositive:
    case SensorKey::Filter:
    case SensorKey::Persistent:
    case SensorKey::Logs: return value ? "ON" : "OFF";
    case SensorKey::Id: {
      char buffer[12];
      snprintf(buffer, sizeof(buffer), "0x%04X", value);
      return buffer;
    }
    default: return std::to_string(value);
  }
}

std::string sensorName(int index)
{
  auto* item = sensor(index);
  return std::string(item->label, strnlen(item->label, TELEM_LABEL_LEN));
}

void sensorSetName(int index, const std::string& value)
{
  auto* item = sensor(index);
  memset(item->label, 0, sizeof(item->label));
  memcpy(item->label, value.data(),
         std::min(value.size(), sizeof(item->label)));
  storageDirty(EE_MODEL);
}

void sensorCreate(int index)
{
  char name[TELEM_LABEL_LEN + 1];
  snprintf(name, sizeof(name), "S%02d", index + 1);
  sensor(index)->init(name);
  storageDirty(EE_MODEL);
}

void sensorCopy(int source, int destination)
{
  *sensor(destination) = *sensor(source);
  telemetryItems[destination] = telemetryItems[source];
  storageDirty(EE_MODEL);
}

void sensorDelete(int index)
{
  delTelemetryIndex(index);
}

}  // namespace v12
