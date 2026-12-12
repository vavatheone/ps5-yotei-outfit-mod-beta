#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
static uint8_t memory[0x5000];
static int gpu_pool_cpu_pointer(uint64_t address) { return !(address&7) && address>=0x1000 && address<sizeof(memory); }
static int rd(pid_t pid,uint64_t address,void *out,size_t bytes) {
    (void)pid;if (address>sizeof(memory) || bytes>sizeof(memory)-address) return 1;
    memcpy(out,memory+address,bytes);return 0;
}
#include "actor_texture_plans.inc"
static void q(size_t offset,uint64_t value) { memcpy(memory+offset,&value,8); }
int main(void) {
    struct actor_texture_plans capture;const uint64_t effects[]={0x4000};
    q(0x10a0,0x2000);q(0x2000,0x3002);
    const uint8_t plan[]={2,0,0,2,0,0,1,2,1,0};
    memcpy(memory+0x3002,plan,sizeof(plan));
    actor_texture_plans_read(1,0x1000,effects,1,&capture);
    assert(capture.count==1 && capture.table_stable && capture.plans[0].valid);
    assert(capture.plans[0].address==0x3002 && !memcmp(capture.plans[0].raw,plan,sizeof(plan)));
    memory[0x3002]=33;actor_texture_plans_read(1,0x1000,effects,1,&capture);
    assert(!capture.plans[0].valid);
    q(0x2000,0x4fff);actor_texture_plans_read(1,0x1000,effects,1,&capture);
    assert(!capture.plans[0].valid);
    actor_texture_plans_read(1,0x1000,effects,17,&capture);assert(capture.count==0);
    FILE *out=tmpfile();assert(out);actor_texture_plans_json(out,&capture);assert(!ferror(out));fclose(out);
    puts("texture-plan packed alignment, count and read bounds checks passed");
}
