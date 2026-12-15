# MIDAIR target code. Everything under common/ and detect/ is OS-free and also
# built on the host; daemons pick a QNX or POSIX transport at compile time.
add_library(midair_common STATIC
  common/ber.c common/sv.c common/goose.c common/crc32.c common/ipc.c common/shm.c common/rt.c common/bkr.c
  common/ethio.c common/gpio.c common/feconf.c common/mlog.c common/fault.c)
target_include_directories(midair_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common)
if(MIDAIR_FAULT_HOOKS)
  target_compile_definitions(midair_common PUBLIC MIDAIR_FAULT_HOOKS)
endif()

# Detection library: one set of object files for feederd (static), the host
# replay tool and the Python binding (shared). Position-independent so the
# same objects go into both.
add_library(midair_detect_obj OBJECT
  detect/dsp.c detect/oc.c detect/hif.c detect/break_far.c detect/break_single.c
  detect/feeder.c detect/features.c detect/settings.c detect/replay.c detect/farend.c)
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
target_include_directories(midair_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/detect)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "QNX")
  find_package(Threads REQUIRED)
  target_link_libraries(midair_common PUBLIC Threads::Threads)
else()
  target_link_libraries(midair_common PUBLIC socket slog2)
  # Hardwired trip output through the Pi's rpi_gpio resource manager. Its public
  # header (sys/rpi_gpio.h) is not redistributable, so it is taken from the
  # build machine: -DMIDAIR_RPI_GPIO_INCLUDE=<rpi-gpio>/resmgr/public
  set(MIDAIR_RPI_GPIO_INCLUDE "" CACHE PATH "directory holding sys/rpi_gpio.h")
  find_path(MIDAIR_RPI_GPIO_SYS sys/rpi_gpio.h HINTS ${MIDAIR_RPI_GPIO_INCLUDE} NO_CMAKE_FIND_ROOT_PATH)
  if(MIDAIR_RPI_GPIO_SYS)
    add_library(rpi_gpio_client STATIC ${PROJECT_SOURCE_DIR}/third_party/rpi-gpio-client/rpi_gpio.c)
    target_include_directories(rpi_gpio_client PUBLIC ${PROJECT_SOURCE_DIR}/third_party/rpi-gpio-client
                               ${MIDAIR_RPI_GPIO_SYS})
    target_compile_options(rpi_gpio_client PRIVATE -Wno-error)
    target_link_libraries(midair_common PUBLIC rpi_gpio_client)
    target_compile_definitions(midair_common PRIVATE MIDAIR_HAVE_RPI_GPIO)
  else()
    message(WARNING "sys/rpi_gpio.h not found: lockoutd builds WITHOUT the hardwired trip output. "
                    "Set MIDAIR_RPI_GPIO_INCLUDE.")
  endif()
endif()

# Daemons: each is a library (for the monolith build) plus a small main.
function(midair_daemon name)
  set_property(GLOBAL APPEND PROPERTY MIDAIR_MODULE_SOURCES ${ARGN})
  set_property(GLOBAL APPEND PROPERTY MIDAIR_MODULE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/${name})
  add_library(${name}_lib STATIC ${ARGN})
  target_include_directories(${name}_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/${name})
  target_link_libraries(${name}_lib PUBLIC midair_detect midair_common)
  add_executable(${name} ${name}/main.c)
  target_link_libraries(${name} PRIVATE ${name}_lib)
endfunction()

midair_daemon(samplerd samplerd/samplerd.c)
midair_daemon(feederd feederd/feederd.c)
midair_daemon(edged edged/edged.c)
midair_daemon(linecheck linecheck/linecheck.c)
midair_daemon(recorder recorder/recorder.c recorder/comtrade.c)
add_library(midair_lockcore STATIC lockoutd/lock_core.c lockoutd/lockfile.c)
target_include_directories(midair_lockcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lockoutd)
target_link_libraries(midair_lockcore PUBLIC midair_common)
midair_daemon(lockoutd lockoutd/lockoutd.c)
target_link_libraries(lockoutd_lib PUBLIC midair_lockcore)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
  target_link_libraries(lockoutd_lib PUBLIC secpol)
endif()

# Labeller inference: one object for the process and the host binding,
# compiled without fused multiply-add so every CPU gives the same bits.
add_library(midair_mlp_obj OBJECT labeller/mlp.c)
set_target_properties(midair_mlp_obj PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(midair_mlp_obj PRIVATE -ffp-contract=off)
target_include_directories(midair_mlp_obj PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/labeller)
midair_daemon(labeller labeller/labeller.c $<TARGET_OBJECTS:midair_mlp_obj>)
target_link_libraries(labeller_lib PUBLIC m)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "QNX")
  add_library(midair_mlp_shared SHARED $<TARGET_OBJECTS:midair_mlp_obj>)
  set_target_properties(midair_mlp_shared PROPERTIES OUTPUT_NAME mlabel)
  target_link_libraries(midair_mlp_shared PUBLIC m)
endif()

# Control-room HMI server (static files, WebSocket, crew close requests).
midair_daemon(crewd crewd/crewd.c crewd/cw_proto.c)

# Shell client for lockoutd (crew close, line-check result, status).
# The monolith build (ARCHITECTURE §4): the same module sources compiled into one
# process, one thread per module instance, for the isolation A/B. It is built
# beside the isolated daemons so both come from the same tree and settings.
if(MIDAIR_MONOLITH)
  get_property(mono_src GLOBAL PROPERTY MIDAIR_MODULE_SOURCES)
  get_property(mono_dirs GLOBAL PROPERTY MIDAIR_MODULE_DIRS)
  add_executable(midair_mono monolith/monolith.c ${mono_src})
  target_compile_definitions(midair_mono PRIVATE MIDAIR_MONOLITH)
  target_include_directories(midair_mono PRIVATE ${mono_dirs})
  target_link_libraries(midair_mono PRIVATE midair_lockcore midair_detect midair_common m)
  if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    target_sources(midair_mono PRIVATE common/bkr.c common/ipc.c)   # with MIDAIR_MONOLITH: see bkr.h
  endif()
endif()

add_executable(bkrctl tools/bkrctl.c)
target_link_libraries(bkrctl PRIVATE midair_common)

# Live status of one feeder from feederd's shared block.
add_executable(mdstat tools/mdstat.c)
target_link_libraries(mdstat PRIVATE midair_detect midair_common)

# Refusal-test helper: does this process get PATH open?
add_executable(tryopen tools/tryopen.c)
