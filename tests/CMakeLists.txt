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
    test.cpp
)

target_include_directories(mini_wallet_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(mini_wallet_tests PRIVATE
    GTest::gtest_main
)

gtest_discover_tests(mini_wallet_tests)
