#include "events.h"
#include "measure.h"
/* One producer per channel. The BSP copies samples under its interrupt mask. */
typedef struct {uint64_t sum;uint32_t n,min,max,last,missed;int32_t lo,hi;} Timing;
static Timing sample[M_COUNT];
void measured(enum metric id,uint32_t start,uint32_t dt,uint32_t period){
    Timing *s=&sample[id];
    if(s->n && period){
        uint32_t gap=start-s->last;int32_t j=(int32_t)(gap-period);
        if(j<s->lo || s->n==1)s->lo=j;
        if(j>s->hi || s->n==1)s->hi=j;
        if(gap>=period*2)s->missed+=gap/period-1;
    }
    if(!s->n || dt<s->min)s->min=dt;
    if(dt>s->max)s->max=dt;
    s->last=start;s->sum+=dt;++s->n;
}
void metric_line(unsigned i){
    static const char *const names[]={"button","adc","rfid","uart","media","export","beat","loop"};
    extern void metrics_lock(bool enter);
    metrics_lock(true);Timing s=sample[i];metrics_lock(false);
    print_line("STAT name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu missed=%lu jmin_us=%ld jmax_us=%ld",
        names[i],(unsigned long)s.n,(unsigned long)s.min,(unsigned long)(s.n?s.sum/s.n:0),(unsigned long)s.max,
        (unsigned long)s.missed,(long)s.lo,(long)s.hi);
}
