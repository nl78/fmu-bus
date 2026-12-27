# fmu-bus: runtime of the FMI-LS-BUS Bus Simulation FMU.
#
# Build:  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
# Tests:  ctest --test-dir build
cmake_minimum_required(VERSION 3.16)
project(fmu_bus C)

set(CMAKE_C_STANDARD 11)          # static_assert of the LS-BUS headers
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(CTest)

option(FMU_BUS_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer (tests)" OFF)
option(FMU_BUS_FUZZ "Build the libFuzzer targets of tests/fuzz (clang)" OFF)
option(FMU_BUS_COVERAGE "Build with the coverage instrumentation of gcov (tests; report with gcovr)" OFF)

# fmu_bus_flags: compilation settings shared by the runtime and its tests.
add_library(fmu_bus_flags INTERFACE)
# The copied headers are not edited: their warnings are not ours.
target_include_directories(fmu_bus_flags SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include/fmi3
                                                          ${CMAKE_CURRENT_SOURCE_DIR}/include/ls-bus)
target_include_directories(fmu_bus_flags INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/runtime)
if(MSVC)
    target_compile_options(fmu_bus_flags INTERFACE /W4)
    target_compile_definitions(fmu_bus_flags INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(fmu_bus_flags INTERFACE -Wall -Wextra -Wpedantic)
    if(FMU_BUS_SANITIZE)
        target_compile_options(fmu_bus_flags INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(fmu_bus_flags INTERFACE -fsanitize=address,undefined)
    endif()
    if(FMU_BUS_COVERAGE)
        target_compile_options(fmu_bus_flags INTERFACE --coverage -O0)
        target_link_options(fmu_bus_flags INTERFACE --coverage)
    endif()
endif()

# -----------------------------------------------------------------------------
# fmu_bus: the shared library embedded in the generated FMUs. The generator
# renames it after the modelIdentifier of the FMU.
# -----------------------------------------------------------------------------
set(FMU_BUS_SOURCES
    runtime/bus.c           runtime/bus.h
    runtime/can_frame.c     runtime/can_frame.h
    runtime/config.c        runtime/config.h
    runtime/engine.c        runtime/engine.h
    runtime/engine_can.c
    runtime/engine_ethernet.c
    runtime/engine_flexray.c
    runtime/engine_ideal.c
    runtime/engine_lin.c
    runtime/fmi3.c
    runtime/logger.c        runtime/logger.h
    runtime/scheduler.c     runtime/scheduler.h
)

add_library(fmu_bus SHARED ${FMU_BUS_SOURCES})
target_link_libraries(fmu_bus PRIVATE fmu_bus_flags)
if(UNIX AND NOT APPLE)
    target_link_libraries(fmu_bus_flags INTERFACE m)     # ceil(), fabs()
endif()
set_target_properties(fmu_bus PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)

# Platform tuple of FMI 3.0 (§2.5.1.1): <arch>-<sys>.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _arch)
if(CMAKE_OSX_ARCHITECTURES)
    string(TOLOWER "${CMAKE_OSX_ARCHITECTURES}" _arch)
endif()
if(_arch MATCHES "^(arm64|aarch64)$")
    set(_arch aarch64)
elseif(_arch MATCHES "^(x86_64|amd64|x64)$")
    set(_arch x86_64)
elseif(_arch MATCHES "^(i[3-6]86|x86)$")
    set(_arch x86)
else()
    message(FATAL_ERROR "Unsupported architecture '${_arch}'.")
endif()
if(WIN32)
    set(_sys windows)
elseif(APPLE)
    set(_sys darwin)
else()
    set(_sys linux)
endif()
set(FMU_BUS_PLATFORM "${_arch}-${_sys}" CACHE STRING "FMI 3.0 platform tuple of the runtime")

# cmake --install <build dir>: the runtime is copied into the Python package, where the generator takes it, or into
# FMU_BUS_INSTALL_DIR/<platform>.
set(FMU_BUS_INSTALL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fmu_bus/resources" CACHE PATH
    "Directory of the runtimes by platform (default: the resources of the Python package)")
install(TARGETS fmu_bus
        LIBRARY DESTINATION ${FMU_BUS_INSTALL_DIR}/${FMU_BUS_PLATFORM}
        RUNTIME DESTINATION ${FMU_BUS_INSTALL_DIR}/${FMU_BUS_PLATFORM}
        ARCHIVE DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/import)    # import library of the DLL: not shipped

# -----------------------------------------------------------------------------
# Native tests: the sources of the runtime compiled again with the tests, so
# that the internal functions can be called (the shared library exports only
# the FMI API).
# -----------------------------------------------------------------------------
if(BUILD_TESTING)
    add_executable(fmu_bus_tests
        ${FMU_BUS_SOURCES}
        tests/unit/test.h
        tests/unit/test_main.c
        tests/unit/test_headers.c
        tests/unit/test_scheduler.c
        tests/unit/test_config.c
        tests/unit/test_bus.c
        tests/unit/test_can_frame.c
        tests/unit/test_can.c
        tests/unit/test_lin.c
        tests/unit/test_ethernet.c
        tests/unit/test_flexray.c
        tests/unit/test_robustness.c
        tests/unit/importer.c   tests/unit/importer.h
    )
    target_link_libraries(fmu_bus_tests PRIVATE fmu_bus_flags)
    target_compile_definitions(fmu_bus_tests PRIVATE
        TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/data"
        TEST_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}"
    )
    add_test(NAME fmu_bus_tests COMMAND fmu_bus_tests)

    # Fuzz targets (tests/fuzz): with FMU_BUS_FUZZ (clang), libFuzzer binaries; else, and in CTest, a driver of
    # random inputs of a fixed seed.
    foreach(_target config fmi)
        set(_sources ${FMU_BUS_SOURCES} tests/fuzz/fuzz_${_target}.c)
        add_executable(fuzz_${_target}_standalone ${_sources} tests/fuzz/standalone.c)
        target_link_libraries(fuzz_${_target}_standalone PRIVATE fmu_bus_flags)
        target_compile_definitions(fuzz_${_target}_standalone PRIVATE
            FUZZ_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/data")
        add_test(NAME fuzz_${_target} COMMAND fuzz_${_target}_standalone -runs 2000)
        if(FMU_BUS_FUZZ)
            add_executable(fuzz_${_target} ${_sources})
            target_link_libraries(fuzz_${_target} PRIVATE fmu_bus_flags)
            target_compile_options(fuzz_${_target} PRIVATE -fsanitize=fuzzer)
            target_link_options(fuzz_${_target} PRIVATE -fsanitize=fuzzer)
            target_compile_definitions(fuzz_${_target} PRIVATE
                FUZZ_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/data")
        endif()
    endforeach()
endif()
