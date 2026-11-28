#include "events.h"
#include "measure.h"
#include <string.h>

#define U(x) ((unsigned long)(x))
typedef struct {
    QActive super; QTimeEvt beat,capture; QEQueue waiting; QEvtPtr backlog[3];
    st_entry current,pending;
    uint32_t since,accepted,start_us,command_at,adc_at,request,beats,rf_faults,sd_faults;
    uint32_t export_seq,export_end,export_at;uint8_t job,source;
    bool media,rf_ok,uncertain;
} Terminal;
static Terminal terminal;
QActive *const Shift=&terminal.super;
static const char *const states[]={"READY","ACTIVE","PAUSED","CLOSED","INTERRUPTED"};
static const char *const actions[]={"","open","pause","resume","close"};
static const char *const sources[]={"rfid","pause_pin","close_pin","uart"};
static QState root(Terminal * const me,QEvt const * const e);
static QState available(Terminal * const me,QEvt const * const e);
static QState writing(Terminal * const me,QEvt const * const e);
static bool show(const char *kind,st_entry const *r)
{
    char uid[15]={0},a[21],p[21];
    const char digits[]="0123456789ABCDEF";
    for(unsigned i=0;i<r->uid.length;i++){
        uid[i*2]=digits[r->uid.bytes[i]>>4];uid[i*2+1]=digits[r->uid.bytes[i]&15];
    }
    char *nums[]={a,p};uint64_t vals[]={r->active_ms,r->pause_ms};
    for(unsigned i=0;i<2;i++){
        char *s=nums[i];uint64_t n=vals[i];unsigned len=0;
        do{s[len++]=(char)('0'+n%10);n/=10;}while(n);
        s[len]=0;
        for(unsigned j=0;j<len/2;j++){char c=s[j];s[j]=s[len-1-j];s[len-1-j]=c;}
    }
    return queue_line(!strcmp(kind,"RECORD")?RECORD_TX_SIG:PRINT_SIG,"%s t_ms=%lu seq=%lu event=%u state=%s uid=%s job=%u active_ms=%s pause_ms=%s",
               kind,U(board_ms()),U(r->seq),r->action,states[r->state],uid,r->job,a,p);
}
static st_entry snapshot(Terminal *me,uint32_t now){
    st_entry r=me->current;st_elapsed(&r,now-me->since);return r;
}
static void ack(Terminal *me,st_action action,bool ok){
    print_line("ACK t_ms=%lu cmd=%s ok=%u lf_to_ack_us=%lu",U(board_ms()),actions[action],ok,U(board_us()-me->command_at));
}
static bool change(Terminal *me,st_action action,const st_uid *uid,uint8_t source){
    uint32_t now=board_ms();st_entry prev=snapshot(me,now);
    if(!me->media || me->uncertain || prev.seq==ST_LOG_COUNT ||
       !st_next(&prev,action,uid,me->job,&me->pending)){
        const char *reason=!me->media||me->uncertain?"STORAGE_UNAVAILABLE":prev.seq==ST_LOG_COUNT?"STORAGE_FULL":"STATE";
        print_line("REJECT t_ms=%lu src=%s action=%u reason=%s",U(now),sources[source],action,reason);
        if(source==3)ack(me,action,false);
        return false;
    }
    me->source=source;me->accepted=now;me->start_us=board_us();
    DataEvt *d=data_event(APPEND_SIG);d->entry=me->pending;d->time=me->start_us;d->request=++me->request;
    board_reaction(true);QACTIVE_POST(Bus,&d->super,Shift);return true;
}
static st_action action_for(const char *s){
    for(unsigned i=2;i<=4;++i)if(!strcmp(s,actions[i]))return (st_action)i;
    return 0;
}
static void read_record(Terminal *me){
    DataEvt *d=data_event(READ_SIG);d->request=me->export_seq;QACTIVE_POST(Bus,&d->super,Shift);
}
static QState root(Terminal * const me,QEvt const * const e){
    DataEvt const *d=(DataEvt const *)e;
    switch(e->sig){
    case ADC_SIG:me->job=d->value;me->adc_at=d->time;return Q_HANDLED();
    case RF_STATE_SIG:
        me->rf_ok=d->value==ST_OK;
        if(!me->rf_ok){++me->rf_faults;print_line("FAULT t_ms=%lu device=rfid code=%u",U(d->time),d->value);}
        else print_line("DEVICE t_ms=%lu name=rfid ready=1",U(d->time));
        return Q_HANDLED();
    case RECOVER_SIG:
        me->media=d->value==ST_OK;
        if(!me->media){++me->sd_faults;print_line("FAULT t_ms=%lu device=sd code=%u",U(board_ms()),d->value);return Q_HANDLED();}
        if(me->uncertain && d->entry.seq==me->pending.seq){
            const st_entry *r=&d->entry,*p=&me->pending;
            if(r->job!=p->job || r->action!=p->action || r->state!=p->state ||
               r->active_ms!=p->active_ms || r->pause_ms!=p->pause_ms ||
               r->uid.length!=p->uid.length || memcmp(r->uid.bytes,p->uid.bytes,p->uid.length)){
                me->media=false;print_line("FAULT t_ms=%lu device=sd code=%u",U(board_ms()),ST_PROTOCOL);return Q_HANDLED();
            }
            me->current=*r;me->since=me->accepted;show("RECONCILED",r);
        }else if(!me->current.seq){
            me->current=d->entry;if(st_live(me->current.state))me->current.state=ST_INTERRUPTED;
            me->since=board_ms();show("RECOVER",&me->current);
        }
        me->uncertain=false;board_led(me->current.state==ST_ACTIVE);return Q_HANDLED();
    case RECORD_SIG:
        if(!me->export_seq || d->request!=me->export_seq)return Q_HANDLED();
        if(d->value!=ST_OK){me->export_seq=0;print_line("EXPORT t_ms=%lu result=ERROR",U(board_ms()));}
        else if(!show("RECORD",&d->entry)){
            me->export_seq=0;print_line("EXPORT t_ms=%lu result=ERROR",U(board_ms()));
        }
        return Q_HANDLED();
    case RECORD_SENT_SIG:
        if(me->export_seq){
            if(me->export_seq++==me->export_end){
                me->export_seq=0;print_line("EXPORT t_ms=%lu result=OK elapsed_us=%lu",U(board_ms()),U(board_us()-me->export_at));
            }else read_record(me);
        }
        return Q_HANDLED();
    case COMMAND_SIG:{
        LineEvt const *line=(LineEvt const *)e;const char *s=line->line;
        print_line("ACK t_ms=%lu cmd=%s lf_to_ack_us=%lu",U(board_ms()),s,U(board_us()-line->at));
        if(!strcmp(s,"status")){st_entry r=snapshot(me,board_ms());show("STATUS",&r);}
        else if(!strcmp(s,"sessions"))print_line("SESSIONS t_ms=%lu records=%lu capacity=%u state=%s",U(board_ms()),U(me->current.seq),ST_LOG_COUNT,states[me->current.state]);
        else if(!strcmp(s,"export")){
            if(!me->media || !me->current.seq || me->export_seq)print_line("EXPORT t_ms=%lu result=UNAVAILABLE",U(board_ms()));
            else {me->export_end=me->current.seq;me->export_seq=me->export_end>32?me->export_end-31:1;me->export_at=board_us();read_record(me);}
        }else if(!strcmp(s,"selftest"))print_line("SELFTEST t_ms=%lu adc=%u rfid=%u sd=%u",U(board_ms()),me->job!=0,me->rf_ok,me->media);
        else if(!strcmp(s,"capture")){board_capture(true);QTimeEvt_rearm(&me->capture,TICKS(10000));}
        else if(!strcmp(s,"stats") || !strcmp(s,"tasks") || !strcmp(s,"stack") || !strcmp(s,"qstat") ||
                !strcmp(s,"TASKS") || !strcmp(s,"STACK") || !strcmp(s,"QSTAT"))platform_stats(s);
        else print_line("REJECT t_ms=%lu reason=COMMAND",U(board_ms()));
        return Q_HANDLED();
    }
    case BEAT_SIG:{
#ifdef ST_RESET_PROBE
        extern void st_probe_fault(void);
        st_probe_fault();
#endif
        uint32_t t=board_us();
        print_line("BEAT t_ms=%lu n=%lu seq=%lu state=%s rx_lost=%lu drop=%lu rf_fault=%lu sd_fault=%lu busy_pct=%lu stack=%lu heap=0",
          U(board_ms()),U(++me->beats),U(me->current.seq),states[me->current.state],U(platform_lost()),U(tx_losses()),U(me->rf_faults),U(me->sd_faults),U(platform_busy()),U(platform_stack()));
#ifdef ST_SPI_COMPARISON
        extern void diag_rf_log(void);
        diag_rf_log();
#endif
        measured(M_BEAT,t,board_us()-t,1000000);return Q_HANDLED();
    }
    case CAP_END_SIG:board_capture(false);return Q_HANDLED();
    default:return Q_SUPER(&QHsm_top);
    }
}
static QState available(Terminal * const me,QEvt const * const e){
    DataEvt const *d=(DataEvt const *)e;bool started=false;
    switch(e->sig){
    case CARD_SIG:
        if(st_live(me->current.state)){
            if(d->entry.uid.length!=me->current.uid.length || memcmp(d->entry.uid.bytes,me->current.uid.bytes,d->entry.uid.length))
                print_line("CONFLICT t_ms=%lu owner_seq=%lu",U(board_ms()),U(me->current.seq));
        }else if(me->job && board_ms()-me->adc_at<=150)started=change(me,ST_OPEN,&d->entry.uid,0);
        else print_line("REJECT t_ms=%lu src=rfid reason=ADC_STALE",U(board_ms()));
        break;
    case KEY_SIG:started=change(me,d->value==ST_CLOSE?ST_CLOSE:me->current.state==ST_PAUSED?ST_RESUME:ST_PAUSE,NULL,d->value==ST_CLOSE?2:1);break;
    case COMMAND_SIG:{
        LineEvt const *l=(LineEvt const *)e;st_action action=action_for(l->line);
        if(!action)return Q_SUPER(&root);
        me->command_at=l->at;started=change(me,action,NULL,3);break;
    }
    default:return Q_SUPER(&root);
    }
    if(started)return Q_TRAN(&writing);
    (void)QActive_recall(Shift,&me->waiting);return Q_HANDLED();
}
static QState writing(Terminal * const me,QEvt const * const e){
    if(e->sig==STORED_SIG){
        const DataEvt *d=(const DataEvt *)e;
        if(d->request!=me->request)return Q_HANDLED();
        measured(M_MEDIA,me->start_us,board_us()-me->start_us,0);
        board_reaction(false);
        if(d->value==ST_OK){
            me->current=me->pending;me->since=me->accepted;board_led(me->current.state==ST_ACTIVE);
            print_line("COMMIT t_ms=%lu accepted_ms=%lu seq=%lu action=%u src=%s store_us=%lu",
                U(board_ms()),U(me->accepted),U(me->current.seq),me->current.action,sources[me->source],U(board_us()-me->start_us));
            show("SESSION",&me->current);
        }else{me->media=false;me->uncertain=true;}
        if(me->source==3)ack(me,me->pending.action,d->value==ST_OK);
        (void)QActive_recall(Shift,&me->waiting);return Q_TRAN(&available);
    }
    if(e->sig==COMMAND_SIG){
        LineEvt const *l=(LineEvt const *)e;st_action a=action_for(l->line);
        if(a){if(QActive_defer(Shift,&me->waiting,e))return Q_HANDLED();print_line("ACK t_ms=%lu cmd=%s ok=0 lf_to_ack_us=%lu",U(board_ms()),l->line,U(board_us()-l->at));return Q_HANDLED();}
    }
    if(e->sig==KEY_SIG || e->sig==CARD_SIG){if(QActive_defer(Shift,&me->waiting,e))return Q_HANDLED();print_line("REJECT t_ms=%lu reason=STORAGE_BUSY",U(board_ms()));return Q_HANDLED();}
    return Q_SUPER(&root);
}
static QState initial(Terminal * const me,QEvt const * const e){
    (void)e;QTimeEvt_armX(&me->beat,TICKS(1000),TICKS(1000));
    return Q_TRAN(&available);
}
void shift_ctor(void){
    QEQueue_init(&terminal.waiting,terminal.backlog,Q_DIM(terminal.backlog));
    QActive_ctor(Shift,Q_STATE_CAST(&initial));
    QTimeEvt_ctorX(&terminal.beat,Shift,BEAT_SIG,0);
    QTimeEvt_ctorX(&terminal.capture,Shift,CAP_END_SIG,0);
}
