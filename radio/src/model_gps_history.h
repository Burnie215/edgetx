/* HelloRadio V12 model GPS recovery history. GPLv2 or later. */
#pragma once

#include <cstdint>

namespace modelgps {

struct Point {
  int32_t latitude;
  int32_t longitude;
  uint32_t utc;
  uint32_t gap;
};

void telemetryUpdated();
void wakeup();
void flush();
void loadCurrent();
unsigned size();
const Point& point(unsigned index);
bool live();
int age();

}  // namespace modelgps
