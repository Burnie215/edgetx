/*
 * Read-only analog video channel telemetry for the V12 Flight dashboard.
 * License GPLv2 or later, matching EdgeTX.
 */
#pragma once

#include <cstdint>
#include <optional>

#include "telemetry/telemetry.h"

class ModelCell;

namespace v12 {

struct VideoChannel {
  uint8_t band;
  uint8_t channel;
  uint16_t frequency;
};

class FlightVtx {
 public:
  FlightVtx() = default;
  ~FlightVtx();
  FlightVtx(const FlightVtx&) = delete;
  FlightVtx& operator=(const FlightVtx&) = delete;

  void update(bool visible, uint32_t now);
  std::optional<VideoChannel> channel() const { return video; }

 private:
#if defined(CROSSFIRE) && defined(LUA)
  void reset();
  TelemetryQueue* queue = nullptr;
  const ModelCell* model = nullptr;
  int module = -1;
  uint32_t lastRequest = 0;
  uint32_t lastReport = 0;
  bool pending = false;
#endif
  std::optional<VideoChannel> video;
};

}  // namespace v12
