# Cross-compilation settings for a Cortex-M4F target.
#
# Usage:
#   cmake -S code -B code/build-arm \
#         -DCMAKE_TOOLCHAIN_FILE=code/toolchains/cortex-m4f.cmake
#
# The library is header-only. This toolchain exists so a chapter's listing can
# be compiled for the target when a real linker script and startup file are
# supplied by the chapter's lab; the host tests are skipped in this mode.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_CXX_COMPILER arm-none-eabi-g++)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)

# Do not try to link an executable during compiler detection: a bare-metal
# target has no default startup code or linker script.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_CXX_FLAGS_INIT
    "-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard")
set(CMAKE_C_FLAGS_INIT
    "-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard")
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "-specs=nano.specs -specs=nosys.specs -Wl,--gc-sections")