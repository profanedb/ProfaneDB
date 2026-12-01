find_package(Boost CONFIG REQUIRED COMPONENTS program_options)

add_executable(profanedb_server main.cpp server.cpp config.cpp)
target_link_libraries(profanedb_server profanedb_grpc Boost::program_options)

install(TARGETS profanedb_server RUNTIME DESTINATION bin)
