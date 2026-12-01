add_subdirectory(schema)

# Tests load google/protobuf/*.proto from disk; -DPROTOBUF_PROTO_DIR overrides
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
    # Boost.Test is header-only here (boost/test/included/unit_test.hpp)
    target_link_libraries(${Name} profanedb profanedb_test_protobuf_schema)
    
    target_compile_definitions(${Name} PRIVATE
        PROTOBUF_PROTO_DIR="${PROTOBUF_PROTO_DIR}"
        PROFANEDB_SRC_DIR="${PROJECT_SOURCE_DIR}/src")

    add_test(NAME ${Name} COMMAND ${Name})
endforeach()
