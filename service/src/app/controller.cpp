#include "app/controller.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace gateway {
namespace {

using Json = nlohmann::ordered_json;  // keeps the order of the ROIs

// A name from the config file could contain bytes that are not valid UTF-8.
std::string dump(const Json& json) {
  return json.dump(-1, ' ', false, Json::error_handler_t::replace);
}

RoiConfig& find_roi(DetectorConfig& config, const std::string& name) {
  const auto found = std::find_if(config.rois.begin(), config.rois.end(),
                                  [&](const RoiConfig& roi) { return roi.name == name; });
  if (found == config.rois.end()) {
    throw std::invalid_argument("unknown ROI: " + name);
  }
  return *found;
}

Json rois_json(const DetectorConfig& config) {
  Json json = Json::object();
  for (const RoiConfig& roi : config.rois) {
    Json& entry = json[roi.name];
    entry = {{"col", roi.col}, {"row", roi.row}, {"width", roi.width}, {"height", roi.height}};
    if (!roi.reference.empty()) {
      entry["reference"] = roi.reference;
    }
  }
  return json;
}

// Only metrics that have a limit.
Json thresholds_json(const DetectorConfig& config) {
  Json json = Json::object();
  for (const RoiConfig& roi : config.rois) {
    Json& entry = json[roi.name];
    entry = Json::object();
    for (const LimitName& name : kLimitNames) {
      const Limits& limits = roi.*(name.metric);
      const float value = limits.*(name.limit);
      const bool used = std::isfinite(limits.warn) || std::isfinite(limits.alarm);
      if (used && std::isfinite(value)) {
        // Otherwise 45.4 would become 45.400001525878906.
        entry[name.name] = std::round(static_cast<double>(value) * 1000.0) / 1000.0;
      }
    }
  }
  return json;
}

}  // namespace

Controller::Controller(const GatewayConfig& config)
    : source_config_{config.source},
      source_{make_frame_source(config.source)},
      detector_{config.detector, source_->rate_hz()} {}

void Controller::process(const Frame& frame) {
  detector_.process(frame);
  update_led();
}

LedColor Controller::led() const {
  if (led_override_) {
    return *led_override_;
  }
  switch (overall_state(detector_.latest())) {
    case State::kAlarm:
      return LedColor::kRed;
    case State::kWarn:
      return LedColor::kYellow;
    case State::kOk:
      break;
  }
  return LedColor::kGreen;
}

void Controller::update_led() {
  const LedColor now = led();
  if (now != shown_led_) {
    std::cerr << "led: " << to_string(shown_led_) << " -> " << to_string(now)
              << (led_override_ ? " (override)\n" : "\n");
    shown_led_ = now;
    attributes_changed_ = true;
  }
}

std::string Controller::handle_rpc(const std::string& payload) {
  try {
    const RpcRequest request = parse_rpc(payload);
    std::visit([this](const auto& typed) { apply(typed); }, request);
    Json reply{{"ok", true}};
    if (std::holds_alternative<GetStatus>(request)) {
      reply["state"] = to_string(overall_state(detector_.latest()));
      reply["led"] = to_string(led());
      reply["led_mode"] = led_override_ ? to_string(*led_override_) : "auto";
      reply["scenario"] = scenario_name();
      for (const RoiStatus& roi : detector_.latest()) {
        reply["roi_states"][roi.name] = to_string(roi.state);
      }
    } else {
      attributes_changed_ = true;
      update_led();
    }
    return dump(reply);
  } catch (const std::exception& error) {
    return dump({{"ok", false}, {"error", error.what()}});
  }
}

void Controller::apply(const SetRoi& request) {
  DetectorConfig config = detector_.config();
  RoiConfig& roi = find_roi(config, request.roi);
  roi.col = request.col.value_or(roi.col);
  roi.row = request.row.value_or(roi.row);
  roi.width = request.width.value_or(roi.width);
  roi.height = request.height.value_or(roi.height);
  roi.reference = request.reference.value_or(roi.reference);
  detector_.configure(config);
}

void Controller::apply(const SetThresholds& request) {
  DetectorConfig config = detector_.config();
  RoiConfig& roi = find_roi(config, request.roi);
  for (const SetThresholds::Change& change : request.changes) {
    roi.*(change.metric).*(change.limit) = change.value;
  }
  detector_.configure(config);
}

void Controller::apply(const SetScenario& request) {
  if (source_config_.type != "replay") {
    throw std::invalid_argument("there are no scenarios with a real sensor");
  }
  FrameSourceConfig config = source_config_;
  config.scenario = request.scenario;
  source_ = make_frame_source(config);  // throws if the scenario is unknown
  source_config_ = config;
}

void Controller::apply(const SetLed& request) { led_override_ = request.color; }

std::string Controller::scenario_name() const {
  return source_config_.type == "replay" ? source_config_.scenario : source_config_.type;
}

std::string Controller::attributes() const {
  return dump({{"led", to_string(led())},
               {"led_mode", led_override_ ? to_string(*led_override_) : "auto"},
               {"scenario", scenario_name()},
               {"rois", rois_json(detector_.config())},
               {"thresholds", thresholds_json(detector_.config())}});
}

}  // namespace gateway
