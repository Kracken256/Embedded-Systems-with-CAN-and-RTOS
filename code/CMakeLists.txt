cmake_minimum_required(VERSION 3.20)

project(embedded_can_rtos LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Header-only library: the chapters include these headers, and the host tests
# compile them with the warning set the book promises. -Werror makes the
# verification target a gate, not a report.
add_library(embedded INTERFACE)
target_include_directories(embedded INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(embedded INTERFACE cxx_std_20)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(embedded INTERFACE
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wsign-conversion
    -Wshadow
    -Wundef
    -Werror
    -fno-exceptions
    -fno-rtti)
endif()

if(CMAKE_CROSSCOMPILING)
  message(STATUS "Cross build: headers only; host tests are skipped")
else()
  include(CTest)
  if(BUILD_TESTING)
    add_subdirectory(tests)
  endif()
endif()