cmake_minimum_required(VERSION 3.20)
project(midair VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MIDAIR_MONOLITH "Also build midair_mono: every module as a thread of one process (isolation A/B)" ON)
# Fault-injection hooks for the fault campaign: on for host builds, off for
# QNX images unless asked for (-DMIDAIR_FAULT_HOOKS=ON builds an evaluation image).
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
  option(MIDAIR_FAULT_HOOKS "Compile the fault campaign's injection hooks" OFF)
else()
  option(MIDAIR_FAULT_HOOKS "Compile the fault campaign's injection hooks" ON)
endif()
option(MIDAIR_SANITIZE "Build host code with AddressSanitizer and UBSan" OFF)

if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
  set(MIDAIR_QNX ON)
  add_compile_definitions(_QNX_SOURCE)
else()
  set(MIDAIR_QNX OFF)
  add_compile_definitions(_POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
endif()

add_compile_options(-Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
if(MIDAIR_SANITIZE AND NOT MIDAIR_QNX)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

enable_testing()
add_subdirectory(qnx)
if(NOT MIDAIR_QNX)
  # Firmware decision logic, built for the host so the tests run the flashed code.
  add_library(midair_fwlogic_obj OBJECT firmware/station/st_logic.c firmware/farend/fe_logic.c
              firmware/farend/w5500.c)
  set_target_properties(midair_fwlogic_obj PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_include_directories(midair_fwlogic_obj PUBLIC firmware/station firmware/farend)
  add_library(midair_fwlogic STATIC $<TARGET_OBJECTS:midair_fwlogic_obj>)
  target_include_directories(midair_fwlogic PUBLIC firmware/station firmware/farend)
  add_library(midair_fwlogic_shared SHARED $<TARGET_OBJECTS:midair_fwlogic_obj>)
  set_target_properties(midair_fwlogic_shared PROPERTIES OUTPUT_NAME mdfw)
  add_subdirectory(host)
  add_subdirectory(tests/host)
endif()
