find_package(GTest 1.11)

if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

include(GoogleTest)

add_executable(mini_wallet_tests
    unit/test.cpp
    ${PROJECT_SOURCE_DIR}/src/http/response.cpp
    ${PROJECT_SOURCE_DIR}/src/http/router.cpp
)

target_include_directories(mini_wallet_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src
)
target_include_directories(mini_wallet_tests SYSTEM PRIVATE
    ${RAPIDJSON_INCLUDE_DIR}
)

target_link_libraries(mini_wallet_tests PRIVATE
    Boost::headers
    spdlog::spdlog
    GTest::gtest_main
)

gtest_discover_tests(mini_wallet_tests)

add_executable(mini_wallet_db_tests
    unit/db/connection_test.cpp
    unit/db/pool_test.cpp
    unit/db/wallets_test.cpp
    unit/http/handlers_test.cpp
    ${PROJECT_SOURCE_DIR}/src/db/connection.cpp
    ${PROJECT_SOURCE_DIR}/src/db/pool.cpp
    ${PROJECT_SOURCE_DIR}/src/db/wallets.cpp
    ${PROJECT_SOURCE_DIR}/src/http/handlers.cpp
    ${PROJECT_SOURCE_DIR}/src/http/response.cpp
    ${PROJECT_SOURCE_DIR}/src/http/router.cpp
)

target_compile_definitions(mini_wallet_db_tests PRIVATE
    MINI_WALLET_SCHEMA_PATH="${PROJECT_SOURCE_DIR}/schema.sql"
)

target_include_directories(mini_wallet_db_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src
)
target_include_directories(mini_wallet_db_tests SYSTEM PRIVATE
    ${RAPIDJSON_INCLUDE_DIR}
)

target_link_libraries(mini_wallet_db_tests PRIVATE
    Boost::headers
    PostgreSQL::PostgreSQL
    spdlog::spdlog
    Threads::Threads
    GTest::gtest_main
)

gtest_discover_tests(mini_wallet_db_tests PROPERTIES LABELS db)
