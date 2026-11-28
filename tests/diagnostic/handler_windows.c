#include "qpc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Two AO tasks and one tick source. All durations below refer to kernel ticks. */
enum { START = Q_USER_SIG, POLL, ALARM, READ_REQ, ACK, STOP };
enum Test { FLASH_BLOCK, FLASH_POLL, BUS_DELAY, CONTROLLER_BUSY };
static enum Test test;
static const char *const names[]={"flash-block","flash-poll","bus-delay","controller-busy"};
static QActive device,reader;
static QEvt const start=QEVT_INITIALIZER(START),poll=QEVT_INITIALIZER(POLL),
    alarm_event=QEVT_INITIALIZER(ALARM),read_req=QEVT_INITIALIZER(READ_REQ),ack=QEVT_INITIALIZER(ACK);
static QTimeEvt stop_timer;
static QEvtPtr queues[2][12];
static StackType_t stacks[2][1024];
static volatile unsigned tick,done_tick,alarm_tick,response_tick,peak,timeout_tick;
static unsigned ms_ticks(unsigned ms){return (ms*ST_TICK_HZ+999)/1000;}
void vApplicationGetIdleTaskMemory(StaticTask_t **t,StackType_t **s,uint32_t *n){
    static StaticTask_t tcb;static StackType_t stack[256];*t=&tcb;*s=stack;*n=256;
}
void vApplicationTickHook(void){
    BaseType_t wake=pdFALSE;
    ++tick;
    QTIMEEVT_TICK_FROM_ISR(0,&wake,0);
    if(tick==3)QACTIVE_POST_FROM_ISR(&device,&start,&wake,0);
    if(tick==4){
        QACTIVE_POST_FROM_ISR(&device,&alarm_event,&wake,0);
        QACTIVE_POST_FROM_ISR(&device,&read_req,&wake,0);
    }
    if(test==FLASH_POLL && tick>=4 && tick<=3+ms_ticks(20))QACTIVE_POST_FROM_ISR(&device,&poll,&wake,0);
    unsigned depth=uxQueueMessagesWaitingFromISR(device.eQueue);
    if(depth>peak)peak=depth;
    if(tick==50){
        printf("test=%s tick_hz=%u flash_or_rtc_ticks=%u alarm_lag_ticks=%u request_lag_ticks=%u device_queue_peak=%u timer_1ms_ticks=%u\n",
          names[test],ST_TICK_HZ,done_tick-3,alarm_tick-4,response_tick-4,peak,timeout_tick-3);
        _Exit(done_tick && alarm_tick && response_tick && timeout_tick ? 0:2);
    }
}
static QState state(QActive *const me,QEvt const *const e){
    switch(e->sig){
    case START:
        QTimeEvt_armX(&stop_timer,ms_ticks(1),0);
        if(test==FLASH_BLOCK){while(tick<3+ms_ticks(20))vTaskDelay(1);}
        if(test==BUS_DELAY)vTaskDelay(ms_ticks(5));
        if(test==CONTROLLER_BUSY){while(tick<3+ms_ticks(30)){}}
        if(test!=FLASH_POLL)done_tick=tick;
        return Q_HANDLED();
    case POLL:
        if(!done_tick && tick>=3+ms_ticks(20))done_tick=tick;
        return Q_HANDLED();
    case ALARM:alarm_tick=tick;return Q_HANDLED();
    case READ_REQ:QACTIVE_POST(&reader,&ack,0);return Q_HANDLED();
    case ACK:response_tick=tick;return Q_HANDLED();
    case STOP:timeout_tick=tick;return Q_HANDLED();
    default:return Q_SUPER(&QHsm_top);
    }
}
static QState initial(QActive *const me,QEvt const *const e){(void)e;return Q_TRAN(&state);}
Q_NORETURN Q_onError(char const *const module,int_t const id){printf("fatal=%s:%d\n",module,id);_Exit(3);}
void QF_onStartup(void){}
void QF_onCleanup(void){}
int main(int argc,char **argv){
    if(argc!=2)return 1;
    unsigned i;for(i=0;i<Q_DIM(names);++i)if(!strcmp(names[i],argv[1]))break;
    if(i==Q_DIM(names))return 1;
    test=(enum Test)i;setvbuf(stdout,NULL,_IONBF,0);QF_init();
    QActive_ctor(&device,Q_STATE_CAST(&initial));QActive_ctor(&reader,Q_STATE_CAST(&initial));
    QTimeEvt_ctorX(&stop_timer,&reader,STOP,0);
    QActive_start(&device,1,queues[0],12,stacks[0],sizeof stacks[0],0);
    QActive_start(&reader,2,queues[1],12,stacks[1],sizeof stacks[1],0);
    QF_run();return 1;
}
