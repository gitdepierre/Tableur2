# Qt Widgets interface. It depends on the public engine API (include/tableur/engine) and never on the
# engine's internals under src/core (ADR-0018). A boundary test checks that (tests/boundary).
set(CMAKE_AUTOMOC ON)

add_library(tableur_ui STATIC
    csv_options_dialog.cpp
    document_session.cpp
    grid/grid_geometry.cpp
    grid/grid_view.cpp
    main_window.cpp
)

# Headers are included as "ui/..." by the application and the tests.
target_include_directories(tableur_ui PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(tableur_ui PUBLIC Qt6::Core Qt6::Gui Qt6::Widgets Qt6::PrintSupport tableur_core)
target_compile_features(tableur_ui PUBLIC cxx_std_20)
target_compile_options(tableur_ui PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang,GNU>:-Wall -Wextra -Wpedantic>)
