#pragma once

#include <atomic>

#include "app/config.hpp"

namespace gateway {

// Reads frames, evaluates them and publishes telemetry until `stop` is set.
// Throws std::invalid_argument if a setting is not valid.
void run_gateway(const GatewayConfig& config, const std::atomic<bool>& stop);

}  // namespace gateway
