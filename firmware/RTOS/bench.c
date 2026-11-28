#include "runtime.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "queue.h"
#include "main.h"
#include "board.h"
#include <stdio.h>

static TaskHandle_t control_task,high_task,low_task,medium_task;
static SemaphoreHandle_t resource;
static QueueHandle_t burst;
static volatile unsigned phase,irq_count,lower_runs;
static volatile bool lower_probe;
static volatile uint32_t origin,result,medium_end;
static uint32_t ping[32],irq[32],inherited[32],binary[32];
static uint32_t now(void){return st_board_product()->micros();}
static void line(const char *kind,unsigned n,uint32_t value)
{
    char text[120];snprintf(text,sizeof text,"BENCH kind=%s n=%u us=%lu\r\n",kind,n,(unsigned long)value);
    st_board_platform()->log(text);
}
static void spin(uint32_t us){uint32_t start=now();while(now()-start<us){__asm volatile("nop");}}
static void high(void *unused)
{
    (void)unused;
    for(;;){
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        uint32_t reacted=now();
        GPIOB->BSRR=((uint32_t)(GPIO_PIN_6|GPIO_PIN_7))<<16;
        if(phase==3){xSemaphoreTake(resource,portMAX_DELAY);reacted=now();xSemaphoreGive(resource);}
        if(phase==4){spin(100000);reacted=now();}
        result=reacted-origin;
        xTaskNotifyGive(control_task);
    }
}
static void low(void *unused)
{
    (void)unused;
    for(;;){
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        if(lower_probe){
            while(lower_probe){++lower_runs;vTaskDelay(1);}
            continue;
        }
        xSemaphoreTake(resource,portMAX_DELAY);
        xTaskNotifyGive(control_task);
        spin(5000);xSemaphoreGive(resource);
    }
}
static void medium(void *unused)
{
    (void)unused;
    for(;;){ulTaskNotifyTake(pdTRUE,portMAX_DELAY);while((int32_t)(now()-medium_end)<0){__asm volatile("nop");}}
}
void st_os_bench_isr(void)
{
    if(ST_BENCH!=1 || phase!=2 || ++irq_count%20)return;
    GPIOB->BSRR=GPIO_PIN_7;origin=now();
    BaseType_t woken=pdFALSE;vTaskNotifyGiveFromISR(high_task,&woken);portYIELD_FROM_ISR(woken);
}
static uint32_t idle_time(void)
{
    TaskStatus_t states[8];uint64_t total;
    unsigned n=uxTaskGetSystemState(states,8,&total);
    for(unsigned i=0;i<n;++i)if(states[i].uxCurrentPriority==0)return (uint32_t)states[i].ulRunTimeCounter;
    return 0;
}
static void control(void *unused)
{
    (void)unused;vTaskDelay(pdMS_TO_TICKS(100));
    phase=1;
    for(unsigned i=0;i<32;++i){
        GPIOB->BSRR=GPIO_PIN_6;origin=now();xTaskNotifyGive(high_task);
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);ping[i]=result;vTaskDelay(1);
    }
    phase=2;irq_count=0;
    for(unsigned i=0;i<32;++i){ulTaskNotifyTake(pdTRUE,portMAX_DELAY);irq[i]=result;}
    phase=0;
    for(unsigned variant=0;variant<2;++variant){
        extern SemaphoreHandle_t st_bench_mutex,st_bench_binary;
        resource=variant?st_bench_binary:st_bench_mutex;
        phase=3;
        for(unsigned i=0;i<32;++i){
            xTaskNotifyGive(low_task);ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            medium_end=now()+30000;xTaskNotifyGive(medium_task);
            origin=now();xTaskNotifyGive(high_task);
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            (variant?binary:inherited)[i]=result;
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
    phase=0;lower_probe=true;xTaskNotifyGive(low_task);vTaskDelay(pdMS_TO_TICKS(10));
    unsigned before=lower_runs;uint32_t idle_before=idle_time();
    phase=4;origin=now();xTaskNotifyGive(high_task);ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
    unsigned after=lower_runs;uint32_t idle_after=idle_time();lower_probe=false;phase=0;
    line("starve_lower_before",0,before);line("starve_lower_after",0,after);
    line("starve_idle_before",0,idle_before);line("starve_idle_after",0,idle_after);
    unsigned lost=0,sent=0,received=0,value=0;
    for(unsigned i=0;i<100;++i){if(xQueueSend(burst,&i,0)==pdTRUE)++sent;else ++lost;}
    while(xQueueReceive(burst,&value,0)==pdTRUE)++received;
    line("queue_sent",0,sent);line("queue_lost",0,lost);line("queue_received",0,received);
    for(unsigned i=0;i<32;++i){line("notify",i,ping[i]);line("isr_task",i,irq[i]);line("mutex",i,inherited[i]);line("binary",i,binary[i]);}
    st_os_report();st_board_platform()->log("BENCH result=complete\r\n");vTaskSuspend(NULL);
}
SemaphoreHandle_t st_bench_mutex,st_bench_binary;
__attribute__((noinline)) static void stack_pressure(void)
{
    volatile uint8_t bytes[400];
    for(unsigned i=0;i<sizeof bytes;++i)bytes[i]=(uint8_t)i;
    __asm volatile("" :: "r"(bytes) : "memory");
    vTaskDelay(1);
    line("unchecked_stack_survived",0,bytes[3]);
}
static void small_stack(void *unused)
{
    (void)unused;vTaskDelay(1);stack_pressure();st_os_report();
    st_board_platform()->log("BENCH result=complete\r\n");vTaskSuspend(NULL);
}
void st_os_bench_start(void)
{
    st_board_platform()->log("BENCH product=ShiftToken lab=4 start=1\r\n");
    if(ST_BENCH==2 || ST_BENCH==3 || ST_BENCH==4){
        configASSERT(xTaskCreate(small_stack,"small",ST_BENCH==4?512:96,0,4,0)==pdPASS);return;
    }
    st_bench_mutex=xSemaphoreCreateMutex();
    st_bench_binary=xSemaphoreCreateBinary();xSemaphoreGive(st_bench_binary);
    burst=xQueueCreate(4,sizeof(unsigned));
    configASSERT(st_bench_mutex && st_bench_binary && burst);
    configASSERT(xTaskCreate(control,"control",512,0,4,&control_task)==pdPASS);
    configASSERT(xTaskCreate(high,"high",160,0,5,&high_task)==pdPASS);
    configASSERT(xTaskCreate(medium,"medium",128,0,3,&medium_task)==pdPASS);
    configASSERT(xTaskCreate(low,"low",160,0,1,&low_task)==pdPASS);
}
