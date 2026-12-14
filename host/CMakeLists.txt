# Host-only code: raw-socket helper, simulator publisher and tools.
add_library(midair_hostlib STATIC lib/rawsock.c)
target_include_directories(midair_hostlib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)

add_executable(inject tools/inject.c)
target_link_libraries(inject PRIVATE midair_hostlib midair_common)
add_executable(capture tools/capture.c)
target_link_libraries(capture PRIVATE midair_hostlib midair_common)

add_executable(svpub svpub/svpub.c)
target_link_libraries(svpub PRIVATE midair_hostlib midair_common)

add_executable(replay tools/replay.c)
target_link_libraries(replay PRIVATE midair_detect)

add_executable(soak tools/soak.c)
target_link_libraries(soak PRIVATE midair_detect m)
