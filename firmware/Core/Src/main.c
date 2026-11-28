#include "board.h"
#include "main.h"
void shift_start(void);
int main(void){
    st_board_paint_stack();HAL_Init();st_board_init();shift_start();
    for(;;){}
}
