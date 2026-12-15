# Fails when a file under src/ui includes an engine internal (anything under src/core).
# The UI may include only the public engine headers under include/tableur/engine (ADR-0018).
#
# Run with: cmake -DSOURCE_DIR=<repository root> -P check_ui_boundary.cmake

if(NOT SOURCE_DIR)
    message(FATAL_ERROR "SOURCE_DIR is not set")
endif()

file(GLOB_RECURSE ui_files
    "${SOURCE_DIR}/src/ui/*.h"
    "${SOURCE_DIR}/src/ui/*.cpp")

set(violations "")
foreach(file IN LISTS ui_files)
    file(STRINGS "${file}" lines)
    foreach(line IN LISTS lines)
        # Matches #include "core/...", "../core/..." and "src/core/..." style paths.
        if(line MATCHES "#[ \t]*include[ \t]*[<\"][^>\"]*(^|/)core/")
            list(APPEND violations "${file}: ${line}")
        endif()
    endforeach()
endforeach()

list(LENGTH ui_files checked)
if(violations)
    string(REPLACE ";" "\n  " text "${violations}")
    message(FATAL_ERROR "The UI includes engine internals (ADR-0018):\n  ${text}")
endif()
message(STATUS "UI boundary OK: ${checked} files checked")
