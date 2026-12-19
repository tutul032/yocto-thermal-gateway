// CLAUDE.md: no allocation in the per-frame path after start-up. Replaces the
// global operator new of the test program to count allocations.
#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <new>

#include "detect/detector.hpp"
#include "fake_mlx90640.hpp"
#include "frames/frame_source_factory.hpp"
#include "frames/mlx90640_source.hpp"

namespace {
std::atomic<long> allocations{0};
}  // namespace

// Not inlined: GCC otherwise warns about a mismatch of new and free().
[[gnu::noinline]] void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
  ++allocations;
  return std::malloc(size == 0 ? 1 : size);
}
[[gnu::noinline]] void* operator new(std::size_t size) {
  if (void* memory = operator new(size, std::nothrow)) {
    return memory;
  }
  throw std::bad_alloc{};
}
[[gnu::noinline]] void operator delete(void* memory) noexcept { std::free(memory); }
[[gnu::noinline]] void operator delete(void* memory, std::size_t /*size*/) noexcept { std::free(memory); }

TEST(NoAllocation, ReadingFrames) {
  for (const char* scenario : {"normal", "cabinet_terminal_hotspot", "bearing_overheat", "pump_dry_run",
                               "person_walkthrough"}) {
    gateway::FrameSourceConfig config;
    config.scenario = scenario;
    const long before_start = allocations;
    const auto source = gateway::make_frame_source(config);
    ASSERT_GT(allocations, before_start) << "the counter does not work";

    gateway::Frame frame;
    bool ok = true;
    const long before = allocations;
    for (int i = 0; i < 100; ++i) {
      ok = source->read(frame) && ok;
    }
    const long after = allocations;
    EXPECT_TRUE(ok);
    EXPECT_EQ(after, before) << scenario;
  }
}

TEST(NoAllocation, ReadingFramesFromTheMlx90640) {
  gateway::Mlx90640Config config;
  config.rate_hz = 8;
  gateway::Mlx90640Source source{
      std::make_unique<gateway::test::FakeMlx90640>(gateway::test::load_mlx90640_dump(MLX90640_DUMP)), config};
  gateway::Frame frame;
  ASSERT_TRUE(source.read(frame));  // sets the sensor up

  bool ok = true;
  const long before = allocations;
  for (int i = 0; i < 3; ++i) {
    ok = source.read(frame) && ok;
  }
  const long after = allocations;
  EXPECT_TRUE(ok);
  EXPECT_EQ(after, before);
}

TEST(NoAllocation, DetectingHotspots) {
  gateway::FrameSourceConfig source_config;
  source_config.scenario = "cabinet_terminal_hotspot";
  const auto source = gateway::make_frame_source(source_config);

  gateway::RoiConfig hot;
  hot.name = "a name that is too long for the small string optimisation";
  hot.col = 8;
  hot.row = 3;
  hot.width = 4;
  hot.height = 4;
  hot.reference = "reference";
  hot.delta.warn = 10.0F;
  hot.delta.alarm = 20.0F;
  hot.rate.warn = 10.0F;
  gateway::RoiConfig reference = hot;
  reference.name = "reference";
  reference.col = 2;
  reference.reference.clear();
  reference.delta = {};
  gateway::DetectorConfig config;
  config.rois.push_back(hot);
  config.rois.push_back(reference);
  gateway::Detector detector{config, source->rate_hz()};

  gateway::Frame frame;
  bool ok = true;
  const long before = allocations;
  for (int i = 0; i < 800; ++i) {  // 200 s: full rate window, WARN and ALARM
    ok = source->read(frame) && ok;
    detector.process(frame);
  }
  const long after = allocations;
  EXPECT_TRUE(ok);
  EXPECT_EQ(detector.latest()[0].state, gateway::State::kAlarm);
  EXPECT_EQ(after, before);
}
