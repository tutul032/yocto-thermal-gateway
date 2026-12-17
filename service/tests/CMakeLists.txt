# Use an installed GoogleTest if there is one, otherwise download the version
# that the pinned meta-oe layer ships.
find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
    URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

add_executable(gateway_tests
  architecture_test.cpp
  banner_test.cpp
  config_test.cpp
  controller_test.cpp
  detector_scenario_test.cpp
  detector_test.cpp
  gateway_test.cpp
  mlx90640_calibration_test.cpp
  mlx90640_dump.cpp
  mlx90640_source_test.cpp
  mqtt_client_test.cpp
  no_allocation_test.cpp
  replay_source_test.cpp
  rpc_test.cpp
  telemetry_test.cpp)
target_link_libraries(gateway_tests PRIVATE gateway_app gateway_options nlohmann_json::nlohmann_json GTest::gtest_main)
# The expected version comes from CMake, so a release bump needs no test edit.
target_compile_definitions(gateway_tests PRIVATE
  EXPECTED_VERSION="${PROJECT_VERSION}"
  DEFAULT_CONFIG="${PROJECT_SOURCE_DIR}/config/gateway.conf"
  SERVICE_SRC_DIR="${PROJECT_SOURCE_DIR}/src"
  MLX90640_DUMP="${CMAKE_CURRENT_SOURCE_DIR}/data/mlx90640_datasheet_example.txt")
gtest_discover_tests(gateway_tests)

string(REPLACE "." "\\." version_regex "${PROJECT_VERSION}")
add_test(NAME binary_prints_version_banner COMMAND thermal-gateway --version)
set_tests_properties(binary_prints_version_banner PROPERTIES
  PASS_REGULAR_EXPRESSION "^thermal-gateway ${version_regex}\n$")
