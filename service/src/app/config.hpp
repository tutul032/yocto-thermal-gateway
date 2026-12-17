#pragma once

#include <chrono>
#include <filesystem>
#include <istream>
#include <string>

#include "detect/roi.hpp"
#include "frames/frame_source_factory.hpp"
#include "transport/mqtt_client.hpp"

namespace gateway {

struct GatewayConfig {
  MqttConfig mqtt;
  std::chrono::milliseconds publish_period{5000};
  FrameSourceConfig source;
  DetectorConfig detector;
};

// Reads `file`, then the file next to it with ".local" before the extension if
// there is one (gateway.conf, gateway.local.conf). Settings in the local file
// win; it holds the access token, if any, and is not in git. Without a token
// the service connects without a user name, as to the local broker on the
// gateway.
// Throws std::runtime_error, also if a required setting is missing. Messages
// name the file and line, but never a value, which could be the token.
GatewayConfig load_config(const std::filesystem::path& file);

// Applies the settings of one file on top of `config`. `name` is for messages.
void apply_config(std::istream& input, const std::string& name, GatewayConfig& config);

}  // namespace gateway
