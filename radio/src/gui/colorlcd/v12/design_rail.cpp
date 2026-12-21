/*
 * Rail's persistent side column and separate work area.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "design_pages.h"

#include <algorithm>

#include "edgetx.h"
#include "storage/modelslist.h"

namespace v12 {
namespace {
constexpr auto tiny = DesignFont::Small;
constexpr auto label = DesignFont::Label;
constexpr auto bold = DesignFont::Bold;
constexpr auto right = LV_TEXT_ALIGN_RIGHT;
constexpr auto center = LV_TEXT_ALIGN_CENTER;
constexpr int divider = 83;

void header(DesignCanvas& ui, const std::string& title, const std::string& status,
            const DesignTabs& tabs)
{
  ui.border({5, 5, 310, 230}, ui.rule);
  ui.text(12, 9, 69, title, ui.ink, bold);
  ui.line(divider, 9, divider, 28, ui.muted);
  ui.line(9, 32, 309, 32, ui.rule);
  const int count = std::min(tabs.count, 5);
  const int first = tabs.first(count);
  for (int i = 0; i < count; ++i) {
    const int width = (status.empty() ? 225 : 168) / count;
    const int x = divider + 1 + width * i;
    const bool current = first + i == tabs.active;
    if (i) ui.line(x, 9, x, 28, ui.rule);
    ui.icon(tabs.icon(i + first), x + (width - 13) / 2, 12, current ? ui.accent : ui.muted);
    if (current) ui.fill({x + 4, 29, width - 8, 3}, ui.accent, 1);
  }
  ui.text(257, 12, 50, status, ui.ink, tiny, right);
}

void sidebar(DesignCanvas& ui)
{
  ui.line(divider, 39, divider, 213, ui.muted);
}

void sideValue(DesignCanvas& ui, int y, const std::string& heading, const std::string& value)
{
  ui.text(12, y, 64, heading, ui.muted, tiny);
  ui.text(12, y + 13, 65, value, ui.ink, label);
}

void activeRow(DesignCanvas& ui, DesignBox box)
{
  ui.fill(box, ui.selected, 3);
  ui.border(box, ui.accent, 3);
}

void bottom(DesignCanvas& ui, const std::string& left, const std::string& rightText)
{
  ui.line(10, 219, 310, 219, ui.rule);
  ui.text(12, 222, 167, left, ui.muted, tiny);
  ui.text(183, 222, 122, rightText, ui.ink, tiny, right);
}

void system(DesignCanvas& ui, const DesignSystem& data)
{
  header(ui, data.title, "", data.tabs);
  sidebar(ui);
  ui.text(12, 42, 63, "Section", ui.muted, tiny);
  ui.text(12, 57, 65, data.category, ui.ink, bold);
  ui.line(12, 78, 74, 78, ui.rule);
  sideValue(ui, 88, "MODEL", data.model);
  ui.line(12, 121, 74, 121, ui.rule);
  sideValue(ui, 131, "ITEM", std::to_string(data.position) + "/" + std::to_string(data.count));
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const int y = 42 + int(i) * 24;
    if (row.focused) activeRow(ui, {89, y, 220, 22});
    else ui.line(91, y + 21, 308, y + 21, ui.rule);
    paintDestination(ui, row, 97, y + 4, 300, y + 11);
    const int left = row.destination ? 116 : 97;
    ui.text(left, y + 4, (row.value.empty() ? 292 : 221) - left, row.label, ui.ink, label);
    ui.text(225, y + 5, 68, row.value, row.edited ? ui.warning : ui.ink, tiny, right);
  }
  bottom(ui, data.message.empty() ? "L/R  CATEGORY" : data.message, data.action);
}

void library(DesignCanvas& ui, const DesignLibrary& data)
{
  header(ui, "MODELS", "", DesignTabs::forSections(data.sections));
  sidebar(ui);
  if (data.selected) {
    ui.text(12, 42, 66, data.selected->modelName, ui.ink, bold);
    const DesignBox picture{11, 64, 67, 55};
    if (!data.picture(12, data.selected, picture))
      paintAircraft(ui, picture, ui.muted);
  }
  ui.border({12, 128, 64, 19}, ui.ink, 4);
  const int activeX = data.grid ? 13 : 44;
  ui.fill({activeX, 129, 31, 17}, ui.selected, 3);
  ui.border({activeX, 129, 31, 17}, ui.accent, 3);
  ui.text(13, 131, 30, "Grid", data.grid ? ui.accent : ui.ink, tiny, center);
  ui.text(45, 131, 30, "Table", !data.grid ? ui.accent : ui.ink, tiny, center);
  ui.line(12, 161, 75, 161, ui.rule);
  sideValue(ui, 172, data.filtered ? "Matches" : "Total", std::to_string(data.total));
  if (data.selectedIsLoaded) ui.text(12, 201, 63, "ACTIVE", ui.accent, tiny);

  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const auto name = row.model ? row.model->modelName : "New model";
    if (data.grid) {
      const DesignBox cell{89 + int(i % 4) * 55, 40 + int(i / 4) * 57, 55, 57};
      ui.line(cell.right(), cell.y, cell.right(), cell.bottom(), ui.rule);
      ui.line(cell.x, cell.bottom(), cell.right(), cell.bottom(), ui.rule);
      if (row.focused) activeRow(ui, cell);
      const DesignBox picture{cell.x + 3, cell.y + 3, cell.w - 6, 33};
      if (!data.picture(i, row.model, picture))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, cell.center() - 6, cell.y + 13,
                row.focused ? ui.accent : ui.muted);
      ui.text(cell.x + 2, cell.y + 39, cell.w - 4, name, ui.ink, tiny, center);
      if (row.loaded) ui.dot(cell.right() - 5, cell.y + 5, 2, ui.accent);
    } else {
      const int y = 42 + int(i) * 19;
      if (row.focused) activeRow(ui, {89, y, 219, 18});
      else ui.line(91, y + 17, 308, y + 17, ui.rule);
      ui.text(96, y + 3, 22, std::to_string(data.first + int(i) + 1), ui.muted, tiny);
      ui.text(127, y + 2, 105, name, ui.ink, label);
      ui.text(232, y + 3, 37, row.label, ui.muted, tiny);
      if (!data.picture(i, row.model, {272, y + 1, 28, 16}) && !row.model)
        ui.icon(DesignIcon::Plus, 278, y + 2, ui.accent);
      if (row.loaded) ui.dot(303, y + 8, 1, ui.accent);
    }
  }
  bottom(ui, "HOLD L/R  VIEW", data.selected ? "ENTER  ACTIONS" : "ENTER  CREATE");
}

void graph(DesignCanvas& ui, const DesignMixer& data)
{
  ui.text(205, 42, 102, "Output (%)", ui.ink, tiny);
  constexpr DesignBox box{219, 62, 88, 125};
  ResponseCoordinates coordinates(box, data.samples);
  for (int i = 0; i <= 8; ++i) {
    const int y = box.y + (box.h - 1) * i / 8;
    ui.line(box.x, y, box.right(), y, i == 4 ? ui.muted : ui.rule);
    ui.text(193, y - 5, 23, std::to_string(calcRESXto100(coordinates.extent() * (4 - i) / 4)),
            ui.ink, tiny, right);
  }
  for (int i = 0; i <= 4; ++i) {
    const int x = box.x + (box.w - 1) * i / 4;
    ui.line(x, box.y, x, box.bottom(), i == 2 ? ui.muted : ui.rule);
    ui.text(std::min(x - 10, 291), 188, 21, std::to_string(-100 + 50 * i), ui.ink, tiny, center);
  }
  ui.border(box, ui.muted);
  coordinates.trace(ui, 2);
  if (data.input && data.live) {
    const int x = coordinates.x(*data.input), y = coordinates.y(coordinates.outputAt(*data.input));
    ui.dot(x, y, 3, ui.ink);
    ui.dot(x, y, 2, ui.accent);
  }
  ui.text(219, 202, 87, "OUT " + data.outputMicroseconds, ui.ink, tiny, center);
}

void mixer(DesignCanvas& ui, const DesignMixer& data)
{
  header(ui, "MIXER", !data.editor && (data.monitor || data.placing) ? data.status : "",
         DesignTabs::forSections(data.sections));
  sidebar(ui);
  ui.text(12, 42, 67, data.channel.empty() ? "CHANNEL" : data.channel, ui.ink, DesignFont::Value);
  ui.text(12, 66, 66, data.name.empty() ? data.status : data.name, ui.muted, tiny);
  ui.line(12, 82, 74, 82, ui.rule);
  sideValue(ui, 87, "SOURCE", data.source.empty() ? "--" : data.source);
  ui.line(12, 116, 74, 116, ui.rule);
  sideValue(ui, 122, "OUTPUT", signedPercent(data.output));
  ui.line(12, 151, 74, 151, ui.rule);
  sideValue(ui, 157, "CURVE", data.curve.empty() ? "--" : data.curve);
  ui.line(12, 186, 74, 186, ui.rule);
  sideValue(ui, 190, "MODES", data.modes.empty() ? "--" : data.modes);

  if (data.editor) {
    ui.text(89, 33, 101, data.fieldLabel, ui.muted, tiny);
    for (size_t i = 0; i < data.fields.size(); ++i) {
      const auto& row = data.fields[i];
      const int y = 42 + int(i) * 21;
      if (row.focused) activeRow(ui, {88, y, 101, 19});
      else ui.line(90, y + 18, 188, y + 18, ui.rule);
      ui.text(92, y + 3, 13, std::to_string(row.number), ui.ink, tiny);
      ui.text(107, y + 3, 45, row.label, ui.ink, tiny);
      ui.text(152, y + 3, 33, row.value, row.focused && data.editing ? ui.warning : ui.accent, tiny, right);
    }
    graph(ui, data);
  } else {
    ui.text(92, 40, 211, data.monitor ? "CH / SUM     SOURCE     MIX      OUTPUT" :
            "CH / SUM     SOURCE     WT      SW / CURVE", ui.muted, tiny);
    for (size_t i = 0; i < data.lines.size(); ++i) {
      const auto& row = data.lines[i];
      const int y = 53 + int(i) * 20;
      if (row.focused) activeRow(ui, {89, y, 220, 19});
      else ui.line(91, y + 18, 308, y + 18, ui.rule);
      if (row.isAction) ui.text(96, y + 2, 201, row.name, ui.accent, tiny);
      else {
        ui.text(95, y + 3, 37, row.channel, ui.ink, tiny);
        if (row.mappings > 1) {
          ui.border({132, y + 3, 15, 12}, ui.accent);
          ui.text(133, y + 3, 13, std::to_string(row.mappings), ui.accent, tiny, center);
        }
        ui.text(153, y + 3, 49, row.source, ui.ink, tiny);
        ui.rowText(205, y + 3, 32, data.monitor ? row.mixed : row.weight,
                   ui.accent, !data.monitor && row.active, tiny);
        ui.text(239, y + 3, 30, data.monitor ? row.output : row.sw, ui.ink, tiny);
        if (!data.monitor) ui.text(273, y + 3, 31, row.curve, ui.muted, tiny, right);
        if (row.picked) ui.dot(91, y + 9, 2, ui.warning);
      }
      if (row.placement)
        ui.fill({90, y + (row.placement > 0 ? 18 : 0), 217, 2}, ui.accent);
    }
  }
  bottom(ui, data.help, data.action);
}

}  // namespace

const DesignPages railPages{header, system, library, mixer, 9, 3, 4};
}  // namespace v12
