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

# Even tests will need to include file from here
include_directories(${CMAKE_CURRENT_BINARY_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/src)
# same with profanedb/protobuf objects
set(PROTOBUF_IMPORT_DIRS ${PROTOBUF_IMPORT_DIRS} ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_subdirectory(src)

if (BUILD_TESTS)
    enable_testing() # Here, not in test/, so `ctest` works from the build root
    add_subdirectory(test)
endif()
