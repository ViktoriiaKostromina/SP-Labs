#include "events.h"
#include "measure.h"
typedef struct {
    QActive super;QTimeEvt tick;st_job_input job;
    st_button keys[2];uint32_t next_adc;
} Inputs;
static Inputs panel;
QActive *const Panel=&panel.super;
static QState sampling(Inputs * const me,QEvt const * const e);
static QState initial(Inputs * const me,QEvt const * const e)
{
    (void)e;QTimeEvt_armX(&me->tick,TICKS(5),TICKS(5));
    return Q_TRAN(&sampling);
}
static QState sampling(Inputs * const me,QEvt const * const e)
{
#ifdef ST_SPI_MUTEX
    if(e->sig==RF_DUE_SIG){extern void diag_direct_rfid(void);diag_direct_rfid();return Q_HANDLED();}
#endif
    if(e->sig==SAMPLE_SIG){
        uint32_t now=board_ms();
        if((int32_t)(now-me->next_adc)>=0){
            uint32_t t=board_us();uint16_t raw=0;
            bool ok=board_adc(&raw);
            st_job_sample(&me->job,ok,raw);
            post_value(Shift,ADC_SIG,me->job.valid?me->job.job:0,now);
            measured(M_ADC,t,board_us()-t,10000);
            me->next_adc=now+10-(now-me->next_adc)%10;
        }
        uint32_t t=board_us();
        bool pause=st_button_step(&me->keys[0],board_key(0),now);
        bool close=st_button_step(&me->keys[1],board_key(1),now);
        if(close||pause)post_value(Shift,KEY_SIG,close?ST_CLOSE:ST_PAUSE,now);
        measured(M_BUTTON,t,board_us()-t,5000);
        return Q_HANDLED();
    }
    return Q_SUPER(&QHsm_top);
}
void panel_ctor(void){
    QActive_ctor(Panel,Q_STATE_CAST(&initial));
    QTimeEvt_ctorX(&panel.tick,Panel,SAMPLE_SIG,0);
}
