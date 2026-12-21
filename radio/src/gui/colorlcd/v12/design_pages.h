/*
 * Live page data and drawing entry points for the independent V12 designs.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "design_canvas.h"

class ModelCell;

namespace v12 {
class ImageCache;

struct DesignRow {
  std::string label, value;
  bool focused = false;
  int number = 0;
  bool edited = false;
  std::optional<DesignIcon> destination;
};

struct DesignSystem {
  DesignTabs tabs;
  std::vector<DesignRow> rows;
  std::string category, model, message;
  std::string title = "SYSTEM", action = "ENTER  OPEN";
  int position = 0, count = 0;
  int first = 0;
};

struct DesignModelRow {
  const ModelCell* model = nullptr;
  std::string label, size, date;
  bool focused = false;
  bool loaded = false;
};

struct DesignLibrary {
  lv_draw_ctx_t* ctx;
  ImageCache& images;
  bool grid;
  bool filtered;
  int first, total;
  std::vector<DesignModelRow> rows;
  const ModelCell* selected = nullptr;
  bool selectedIsLoaded = false;
  SectionTabs sections;

  bool picture(int slot, const ModelCell* model, DesignBox box) const;
};

struct DesignMixRow {
  int number = 0, mappings = 0;
  bool focused = false, active = false, picked = false, isAction = false;
  bool groupStart = false, groupEnd = false;
  int placement = 0;
  std::string channel, source, weight, offset, curve, name, sw, modes, output, mixed;
};

inline constexpr int mixPlotPoints = 33;
inline constexpr int mixHistoryIntervalMs = 100;

struct DesignMixer {
  std::vector<DesignMixRow> lines;
  std::vector<DesignRow> fields;
  std::array<int, mixPlotPoints> samples{};
  std::optional<int> input;
  std::string channel, name, source, weight, offset, sw, curve, modes, status;
  std::string outputMicroseconds;
  std::string help, action, fieldLabel;
  std::string listPosition;
  SectionTabs sections;
  int output = 0;
  int groupSamples = 0;
  bool editor = false, editing = false, monitor = false, placing = false, hasCurve = false, live = false;
};

// Geometry only. Each design determines the graph bounds, axes, ticks and live readout.
class ResponseCoordinates
{
 public:
  ResponseCoordinates(DesignBox box, const std::array<int, mixPlotPoints>& samples);
  int x(int input) const;
  int y(int output) const;
  int outputAt(int input) const;
  int extent() const { return scale; }
  void trace(DesignCanvas& ui, int width = 1, int first = 0) const;

 private:
  DesignBox box;
  const std::array<int, mixPlotPoints>& samples;
  int scale;
};

void paintMixGroupPlot(DesignCanvas& ui, const DesignMixer& data, DesignBox plot, int axisLeft);
std::string signedPercent(int value);
std::string withoutPercentUnit(const std::string& value);
std::string mixInputText(const DesignMixer& data);
void paintDash(DesignCanvas& ui, int x1, int y1, int x2, int y2, lv_color_t color);
void paintChamfer(DesignCanvas& ui, DesignBox box, int cut, lv_color_t fill, lv_color_t edge);
void paintCorners(DesignCanvas& ui, DesignBox box, int length, lv_color_t color);
void paintAircraft(DesignCanvas& ui, DesignBox box, lv_color_t color);
void paintDestination(DesignCanvas& ui, const DesignRow& row,
                      int iconX, int iconY, int arrowX, int arrowY);

struct DesignPages {
  void (*header)(DesignCanvas&, const std::string&, const std::string&, const DesignTabs&);
  void (*system)(DesignCanvas&, const DesignSystem&);
  void (*library)(DesignCanvas&, const DesignLibrary&);
  void (*mixer)(DesignCanvas&, const DesignMixer&);
  int tableRows, gridRows, gridColumns;
};

extern const DesignPages orbitPages, vectorPages, pulsePages, atlasPages, stackPages, railPages, fusionPages;
const DesignPages& pagesFor(Design design);

}  // namespace v12
