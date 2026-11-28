#include "events.h"
#include "measure.h"
#include <stdarg.h>

#include <string.h>
typedef struct {QActive super;QTimeEvt diagnostic;PrintEvt const *lines[6];unsigned head,tail,count;bool diagnosing;} Serial;
static Serial serial;
QActive *const Console=&serial.super;


/* UART records use only strings and signed/unsigned decimal integers.
   Keep conversion scratch bounded on Cortex-M0+ even inside a QHsm dispatch. */
static void format_record(char *out,size_t size,const char *fmt,va_list args){
    char *end=out+size-1;
    while(*fmt && out<end){
        if(*fmt!='%'){*out++=*fmt++;continue;}
        ++fmt;bool wide=*fmt=='l';if(wide)++fmt;
        char code=*fmt++;
        if(code=='s'){
            const char *s=va_arg(args,const char *);while(*s && out<end)*out++=*s++;
        }else if(code=='%')*out++='%';
        else{
            unsigned long v;
            if(code=='d'){
                long n=wide?va_arg(args,long):va_arg(args,int);
                v=(unsigned long)n;
                if(n<0){*out++='-';v=0UL-v;}
            }else v=wide?va_arg(args,unsigned long):va_arg(args,unsigned);
            char digits[3*sizeof(unsigned long)+1];unsigned len=0;
            do{digits[len++]=(char)('0'+v%10);v/=10;}while(v);
            while(len && out<end)*out++=digits[--len];
        }
    }
    *out=0;
}
bool queue_line(enum Signal sig,const char *fmt,...){
    PrintEvt *p;
    p=Q_NEW_X(PrintEvt,0,sig);
    if(!p){platform_tx_drop();return false;}
    va_list args;va_start(args,fmt);format_record(p->text,sizeof p->text,fmt,args);va_end(args);
    if(!QACTIVE_POST_X(Console,&p->super,0,Console)){platform_tx_drop();return false;}
    return true;
}
DataEvt *data_event(enum Signal sig){
    DataEvt *d=Q_NEW(DataEvt,sig);
    memset(&d->entry,0,sizeof(*d)-offsetof(DataEvt,entry));return d;
}
void post_value(QActive *to,enum Signal sig,uint8_t value,uint32_t time){
    DataEvt *d=data_event(sig);d->value=value;d->time=time;QACTIVE_POST(to,&d->super,0);
}
static QState quiet(Serial * const me,QEvt const * const e);
static QState sending(Serial * const me,QEvt const * const e);
static QState connected(Serial * const me,QEvt const * const e){
    if(e->sig==DIAG_SIG){
        if(!me->diagnosing){me->diagnosing=true;platform_diag_begin(((DataEvt const *)e)->value);QTimeEvt_armX(&me->diagnostic,TICKS(25),0);}
        return Q_HANDLED();
    }
    if(e->sig==DIAG_NEXT_SIG){if(me->count>1 || platform_diag_line())QTimeEvt_armX(&me->diagnostic,TICKS(25),0);else me->diagnosing=false;return Q_HANDLED();}
    if(e->sig==LINE_SIG){
        LineEvt *copy=Q_NEW_X(LineEvt,0,COMMAND_SIG);
        if(!copy){board_take_line(NULL);return Q_HANDLED();}
        board_take_line(copy);
        measured(M_UART,copy->at,board_us()-copy->at,0);
        QACTIVE_POST(Shift,&copy->super,Console);return Q_HANDLED();
    }
    if((e->sig==PRINT_SIG || e->sig==RECORD_TX_SIG)){
        Q_NEW_REF(me->lines[me->tail],PrintEvt);
        me->tail=(me->tail+1)%Q_DIM(me->lines);++me->count;
        return Q_HANDLED();
    }
    return Q_SUPER(&QHsm_top);
}
static QState quiet(Serial * const me,QEvt const * const e){
    if((e->sig==PRINT_SIG || e->sig==RECORD_TX_SIG)){(void)connected(me,e);if(me->count){board_send_line(me->lines[me->head]->text);return Q_TRAN(&sending);}return Q_HANDLED();}
    return Q_SUPER(&connected);
}
static QState sending(Serial * const me,QEvt const * const e){
    if(e->sig==DRAIN_SIG){
        bool record=me->lines[me->head]->super.sig==RECORD_TX_SIG;
        Q_DELETE_REF(me->lines[me->head]);
        me->head=(me->head+1)%Q_DIM(me->lines);--me->count;
        if(record){static const QEvt sent=QEVT_INITIALIZER(RECORD_SENT_SIG);QACTIVE_POST(Shift,&sent,Console);}
        if(me->count){board_send_line(me->lines[me->head]->text);return Q_HANDLED();}
        return Q_TRAN(&quiet);
    }
    return Q_SUPER(&connected);
}
static QState initial(Serial * const me,QEvt const * const e){(void)e;return Q_TRAN(&quiet);}
void console_ctor(void){QActive_ctor(Console,Q_STATE_CAST(&initial));QTimeEvt_ctorX(&serial.diagnostic,Console,DIAG_NEXT_SIG,0);}
