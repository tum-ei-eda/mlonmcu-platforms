if(CMAKE_BUILD_EARLY_EXPANSION)
    idf_component_register(REQUIRES esp_hw_support freertos)
    return()
endif()

if(NOT CONFIG_IDF_TARGET_ESP32P4)
    message(FATAL_ERROR "The ESP-IDF rvv_bench adapter currently supports only ESP32-P4")
endif()
if(CONFIG_RVV_BENCH_BENCHMARK STREQUAL "instructions_pie")
    if(NOT CONFIG_ESP32P4_SELECTS_REV_LESS_V3)
        message(FATAL_ERROR "instructions_pie targets PIE v1: select esp32p4.revision=1.3 (or another pre-v3 revision)")
    endif()
    set(BENCH_SOURCES "pie_bench.c" "pie_bench.S")
    set(BENCH_INCLUDES ".")
elseif(CONFIG_RVV_BENCH_BENCHMARK STREQUAL "instructions_scalar")
    set(BENCH_DIR "${CONFIG_RVV_BENCH_DIR}/instructions_scalar")
    if(NOT EXISTS "${BENCH_DIR}/bench.S")
        message(FATAL_ERROR "Missing rvv_bench sources: check mlif.src_dir")
    endif()
    set(BENCH_SOURCES "${BENCH_DIR}/bench.c" "${BENCH_DIR}/bench.S")
    set(BENCH_INCLUDES "${BENCH_DIR}" "${CONFIG_RVV_BENCH_DIR}/common")
else()
    message(FATAL_ERROR "Only instructions_scalar and instructions_pie are supported by the ESP-IDF rvv_bench adapter")
endif()
idf_component_register(
    SRCS "main.c" ${BENCH_SOURCES}
    INCLUDE_DIRS "." ${BENCH_INCLUDES}
    REQUIRES esp_hw_support freertos
)
# Benchmark helpers contain unused functions; keep ESP-IDF's other checks.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error=unused-function)
target_compile_definitions(${COMPONENT_LIB} PRIVATE READ_MCYCLE PRINTF_FLOAT_FIX)
