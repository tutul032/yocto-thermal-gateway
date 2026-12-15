#include "app/banner.hpp"

#include <gtest/gtest.h>

TEST(VersionBanner, ContainsNameAndVersion) {
  EXPECT_EQ(gateway::version_banner(), "thermal-gateway " EXPECTED_VERSION);
}
