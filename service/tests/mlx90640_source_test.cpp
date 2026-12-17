// Mlx90640Source on a simulated sensor that serves the datasheet example.
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <memory>
#include <stdexcept>

#include "fake_mlx90640.hpp"
#include "frames/frame_source_factory.hpp"
#include "frames/mlx90640_source.hpp"

namespace {

using gateway::Frame;
using gateway::Mlx90640Config;
using gateway::Mlx90640Source;
using gateway::test::FakeMlx90640;

struct Rig {
  explicit Rig(double rate_hz = 8.0) {
    auto bus = std::make_unique<FakeMlx90640>(gateway::test::load_mlx90640_dump(MLX90640_DUMP));
    sensor = bus.get();
    Mlx90640Config config;
    config.rate_hz = rate_hz;
    config.emissivity = 1.0;
    source = std::make_unique<Mlx90640Source>(std::move(bus), config);
  }
  FakeMlx90640* sensor;
  std::unique_ptr<Mlx90640Source> source;
};

TEST(Mlx90640Source, SetsChessPatternAndTheSubpageRate) {
  Rig rig{4.0};
  Frame frame;
  ASSERT_TRUE(rig.source->read(frame));
  // 0x0901 in the dump; now chess pattern on (bit 12), subpages at 8 Hz for 4
  // frames per second (code 4 in bits 9:7), 18 bit and subpage mode kept.
  EXPECT_EQ(rig.sensor->control(), 0x1A01);
  EXPECT_DOUBLE_EQ(rig.source->rate_hz(), 4.0);
}

TEST(Mlx90640Source, FrameCombinesBothSubpages) {
  Rig rig;
  Frame frame;
  frame.celsius.fill(NAN);
  const auto start = std::chrono::steady_clock::now();
  ASSERT_TRUE(rig.source->read(frame));
  ASSERT_TRUE(rig.source->read(frame));
  const auto elapsed = std::chrono::steady_clock::now() - start;
  for (float value : frame.celsius) {
    ASSERT_TRUE(std::isfinite(value));
  }
  EXPECT_NEAR(frame.celsius[367], 80.216F, 0.02F);
  EXPECT_EQ(frame.sequence, 1U);
  EXPECT_GT(frame.timestamp.count(), 0);
  // 4 subpages at 16 Hz, polled from 80 % of the period on.
  EXPECT_GE(elapsed, std::chrono::milliseconds{190});
  EXPECT_EQ(rig.sensor->eeprom_reads, 1);
}

TEST(Mlx90640Source, RecoversAfterABusError) {
  Rig rig;
  Frame frame;
  ASSERT_TRUE(rig.source->read(frame));
  rig.sensor->failing = true;
  EXPECT_FALSE(rig.source->read(frame));
  EXPECT_FALSE(rig.source->read(frame));
  rig.sensor->failing = false;
  ASSERT_TRUE(rig.source->read(frame));
  EXPECT_EQ(rig.sensor->eeprom_reads, 2) << "set up again after the error";
  EXPECT_EQ(frame.sequence, 1U);
}

TEST(Mlx90640Source, GivesUpWhenTheSensorStalls) {
  Rig rig;
  Frame frame;
  ASSERT_TRUE(rig.source->read(frame));
  rig.sensor->stalled = true;
  const auto start = std::chrono::steady_clock::now();
  EXPECT_FALSE(rig.source->read(frame));
  EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds{1});
}

TEST(Mlx90640Source, FailsIfTheControlRegisterDoesNotChange) {
  Rig rig;
  rig.sensor->refuse_control = true;
  Frame frame;
  EXPECT_FALSE(rig.source->read(frame));
  EXPECT_EQ(rig.sensor->reads, 3) << "EEPROM, control, and the control again to check";
}

TEST(Mlx90640Source, RejectsSettingsOutOfRange) {
  auto make = [](double rate_hz, double emissivity) {
    Mlx90640Config config;
    config.rate_hz = rate_hz;
    config.emissivity = emissivity;
    auto bus = std::make_unique<FakeMlx90640>(gateway::test::load_mlx90640_dump(MLX90640_DUMP));
    return Mlx90640Source{std::move(bus), config};
  };
  EXPECT_THROW(make(3.0, 0.95), std::invalid_argument);
  EXPECT_THROW(make(16.0, 0.95), std::invalid_argument);
  EXPECT_THROW(make(4.0, 0.0), std::invalid_argument);
  EXPECT_THROW(make(4.0, 1.5), std::invalid_argument);
  EXPECT_NO_THROW(make(1.0, 1.0));
  EXPECT_NO_THROW(make(8.0, 0.1));
}

TEST(Mlx90640Source, FactoryBuildsItFromTheConfig) {
  gateway::FrameSourceConfig config;
  config.type = "mlx90640";
  config.i2c_device = "/dev/null-no-such-i2c";
  const auto source = gateway::make_frame_source(config);
  ASSERT_NE(source, nullptr);
  EXPECT_DOUBLE_EQ(source->rate_hz(), 4.0);
  Frame frame;
  EXPECT_FALSE(source->read(frame)) << "no such device";
  config.rate_hz = 3;
  EXPECT_THROW(gateway::make_frame_source(config), std::invalid_argument);
}

}  // namespace
