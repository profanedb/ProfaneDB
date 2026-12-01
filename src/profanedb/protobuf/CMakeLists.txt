find_package(gRPC CONFIG REQUIRED)

# The service stubs, only the server needs them; the messages are in libprofanedb
add_library(profanedb_grpc STATIC db.proto)
protobuf_generate(TARGET profanedb_grpc LANGUAGE grpc
    GENERATE_EXTENSIONS .grpc.pb.h .grpc.pb.cc
    PLUGIN "protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>"
    IMPORT_DIRS ${PROJECT_SOURCE_DIR}/src
    PROTOC_OUT_DIR ${PROJECT_BINARY_DIR}/src)
target_link_libraries(profanedb_grpc PUBLIC profanedb gRPC::grpc++)
