#include <assert.h>
#include <stdio.h>
#include "torso_presets.h"
struct test { int modes[4]; unsigned presets[4],count; int fail_restore; };
static int step(void *ctx,int mode,unsigned preset) {
    struct test *t=ctx; t->modes[t->count]=mode; t->presets[t->count++]=preset;
    return mode==19 && t->fail_restore;
}
int main(void) {
    assert(torso_next_preset(0)==1 && torso_next_preset(1)==2 && torso_next_preset(2)==0);
    struct test t={0};
    assert(!torso_select_preset(0,1,step,&t) && t.count==1 && t.modes[0]==18 && t.presets[0]==1);
    t=(struct test){0};
    assert(!torso_select_preset(1,2,step,&t) && t.count==2 && t.modes[0]==19 && t.modes[1]==18 && t.presets[1]==2);
    t=(struct test){0};
    assert(!torso_select_preset(2,0,step,&t) && t.count==1 && t.modes[0]==19);
    t=(struct test){.fail_restore=1};
    assert(torso_select_preset(1,2,step,&t) && t.count==1);
    t=(struct test){0};
    assert(!torso_select_preset(2,2,step,&t) && !t.count);
    assert(torso_select_preset(3,2,step,&t) && !t.count);
    puts("torso presets: cycle, original-based transitions, failed restore and idempotence passed");
    return 0;
}
