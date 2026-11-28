/* ShiftToken Lab 3: one foreground loop; USART RX and SysTick use interrupts. */
#include "main.h"
#include "board.h"
#ifdef ST_RTOS
#include "runtime.h"
#endif
int main(void)
{
    st_board_paint_stack();
    HAL_Init();
    st_board_init();
#ifdef ST_RTOS
    st_os_start(st_board_product());
#else
    st_product_init(st_board_product());
    for(;;)st_product_tick();
#endif
}
