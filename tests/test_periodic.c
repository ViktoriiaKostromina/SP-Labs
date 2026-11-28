#include "periodic.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    assert(st_periodic_phase(100,102,5)==100);
    assert(st_periodic_phase(100,105,5)==105);
    assert(st_periodic_phase(100,131,5)==130);
    assert(st_periodic_phase(0xfffffff0u,9,10)==4);
    assert(st_periodic_phase(0xfffffff0u,0xfffffff5u,10)==0xfffffff0u);
    assert(st_periodic_phase(77,123,1)==123);
    puts("PASS periodic phase: early/exact/overrun releases and32-bit wrap; no scheduler emulation");
    return 0;
}
