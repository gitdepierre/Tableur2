# Application entry point. It only starts the main window.
add_executable(tableur main.cpp)
target_link_libraries(tableur PRIVATE tableur_ui)
target_compile_options(tableur PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang,GNU>:-Wall -Wextra -Wpedantic>)
