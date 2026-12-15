add_executable(tableur_core_tests
    address_test.cpp
    result_test.cpp
    smoke_test.cpp
    value_test.cpp
)

target_link_libraries(tableur_core_tests PRIVATE tableur_core GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(tableur_core_tests)
