#include "events.h"
#include "measure.h"
#include <string.h>
typedef enum {BOOT_SD,SCAN,WRITE,VERIFY,EXPORT,INIT_RF,POLL_RF} Work;
typedef struct {
    QActive super; QTimeEvt poll,retry;
    media_io io; uint8_t sector[512]; st_token_gate gate;
    st_entry last,append; uint32_t requested_us;uint32_t begin_us;uint32_t seq,read_seq,crc,radio_retry,sd_retry,request;
    bool scan,save,read,radio; Work work;
} BusOwner;
static BusOwner owner;
#if defined(ST_SPI_COMPARISON)
#include "semphr.h"
static uint32_t release_at,rf_max_wait,rf_missed,rf_samples,rf_last,rf_max_jitter;
static bool release_pending;
void diag_rf_release(void){
    if(release_pending)++rf_missed;
    else{release_at=board_us();release_pending=true;}
}
static void diag_rf_start(void){
    taskENTER_CRITICAL();
    uint32_t now=board_us();
    if(release_pending){
        uint32_t wait=now-release_at;
        if(wait>rf_max_wait)rf_max_wait=wait;
        release_pending=false;
        if(rf_samples){
            uint32_t gap=now-rf_last;
            uint32_t jitter=gap>=50000?gap-50000:50000-gap;
            if(jitter>rf_max_jitter)rf_max_jitter=jitter;
        }
        rf_last=now;++rf_samples;
    }
    taskEXIT_CRITICAL();
}
void diag_rf_log(void){
    extern unsigned diag_sensor_qpeak(void);
    print_line("RFWAIT t_ms=%lu n=%lu max_us=%lu missed=%lu jitter_us=%lu q_peak=%u",
        (unsigned long)board_ms(),(unsigned long)rf_samples,(unsigned long)rf_max_wait,
        (unsigned long)rf_missed,(unsigned long)rf_max_jitter,diag_sensor_qpeak());
}
#endif
#ifdef ST_SPI_MUTEX
static StaticSemaphore_t lock_storage;
static SemaphoreHandle_t spi_lock;
void diag_direct_rfid(void){
    if((int32_t)(board_ms()-owner.radio_retry)<0)return;
    if(xSemaphoreTake(spi_lock,portMAX_DELAY)!=pdTRUE)Q_onError("diag-spi",1);
    diag_rf_start();
    media_op op=owner.io.rf_ready?RADIO_POLL:RADIO_INIT;
    uint32_t start=board_us();
    media_begin(&owner.io,op,0,NULL);
    /* Deliberately blocking comparison only: this AO directly owns SPI
       while the other client holds the same mutex through SD read-back. */
    while(media_step(&owner.io)==IO_WAIT){}
    st_result error=owner.io.error;
    if(op==RADIO_POLL){
        measured(M_RFID,start,board_us()-start,50000);
        if(st_token_step(&owner.gate,error,&owner.io.uid)){
            DataEvt *d=data_event(CARD_SIG);d->entry.uid=owner.io.uid;d->time=board_ms();
            QACTIVE_POST(Shift,&d->super,Panel);
        }
    }
    if(error!=ST_NO_CARD && error!=ST_OK){
        owner.io.rf_ready=false;owner.radio_retry=board_ms()+1000;
        post_value(Shift,RF_STATE_SIG,error,board_ms());
    }else if(op==RADIO_INIT)post_value(Shift,RF_STATE_SIG,ST_OK,board_ms());
    if(xSemaphoreGive(spi_lock)!=pdTRUE)Q_onError("diag-spi",3);
}
#endif
static uint32_t wait_peak;
uint32_t bus_wait_peak(void){return wait_peak;}
QActive *const Bus=&owner.super;
static QEvt const step=QEVT_INITIALIZER(STEP_SIG);
static QState idle(BusOwner * const me,QEvt const * const e);
static QState serving(BusOwner * const me,QEvt const * const e);
static QState online(BusOwner * const me,QEvt const * const e);
static void wake(void){QACTIVE_POST(Bus,&step,Bus);}
static QState initial(BusOwner * const me,QEvt const * const e)
{
    (void)e;me->seq=1;me->scan=true;
#ifndef ST_SPI_COMPARISON
    me->radio=true;
#endif
    QTimeEvt_armX(&me->poll,TICKS(50),TICKS(50));
    QTimeEvt_armX(&me->retry,TICKS(5),TICKS(1000));
    return Q_TRAN(&idle);
}
static void deliver(enum Signal sig,const st_entry *record,uint8_t result,uint32_t id){
    DataEvt *d=data_event(sig);d->entry=*record;d->value=result;d->request=id;
    QACTIVE_POST(Shift,&d->super,Bus);
}
static QState online(BusOwner * const me,QEvt const * const e)
{
    const DataEvt *d=(const DataEvt *)e;
    switch(e->sig){
    case RF_DUE_SIG:me->radio=true;break;
    case RETRY_SIG:break;
    case APPEND_SIG:me->requested_us=d->time;me->append=d->entry;me->save=true;me->request=d->request;break;
    case READ_SIG:me->read_seq=d->request;me->read=true;break;
    default:return Q_SUPER(&QHsm_top);
    }
    /* During a transfer its continuation is already queued. */

    return Q_HANDLED();
}
static void begin(BusOwner *me,Work work,media_op op,uint32_t seq)
{
#ifdef ST_SPI_MUTEX
    if(work!=VERIFY && xSemaphoreTake(spi_lock,portMAX_DELAY)!=pdTRUE)Q_onError("diag-spi",2);
#elif defined(ST_SPI_COMPARISON)
    if(work==POLL_RF || work==INIT_RF)diag_rf_start();
#endif
    me->begin_us=board_us();me->work=work;media_begin(&me->io,op,ST_LOG_FIRST+seq-1,me->sector);
}
static QState idle(BusOwner * const me,QEvt const * const e)
{
    if(e->sig!=STEP_SIG){
        if(e->sig==RF_DUE_SIG || e->sig==RETRY_SIG || e->sig==APPEND_SIG || e->sig==READ_SIG)wake();
        return Q_SUPER(&online);
    }
    uint32_t now=board_ms();
    if(me->radio && (int32_t)(now-me->radio_retry)>=0){
        me->radio=false;
        if(me->io.rf_ready)begin(me,POLL_RF,RADIO_POLL,1);
        else begin(me,INIT_RF,RADIO_INIT,1);
    }else if(!me->io.sd_ready && (int32_t)(now-me->sd_retry)>=0){
        begin(me,BOOT_SD,MEDIA_INIT,1);
    }else if(me->save){
        me->save=false;uint32_t wait=board_us()-me->requested_us;if(wait>wait_peak)wait_peak=wait;
        st_encode(&me->append,me->sector);me->crc=st_crc32(me->sector,512);
        begin(me,WRITE,MEDIA_WRITE,me->append.seq);
    }else if(me->scan && me->io.sd_ready){
        begin(me,SCAN,MEDIA_READ,me->seq);
    }else if(me->read){
        me->read=false;begin(me,EXPORT,MEDIA_READ,me->read_seq);
    }else return Q_HANDLED();
    wake();return Q_TRAN(&serving);
}
static QState serving(BusOwner * const me,QEvt const * const e)
{
    if(e->sig!=STEP_SIG)return Q_SUPER(&online);
    uint32_t start=board_us();
    io_step result=IO_WAIT;
    for(unsigned k=0;k<12 && result==IO_WAIT;++k)result=media_step(&me->io);
    measured(M_LOOP,start,board_us()-start,0);
    if(result==IO_WAIT){wake();return Q_HANDLED();}
    if(me->work==POLL_RF)measured(M_RFID,me->begin_us,board_us()-me->begin_us,50000);
    if(me->work==EXPORT)measured(M_EXPORT,me->begin_us,board_us()-me->begin_us,0);
    st_result error=me->io.error;
    if(me->work==POLL_RF || me->work==INIT_RF){
        if(me->work==POLL_RF && st_token_step(&me->gate,error,&me->io.uid)){
            DataEvt *d=data_event(CARD_SIG);d->entry.uid=me->io.uid;d->time=board_ms();
            QACTIVE_POST(Shift,&d->super,Bus);
        }
        if(error!=ST_NO_CARD && error!=ST_OK){
            me->io.rf_ready=false;me->radio_retry=board_ms()+1000;
            post_value(Shift,RF_STATE_SIG,error,board_ms());
        }else if(me->work==INIT_RF){
            me->radio=true;post_value(Shift,RF_STATE_SIG,ST_OK,board_ms());
        }
    }else if(me->work==BOOT_SD && error==ST_OK){
        me->seq=1;me->scan=true;memset(&me->last,0,sizeof me->last);
    }else if(me->work==WRITE && error==ST_OK){
        begin(me,VERIFY,MEDIA_READ,me->append.seq);wake();return Q_HANDLED();
    }else if(me->work==VERIFY || me->work==WRITE){
        st_entry decoded;
        if(error==ST_OK && (st_decode(me->sector,me->append.seq,&decoded)!=ST_SLOT_VALID ||
                             st_crc32(me->sector,512)!=me->crc))error=ST_CRC;
        deliver(STORED_SIG,&me->append,error,me->request);
    }else if(me->work==SCAN && error==ST_OK){
        st_entry decoded;
        st_slot slot=st_decode(me->sector,me->seq,&decoded);
        if(slot==ST_SLOT_VALID)me->last=decoded;
        if(slot!=ST_SLOT_VALID || me->seq==ST_LOG_COUNT){
            if(slot==ST_SLOT_CORRUPT)print_line("TORN t_ms=%lu seq=%lu",(unsigned long)board_ms(),(unsigned long)me->seq);
            me->scan=false;deliver(RECOVER_SIG,&me->last,ST_OK,0);
        }else ++me->seq;
    }else if(me->work==EXPORT){
        st_entry decoded={0};
        if(error==ST_OK && st_decode(me->sector,me->read_seq,&decoded)!=ST_SLOT_VALID)error=ST_CRC;
        deliver(RECORD_SIG,&decoded,error,me->read_seq);
    }
    if(me->work!=INIT_RF && me->work!=POLL_RF && error!=ST_OK){
        print_line("SDERR op=%u cmd=%u r=%u pc=%u",me->work,me->io.cmd,me->io.r,me->io.pc);
        me->io.sd_ready=false;me->sd_retry=board_ms()+1000;
        deliver(RECOVER_SIG,&me->last,error,0);
    }
#ifdef ST_SPI_MUTEX
    if(xSemaphoreGive(spi_lock)!=pdTRUE)Q_onError("diag-spi",3);
#endif
    wake();return Q_TRAN(&idle);
}
void bus_ctor(void){
    QActive_ctor(Bus,Q_STATE_CAST(&initial));
#ifdef ST_SPI_MUTEX
    spi_lock=xSemaphoreCreateMutexStatic(&lock_storage);configASSERT(spi_lock);
    QTimeEvt_ctorX(&owner.poll,Panel,RF_DUE_SIG,0);
#else
    QTimeEvt_ctorX(&owner.poll,Bus,RF_DUE_SIG,0);
#endif
    QTimeEvt_ctorX(&owner.retry,Bus,RETRY_SIG,0);
}
