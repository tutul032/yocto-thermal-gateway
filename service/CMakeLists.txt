cmake_minimum_required(VERSION 3.22)
project(thermal-gateway VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # for clang-tidy

include(CTest) # adds the BUILD_TESTING option (default ON)
include(GNUInstallDirs)

# Ubuntu: libpaho-mqttpp-dev does not pull in the other two packages it needs.
find_package(PahoMqttCpp QUIET)
if(NOT PahoMqttCpp_FOUND)
  message(FATAL_ERROR "Paho MQTT C++ not found. On Ubuntu: "
    "sudo apt install libpaho-mqttpp-dev libpaho-mqtt-dev libssl-dev")
endif()

# Use an installed nlohmann/json if there is one, otherwise download the version
# that the pinned meta-oe layer ships.
find_package(nlohmann_json 3.11 QUIET)
if(NOT nlohmann_json_FOUND)
  include(FetchContent)
  set(JSON_SystemInclude ON CACHE INTERNAL "") # no warnings from its headers
  FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(nlohmann_json)
endif()

add_library(gateway_options INTERFACE)
target_compile_options(gateway_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)

configure_file(src/app/version.hpp.in generated/app/version.hpp @ONLY)

add_library(gateway_frames STATIC
  src/frames/frame_source_factory.cpp
  src/frames/i2c_bus.cpp
  src/frames/mlx90640_calibration.cpp
  src/frames/mlx90640_source.cpp
  src/frames/replay_source.cpp)
target_include_directories(gateway_frames PUBLIC src)
target_link_libraries(gateway_frames PRIVATE gateway_options)

add_library(gateway_detect STATIC
  src/detect/detector.cpp
  src/detect/rate_window.cpp)
target_include_directories(gateway_detect PUBLIC src)
target_link_libraries(gateway_detect PRIVATE gateway_options)

add_library(gateway_transport STATIC
  src/transport/mqtt_client.cpp
  src/transport/rpc.cpp
  src/transport/telemetry.cpp)
target_include_directories(gateway_transport PUBLIC src)
target_link_libraries(gateway_transport
  PUBLIC gateway_detect
  PRIVATE gateway_options nlohmann_json::nlohmann_json PahoMqttCpp::paho-mqttpp3)

add_library(gateway_app STATIC
  src/app/banner.cpp
  src/app/config.cpp
  src/app/controller.cpp
  src/app/gateway.cpp)
target_include_directories(gateway_app
  PUBLIC src
  PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(gateway_app
  PUBLIC gateway_detect gateway_frames gateway_transport
  PRIVATE gateway_options nlohmann_json::nlohmann_json)

add_executable(thermal-gateway src/app/main.cpp)
target_link_libraries(thermal-gateway PRIVATE gateway_app gateway_options)
install(TARGETS thermal-gateway RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
