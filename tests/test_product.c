#include "product.h"
#include "journal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t media[ST_LOG_COUNT][512];
static uint32_t now,lost;
static uint32_t radio_delay;
static unsigned adc_raw=0;
static bool adc_ok=true,pressed[2],present,broken,lose_ack;
static st_uid card={.length=4,.bytes={0x31,0x11,0x22,0x33}};
static unsigned writes;
static char uart_out[180000];
static size_t out_at;
static const char *in;
static uint32_t tick(void){return now;}
static uint32_t micros(void){return now*1000u;}
static uint32_t zero(void){return 0;}
static void flush(void){}
static bool adc(uint16_t *v){*v=(uint16_t)adc_raw;return adc_ok;}
static bool button(unsigned b){return pressed[b];}
static bool rx(uint8_t *c){if(!in||!*in)return false;*c=(uint8_t)*in++;return true;}
static uint32_t rx_lost(void){return lost;}
static void nop(bool b){(void)b;}
static void logline(const char *line)
{
    size_t n=strlen(line);assert(out_at+n<sizeof uart_out);
    memcpy(uart_out+out_at,line,n+1);out_at+=n;
}
st_result __wrap_st_rfid_init(st_rfid *r){r->ready=!broken;r->version=0x92;return broken?ST_ID:ST_OK;}
st_result __wrap_st_rfid_poll(st_rfid *r,st_uid *u)
{(void)r;now+=radio_delay;radio_delay=0;if(broken)return ST_TIMEOUT;if(!present)return ST_NO_CARD;*u=card;return ST_OK;}
st_result __wrap_st_sd_init(st_sd *s){s->ready=true;return ST_OK;}
st_result __wrap_st_sd_read(st_sd *s,uint32_t lba,uint8_t data[512])
{
    (void)s;assert(lba>=ST_LOG_FIRST && lba<ST_LOG_FIRST+ST_LOG_COUNT);
    memcpy(data,media[lba-ST_LOG_FIRST],512);return ST_OK;
}
st_result __wrap_st_sd_write(st_sd *s,uint32_t lba,const uint8_t data[512])
{
    (void)s;assert(lba>=ST_LOG_FIRST && lba<ST_LOG_FIRST+ST_LOG_COUNT);
    memcpy(media[lba-ST_LOG_FIRST],data,512);++writes;
    if(lose_ack){lose_ack=false;return ST_TIMEOUT;}return ST_OK;
}
static const st_platform io={.now=tick,.adc=adc,.button=button,.rx=rx,.rx_lost=rx_lost,
                            .log=logline,.led=nop,.capture=nop};
static const st_product_port port={.io=&io,.micros=micros,.rx_end_us=micros,.rx_flush=flush,.stack_used=zero,
                                    .heap_used=zero,.reaction=nop};
