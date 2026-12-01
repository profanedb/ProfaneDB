include_directories(${CMAKE_CURRENT_SOURCE_DIR})
# Will still need profanedb/protobuf/options.proto, and also schema
set(PROTOBUF_IMPORT_DIRS ${PROTOBUF_IMPORT_DIRS} ${CMAKE_CURRENT_SOURCE_DIR})
add_subdirectory(schema)

add_definitions(-DBOOST_TEST_DYN_LINK) # This is for Boost Test to use the shared library
find_package(Boost REQUIRED COMPONENTS unit_test_framework)
include_directories (${Boost_INCLUDE_DIRS})

# Tests load google/protobuf/*.proto from disk; -DPROTOBUF_PROTO_DIR overrides
find_package(Protobuf CONFIG REQUIRED)
get_target_property(PROTOBUF_INCLUDE_HINTS protobuf::libprotobuf INTERFACE_INCLUDE_DIRECTORIES)
find_path(PROTOBUF_PROTO_DIR google/protobuf/descriptor.proto HINTS ${PROTOBUF_INCLUDE_HINTS})
if(NOT PROTOBUF_PROTO_DIR)
    message(FATAL_ERROR "google/protobuf/descriptor.proto not found, set -DPROTOBUF_PROTO_DIR")
endif()

# file(GLOB Tests RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "*.test.cpp")
set(Tests marshaller.test.cpp)

foreach(Test ${Tests})
    get_filename_component(Name ${Test} NAME_WE)
    
    add_executable(${Name} ${Test})
    target_link_libraries(${Name} ${Boost_LIBRARIES} profanedb profanedb_test_protobuf_schema)
    
    target_compile_definitions(${Name} PRIVATE
        PROTOBUF_PROTO_DIR="${PROTOBUF_PROTO_DIR}"
        PROFANEDB_SRC_DIR="${PROJECT_SOURCE_DIR}/src"
        TEST_DB_DIR="${CMAKE_CURRENT_BINARY_DIR}/testdb")

    add_test(NAME ${Name} COMMAND ${Name})
endforeach()
