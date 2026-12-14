# MIDAIR target code. Everything under common/ and detect/ is OS-free and also
# built on the host; daemons pick a QNX or POSIX transport at compile time.
add_library(midair_common STATIC
  common/ber.c common/sv.c common/goose.c common/crc32.c)
target_include_directories(midair_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common)

# Detection library: one set of object files for feederd (static), the host
# replay tool and the Python binding (shared). Position-independent so the
# same objects go into both.
add_library(midair_detect_obj OBJECT
  detect/dsp.c detect/oc.c detect/hif.c detect/break_far.c detect/break_single.c
  detect/feeder.c detect/features.c detect/settings.c detect/replay.c)
set_target_properties(midair_detect_obj PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(midair_detect_obj PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/detect)
add_library(midair_detect STATIC $<TARGET_OBJECTS:midair_detect_obj>)
target_include_directories(midair_detect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/detect)
target_link_libraries(midair_detect PUBLIC m)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "QNX")
  add_library(midair_detect_shared SHARED $<TARGET_OBJECTS:midair_detect_obj>)
  set_target_properties(midair_detect_shared PROPERTIES OUTPUT_NAME mdetect)
  target_link_libraries(midair_detect_shared PUBLIC m)
endif()
