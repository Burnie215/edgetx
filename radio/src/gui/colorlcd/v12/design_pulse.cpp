/*
 * Pulse's raster panels, segmented rails and square brackets.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "design_pages.h"

#include <algorithm>

#include "edgetx.h"
#include "storage/modelslist.h"

namespace v12 {
namespace {
constexpr auto tiny = DesignFont::Small;
constexpr auto bold = DesignFont::Bold;
constexpr auto center = LV_TEXT_ALIGN_CENTER;
constexpr auto right = LV_TEXT_ALIGN_RIGHT;

void horizontal(DesignCanvas& ui, int x, int y, int width, lv_color_t color)
{
  const int third = width / 3;
  for (int i = 0; i < 3; ++i) ui.line(x + i * third, y, x + (i + 1) * third - 3, y, color);
}

void header(DesignCanvas& ui, const std::string& title, const std::string& status,
            const DesignTabs& tabs)
{
  ui.border({5, 5, 310, 230}, ui.ink);
  ui.border({6, 6, 308, 228}, ui.rule);
  ui.text(12, 10, 124, "[ " + title + " ]", ui.ink, bold);
  horizontal(ui, 12, 34, 296, ui.muted);
  const int count = std::min(tabs.count, 5);
  const int first = tabs.first(count);
  for (int i = 0; i < count; ++i) {
    const int x = 138 + i * 22;
    const bool current = i + first == tabs.active;
    if (i) ui.line(x - 1, 10, x - 1, 29, ui.rule);
    if (current) paintCorners(ui, {x + 1, 9, 19, 21}, 4, ui.accent);
    ui.icon(tabs.icon(i + first), x + 4, 13, current ? ui.accent : ui.ink);
  }
  ui.text(251, 12, 55, status, ui.accent, tiny, right);
}

void bottom(DesignCanvas& ui, const std::string& left, const std::string& rightText)
{
  horizontal(ui, 12, 218, 296, ui.rule);
  ui.text(13, 221, 175, left, ui.muted, tiny);
  ui.text(188, 221, 119, rightText, ui.accent, tiny, right);
}

void highlight(DesignCanvas& ui, DesignBox box)
{
  ui.fill(box, ui.selected);
  ui.border(box, ui.accent);
  paintCorners(ui, {box.x + 2, box.y + 2, box.w - 4, box.h - 4}, 4, ui.accent);
}

void system(DesignCanvas& ui, const DesignSystem& data)
{
  header(ui, data.title, "", {});
  const int count = std::min(data.tabs.count, 5);
  const int first = data.tabs.first(count);
  for (int i = 0; i < count; ++i) {
    const int x = 11 + i * 60;
    const bool active = i + first == data.tabs.active;
    ui.line(x, 41, x, 72, ui.rule);
    ui.line(x + 2, 73, x + 55, 73, ui.rule);
    if (active) {
      ui.fill({x + 2, 40, 54, 33}, ui.surface);
      paintCorners(ui, {x + 3, 41, 52, 31}, 6, ui.accent);
    }
    const auto ink = active ? ui.accent : ui.ink;
    ui.icon(data.tabs.icon(i + first), x + 21, 43, ink);
    ui.text(x + 2, 58, 54, data.tabs.labels[i + first], ink, tiny, center);
  }
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const int y = 78 + int(i) * 19;
    if (row.focused) highlight(ui, {11, y, 298, 18});
    else horizontal(ui, 13, y + 17, 294, ui.muted);
    paintDestination(ui, row, 18, y + 2, 298, y + 9);
    const int left = row.destination ? 38 : 17;
    ui.text(left, y + 2, (row.value.empty() ? 291 : 172) - left, row.label, ui.ink, bold);
    ui.text(177, y + 4, 111, row.value, row.edited ? ui.warning : ui.accent, tiny, right);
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
      const DesignBox cell{11 + int(i % 4) * 75, 43 + int(i / 4) * 57, 72, 53};
      const auto ink = row.focused ? ui.accent : ui.ink;
      ui.border(cell, row.focused ? ui.accent : ui.muted);
      paintCorners(ui, {cell.x + 3, cell.y + 3, cell.w - 6, cell.h - 6}, 4, ink);
      if (!data.picture(i, row.model, {cell.x + 6, cell.y + 6, cell.w - 12, 30}))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, cell.center() - 6, cell.y + 13, ink);
      ui.text(cell.x + 4, cell.y + 37, cell.w - 8, name, ink, tiny, center);
      if (row.loaded) ui.fill({cell.right() - 13, cell.y + 7, 6, 2}, ui.accent);
    } else {
      const int y = 43 + int(i) * 19;
      if (row.focused) highlight(ui, {11, y, 298, 18});
      else horizontal(ui, 12, y + 17, 296, ui.rule);
      ui.text(17, y + 3, 23, std::to_string(data.first + int(i) + 1), ui.accent, tiny);
      ui.text(48, y + 2, 127, name, ui.ink, bold);
      ui.text(178, y + 3, 54, row.label, ui.muted, tiny);
      if (!data.picture(i, row.model, {234, y + 1, 55, 16}))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, 254, y + 2, ui.muted);
      if (row.loaded) ui.fill({295, y + 6, 7, 3}, ui.accent);
    }
  }
  bottom(ui, data.filtered ? "FILTERED  /  HOLD L/R" : "HOLD L/R  VIEW", "ENTER  OPEN");
}

void graph(DesignCanvas& ui, const DesignMixer& data)
{
  paintCorners(ui, {150, 43, 157, 167}, 7, ui.muted);
  ui.text(162, 46, 135, "INPUT / OUTPUT (%)", ui.ink, tiny, center);
  constexpr DesignBox box{177, 64, 124, 113};
  ResponseCoordinates response(box, data.samples);
  ui.border(box, ui.muted);
  for (int i = 0; i <= 4; ++i) {
    const int x = box.x + (box.w - 1) * i / 4, y = box.y + (box.h - 1) * i / 4;
    if (i > 0 && i < 4) {
      paintDash(ui, box.x, y, box.right(), y, ui.rule);
      paintDash(ui, x, box.y, x, box.bottom(), ui.rule);
    }
    ui.text(153, y - 5, 22, std::to_string(calcRESXto100(response.extent() * (2 - i) / 2)),
            ui.ink, tiny, right);
    ui.text(std::min(x - 10, 285), 179, 22, std::to_string(-100 + i * 50), ui.ink, tiny, center);
  }
  response.trace(ui);
  if (data.input && data.live) {
    const int x = response.x(*data.input), y = response.y(response.outputAt(*data.input));
    paintDash(ui, box.x, y, x, y, ui.ink);
    paintDash(ui, x, y, x, box.bottom(), ui.ink);
    ui.dot(x, y, 3, ui.accent);
  }
  ui.text(159, 196, 70, "IN  " + mixInputText(data), ui.accent, tiny, center);
  ui.text(231, 196, 73, "OUT  " + data.outputMicroseconds, ui.accent, tiny, center);
}

void mixer(DesignCanvas& ui, const DesignMixer& data)
{
  header(ui, data.editor ? "MIXER " + data.channel : "MIXER", data.editor ? data.status : "",
         DesignTabs::forSections(data.sections));
  if (data.editor) {
    ui.text(12, 34, 128, data.fieldLabel, ui.muted, tiny);
    for (size_t i = 0; i < data.fields.size(); ++i) {
      const auto& row = data.fields[i];
      const int y = 46 + int(i) * 20;
      if (row.focused) highlight(ui, {11, y, 130, 19});
      else horizontal(ui, 12, y + 18, 129, ui.muted);
      ui.text(17, y + 2, 71, row.label, ui.ink, bold);
      ui.text(89, y + 3, 45, row.value, row.focused && data.editing ? ui.warning : ui.accent, tiny, right);
    }
    graph(ui, data);
  } else {
    ui.fill({11, 40, 298, 15}, ui.surface);
    ui.text(14, 41, 213, "CH / SUM    SOURCE     WT     SW / CURVE", ui.muted, tiny);
    ui.text(228, 41, 75, data.status, ui.accent, tiny, right);
    for (size_t i = 0; i < data.lines.size(); ++i) {
      const auto& row = data.lines[i];
      const int y = 56 + int(i) * 19;
      if (row.focused) highlight(ui, {11, y, 298, 18});
      else horizontal(ui, 13, y + 17, 295, ui.rule);
      if (row.isAction) ui.text(17, y + 2, 279, row.name, ui.accent, bold);
      else {
        ui.text(16, y + 3, 39, row.channel, ui.ink, tiny);
        if (row.mappings > 1) {
          paintCorners(ui, {57, y + 3, 19, 12}, 3, ui.accent);
          ui.text(58, y + 3, 17, std::to_string(row.mappings), ui.accent, tiny, center);
        }
        ui.text(83, y + 3, 56, row.source, ui.ink, tiny);
        ui.rowText(143, y + 3, 40, row.weight, ui.accent, row.active, tiny);
        ui.text(184, y + 3, 38, data.monitor ? row.mixed : row.sw, ui.ink, tiny);
        ui.text(225, y + 3, 41, data.monitor ? row.output : row.curve, ui.accent, tiny);
        ui.text(269, y + 3, 34, row.name, ui.muted, tiny, right);
        if (row.picked) ui.dot(13, y + 9, 2, ui.warning);
      }
      if (row.placement)
        horizontal(ui, 12, y + (row.placement > 0 ? 17 : 0), 294, ui.accent);
    }
  }
  bottom(ui, data.help, data.action);
}

}  // namespace

const DesignPages pulsePages{header, system, library, mixer, 9, 3, 4};
}  // namespace v12
