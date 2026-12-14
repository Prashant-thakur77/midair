# MIDAIR target code. Everything under common/ and detect/ is OS-free and also
# built on the host; daemons pick a QNX or POSIX transport at compile time.
add_library(midair_common STATIC
  common/ber.c common/sv.c common/goose.c common/crc32.c)
target_include_directories(midair_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common)
