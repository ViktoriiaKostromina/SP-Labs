#ifndef ST_BOARD_H
#define ST_BOARD_H
#include "bringup.h"
#include "product.h"
void st_board_init(void);
const st_platform *st_board_platform(void);
const st_product_port *st_board_product(void);
void st_board_paint_stack(void);
#endif
