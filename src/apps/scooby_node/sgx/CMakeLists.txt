if(NOT SONIC_PLATFORM STREQUAL "sgx")
    return()
endif()

enable_language(C)

set(SCOOBY_NODE_SGX_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(SCOOBY_NODE_SGX_HOST_DIR ${SCOOBY_NODE_SGX_DIR}/host)
set(SCOOBY_NODE_SGX_ENCLAVE_DIR ${SCOOBY_NODE_SGX_DIR}/enclave)
set(SCOOBY_NODE_SGX_EDL ${SCOOBY_NODE_SGX_DIR}/scooby_node.edl)

sgx_sdk_get_setting(LIB_DIR SCOOBY_NODE_SGX_LIB_DIR)

sgx_sdk_generate_edl(
    NAME scooby_node
    EDL "${SCOOBY_NODE_SGX_EDL}"
    OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
    SEARCH_PATHS "${CMAKE_SOURCE_DIR}/src/sonic_sgxbridge/edl"
    OUT_TRUSTED_C SCOOBY_NODE_SGX_TRUSTED_C
    OUT_TRUSTED_H SCOOBY_NODE_SGX_TRUSTED_H
    OUT_UNTRUSTED_C SCOOBY_NODE_SGX_UNTRUSTED_C
    OUT_UNTRUSTED_H SCOOBY_NODE_SGX_UNTRUSTED_H
    OUT_DIR_VAR SCOOBY_NODE_SGX_GENERATED_DIR
    OUT_TARGET SCOOBY_NODE_SGX_EDL_TARGET
)

sgx_sdk_add_enclave(scooby_node_sgx_enclave
    SOURCES
        ${SCOOBY_NODE_SGX_ENCLAVE_DIR}/main.cpp
        ${SCOOBY_NODE_SGX_TRUSTED_C}
    HEADERS
        ${SCOOBY_NODE_SGX_TRUSTED_H}
    INCLUDE_DIRS
        ${SCOOBY_NODE_SGX_GENERATED_DIR}
        ${SCOOBY_NODE_SGX_ENCLAVE_DIR}
        ${SCOOBY_NODE_LOGIC_DIR}
        ${SCOOBY_NODE_COMMON_DIR}
    EDL_TARGET "${SCOOBY_NODE_SGX_EDL_TARGET}"
    CONFIG_TOML "${SCOOBY_NODE_SGX_ENCLAVE_DIR}/enclave.config.toml"
    VERSION_SCRIPT "${SCOOBY_NODE_SGX_ENCLAVE_DIR}/enclave.lds"
    OUTPUT_NAME "scooby_node_enclave"
    SIGNED_OUTPUT_VAR SCOOBY_NODE_SGX_SIGNED_ENCLAVE
    LINK_LIBS
        "${SCOOBY_NODE_SGX_LIB_DIR}/libsgx_pthread.a"
        scooby_node_logic
        sonic::sgxbridge.enclave
        sonic::util
        sonic::threads
)
sonic_target_set_platform(scooby_node_sgx_enclave sgx)
target_compile_definitions(scooby_node_sgx_enclave
    PRIVATE
        SN_SGX_ENCLAVE=1
)

sgx_sdk_add_host(scooby_node_sgx
    SOURCES
        ${SCOOBY_NODE_SGX_HOST_DIR}/main.cpp
        ${SCOOBY_NODE_SGX_UNTRUSTED_C}
    HEADERS
        ${SCOOBY_NODE_SGX_UNTRUSTED_H}
    INCLUDE_DIRS
        ${SCOOBY_NODE_SGX_GENERATED_DIR}
        ${SCOOBY_NODE_CLI_DIR}
        ${SCOOBY_NODE_COMMON_DIR}
    LINK_LIBS
        scooby_node_cli
        scooby_node_common
        sonic::sgxbridge.host
        sonic::util
        sonic::threads
    EDL_TARGET "${SCOOBY_NODE_SGX_EDL_TARGET}"
    SIGNED_ENCLAVE "${SCOOBY_NODE_SGX_SIGNED_ENCLAVE}"
    COPY_SIGNED
)
sonic_target_set_platform(scooby_node_sgx native)

sgx_sdk_get_sign_target(scooby_node_sgx_enclave SCOOBY_NODE_SGX_SIGN_TARGET)
sgx_sdk_get_runtime_signed_target(scooby_node_sgx_enclave SCOOBY_NODE_SGX_RUNTIME_SIGN_TARGET)
if(SCOOBY_NODE_SGX_RUNTIME_SIGN_TARGET)
    add_dependencies(scooby_node_sgx "${SCOOBY_NODE_SGX_RUNTIME_SIGN_TARGET}")
else()
    add_dependencies(scooby_node_sgx "${SCOOBY_NODE_SGX_SIGN_TARGET}")
endif()

sgx_sdk_get_setting(DEBUG_INT SCOOBY_NODE_SGX_ACTIVE_DEBUG_FLAG)

add_dependencies(scooby_node_sgx scooby_node_sgx_enclave)

target_compile_definitions(scooby_node_sgx
    PRIVATE
        SCOOBY_NODE_SGX_DEBUG_FLAG=${SCOOBY_NODE_SGX_ACTIVE_DEBUG_FLAG}
)
