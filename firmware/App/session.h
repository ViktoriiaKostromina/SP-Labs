#ifndef ST_SESSION_H
#define ST_SESSION_H
#include "rfid.h"

typedef enum { ST_READY, ST_ACTIVE, ST_PAUSED, ST_CLOSED, ST_INTERRUPTED } st_state;
typedef enum { ST_OPEN=1, ST_PAUSE, ST_RESUME, ST_CLOSE } st_action;
typedef struct {
    st_uid uid;
    uint64_t active_ms, pause_ms;
    uint32_t seq;
    uint8_t job;
    st_state state;
    st_action action;
} st_entry;

bool st_live(st_state state);
void st_elapsed(st_entry *entry, uint32_t delta_ms);
bool st_next(const st_entry *current, st_action action, const st_uid *uid,
             uint8_t job, st_entry *next);
#endif
