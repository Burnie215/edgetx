/*
 * Copyright (C) EdgeTX
 *
 * Based on code named
 *   opentx - https://github.com/opentx/opentx
 *   th9x - http://code.google.com/p/th9x
 *   er9x - http://code.google.com/p/er9x
 *   gruvin9x - http://code.google.com/p/gruvin9x
 *
 * License GPLv2: http://www.gnu.org/licenses/gpl-2.0.html
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <algorithm>

#include "gtest/gtest.h"
#include "gtests.h"
#include "telemetry/telemetry.h"
#include "telemetry/crossfire.h"
#include "crc.h"

#if defined(V12_NATIVE_UI) && defined(CROSSFIRE) && defined(LUA)
#include "gui/colorlcd/v12/flight_vtx.h"
#include "hal/module_port.h"
#include "os/async.h"
#include "os/timer_native_impl.h"
#include "pulses/crossfire.h"

#include <future>
#endif

#if defined(CROSSFIRE)

uint8_t createCrossfireChannelsFrame(uint8_t moduleIdx, uint8_t * frame, int16_t * pulses);

// Spec-defined part of the frame (0x16 RC Channels Packed): sync byte, type,
// 16 x 11-bit channel packing. Expected bytes computed independently, not
// derived from createCrossfireChannelsFrame() itself.
TEST(Crossfire, createCrossfireChannelsFrame)
{
  MODEL_RESET();

  int16_t pulsesStart[MAX_TRAINER_CHANNELS];
  uint8_t crossfire[CROSSFIRE_FRAME_MAXLEN];

  memset(crossfire, 0, sizeof(crossfire));
  for (int i=0; i<MAX_TRAINER_CHANNELS; i++) {
    pulsesStart[i] = -1024 + (2048 / MAX_TRAINER_CHANNELS) * i;
  }

  createCrossfireChannelsFrame(EXTERNAL_MODULE, crossfire, pulsesStart);

  ASSERT_EQ(crossfire[0], MODULE_ADDRESS);
  ASSERT_EQ(crossfire[2], CHANNELS_ID);

  const uint8_t expectedChannelData[22] = {
    0xAD, 0xA0, 0x88, 0x5E, 0xC0, 0x73, 0xA4, 0x56, 0x51, 0x4C, 0x6F,
    0xE0, 0x33, 0x22, 0x2B, 0x27, 0x9A, 0x57, 0xF0, 0x1A, 0x99, 0xD5
  };
  ASSERT_EQ(memcmp(&crossfire[3], expectedChannelData, sizeof(expectedChannelData)), 0);
}

TEST(Crossfire, PackNominalRadioPulseWidths)
{
  MODEL_RESET();
  int16_t pulses[MAX_TRAINER_CHANNELS] = {-1000, -778, 0, 1000};
  uint8_t frame[CROSSFIRE_FRAME_MAXLEN]{};
  createCrossfireChannelsFrame(INTERNAL_MODULE, frame, pulses);
  const std::array<int, 4> expected{192, 370, 992, 1792};
  uint64_t packed = 0;
  for (int i = 0; i < 6; ++i) packed |= uint64_t(frame[3 + i]) << (8 * i);
  for (size_t i = 0; i < expected.size(); ++i)
    EXPECT_EQ((packed >> (11 * i)) & 0x7ff, expected[i]);
}

#if defined(V12_NATIVE_UI) && defined(LUA)
TEST(Crossfire, StaleRxCallbackReleasesTelemetryPollingFlag)
{
  extern volatile uint8_t _telemetryIsPolling;
  auto* driver = pulsesGetModuleDriver(INTERNAL_MODULE);
  const auto savedDriver = *driver;
  const auto savedPolling = _telemetryIsPolling;
  *driver = {};
  _telemetryIsPolling = false;
  std::promise<bool> done;
  auto future = done.get_future();

  timer_queue::instance().start();
  telemetryFrameTrigger_ISR(INTERNAL_MODULE, &CrossfireDriver);
  async_call([](void* context, uint32_t) {
    static_cast<std::promise<bool>*>(context)->set_value(_telemetryIsPolling);
  }, nullptr, &done, 0);
  const bool completed = future.wait_for(std::chrono::seconds(3)) == std::future_status::ready;
  timer_queue::destroy();
  *driver = savedDriver;
  _telemetryIsPolling = savedPolling;

  ASSERT_TRUE(completed);
  EXPECT_FALSE(future.get());
}

TEST(Crossfire, V12PrioritisesControlOverQueuedToolTraffic)
{
  MODEL_RESET();
  constexpr auto module = INTERNAL_MODULE;
  auto* portState = modulePortGetState(module);
  const auto savedPortState = *portState;
  const auto savedModuleState = moduleState[module];
  const auto savedStatus = crossfireModuleStatus[module];
  const auto savedBuffer = outputTelemetryBuffer;

  struct Wire {
    uint32_t baudrate = 921600;
    std::array<uint8_t, MODULE_BUFFER_SIZE> bytes{};
    uint32_t length = 0;
  } wire;
  etx_serial_driver_t driver{};
  driver.getBaudrate = [](void* ctx) { return static_cast<Wire*>(ctx)->baudrate; };
  driver.sendBuffer = [](void* ctx, const uint8_t* data, uint32_t length) {
    auto& wire = *static_cast<Wire*>(ctx);
    wire.length = length;
    std::copy_n(data, length, wire.bytes.begin());
  };
  etx_module_port_t port{};
  port.type = ETX_MOD_TYPE_SERIAL;
  port.dir_flags = ETX_MOD_DIR_TX_RX | ETX_MOD_FULL_DUPLEX;
  port.drv.serial = &driver;
  portState->tx = {&port, &wire};
  moduleState[module].mode = MODULE_MODE_NORMAL;
  moduleState[module].counter = CRSF_FRAME_MODELID_SENT;
  crossfireModuleStatus[module].queryCompleted = true;
  crossfireModuleStatus[module].isELRS = true;
  crossfireModuleStatus[module].major = 3;
  crossfireModuleStatus[module].minor = 3;
  g_model.moduleData[module].crsf.crsfArmingMode = ARMING_MODE_CH5;

  int16_t channels[MAX_OUTPUT_CHANNELS]{};
  uint8_t buffer[MODULE_BUFFER_SIZE]{};
  const auto send = [&] {
    CrossfireDriver.sendPulses(portState, buffer, channels, CROSSFIRE_CHANNELS_COUNT);
  };
  const auto queue = [] {
    outputTelemetryBuffer.reset();
    const uint8_t frame[] = {MODULE_ADDRESS, 8, 0x7a, 0xc8, RADIO_ADDRESS,
                             0x30, 0, 88, 88};
    for (auto byte : frame) outputTelemetryBuffer.pushByte(byte);
    outputTelemetryBuffer.pushByte(crc8(frame + 2, sizeof(frame) - 2));
    outputTelemetryBuffer.setDestination(0);
  };

  outputTelemetryBuffer.reset();
  send();  // Settle the one-shot model ID handshake.
  queue();
  send();
  EXPECT_EQ(wire.length, 37u);
  EXPECT_EQ(wire.bytes[2], CHANNELS_ID);
  EXPECT_EQ(wire.bytes[26], crc8(wire.bytes.data() + 2, 24));
  EXPECT_EQ(wire.bytes[29], 0x7a);
  EXPECT_EQ(wire.bytes[36], crc8(wire.bytes.data() + 29, 7));
  EXPECT_TRUE(outputTelemetryBuffer.isAvailable());

  wire.baudrate = 57600;
  queue();
  send();
  EXPECT_EQ(wire.length, 27u);
  EXPECT_EQ(wire.bytes[2], CHANNELS_ID);
  EXPECT_FALSE(outputTelemetryBuffer.isAvailable());
  wire.baudrate = 921600;
  send();
  EXPECT_EQ(wire.length, 37u);
  EXPECT_TRUE(outputTelemetryBuffer.isAvailable());

  port.dir_flags = ETX_MOD_DIR_TX_RX;
  channels[4] = 900;  // Armed in ELRS CH5 mode.
  queue();
  send();
  EXPECT_EQ(wire.length, 27u);
  EXPECT_EQ(wire.bytes[2], CHANNELS_ID);
  EXPECT_FALSE(outputTelemetryBuffer.isAvailable());
  g_model.moduleData[module].crsf.crsfArmingMode = ARMING_MODE_SWITCH;
  g_model.moduleData[module].crsf.crsfArmingTrigger = SWSRC_ON;
  channels[4] = -900;
  send();
  EXPECT_EQ(wire.length, 27u);
  EXPECT_EQ(wire.bytes[2], CHANNELS_ID);
  EXPECT_FALSE(outputTelemetryBuffer.isAvailable());
  g_model.moduleData[module].crsf.crsfArmingTrigger = SWSRC_NONE;
  send();
  EXPECT_EQ(wire.length, 10u);
  EXPECT_EQ(wire.bytes[2], 0x7a);
  EXPECT_TRUE(outputTelemetryBuffer.isAvailable());

  *portState = savedPortState;
  moduleState[module] = savedModuleState;
  crossfireModuleStatus[module] = savedStatus;
  outputTelemetryBuffer = savedBuffer;
}

TEST(Crossfire, FlightDashboardObservesAnalogVideoWithoutSendingPackets)
{
  MODEL_RESET();
  telemetryQueuesInit();
  const auto internalProtocol = moduleState[INTERNAL_MODULE].protocol;
  const auto externalProtocol = moduleState[EXTERNAL_MODULE].protocol;
  const auto internalMode = moduleState[INTERNAL_MODULE].mode;
  const auto streaming = telemetryStreaming;
  moduleState[INTERNAL_MODULE].protocol = PROTOCOL_CHANNELS_CROSSFIRE;
  moduleState[INTERNAL_MODULE].mode = MODULE_MODE_NORMAL;
  moduleState[EXTERNAL_MODULE].protocol = 0;
  telemetryStreaming = 1;
  outputTelemetryBuffer.reset();

  v12::FlightVtx vtx;
  vtx.update(false);
  for (int refresh = 0; refresh < 100; ++refresh) vtx.update(true);
  EXPECT_TRUE(outputTelemetryBuffer.isAvailable());
  EXPECT_FALSE(vtx.channel().has_value());

  // Length, CRSF extended header, MSPv1 header, then eight config bytes.
  uint8_t response[] = {15, 0x7b, 0xea, 0xc8, 0x30, 8, 88, 3, 5, 5, 1, 0, 0xae, 0x16, 1};
  pushTelemetryDataToQueues(response, sizeof(response));
  vtx.update(true);
  const auto analog = vtx.channel();
  EXPECT_TRUE(analog.has_value());
  if (analog) {
    EXPECT_EQ(analog->band, 5);
    EXPECT_EQ(analog->channel, 5);
    EXPECT_EQ(analog->frequency, 5806);
  }
  response[7] = 5;  // MSP video device (digital)
  pushTelemetryDataToQueues(response, sizeof(response));
  vtx.update(true);
  EXPECT_FALSE(vtx.channel().has_value());

  response[7] = 4;
  pushTelemetryDataToQueues(response, sizeof(response));
  vtx.update(true);
  EXPECT_TRUE(vtx.channel().has_value());
  telemetryStreaming = 0;
  vtx.update(true);
  EXPECT_FALSE(vtx.channel().has_value());

  vtx.update(false);
  EXPECT_TRUE(outputTelemetryBuffer.isAvailable());
  moduleState[INTERNAL_MODULE].protocol = internalProtocol;
  moduleState[EXTERNAL_MODULE].protocol = externalProtocol;
  moduleState[INTERNAL_MODULE].mode = internalMode;
  telemetryStreaming = streaming;
}
#endif

// Status byte after the 0x16 payload is an ExpressLRS extension, not TBS CRSF
// spec (semantics per ExpressLRS's TXModuleEndpoint.cpp / crsf_protocol.h).
// Frame is always 25 bytes (1 ID + 22 channel data + 1 status + 1 CRC);
// bit 0 = commanded armed status (Switch mode only), bit 1 = arming mode is CH5.
TEST(Crossfire, ExpressLRSArmingExtension_CH5Mode)
{
  MODEL_RESET();

  int16_t pulsesStart[MAX_TRAINER_CHANNELS];
  uint8_t crossfire[CROSSFIRE_FRAME_MAXLEN];

  memset(crossfire, 0, sizeof(crossfire));
  for (int i=0; i<MAX_TRAINER_CHANNELS; i++) {
    pulsesStart[i] = -1024 + (2048 / MAX_TRAINER_CHANNELS) * i;
  }

  g_model.moduleData[EXTERNAL_MODULE].crsf.crsfArmingMode = ARMING_MODE_CH5;

  uint8_t len = createCrossfireChannelsFrame(EXTERNAL_MODULE, crossfire, pulsesStart);

  ASSERT_EQ(len, 27);
  ASSERT_EQ(crossfire[0], MODULE_ADDRESS);
  ASSERT_EQ(crossfire[1], 25);
  ASSERT_EQ(crossfire[2], CHANNELS_ID);
  ASSERT_EQ(crossfire[25], 0x02); // bit 1: arming mode CH5

  uint8_t crc = crc8(&crossfire[2], 24);
  ASSERT_EQ(crossfire[26], crc);
}

TEST(Crossfire, ExpressLRSArmingExtension_SwitchMode)
{
  MODEL_RESET();

  int16_t pulsesStart[MAX_TRAINER_CHANNELS];
  uint8_t crossfire[CROSSFIRE_FRAME_MAXLEN];

  memset(crossfire, 0, sizeof(crossfire));
  for (int i=0; i<MAX_TRAINER_CHANNELS; i++) {
    pulsesStart[i] = -1024 + (2048 / MAX_TRAINER_CHANNELS) * i;
  }

  g_model.moduleData[EXTERNAL_MODULE].crsf.crsfArmingMode = ARMING_MODE_SWITCH;
  g_model.moduleData[EXTERNAL_MODULE].crsf.crsfArmingTrigger = SWSRC_NONE;

  uint8_t len = createCrossfireChannelsFrame(EXTERNAL_MODULE, crossfire, pulsesStart);

  ASSERT_EQ(len, 27);
  ASSERT_EQ(crossfire[0], MODULE_ADDRESS);
  ASSERT_EQ(crossfire[1], 25);
  ASSERT_EQ(crossfire[2], CHANNELS_ID);
  ASSERT_EQ(crossfire[25], 0); // SWSRC_NONE -> not armed, bit 1 clear (Switch mode)

  uint8_t crc = crc8(&crossfire[2], 24);
  ASSERT_EQ(crossfire[26], crc);
}

TEST(Crossfire, crc8)
{
  uint8_t frame[] = { 0x00, 0x0C, 0x14, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x01, 0x03, 0x00, 0x00, 0x00, 0xF4 };
  uint8_t crc = crc8(&frame[2], frame[1]-1);
  ASSERT_EQ(frame[frame[1]+1], crc);
}

#if defined(HARDWARE_EXTERNAL_MODULE)
#include "pulses/crossfire.h"

struct crsf_frame_test {
  void* ctx = nullptr;

  uint8_t buffer[TELEMETRY_RX_PACKET_SIZE];
  uint8_t len = 0;

  crsf_frame_test()
  {
    ctx = CrossfireDriver.init(EXTERNAL_MODULE);
    if (!luaInputTelemetryFifo) {
      luaInputTelemetryFifo = new TelemetryQueue();
      assert(luaInputTelemetryFifo != nullptr);
    } else {
      luaInputTelemetryFifo->clear();
    }
  }

  template<unsigned Len>
  void process(uint8_t (&frame)[Len]) {
    CrossfireDriver.processFrame(ctx, frame, Len, buffer, &len);    
  }

  ~crsf_frame_test()
  {
    if (ctx != nullptr) {
      CrossfireDriver.deinit(ctx);
    }
  }
};

static uint8_t incomplete_frame[] = {
    // first frame
    0xEA, 0x14, 0xFF, 0x11, 0xFD, 0x05, 0x00, 0x00, 0x13, 0x01, 0x01,
    0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x5D, 0x98, 0xB4,
    // second frame
    0xEA, 0x21, 0xFF, 0x1E, 0xFD, 0x12, 0x00, 0x00, 0x14, 0x01, 0x01,
    0x4A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x8F, 0xC2, 0x35, 0x3F, 0xFD, 0xC7, 0xD1, 0x3C, 0x4C, 0x01, 0x92,
    0x3F, 0x31,
    // incomplete third frame
    0xEA, 0x1F, 0xFF, 0x1C, 0xFD, 0x10, 0x00,
};

static uint8_t cont_frame[] = {
    0x00, 0x15, 0x01, 0x01, 0x24, 0x00, 0x00, 0x35, 0x7D, 0xF2, 0x40,
    0xE8, 0x03, 0xE8, 0x03, 0xDC, 0x05, 0xDC, 0x05, 0xE1, 0x05, 0xE1,
    0x05, 0x2A, 0xFE, 0x5F,
    //next trailing packet start
    0xEA, 0x0A, 0x0B
};

TEST(Crossfire, frameParser_incompleteFrames)
{
  crsf_frame_test ft;
  if (!ft.ctx) return;
  
  ft.process(incomplete_frame);
  EXPECT_EQ(ft.len, 7);
  EXPECT_EQ(ft.buffer[0], 0xEA);
  EXPECT_EQ(ft.buffer[1], 0x1F);

  ft.process(cont_frame);
  EXPECT_EQ(ft.len, 3);
  EXPECT_EQ(ft.buffer[0], 0xEA);
  EXPECT_EQ(ft.buffer[1], 0x0A);

  uint8_t* lua_buffer = luaInputTelemetryFifo->buffer();
  EXPECT_EQ(luaInputTelemetryFifo->size(), (size_t)(0x14 + 0x21 + 0x1F));

  unsigned offset = 0;
  EXPECT_EQ(lua_buffer[offset], 0x14);
  offset += 0x14;
  
  EXPECT_EQ(lua_buffer[offset], 0x21);
  offset += 0x21;

  EXPECT_EQ(lua_buffer[offset], 0x1F);
  EXPECT_EQ(lua_buffer[offset + 0x1F - 1], 0xFE);
}

static uint8_t length_error[] = {
    0x2A, 0xFE, 0x5F, 0x00,
};

static uint8_t length_error2[] = {
    // first frame
    0xEA, 0x09, 0xFF, 0x11, 0xFD, 0x05, 0x00, 0x00, 0x13, 0x01, 0x8C,
    // 2nd incomplete frame
    0xEA, 0xFE, 0x5F, 0x00,
};

static uint8_t length_error3[] = {
    // first frame
    0xEA, 0x09, 0xFF, 0x11, 0xFD, 0x05, 0x00, 0x00, 0x13, 0x01, 0x8C,
    // invalid: invalid frame start
    0x2A, 0x09, 0x5F, 0x00,
    // 2nd valid frame
    0xEA, 0x09, 0xFF, 0x11, 0xFD, 0x05, 0x00, 0x00, 0x13, 0x01, 0x8C,
};

static uint8_t length_error4[] = {
  0xEA, 0x3F, 0xFF, 0x11, 0xFD, 0x05, 0x00, 0x00, 0x13, 0x01, 0x8C,
};

TEST(Crossfire, frameParser_length)
{
  crsf_frame_test ft;
  if (!ft.ctx) return;

  uint8_t* lua_buffer = luaInputTelemetryFifo->buffer();

  // Check that the first frame is rejected for not starting with a valid header
  ft.process(length_error);
  EXPECT_EQ(ft.len, 0);

  // Check that a frame that is too big is rejected if positioned
  // after a complete frame, there will be 2 bytes remaining due
  // to the parser requring at least 3 bytes to check frame validity
  ft.process(length_error2);
  EXPECT_EQ(ft.len, 2);

  // the first complete frame should have been processed
  EXPECT_EQ(luaInputTelemetryFifo->size(), (size_t)0x09);

  ft.process(length_error3);
  EXPECT_EQ(ft.len, 0);

  // only the first frame has been processed, as the rest
  // of the input buffer is thrown away due to length error
  EXPECT_EQ(luaInputTelemetryFifo->size(), (size_t)(0x09 + 0x09 + 0x09));

  // check all 3 frames
  unsigned offset = 0;
  for (int i = 0; i < 3; i++) {
    EXPECT_EQ(lua_buffer[offset], 0x09);
    EXPECT_EQ(lua_buffer[offset + 0x09 - 1], 0x01);
    offset += 0x09;
  }

  // Frame declared length is just past the maximum value allowed
  ft.process(length_error4);
  EXPECT_EQ(ft.len, 2);
}

static uint8_t invalid_frames[] = {
    // first frame
    0xEA, 0x14, 0xFF, 0x11, 0xFD, 0x05, 0x00, 0x00, 0x13, 0x01, 0x01,
    0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x5D, 0x98, 0xB4,
    // random bytes
    0x00, 0x35, 0xA4,
    // second frame
    0xEA, 0x21, 0xFF, 0x1E, 0xFD, 0x12, 0x00, 0x00, 0x14, 0x01, 0x01,
    0x4A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x8F, 0xC2, 0x35, 0x3F, 0xFD, 0xC7, 0xD1, 0x3C, 0x4C, 0x01, 0x92,
    0x3F, 0x31,
    // invalid CRC frame
    0xEA, 0x02, 0x00, 0x01,
    // third frame
    0xEA, 0x1F, 0xFF, 0x1C, 0xFD, 0x10, 0x00,0x00, 0x15, 0x01, 0x01, 0x24, 0x00, 0x00, 0x35, 0x7D, 0xF2, 0x40,
    0xE8, 0x03, 0xE8, 0x03, 0xDC, 0x05, 0xDC, 0x05, 0xE1, 0x05, 0xE1,
    0x05, 0x2A, 0xFE, 0x5F,
};

TEST(Crossfire, frameParser_badFrames)
{
  //check if frameParser correctly skips bad frames (too long, bad CRC) and does't lose following packets 
  crsf_frame_test ft;
  if (!ft.ctx) return;

  ft.process(invalid_frames);
  EXPECT_EQ(ft.len,0);

  uint8_t* lua_buffer = luaInputTelemetryFifo->buffer();
  EXPECT_EQ(luaInputTelemetryFifo->size(), (size_t)(0x14 + 0x21 + 0x1F));

  unsigned offset = 0;
  EXPECT_EQ(lua_buffer[offset], 0x14);
  offset += 0x14;
  
  EXPECT_EQ(lua_buffer[offset], 0x21);
  offset += 0x21;

  EXPECT_EQ(lua_buffer[offset], 0x1F);
  EXPECT_EQ(lua_buffer[offset + 0x1F - 1], 0xFE);
}

static uint8_t jumboFrame1[]={
  0xEA, 0x3E, 0xFE, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFB
};
static uint8_t jumboFrame2[]={ //jumbo frame 2 
  0x8D, 0xEA, 0x3D, 0xFE, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x57
};

TEST(Crossfire, frameParser_multipleJumboFrames)
{
  crsf_frame_test ft;
  if (!ft.ctx) return;

  ft.process(jumboFrame1);
  EXPECT_EQ(ft.len, 63);
  EXPECT_EQ(ft.buffer[0], 0xEA);
  EXPECT_EQ(ft.buffer[1], 0x3E);

  ft.process(jumboFrame2);
  EXPECT_EQ(ft.len,0);

  uint8_t* lua_buffer = luaInputTelemetryFifo->buffer();
  EXPECT_EQ(luaInputTelemetryFifo->size(), (size_t)(62 + 61));

  unsigned offset = 0;
  EXPECT_EQ(lua_buffer[offset], 0x3E);
  EXPECT_EQ(lua_buffer[offset + 0x3E - 1], 0xFB);

  EXPECT_EQ(lua_buffer[offset], 0x3E);
  offset += 0x3E;
  
  EXPECT_EQ(lua_buffer[offset], 0x3D);
  EXPECT_EQ(lua_buffer[offset + 0x3D - 1], 0xF0);
}

static uint8_t droppedBytes[]={
  0xC8, 0x0C, 0x14, 0xD0, 0x00, 0x64, 0x09, 0x00, 0x1D, 0xC9, 0x64, 0x08, 0x79, // payload missing
  0xC8, 0x0D, 0xFF, 0xEA, 0xEE, 0x10, 0x00, 0x00, 0x4E, 0x20, 0x00, 0x00, 0x00, 0x4A, 0xF3,
};

static uint8_t droppedBytes2[]={
  0xC8, 0x3A, 0xEA, 0xEE, 0x10, 0x00, 0x00, 0x9C, 0x40, 0x00, 0x00, 0x00, 0x1C, 0xD7, // no LEN
  0xC8, 0x0D, 0xF0, 0xEA, 0xEE, 0x10, 0x00, 0x00, 0x9C, 0x40, 0x00, 0x00, 0x00, 0x38, 0x5C,
  0xC8, 0x0C, 0xF1, 0xD7, 0x00, 0x64, 0x0C, 0x00, 0x1B, 0x01, 0xD2, 0x64, 0x0B, 0xFE,
  0xC8, 0x0D, 0xF2, 0xEA, 0xEE, 0x10, 0x00, 0x00, 0x9C, 0x40, 0x00, 0x00, 0x00, 0x41, 0xDB,
  0xC8, 0x0C, 0xF3, 0xD6, 0x00, 0x64, 0x0C, 0x00, 0x1B, 0x01, 0xD1, 0x64, 0x0B, 0x64,
};

static uint8_t droppedBytes3[]={
  0xC8, 0x0D, 0x3A, 0xEA, 0xEE, 0x10, 0x00, 0x00, 0x9C, 0x40, 0x00, 0x00, 0x00, 0x1C,  // no CRC
  0xC8, 0x0D, 0xF0, 0xEA, 0xEE, 0x10, 0x00, 0x00, 0x9C, 0x40, 0x00, 0x00, 0x00, 0x38, 0x5C,
};

TEST(Crossfire, frameParser_droppedBytes)
{
  crsf_frame_test ft;
  if (!ft.ctx) return;

  // The first frame is missing 1 byte of payload, validate the second frame is processed
  ft.process(droppedBytes);
  EXPECT_EQ(ft.len, 0);

  uint8_t* lua_buffer = luaInputTelemetryFifo->buffer();
  EXPECT_EQ(luaInputTelemetryFifo->size(), (size_t)13);

  // The first frame is missing its length byte so 0x3A will be interpretted as length
  // verify the other 4 packets are processed despite appearing to be inside the first frame
  luaInputTelemetryFifo->clear();
  ft.process(droppedBytes2);
  EXPECT_EQ(ft.len, 0);

  EXPECT_EQ(luaInputTelemetryFifo->size(), (size_t)(13+12+13+12));

  // Check the correct frame types are in the buffer
  unsigned offset = 1;
  EXPECT_EQ(lua_buffer[offset], 0xF0);
  offset += 13;
  EXPECT_EQ(lua_buffer[offset], 0xF1);
  offset += 12;
  EXPECT_EQ(lua_buffer[offset], 0xF2);
  offset += 13;
  EXPECT_EQ(lua_buffer[offset], 0xF3);

  // The first frame is missing the CRC byte, verify the second frame is processed
  luaInputTelemetryFifo->clear();
  ft.process(droppedBytes3);
  EXPECT_EQ(ft.len, 0);

  EXPECT_EQ(luaInputTelemetryFifo->size(), (size_t)13);
}

#endif // HARDWARE_EXTERNAL_MODULE
#endif


/* Modified by the V12 Fusion project for release r73 (2026-12-21). */
