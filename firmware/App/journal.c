#include "journal.h"
#include <string.h>

enum { RECORD_BYTES=40, CRC_OFFSET=36 };

static void put(uint8_t *p, uint64_t v, unsigned bytes)
{
    for (unsigned i=0;i<bytes;++i) { p[i]=(uint8_t)v; v>>=8; }
}

static uint64_t get(const uint8_t *p, unsigned bytes)
{
    uint64_t v=0;
    while (bytes) v=(v<<8)|p[--bytes];
    return v;
}

void st_encode(const st_entry *e, uint8_t data[512])
{
    memset(data,0xff,512);
    memcpy(data,"STK1",4);
    data[4]=1; data[5]=(uint8_t)e->action; data[6]=e->uid.length;
    data[7]=e->job; data[8]=(uint8_t)e->state;
    put(data+9,e->seq,4);
    memset(data+13,0,7);
    memcpy(data+13,e->uid.bytes,e->uid.length);
    put(data+20,e->active_ms,8); put(data+28,e->pause_ms,8);
    put(data+CRC_OFFSET,st_crc32(data,CRC_OFFSET),4);
}

st_slot st_decode(const uint8_t data[512], uint32_t seq, st_entry *e)
{
    bool blank=data[0]==0 || data[0]==0xff;
    for(unsigned i=1;blank && i<512;++i) blank=data[i]==data[0];
    if(blank)return ST_SLOT_EMPTY;
    if(memcmp(data,"STK1",4) || data[4]!=1 ||
       (data[6]!=4 && data[6]!=7) || data[7]<1 || data[7]>4 ||
       get(data+9,4)!=seq || get(data+CRC_OFFSET,4)!=st_crc32(data,CRC_OFFSET))
        return ST_SLOT_CORRUPT;
    static const st_state expected[]={ST_READY,ST_ACTIVE,ST_PAUSED,ST_ACTIVE,ST_CLOSED};
    if(data[5]<ST_OPEN || data[5]>ST_CLOSE || data[8]!=expected[data[5]]) return ST_SLOT_CORRUPT;
    for(unsigned i=RECORD_BYTES;i<512;++i) if(data[i]!=0xff)return ST_SLOT_CORRUPT;
    *e=(st_entry){.seq=seq,.job=data[7],.action=(st_action)data[5],.state=(st_state)data[8],
                  .active_ms=get(data+20,8),.pause_ms=get(data+28,8)};
    e->uid.length=data[6]; memcpy(e->uid.bytes,data+13,e->uid.length);
    return ST_SLOT_VALID;
}

st_result st_journal_read(st_journal *j, uint32_t seq, st_slot *slot, st_entry *e)
{
    if(!seq || seq>ST_LOG_COUNT)return ST_LENGTH;
    st_result r=st_sd_read(&j->sd,ST_LOG_FIRST+seq-1,j->sector);
    if(r==ST_OK)*slot=st_decode(j->sector,seq,e);
    return r;
}

st_result st_journal_append(st_journal *j, const st_entry *e)
{
    if(!e->seq || e->seq>ST_LOG_COUNT)return ST_LENGTH;
    st_encode(e,j->sector);
    const uint32_t expected=st_crc32(j->sector,512);
    st_result r=st_sd_write(&j->sd,ST_LOG_FIRST+e->seq-1,j->sector);
    if(r!=ST_OK)return r;
    st_slot slot;st_entry readback;
    r=st_journal_read(j,e->seq,&slot,&readback);
    if(r!=ST_OK)return r;
    return slot==ST_SLOT_VALID && st_crc32(j->sector,512)==expected ? ST_OK : ST_CRC;
}
