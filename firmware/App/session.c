#include "session.h"

bool st_live(st_state state)
{
    return state == ST_ACTIVE || state == ST_PAUSED;
}

void st_elapsed(st_entry *entry, uint32_t delta_ms)
{
    if (entry->state == ST_ACTIVE) entry->active_ms += delta_ms;
    if (entry->state == ST_PAUSED) entry->pause_ms += delta_ms;
}

bool st_next(const st_entry *current, st_action action, const st_uid *uid,
             uint8_t job, st_entry *next)
{
    *next = *current;
    switch (action) {
    case ST_OPEN:
        if (st_live(current->state) || !uid ||
            (uid->length != 4 && uid->length != 7) || job < 1 || job > 4) return false;
        *next = (st_entry){.uid=*uid, .job=job, .state=ST_ACTIVE, .seq=current->seq};
        break;
    case ST_PAUSE:
        if (current->state != ST_ACTIVE) return false;
        next->state = ST_PAUSED;
        break;
    case ST_RESUME:
        if (current->state != ST_PAUSED) return false;
        next->state = ST_ACTIVE;
        break;
    case ST_CLOSE:
        if (!st_live(current->state)) return false;
        next->state = ST_CLOSED;
        break;
    default:
        return false;
    }
    next->action = action;
    ++next->seq;
    return true;
}
