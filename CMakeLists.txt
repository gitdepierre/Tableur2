cmake_minimum_required(VERSION 3.25)

# Tableur: a spreadsheet application written in C++20 with Qt 6.
# Fresh start: the old engine and UI were removed. The engine (under
# src/core) must have no Qt dependency (ADR-0008); the UI will depend on the public
# engine API only (ADR-0018, docs/engine/API.md).
project(Tableur
    VERSION 0.1.0
    DESCRIPTION "Spreadsheet application inspired by LibreOffice Calc"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TABLEUR_BUILD_UI "Build the Qt desktop application" ON)
option(TABLEUR_BUILD_TESTS "Build the test suites" ON)

include(FetchContent)
# Third-party code is pinned to exact tags so builds are reproducible (ADR-0007, ADR-0012).
set(FETCHCONTENT_QUIET OFF)

# XML parser (MIT). Used by the ODS reader and writer.
FetchContent_Declare(pugixml
    GIT_REPOSITORY https://github.com/zeux/pugixml.git
    GIT_TAG        v1.15
    GIT_SHALLOW    TRUE)
set(PUGIXML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(pugixml)

# ZIP container (BSD-3-Clause). Used to read and write ODS packages.
FetchContent_Declare(libzip
    GIT_REPOSITORY https://github.com/nih-at/libzip.git
    GIT_TAG        v1.11.4
    GIT_SHALLOW    TRUE)
set(BUILD_DOC OFF CACHE BOOL "" FORCE)
set(BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BUILD_REGRESS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ENABLE_BZIP2 OFF CACHE BOOL "" FORCE)
set(ENABLE_LZMA OFF CACHE BOOL "" FORCE)
set(ENABLE_ZSTD OFF CACHE BOOL "" FORCE)
set(ENABLE_OPENSSL OFF CACHE BOOL "" FORCE)
set(ENABLE_GNUTLS OFF CACHE BOOL "" FORCE)
set(ENABLE_MBEDTLS OFF CACHE BOOL "" FORCE)
set(ENABLE_COMMONCRYPTO OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(libzip)

# Engine library: standard C++20, no Qt (ADR-0008, ADR-0018).
add_subdirectory(src/core)

# Qt Widgets interface and application (ADR-0003, ADR-0005). The UI uses the public engine API only (ADR-0018).
if(TABLEUR_BUILD_UI)
    if(NOT TABLEUR_QT_PREFIX AND NOT DEFINED ENV{TABLEUR_QT_PREFIX} AND NOT CMAKE_PREFIX_PATH)
        message(FATAL_ERROR "Set TABLEUR_QT_PREFIX to a Qt 6.5 or later install, or disable TABLEUR_BUILD_UI.")
    endif()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets PrintSupport Test)
    add_subdirectory(src/ui)
    add_subdirectory(src/app)
endif()

if(TABLEUR_BUILD_TESTS)
    enable_testing()
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.17.0
        GIT_SHALLOW    TRUE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
    add_subdirectory(tests/core)
    if(TABLEUR_BUILD_UI)
        add_subdirectory(tests/ui)
        # The UI must not include engine internals (ARCHITECTURE section 2).
        add_test(NAME ui_boundary
            COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
                    -P ${PROJECT_SOURCE_DIR}/tests/boundary/check_ui_boundary.cmake)
    endif()
endif()
