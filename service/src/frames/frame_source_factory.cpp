#include "frames/frame_source_factory.hpp"

#include <stdexcept>

#include "frames/replay_source.hpp"

namespace gateway {

std::unique_ptr<FrameSource> make_frame_source(const FrameSourceConfig& config) {
  if (config.type == "replay") {
    const auto scenario = parse_scenario(config.scenario);
    if (!scenario) {
      throw std::invalid_argument("unknown scenario: " + config.scenario);
    }
    ReplayConfig replay;
    replay.scenario = *scenario;
    replay.rate_hz = config.rate_hz;
    replay.seed = config.seed;
    return std::make_unique<ReplaySource>(replay);
  }
  throw std::invalid_argument("unknown frame source: " + config.type);
}

}  // namespace gateway
