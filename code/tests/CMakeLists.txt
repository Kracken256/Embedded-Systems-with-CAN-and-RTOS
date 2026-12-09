# Host tests for the header-only library. One executable per subject, so a
# failure names the invariant that broke.
#
# GLOB_RECURSE plus CONFIGURE_DEPENDS means a chapter author adds one file and
# the next build picks it up without editing this list. That is the interface
# that makes the parallel authoring wave collision-free.
function(add_cpp_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE embedded)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/test_*.cpp")

if(NOT TEST_SOURCES)
  message(FATAL_ERROR "no host tests found in ${CMAKE_CURRENT_SOURCE_DIR}")
endif()

foreach(source IN LISTS TEST_SOURCES)
  get_filename_component(test_name "${source}" NAME_WE)
  add_cpp_test("${test_name}")
endforeach()