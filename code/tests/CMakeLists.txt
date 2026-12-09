# Host tests for the header-only library. One executable per subject, so a
# failure names the invariant that broke.
function(add_cpp_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE embedded)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

add_cpp_test(test_bits)
add_cpp_test(test_can_frame)
add_cpp_test(test_bit_timing)
add_cpp_test(test_scheduler)
add_cpp_test(test_dbc)
add_cpp_test(test_j1939_isotp)