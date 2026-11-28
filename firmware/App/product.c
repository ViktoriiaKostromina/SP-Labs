#include "product.h"
#include "journal.h"
#include "token_inputs.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#ifdef ST_RTOS
#include "FreeRTOS.h"
#include "task.h"
#include "runtime.h"
#endif

#ifndef ST_BUILD_ID
#define ST_BUILD_ID "worktree"
#endif

enum { T_BUTTON,T_ADC,T_RF,T_UART,T_MEDIA,T_EXPORT,T_BEAT,T_LOOP,T_COUNT };
typedef struct {
    uint32_t count, min, max, prev, missed;
    uint64_t sum;
    int32_t jitter_min,jitter_max;
} timing;
static const char *const names[]={"button","adc","rfid","uart","media","export","beat","loop"};
static const uint32_t periods[]={5,10,50,0,0,0,1000,0};
static const char *const states[]={"READY","ACTIVE","PAUSED","CLOSED","INTERRUPTED"};

static struct {
    const st_product_port *port;
    st_journal journal;
    st_rfid reader;
    st_entry current, pending;
    st_job_input job;
    st_button buttons[2];
    st_token_gate gate;
    timing t[T_COUNT];
    uint32_t deadline[T_COUNT],rf_retry,sd_retry,last_clock,adc_at,loop_at,load_at;
    uint32_t scan,export_at,export_end,export_start,beat,rx_seen,dropped,serial_errors;
    uint32_t commits,commit_errors,conflicts,rf_errors,rx_end,button_count;
    uint32_t stack_peak, load_pct,capture_end,pending_at;
    uint64_t busy_us;
    uint8_t line_len;
    bool discard,scanning,pending_valid,adc_ready,rf_ready,media_ready,loop_started;
    char line[64];
} app;
#define IO (app.port->io)
#define U(v) ((unsigned long)(v))
#define MS() (IO->now())
#define US() (app.port->micros())

