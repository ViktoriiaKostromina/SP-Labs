#ifndef ST_PERIODIC_H
#define ST_PERIODIC_H
#include <stdint.h>
/* Keep the original phase but discard releases already passed while working.
   The caller then delays until phase+period, strictly after the current tick.
   Unsigned subtraction supports the configured32-bit tick rollover. */
static inline uint32_t st_periodic_phase(uint32_t phase,uint32_t now,uint32_t period)
{
    return phase+((uint32_t)(now-phase)/period)*period;
}
#endif
