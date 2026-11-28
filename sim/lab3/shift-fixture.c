/* Independent SPI fixture: only MFRC522 registers exercised by ShiftToken.
 * An external stimulus device, never linked into the measured MCU ELF.
 */
#include "wokwi-api.h"

static struct {
    pin_t cs,pause,close,commit,present_pin;
    spi_dev_t spi;
    timer_t tick;
    uint32_t mode,armed_cycle,rng;
    uint64_t ready_ns,press_ms;
    uint8_t wire,reg,position,tx[10],rx[5],nt,nr,read_at,irq;
    uint8_t uid_len,card,framing,command;
    bool read,selected,present,bad_id,no_irq,bad_bcc,bad_crc,armed;
} f;

static uint16_t crc_a(uint8_t value)
{
    uint16_t crc=0x6363u;uint8_t x=(uint8_t)(value^crc);
    x^=(uint8_t)(x<<4);
    return (uint16_t)((crc>>8)^((uint16_t)x<<8)^((uint16_t)x<<3)^(x>>4));
}
static uint8_t uid_byte(unsigned i)
{
    static const uint8_t u[]={0x04,0x19,0xa7,0xc3,0x42,0x85,0xe9};
    if(f.uid_len==4)return i==0?f.card:(uint8_t)(i*0x11u);
    return i==6?(uint8_t)(u[i]^f.card):u[i];
}
static void exchange_rf(void)
{
    const uint8_t cmd=f.tx[0],arg=f.tx[1];
    f.nr=f.read_at=0;f.irq=1;
    uint32_t delay_us=12500;
    if(f.present && !f.no_irq && f.nt){
        if(cmd==0x52 && (f.framing&7)==7){
            f.rx[0]=f.uid_len==7?0x44:0x04;f.rx[1]=0;f.nr=2;
        }else if((cmd==0x93 || cmd==0x95) && arg==0x20){
            if(f.uid_len==7 && cmd==0x93){
                f.rx[0]=0x88;
                for(unsigned i=0;i<3;++i)f.rx[i+1]=uid_byte(i);
            }else{
                for(unsigned i=0;i<4;++i)f.rx[i]=uid_byte(i+(cmd==0x95?3:0));
            }
            f.rx[4]=f.rx[0]^f.rx[1]^f.rx[2]^f.rx[3]^(f.bad_bcc?1:0);f.nr=5;
        }else if((cmd==0x93 || cmd==0x95) && arg==0x70){
            f.rx[0]=f.uid_len==7 && cmd==0x93?4:0;
            uint16_t crc=crc_a(f.rx[0]);f.rx[1]=(uint8_t)crc^(f.bad_crc?1:0);
            f.rx[2]=(uint8_t)(crc>>8);f.nr=3;
        }
        if(f.nr){f.irq=0x20;delay_us=300+f.nr*90;}
    }
    if(f.no_irq)f.irq=0;
    f.ready_ns=get_sim_nanos()+(uint64_t)delay_us*1000;
}
static uint8_t reg_read(uint8_t r)
{
    if(r==0x37)return f.bad_id?0xff:0x92;
    if(r==4)return get_sim_nanos()>=f.ready_ns?f.irq:0;
    if(r==0xa)return f.nr;
    if(r==9)return f.read_at<f.nr?f.rx[f.read_at++]:0;
    return 0;
}
static void reg_write(uint8_t r,uint8_t b)
{
    if(r==1)f.command=b;
    if(r==0xa && b&0x80){f.nt=f.nr=f.read_at=0;}
    if(r==9 && f.nt<sizeof f.tx)f.tx[f.nt++]=b;
    if(r==0xd){f.framing=b;if((b&0x80) && f.command==0xc)exchange_rf();}
}
static void spi_done(void *ctx,uint8_t *buf,uint32_t n)
{
    (void)ctx;
    if(!f.selected || !n)return;
    uint8_t b=*buf;
    if(f.position++==0){f.read=(b&0x80)!=0;f.reg=(b>>1)&0x3f;}
    else if(!f.read)reg_write(f.reg,b);
    f.wire=f.read?reg_read(f.reg):0;
    spi_start(f.spi,&f.wire,1);
}
static void select_edge(void *ctx,pin_t pin,uint32_t level)
{
    (void)ctx;(void)pin;
    f.selected=level==LOW;
    if(f.selected){f.position=0;f.read=false;f.wire=0;spi_start(f.spi,&f.wire,1);}
    else spi_stop(f.spi);
}
static void busy_edge(void *ctx,pin_t pin,uint32_t level)
{
    (void)ctx;(void)pin;(void)level;
    if(f.mode==3 && f.armed){
        f.armed=false;
        f.rng=f.rng*1664525u+1013904223u;
        f.press_ms=get_sim_nanos()/1000000u+5u+f.rng%85u;
    }
}
static bool within(uint64_t phase,uint32_t t,uint32_t width){return phase>=t && phase<t+width;}
static void stimulus(void *ctx)
{
    (void)ctx;
    uint64_t ms=get_sim_nanos()/1000000u;
    bool p=false,c=false;
    f.present=f.bad_id=f.no_irq=f.bad_bcc=f.bad_crc=false;
    f.uid_len=4;f.card=0x31;
    if(f.mode==2 && ms>=5000 && ms<3605000){
        uint64_t phase=(ms-5000)%120000;
        f.present=phase<2000;
        p=within(phase,30000,250)||within(phase,50000,250);
        c=within(phase,60000,250);
    }
    if(f.mode==3 && ms>=4500 && ms<109500){
        uint32_t cycle=(uint32_t)((ms-4500)/3500);
        uint64_t phase=(ms-4500)%3500;
        f.present=phase<1600;f.uid_len=(cycle&1)?7:4;
        if(cycle!=f.armed_cycle){f.armed_cycle=cycle;f.armed=true;f.press_ms=0;}
        p=f.press_ms && ms>=f.press_ms && ms<f.press_ms+250;
        c=within(phase,2300,300);
    }
    if(f.mode==4){
        f.bad_id=ms<1900 || within(ms,9000,1600);
        f.no_irq=within(ms,14000,1100);
        f.bad_bcc=within(ms,17000,800);f.bad_crc=within(ms,20000,800);
        f.present=within(ms,4300,2000)||within(ms,7300,1000)||f.bad_bcc||f.bad_crc;
        if(ms>7000)f.card=0x55;
        p=within(ms,6700,230);
        c=within(ms,23500,250);
    }
    pin_write(f.present_pin,f.present);
    pin_write(f.pause,p?LOW:HIGH);pin_write(f.close,c?LOW:HIGH);
}
void chip_init(void)
{
    f.mode=attr_read(attr_init("mode",1));
    f.armed_cycle=UINT32_MAX;f.rng=0x19a73505u;
    f.cs=pin_init("CS",INPUT_PULLUP);
    f.commit=pin_init("COMMIT",INPUT);
    f.pause=pin_init("PAUSE",OUTPUT_HIGH);f.close=pin_init("CLOSE",OUTPUT_HIGH);
    f.present_pin=pin_init("PRESENT",OUTPUT_LOW);
    spi_config_t cfg={.sck=pin_init("SCK",INPUT),.mosi=pin_init("MOSI",INPUT),
                      .miso=pin_init("MISO",INPUT),.mode=0,.done=spi_done};
    f.spi=spi_init(&cfg);
    pin_watch_config_t sel={.edge=BOTH,.pin_change=select_edge};
    pin_watch_config_t busy={.edge=RISING,.pin_change=busy_edge};
    pin_watch(f.cs,&sel);pin_watch(f.commit,&busy);
    timer_config_t timer={.callback=stimulus};
    f.tick=timer_init(&timer);timer_start(f.tick,1000,true);
}
