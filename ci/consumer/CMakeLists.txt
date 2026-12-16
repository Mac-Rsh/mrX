cmake_minimum_required(VERSION 3.20)
project(mrx_external_consumer LANGUAGES C)

if (NOT DEFINED MRX_SOURCE_DIR OR "${MRX_SOURCE_DIR}" STREQUAL "")
    message(FATAL_ERROR "MRX_SOURCE_DIR must point to the mrX repository root")
endif ()
if (NOT DEFINED MRX_GENERATED_DIR OR "${MRX_GENERATED_DIR}" STREQUAL "")
    message(FATAL_ERROR "MRX_GENERATED_DIR must point to the generated artifacts directory")
endif ()

add_library(consumer_port INTERFACE)
target_compile_definitions(consumer_port INTERFACE MRX_EXTERNAL_PORT_OK=1)

set(MRX_PORT_TARGET "consumer_port")
set(MRX_PLATFORM_DIR "")
set(MRX_INCLUDE_DIRS "${MRX_GENERATED_DIR}/include")
set(MRX_BUILD_TESTS OFF)

add_subdirectory("${MRX_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/mrX_build")

add_executable(consumer_app
        main.c
        port.c
)
target_link_libraries(consumer_app PRIVATE mrX::mrx)
target_compile_options(consumer_app PRIVATE -Wall -Wextra -Werror)

if (DEFINED MRX_LINKER_SCRIPT AND NOT "${MRX_LINKER_SCRIPT}" STREQUAL "")
    target_link_options(consumer_app PRIVATE "-T" "${MRX_LINKER_SCRIPT}")
    set_target_properties(consumer_app PROPERTIES LINK_DEPENDS "${MRX_LINKER_SCRIPT}")
endif ()

add_custom_target(consumer_startup
        COMMAND "$<TARGET_FILE:consumer_app>"
        DEPENDS consumer_app
        USES_TERMINAL
        VERBATIM
)
