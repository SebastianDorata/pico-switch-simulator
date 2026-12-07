# Pico Switch Simulator
#
# One project, two platforms, chosen with -DSWITCHSIM_PLATFORM=...
#   pico (default)  firmware for the Raspberry Pi Pico 2  -> build/pico/switchsim.uf2
#   host            native program + unit tests (CTest)   -> build/host/switchsim_host
#
# Every source file is listed explicitly (no globbing) so that contributors
# only ever edit file CONTENTS, never this file.

cmake_minimum_required(VERSION 3.13...3.27)

set(SWITCHSIM_PLATFORM "pico" CACHE STRING "Target platform: pico or host")
set_property(CACHE SWITCHSIM_PLATFORM PROPERTY STRINGS pico host)
if(NOT SWITCHSIM_PLATFORM STREQUAL "pico" AND NOT SWITCHSIM_PLATFORM STREQUAL "host")
    message(FATAL_ERROR "SWITCHSIM_PLATFORM must be 'pico' or 'host'")
endif()

# ---------------------------------------------------------------------------
# Pico setup. All of this must happen BEFORE project(): the SDK import picks
# the cross-compiler toolchain at that point.
# ---------------------------------------------------------------------------
if(SWITCHSIM_PLATFORM STREQUAL "pico")
    # Raspberry Pi Pico 2 (RP2350, non-W) unless the caller says otherwise.
    if(NOT PICO_BOARD)
        set(PICO_BOARD pico2)
    endif()

    # Default SDK location: a sibling checkout ../pico-dev/pico-sdk.
    if(NOT PICO_SDK_PATH AND NOT DEFINED ENV{PICO_SDK_PATH}
       AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/../pico-dev/pico-sdk")
        set(PICO_SDK_PATH "${CMAKE_CURRENT_LIST_DIR}/../pico-dev/pico-sdk")
    endif()

    # Default ARM toolchain location. The SDK reads PICO_TOOLCHAIN_PATH
    # (cmake variable or environment) in cmake/pico_pre_load_toolchain.cmake and
    # looks for <path>/bin/*gcc*.
    set(_switchsim_toolchain
        "${CMAKE_CURRENT_LIST_DIR}/../pico-dev/arm-gnu-toolchain-15.2.rel1-darwin-arm64-arm-none-eabi")
    if(NOT PICO_TOOLCHAIN_PATH AND NOT DEFINED ENV{PICO_TOOLCHAIN_PATH}
       AND EXISTS "${_switchsim_toolchain}")
        set(PICO_TOOLCHAIN_PATH "${_switchsim_toolchain}")
    endif()

    include(pico_sdk_import.cmake)
endif()

# The Pico SDK also contains C++ and assembly sources, so those languages must
# be enabled for the pico build (the host build is C only).
if(SWITCHSIM_PLATFORM STREQUAL "pico")
    project(switchsim C CXX ASM)
else()
    project(switchsim C)
endif()

if(SWITCHSIM_PLATFORM STREQUAL "pico")
    pico_sdk_init()
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
# Strict ISO C11 for the host build. Not for pico: SDK sources use the GNU
# 'asm' keyword, which strict mode removes.
if(SWITCHSIM_PLATFORM STREQUAL "host")
    set(CMAKE_C_EXTENSIONS OFF)
endif()

# Warnings on OUR targets only (applied per target below, never globally, so
# SDK code is not affected).
set(SWITCHSIM_WARNINGS -Wall -Wextra)

# ---------------------------------------------------------------------------
# Portable sources: everything that is the same on both platforms.
# ---------------------------------------------------------------------------
add_library(switchsim_core STATIC
    src/net/mac_addr.c
    src/net/ipv4_addr.c
    src/net/frame.c
    src/device/device.c
    src/l2/mac_table.c
    src/l2/vlan.c
    src/l2/switch_core.c
    src/l3/arp_cache.c
    src/l3/router.c
    src/sim/host.c
    src/sim/netsim.c
    src/ui/trace.c
    src/ui/console.c
)
target_include_directories(switchsim_core PUBLIC include)
target_compile_options(switchsim_core PRIVATE ${SWITCHSIM_WARNINGS})

if(SWITCHSIM_PLATFORM STREQUAL "pico")
    add_executable(switchsim
        src/main.c
        src/hal/platform_pico.c
        src/hal/port_hal_pico.c
    )
    target_link_libraries(switchsim PRIVATE switchsim_core pico_stdlib hardware_adc)
    target_compile_options(switchsim PRIVATE ${SWITCHSIM_WARNINGS})

    # Serial over USB (the terminal), not over the UART pins.
    pico_enable_stdio_usb(switchsim 1)
    pico_enable_stdio_uart(switchsim 0)

    pico_add_extra_outputs(switchsim)   # .uf2, .bin, .hex, .dis
else()
    add_executable(switchsim_host
        src/main.c
        src/hal/platform_host.c
        src/hal/port_hal_host.c
    )
    target_link_libraries(switchsim_host PRIVATE switchsim_core)
    target_compile_options(switchsim_host PRIVATE ${SWITCHSIM_WARNINGS})

    # -----------------------------------------------------------------------
    # Unit tests: one executable per tests/test_*.c, registered with CTest.
    # Each links the portable core plus the host platform + host port HAL.
    # -----------------------------------------------------------------------
    enable_testing()
    set(SWITCHSIM_TESTS
        test_net
        test_device
        test_mac_table
        test_vlan
        test_switch_core
        test_l3
        test_netsim
        test_port_hal
        test_console
    )
    foreach(t IN LISTS SWITCHSIM_TESTS)
        add_executable(${t}
            tests/${t}.c
            src/hal/platform_host.c
            src/hal/port_hal_host.c
        )
        target_link_libraries(${t} PRIVATE switchsim_core)
        target_include_directories(${t} PRIVATE tests)
        target_compile_options(${t} PRIVATE ${SWITCHSIM_WARNINGS})
        add_test(NAME ${t} COMMAND ${t})
    endforeach()

    # End-to-end: pipe a script of console commands into the real program and
    # check the transcript (see tests/run_e2e.sh for what is looked for).
    add_test(NAME e2e_session
        COMMAND sh ${CMAKE_CURRENT_LIST_DIR}/tests/run_e2e.sh
                $<TARGET_FILE:switchsim_host>
                ${CMAKE_CURRENT_LIST_DIR}/tests/e2e_session.txt)
    add_test(NAME e2e_prompts
        COMMAND sh ${CMAKE_CURRENT_LIST_DIR}/tests/run_e2e.sh
                $<TARGET_FILE:switchsim_host>
                ${CMAKE_CURRENT_LIST_DIR}/tests/e2e_prompts.txt)
endif()
