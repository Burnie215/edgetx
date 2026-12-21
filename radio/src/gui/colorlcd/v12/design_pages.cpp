/*
 * Drawing geometry and data lookup used by the V12 reference layouts.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "design_pages.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <numeric>

#include "edgetx.h"
#include "storage/modelslist.h"
#include "ui_components.h"

namespace v12 {

DesignIcon DesignTabs::icon(int index) const
{
  return index < iconCount ? icons[index] : fallback;
}

int DesignTabs::first(int visible) const
{
  return std::clamp(active - visible / 2, 0, std::max(0, count - visible));
}

bool DesignLibrary::picture(int slot, const ModelCell* model, DesignBox box) const
{
  return model && images.draw(ctx, slot, model->modelBitmap, box.x, box.y, box.w, box.h);
}

ResponseCoordinates::ResponseCoordinates(DesignBox box, const std::array<int, mixPlotPoints>& samples)
    : box(box), samples(samples),
      scale(std::accumulate(samples.begin(), samples.end(), RESX,
          [](int maximum, int value) { return std::max(maximum, std::abs(value)); }))
{
  constexpr int quarter = RESX / 4;
  scale = (scale + quarter - 1) / quarter * quarter;
}

int ResponseCoordinates::x(int input) const
{
  return box.x + (std::clamp(input, -RESX, RESX) + RESX) * (box.w - 1) / (2 * RESX);
}

int ResponseCoordinates::y(int output) const
{
  return box.y + (scale - output) * (box.h - 1) / (2 * scale);
}

int ResponseCoordinates::outputAt(int input) const
{
  constexpr int steps = mixPlotPoints - 1, stride = 2 * RESX / steps;
  const int position = std::clamp(input, -RESX, RESX) + RESX;
  const int index = std::min(position / stride, steps - 1);
  return samples[index] + (samples[index + 1] - samples[index]) *
                          (position - index * stride) / stride;
}

void ResponseCoordinates::trace(DesignCanvas& ui, int width, int first) const
{
  constexpr int steps = mixPlotPoints - 1;
  std::array<PlotPoint, mixPlotPoints> points;
  const bool flat = std::all_of(samples.begin() + first + 1, samples.end(),
                               [&](int value) { return value == samples[first]; });
  for (int i = first; i <= steps; ++i) {
    points[i] = {box.x + (box.w - 1) * float(i) / steps,
                 flat ? float(y(samples[i])) : box.y + (scale - samples[i]) * float(box.h - 1) / (2 * scale)};
  }
  ui.plotTrace(box, points.data() + first, mixPlotPoints - first, width);
}

void paintMixGroupPlot(DesignCanvas& ui, const DesignMixer& data, DesignBox plot, int axisLeft)
{
  constexpr auto small = DesignFont::Small;
  const ResponseCoordinates response(plot, data.samples);
  for (int i = 0; i <= 4; ++i) {
    const int x = plot.x + (plot.w - 1) * i / 4;
    const int y = plot.y + (plot.h - 1) * i / 4;
    ui.line(x, plot.y, x, plot.bottom(), ui.rule);
    ui.line(plot.x, y, plot.right(), y, i == 2 ? ui.muted : ui.rule);
    ui.text(axisLeft, y - 5, plot.x - axisLeft - 2,
            std::to_string(calcRESXto100(response.extent() * (2 - i) / 2)),
            ui.muted, small, LV_TEXT_ALIGN_RIGHT);
  }
  constexpr int window = (mixPlotPoints - 1) * mixHistoryIntervalMs;
  char age[12];
  snprintf(age, sizeof(age), "-%d.%d s", window / 1000, (window / 100) % 10);
  ui.text(plot.x, plot.bottom() + 6, 42, age, ui.muted, small);
  ui.text(plot.right() - 29, plot.bottom() + 6, 30, "NOW", ui.muted, small, LV_TEXT_ALIGN_RIGHT);
  response.trace(ui, 2, mixPlotPoints - data.groupSamples);
  const int y = response.y(data.samples.back());
  ui.dot(plot.right(), y, 3, ui.ink);
  ui.dot(plot.right(), y, 2, ui.accent);
}

std::string signedPercent(int value)
{
  return std::string(value > 0 ? "+" : "") + std::to_string(value) + "%";
}

std::string withoutPercentUnit(const std::string& value)
{
  return !value.empty() && value.back() == '%' ? value.substr(0, value.size() - 1) : value;
}

std::string mixInputText(const DesignMixer& data)
{
  return data.input ? signedPercent(calcRESXto100(*data.input)) : "--";
}

void paintDash(DesignCanvas& ui, int x1, int y1, int x2, int y2, lv_color_t color)
{
  if (x1 == x2) {
    if (y1 > y2) std::swap(y1, y2);
    for (int y = y1; y <= y2; y += 5) ui.line(x1, y, x1, std::min(y + 2, y2), color);
  } else {
    if (x1 > x2) std::swap(x1, x2);
    for (int x = x1; x <= x2; x += 5) ui.line(x, y1, std::min(x + 2, x2), y1, color);
  }
}

void paintChamfer(DesignCanvas& ui, DesignBox box, int cut, lv_color_t fill, lv_color_t edge)
{
  ui.fill({box.x, box.y + cut, box.w, box.h - 2 * cut}, fill);
  for (int inset = 0; inset < cut; ++inset) {
    const int x = box.x + cut - inset;
    const int width = box.w - 2 * (cut - inset);
    ui.fill({x, box.y + inset, width, 1}, fill);
    ui.fill({x, box.bottom() - inset, width, 1}, fill);
  }
  for (int y : {box.y, box.bottom()}) {
    const int shoulder = y == box.y ? y + cut : y - cut;
    ui.line(box.x + cut, y, box.right() - cut, y, edge);
    ui.line(box.x, shoulder, box.x + cut, y, edge);
    ui.line(box.right() - cut, y, box.right(), shoulder, edge);
  }
  ui.line(box.x, box.y + cut, box.x, box.bottom() - cut, edge);
  ui.line(box.right(), box.y + cut, box.right(), box.bottom() - cut, edge);
}

void paintCorners(DesignCanvas& ui, DesignBox box, int length, lv_color_t color)
{
  for (int x : {box.x, box.right()}) {
    for (int y : {box.y, box.bottom()}) {
      ui.line(x, y, x + (x == box.x ? length : -length), y, color);
      ui.line(x, y, x, y + (y == box.y ? length : -length), color);
    }
  }
}

void paintAircraft(DesignCanvas& ui, DesignBox box, lv_color_t color)
{
  ui.icon(DesignIcon::Flight, box.center() - 6, box.y + (box.h - 13) / 2, color);
}

void paintDestination(DesignCanvas& ui, const DesignRow& row,
                      int iconX, int iconY, int arrowX, int arrowY)
{
  if (!row.destination) return;
  const auto color = row.focused ? ui.accent : ui.muted;
  ui.icon(*row.destination, iconX, iconY, color);
  ui.line(arrowX, arrowY - 3, arrowX + 3, arrowY, color);
  ui.line(arrowX + 3, arrowY, arrowX, arrowY + 3, color);
}

const DesignPages& pagesFor(Design design)
{
  switch (design) {
    case Design::Orbit: return orbitPages;
    case Design::Vector: return vectorPages;
    case Design::Pulse: return pulsePages;
    case Design::Atlas: return atlasPages;
    case Design::Stack: return stackPages;
    case Design::Fusion: return fusionPages;
    default: return railPages;
  }
}

}  // namespace v12
