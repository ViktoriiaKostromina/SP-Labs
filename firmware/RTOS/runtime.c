#include "runtime.h"
#include "board.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "periodic.h"
#include "monotonic.h"
#include <stdio.h>

static QueueHandle_t events;
static SemaphoreHandle_t bus,tx;
static TaskHandle_t input_task,rf_task,service_task;
static const st_product_port *port;
static st_clock_extension runtime_clock;
static volatile uint32_t queue_lost,queue_high,switches,ticks,tick_start,tick_max;
static uint64_t tick_total;
static uint32_t bus_wait_max;
static bool running;

uint64_t st_os_time(void)
{
    /* SysTick VAL remains the same microsecond method as the frozen baseline.
       Extend its modulo-2^32 output before the kernel accumulates runtimes. */
    uint32_t mask=__get_PRIMASK();__disable_irq();
    uint32_t now=port?port->micros():0;
    uint64_t result=st_clock_extend(&runtime_clock,now);
    if(!mask)__enable_irq();
    return result;
}
void st_os_switch(void *task)
{
    if(!running)return;
    unsigned id=task==input_task?1:task==rf_task?2:task==service_task?3:0;
    GPIOA->BSRR=(((~id&3u)<<10)<<16)|((id&3u)<<10);
    ++switches;
}
void st_os_tick_enter(void)
{
    GPIOA->BSRR=GPIO_PIN_12;
    tick_start=port?port->micros():0;
}
void st_os_tick_exit(void)
{
    uint32_t elapsed=port?port->micros()-tick_start:0;
    if(elapsed>tick_max)tick_max=elapsed;
    tick_total+=elapsed;++ticks;
    GPIOA->BSRR=(uint32_t)GPIO_PIN_12<<16;
}
static void fatal(const char *reason)
{
    __disable_irq();
    char message[100];
    int n=snprintf(message,sizeof message,"FATAL reason=%s t_ms=%lu\r\n",reason,(unsigned long)HAL_GetTick());
    /* No locks, heap, or RTOS API in a fatal path. */
    for(int i=0;i<n;++i){while(!(USART2->ISR&USART_ISR_TXE_TXFNF)){}USART2->TDR=(uint8_t)message[i];}
    for(;;){}
}
void st_os_assert(const char *file,unsigned line)
{
    (void)file;(void)line;
    char reason[48];
    snprintf(reason,sizeof reason,"assert_ra%lx_ipsr%lu",(unsigned long)__builtin_return_address(0),(unsigned long)__get_IPSR());
    fatal(reason);
}
void st_os_hardfault(uint32_t *frame)
{
    uint32_t sp=(uint32_t)frame,pc=0,lr=0;
    if(!(sp&3u) && sp>=0x20000000u && sp<=0x20002fe0u){pc=frame[6];lr=frame[5];}
    char reason[64];
    snprintf(reason,sizeof reason,"hardfault_pc%lx_sp%lx_lr%lx",(unsigned long)pc,(unsigned long)sp,(unsigned long)lr);
    fatal(reason);
}
void vApplicationStackOverflowHook(TaskHandle_t t,char *name){(void)t;(void)name;fatal("stack_overflow");}
void vApplicationMallocFailedHook(void){fatal("heap_exhausted");}
void st_os_bus(bool take)
{
    if(!running)return;
    if(take){
        uint32_t start=port->micros();
        configASSERT(xSemaphoreTake(bus,portMAX_DELAY)==pdTRUE);
        uint32_t wait=port->micros()-start;if(wait>bus_wait_max)bus_wait_max=wait;
    }
    else configASSERT(xSemaphoreGive(bus)==pdTRUE);
}
void st_os_log(bool take)
{
    if(!running)return;
    if(take){configASSERT(xSemaphoreTake(tx,portMAX_DELAY)==pdTRUE);}
    else configASSERT(xSemaphoreGive(tx)==pdTRUE);
}
bool st_product_post(const st_product_event *event)
{
    if(xQueueSend(events,event,0)!=pdTRUE){++queue_lost;return false;}
    uint32_t used=uxQueueMessagesWaiting(events);
    if(used>queue_high)queue_high=used;
    xTaskNotifyGive(service_task);
    return true;
}
void st_os_uart_isr(void)
{
    if(!running || !service_task)return;
    BaseType_t woken=pdFALSE;
    vTaskNotifyGiveFromISR(service_task,&woken);
    portYIELD_FROM_ISR(woken);
}
/* One vector owns both ticks. HAL advances first, at the actual quantum.
   No HAL call is made from the kernel ISR, and no blocking ISR is added. */
