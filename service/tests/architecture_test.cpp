// Criterion 3 of issue #2: service code uses the FrameSource interface and the
// factory, never a concrete source.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

TEST(Architecture, ConcreteFrameSourcesAreUsedOnlyInFrames) {
  namespace fs = std::filesystem;
  const fs::path src{SERVICE_SRC_DIR};
  int checked = 0;
  for (const auto& entry : fs::recursive_directory_iterator{src}) {
    const fs::path relative = entry.path().lexically_relative(src);
    if (!entry.is_regular_file() || *relative.begin() == "frames") {
      continue;
    }
    std::ifstream file{entry.path()};
    const std::string text{std::istreambuf_iterator<char>{file}, {}};
    for (const char* forbidden : {"replay_source", "ReplaySource", "mlx90640", "Mlx90640", "i2c_bus", "I2cBus"}) {
      EXPECT_EQ(text.find(forbidden), std::string::npos) << relative << " uses " << forbidden;
    }
    ++checked;
  }
  EXPECT_GT(checked, 0);
}
