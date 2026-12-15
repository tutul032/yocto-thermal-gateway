#include "app/banner.hpp"

#include <gtest/gtest.h>

TEST(VersionBanner, ContainsNameAndVersion) {
  EXPECT_EQ(gateway::version_banner(), "deliberately wrong " EXPECTED_VERSION);
}
