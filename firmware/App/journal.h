#ifndef ST_JOURNAL_H
#define ST_JOURNAL_H
#include "session.h"
#include "sd_sector.h"

enum { ST_LOG_FIRST=128, ST_LOG_COUNT=384 };
typedef enum { ST_SLOT_EMPTY, ST_SLOT_VALID, ST_SLOT_CORRUPT } st_slot;
typedef struct {
    st_sd sd;
    uint8_t sector[512];
} st_journal;

void st_encode(const st_entry *e, uint8_t data[512]);
st_slot st_decode(const uint8_t data[512], uint32_t seq, st_entry *e);
st_result st_journal_read(st_journal *j, uint32_t seq, st_slot *slot, st_entry *e);
st_result st_journal_append(st_journal *j, const st_entry *e);
#endif
