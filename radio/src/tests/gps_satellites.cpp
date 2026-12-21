/* Sender GNSS observation tests. GPLv2 or later. */
#if defined(V12_NATIVE_UI) && defined(INTERNAL_GPS)

#include "gps_satellites.h"

#include <gtest/gtest.h>
#include <string>

namespace {

bool nmea(const std::string& sentence, uint32_t now)
{
  auto comma = sentence.find(',');
  if (!gpssat::nmeaStart(sentence.substr(0, comma).c_str())) return false;
  unsigned field = 1;
  while (comma != std::string::npos) {
    const auto start = comma + 1;
    comma = sentence.find(',', start);
    gpssat::nmeaField(field++, sentence.substr(start, comma - start).c_str());
  }
  return gpssat::nmeaFrame(field, now);
}

TEST(GpsSatellites, NmeaCombinesConstellationsAndSignalGroups)
{
  gpssat::reset();
  ASSERT_TRUE(nmea("GPGSV,2,1,05,02,46,084,36,03,31,095,30,04,27,105,24,05,20,110,,1", 10));
  ASSERT_TRUE(nmea("GPGSV,2,2,05,07,14,230,18,1", 12));
  ASSERT_TRUE(nmea("GPGSV,1,1,01,02,46,084,24,6", 13));
  ASSERT_TRUE(nmea("GAGSV,1,1,01,02,39,174,28,2", 14));
  ASSERT_TRUE(nmea("GNGSA,A,3,02,04,,,,,,,,,,,1.0,0.8,0.6,1", 16));
  ASSERT_TRUE(nmea("GNGSA,A,1,,,,,,,,,,,,,2.0,1.0,1.0,3", 17));

  gpssat::Satellite sat;
  ASSERT_TRUE(gpssat::satellite(0, 20, sat));
  EXPECT_EQ(sat.system, 0);
  EXPECT_EQ(sat.id, 2);
  EXPECT_EQ(sat.signal, 36);
  EXPECT_EQ(sat.used, 1);
  ASSERT_TRUE(gpssat::satellite(1, 20, sat));
  EXPECT_EQ(sat.used, 0);
  ASSERT_TRUE(gpssat::satellite(5, 20, sat));
  EXPECT_EQ(sat.system, 2);
  EXPECT_EQ(sat.id, 2);
  EXPECT_EQ(sat.used, 0);
  EXPECT_FALSE(gpssat::satellite(6, 20, sat));
  EXPECT_FALSE(gpssat::satellite(0, 370, sat));
  EXPECT_EQ(gpssat::source(370), gpssat::Source::None);
}

TEST(GpsSatellites, UbxUsesIndependentQualityAndMembershipAndExpires)
{
  gpssat::reset();
  uint8_t report[] = {
      0, 0, 0, 0, 1, 2, 0, 0,
      0, 2, 36, 0, 0, 0, 0, 0, 0x0d, 0, 0, 0,
      2, 7, 0, 0, 0, 0, 0, 0, 0x01, 0, 0, 0,
  };
  gpssat::ubxFrame(report, sizeof(report) - 1, 10);
  EXPECT_EQ(gpssat::source(10), gpssat::Source::None);
  gpssat::ubxFrame(report, sizeof(report), 11);
  ASSERT_EQ(gpssat::source(11), gpssat::Source::Ubx);
  gpssat::Satellite sat;
  ASSERT_TRUE(gpssat::satellite(0, 11, sat));
  EXPECT_EQ(sat.quality, 5);
  EXPECT_EQ(sat.used, 1);
  ASSERT_TRUE(gpssat::satellite(1, 11, sat));
  EXPECT_EQ(sat.quality, 1);
  EXPECT_EQ(sat.used, 0);

  ASSERT_TRUE(nmea("GPGSV,1,1,01,08,46,084,36", 20));
  EXPECT_EQ(gpssat::source(20), gpssat::Source::Ubx);
  ASSERT_TRUE(nmea("GPGSV,1,1,01,08,46,084,36", 362));
  EXPECT_EQ(gpssat::source(362), gpssat::Source::Nmea);
  ASSERT_TRUE(gpssat::satellite(0, 362, sat));
  EXPECT_EQ(sat.id, 8);
  EXPECT_EQ(sat.used, -1);
}

}  // namespace

#endif
