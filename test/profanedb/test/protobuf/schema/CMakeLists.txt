find_package(Protobuf CONFIG REQUIRED)

add_library(profanedb_test_protobuf_schema STATIC test.proto nested.proto)
protobuf_generate(TARGET profanedb_test_protobuf_schema
    IMPORT_DIRS ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/src
    PROTOC_OUT_DIR ${CMAKE_CURRENT_BINARY_DIR})
target_include_directories(profanedb_test_protobuf_schema PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(profanedb_test_protobuf_schema PUBLIC profanedb_protobuf)
