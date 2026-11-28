#ifndef ST_RUNTIME_H
#define ST_RUNTIME_H
#include "product.h"
void st_os_start(const st_product_port *);
void st_os_uart_isr(void);
void st_os_tick_enter(void);
void st_os_tick_exit(void);
void st_os_report(void);
uint32_t st_os_busy(void);
void st_os_bus(bool);
void st_os_log(bool);
void st_os_bench_start(void);
void st_os_bench_isr(void);
#endif
