# MIDAIR target code. Everything under common/ and detect/ is OS-free and also
# built on the host; daemons pick a QNX or POSIX transport at compile time.
add_library(midair_common INTERFACE)
target_include_directories(midair_common INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/common)
