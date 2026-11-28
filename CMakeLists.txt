cmake_minimum_required(VERSION 3.18)

project(mini_wallet LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(Boost 1.74 REQUIRED CONFIG)
find_package(spdlog REQUIRED)

find_path(RAPIDJSON_INCLUDE_DIR rapidjson/document.h REQUIRED)

 add_executable(mini_wallet
     src/main.cpp
     src/config.cpp
     src/db/connection.cpp
     src/db/pool.cpp
     src/db/wallets.cpp
     src/http/handlers.cpp
     src/http/response.cpp
     src/http/router.cpp
     src/http/server.cpp
     src/http/session.cpp
 )

target_include_directories(mini_wallet PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_include_directories(mini_wallet SYSTEM PRIVATE
    ${RAPIDJSON_INCLUDE_DIR}
)

target_link_libraries(mini_wallet PRIVATE
    Boost::headers
    PostgreSQL::PostgreSQL
    spdlog::spdlog
    Threads::Threads
)

target_compile_options(mini_wallet PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS mini_wallet RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
