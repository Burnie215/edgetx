/*
 * Vector's chamfered avionics panels and sloped focus indicators.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "design_pages.h"

#include <algorithm>

#include "edgetx.h"
#include "storage/modelslist.h"

namespace v12 {
namespace {
constexpr auto xs = DesignFont::Small;
constexpr auto bold = DesignFont::Bold;
constexpr auto middle = LV_TEXT_ALIGN_CENTER;
constexpr auto end = LV_TEXT_ALIGN_RIGHT;

void header(DesignCanvas& ui, const std::string& title, const std::string& status,
            const DesignTabs& tabs)
{
  ui.border({5, 5, 310, 230}, ui.rule);
  ui.fill({6, 6, 100, 26}, ui.surface);
  for (int i = 0; i < 17; ++i) ui.fill({106, 6 + i, 17 - i, 1}, ui.surface);
  ui.line(123, 6, 96, 33, ui.muted);
  ui.line(6, 33, 96, 33, ui.muted);
  ui.text(14, 9, 101, title, ui.ink, bold);
  const int count = std::min(tabs.count, 5);
  const int first = tabs.first(count);
  for (int i = 0; i < count; ++i) {
    const DesignBox tab{128 + 24 * i, 9, 21, 19};
    const bool selected = i + first == tabs.active;
    paintChamfer(ui, tab, 3, selected ? ui.accent : ui.background, selected ? ui.accent : ui.muted);
    ui.icon(tabs.icon(i + first), tab.x + 4, tab.y + 3, selected ? ui.background : ui.ink);
  }
  ui.text(252, 11, 53, status, ui.accent, xs, end);
}

void focus(DesignCanvas& ui, int x, int y, int width, int height)
{
  ui.fill({x + 1, y + 1, width - 8, height - 2}, ui.selected);
  ui.line(x, y, x + width - 7, y, ui.accent);
  ui.line(x, y + height - 1, x + width - 7, y + height - 1, ui.accent);
  ui.line(x, y, x, y + height - 1, ui.accent);
  ui.line(x + width - 7, y, x + width - 1, y + height / 2, ui.accent);
  ui.line(x + width - 1, y + height / 2, x + width - 7, y + height - 1, ui.accent);
}

void bottom(DesignCanvas& ui, const std::string& left, const std::string& rightText)
{
  ui.line(8, 217, 312, 217, ui.rule);
  ui.line(183, 220, 183, 232, ui.rule);
  ui.text(12, 220, 165, left, ui.muted, xs);
  ui.text(192, 220, 115, rightText, ui.accent, xs, end);
}

void system(DesignCanvas& ui, const DesignSystem& data)
{
  header(ui, data.title, "", {});
  const int count = std::min(data.tabs.count, 5);
  const int first = data.tabs.first(count);
  for (int i = 0; i < count; ++i) {
    const bool current = i + first == data.tabs.active;
    const DesignBox tab{9 + i * 61, 38, 58, 35};
    paintChamfer(ui, tab, 4, current ? ui.accent : ui.surface, current ? ui.accent : ui.rule);
    const auto color = current ? ui.background : ui.ink;
    ui.icon(data.tabs.icon(i + first), tab.center() - 6, 42, color);
    ui.text(tab.x + 2, 56, tab.w - 4, data.tabs.labels[i + first], color, bold, middle);
  }
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const int y = 79 + int(i) * 19;
    if (row.focused) focus(ui, 9, y, 301, 18);
    else ui.line(14, y + 17, 305, y + 17, ui.rule);
    paintDestination(ui, row, 19, y + 2, 297, y + 9);
    const int left = row.destination ? 39 : 16;
    ui.text(left, y + 2, (row.value.empty() ? 289 : 173) - left, row.label, ui.ink, bold);
    ui.text(177, y + 3, 111, row.value, row.edited ? ui.warning : ui.accent, xs, end);
  }
  bottom(ui, data.message.empty() ? "L/R  CATEGORY" : data.message, data.action);
}

void library(DesignCanvas& ui, const DesignLibrary& data)
{
  header(ui, "MODELS", "", DesignTabs::forSections(data.sections));
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const auto name = row.model ? row.model->modelName : "New model";
    if (data.grid) {
      const DesignBox cell{9 + int(i % 4) * 76, 39 + int(i / 4) * 58, 73, 55};
      paintChamfer(ui, cell, 6, row.focused ? ui.selected : ui.surface,
                   row.focused ? ui.accent : ui.muted);
      if (row.focused)
        ui.line(cell.x + 8, cell.bottom() - 1, cell.right() - 8, cell.bottom() - 1, ui.accent);
      const DesignBox picture{cell.x + 5, cell.y + 4, cell.w - 10, 34};
      if (!data.picture(i, row.model, picture))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, cell.center() - 6,
                cell.y + 15, row.focused ? ui.accent : ui.muted);
      ui.text(cell.x + 3, cell.y + 39, cell.w - 6, name, ui.ink, xs, middle);
      if (row.loaded) ui.line(cell.x + 8, cell.y + 3, cell.x + 16, cell.y + 3, ui.accent);
    } else {
      const int y = 42 + int(i) * 19;
      if (row.focused) focus(ui, 9, y, 302, 18);
      else ui.line(13, y + 17, 304, y + 17, ui.rule);
      ui.text(16, y + 3, 26, std::to_string(data.first + int(i) + 1), ui.muted, xs);
      if (!data.picture(i, row.model, {38, y + 1, 42, 16}))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, 52, y + 2, ui.muted);
      ui.text(89, y + 1, 136, name, ui.ink, bold);
      ui.text(230, y + 3, 61, row.label, ui.accent, xs, end);
      if (row.loaded) ui.dot(298, y + 8, 1, ui.accent);
    }
  }
  bottom(ui, data.filtered ? "MATCHES  /  HOLD L/R" : "HOLD L/R  VIEW", "ENTER  OPEN");
}

void graph(DesignCanvas& ui, const DesignMixer& data)
{
  paintChamfer(ui, {142, 40, 170, 175}, 7, ui.surface, ui.muted);
  ui.text(150, 43, 33, "OUT", ui.muted, xs);
  ui.text(191, 43, 112, data.curve, ui.ink, bold, end);
  constexpr DesignBox plot{171, 63, 130, 123};
  ResponseCoordinates coordinate(plot, data.samples);
  for (int i = 0; i <= 8; ++i) {
    const int x = plot.x + (plot.w - 1) * i / 8;
    const int y = plot.y + (plot.h - 1) * i / 8;
    const auto line = i == 4 ? ui.muted : ui.rule;
    ui.line(x, plot.y, x, plot.bottom(), line);
    ui.line(plot.x, y, plot.right(), y, line);
    if (i % 2 == 0) {
      ui.text(145, y - 5, 24, std::to_string(calcRESXto100(coordinate.extent() * (4 - i) / 4)),
              ui.ink, xs, end);
      ui.text(std::min(x - 10, 282), 187, 21, std::to_string(-100 + i * 25), ui.ink, xs, middle);
    }
  }
  ui.border(plot, ui.muted);
  coordinate.trace(ui, 2);
  if (data.input && data.live) {
    const int x = coordinate.x(*data.input), y = coordinate.y(coordinate.outputAt(*data.input));
    paintDash(ui, plot.x, y, x, y, ui.muted);
    paintDash(ui, x, y, x, plot.bottom(), ui.muted);
    ui.dot(x, y, 3, ui.ink);
    ui.dot(x, y, 2, ui.accent);
  }
  paintChamfer(ui, {150, 200, 154, 13}, 3, ui.background, ui.rule);
  ui.text(151, 200, 72, "IN  " + mixInputText(data), ui.accent, xs, middle);
  ui.text(225, 200, 78, "OUT  " + data.outputMicroseconds, ui.accent, xs, middle);
}

void mixer(DesignCanvas& ui, const DesignMixer& data)
{
  header(ui, data.editor ? "MIXER " + data.channel : "MIXER",
         data.editor ? data.status : "", DesignTabs::forSections(data.sections));
  if (data.editor) {
    ui.text(12, 34, 128, data.fieldLabel, ui.muted, xs);
    ui.border({9, 43, 128, 163}, ui.rule);
    for (size_t i = 0; i < data.fields.size(); ++i) {
      const auto& row = data.fields[i];
      const int y = 44 + int(i) * 20;
      if (row.focused) focus(ui, 9, y, 130, 19);
      else ui.line(13, y + 18, 134, y + 18, ui.rule);
      ui.text(15, y + 2, 70, row.label, ui.ink, bold);
      ui.text(86, y + 3, 41, row.value, row.focused && data.editing ? ui.warning : ui.accent, xs, end);
      ui.text(129, y + 3, 7, ">", ui.ink, xs);
    }
    graph(ui, data);
  } else {
    ui.text(14, 38, 222, "CHANNEL     SOURCE      WGT       SW / CURVE", ui.muted, xs);
    ui.text(231, 38, 75, data.status, ui.accent, xs, end);
    for (size_t i = 0; i < data.lines.size(); ++i) {
      const auto& row = data.lines[i];
      const int y = 53 + int(i) * 20;
      if (row.focused) focus(ui, 9, y, 301, 19);
      else ui.line(13, y + 18, 304, y + 18, ui.rule);
      if (row.isAction) ui.text(17, y + 2, 269, row.name, ui.accent, bold);
      else {
        ui.text(17, y + 2, 47, row.channel, ui.ink, xs);
        if (row.mappings > 1) {
          paintChamfer(ui, {62, y + 3, 17, 12}, 2, ui.surface, ui.accent);
          ui.text(62, y + 3, 17, std::to_string(row.mappings), ui.accent, xs, middle);
        }
        ui.text(84, y + 3, 55, row.source, ui.ink, xs);
        ui.rowText(143, y + 3, 37, row.weight, ui.accent, row.active, xs);
        ui.text(182, y + 3, 42, data.monitor ? row.mixed : row.sw, ui.ink, xs);
        ui.text(226, y + 3, 42, data.monitor ? row.output : row.curve, ui.accent, xs);
        ui.text(270, y + 3, 33, row.name, ui.muted, xs, end);
        if (row.picked) ui.dot(12, y + 9, 2, ui.warning);
      }
      if (row.placement)
        ui.fill({11, y + (row.placement > 0 ? 18 : 0), 291, 2}, ui.accent);
    }
  }
  bottom(ui, data.help, data.action);
}

}  // namespace

const DesignPages vectorPages{header, system, library, mixer, 9, 3, 4};
}  // namespace v12
