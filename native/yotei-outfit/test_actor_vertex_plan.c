#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
static uint8_t memory[0x6000];
static int gpu_pool_cpu_pointer(uint64_t address) { return !(address&7) && address>=0x1000 && address<sizeof(memory); }
static int rd(pid_t pid,uint64_t address,void *out,size_t bytes) {
    (void)pid;if (address>sizeof(memory) || bytes>sizeof(memory)-address) return 1;
    memcpy(out,memory+address,bytes);return 0;
}
#include "actor_vertex_plan.inc"
static void q(size_t offset,uint64_t value) { memcpy(memory+offset,&value,8); }
int main(void) {
    struct actor_vertex_plan capture;q(0x2010,0x3000);q(0x3078,0x4003);q(0x3080,4);q(0x10a8,0x5005);
    const int8_t semantics[]={6,1,-1,4};memcpy(memory+0x4003,semantics,4);
    memory[0x5005+6]=2;memory[0x5005+1]=0;memory[0x5005+4]=5;
    actor_vertex_plan_read(1,0x1000,0x2000,&capture);
    assert(capture.valid && capture.stable && capture.count==4);
    assert(capture.ordinal[0]==2 && capture.ordinal[1]==0 && capture.ordinal[2]==-1 && capture.ordinal[3]==5);
    memory[0x4003]=-2;actor_vertex_plan_read(1,0x1000,0x2000,&capture);assert(!capture.valid);
    memory[0x4003]=64;actor_vertex_plan_read(1,0x1000,0x2000,&capture);assert(!capture.valid);
    q(0x3080,17);actor_vertex_plan_read(1,0x1000,0x2000,&capture);assert(!capture.valid);
    q(0x3080,0);q(0x3078,0);actor_vertex_plan_read(1,0x1000,0x2000,&capture);assert(capture.valid && capture.stable);
    FILE *out=tmpfile();assert(out);actor_vertex_plan_json(out,&capture);assert(!ferror(out));fclose(out);
    puts("vertex-plan packed tables, remapping, native defaults and bounds checks passed");
}