#ifdef ST_RTOS
static st_product_event pending_events[16];
static unsigned event_head,event_tail;
bool st_product_post(const st_product_event *e)
{
    assert(event_tail-event_head<16);
    pending_events[event_tail++%16]=*e;return true;
}
#endif
static void run(unsigned ms)
{
    for(unsigned i=0;i<ms;++i){
        ++now;
#ifdef ST_RTOS
        st_product_inputs();st_product_radio();
        if(event_tail!=event_head)st_product_dispatch(&pending_events[event_head++%16]);
#endif
        st_product_tick();
    }
}
static void command(const char *s){in=s;run(25);assert(!*in);}
static void expect(const char *s)
{
    if(!strstr(uart_out,s))fprintf(stderr,"Missing <%s>, UART tail:\n%s\n",
                                  s,uart_out+(out_at>2200?out_at-2200:0));
    assert(strstr(uart_out,s));
}
static void clear_log(void){out_at=0;uart_out[0]=0;}
static void restart(void){clear_log();in=0;lost=0;present=false;pressed[0]=pressed[1]=false;st_product_init(&port);run(500);}
static st_entry entry(unsigned seq)
{
    st_entry e;assert(st_decode(media[seq-1],seq,&e)==ST_SLOT_VALID);return e;
}
static void lower_level(void)
{
    st_entry a={.state=ST_READY},b;
    assert(!st_next(&a,ST_PAUSE,0,0,&b));
    assert(st_next(&a,ST_OPEN,&card,4,&b));
    a=b;
    uint32_t start=UINT32_MAX-250u,end=start+3000u;
    st_elapsed(&a,end-start);assert(st_next(&a,ST_PAUSE,0,0,&b));a=b;
    st_elapsed(&a,2000);assert(st_next(&a,ST_RESUME,0,0,&b));a=b;
    st_elapsed(&a,1000);assert(st_next(&a,ST_CLOSE,0,0,&b));
    assert(b.active_ms==4000 && b.pause_ms==2000 && b.job==4);
    uint8_t raw[512]={0};assert(st_decode(raw,b.seq,&a)==ST_SLOT_EMPTY);
    st_encode(&b,raw);assert(st_decode(raw,b.seq,&a)==ST_SLOT_VALID);
    assert(a.active_ms==4000 && a.pause_ms==2000 && a.state==ST_CLOSED);
    for(unsigned i=0;i<512;++i){
        raw[i]^=1;assert(st_decode(raw,b.seq,&a)==ST_SLOT_CORRUPT);raw[i]^=1;
    }
    puts("PASS session accounting across tick wrap; 512 single-byte CRC/padding corruptions");
}
static void hundred_transitions(void)
{
    memset(media,0,sizeof media);writes=0;restart();
    for(unsigned i=0;i<25;++i){
        clear_log();present=false;run(210);present=true;run(100);
        assert(entry(i*4+1).state==ST_ACTIVE);
        command("pause\n");command("resume\n");command("close\n");
        assert(entry(i*4+4).state==ST_CLOSED);
    }
    assert(writes==100);
    uint32_t crc=st_crc32(&media[0][0],sizeof media);
    restart();expect("seq=100");expect("state=CLOSED");
    assert(writes==100 && st_crc32(&media[0][0],sizeof media)==crc);
    puts("PASS 100 actual product transitions through fake media; restart reproduces the complete image");
}
int main(void)
{
    lower_level();
    adc_ok=false;restart();present=true;run(200);
    expect("reason=ADC_STALE");assert(writes==0);
    present=false;run(200);adc_ok=true;adc_raw=5;run(150);
    clear_log();present=true;radio_delay=151;run(100);
    expect("reason=ADC_STALE");assert(writes==0);
    present=false;run(200);present=true;run(100);
    assert(writes==1 && entry(1).job==1);
    run(2000);assert(writes==1); /* held card */
    present=false;run(50);present=true;run(200);assert(writes==1);
    adc_raw=4095;run(150);command("pause\r\n");assert(entry(2).job==1);
    command("pause\n");expect("reason=STATE");assert(writes==2);
    card.bytes[0]=0x61;present=false;run(200);present=true;run(100);expect("CONFLICT");
    assert(writes==2 && entry(2).uid.bytes[0]==0x31);
    broken=true;run(500);expect("device=rfid");broken=false;run(1200);
    command("resume\n");assert(entry(3).state==ST_ACTIVE);
    clear_log();card.bytes[0]=0x71;present=false;run(200);present=true;run(100);
    expect("CONFLICT");assert(writes==3);
    command("status\n");expect("state=ACTIVE");
    pressed[0]=pressed[1]=true;run(100);assert(entry(4).action==ST_CLOSE);
    run(1500);assert(writes==4);pressed[0]=pressed[1]=false;
    command("export\n");expect("result=OK");
    command("sessions\n");command("stats\n");command("selftest\n");
    command("unknown\n");expect("reason=COMMAND");
    char longline[67];memset(longline,'x',63);longline[63]='\n';longline[64]=0;
    clear_log();command(longline);expect("reason=COMMAND");assert(!strstr(uart_out,"DROP"));
    longline[63]='x';longline[64]='\n';longline[65]=0;command(longline);
    expect("DROP");++lost;command("close\n");assert(writes==4);
    command("status\n");
    restart();expect("state=CLOSED");assert(writes==4);
    present=true;card.length=7;run(100);
    assert(entry(5).job==4 && entry(5).uid.length==7);
    lose_ack=true;clear_log();command("pause\n");expect("device=sd");
    assert(!strstr(uart_out,"COMMIT"));run(1200);expect("RECONCILED");assert(entry(6).state==ST_PAUSED);
    media[6][0]='S';media[6][1]='T'; /* reset during next incomplete sector */
    restart();expect("TORN");expect("state=INTERRUPTED");
    assert(entry(6).state==ST_PAUSED);
    present=true;run(100);assert(entry(7).state==ST_ACTIVE);
    command("close\n");assert(entry(8).state==ST_CLOSED);
    for(unsigned seq=9;seq<=ST_LOG_COUNT;++seq){
        st_entry e=entry(8);e.seq=seq;st_encode(&e,media[seq-1]);
    }
    uint32_t crc=st_crc32(&media[0][0],sizeof media);
    restart();expect("seq=384");present=true;run(100);expect("STORAGE_FULL");
    assert(crc==st_crc32(&media[0][0],sizeof media));
    hundred_transitions();
    puts("PASS product: ADC validity/jobs, held/removal, competing UID, CLOSE priority, RF recovery, all UART commands, journal CRC/reconcile/restart/full");
    return 0;
}
