# SPDX-License-Identifier: Apache-2.0
#
# CMake build definition for the mrX embedded framework.
#
# Prerequisites before configuring / building:
#   - Required: 'mrX/mr_config.h' generated via 'python scripts kconfig',
#     provided either in-tree under include/ or out-of-tree via MRX_INCLUDE_DIRS
#     (do not rely on MRX_PORT_TARGET to supply mr_config.h).
#   - Optional: 'mrX/mr_hardgen.h' (htc) and an
#     installed platform port ('platform install', or set MRX_PLATFORM_DIR=""
#     when supplying a custom platform port from the application).
#   - Final executable (GNU ld): inject managed section rules into your linker
#     script via 'python scripts sections -i <script>.lds' (not required
#     for Keil MDK / armlink).
#
# Linking:
#   - Core library (OBJECT target to preserve custom linker sections):
#       target_link_libraries(app PRIVATE mrX::mrx)
#   - Unit tests (requires MRX_BUILD_TESTS=ON, MR_USE_TEST enabled in
#     mr_config.h, and any required generated test files). CMake OBJECT
#     libraries do not transitively propagate object files, so link BOTH:
#       target_link_libraries(test_app PRIVATE mrX::mrx mrX::test)

cmake_minimum_required(VERSION 3.20)

project(mrX LANGUAGES C)

# ==============================================================================
# Options
# ==============================================================================
# Preserve ordinary variables set by the parent, including empty overrides,
# on CMake 3.20 as well as on versions that support CMP0126.
if(NOT DEFINED MRX_PORT_TARGET)
    set(MRX_PORT_TARGET "" CACHE STRING
        "Optional INTERFACE target providing MCU SDK include dirs, defines, and flags")
endif()
if(NOT DEFINED MRX_PLATFORM_DIR)
    set(MRX_PLATFORM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform" CACHE PATH
        "Directory containing installed platform source files (.c); set empty to disable")
endif()
if(NOT DEFINED MRX_INCLUDE_DIRS)
    set(MRX_INCLUDE_DIRS "" CACHE STRING
        "Optional extra include directories (prepended before mrX/include)")
endif()
option(MRX_BUILD_TESTS
    "Define the mrX::test OBJECT library target (still requires MR_USE_TEST)" OFF)

# ==============================================================================
# Validation
# ==============================================================================
set(_mrx_platform_dir "")
if(NOT "${MRX_PLATFORM_DIR}" STREQUAL "")
    get_filename_component(_mrx_platform_dir "${MRX_PLATFORM_DIR}" ABSOLUTE
        BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    if(NOT EXISTS "${_mrx_platform_dir}" OR NOT IS_DIRECTORY "${_mrx_platform_dir}")
        message(FATAL_ERROR
            "[mrX] MRX_PLATFORM_DIR='${MRX_PLATFORM_DIR}' does not exist or is not a directory. "
            "Set MRX_PLATFORM_DIR=\"\" if your application provides its own platform port."
        )
    endif()
endif()

if(NOT "${MRX_PORT_TARGET}" STREQUAL "" AND NOT TARGET "${MRX_PORT_TARGET}")
    message(FATAL_ERROR "[mrX] MRX_PORT_TARGET='${MRX_PORT_TARGET}' is not a valid CMake target.")
endif()

set(_mrx_include_dirs "")
foreach(_dir IN LISTS MRX_INCLUDE_DIRS)
    get_filename_component(_dir_abs "${_dir}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    list(APPEND _mrx_include_dirs "${_dir_abs}")
endforeach()

set(_mrx_config_found FALSE)
foreach(_dir IN LISTS _mrx_include_dirs ITEMS "${CMAKE_CURRENT_SOURCE_DIR}/include")
    if(EXISTS "${_dir}/mrX/mr_config.h")
        set(_mrx_config_found TRUE)
        break()
    endif()
endforeach()
if(NOT _mrx_config_found)
    message(FATAL_ERROR
        "[mrX] Required header 'mrX/mr_config.h' was not found in MRX_INCLUDE_DIRS or include/. "
        "Generate it with 'python scripts kconfig' or pass its root include directory via MRX_INCLUDE_DIRS."
    )
endif()

# ==============================================================================
# Core Target (mrX::mrx)
# ==============================================================================
set(_mrx_source_dirs
    "${CMAKE_CURRENT_SOURCE_DIR}/kernel"
    "${CMAKE_CURRENT_SOURCE_DIR}/libc"
    "${CMAKE_CURRENT_SOURCE_DIR}/drivers"
    "${CMAKE_CURRENT_SOURCE_DIR}/fs"
)
if(NOT "${_mrx_platform_dir}" STREQUAL "")
    list(APPEND _mrx_source_dirs "${_mrx_platform_dir}")
endif()

set(_mrx_sources "")
foreach(_dir IN LISTS _mrx_source_dirs)
    file(GLOB_RECURSE _dir_sources CONFIGURE_DEPENDS "${_dir}/*.c")
    list(APPEND _mrx_sources ${_dir_sources})
endforeach()

add_library(mrx OBJECT ${_mrx_sources})
add_library(mrX::mrx ALIAS mrx)

target_compile_features(mrx PUBLIC c_std_11)
if(_mrx_include_dirs)
    target_include_directories(mrx BEFORE PUBLIC ${_mrx_include_dirs})
endif()
target_include_directories(mrx PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")

if(NOT "${MRX_PORT_TARGET}" STREQUAL "")
    target_link_libraries(mrx PUBLIC "${MRX_PORT_TARGET}")
endif()

# ==============================================================================
# Optional Unit Test Target (mrX::test)
# ==============================================================================
# Note: linking mrX::mrx here propagates usage requirements only; downstream
# executables must link both mrX::mrx and mrX::test.
if(MRX_BUILD_TESTS)
    file(GLOB_RECURSE _mrx_test_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/test/*.c"
    )
    add_library(mrx_test OBJECT ${_mrx_test_sources})
    add_library(mrX::test ALIAS mrx_test)
    target_link_libraries(mrx_test PUBLIC mrX::mrx)
endif()
