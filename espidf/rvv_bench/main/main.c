#include <stdio.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

int mlonmcu_init(void);
int mlonmcu_run(void);
int mlonmcu_check(void);
int mlonmcu_deinit(void);

void app_main(void) {
    printf("MLonMCU: START\n");
    printf("RVV bench: %s (cycles per instruction)\n", CONFIG_RVV_BENCH_BENCHMARK);
    int status = mlonmcu_init();
    if (status == 0) {
        status = mlonmcu_run();
    }
    if (status == 0) {
        status = mlonmcu_check();
    }
    int deinit_status = mlonmcu_deinit();
    if (status == 0) {
        status = deinit_status;
    }
    printf("MLONMCU EXIT: %d\n", status);
    printf("MLonMCU: STOP\n");
    fflush(stdout);
}
