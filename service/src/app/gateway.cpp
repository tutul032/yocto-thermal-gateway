#include "app/gateway.hpp"

#include <chrono>
#include <iostream>
#include <thread>

#include "app/controller.hpp"
#include "transport/mqtt_client.hpp"
#include "transport/telemetry.hpp"

namespace gateway {
namespace {

// Requests wait in the queue of the client, so they are handled between two
// frames and cannot disturb the evaluation of one. At most one full queue per
// call: a flood of requests must not hold up the frames.
void handle_requests(MqttClient& mqtt, Controller& controller) {
  MqttMessage message;
  for (std::size_t i = 0; i < MqttClient::kMaxWaiting && mqtt.receive(message); ++i) {
    const auto response_topic = rpc_response_topic(message.topic);
    if (!response_topic) {
      continue;
    }
    const std::string reply = controller.handle_rpc(message.payload);
    std::cerr << "rpc: " << reply << '\n';
    mqtt.publish(*response_topic, reply);
  }
}

}  // namespace

void run_gateway(const GatewayConfig& config, const std::atomic<bool>& stop) {
  using Clock = std::chrono::steady_clock;

  Controller controller{config};
  MqttClient mqtt{config.mqtt, kRpcRequestFilter};

  const std::chrono::duration<double> frame_period{1.0 / controller.rate_hz()};
  auto start = Clock::now();  // when the timestamp of the frames was 0
  auto next_publish = start + config.publish_period;
  auto counting_since = start;
  int frames = 0;  // for the frame rate
  bool source_ok = true;
  std::chrono::microseconds last_timestamp{0};
  Frame frame;
  while (!stop) {
    const bool ok = controller.read(frame);
    if (ok != source_ok) {
      std::cerr << (ok ? "frame source: working again\n" : "frame source: no data\n");
      source_ok = ok;
    }
    if (ok) {
      // The source has started again: another scenario, or the sensor after
      // an error. Its timestamps count from 0 again; this frame is now.
      if (frame.timestamp < last_timestamp) {
        start = Clock::now() - frame.timestamp;
      }
      last_timestamp = frame.timestamp;
      // A simulated source does not wait for the time of its frame.
      std::this_thread::sleep_until(start + frame.timestamp);
    } else {
      std::this_thread::sleep_for(frame_period);
    }

    const auto now = Clock::now();
    const bool just_connected = mqtt.poll(now);
    handle_requests(mqtt, controller);
    if (ok) {
      controller.process(frame);
      ++frames;
    }
    if ((just_connected || controller.attributes_changed()) &&
        mqtt.publish(kAttributesTopic, controller.attributes())) {
      controller.mark_attributes_published();
    }
    // Without a new frame no telemetry: old values would look like new ones.
    if (ok && now >= next_publish) {
      const std::chrono::duration<double> elapsed = now - counting_since;
      mqtt.publish(kTelemetryTopic,
                   with_timestamp(build_telemetry(controller.latest(), frame, frames / elapsed.count()),
                                  std::chrono::system_clock::now()));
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
