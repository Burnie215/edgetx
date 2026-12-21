/*
 * Orbit's circular instruments, outlined controls and model cards.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "design_pages.h"

#include <algorithm>
#include <array>

#include "edgetx.h"
#include "storage/modelslist.h"

namespace v12 {
namespace {
constexpr auto small = DesignFont::Small;
constexpr auto label = DesignFont::Label;
constexpr auto bold = DesignFont::Bold;
constexpr auto center = LV_TEXT_ALIGN_CENTER;
constexpr auto right = LV_TEXT_ALIGN_RIGHT;

void header(DesignCanvas& ui, const std::string& title, const std::string& status,
            const DesignTabs& tabs)
{
  ui.border({5, 5, 310, 230}, ui.rule);
  ui.text(13, 9, 119, title, ui.ink, bold);
  ui.line(11, 33, 309, 33, ui.rule);
  const int count = std::min(tabs.count, 5);
  const int first = tabs.first(count);
  for (int i = 0; i < count; ++i) {
    const int x = 132 + i * 23;
    const bool active = first + i == tabs.active;
    if (active) {
      ui.border({x, 7, 21, 21}, ui.accent, 5);
      ui.fill({x + 2, 31, 17, 2}, ui.accent, 1);
    }
    ui.icon(tabs.icon(first + i), x + 4, 11, active ? ui.accent : ui.ink);
  }
  if (!status.empty()) {
    ui.line(255, 9, 255, 26, ui.rule);
    ui.text(260, 11, 46, status, ui.ink, small, right);
  }
}

void bottom(DesignCanvas& ui, const std::string& left, const std::string& rightText)
{
  ui.line(11, 216, 309, 216, ui.rule);
  ui.text(14, 220, 174, left, ui.muted, small);
  ui.text(187, 220, 119, rightText, ui.ink, small, right);
}

void system(DesignCanvas& ui, const DesignSystem& data)
{
  header(ui, data.title, "", {});
  const int count = std::min(data.tabs.count, 5);
  const int first = data.tabs.first(count);
  for (int i = 0; i < count; ++i) {
    const DesignBox tile{10 + i * 60, 39, 57, 34};
    const bool active = i + first == data.tabs.active;
    const auto textColor = active ? ui.background : ui.ink;
    ui.fill(tile, active ? ui.accent : ui.surface, 7);
    if (!active) ui.border(tile, ui.rule, 7);
    ui.icon(data.tabs.icon(i + first), tile.center() - 6, 43, textColor);
    ui.text(tile.x, 57, tile.w, data.tabs.labels[i + first], textColor, small, center);
  }
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const int y = 78 + int(i) * 19;
    if (row.focused) {
      ui.fill({10, y, 300, 18}, ui.selected, 5);
      ui.border({10, y, 300, 18}, ui.accent, 5);
    } else {
      ui.line(16, y + 17, 304, y + 17, ui.rule);
    }
    paintDestination(ui, row, 17, y + 2, 299, y + 9);
    const int left = row.destination ? 37 : 18;
    ui.text(left, y + 2, (row.value.empty() ? 292 : 185) - left, row.label, ui.ink, bold);
    ui.text(189, y + 3, 104, row.value, row.edited ? ui.warning : row.focused ? ui.accent : ui.muted, small, right);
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
      const DesignBox card{10 + int(i % 4) * 75, 43 + int(i / 4) * 85, 72, 81};
      ui.fill(card, ui.surface, 7);
      ui.border(card, row.focused ? ui.accent : ui.rule, 7);
      if (row.focused) ui.border({card.x + 1, card.y + 1, card.w - 2, card.h - 2}, ui.accent, 6);
      const DesignBox picture{card.x + 4, card.y + 6, card.w - 8, 48};
      if (!data.picture(i, row.model, picture))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus,
                card.center() - 6, card.y + 23, row.focused ? ui.accent : ui.muted);
      ui.text(card.x + 3, card.y + 61, card.w - 6, name, row.focused ? ui.accent : ui.ink, bold, center);
      if (row.loaded) ui.dot(card.right() - 7, card.y + 7, 2, ui.accent);
    } else {
      const int y = 41 + int(i) * 21;
      if (row.focused) {
        ui.fill({11, y, 298, 20}, ui.selected, 5);
        ui.border({11, y, 298, 20}, ui.accent, 5);
      } else {
        ui.line(19, y + 19, 303, y + 19, ui.rule);
      }
      if (!data.picture(i, row.model, {38, y + 1, 45, 18}))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, 53, y + 2, ui.muted);
      ui.text(18, y + 3, 20, std::to_string(data.first + int(i) + 1), ui.muted, small);
      ui.text(89, y + 2, 138, name, ui.ink, label);
      ui.text(236, y + 3, 58, row.label, ui.muted, small);
      if (row.loaded) ui.dot(302, y + 9, 2, ui.accent);
    }
  }
  bottom(ui, data.filtered ? "FILTERED  /  HOLD L/R" : "HOLD L/R  VIEW",
         data.selected ? "ENTER  ACTIONS" : "ENTER  CREATE");
}

void graph(DesignCanvas& ui, const DesignMixer& data)
{
  constexpr DesignBox plot{166, 57, 141, 130};
  ResponseCoordinates response(plot, data.samples);
  ui.text(141, 39, 100, "OUT %", ui.ink, small);
  ui.border(plot, ui.muted);
  for (int i = 0; i <= 4; ++i) {
    const int in = -RESX + (2 * RESX * i) / 4;
    const int out = response.extent() * (2 - i) / 2;
    const int x = response.x(in), y = response.y(out);
    ui.line(x, plot.y, x, plot.bottom(), i == 2 ? ui.muted : ui.rule);
    ui.line(plot.x, y, plot.right(), y, i == 2 ? ui.muted : ui.rule);
    ui.text(137, y - 5, 25, std::to_string(calcRESXto100(out)), ui.ink, small, right);
    ui.text(std::min(x - 11, 292), 189, 24, std::to_string(calcRESXto100(in)), ui.ink, small, center);
  }
  response.trace(ui, 2);
  if (data.input && data.live) {
    const int x = response.x(*data.input), y = response.y(response.outputAt(*data.input));
    paintDash(ui, plot.x, y, x, y, ui.ink);
    paintDash(ui, x, y, x, plot.bottom(), ui.ink);
    ui.dot(x, y, 3, ui.ink);
    ui.dot(x, y, 2, ui.accent);
  }
  ui.border({147, 202, 160, 14}, ui.rule, 4);
  ui.text(152, 202, 70, "IN  " + mixInputText(data), ui.accent, small, center);
  ui.text(225, 202, 77, "OUT  " + data.outputMicroseconds, ui.accent, small, center);
}

void mixer(DesignCanvas& ui, const DesignMixer& data)
{
  header(ui, data.editor ? "MIXER " + data.channel : "MIXER", data.editor ? data.status : "",
         DesignTabs::forSections(data.sections));
  if (data.editor) {
    ui.text(12, 34, 128, data.fieldLabel, ui.muted, small);
    ui.fill({10, 43, 122, 164}, ui.surface, 5);
    ui.border({10, 43, 122, 164}, ui.rule, 5);
    for (size_t i = 0; i < data.fields.size(); ++i) {
      const auto& row = data.fields[i];
      const int y = 45 + int(i) * 20;
      if (row.focused) {
        ui.fill({10, y, 122, 19}, ui.selected, 5);
        ui.border({10, y, 122, 19}, ui.accent, 5);
      } else {
        ui.line(15, y + 18, 127, y + 18, ui.rule);
      }
      ui.text(16, y + 2, 67, row.label, ui.ink, label);
      ui.text(82, y + 3, 44, row.value, row.focused && data.editing ? ui.warning : ui.accent, small, right);
    }
    graph(ui, data);
  } else {
    ui.text(15, 40, 193, "CH / MAPPINGS     SOURCE      WEIGHT       CURVE", ui.muted, small);
    ui.text(227, 40, 77, data.status, ui.accent, small, right);
    for (size_t i = 0; i < data.lines.size(); ++i) {
      const auto& row = data.lines[i];
      const int y = 53 + int(i) * 20;
      if (row.focused) {
        ui.fill({10, y, 300, 19}, ui.selected, 5);
        ui.border({10, y, 300, 19}, ui.accent, 5);
      } else ui.line(14, y + 18, 307, y + 18, ui.rule);
      if (row.isAction) ui.text(17, y + 2, 272, row.name, ui.accent, label);
      else {
        ui.text(17, y + 2, 48, row.channel, ui.ink);
        if (row.mappings > 1) {
          ui.border({61, y + 3, 17, 12}, ui.accent, 4);
          ui.text(61, y + 3, 17, std::to_string(row.mappings), ui.accent, small, center);
        }
        ui.text(86, y + 3, 52, row.source, ui.ink, small);
        ui.rowText(141, y + 3, 46, row.weight, ui.accent, row.active, small);
        ui.text(188, y + 3, 48, data.monitor ? row.mixed : row.curve, ui.ink, small);
        ui.text(243, y + 3, 59, data.monitor ? row.output : row.name.empty() ? row.sw : row.name,
                ui.muted, small, right);
        if (row.picked) ui.dot(13, y + 9, 2, ui.warning);
      }
      if (row.placement)
        ui.fill({12, y + (row.placement > 0 ? 18 : 0), 294, 2}, ui.accent, 1);
    }
  }
  bottom(ui, data.help, data.action);
}

}  // namespace

const DesignPages orbitPages{header, system, library, mixer, 8, 2, 4};
}  // namespace v12
