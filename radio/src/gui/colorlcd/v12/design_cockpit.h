/*
 * Live data and session history for the V12 interface designs.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "design_canvas.h"
#include "flight_vtx.h"

namespace v12 {

inline constexpr DesignIcon mainViewIcons[] = {DesignIcon::Flight, DesignIcon::Channels, DesignIcon::Gimbals};
inline constexpr const char* mainViewLabels[] = {"FLIGHT", "CHANNELS", "CONTROLS"};

inline DesignTabs mainViewTabs(int count, int active, bool numberedWidgets)
{
  return {mainViewIcons, mainViewLabels, int(std::size(mainViewIcons)), count, active,
          numberedWidgets, DesignIcon::Widget, true};
}

struct DesignPosition { int32_t latitude, longitude; };

struct DesignFlightSample {
  uint32_t time = 0;
  std::optional<DesignPosition> gps;
  std::optional<int> height;
  std::optional<int> signal;
};

class DesignFlightHistory
{
 public:
  static constexpr int capacity = 64;
  void sample();
  int size() const { return count; }
  const DesignFlightSample& at(int index) const;
  const std::optional<DesignPosition>& origin() const { return start; }

 private:
  std::string model;
  std::array<DesignFlightSample, capacity> samples{};
  std::optional<DesignPosition> start;
  int write = 0;
  int count = 0;
};

void drawDesignFlight(DesignCanvas& ui, const std::string& model,
                      const DesignFlightHistory& history, int pages,
                      std::optional<VideoChannel> video);

}  // namespace v12
