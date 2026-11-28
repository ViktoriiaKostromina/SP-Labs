#ifndef ST_MONOTONIC_H
#define ST_MONOTONIC_H
#include <stdint.h>
typedef struct {uint32_t last,wraps,backsteps,back_max;} st_clock_extension;
/* Call under the port's interrupt mask. Reads are much less than2^31us apart.
   A small backwards read is held and reported, not reclassified as71minutes. */
static inline uint64_t st_clock_extend(st_clock_extension *s,uint32_t value)
{
    if(value<s->last){
        uint32_t backwards=s->last-value;
        if(backwards>UINT32_MAX/2u)++s->wraps;
        else{
            ++s->backsteps;
            if(backwards>s->back_max)s->back_max=backwards;
            value=s->last;
        }
    }
    s->last=value;
    return ((uint64_t)s->wraps<<32)|value;
}
#endif
