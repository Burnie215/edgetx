/*
 * Fusion layouts for the V12 interface.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "design_pages.h"

#include <algorithm>

#include "edgetx.h"
#include "storage/modelslist.h"
#include "ui_components.h"

namespace v12 {
namespace {

constexpr auto small = DesignFont::Small;
constexpr auto label = DesignFont::Label;
constexpr auto right = LV_TEXT_ALIGN_RIGHT;
constexpr auto center = LV_TEXT_ALIGN_CENTER;

void header(DesignCanvas& ui, const std::string& title, const std::string& status,
            const DesignTabs& tabs)
{
  ui.header(title, status, tabs);
}

void system(DesignCanvas& ui, const DesignSystem& data)
{
  header(ui, data.category, "", data.tabs);
  for (int i = 0; i < int(data.rows.size()); ++i) {
    const auto& row = data.rows[i];
    const int y = ListMetrics::plainTop + i * ListMetrics::step;
    ui.selectionRow({8, y, 304, ListMetrics::height}, row.focused);
    paintDestination(ui, row, 16, y + 4, 301, y + 10);
    const int left = row.destination ? 36 : 16;
    const int end = row.value.empty() ? 295 : 183;
    ui.text(left, y + 3, end - left, row.label, ui.ink, label);
    ui.text(188, y + 4, row.destination ? 106 : 114, row.value,
            row.edited ? ui.warning : row.focused ? ui.accent : ui.muted, small, right);
  }
  ui.scrollTrack(ListMetrics::plainTop, data.count, data.first, ListMetrics::plainVisible);
}

void library(DesignCanvas& ui, const DesignLibrary& data)
{
  header(ui, data.filtered ? "MODELS / FILTER" : "MODELS", "", DesignTabs::forSections(data.sections));
  if (!data.grid) {
    ui.text(14, 34, 21, "#", ui.muted, small);
    ui.text(75, 34, 90, "NAME", ui.muted, small);
    ui.text(167, 34, 45, "LABEL", ui.muted, small);
    ui.text(215, 34, 35, "SIZE", ui.muted, small, right);
    ui.text(253, 34, 55, "MODIFIED", ui.muted, small, right);
  }
  for (int i = 0; i < int(data.rows.size()); ++i) {
    const auto& row = data.rows[i];
    const auto name = row.model ? row.model->modelName : "New model";
    if (data.grid) {
      const DesignBox cell{8 + (i % 4) * 77, 35 + (i / 4) * 67, 73, 63};
      ui.frame(cell, row.focused);
      if (row.focused) ui.fill({cell.x, cell.y + 3, 2, cell.h - 6}, ui.accent);
      const DesignBox picture{cell.x + 5, cell.y + 4, cell.w - 10, 41};
      if (!data.picture(i, row.model, picture))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, cell.center() - 6,
                cell.y + 18, row.focused ? ui.accent : ui.muted);
      ui.text(cell.x + 3, cell.y + 46, cell.w - 6, name, ui.ink, label, center);
      if (row.loaded) ui.dot(cell.right() - 5, cell.y + 5, 2, ui.accent);
    } else {
      const int y = 50 + i * 19;
      ui.selectionRow({8, y, 304, 18}, row.focused);
      ui.text(15, y + 3, 21, std::to_string(data.first + i + 1), ui.muted, small);
      if (!data.picture(i, row.model, {38, y + 1, 32, 16}) && !row.model)
        ui.icon(DesignIcon::Plus, 47, y + 2, ui.accent);
      ui.text(75, y + 2, 88, name, row.loaded ? ui.accent : ui.ink, label);
      ui.text(167, y + 3, 45, row.label, ui.muted, small);
      ui.text(214, y + 3, 36, row.size, ui.ink, small, right);
      ui.text(253, y + 3, 55, row.date, ui.muted, small, right);
    }
  }
  ui.scrollTrack(data.grid ? 35 : 50, data.total + 1, data.first, data.grid ? 12 : ListMetrics::tableVisible);
}

void mixerChart(DesignCanvas& ui, const DesignMixer& data)
{
  if (data.editor) {
    ui.frame({168, ListMetrics::plainTop, 144, ListMetrics::contentEnd - ListMetrics::plainTop - 1});
    ui.text(176, 42, 127, "OUTPUT %  /  " + data.curve, ui.muted, small);
    ui.line(176, 202, 304, 202, ui.rule);
    ui.text(176, 211, 60, "IN " + mixInputText(data), ui.ink, label, center);
    ui.text(241, 212, 63, "OUT " + data.outputMicroseconds, ui.ink, small, center);
  } else {
    ui.line(166, 33, 166, 236, ui.rule);
    if (data.hasCurve) {
      if (data.groupSamples) {
        ui.text(174, 35, 78, data.channel + " MIX", ui.ink, small);
        ui.text(255, 35, 51, signedPercent(data.output), ui.ink, small, right);
      } else {
        ui.text(175, 35, 130, "CURVE  " + data.curve, ui.ink, small, center);
      }
      ui.line(174, 193, 307, 193, ui.rule);
      ui.text(174, 202, 25, "OFS", ui.muted, small);
      ui.text(200, 201, 36, data.offset, ui.ink, label, right);
      ui.text(244, 202, 20, "SW", ui.muted, small);
      ui.text(265, 201, 42, data.sw, ui.ink, label, right);
      if (!data.placing) {
        ui.line(174, 218, 307, 218, ui.rule);
        ui.text(174, 223, 35, "OUT", ui.muted, small);
        ui.text(214, 221, 93, data.outputMicroseconds, ui.ink, label, right);
      }
    }
  }
  if (!data.hasCurve) return;
  const DesignBox plot = data.editor ? DesignBox{200, 61, 104, 113} : DesignBox{198, 52, 107, 121};
  if (data.groupSamples) {
    paintMixGroupPlot(ui, data, plot, 170);
    return;
  }
  const ResponseCoordinates response(plot, data.samples);
  for (int i = 0; i <= 4; ++i) {
    const int x = plot.x + (plot.w - 1) * i / 4;
    const int y = plot.y + (plot.h - 1) * i / 4;
    ui.line(x, plot.y, x, plot.bottom(), i == 2 ? ui.muted : ui.rule);
    ui.line(plot.x, y, plot.right(), y, i == 2 ? ui.muted : ui.rule);
    ui.text(172, y - 5, 25, std::to_string(calcRESXto100(response.extent() * (2 - i) / 2)),
            ui.muted, small, right);
  }
  const int tickY = plot.bottom() + (data.editor ? 3 : 6);
  ui.text(plot.x - 7, tickY, 29, "-100", ui.muted, small);
  ui.text(plot.center() - 13, tickY, 27, "0", ui.muted, small, center);
  ui.text(plot.right() - 28, tickY, 29, "100", ui.muted, small, right);
  response.trace(ui, 2);
  if (data.input && data.live) {
    const int x = response.x(*data.input), y = response.y(response.outputAt(*data.input));
    // On a flat response the horizontal guide would cover the trace itself.
    if (std::any_of(data.samples.begin() + 1, data.samples.end(),
                    [&](int value) { return value != data.samples.front(); }))
      paintDash(ui, plot.x, y, x, y, ui.ink);
    paintDash(ui, x, y, x, plot.bottom(), ui.muted);
    ui.dot(x, y, 3, ui.ink);
    ui.dot(x, y, 2, ui.accent);
  }
}

void mixerFields(DesignCanvas& ui, const DesignMixer& data)
{
  for (int i = 0; i < int(data.fields.size()); ++i) {
    const auto& row = data.fields[i];
    const int y = ListMetrics::plainTop + i * ListMetrics::step;
    ui.selectionRow({8, y, 153, ListMetrics::height}, row.focused);
    ui.text(15, y + 2, 89, row.label, row.focused ? ui.ink : ui.muted, label);
    const auto valueInk = !row.focused ? ui.ink : data.editing ? ui.warning : ui.accent;
    ui.text(108, y + 3, 48, row.value, valueInk, small, right);
  }
  mixerChart(ui, data);
}

void mixerTable(DesignCanvas& ui, const DesignMixer& data)
{
  const int width = data.monitor ? 304 : 153;
  const int weightX = data.monitor ? 144 : 120;
  constexpr int weightWidth = 38;
  ui.text(14, 34, 57, "CH / SUM", ui.muted, small);
  ui.text(73, 34, 61, "SOURCE", ui.muted, small);
  ui.text(weightX, 34, weightWidth, "WT", ui.muted, small, right);
  if (data.monitor) {
    ui.text(199, 34, 43, "MIX", ui.muted, small, right);
    ui.text(261, 34, 43, "OUT", ui.muted, small, right);
  }
  for (int i = 0; i < int(data.lines.size()); ++i) {
    const auto& row = data.lines[i];
    const int y = 50 + i * ListMetrics::step;
    ui.selectionRow({8, y, width, ListMetrics::height}, row.focused);
    if (row.isAction && !row.channel.empty()) {
      ui.text(15, y + 2, 43, row.channel, row.focused ? ui.accent : ui.muted, label);
      ui.text(73, y + 2, width - 65, "Empty channel", row.focused ? ui.ink : ui.muted, label);
    } else if (row.isAction) {
      ui.text(15, y + 2, width - 14, row.name, ui.accent, label);
    } else {
      if (row.groupStart) {
        ui.text(15, y + 2, 43, row.channel, row.focused ? ui.accent : ui.ink, label);
        if (row.mappings > 1)
          ui.text(54, y + 3, 16, "/" + std::to_string(row.mappings), ui.muted, small, center);
      } else {
        ui.text(40, y + 3, 17, row.channel.substr(row.channel.size() - 1),
                row.focused ? ui.accent : ui.muted, small, right);
      }
      if (row.mappings > 1) {
        const int centerY = y + ListMetrics::height / 2;
        ui.line(70, row.groupStart ? centerY : y - 2, 70, row.groupEnd ? centerY : y + 18, ui.rule);
        ui.line(70, centerY, 72, centerY, row.focused ? ui.accent : ui.rule);
      }
      ui.text(73, y + 2, weightX - 74, row.source, ui.ink, label);
      ui.rowText(weightX, y + 2, weightWidth, row.weight, ui.ink, row.active, label, right);
      if (data.monitor) {
        ui.text(199, y + 2, 43, row.mixed, ui.ink, label, right);
        ui.text(261, y + 2, 43, row.output, ui.ink, label, right);
      }
      if (row.picked) ui.dot(11, y + 8, 2, ui.warning);
    }
    if (row.placement) {
      const int markerY = row.placement > 0 ? std::min(y + ListMetrics::height, LCD_H - 2) : y - 2;
      ui.fill({14, markerY, width - 10, 2}, ui.accent);
    }
  }
  if (!data.monitor) mixerChart(ui, data);
}

void mixer(DesignCanvas& ui, const DesignMixer& data)
{
  header(ui, data.editor ? "MIX EDITOR" : "MIXER",
         data.editor ? data.channel : data.monitor || data.placing ? data.status : "",
         DesignTabs::forSections(data.sections));
  if (data.editor) mixerFields(ui, data);
  else mixerTable(ui, data);
  if (data.placing && !data.monitor)
    ui.text(174, 223, 133, data.listPosition, ui.ink, label, center);
}

}  // namespace

const DesignPages fusionPages{header, system, library, mixer, ListMetrics::tableVisible, 3, 4};
}  // namespace v12
