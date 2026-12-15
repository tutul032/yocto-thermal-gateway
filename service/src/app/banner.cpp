#include "app/banner.hpp"

#include "app/version.hpp"

namespace gateway {

std::string version_banner() { return "thermal-gateway " + std::string{kVersion}; }

}  // namespace gateway
