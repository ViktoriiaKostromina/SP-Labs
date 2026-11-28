#ifndef ST_PRODUCT_H
#define ST_PRODUCT_H
#include "bringup.h"

typedef struct {
    const st_platform *io;
    uint32_t (*micros)(void);
    uint32_t (*rx_end_us)(void);
    void (*rx_flush)(void);
    uint32_t (*stack_used)(void);
    uint32_t (*heap_used)(void);
    void (*reaction)(bool);
} st_product_port;

void st_product_init(const st_product_port *port);
void st_product_tick(void);
#endif
