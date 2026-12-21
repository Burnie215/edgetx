/*
 * Stack's horizontal instrument bands and dense data rows.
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

void header(DesignCanvas& ui, const std::string& title, const std::string& status,
            const DesignTabs& tabs)
{
  ui.border({6, 6, 308, 228}, ui.rule);
  ui.fill({7, 7, 306, 19}, ui.surface);
  ui.text(12, 9, 94, "HelloRadio V12", ui.ink, tiny);
  ui.text(109, 8, 102, title, ui.ink, bold, center);
  ui.text(216, 10, 87, status, ui.accent, tiny, right);
  ui.line(9, 26, 310, 26, ui.rule);
  const int count = std::min(tabs.count, 5);
  const int first = tabs.first(count);
  if (!count) return;
  const int stride = 300 / count;
  for (int i = 0; i < count; ++i) {
    const int x = 10 + i * stride;
    const bool current = i + first == tabs.active;
    ui.icon(tabs.icon(i + first), x + stride / 2 - 6, 29, current ? ui.accent : ui.muted);
    if (current) ui.fill({x + 7, 44, stride - 14, 2}, ui.accent);
  }
  ui.line(9, 46, 310, 46, ui.rule);
}

void strip(DesignCanvas& ui, DesignBox box, bool active)
{
  if (active) {
    ui.fill(box, ui.selected);
    ui.fill({box.x, box.y, 3, box.h}, ui.accent);
  }
  ui.line(box.x, box.bottom(), box.right(), box.bottom(), ui.rule);
}

void bottom(DesignCanvas& ui, const std::string& left, const std::string& rightText)
{
  ui.line(10, 217, 310, 217, ui.rule);
  ui.text(13, 220, 179, left, ui.muted, tiny);
  ui.text(197, 220, 110, rightText, ui.ink, tiny, right);
}

void system(DesignCanvas& ui, const DesignSystem& data)
{
  header(ui, data.title, "", data.tabs);
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const int y = 52 + int(i) * 23;
    strip(ui, {10, y, 299, 22}, row.focused);
    paintDestination(ui, row, 21, y + 4, 297, y + 11);
    const int left = row.destination ? 40 : 23;
    ui.text(left, y + 3, (row.value.empty() ? 289 : 143) - left, row.label, ui.ink, bold);
    ui.text(151, y + 5, 139, row.value, row.edited ? ui.warning : ui.ink, tiny);
  }
  bottom(ui, data.message.empty() ? data.category : data.message, data.action);
}

void library(DesignCanvas& ui, const DesignLibrary& data)
{
  header(ui, "MODELS", "", DesignTabs::forSections(data.sections));
  if (!data.grid) {
    ui.text(15, 49, 18, "#", ui.muted, tiny);
    ui.text(39, 49, 117, "MODEL", ui.ink, tiny);
    ui.text(162, 49, 44, "LABEL", ui.ink, tiny);
    ui.text(210, 49, 41, "SIZE", ui.ink, tiny);
    ui.text(252, 49, 55, "MODIFIED", ui.ink, tiny, right);
  }
  for (size_t i = 0; i < data.rows.size(); ++i) {
    const auto& row = data.rows[i];
    const auto name = row.model ? row.model->modelName : "New model";
    if (data.grid) {
      const DesignBox cell{10 + int(i % 4) * 75, 49 + int(i / 4) * 55, 75, 54};
      ui.fill(cell, row.focused ? ui.selected : ui.surface);
      if (row.focused) ui.fill({cell.x, cell.y + 2, 3, cell.h - 4}, ui.accent);
      ui.line(cell.x, cell.bottom(), cell.right(), cell.bottom(), ui.rule);
      ui.line(cell.right(), cell.y + 5, cell.right(), cell.bottom() - 3, ui.rule);
      if (!data.picture(i, row.model, {cell.x + 5, cell.y + 4, cell.w - 10, 32}))
        ui.icon(row.model ? DesignIcon::Flight : DesignIcon::Plus, cell.center() - 6,
                cell.y + 11, ui.muted);
      ui.text(cell.x + 6, cell.y + 38, cell.w - 12, name, ui.ink, tiny, center);
      if (row.loaded) ui.line(cell.x + 12, cell.bottom() - 2, cell.right() - 12, cell.bottom() - 2, ui.accent);
    } else {
      const int y = 63 + int(i) * 17;
      strip(ui, {10, y, 299, 17}, row.focused);
      const int number = data.first + int(i) + 1;
      ui.text(15, y + 2, 21, (number < 10 ? "0" : "") + std::to_string(number), ui.muted, tiny);
      if (!data.picture(i, row.model, {38, y + 1, 38, 15}) && !row.model)
        ui.icon(DesignIcon::Plus, 49, y + 1, ui.accent);
      ui.text(80, y + 2, 80, name, row.loaded ? ui.accent : ui.ink, tiny);
      ui.text(162, y + 2, 44, row.label, ui.ink, tiny);
      ui.text(210, y + 2, 40, row.size, ui.ink, tiny);
      ui.text(250, y + 2, 55, row.date, ui.muted, tiny, right);
    }
  }
  bottom(ui, data.filtered ? "FILTERED  /  HOLD L/R" : "HOLD L/R  VIEW", "ENTER  OPEN");
}

void graph(DesignCanvas& ui, const DesignMixer& data)
{
  ui.line(163, 52, 163, 191, ui.rule);
  const std::string title = data.groupSamples ? data.channel + " MIX" :
      data.hasCurve ? "CURVE  " + data.curve : "CHANNEL RESPONSE";
  ui.text(179, 52, 122, title, ui.ink, tiny, center);
  if (!data.hasCurve) return;
  constexpr DesignBox box{187, 67, 117, 110};
  if (data.groupSamples) {
    paintMixGroupPlot(ui, data, box, 164);
    return;
  }
  ResponseCoordinates response(box, data.samples);
  for (int i = 0; i <= 4; ++i) {
    const int x = box.x + (box.w - 1) * i / 4, y = box.y + (box.h - 1) * i / 4;
    ui.line(x, box.y, x, box.bottom(), ui.rule);
    ui.line(box.x, y, box.right(), y, ui.rule);
    ui.text(164, y - 5, 21, std::to_string(calcRESXto100(response.extent() * (2 - i) / 2)),
            ui.ink, tiny, right);
    ui.text(std::min(x - 10, 291), box.bottom() + 2, 21, std::to_string(-100 + i * 50),
            ui.ink, tiny, center);
  }
  ui.border(box, ui.muted);
  response.trace(ui, 2);
  if (data.input && data.live) {
    const int x = response.x(*data.input), y = response.y(response.outputAt(*data.input));
    paintDash(ui, box.x, y, x, y, ui.ink);
    paintDash(ui, x, y, x, box.bottom(), ui.muted);
    ui.dot(x, y, 3, ui.ink);
    ui.dot(x, y, 2, ui.accent);
  }
}

void mixer(DesignCanvas& ui, const DesignMixer& data)
{
  header(ui, "MIXER", !data.channel.empty() ? data.channel :
                      data.monitor || data.placing ? data.status : "",
         DesignTabs::forSections(data.sections));
  ui.text(14, 49, 146, data.editor ? data.fieldLabel : data.monitor ?
          "#    SOURCE      MIX     LIVE" : "#    SOURCE     WT     OFS    CRV", ui.muted, tiny);
  if (data.editor) {
    for (size_t i = 0; i < data.fields.size(); ++i) {
      const auto& row = data.fields[i];
      const int y = 63 + int(i) * 16;
      strip(ui, {10, y, 147, 16}, row.focused);
      ui.text(16, y + 1, 20, std::to_string(row.number), ui.muted, tiny);
      ui.text(42, y + 1, 68, row.label, ui.ink, tiny);
      ui.text(110, y + 1, 43, row.value, row.focused && data.editing ? ui.warning : ui.accent, tiny, right);
    }
  } else {
    for (size_t i = 0; i < data.lines.size(); ++i) {
      const auto& row = data.lines[i];
      const int y = 63 + int(i) * 16;
      strip(ui, {10, y, 147, 16}, row.focused);
      if (row.isAction) ui.text(16, y + 1, 138, row.name, ui.accent, tiny);
      else {
        ui.text(16, y + 1, 21, row.channel.substr(2, 2), ui.ink, tiny);
        if (row.mappings > 1)
          ui.text(39, y + 1, 16, std::to_string(row.mappings), ui.accent, tiny);
        ui.text(57, y + 1, 30, row.source, ui.ink, tiny);
        ui.rowText(87, y + 1, 29, withoutPercentUnit(data.monitor ? row.mixed : row.weight),
                   ui.accent, !data.monitor && row.active, tiny);
        ui.text(117, y + 1, 22, withoutPercentUnit(data.monitor ? row.output : row.offset), ui.ink, tiny);
        if (!data.monitor) ui.text(139, y + 1, 17, row.curve, ui.ink, tiny);
        if (row.picked) ui.dot(11, y + 7, 2, ui.warning);
      }
      if (row.placement)
        ui.fill({11, y + (row.placement > 0 ? 14 : 0), 145, 2}, ui.accent);
    }
  }
  graph(ui, data);
  ui.fill({10, 198, 299, 17}, ui.surface);
  const std::string output = data.hasCurve ? "OUT " + data.outputMicroseconds : "";
  const std::string values[] = {data.groupSamples ? "MIX " + signedPercent(data.output) :
                                                    "IN " + mixInputText(data),
                                output,
                                "WT " + data.weight, "OFS " + data.offset};
  for (int i = 0; i < 4; ++i) {
    if (i) ui.line(10 + i * 75, 201, 10 + i * 75, 212, ui.rule);
    ui.text(13 + i * 75, 200, 68, values[i], i < 2 ? ui.ink : ui.accent, tiny, center);
  }
  bottom(ui, data.help, data.action);
}

}  // namespace

const DesignPages stackPages{header, system, library, mixer, 9, 3, 4};
}  // namespace v12
