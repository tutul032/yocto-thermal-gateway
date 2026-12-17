#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

#include "frames/frame_source.hpp"
#include "frames/i2c_bus.hpp"
#include "frames/mlx90640_calibration.hpp"

namespace gateway {

struct Mlx90640Config {
  double rate_hz{4.0};       // frames per second: 1, 2, 4 or 8
  double emissivity{0.95};   // of the objects, 0 < e <= 1
};

// Frames of a Melexis MLX90640 in chess pattern mode. Each frame combines the
// two subpages that the sensor measures one after the other, so it is ready
// after 1 / rate_hz. The sensor is set up at the first read and again after an
// error; until then read() returns false and the reason is logged once. The
// first frame after each start is not used.
class Mlx90640Source final : public FrameSource {
 public:
  // Throws std::invalid_argument if a setting is out of range.
  Mlx90640Source(std::unique_ptr<I2cBus> bus, const Mlx90640Config& config);

  [[nodiscard]] bool read(Frame& frame) override;
  [[nodiscard]] double rate_hz() const override { return config_.rate_hz; }

 private:
  using Clock = std::chrono::steady_clock;

  bool start();
  bool read_subpage();
  bool read_frame();
  bool failed(const std::string& problem);  // logs a new problem, returns false

  std::unique_ptr<I2cBus> bus_;
  Mlx90640Config config_;
  Clock::duration subpage_period_;
  std::uint16_t refresh_code_;

  bool started_{false};
  mlx90640::Eeprom eeprom_{};
  mlx90640::Calibration calibration_{};
  mlx90640::Subpage subpage_{};
  std::array<float, mlx90640::kPixels> celsius_{};
  Clock::time_point start_time_{};
  Clock::time_point last_ready_{};
  std::uint64_t next_sequence_{0};
  std::string problem_;
};

}  // namespace gateway
