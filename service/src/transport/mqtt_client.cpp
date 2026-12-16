#include "transport/mqtt_client.hpp"

#include <mqtt/async_client.h>

#include <iostream>

namespace gateway {
namespace {

constexpr std::chrono::seconds kConnectTimeout{5};
constexpr std::chrono::seconds kKeepAlive{10};  // finds a dead link without traffic
constexpr std::chrono::seconds kDisconnectTimeout{2};
constexpr int kQos = 1;

// `result` is positive if the broker answered and refused the connection, and
// negative if there was no connection at all.
std::string describe(int result, const std::string& detail) {
  constexpr int kBadUserOrPassword = 4;
  constexpr int kNotAuthorised = 5;
  if (result == kBadUserOrPassword || result == kNotAuthorised) {
    return "refused, check the access token";
  }
  if (result > 0) {
    return "refused by the broker, code " + std::to_string(result);
  }
  return detail.empty() ? mqtt::exception::error_str(result) : detail;
}

}  // namespace

MqttClient::MqttClient(const MqttConfig& config)
    : config_{config},
      address_{"tcp://" + config.host + ":" + std::to_string(config.port)},
      // Empty client id: the broker chooses one, so two gateways cannot collide.
      client_{std::make_unique<mqtt::async_client>(address_, "")},
      backoff_{config.retry_initial, config.retry_max} {}

MqttClient::~MqttClient() {
  try {
    if (client_->is_connected()) {
      client_->disconnect()->wait_for(kDisconnectTimeout);
    }
  } catch (const std::exception& error) {
    std::cerr << "mqtt: disconnect failed: " << error.what() << '\n';
  }
}

bool MqttClient::connected() const { return client_->is_connected(); }

void MqttClient::poll(Clock::time_point now) {
  if (connecting_) {
    if (!connecting_->is_complete()) {
      return;
    }
    const int result = connecting_->get_return_code();
    const std::string error = connecting_->get_error_message();
    connecting_.reset();
    if (result == 0) {
      std::cerr << "mqtt: connected to " << address_ << '\n';
      was_connected_ = true;
      backoff_.reset();
      logged_delay_ = {};
    } else {
      retry_later(now, describe(result, error));
    }
    return;
  }
  if (client_->is_connected()) {
    return;
  }
  if (was_connected_) {
    was_connected_ = false;
    retry_later(now, "connection lost");
  } else if (now >= next_attempt_) {
    start_connecting(now);
  }
}

void MqttClient::start_connecting(Clock::time_point now) {
  try {
    connecting_ = client_->connect(mqtt::connect_options_builder{}
                                       .mqtt_version(MQTTVERSION_3_1_1)
                                       .user_name(config_.token)
                                       .clean_session(true)
                                       .connect_timeout(kConnectTimeout)
                                       .keep_alive_interval(kKeepAlive)
                                       .finalize());
  } catch (const mqtt::exception& error) {
    retry_later(now, error.what());
  }
}

void MqttClient::retry_later(Clock::time_point now, const std::string& reason) {
  const auto delay = backoff_.next();
  next_attempt_ = now + delay;
  // Once the longest wait is reached, the log would only repeat itself.
  if (delay != logged_delay_) {
    std::cerr << "mqtt: " << address_ << ": " << reason << ", next attempt in " << delay.count()
              << " ms\n";
    logged_delay_ = delay;
  }
}

bool MqttClient::publish(const std::string& topic, const std::string& payload) {
  try {
    if (!client_->is_connected()) {
      return false;
    }
    client_->publish(topic, payload.data(), payload.size(), kQos, false);
    return true;
  } catch (const mqtt::exception& error) {  // e.g. too many unconfirmed messages
    std::cerr << "mqtt: publish failed: " << error.what() << '\n';
    return false;
  }
}

}  // namespace gateway
