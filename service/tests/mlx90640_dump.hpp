#pragma once

#include <string>
#include <vector>

#include "frames/mlx90640_calibration.hpp"

namespace gateway::test {

// A register dump in the format of data/mlx90640_datasheet_example.txt.
struct Mlx90640Dump {
  mlx90640::Eeprom eeprom{};
  std::vector<mlx90640::Subpage> subpages;
};

// Throws std::runtime_error if the file cannot be read or is malformed.
Mlx90640Dump load_mlx90640_dump(const std::string& path);

}  // namespace gateway::test
