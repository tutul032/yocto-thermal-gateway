#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "detect/detector.hpp"
#include "frames/frame_source.hpp"
#include "transport/rpc.hpp"

namespace gateway {

inline constexpr const char* kAttributesTopic = "v1/devices/me/attributes";

// The part of the service that ThingsBoard can change at runtime: frame source,
// detector and tower light. Not thread-safe, use it from the frame loop.
// Changes are lost when the service stops.
class Controller {
 public:
  // Throws std::invalid_argument if a setting is not valid.
  explicit Controller(const GatewayConfig& config);

  // Reads the next frame. Its timestamp starts again at 0 after a change of the
  // scenario.
  [[nodiscard]] bool read(Frame& frame) { return source_->read(frame); }
  [[nodiscard]] double rate_hz() const { return source_->rate_hz(); }

  // Does not allocate, unless the colour of the tower light changes.
  void process(const Frame& frame);
  [[nodiscard]] const std::vector<RoiStatus>& latest() const { return detector_.latest(); }

  // Carries out an RPC request and returns the reply, {"ok":true,...} or
  // {"ok":false,"error":"..."}. An invalid request changes nothing.
  std::string handle_rpc(const std::string& payload);

  // The virtual tower light: follows the overall state unless overridden.
  [[nodiscard]] LedColor led() const;

  // ROIs, limits, scenario and tower light as JSON for ThingsBoard.
  [[nodiscard]] std::string attributes() const;
  // Whether they have changed since the last mark_attributes_published().
  [[nodiscard]] bool attributes_changed() const { return attributes_changed_; }
  void mark_attributes_published() { attributes_changed_ = false; }

 private:
  void apply(const SetRoi& request);
  void apply(const SetThresholds& request);
  void apply(const SetScenario& request);
  void apply(const SetLed& request);
  static void apply(const GetStatus& /*request*/) {}

  void update_led();
  [[nodiscard]] std::string scenario_name() const;

  FrameSourceConfig source_config_;
  std::unique_ptr<FrameSource> source_;
  Detector detector_;
  std::optional<LedColor> led_override_;
  LedColor shown_led_{LedColor::kGreen};
  bool attributes_changed_{true};
};

}  // namespace gateway
