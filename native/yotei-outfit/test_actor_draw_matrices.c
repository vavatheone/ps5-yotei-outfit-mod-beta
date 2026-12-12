/* Guard diagnostic reads and ABI offsets with synthetic, bounded memory. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
static uint8_t memory[0x10000],entries[4341*32];
static uint64_t changed_owner;
static unsigned owner_reads,matrix_reads;
static int gpu_pool_cpu_pointer(uint64_t address) { return address>=0x1000 && address<sizeof(memory); }
static int rd(pid_t pid,uint64_t address,void *output,size_t size) {
    (void)pid;
    if (address>sizeof(memory) || size>sizeof(memory)-address) return 1;
    if (address==0x1068 && changed_owner && ++owner_reads==2) {
        memcpy(output,&changed_owner,8);return 0;
    }
    if (size==48 || size==64) matrix_reads++;
    memcpy(output,memory+address,size);return 0;
}
static void actor_info_hex(FILE *out,const uint8_t *bytes,size_t count) {
    for (size_t i=0;i<count;i++) fprintf(out,"%02x",bytes[i]);
}
#include "actor_draw_matrices.inc"
static void q(size_t offset,uint64_t value) { memcpy(memory+offset,&value,8); }
static void setup(void) {
    memset(memory,0,sizeof(memory));memset(entries,0,sizeof(entries));
    changed_owner=0;owner_reads=0;matrix_reads=0;
    q(0x1048,0x2000);q(0x1068,0x3000);q(0x2010,0x4000);q(0x3268,0x5000);
    const uint16_t indices[]={2,3};
    memcpy(entries+4282*32+0x1c,indices,sizeof(indices));
    memset(memory+0x4000+2*48,0x12,48);memset(memory+0x5000+3*64,0x34,64);
}
int main(void) {
    struct actor_draw_matrix_capture capture;
    setup();actor_draw_matrices_read(1,0x1000,0x3000,entries,4341,&capture);
    assert(capture.chains_readable && capture.identity_stable && capture.count==5);
    const struct actor_draw_matrix_sample *sample=&capture.samples[1];
    assert(sample->binding_index==4282 && sample->source_index==2 && sample->actor_index==3);
    assert(sample->source_address==0x4060 && sample->actor_address==0x50c0);
    assert(sample->source_readable && sample->actor_readable && sample->source[47]==0x12 && sample->actor[63]==0x34);
    setup();memset(entries+0x1c,0xff,4);
    actor_draw_matrices_read(1,0x1000,0x3000,entries,1,&capture);
    assert(capture.count==1 && matrix_reads==0 && !capture.samples[0].source_readable && !capture.samples[0].actor_readable);
    setup();changed_owner=0x6000;
    actor_draw_matrices_read(1,0x1000,0x3000,entries,4341,&capture);
    assert(capture.chains_readable && !capture.identity_stable);
    setup();q(0x1068,0x6000);
    actor_draw_matrices_read(1,0x1000,0x3000,entries,4341,&capture);
    assert(!capture.chains_readable && capture.count==0 && matrix_reads==0);
    setup();q(0x2010,0xfff0);
    actor_draw_matrices_read(1,0x1000,0x3000,entries,1,&capture);
    assert(!capture.samples[0].source_readable && capture.samples[0].actor_readable);
    FILE *out=tmpfile();assert(out);actor_draw_matrices_json(out,&capture);assert(!ferror(out));fclose(out);
    puts("draw-matrix diagnostic address, bounds, read-failure and identity checks passed");
}
