#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace gateway {

// Resolution of the MLX90640.
inline constexpr std::size_t kFrameWidth = 32;
inline constexpr std::size_t kFrameHeight = 24;
inline constexpr std::size_t kFramePixels = kFrameWidth * kFrameHeight;

// One thermal image. Fixed size, so reading into an existing frame never
// allocates.
struct Frame {
  std::uint64_t sequence{0};
  std::chrono::microseconds timestamp{0};     // since the source was started
  std::array<float, kFramePixels> celsius{};  // row by row, top left first

  [[nodiscard]] float at(std::size_t col, std::size_t row) const {
    return celsius[row * kFrameWidth + col];
  }
};

}  // namespace gateway
