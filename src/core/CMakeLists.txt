# Engine library (ADR-0008, ADR-0018). Standard C++20 only: no Qt.
add_library(tableur_core STATIC
    address.cpp
    cell_input.cpp
    date.cpp
    display.cpp
    error.cpp
    formula/ast.cpp
    formula/evaluator.cpp
    formula/functions.cpp
    formula/parser.cpp
    formula/printer.cpp
    io/atomic_file.cpp
    io/csv.cpp
    io/text_export.cpp
    io/ods.cpp
    io/zip_package.cpp
    value.cpp
    version.cpp
    workbook.cpp
)

target_link_libraries(tableur_core PRIVATE pugixml-static zip)

target_include_directories(tableur_core
    PUBLIC  ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(tableur_core PUBLIC cxx_std_20)
set_target_properties(tableur_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(tableur_core PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang,GNU>:-Wall -Wextra -Wpedantic>)

# The engine must not depend on Qt (ADR-0008). Fail the configuration if it does.
get_target_property(tableur_core_libs tableur_core LINK_LIBRARIES)
if(tableur_core_libs AND tableur_core_libs MATCHES "Qt")
    message(FATAL_ERROR "tableur_core must not link Qt (ADR-0008): ${tableur_core_libs}")
endif()
