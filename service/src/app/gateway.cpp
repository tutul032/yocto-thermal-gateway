#include "app/gateway.hpp"

#include <chrono>
#include <iostream>
#include <thread>

#include "detect/detector.hpp"
#include "transport/telemetry.hpp"

namespace gateway {

void run_gateway(const GatewayConfig& config, const std::atomic<bool>& stop) {
  using Clock = std::chrono::steady_clock;

  const auto source = make_frame_source(config.source);
  Detector detector{config.detector, source->rate_hz()};
  MqttClient mqtt{config.mqtt};

  const std::chrono::duration<double> frame_period{1.0 / source->rate_hz()};
  const auto start = Clock::now();
  auto next_publish = start + config.publish_period;
  auto counting_since = start;
  int frames = 0;  // for the frame rate
  bool source_ok = true;
  Frame frame;
  while (!stop) {
    const bool ok = source->read(frame);
    if (ok != source_ok) {
      std::cerr << (ok ? "frame source: working again\n" : "frame source: no data\n");
      source_ok = ok;
    }
    // A simulated source does not wait for the time of its frame.
    if (ok) {
      std::this_thread::sleep_until(start + frame.timestamp);
    } else {
      std::this_thread::sleep_for(frame_period);
    }

    const auto now = Clock::now();
    mqtt.poll(now);
    if (!ok) {
      continue;  // no telemetry either: old values would look like new ones
    }
    detector.process(frame);
    ++frames;
    if (now >= next_publish) {
      const std::chrono::duration<double> elapsed = now - counting_since;
      mqtt.publish(kTelemetryTopic, build_telemetry(detector.latest(), frame, frames / elapsed.count()));
      counting_since = now;
      frames = 0;
      next_publish += config.publish_period;
      if (next_publish <= now) {  // no burst after a long pause
        next_publish = now + config.publish_period;
      }
    }
  }
}

}  // namespace gateway
