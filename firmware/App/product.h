#ifndef ST_PRODUCT_H
#define ST_PRODUCT_H
#include "bringup.h"
#include "rfid.h"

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
/* Input and reader workers submit copies; only the service owns session/SD. */
typedef struct {
    uint8_t kind; /* 1 PAUSE toggle, 2 CLOSE, 3 new UID */
    st_uid uid;
} st_product_event;
void st_product_inputs(void);
void st_product_radio(void);
void st_product_dispatch(const st_product_event *);
bool st_product_post(const st_product_event *);
#endif
