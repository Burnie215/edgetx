/*
 * Atlas's numbered data tables and plotting grid.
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
constexpr auto label = DesignFont::Label;
constexpr auto center = LV_TEXT_ALIGN_CENTER;
constexpr auto right = LV_TEXT_ALIGN_RIGHT;

std::string tabLabel(const std::string& label)
{
  if (label == "Favorites") return "Fav";
  if (label == "Warnings") return "Warn";
  if (label == "Hardware") return "HW";
  if (label == "Date/Time") return "Clock";
  if (label == "Screens") return "Views";
  if (label == "CHANNELS") return "CH";
  if (label == "SWITCHES") return "LOGIC";
  return label;
}

void header(DesignCanvas& ui, const std::string& title, const std::string& status,
            const DesignTabs& tabs)
{
  ui.border({5, 6, 310, 228}, ui.rule);
  ui.text(12, 10, 103, title, ui.ink, bold);
  ui.line(109, 9, 109, 30, ui.muted);
  ui.line(9, 36, 309, 36, ui.rule);
  const int count = std::min(tabs.count, 5);
  const int first = tabs.first(count);
  for (int i = 0; i < count; ++i) {
    const int width = status.empty() ? 199 / count : 146 / count;
    const int x = 111 + i * width;
    const int index = i + first;
    const bool current = index == tabs.active;
    const auto color = current ? ui.accent : ui.ink;
    ui.icon(tabs.icon(index), x + (width - 13) / 2, 8, color);
    if (tabs.labels && index < tabs.iconCount)
      ui.text(x + 1, 21, width - 2, tabLabel(tabs.labels[index]), color, tiny, center);
    if (current) ui.fill({x + 6, 34, width - 12, 2}, ui.accent);
  }
  if (!status.empty()) {
    ui.line(261, 9, 261, 30, ui.rule);
    ui.text(263, 12, 43, status, ui.ink, tiny, right);
  }
}

void locate(DesignCanvas& ui, DesignBox row)
{
  ui.fill(row, ui.selected);
  ui.line(row.x + 5, row.y, row.right() - 5, row.y, ui.rule);
  ui.line(row.x + 5, row.bottom(), row.right() - 5, row.bottom(), ui.rule);
  paintCorners(ui, row, 5, ui.accent);
}

void bottom(DesignCanvas& ui, const std::string& left, const std::string& rightText)
{
  ui.line(9, 220, 310, 220, ui.rule);
  ui.text(11, 222, 174, left, ui.muted, tiny);
  ui.text(189, 222, 118, rightText, ui.ink, tiny, right);
}

std::string number(int n)
{
  return std::string(n < 10 ? "0" : "") + std::to_string(n);
}

void system(DesignCanvas& ui, const DesignSystem& data)
{
  header(ui, data.title, "", data.tabs);
  ui.text(12, 42, 166, data.category, ui.accent, tiny);
  ui.line(10, 56, 309, 56, ui.rule);
  ui.line(175, 56, 175, 210, ui.rule);
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const int y = 57 + 22 * int(i);
    if (row.focused) locate(ui, {10, y, 300, 21});
    else ui.line(12, y + 20, 307, y + 20, ui.rule);
    const auto color = row.focused ? ui.accent : ui.ink;
    paintDestination(ui, row, 19, y + 4, 299, y + 10);
    if (!row.destination) ui.text(16, y + 4, 22, number(row.number), color, tiny);
    ui.text(43, y + 3, row.value.empty() ? 248 : 128, row.label, color, label);
    ui.text(182, y + 4, 109, row.value, row.edited ? ui.warning : row.focused ? ui.accent : ui.muted, tiny);
  }
  bottom(ui, data.message.empty() ? "L/R  CATEGORY" : data.message, data.action);
}

void library(DesignCanvas& ui, const DesignLibrary& data)
{
  header(ui, "MODELS", "", DesignTabs::forSections(data.sections));
  if (!data.grid) {
    ui.text(13, 40, 22, "#", ui.muted, tiny);
    ui.text(39, 40, 99, "NAME", ui.ink, tiny);
    ui.text(145, 40, 51, "LABEL", ui.ink, tiny);
    ui.text(199, 40, 48, "SIZE", ui.ink, tiny);
    ui.text(251, 40, 57, "IMAGE", ui.muted, tiny, center);
    ui.line(140, 52, 140, 215, ui.rule);
    ui.line(195, 52, 195, 215, ui.rule);
    ui.line(245, 52, 245, 215, ui.rule);
  }
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const auto name = row.model ? row.model->modelName : "New model";
    const auto color = row.focused ? ui.accent : ui.ink;
    if (data.grid) {
      const DesignBox box{10 + int(i % 4) * 75, 41 + int(i / 4) * 58, 75, 56};
      if (row.focused) locate(ui, box);
      ui.line(box.x + 2, box.bottom(), box.right() - 2, box.bottom(), ui.rule);
      const DesignBox picture{box.x + 5, box.y + 3, box.w - 10, 34};
      if (!data.picture(i, row.model, picture))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, box.center() - 6, box.y + 13, color);
      ui.text(box.x + 3, box.y + 40, box.w - 6, name, color, tiny, center);
      if (row.loaded) ui.dot(box.right() - 7, box.y + 6, 1, ui.accent);
    } else {
      const int y = 52 + int(i) * 16;
      if (row.focused) locate(ui, {9, y, 301, 16});
      else ui.line(11, y + 15, 308, y + 15, ui.rule);
      ui.text(14, y + 2, 22, number(data.first + int(i) + 1), color, tiny);
      ui.text(39, y + 1, 99, name, color, label);
      ui.text(145, y + 2, 47, row.label, ui.muted, tiny);
      ui.text(199, y + 2, 42, row.size, ui.ink, tiny);
      if (!data.picture(i, row.model, {250, y + 1, 50, 14}) && !row.model)
        ui.icon(DesignIcon::Plus, 268, y + 1, ui.accent);
      if (row.loaded) ui.dot(303, y + 7, 2, ui.accent);
    }
  }
  bottom(ui, data.filtered ? "MATCHES  /  HOLD L/R" : "HOLD L/R  VIEW", "ENTER  OPEN");
}

void responsePlot(DesignCanvas& ui, const DesignMixer& data)
{
  ui.line(162, 45, 162, 213, ui.rule);
  const std::string title = data.channel.empty() ? "TRANSFER" :
      data.channel + (data.groupSamples ? " MIX" : "  Transfer");
  ui.text(174, 45, 133, title, ui.ink, label, center);
  if (!data.hasCurve) return;
  constexpr DesignBox bounds{189, 67, 117, 119};
  if (data.groupSamples) {
    paintMixGroupPlot(ui, data, bounds, 164);
    ui.text(168, 204, 68, "MIX " + signedPercent(data.output), ui.accent, tiny, center);
    ui.text(238, 204, 70, "OUT " + data.outputMicroseconds, ui.ink, tiny, center);
    return;
  }
  ResponseCoordinates response(bounds, data.samples);
  ui.border(bounds, ui.ink);
  ui.line(response.x(0), bounds.y, response.x(0), bounds.bottom(), ui.rule);
  ui.line(bounds.x, response.y(0), bounds.right(), response.y(0), ui.rule);
  for (int i = 0; i <= 4; ++i) {
    const int x = bounds.x + (bounds.w - 1) * i / 4, y = bounds.y + (bounds.h - 1) * i / 4;
    ui.line(x, bounds.y, x, bounds.y + 4, ui.ink);
    ui.line(x, bounds.bottom() - 4, x, bounds.bottom(), ui.ink);
    ui.line(bounds.x, y, bounds.x + 4, y, ui.ink);
    ui.line(bounds.right() - 4, y, bounds.right(), y, ui.ink);
    ui.text(164, y - 5, 22, std::to_string(calcRESXto100(response.extent() * (2 - i) / 2)),
            ui.muted, tiny, right);
    ui.text(std::min(x - 9, 292), 187, 21, std::to_string(-100 + 50 * i), ui.muted, tiny, center);
  }
  response.trace(ui);
  if (data.input && data.live) {
    const int x = response.x(*data.input), y = response.y(response.outputAt(*data.input));
    paintDash(ui, bounds.x, y, x, y, ui.ink);
    paintDash(ui, x, y, x, bounds.bottom(), ui.ink);
    ui.dot(x, y, 3, ui.accent);
  }
  ui.text(168, 204, 68, "IN  " + mixInputText(data), ui.accent, tiny, center);
  ui.text(238, 204, 70, "OUT  " + data.outputMicroseconds, ui.accent, tiny, center);
}

void mixer(DesignCanvas& ui, const DesignMixer& data)
{
  header(ui, "MIXER", data.channel, DesignTabs::forSections(data.sections));
  ui.text(13, 45, 15, "#", ui.muted, tiny);
  if (data.editor) ui.text(34, 45, 120, data.fieldLabel, ui.ink, tiny);
  else {
    ui.text(29, 45, 30, "CH", ui.muted, tiny);
    ui.text(60, 45, 33, "SRC", ui.muted, tiny);
    ui.text(96, 45, 24, data.monitor ? "MIX" : "WT%", ui.muted, tiny);
    ui.text(122, 45, 19, data.monitor ? "OUT" : "OF%", ui.muted, tiny);
    if (!data.monitor) ui.text(143, 45, 13, "CV", ui.muted, tiny);
  }
  ui.line(11, 59, 155, 59, ui.rule);
  ui.line(33, 59, 33, 210, ui.rule);
  if (data.editor) {
    ui.line(104, 59, 104, 210, ui.rule);
    for (size_t i = 0; i < data.fields.size(); ++i) {
      const auto& row = data.fields[i];
      const int y = 60 + int(i) * 19;
      if (row.focused) locate(ui, {10, y, 146, 18});
      else ui.line(11, y + 17, 154, y + 17, ui.rule);
      const auto color = row.focused ? ui.accent : ui.ink;
      ui.text(14, y + 3, 17, number(row.number), color, tiny);
      ui.text(39, y + 2, 65, row.label, color, tiny);
      ui.text(107, y + 2, 44, row.value, row.focused && data.editing ? ui.warning : color, tiny, right);
    }
  } else {
    for (int x : {57, 95, 120, 139}) {
      if (!data.monitor || x != 139) ui.line(x, 59, x, 210, ui.rule);
    }
    for (size_t i = 0; i < data.lines.size(); ++i) {
      const auto& row = data.lines[i];
      const int y = 60 + int(i) * 19;
      if (row.focused) locate(ui, {10, y, 146, 18});
      else ui.line(11, y + 17, 154, y + 17, ui.rule);
      if (row.isAction) ui.text(16, y + 2, 134, row.name, ui.accent, tiny);
      else {
        ui.text(14, y + 3, 18, number(row.number), ui.muted, tiny);
        ui.text(33, y + 3, 14, row.channel.substr(2, 2), ui.ink, tiny);
        if (row.mappings > 1) ui.text(47, y + 3, 9, std::to_string(row.mappings), ui.accent, tiny);
        ui.text(60, y + 3, 34, row.source, ui.ink, tiny);
        ui.rowText(96, y + 3, 22, withoutPercentUnit(data.monitor ? row.mixed : row.weight),
                   ui.accent, !data.monitor && row.active, tiny, right);
        ui.text(122, y + 3, data.monitor ? 32 : 16,
                withoutPercentUnit(data.monitor ? row.output : row.offset), ui.ink, tiny, right);
        if (!data.monitor) ui.text(141, y + 3, 17, row.curve, ui.ink, tiny);
        if (row.picked) ui.dot(11, y + 9, 2, ui.warning);
      }
      if (row.placement) ui.fill({11, y + (row.placement > 0 ? 17 : 0), 145, 2}, ui.accent);
    }
  }
  responsePlot(ui, data);
  bottom(ui, data.help, data.action);
}

}  // namespace

const DesignPages atlasPages{header, system, library, mixer, 10, 3, 4};
}  // namespace v12
