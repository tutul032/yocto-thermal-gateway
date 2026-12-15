#include <iostream>

#include "app/banner.hpp"

int main() {
  std::cout << gateway::version_banner() << '\n';
  return 0;
}
