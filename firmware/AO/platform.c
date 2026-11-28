#include "events.h"
#include "measure.h"
#include "main.h"
#include "board.h"
#include "monotonic.h"
#include <string.h>
#define U(x) ((unsigned long)(x))
#ifdef ST_SPI_COMPARISON
static QF_MPOOL_EL(DataEvt) data_pool[10];
#define PANEL_QUEUE_ITEMS 16
#else
static QF_MPOOL_EL(DataEvt) data_pool[13];
#define PANEL_QUEUE_ITEMS 4
#endif
static QF_MPOOL_EL(LineEvt) line_pool[5];
static QF_MPOOL_EL(PrintEvt) print_pool[6];
static StackType_t spi_stack[210],uart_stack[ST_CONSOLE_STACK_WORDS],session_stack[300],panel_stack[160];
static QEvtPtr spi_q[12],uart_q[20],session_q[20],panel_q[PANEL_QUEUE_ITEMS];
static unsigned peaks[4];
#ifdef ST_SPI_COMPARISON
unsigned diag_sensor_qpeak(void){
#ifdef ST_SPI_MUTEX
    return peaks[3];
#else
    return peaks[0];
#endif
}
#endif
static st_clock_extension rt_clock;
static uint32_t ticks,switches,tick_start,tick_max,tx_drop;
static uint64_t tick_total;
static bool live;
void board_start_io(void);
void platform_tx_drop(void){taskENTER_CRITICAL();++tx_drop;taskEXIT_CRITICAL();}
uint64_t st_os_time(void){
    uint32_t mask=__get_PRIMASK();__disable_irq();
    uint64_t t=st_clock_extend(&rt_clock,board_us());
    if(!mask)__enable_irq();
    return t;
}
void st_os_switch(void *task){
    if(!live)return;
    unsigned id=task==Panel->thread?1:task==Bus->thread?2:task==Shift->thread?3:0;
    GPIOA->BSRR=(((~id&3u)<<10)<<16)|((id&3u)<<10);
    GPIOB->BSRR=task==Console->thread?GPIO_PIN_6:(uint32_t)GPIO_PIN_6<<16;
    ++switches;
}
void st_os_tick_enter(void){GPIOA->BSRR=GPIO_PIN_12;tick_start=board_us();}
void st_os_tick_exit(void){
    uint32_t dt=board_us()-tick_start;if(dt>tick_max)tick_max=dt;tick_total+=dt;++ticks;
    GPIOA->BSRR=(uint32_t)GPIO_PIN_12<<16;
}
void vApplicationTickHook(void){
    if(!live){live=true;board_start_io();}
    BaseType_t wake=pdFALSE;
#ifdef ST_SPI_COMPARISON
    if((ticks+1)%50==0){extern void diag_rf_release(void);diag_rf_release();}
#endif
    QTIMEEVT_TICK_FROM_ISR(0,&wake,0);
    QActive *a[]={Bus,Console,Shift,Panel};
    for(unsigned i=0;i<4;i++){
        unsigned used=uxQueueMessagesWaitingFromISR(a[i]->eQueue);
        if(used>peaks[i])peaks[i]=used;
    }
    portYIELD_FROM_ISR(wake);
}
uint32_t platform_busy(void){
    uint64_t t=st_os_time(),idle=ulTaskGetIdleRunTimeCounter();
    return t && idle<=t?(uint32_t)((t-idle)*100/t):0;
}
void metrics_lock(bool enter){if(enter){taskENTER_CRITICAL();}else{taskEXIT_CRITICAL();}}
uint32_t tx_losses(void){return tx_drop;}
static TaskStatus_t tasks[5];
static unsigned row,task_count,report_group;
void platform_stats(const char *cmd){
    unsigned group=!strcmp(cmd,"stats")?0:(!strcmp(cmd,"qstat")||!strcmp(cmd,"QSTAT"))?2:1;
    post_value(Console,DIAG_SIG,group,board_ms());
}
void platform_diag_begin(unsigned group){
    uint64_t total;task_count=uxTaskGetSystemState(tasks,5,&total);row=group==0?0:8;report_group=group;
}
bool platform_diag_line(void){
    if(report_group==2){
        print_line("QSTAT bus=%u uart=%u shift=%u panel=%u pool_min=%u,%u,%u sample_hz=%u tx_drop=%lu",
          peaks[0],peaks[1],peaks[2],peaks[3],QF_getPoolMin(1),QF_getPoolMin(2),QF_getPoolMin(3),ST_TICK_HZ,U(tx_drop));
        return false;
    }
    if(row<8){extern void metric_line(unsigned);metric_line(row);}
    else if(row<8+task_count){TaskStatus_t *t=&tasks[row-8];print_line("TASK name=%s priority=%lu runtime_hi=%lu runtime_lo=%lu free_min_words=%lu",
        t->pcTaskName,U(t->uxCurrentPriority),U(t->ulRunTimeCounter>>32),U(t->ulRunTimeCounter),U(t->usStackHighWaterMark));}
    else if(row==8+task_count){
        taskENTER_CRITICAL();uint64_t elapsed=tick_total;taskEXIT_CRITICAL();
        unsigned high=0;for(unsigned i=0;i<4;i++)if(peaks[i]>high)high=peaks[i];
        print_line("OS tick_hz=%u ticks=%lu tick_us_hi=%lu tick_us_lo=%lu tick_max_us=%lu switches=%lu heap_total=0 free=0 min_free=0 q_lost=%lu q_high=%u bus_wait_max=%lu tx_errors=%lu clk_back=%lu clk_max=%lu",
         ST_TICK_HZ,U(ticks),U(elapsed>>32),U(elapsed),U(tick_max),U(switches),U(platform_lost()),high,U(bus_wait_peak()),U(tx_drop),U(rt_clock.backsteps),U(rt_clock.back_max));
    }else if(row==9+task_count){
        print_line("QSTAT bus=%u uart=%u shift=%u panel=%u pool_min=%u,%u,%u sample_hz=%u tx_drop=%lu",
          peaks[0],peaks[1],peaks[2],peaks[3],QF_getPoolMin(1),QF_getPoolMin(2),QF_getPoolMin(3),ST_TICK_HZ,U(tx_drop));
    }else{
        print_line("MEM t_ms=%lu stack_peak=%lu heap=0 busy_pct=%lu rx_lost=%lu dropped=%lu",
          U(board_ms()),U(platform_stack()),U(platform_busy()),U(platform_lost()),U(tx_drop));return false;
    }
    ++row;return true;
}
Q_NORETURN Q_onError(char const * const module,int_t const id){
    static volatile struct {const char *module;int id;} reason;
    __disable_irq();reason.module=module;reason.id=id;(void)reason;
    /* A stopped scheduler cannot drain Console. Bound the crash-only UART hook. */
    const char *pieces[]={"FATAL reason=",module," task=",pcTaskGetName(NULL)," id="};
    for(unsigned k=0;k<5;++k)for(const char *s=pieces[k];*s;++s){
        for(unsigned n=0;n<16000 && !(USART2->ISR&USART_ISR_TXE_TXFNF);++n)__NOP();
        if(USART2->ISR&USART_ISR_TXE_TXFNF)USART2->TDR=(uint8_t)*s;
    }
    char digits[12];unsigned count=0,value=(unsigned)(id<0?-id:id);
    do{digits[count++]=(char)('0'+value%10);value/=10;}while(value);
    for(int n=(int)count-1;n>=-2;--n){
        for(unsigned i=0;i<16000 && !(USART2->ISR&USART_ISR_TXE_TXFNF);++i)__NOP();
        if(USART2->ISR&USART_ISR_TXE_TXFNF)USART2->TDR=n>=0?(uint8_t)digits[n]:n==-1?'\r':'\n';
    }
#if defined(ST_RESET_ON_ERROR)
    for(unsigned i=0;i<24000 && !(USART2->ISR&USART_ISR_TC);++i)__NOP();
    NVIC_SystemReset();
#endif
    for(;;)__NOP();
}
void st_os_assert(const char *file,unsigned line){Q_onError(file,(int)line);}
void st_os_hardfault(uint32_t *frame){(void)frame;Q_onError("HardFault",0);}
void vApplicationStackOverflowHook(TaskHandle_t t,char *name){(void)t;Q_onError(name,-1);}
void QF_onStartup(void){}
void QF_onCleanup(void){}
#define START(ao,name,prio,q,stack) do { QActive_setAttr(ao,TASK_NAME_ATTR,name); QActive_start(ao,prio,q,Q_DIM(q),stack,sizeof(stack),0); }while(0)
void shift_start(void){
    QF_init();
    QF_poolInit(data_pool,sizeof data_pool,sizeof(DataEvt));
    QF_poolInit(line_pool,sizeof line_pool,sizeof(LineEvt));
    QF_poolInit(print_pool,sizeof print_pool,sizeof(PrintEvt));
    bus_ctor();console_ctor();shift_ctor();panel_ctor();
    START(Bus,"SpiLedger",2,spi_q,spi_stack);
    START(Console,"Console",1,uart_q,uart_stack);
    START(Shift,"Shift",3,session_q,session_stack);
    START(Panel,"Panel",4,panel_q,panel_stack);
    print_line("BOOT product=ShiftToken lab=5 build=%s t_ms=%lu",ST_BUILD_ID,U(board_ms()));
    QF_run();
}

void vApplicationGetIdleTaskMemory(StaticTask_t **t,StackType_t **s,uint32_t *n){
    static StaticTask_t tcb;static StackType_t stack[configMINIMAL_STACK_SIZE];
    *t=&tcb;*s=stack;*n=configMINIMAL_STACK_SIZE;
}
