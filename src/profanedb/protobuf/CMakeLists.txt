find_package(Protobuf CONFIG REQUIRED) # Protobuf does the serialisation for the DB

# Generated at build time, so the code always matches the installed protobuf
add_library(profanedb_protobuf STATIC db.proto options.proto storage.proto)
protobuf_generate(TARGET profanedb_protobuf
    IMPORT_DIRS ${PROJECT_SOURCE_DIR}/src
    PROTOC_OUT_DIR ${PROJECT_BINARY_DIR}/src)
target_link_libraries(profanedb_protobuf PUBLIC protobuf::libprotobuf)

# If building the shared library, libprofanedb_protobuf.a needs to be PIC to be included
if(BUILD_SHARED_LIBS)
    set_target_properties(profanedb_protobuf PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# libprofanedb_grpc.a has the service definitions, it's not required by the shared lib
if(BUILD_PROFANEDB_SERVER)
    find_package(gRPC CONFIG REQUIRED)

    add_library(profanedb_grpc STATIC db.proto)
    protobuf_generate(TARGET profanedb_grpc LANGUAGE grpc
        GENERATE_EXTENSIONS .grpc.pb.h .grpc.pb.cc
        PLUGIN "protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>"
        IMPORT_DIRS ${PROJECT_SOURCE_DIR}/src
        PROTOC_OUT_DIR ${PROJECT_BINARY_DIR}/src)
    target_link_libraries(profanedb_grpc PUBLIC profanedb_protobuf gRPC::grpc++)

    if(BUILD_SHARED_LIBS)
        set_target_properties(profanedb_grpc PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
endif()
