#include "monotonic.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    st_clock_extension s={0};
    assert(st_clock_extend(&s,1000)==1000);
    assert(st_clock_extend(&s,999)==1000);
    assert(s.wraps==0 && s.backsteps==1 && s.back_max==1);
    assert(st_clock_extend(&s,995)==1000);
    assert(s.backsteps==2 && s.back_max==5);
    assert(st_clock_extend(&s,1001)==1001);
    s=(st_clock_extension){.last=0xfffffff0u};
    assert(st_clock_extend(&s,16)==UINT64_C(4294967312));
    assert(st_clock_extend(&s,20)==UINT64_C(4294967316));
    assert(s.wraps==1 && s.backsteps==0);
    puts("PASS runtime clock: small reversal held/reported, real32-bit rollover extended");
    return 0;
}
