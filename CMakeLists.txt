cmake_minimum_required(VERSION 3.16)
project(ProfaneDB)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/Modules")
set(CMAKE_CXX_STANDARD 20) # RocksDB 10 headers use C++20, GCC rejects them as C++17
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Ignored statuses and parse results hid every storage and parsing failure
add_compile_options(-Werror=unused-result)

option(BUILD_SHARED_LIBS "Build libprofanedb.so, to embed ProfaneDB" ON)
option(BUILD_PROFANEDB_SERVER "Build ProfaneDB gRPC server" OFF)
option(BUILD_TESTS "Build ProfaneDB tests" OFF)

# Here, so its imported targets (protobuf::protoc) are visible in every directory
find_package(Protobuf CONFIG REQUIRED)
# Its CMake version file only accepts the runtime major (7 for 34.x), so check here.
# ErrorCollector::RecordError needs 22, CI tests 25 (the oldest in nixpkgs) and 34.
if(Protobuf_VERSION VERSION_LESS 25)
    message(FATAL_ERROR "ProfaneDB needs protobuf 25 or later, found ${Protobuf_VERSION}")
endif()

add_subdirectory(src)

if (BUILD_TESTS)
    enable_testing() # Here, not in test/, so `ctest` works from the build root
    add_subdirectory(test)
endif()
