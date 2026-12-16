// CLAUDE.md: no allocation in the per-frame path after start-up. Replaces the
// global operator new of the test program to count allocations.
#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <new>

#include "frames/frame_source_factory.hpp"

namespace {
std::atomic<long> allocations{0};
}  // namespace

void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
  ++allocations;
  return std::malloc(size == 0 ? 1 : size);
}
void* operator new(std::size_t size) {
  if (void* memory = operator new(size, std::nothrow)) {
    return memory;
  }
  throw std::bad_alloc{};
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t /*size*/) noexcept { std::free(memory); }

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
