#ifndef MLONMCU_RVV_BENCH_TARGET_H
#define MLONMCU_RVV_BENCH_TARGET_H
#include <stdint.h>
#include "esp_cpu.h"
static inline uint32_t target_cycles(void) {
    return esp_cpu_get_cycle_count();
}
#endif
