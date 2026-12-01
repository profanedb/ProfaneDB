find_package(Boost CONFIG REQUIRED COMPONENTS program_options)

# Everything but main, so tests can run the service in-process
add_library(profanedb_service STATIC server.cpp config.cpp)
target_link_libraries(profanedb_service PUBLIC profanedb_grpc Boost::program_options)

add_executable(profanedb_server main.cpp)
target_link_libraries(profanedb_server profanedb_service)

install(TARGETS profanedb_server RUNTIME DESTINATION bin)
