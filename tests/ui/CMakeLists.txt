# UI tests run offscreen (QT_QPA_PLATFORM=offscreen is set by main.cpp and the test presets).
add_executable(tableur_ui_tests
    main.cpp
    grid_geometry_test.cpp
    document_session_test.cpp
    main_window_test.cpp
    grid_edit_test.cpp
)

target_link_libraries(tableur_ui_tests PRIVATE tableur_ui GTest::gtest Qt6::Test)

include(GoogleTest)
gtest_discover_tests(tableur_ui_tests)
