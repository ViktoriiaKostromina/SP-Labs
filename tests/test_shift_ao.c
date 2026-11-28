#include "events.h"
#include "fake_buses.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t sectors[ST_LOG_COUNT][512];
static fake_sd sd;
static fake_rf rf;
static uint32_t ms,us,clocks;
static unsigned cmd0_count;
static unsigned rf_pos,sd_pos,byte_phase,commits;
static uint8_t head,packet[6];
static unsigned lba,adc=0;
static bool keys[2],tx_irq,fail_spi;
static LineEvt fake_input[3];static unsigned in_wr,in_rd;
void board_take_line(LineEvt *out){assert(out && in_wr!=in_rd);LineEvt *l=&fake_input[in_rd++%3];out->at=l->at;memcpy(out->line,l->line,sizeof l->line);}
static char uart[262144];static size_t written;
static bool active_led;
static char const *power_cut_image;
uint32_t board_ms(void){return ms;}
uint32_t board_us(void){return ms*1000+us;}
uint32_t platform_lost(void){return 0;}
uint32_t platform_busy(void){return 0;}
uint32_t platform_stack(void){return 0;}
void metrics_lock(bool enter){(void)enter;}
uint32_t tx_losses(void){return 0;}
void platform_diag_begin(unsigned group){(void)group;}
bool platform_diag_line(void){return false;}
void platform_tx_drop(void){assert(!"host TX overflow");}
void platform_stats(const char *cmd){(void)cmd;}
void board_send_line(char const *text){
    int n=snprintf(uart+written,sizeof(uart)-written,"%s\r\n",text);
    assert(n>0 && (size_t)n<sizeof(uart)-written);written+=(size_t)n;tx_irq=true;
}
bool board_adc(uint16_t *v){*v=adc;return true;}
bool board_key(unsigned i){return keys[i];}
void board_capture(bool b){(void)b;}
void board_led(bool b){active_led=b;}
void board_reaction(bool b){if(!b)++commits;}
void board_select(bool radio,bool active){
    if(radio){rf.selected=active;rf_pos=0;}
    else {sd_select(&sd,active);sd_pos=0;}
}
void board_release(void){board_select(false,false);board_select(true,false);byte_phase=0;}
io_step board_byte(uint8_t tx,uint8_t *rx){
    if(fail_spi)return IO_FAIL;
    if(!byte_phase++){return IO_WAIT;}
    byte_phase=0;++clocks;*rx=0xff;
    if(rf.selected){
        if(!rf_pos++){head=tx;return IO_DONE;}
        if(head==0x92){*rx=rf.fifo_pos<rf.fifo_n?rf.fifo[rf.fifo_pos++]:0;}
        else {uint8_t p[2]={head,tx},v[2];assert(rf_exchange(&rf,p,v,2)==ST_OK);*rx=v[1];}
    }else if(sd.selected && (sd_pos || (!sd.write_stage && sd.qn==sd.qp && (tx&0xc0)==0x40))){
        packet[sd_pos++]=tx;
        if(sd_pos==6){
            sd_pos=0;unsigned cmd=packet[0]&63;
            if(cmd==17 || cmd==24){
                lba=((uint32_t)packet[1]<<24)|((uint32_t)packet[2]<<16)|((uint32_t)packet[3]<<8)|packet[4];
                if(!sd.high_capacity)lba/=512;
                assert(lba>=ST_LOG_FIRST && lba<ST_LOG_FIRST+ST_LOG_COUNT);
                if(cmd==17)memcpy(sd.block,sectors[lba-ST_LOG_FIRST],512);
            }
            uint8_t tmp[6];sd.ncmd=0;assert(sd_exchange(&sd,packet,tmp,6)==ST_OK);
            if(cmd==0 && ++cmd0_count==1)sd.q[0]=0;
        }
    }else {
        bool data=sd.write_stage==2;unsigned at=sd.write_pos;
        assert(sd_exchange(&sd,&tx,rx,1)==ST_OK);
        if(data && at<512){
            sectors[lba-ST_LOG_FIRST][at]=tx;
            if(power_cut_image && at==16){
                FILE *image=fopen(power_cut_image,"wb");
                assert(image && fwrite(sectors,512,ST_LOG_COUNT,image)==ST_LOG_COUNT);
                assert(fclose(image)==0 && commits==1);
                puts("PASS power removed in actual CMD24 byte 17; one acknowledged predecessor");
                exit(0);
            }
        }
    }
    return IO_DONE;
}
Q_NORETURN Q_onError(char const * const module,int_t const id){fprintf(stderr,"QP ERROR %s:%d at ms=%u\n",module,id,ms);abort();}
void QF_onStartup(void){}
void QF_onCleanup(void){}
void QF_onClockTick(void){}
static QF_MPOOL_EL(DataEvt) dp[13];
static QF_MPOOL_EL(LineEvt) lp[5];
static QF_MPOOL_EL(PrintEvt) pp[6];
static QEvtPtr queues[4][20];
static void drain(void){
    static QEvt const tx=QEVT_INITIALIZER(DRAIN_SIG);
    QActive *a[]={Panel,Shift,Bus,Console};
    for(unsigned n=0;n<1000000;++n){
        if(tx_irq){tx_irq=false;QACTIVE_POST(Console,&tx,0);}
        QActive *next=NULL;
        for(unsigned k=0;k<4;++k)if(a[k]->eQueue.frontEvt.e){next=a[k];break;}
        if(!next)return;
        QEvt const *e=QActive_get_(next);QASM_DISPATCH(next,e,next->prio);QF_gc(e);
    }
    assert(!"event loop did not quiesce");
}
static void ticks(unsigned count){
    while(count--){++ms;QTIMEEVT_TICK_X(0,0);drain();}
}
static void command(const char *s){
    static const QEvt ready=QEVT_INITIALIZER(LINE_SIG);LineEvt *l=&fake_input[in_wr++%3];l->at=board_us();snprintf(l->line,sizeof l->line,"%s",s);
    QACTIVE_POST(Console,&ready,0);drain();
}
static void card(void){rf.frame=0;four_byte_card(&rf);}
static void expect(const char *part){
    if(!strstr(uart,part)){fprintf(stderr,"MISSING %s\n%s\n",part,uart);exit(2);}
}
int main(int argc,char **argv){
    assert(argc==3);bool restore=!strcmp(argv[1],"restart") || !strcmp(argv[1],"after-cut");
    bool cutting=!strcmp(argv[1],"cut");
    bool full=!strcmp(argv[1],"full");
    if(full){st_entry fill={.uid={{1,2,3,4},4},.job=4,.state=ST_CLOSED,.action=ST_CLOSE};
        for(unsigned i=0;i<ST_LOG_COUNT;++i){fill.seq=i+1;st_encode(&fill,sectors[i]);}
    }else if(restore){FILE *f=fopen(argv[2],"rb");assert(f && fread(sectors,512,ST_LOG_COUNT,f)==ST_LOG_COUNT);fclose(f);}
    make_rf(&rf);make_sd(&sd);sd.high_capacity=true;
    QF_init();QF_poolInit(dp,sizeof dp,sizeof(DataEvt));QF_poolInit(lp,sizeof lp,sizeof(LineEvt));QF_poolInit(pp,sizeof pp,sizeof(PrintEvt));
    bus_ctor();console_ctor();shift_ctor();panel_ctor();QActive *a[]={Console,Bus,Shift,Panel};
    for(unsigned i=0;i<4;++i)QActive_start(a[i],i+1,queues[i],20,0,0,0);
    ticks(99);assert(cmd0_count==2);command("selftest");expect("adc=1 rfid=1 sd=1");
    if(full){
        uint32_t old=st_crc32((const uint8_t *)sectors,sizeof sectors);card();ticks(51);command("sessions");
        expect("records=384 capacity=384");expect("reason=STORAGE_FULL");assert(old==st_crc32((const uint8_t *)sectors,sizeof sectors));
        command("export");expect("result=OK");unsigned rows=0;for(char *s=uart;(s=strstr(s,"RECORD t_ms="));++s)++rows;assert(rows==32);
        puts("PASS full journal: 384 immutable sectors, 32 exported, opening rejected");return 0;
    }
    if(restore){command("status");
        if(!strcmp(argv[1],"after-cut")){
            expect("seq=1 event=1 state=INTERRUPTED");expect("TORN");
            st_entry e;assert(st_decode(sectors[0],1,&e)==ST_SLOT_VALID);
            assert(st_decode(sectors[1],2,&e)==ST_SLOT_CORRUPT);
            puts("PASS independent restart after live write: seq 1 intact, seq 2 torn, no powered-off time");
        }expect("state=INTERRUPTED");expect("TORN");puts("PASS new process: CRC-invalid tail and INTERRUPTED recovery");return 0;}
    if(!strcmp(argv[1],"during-write")){
        DataEvt *new_card=data_event(CARD_SIG);new_card->entry.uid=(st_uid){{1,2,3,4},4};
        QACTIVE_POST(Shift,&new_card->super,0);
        QEvt const *first=QActive_get_(Shift);QASM_DISPATCH(Shift,first,Shift->prio);QF_gc(first);
        assert(commits==0 && !active_led);
        DataEvt *old=data_event(STORED_SIG);old->request=999;old->value=ST_OK;
        QACTIVE_POST(Shift,&old->super,0);
        QEvt const *wrong=QActive_get_(Shift);QASM_DISPATCH(Shift,wrong,Shift->prio);QF_gc(wrong);
        assert(commits==0 && !active_led);
        drain();assert(commits==1 && active_led);
        command("pause");assert(!active_led);
        DataEvt *intruder=data_event(CARD_SIG);intruder->entry.uid=(st_uid){{4,3,2,1},4};
        QACTIVE_POST(Shift,&intruder->super,0);drain();
        command("status");expect("CONFLICT");expect("seq=2 event=2 state=PAUSED uid=01020304");
        command("invalid");expect("reason=COMMAND");
        puts("PASS wrong STORED during next write, true completion, paused conflict and unknown command");
        return 0;
    }
    if(cutting){card();ticks(1);assert(active_led);power_cut_image=argv[2];command("pause");assert(!"write did not cut power");}
    /* An old ADC observation cannot open a session even if a valid UID arrives. */
    DataEvt *stale=data_event(ADC_SIG);stale->value=1;stale->time=ms-151;
    QACTIVE_POST(Shift,&stale->super,0);
    DataEvt *presentation=data_event(CARD_SIG);presentation->entry.uid=(st_uid){{1,2,3,4},4};
    QACTIVE_POST(Shift,&presentation->super,0);drain();assert(!active_led);expect("reason=ADC_STALE");
    post_value(Shift,ADC_SIG,1,ms);drain();
    card();ticks(1);assert(active_led);expect("seq=1 event=1 state=ACTIVE uid=01020304 job=1");
    adc=4095;ticks(3000);command("pause");assert(!active_led);ticks(2000);command("resume");ticks(1000);command("close");
    expect("state=CLOSED uid=01020304 job=1 active_ms=4000 pause_ms=2000");
    command("export");expect("RECORD");expect("result=OK elapsed_us=");command("sessions");expect("records=4 capacity=384");
    card();ticks(50);assert(active_led);
    for(unsigned i=0;i<100;++i){command(i%2?"resume":"pause");}
    command("sessions");expect("records=105 capacity=384");
    st_entry entry;for(unsigned i=0;i<105;++i)assert(st_decode(sectors[i],i+1,&entry)==ST_SLOT_VALID);
    keys[0]=keys[1]=true;ticks(35);assert(!active_led);keys[0]=keys[1]=false;ticks(200);
    card();ticks(50);assert(active_led);
    /* An unrelated completion cannot accept a write in the wrong state. */
    DataEvt *late=data_event(STORED_SIG);late->request=123456;QACTIVE_POST(Shift,&late->super,0);drain();
    command("status");expect("seq=107 event=1 state=ACTIVE");
    fail_spi=true;ticks(55);command("selftest");expect("rfid=0 sd=1");fail_spi=false;ticks(1100);command("selftest");assert(rf.reg[0x37]==0x92);expect("name=rfid ready=1");
    size_t mark=written;
    command("selftest");assert(strstr(uart+mark,"adc=1 rfid=1 sd=1"));
    /* Burst arrives before the SPI reply. Pause and resume must keep order. */
    for(unsigned n=0;n<2;++n){
        static const QEvt ready=QEVT_INITIALIZER(LINE_SIG);LineEvt *l=&fake_input[in_wr++%3];l->at=board_us();
        strcpy(l->line,n?"resume":"pause");QACTIVE_POST(Console,&ready,0);
    }
    drain();command("status");expect("seq=109 event=3 state=ACTIVE");
    memset(rf.frames,0,sizeof rf.frames);memset(rf.lengths,0,sizeof rf.lengths);
    rf.frame=0;four_byte_card(&rf);rf.frames[1][4]^=1;ticks(55);expect("device=rfid code=6");
    rf.frame=7;memset(rf.lengths,0,sizeof rf.lengths);ticks(1100);
    rf.frame=0;four_byte_card(&rf);rf.frames[2][1]^=1;ticks(55);expect("device=rfid code=7");rf.frame=7;memset(rf.lengths,0,sizeof rf.lengths);ticks(1100);
    rf.frame=0;memset(rf.lengths,0,sizeof rf.lengths);
    frame(&rf,0,(uint8_t[]){0x44,0},2);frame(&rf,1,(uint8_t[]){0x88,1,2,3,0x88},5);sak(&rf,2,4);
    frame(&rf,3,(uint8_t[]){4,5,6,7,0},5);sak(&rf,4,0);ticks(55);expect("CONFLICT");
    command("status");expect("seq=109 event=3 state=ACTIVE uid=01020304");
    memcpy(sectors[109],sectors[108],20);
    FILE *f=fopen(argv[2],"wb");assert(f && fwrite(sectors,512,ST_LOG_COUNT,f)==ST_LOG_COUNT);fclose(f);
    puts("PASS four real QP state machines: ADC/UID open, 4000/2000 ms, GPIO CLOSE precedence, serial commands, export, 105 CRC-valid records, RF failure, late completion");
    printf("host SPI bytes=%u commit responses=%u virtual_ms=%u pools_free=%u,%u,%u\n",clocks,commits,ms,QF_getPoolFree(1),QF_getPoolFree(2),QF_getPoolFree(3));
    assert(QF_getPoolFree(1)==Q_DIM(dp) && QF_getPoolFree(2)==Q_DIM(lp) && QF_getPoolFree(3)==Q_DIM(pp));
    return 0;
}
