#include "transport/mqtt_client.hpp"

#include <mqtt/async_client.h>

#include <iostream>
#include <utility>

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

MqttClient::MqttClient(const MqttConfig& config, std::string subscription)
    : config_{config},
      address_{"tcp://" + config.host + ":" + std::to_string(config.port)},
      subscription_{std::move(subscription)},
      // Empty client id: the broker chooses one, so two gateways cannot collide.
      client_{std::make_unique<mqtt::async_client>(address_, "")},
      backoff_{config.retry_initial, config.retry_max} {
  // Runs in a thread of the MQTT library: only store the message here.
  client_->set_message_callback([this](const mqtt::const_message_ptr& message) {
    const std::lock_guard lock{inbox_mutex_};
    if (inbox_.size() < kMaxWaiting) {
      inbox_.push_back({message->get_topic(), message->get_payload_str()});
    } else {
      std::cerr << "mqtt: too many messages waiting, one dropped\n";
    }
  });
}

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

bool MqttClient::receive(MqttMessage& message) {
  const std::lock_guard lock{inbox_mutex_};
  if (inbox_.empty()) {
    return false;
  }
  message = std::move(inbox_.front());
  inbox_.pop_front();
  return true;
}

bool MqttClient::poll(Clock::time_point now) {
  check_subscription();
  if (connecting_) {
    if (!connecting_->is_complete()) {
      return false;
    }
    const int result = connecting_->get_return_code();
    const std::string error = connecting_->get_error_message();
    connecting_.reset();
    if (result == 0) {
      std::cerr << "mqtt: connected to " << address_ << '\n';
      was_connected_ = true;
      backoff_.reset();
      logged_delay_ = {};
      subscribe();
      return true;
    }
    retry_later(now, describe(result, error));
    return false;
  }
  if (client_->is_connected()) {
    return false;
  }
  if (was_connected_) {
    was_connected_ = false;
    subscribing_.reset();
    retry_later(now, "connection lost");
  } else if (now >= next_attempt_) {
    start_connecting(now);
  }
  return false;
}

void MqttClient::subscribe() {
  if (subscription_.empty()) {
    return;
  }
  try {
    subscribing_ = client_->subscribe(subscription_, kQos);
  } catch (const mqtt::exception& error) {  // e.g. the connection is lost again
    std::cerr << "mqtt: cannot subscribe to " << subscription_ << ": " << error.what() << '\n';
  }
}

void MqttClient::check_subscription() {
  if (!subscribing_ || !subscribing_->is_complete()) {
    return;
  }
  const bool ok = subscribing_->get_return_code() == 0;
  std::cerr << (ok ? "mqtt: subscribed to " : "mqtt: subscription refused: ") << subscription_
            << '\n';
  subscribing_.reset();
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
