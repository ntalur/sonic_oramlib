set(SCOOBY_NODE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(SCOOBY_NODE_COMMON_DIR ${SCOOBY_NODE_DIR}/common)
set(SCOOBY_NODE_LOGIC_DIR ${SCOOBY_NODE_DIR}/logic)
set(SCOOBY_NODE_CLI_DIR ${SCOOBY_NODE_DIR}/cli)
set(SCOOBY_NODE_NATIVE_DIR ${SCOOBY_NODE_DIR}/native)

if(NOT SONIC_BUILD_DISTRIBUTED)
    message(FATAL_ERROR "scooby_node requires SONIC_BUILD_DISTRIBUTED=ON")
endif()

if(NOT TARGET scooby_node_common)
    message(FATAL_ERROR "scooby_node_common target was not defined")
endif()

if(NOT TARGET scooby_omap)
    message(FATAL_ERROR "scooby_omap target was not defined")
endif()

add_library(scooby_node_logic INTERFACE)
target_include_directories(scooby_node_logic
    INTERFACE
        $<BUILD_INTERFACE:${SCOOBY_NODE_LOGIC_DIR}>
        $<BUILD_INTERFACE:${SCOOBY_NODE_COMMON_DIR}>
)
target_link_libraries(scooby_node_logic
    INTERFACE
        scooby_node_common
        scooby_omap
)

add_library(scooby_node_cli STATIC
    ${SCOOBY_NODE_CLI_DIR}/sonic/scooby_node/cli/parser.cpp
)
target_include_directories(scooby_node_cli
    PUBLIC
        $<BUILD_INTERFACE:${SCOOBY_NODE_CLI_DIR}>
        $<BUILD_INTERFACE:${SCOOBY_NODE_COMMON_DIR}>
)
target_link_libraries(scooby_node_cli
    PUBLIC
        scooby_node_common
        sonic::threads
        sonic::util
)

add_executable(scooby_node
    ${SCOOBY_NODE_NATIVE_DIR}/main.cpp
)
target_link_libraries(scooby_node
    PRIVATE
        scooby_node_logic
        scooby_node_cli
        sonic::sgxbridge.common
        sonic::sgxbridge.dist
        sonic::threads
        sonic::util
)
sonic_target_set_platform(scooby_node native)

if(SONIC_PLATFORM STREQUAL "sgx")
    add_subdirectory(sgx)
endif()
