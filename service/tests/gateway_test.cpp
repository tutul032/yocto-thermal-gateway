#include "app/gateway.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include "fake_broker.hpp"

namespace {

using std::chrono::seconds;

// The whole service: frames, detection and telemetry once per period.
TEST(Gateway, PublishesTelemetryEveryPeriod) {
  FakeBroker broker{"token"};
  broker.start();
  gateway::GatewayConfig config;
  config.mqtt.host = "127.0.0.1";
  config.mqtt.port = broker.port();
  config.mqtt.token = "token";
  config.publish_period = seconds{1};
  config.detector.rois.emplace_back().name = "L1";

  std::atomic<bool> stop{false};
  const auto start = std::chrono::steady_clock::now();
  std::thread service{[&] { gateway::run_gateway(config, stop); }};
  while (broker.message_count() < 3 && std::chrono::steady_clock::now() - start < seconds{20}) {
    std::this_thread::sleep_for(std::chrono::milliseconds{5});
  }
  const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
  stop = true;
  service.join();

  const auto messages = broker.messages();
  ASSERT_GE(messages.size(), 3U);
  EXPECT_GT(elapsed.count(), 2.9);
  EXPECT_EQ(messages[0].topic, "v1/devices/me/telemetry");
  for (const char* key : {"\"L1_max\":", "\"state\":\"OK\"", "\"frameRate\":", "\"heatmap\":["}) {
    EXPECT_NE(messages[0].payload.find(key), std::string::npos) << key;
  }
}

}  // namespace