void vPortSetupTimerInterrupt(void)
{
    uwTickFreq=ST_TICK_HZ==100?HAL_TICK_FREQ_100HZ:HAL_TICK_FREQ_1KHZ;
    SysTick->LOAD=configCPU_CLOCK_HZ/configTICK_RATE_HZ-1;
    SysTick->VAL=0;
    SysTick->CTRL=SysTick_CTRL_CLKSOURCE_Msk|SysTick_CTRL_TICKINT_Msk|SysTick_CTRL_ENABLE_Msk;
}
static TickType_t period_ms(unsigned ms)
{
    return (ms*configTICK_RATE_HZ+999)/1000;
}
static void inputs(void *unused)
{
    (void)unused;TickType_t next=xTaskGetTickCount(),period=period_ms(5);
    for(;;){
        st_product_inputs();
        next=st_periodic_phase(next,xTaskGetTickCount(),period);
        vTaskDelayUntil(&next,period);
    }
}
static void radio(void *unused)
{
    (void)unused;TickType_t next=xTaskGetTickCount(),period=period_ms(50);
    for(;;){
        st_product_radio();
        next=st_periodic_phase(next,xTaskGetTickCount(),period);
        vTaskDelayUntil(&next,period);
    }
}
static void service(void *unused)
{
    (void)unused;st_product_event event;
    for(;;){
        /* At most one transition before servicing UART and one export sector.
           Session accounting and the journal have a single owner. */
        if(xQueueReceive(events,&event,0)==pdTRUE)st_product_dispatch(&event);
        st_product_tick();
        if(!uxQueueMessagesWaiting(events))ulTaskNotifyTake(pdTRUE,1);
    }
}
static TaskStatus_t statuses[8];
uint32_t st_os_busy(void)
{
    /* Constant-time snapshot. HWM scans are reserved for the final report. */
    taskENTER_CRITICAL();
    uint64_t total=st_os_time(),idle=ulTaskGetIdleRunTimeCounter();
    taskEXIT_CRITICAL();
    return total?(uint32_t)((total-idle)*100/total):0;
}
void st_os_report(void)
{
    char text[320];uint64_t total=0;
    UBaseType_t n=uxTaskGetSystemState(statuses,8,&total);
    for(unsigned i=0;i<n;++i){
        TaskStatus_t *s=&statuses[i];
        snprintf(text,sizeof text,"TASK name=%s priority=%lu runtime_hi=%lu runtime_lo=%lu free_min_words=%lu\r\n",
                 s->pcTaskName,(unsigned long)s->uxCurrentPriority,(unsigned long)(s->ulRunTimeCounter>>32),
                 (unsigned long)s->ulRunTimeCounter,
                 (unsigned long)s->usStackHighWaterMark);port->io->log(text);
    }
    taskENTER_CRITICAL();uint64_t tick_snapshot=tick_total;
    uint32_t back_n=runtime_clock.backsteps,back_max=runtime_clock.back_max;taskEXIT_CRITICAL();
    snprintf(text,sizeof text,"OS tick_hz=%u ticks=%lu tick_us_hi=%lu tick_us_lo=%lu tick_max_us=%lu switches=%lu heap_total=%u free=%u min_free=%u q_lost=%lu q_high=%lu bus_wait_max=%lu tx_errors=%lu clk_back=%lu clk_max=%lu\r\n",
             ST_TICK_HZ,(unsigned long)ticks,(unsigned long)(tick_snapshot>>32),(unsigned long)tick_snapshot,(unsigned long)tick_max,
             (unsigned long)switches,ST_OS_HEAP,(unsigned)xPortGetFreeHeapSize(),
             (unsigned)xPortGetMinimumEverFreeHeapSize(),(unsigned long)queue_lost,(unsigned long)queue_high,(unsigned long)bus_wait_max,(unsigned long)st_board_tx_errors(),(unsigned long)back_n,(unsigned long)back_max);
    port->io->log(text);
}
void st_os_start(const st_product_port *p)
{
    port=p;
    bus=xSemaphoreCreateMutex();tx=xSemaphoreCreateMutex();
    events=xQueueCreate(16,sizeof(st_product_event));
    configASSERT(bus && tx && events);
    if(ST_BENCH){st_os_bench_start();}
    else{
        st_product_init(port);
        configASSERT(xTaskCreate(inputs,"inputs",ST_INPUT_STACK,0,4,&input_task)==pdPASS);
        configASSERT(xTaskCreate(radio,"rfid",320,0,3,&rf_task)==pdPASS);
        configASSERT(xTaskCreate(service,"session",512,0,2,&service_task)==pdPASS);
    }
    running=true;
    vTaskStartScheduler();fatal("scheduler_returned");
}
