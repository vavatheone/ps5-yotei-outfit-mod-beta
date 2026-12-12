#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "retained_cpu_detach.h"
int main(void) {
    struct actor_binding_state before={0},after,expected;
    before.magic=ACTOR_BINDING_MAGIC;before.hero=0x1000100000;before.bound=1;before.status=4;
    before.get_tid=0x800014dd0;before.restored=0;before.private_shader=0xb49a520000;
    before.saved=before.private_shader+0x1000;expected=before;expected.bound=0;
    assert(!retained_cpu_detach_plan(&before,0x1000200000,ACTOR_BINDING_CODE,before.get_tid,&after));
    assert(!memcmp(&after,&expected,sizeof(after)) && before.bound==1 && !after.restored && after.status==4);
    assert(retained_cpu_detach_plan(&before,before.hero,ACTOR_BINDING_CODE,before.get_tid,&after));
    assert(retained_cpu_detach_plan(&before,0,ACTOR_BINDING_CODE,before.get_tid,&after));
    assert(retained_cpu_detach_plan(&before,0x1000200000,0,before.get_tid,&after));
    assert(retained_cpu_detach_plan(&before,0x1000200000,ACTOR_BINDING_CODE,0,&after));
    before.request=2;assert(retained_cpu_detach_plan(&before,0x1000200000,ACTOR_BINDING_CODE,before.get_tid,&after));
    before.request=0;before.status=2;assert(retained_cpu_detach_plan(&before,0x1000200000,ACTOR_BINDING_CODE,before.get_tid,&after));
    puts("stale CPU marker policy checks passed; GPU ownership/restoration facts preserved");
}
