/*
 * Read-only analog video channel telemetry for the V12 Flight dashboard.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "flight_vtx.h"

#include "edgetx.h"

#if defined(CROSSFIRE) && defined(LUA)
#include "storage/modelslist.h"
#include "telemetry/crossfire.h"
#endif

namespace v12 {

#if defined(CROSSFIRE) && defined(LUA)
namespace {

constexpr uint8_t flightControllerAddress = 0xc8;
constexpr uint8_t mspReply = 0x7b;
constexpr uint8_t vtxConfig = 88;
constexpr uint8_t mspV1Start = 0x30;

int activeModule()
{
  const bool internal = moduleState[INTERNAL_MODULE].protocol == PROTOCOL_CHANNELS_CROSSFIRE;
  const bool external = moduleState[EXTERNAL_MODULE].protocol == PROTOCOL_CHANNELS_CROSSFIRE;
  return internal == external ? -1 : internal ? INTERNAL_MODULE : EXTERNAL_MODULE;
}

}  // namespace

void FlightVtx::reset()
{
  if (queue) {
    destroyTelemetryQueue(queue);
    queue = nullptr;
  }
  model = nullptr;
  module = -1;
  video.reset();
}
#endif

FlightVtx::~FlightVtx()
{
#if defined(CROSSFIRE) && defined(LUA)
  reset();
#endif
}

void FlightVtx::update(bool enabled)
{
#if defined(CROSSFIRE) && defined(LUA)
  const int selectedModule = enabled && TELEMETRY_STREAMING() ? activeModule() : -1;
  if (selectedModule < 0 || moduleState[selectedModule].mode != MODULE_MODE_NORMAL) {
    if (queue) reset();
    return;
  }

  const auto* selectedModel = modelCellManager.getCurrentModel();
  if (selectedModel != model || selectedModule != module) {
    reset();
    queue = new TelemetryQueue();
    registerTelemetryQueue(queue);
    model = selectedModel;
    module = selectedModule;
  }

  // Observe replies to tools such as BF Settings. A dashboard request would
  // occupy a CRSF transmit slot that otherwise carries the channel frame.
  uint8_t length = 0;
  while (queue->probe(length) && queue->size() >= length) {
    queue->pop(length);
    uint8_t payload[TELEMETRY_RX_PACKET_SIZE];
    for (int i = 1; i < length; ++i) {
      uint8_t byte = 0;
      queue->pop(byte);
      if (i - 1 < int(sizeof(payload))) payload[i - 1] = byte;
    }

    // VTX_CONFIG's fixed-size response fits in one CRSF envelope. The CRSF
    // receiver has already verified the envelope CRC before queuing it.
    if (length < 7 || length > sizeof(payload) ||
        payload[0] != mspReply || payload[1] != RADIO_ADDRESS ||
        payload[2] != flightControllerAddress || (payload[3] & 0x70) != mspV1Start ||
        payload[5] != vtxConfig)
      continue;

    if (payload[3] & 0x80) continue;
    if (payload[4] < 8 || length < 7 + payload[4]) continue;

    video.reset();
    const uint8_t device = payload[6];
    const bool analog = device == 1 || device == 3 || device == 4;
    if (analog && payload[13]) {
      const auto frequency = uint16_t(payload[11] | (uint16_t(payload[12]) << 8));
      const uint8_t band = payload[7], channel = payload[8];
      if ((band && channel) || frequency) video = VideoChannel{band, channel, frequency};
    }
  }
#else
  (void)enabled;
#endif
}

}  // namespace v12
