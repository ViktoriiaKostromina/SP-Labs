#include "qpc.h"
#include "semphr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum {EV_START=Q_USER_SIG,EV_REQ,EV_DONE,EV_SPIN,EV_CHUNK,EV_TIMEOUT,EV_NOISE};
enum Mode {OWNER,MUTEX,BLOCK,RTC,SPLIT,STARVE,Q_STRICT,Q_MARGIN,P_STRICT,P_MARGIN};
static const char *const names[]={"owner","mutex","blocking","rtc","split","starve","queue-strict","queue-margin","pool-strict","pool-margin"};
static enum Mode mode;
typedef struct {QActive super;} Worker;
static Worker low,mid,high;
static QEvt const start=QEVT_INITIALIZER(EV_START),request=QEVT_INITIALIZER(EV_REQ),done=QEVT_INITIALIZER(EV_DONE),spin=QEVT_INITIALIZER(EV_SPIN),chunk=QEVT_INITIALIZER(EV_CHUNK),timeout=QEVT_INITIALIZER(EV_TIMEOUT),noise=QEVT_INITIALIZER(EV_NOISE);
static QF_MPOOL_EL(QEvt) pool[1];static QEvtPtr queue[3][4];
static StackType_t stacks[3][1024];static StaticSemaphore_t mutex_mem;static SemaphoreHandle_t mutex;
static volatile uint32_t now;
static uint32_t handled,missed,response_at,wanted,chunk_count,mid_runs,slow_runs,alarm_at;
static QEvt *retained;
static void finish(void){
    printf("mode=%s tick_hz=%u time_ticks=%u service_ticks=%u deadline_lag_ticks=%u accepted=%u lost=%u medium_runs=%u low_runs=%u\n",
        names[mode],ST_TICK_HZ,now,response_at?response_at-wanted:0,alarm_at?alarm_at-8:0,handled,missed,mid_runs,slow_runs);
    if(mode==Q_MARGIN && (handled!=3 || missed!=17))_Exit(4);
    if(mode==P_MARGIN && missed!=1)_Exit(5);
    if((mode==OWNER||mode==MUTEX||mode==BLOCK) && !response_at)_Exit(6);
    if((mode==RTC||mode==SPLIT) && !alarm_at)_Exit(7);
    _Exit(0);
}
Q_NORETURN Q_onError(char const * const module,int_t const id){
    printf("mode=%s Q_onError module=%s id=%d tick=%u\n",names[mode],module,id,now);
    bool valid=(mode==Q_STRICT && !strcmp(module,"qf_port") && id==630) ||
               (mode==P_STRICT && !strcmp(module,"qf_dyn"));
    _Exit(valid?0:3);
}
void vApplicationGetIdleTaskMemory(StaticTask_t **t,StackType_t **s,uint32_t *n){
    static StaticTask_t tcb;static StackType_t stack[256];*t=&tcb;*s=stack;*n=256;
}
void vApplicationTickHook(void){
    BaseType_t wake=pdFALSE;++now;
    if(now==3)QACTIVE_POST_FROM_ISR(&low.super,&start,&wake,0);
    if(now==6){
        wanted=now;
        if(mode<=BLOCK)QACTIVE_POST_FROM_ISR(&high.super,&request,&wake,0);
        if(mode==STARVE)QACTIVE_POST_FROM_ISR(&high.super,&spin,&wake,0);
        if(mode<=STARVE)QACTIVE_POST_FROM_ISR(&mid.super,&spin,&wake,0);
        if(mode==Q_STRICT || mode==Q_MARGIN){
            for(unsigned i=0;i<20;++i){
                if(mode==Q_STRICT)QACTIVE_POST_FROM_ISR(&low.super,&noise,&wake,0);
                else if(!QACTIVE_POST_X_FROM_ISR(&low.super,&noise,1,&wake,0))++missed;
            }
        }
        if(mode==P_MARGIN){
            Q_NEW_X_FROM_ISR(retained,QEvt,0,EV_NOISE);
            QEvt *other;Q_NEW_X_FROM_ISR(other,QEvt,0,EV_NOISE);
            if(!other && retained)++missed;
            if(retained)QF_gcFromISR(retained);
        }
    }
    if((mode==OWNER || mode==SPLIT) && now>3 && now<34 && uxQueueMessagesWaitingFromISR(low.super.eQueue)<2)QACTIVE_POST_FROM_ISR(&low.super,&chunk,&wake,0);
    if(now==8 && (mode==RTC || mode==SPLIT))
        QACTIVE_POST_FROM_ISR(&low.super,&timeout,&wake,0);
    if(now>=55)finish();
    /* The POSIX port calls the scheduler after returning from the tick hook. */
}
static QState running(Worker * const me,QEvt const * const e){
    switch(e->sig){
    case EV_START:
        if(mode==P_STRICT){retained=Q_NEW(QEvt,EV_NOISE);(void)Q_NEW(QEvt,EV_NOISE);}
        if(mode==OWNER||mode==SPLIT){QACTIVE_POST(&me->super,&chunk,0);}
        if(mode==MUTEX){xSemaphoreTake(mutex,portMAX_DELAY);vTaskDelay(20);xSemaphoreGive(mutex);}
        if(mode==BLOCK)vTaskDelay(20);
        if(mode==RTC){TickType_t until=xTaskGetTickCount()+30;while(xTaskGetTickCount()<until){}}
        return Q_HANDLED();
    case EV_CHUNK:
        ++slow_runs;
        ++chunk_count;
        return Q_HANDLED();
    case EV_REQ:
        if(me==&high){
            if(mode==MUTEX){xSemaphoreTake(mutex,portMAX_DELAY);xSemaphoreGive(mutex);response_at=now;}
            else QACTIVE_POST(&low.super,&request,0);
        }else QACTIVE_POST(&high.super,&done,0);
        return Q_HANDLED();
    case EV_DONE:response_at=now;return Q_HANDLED();
    case EV_TIMEOUT:alarm_at=now;return Q_HANDLED();
    case EV_SPIN:
        if(me==&mid)++mid_runs;
        if(now<25)QACTIVE_POST(&me->super,&spin,0);
        return Q_HANDLED();
    case EV_NOISE:++handled;return Q_HANDLED();
    default:return Q_SUPER(&QHsm_top);
    }
}
static QState initial(Worker * const me,QEvt const * const e){(void)e;return Q_TRAN(&running);}
void QF_onStartup(void){}
void QF_onCleanup(void){}
int main(int argc,char **argv){
    if(argc!=2)return 2;
    unsigned i;for(i=0;i<Q_DIM(names);++i)if(!strcmp(argv[1],names[i]))break;
    if(i==Q_DIM(names))return 2;
    mode=(enum Mode)i;setvbuf(stdout,NULL,_IONBF,0);QF_init();QF_poolInit(pool,sizeof pool,sizeof(QEvt));
    mutex=xSemaphoreCreateMutexStatic(&mutex_mem);
    Worker *a[]={&low,&mid,&high};const char *n[]={"Ledger","Load","Reader"};
    for(i=0;i<3;++i){QActive_ctor(&a[i]->super,Q_STATE_CAST(&initial));QActive_setAttr(&a[i]->super,TASK_NAME_ATTR,n[i]);QActive_start(&a[i]->super,i+1,queue[i],4,stacks[i],sizeof stacks[i],0);}
    QF_run();return 1;
}
