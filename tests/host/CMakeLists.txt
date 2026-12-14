# Host unit tests: one executable per test file, registered with ctest.
function(midair_test name)
  add_executable(${name} ${name}.c)
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${name} PRIVATE ${ARGN} m)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

midair_test(test_timeutil midair_common)
midair_test(test_codec midair_common)
add_test(NAME qnx_apicheck COMMAND ${CMAKE_SOURCE_DIR}/scripts/qnx-apicheck.sh)
midair_test(test_detect midair_detect)
