find_package(Boost CONFIG REQUIRED COMPONENTS log filesystem)
find_package(RocksDB REQUIRED)

# libprofanedb: everything needed to embed ProfaneDB, including the generated
# profanedb/protobuf code, so there is exactly one copy of its descriptors
add_library(profanedb
    protobuf/db.proto protobuf/options.proto protobuf/storage.proto
    format/protobuf/loader.cpp format/protobuf/marshaller.cpp
    vault/rocksdb/storage.cpp)
protobuf_generate(TARGET profanedb
    IMPORT_DIRS ${PROJECT_SOURCE_DIR}/src
    PROTOC_OUT_DIR ${PROJECT_BINARY_DIR}/src)
target_include_directories(profanedb PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/src>
    $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/src>
    $<INSTALL_INTERFACE:include>
    ${ROCKSDB_INCLUDE_DIRS})
target_link_libraries(profanedb PUBLIC
    protobuf::libprotobuf Boost::log Boost::filesystem ${ROCKSDB_LIBRARIES})

install(TARGETS profanedb LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
# The public headers include the generated ones
install(DIRECTORY ${PROJECT_BINARY_DIR}/src/profanedb DESTINATION include
        FILES_MATCHING PATTERN "*.pb.h")

if(BUILD_PROFANEDB_SERVER)
    add_subdirectory(protobuf) # gRPC service code
    add_subdirectory(server)
endif()
