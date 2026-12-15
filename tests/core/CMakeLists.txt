add_executable(tableur_core_tests
    address_test.cpp
    result_test.cpp
    smoke_test.cpp
    value_test.cpp
    workbook_test.cpp
    cell_input_test.cpp
    display_test.cpp
    formula_test.cpp
    formula_eval_test.cpp
    ods_test.cpp
    csv_test.cpp
    style_test.cpp
    workbook_contract_test.cpp
    clipboard_test.cpp
    find_test.cpp
    text_style_test.cpp
    sizes_test.cpp
    layout_test.cpp
)

target_link_libraries(tableur_core_tests PRIVATE tableur_core GTest::gtest_main)
# Internal unit tests include engine internals directly; the UI never does (ADR-0018).
target_include_directories(tableur_core_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/core)

include(GoogleTest)
gtest_discover_tests(tableur_core_tests)