static void emit(const char *fmt,...)
{
    char message[230];
    va_list args;va_start(args,fmt);
    int n=vsnprintf(message,sizeof message-2,fmt,args);
    va_end(args);
    if(n<0 || (size_t)n>=sizeof message-2)return;
    message[n++]='\r';message[n++]='\n';message[n]='\0';
    IO->log(message);
}
static void decimal(uint64_t value,char out[21])
{
    char reverse[20];unsigned n=0;
    do { reverse[n++]=(char)('0'+value%10);value/=10; }while(value);
    for(unsigned i=0;i<n;++i)out[i]=reverse[n-i-1];
    out[n]='\0';
}
static void uid_text(const st_uid *u,char out[15])
{
    static const char hex[]="0123456789ABCDEF";
    for(unsigned i=0;i<u->length;++i){out[2*i]=hex[u->bytes[i]>>4];out[2*i+1]=hex[u->bytes[i]&15];}
    out[2*u->length]='\0';
}
static bool same_uid(const st_uid *a,const st_uid *b)
{
    return a->length==b->length && !memcmp(a->bytes,b->bytes,a->length);
}
static bool due(uint32_t now,uint32_t deadline){return (int32_t)(now-deadline)>=0;}
static void accrue(uint32_t at)
{
    st_elapsed(&app.current,at-app.last_clock);
    app.last_clock=at;
}
static void show(const char *kind,const st_entry *e)
{
    char uid[15],a[21],p[21];uid_text(&e->uid,uid);decimal(e->active_ms,a);decimal(e->pause_ms,p);
    emit("%s t_ms=%lu seq=%lu event=%u state=%s uid=%s job=%u active_ms=%s pause_ms=%s",
         kind,U(MS()),U(e->seq),(unsigned)e->action,states[e->state],uid,(unsigned)e->job,a,p);
}
static void activate(const st_entry *e,uint32_t at)
{
    app.current=*e;app.last_clock=at;accrue(MS());
    IO->led(e->state==ST_ACTIVE);
}
static void media_error(st_result r)
{
    app.journal.sd.ready=false;app.sd_retry=MS()+1000;app.media_ready=false;
    emit("FAULT t_ms=%lu device=sd code=%u",U(MS()),(unsigned)r);
}
static bool transition(st_action a,const st_uid *uid,uint8_t job,const char *source)
{
    uint32_t accepted=MS(),start=US();
    accrue(accepted);
    st_entry next;
    if(!st_next(&app.current,a,uid,job,&next)){
        emit("REJECT t_ms=%lu src=%s action=%u reason=STATE",U(accepted),source,(unsigned)a);
        return false;
    }
    if(next.seq>ST_LOG_COUNT){
        emit("REJECT t_ms=%lu src=%s reason=STORAGE_FULL",U(accepted),source);return false;
    }
    if(!app.media_ready || app.pending_valid){
        emit("REJECT t_ms=%lu src=%s reason=STORAGE_UNAVAILABLE",U(accepted),source);return false;
    }
    app.port->reaction(true);
    st_result r=st_journal_append(&app.journal,&next);
    app.port->reaction(false);
    uint32_t elapsed=US()-start;
    if(r!=ST_OK){
        ++app.commit_errors;app.pending=next;app.pending_at=accepted;app.pending_valid=true;
        media_error(r);return false;
    }
    activate(&next,accepted);++app.commits;
    emit("COMMIT t_ms=%lu accepted_ms=%lu seq=%lu action=%u src=%s store_us=%lu",
         U(MS()),U(accepted),U(next.seq),(unsigned)a,source,U(elapsed));
    show("SESSION",&next);
    return true;
}
static void media(void)
{
    if(!app.journal.sd.ready){
        st_result r=st_sd_init(&app.journal.sd);
        if(r!=ST_OK){media_error(r);return;}
        emit("DEVICE t_ms=%lu name=sd ready=1",U(MS()));
    }
    if(app.pending_valid){
        st_slot slot;st_entry e;
        st_result r=st_journal_read(&app.journal,app.pending.seq,&slot,&e);
        if(r!=ST_OK){media_error(r);return;}
        if(slot==ST_SLOT_VALID){
            if(!same_uid(&e.uid,&app.pending.uid) || e.state!=app.pending.state ||
               e.action!=app.pending.action || e.job!=app.pending.job ||
               e.active_ms!=app.pending.active_ms || e.pause_ms!=app.pending.pause_ms){
                media_error(ST_PROTOCOL);return;
            }
            activate(&e,app.pending_at);show("RECONCILED",&e);
        }
        app.pending_valid=false;
    }
    if(app.scanning && app.scan<=ST_LOG_COUNT){
        st_entry e;st_slot slot;
        st_result r=st_journal_read(&app.journal,app.scan,&slot,&e);
        if(r!=ST_OK){media_error(r);return;}
        if(slot==ST_SLOT_VALID){app.current=e;++app.scan;return;}
        if(slot==ST_SLOT_CORRUPT)emit("TORN t_ms=%lu seq=%lu",U(MS()),U(app.scan));
    }
    if(app.scanning){
        if(st_live(app.current.state))app.current.state=ST_INTERRUPTED;
        app.last_clock=MS();app.scanning=false;show("RECOVER",&app.current);
    }
    app.media_ready=true;
}
static void buttons(uint32_t now)
{
    bool pause=st_button_step(&app.buttons[0],IO->button(0),now);
    bool close=st_button_step(&app.buttons[1],IO->button(1),now);
    if(close || pause){
#ifdef ST_RTOS
        st_product_event event={.kind=close?2:1};
        (void)st_product_post(&event);
#else
        ++app.button_count;
        st_action a=close?ST_CLOSE:(app.current.state==ST_PAUSED?ST_RESUME:ST_PAUSE);
        (void)transition(a,0,0,close?"close_pin":"pause_pin");
#endif
    }
}
static void adc(uint32_t now)
{
    uint16_t raw=0;bool ok=IO->adc(&raw);
#ifdef ST_RTOS
    taskENTER_CRITICAL();
#endif
    st_job_sample(&app.job,ok,raw);
    if(app.job.valid){
        app.adc_at=now;
    }
    bool became_ready=app.job.valid && !app.adc_ready;
    app.adc_ready=app.job.valid;
#ifdef ST_RTOS
    taskEXIT_CRITICAL();
#endif
    if(became_ready)emit("DEVICE t_ms=%lu name=adc ready=1 raw=%u job=%u",U(now),app.job.raw,app.job.job);
}
static void token(const st_uid *u)
{
    if(st_live(app.current.state)){
        if(!same_uid(&app.current.uid,u)){
            char id[15];uid_text(u,id);++app.conflicts;
            emit("CONFLICT t_ms=%lu uid=%s owner_seq=%lu",U(MS()),id,U(app.current.seq));
        }
        return;
    }
#ifdef ST_RTOS
    taskENTER_CRITICAL();
#endif
    bool valid=app.job.valid;
    uint32_t age=MS()-app.adc_at;
    uint8_t job=app.job.job;
#ifdef ST_RTOS
    taskEXIT_CRITICAL();
#endif
    if(!valid || age>150){
        emit("REJECT t_ms=%lu src=rfid reason=ADC_STALE",U(MS()));return;
    }
    (void)transition(ST_OPEN,u,job,"rfid");
}
static void radio(uint32_t now)
{
    if(!app.reader.ready){
        if(!due(now,app.rf_retry))return;
        st_result r=st_rfid_init(&app.reader);
        if(r!=ST_OK){
            ++app.rf_errors;app.rf_retry=MS()+1000;
            emit("FAULT t_ms=%lu device=rfid code=%u",U(MS()),(unsigned)r);return;
        }
        app.rf_ready=true;emit("DEVICE t_ms=%lu name=rfid ready=1 id=%u",U(MS()),app.reader.version);
    }
    st_uid u;st_result r=st_rfid_poll(&app.reader,&u);
    bool new_token=st_token_step(&app.gate,r,&u);
    if(r!=ST_OK && r!=ST_NO_CARD){
        ++app.rf_errors;app.reader.ready=false;app.rf_ready=false;app.rf_retry=MS()+1000;
        emit("FAULT t_ms=%lu device=rfid code=%u",U(MS()),(unsigned)r);return;
    }
    if(!new_token)return;
#ifdef ST_RTOS
    st_product_event event={.kind=3,.uid=u};
    (void)st_product_post(&event);
#else
    token(&u);
#endif
}
static void stats(void)
{
    for(unsigned i=0;i<T_COUNT;++i){
        timing snapshot;
#ifdef ST_RTOS
        taskENTER_CRITICAL();
#endif
        snapshot=app.t[i];
#ifdef ST_RTOS
        taskEXIT_CRITICAL();
#endif
        const timing *s=&snapshot;
        emit("STAT name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu missed=%lu jmin_us=%ld jmax_us=%ld",
             names[i],U(s->count),U(s->min),U(s->count?s->sum/s->count:0),U(s->max),U(s->missed),
             (long)s->jitter_min,(long)s->jitter_max);
    }
    emit("MEM t_ms=%lu stack_peak=%lu heap=%lu busy_pct=%lu rx_lost=%lu dropped=%lu",
         U(MS()),U(app.stack_peak),U(app.port->heap_used()),U(app.load_pct),U(IO->rx_lost()),U(app.dropped));
}
static void command(void)
{
    const char *cmd=app.line;
    uint32_t response=US()-app.rx_end;
    if(!strcmp(cmd,"pause") || !strcmp(cmd,"resume") || !strcmp(cmd,"close")){
        st_action a=!strcmp(cmd,"pause")?ST_PAUSE:!strcmp(cmd,"resume")?ST_RESUME:ST_CLOSE;
        bool ok=transition(a,0,0,"uart");
        emit("ACK t_ms=%lu cmd=%s ok=%u lf_to_ack_us=%lu",U(MS()),cmd,(unsigned)ok,U(US()-app.rx_end));
        return;
    }
    emit("ACK t_ms=%lu cmd=%s lf_to_ack_us=%lu",U(MS()),cmd,U(response));
    if(!strcmp(cmd,"status")){
        accrue(MS());show("STATUS",&app.current);
    }else if(!strcmp(cmd,"sessions")){
        emit("SESSIONS t_ms=%lu records=%lu capacity=%u state=%s",U(MS()),U(app.current.seq),
             ST_LOG_COUNT,states[app.current.state]);
    }else if(!strcmp(cmd,"export")){
        if(!app.media_ready || app.export_at || !app.current.seq){
            emit("EXPORT t_ms=%lu result=UNAVAILABLE",U(MS()));return;
        }
        app.export_end=app.current.seq;
        app.export_at=app.export_end>32?app.export_end-31:1;
        app.export_start=US();
    }else if(!strcmp(cmd,"stats")){
        stats();
#ifdef ST_RTOS
        st_os_report();
    }else if(!strcmp(cmd,"tasks")){
        st_os_report();
#endif
    }else if(!strcmp(cmd,"selftest")){
        emit("SELFTEST t_ms=%lu adc=%u rfid=%u sd=%u",U(MS()),app.adc_ready,app.rf_ready,app.media_ready);
    }else if(!strcmp(cmd,"capture")){
        app.capture_end=MS()+10000;IO->capture(true);
    }else{
        ++app.serial_errors;emit("REJECT t_ms=%lu reason=COMMAND",U(MS()));
    }
}
static bool uart(void)
{
    uint8_t c;
    uint32_t lost=IO->rx_lost();
    if(lost!=app.rx_seen){
        app.port->rx_flush();
        app.rx_seen=lost;app.line_len=0;app.discard=true;++app.dropped;
    }
    bool used=false;
    for(unsigned i=0;i<32 && IO->rx(&c);++i){
        used=true;
        if(c=='\n'){
            app.rx_end=app.port->rx_end_us();
            if(!app.discard && app.line_len){
                app.line[app.line_len]='\0';command();
            }else if(app.discard)emit("DROP t_ms=%lu rx_lost=%lu",U(MS()),U(app.rx_seen));
            app.line_len=0;app.discard=false;
            break;
        }
        if(c=='\r')continue;
        if(app.discard)continue;
        if(c<32 || c>126 || app.line_len==63){app.discard=true;++app.dropped;}
        else app.line[app.line_len++]=(char)c;
    }
    return used;
}
static void send_record(void)
{
    st_slot slot;st_entry e;
    st_result r=st_journal_read(&app.journal,app.export_at,&slot,&e);
    if(r!=ST_OK || slot!=ST_SLOT_VALID){
        app.export_at=0;emit("EXPORT t_ms=%lu result=ERROR",U(MS()));return;
    }
    show("RECORD",&e);
    if(app.export_at++==app.export_end){
        app.export_at=0;emit("EXPORT t_ms=%lu result=OK elapsed_us=%lu",U(MS()),U(US()-app.export_start));
    }
}
static void record(unsigned id,uint32_t start,uint32_t elapsed,uint32_t missed)
{
    timing *s=&app.t[id];
    if(!s->count || elapsed<s->min)s->min=elapsed;
    if(elapsed>s->max)s->max=elapsed;
    if(s->count && periods[id]){
        int32_t j=(int32_t)(start-s->prev)-(int32_t)(1000*periods[id]);
        if(s->count==1 || j<s->jitter_min)s->jitter_min=j;
        if(s->count==1 || j>s->jitter_max)s->jitter_max=j;
    }
    s->prev=start;++s->count;s->sum+=elapsed;s->missed+=missed;
#ifndef ST_RTOS
    if(id!=T_LOOP)app.busy_us+=elapsed;
#endif
}
static uint32_t release(unsigned id,uint32_t now)
{
    uint32_t skipped=(now-app.deadline[id])/periods[id];
    app.deadline[id]+=(skipped+1)*periods[id];return skipped;
}
static void heartbeat(void)
{
    uint32_t end=US(),span=end-app.load_at;app.load_at=end;
    app.load_pct=span?(uint32_t)(app.busy_us*100/span):0;app.busy_us=0;
#ifdef ST_RTOS
    app.load_pct=st_os_busy();
#endif
    uint32_t stack=app.port->stack_used();if(stack>app.stack_peak)app.stack_peak=stack;
    emit("BEAT t_ms=%lu n=%lu seq=%lu state=%s rx_lost=%lu drop=%lu rf_fault=%lu sd_fault=%lu busy_pct=%lu stack=%lu heap=%lu",
         U(MS()),U(++app.beat),U(app.current.seq),states[app.current.state],U(IO->rx_lost()),
         U(app.dropped),U(app.rf_errors),U(app.commit_errors),U(app.load_pct),U(app.stack_peak),U(app.port->heap_used()));
}
void st_product_init(const st_product_port *port)
{
    memset(&app,0,sizeof app);app.port=port;app.current.state=ST_READY;
    app.journal.sd.io=IO->storage;app.reader.io=IO->reader;
    uint32_t now=MS();
    for(unsigned i=0;i<T_COUNT;++i)app.deadline[i]=now+(i==T_BEAT?1000:0);
    app.rf_retry=app.sd_retry=app.last_clock=now;app.load_at=US();
    app.scanning=true;app.scan=1;app.capture_end=now+1000;IO->capture(true);
    emit("BOOT product=ShiftToken lab=%u build=%s t_ms=%lu",
#ifdef ST_RTOS
         4u,
#else
         3u,
#endif
         ST_BUILD_ID,U(now));
}
void st_product_tick(void)
{
    uint32_t loop=US(),now=MS();
    if(app.loop_started)record(T_LOOP,loop,loop-app.loop_at,0);
    app.loop_started=true;
    app.loop_at=loop;
    if(app.capture_end && due(now,app.capture_end)){IO->capture(false);app.capture_end=0;}
    accrue(now);
#ifndef ST_RTOS
    if(due(now,app.deadline[T_BUTTON])){
        uint32_t m=release(T_BUTTON,now),t=US();buttons(now);record(T_BUTTON,t,US()-t,m);
    }
    now=MS();
    if(due(now,app.deadline[T_ADC])){
        uint32_t m=release(T_ADC,now),t=US();adc(now);record(T_ADC,t,US()-t,m);
    }
    now=MS();
    if(due(now,app.deadline[T_RF])){
        uint32_t m=release(T_RF,now),t=US();radio(now);record(T_RF,t,US()-t,m);
    }
#endif
    uint32_t t=US();if(uart())record(T_UART,t,US()-t,0);
    if(!app.media_ready && due(MS(),app.sd_retry)){t=US();media();record(T_MEDIA,t,US()-t,0);}
    if(app.media_ready && app.export_at){t=US();send_record();record(T_EXPORT,t,US()-t,0);}
    now=MS();
    if(due(now,app.deadline[T_BEAT])){
        uint32_t m=release(T_BEAT,now);t=US();heartbeat();record(T_BEAT,t,US()-t,m);
    }
}

void st_product_inputs(void)
{
    uint32_t now=MS();
    if(due(now,app.deadline[T_BUTTON])){
        uint32_t m=release(T_BUTTON,now),t=US();buttons(now);record(T_BUTTON,t,US()-t,m);
    }
    now=MS();
    if(due(now,app.deadline[T_ADC])){
        uint32_t m=release(T_ADC,now),t=US();adc(now);record(T_ADC,t,US()-t,m);
    }
}
void st_product_radio(void)
{
    uint32_t now=MS();
    if(due(now,app.deadline[T_RF])){
        uint32_t m=release(T_RF,now),t=US();radio(now);record(T_RF,t,US()-t,m);
    }
}
void st_product_dispatch(const st_product_event *event)
{
    if(event->kind==3){token(&event->uid);return;}
    ++app.button_count;
    st_action a=event->kind==2?ST_CLOSE:(app.current.state==ST_PAUSED?ST_RESUME:ST_PAUSE);
    (void)transition(a,0,0,event->kind==2?"close_pin":"pause_pin");
}
