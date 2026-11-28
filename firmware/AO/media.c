#include "media.h"
#include <string.h>

/* Each continuation stores its own position. Returning IO_WAIT unwinds all
   calls to the Bus handler; the next dispatch resumes at the unfinished byte. */
#define BEGIN(pc) switch (pc) { case 0:
#define STEP(pc, call) do { (pc)=__LINE__; __attribute__((fallthrough)); case __LINE__: { io_step step=(call); if(step!=IO_DONE)return step; } } while(0)
#define END(pc) } (pc)=0; return IO_DONE
#define BYTE(pc, tx, out) STEP(pc, board_byte((tx), (out)))
static io_step fail(media_io *m, st_result why)
{
    m->error=why;
    return IO_FAIL;
}
static io_step sd_command(media_io *m, uint8_t cmd, uint32_t arg)
{
    BEGIN(m->cmd_pc)
    m->cmd=cmd;board_select(false,true);
    m->wire[0]=0x40|cmd;
    for(unsigned k=0;k<4;k++) m->wire[k+1]=(uint8_t)(arg>>(24-8*k));
    m->wire[5]=cmd==0?0x95:(cmd==8?0x87:1);
    BYTE(m->cmd_pc,0xff,&m->r);
    for(m->cmd_i=0;m->cmd_i<6;++m->cmd_i){
        BYTE(m->cmd_pc,m->wire[m->cmd_i],&m->r);
    }
    for(m->cmd_i=0;m->cmd_i<16;++m->cmd_i){
        BYTE(m->cmd_pc,0xff,&m->r);
        if(!(m->r&0x80))break;
    }
    if(m->r&0x80)return fail(m,ST_TIMEOUT);
    END(m->cmd_pc);
}
#define SD_END() do { board_select(false,false); BYTE(m->pc,0xff,&m->temp); } while(0)
#define CMD(c,a) STEP(m->pc,sd_command(m,c,a))
static io_step sd_init(media_io *m)
{
    BEGIN(m->pc)
    m->sd_ready=false;
    for(m->i=0;m->i<10;++m->i){BYTE(m->pc,0xff,&m->r);}
    m->at=board_ms();
    do {
        CMD(0,0);
        SD_END();
        if(m->r==1)break;
        if(m->r!=0)return fail(m,ST_PROTOCOL);
        if(board_ms()-m->at>=100)return fail(m,ST_TIMEOUT);
    } while(true);
    CMD(8,0x1aa);
    if(m->r!=1)return fail(m,ST_ID);
    for(m->i=0;m->i<4;++m->i){BYTE(m->pc,0xff,&m->reply[m->i]);}
    if(m->reply[2]!=1 || m->reply[3]!=0xaa)return fail(m,ST_ID);
    SD_END();
    m->at=board_ms();
    do {
        CMD(55,0);
        if(m->r!=1)return fail(m,ST_PROTOCOL);
        SD_END();
        CMD(41,0x40000000);
        SD_END();
        if(m->r==0)break;
        if(m->r!=1)return fail(m,ST_PROTOCOL);
        if(board_ms()-m->at>=1000)return fail(m,ST_TIMEOUT);
    } while(true);
    CMD(58,0);
    if(m->r!=0)return fail(m,ST_PROTOCOL);
    m->ocr=0;
    for(m->i=0;m->i<4;++m->i){
        BYTE(m->pc,0xff,&m->r);
        m->ocr=(m->ocr<<8)|m->r;
    }
    SD_END();
    if(!(m->ocr&0x80000000u))return fail(m,ST_NOT_READY);
    m->high_capacity=(m->ocr&0x40000000u)!=0;
    if(!m->high_capacity){
        CMD(16,512);
        if(m->r!=0)return fail(m,ST_PROTOCOL);
        SD_END();
    }
    m->sd_ready=true;
    END(m->pc);
}
static io_step sector(media_io *m)
{
    BEGIN(m->pc)
    if(!m->sd_ready || m->lba>=16384)return fail(m,ST_NOT_READY);
    CMD(m->op==MEDIA_READ?17:24,m->high_capacity?m->lba:m->lba*512u);
    if(m->r)return fail(m,ST_PROTOCOL);
    m->at=board_ms();
    if(m->op==MEDIA_READ){
        do {
            BYTE(m->pc,0xff,&m->r);
            if(m->r==0xfe)break;
            if(m->r!=0xff)return fail(m,ST_PROTOCOL);
            if(board_ms()-m->at>=100)return fail(m,ST_TIMEOUT);
        } while(true);
        for(m->i=0;m->i<512;++m->i){BYTE(m->pc,0xff,&m->sector[m->i]);}
    } else {
        BYTE(m->pc,0xff,&m->r);
        BYTE(m->pc,0xfe,&m->r);
        for(m->i=0;m->i<512;++m->i){BYTE(m->pc,m->sector[m->i],&m->r);}
    }
    for(m->i=0;m->i<2;++m->i){BYTE(m->pc,0xff,&m->r);}
    if(m->op==MEDIA_WRITE){
        BYTE(m->pc,0xff,&m->r);
        if((m->r&31)!=5)return fail(m,ST_PROTOCOL);
        m->at=board_ms();
        do {
            BYTE(m->pc,0xff,&m->r);
            if(m->r==0xff)break;
            if(board_ms()-m->at>=500)return fail(m,ST_TIMEOUT);
        } while(true);
    }
    SD_END();
    END(m->pc);
}
static io_step reg(media_io *m,uint8_t addr,uint8_t value,bool read)
{
    BEGIN(m->reg_pc)
    board_select(true,true);
    BYTE(m->reg_pc,(uint8_t)((addr<<1)|(read?0x80:0)),&m->temp);
    BYTE(m->reg_pc,value,&m->reg_rx);
    board_select(true,false);
    END(m->reg_pc);
}
#define WR(pc,a,v) STEP(pc,reg(m,a,v,false))
#define RD(pc,a) STEP(pc,reg(m,a,0,true))
static io_step rf_init(media_io *m)
{
    static const uint8_t setup[][2]={{1,0},{0x2a,0x80},{0x2b,0xa9},{0x2c,1},{0x2d,0xf4},{0x15,0x40},{0x11,0x3d},{0x12,0},{0x13,0},{0x24,0x26},{0x14,0x83}};
    BEGIN(m->pc)
    m->rf_ready=false;
    RD(m->pc,0x37);
    m->version=m->reg_rx;
    if(m->version!=0x91 && m->version!=0x92)return fail(m,ST_ID);
    for(m->i=0;m->i<sizeof setup/sizeof setup[0];++m->i){
        WR(m->pc,setup[m->i][0],setup[m->i][1]);
    }
    m->rf_ready=true;
    END(m->pc);
}
static io_step frame(media_io *m)
{
    BEGIN(m->frame_pc)
    WR(m->frame_pc,1,0);
    WR(m->frame_pc,4,0x7f);
    WR(m->frame_pc,0x0a,0x80);
    for(m->j=0;m->j<m->n;++m->j){WR(m->frame_pc,9,m->frame[m->j]);}
    WR(m->frame_pc,0x0d,m->bits);
    WR(m->frame_pc,1,0x0c);
    WR(m->frame_pc,0x0d,0x80|m->bits);
    m->at=board_ms();
    do {
        RD(m->frame_pc,4);
        if(m->reg_rx&0x20)break;
        if(m->reg_rx&1 || board_ms()-m->at>=25){
            m->error=(m->reg_rx&1)?ST_NO_CARD:ST_TIMEOUT;
            m->frame_pc=0;return IO_DONE;
        }
    } while(true);
    RD(m->frame_pc,6);
    if(m->reg_rx&0xdf)return fail(m,ST_PROTOCOL);
    RD(m->frame_pc,0x0a);
    m->level=m->reg_rx;
    if(!m->level || m->level>sizeof m->reply)return fail(m,ST_LENGTH);
    RD(m->frame_pc,0x0c);
    if(m->reg_rx&7)return fail(m,ST_LENGTH);
    board_select(true,true);
    BYTE(m->frame_pc,0x92,&m->temp);
    for(m->j=0;m->j<m->level;++m->j){
        BYTE(m->frame_pc,m->j+1<m->level?0x92:0,&m->reply[m->j]);
    }
    board_select(true,false);
    END(m->frame_pc);
}
static void add_crc(uint8_t *p,unsigned len)
{
    uint16_t crc=st_crc_a(p,len);p[len]=(uint8_t)crc;p[len+1]=(uint8_t)(crc>>8);
}
#define FRAME(len,b) do {m->n=(len);m->bits=(b);STEP(m->pc,frame(m));}while(0)
static io_step rf_poll(media_io *m)
{
    BEGIN(m->pc)
    if(!m->rf_ready)return fail(m,ST_NOT_READY);
    RD(m->pc,0x37);
    if(m->version!=m->reg_rx)return fail(m,ST_ID);
    m->uid.length=0;m->frame[0]=0x52;
    FRAME(1,7);
    if(m->error!=ST_OK)return IO_FAIL;
    if(m->level!=2)return fail(m,ST_LENGTH);
    m->atqa=m->reply[0];
    for(m->cascade=0;m->cascade<2;++m->cascade){
        m->frame[0]=0x93+2*m->cascade;m->frame[1]=0x20;
        FRAME(2,0);
        if(m->error!=ST_OK)return IO_FAIL;
        if(m->level!=5)return fail(m,ST_LENGTH);
        if(st_rfid_block(m->reply)!=ST_OK)return fail(m,ST_BCC);
        memcpy(m->block,m->reply,5);
        if(m->block[0]==0x88 && m->cascade)return fail(m,ST_LENGTH);
        m->frame[1]=0x70;memcpy(m->frame+2,m->block,5);add_crc(m->frame,7);
        FRAME(9,0);
        if(m->error!=ST_OK)return IO_FAIL;
        if(m->level!=3)return fail(m,ST_LENGTH);
        uint16_t crc=st_crc_a(m->reply,1);
        if(m->reply[1]!=(uint8_t)crc || m->reply[2]!=(uint8_t)(crc>>8))return fail(m,ST_CRC);
        bool more=m->block[0]==0x88;
        if(((m->reply[0]&4)!=0)!=more)return fail(m,ST_PROTOCOL);
        unsigned count=more?3:4;
        memcpy(m->uid.bytes+m->uid.length,m->block+(more?1:0),count);m->uid.length+=count;
        if(!more)break;
    }
    m->frame[0]=0x50;m->frame[1]=0;add_crc(m->frame,2);
    FRAME(4,0);
    if(m->error!=ST_NO_CARD && m->error!=ST_TIMEOUT)return fail(m,ST_PROTOCOL);
    if((m->atqa>>6)!=(m->uid.length==7?1:0))return fail(m,ST_PROTOCOL);
    m->error=ST_OK;
    END(m->pc);
}
void media_begin(media_io *m,media_op op,uint32_t lba,uint8_t data[512])
{
    m->pc=m->cmd_pc=m->frame_pc=m->reg_pc=0;
    m->op=op;m->error=ST_OK;m->lba=lba;m->sector=data;
}
io_step media_step(media_io *m)
{
    io_step r;
    switch(m->op){
    case MEDIA_INIT:r=sd_init(m);break;
    case MEDIA_READ:case MEDIA_WRITE:r=sector(m);break;
    case RADIO_INIT:r=rf_init(m);break;
    default:r=rf_poll(m);break;
    }
    if(r==IO_FAIL){if(m->error==ST_OK)m->error=ST_BUS;board_release();}
    return r;
}
