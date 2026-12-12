#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#define NATIVE UINT64_C(0x1000000000)
#define OWNED UINT64_C(0xb499f20000)
static uint8_t native[4096],owned[4096];
static uint64_t fail_address,change_address;
static unsigned change_reads;
static int rd(pid_t pid,uint64_t address,void *output,size_t size) {
    (void)pid;
    if (address==fail_address) return 1;
    const uint8_t *source=NULL;
    if (address>=NATIVE && size<=sizeof(native) && address-NATIVE<=sizeof(native)-size) source=native+(address-NATIVE);
    if (address>=OWNED && size<=sizeof(owned) && address-OWNED<=sizeof(owned)-size) source=owned+(address-OWNED);
    if (!source) return 1;
    memcpy(output,source,size);
    if (address==change_address && ++change_reads==2) ((uint8_t *)output)[0]^=1;
    return 0;
}
static uint64_t gpu_pool_q(const uint8_t *p,size_t offset) { uint64_t q;memcpy(&q,p+offset,8);return q; }
static int gpu_pool_cpu_pointer(uint64_t p) { return !(p&7) && p>=NATIVE && p<NATIVE+sizeof(native); }
#include "actor_texture_capture.h"
static void q(uint8_t *p,size_t offset,uint64_t value) { memcpy(p+offset,&value,8); }
static void fixture(int external) {
    memset(native,0,sizeof(native));memset(owned,0,sizeof(owned));
    fail_address=change_address=0;change_reads=0;
    uint8_t *data=external?owned:native;uint64_t base=external?OWNED:NATIVE;
    q(data,0x28,NATIVE+0x800);q(data,0x30,base+0x100);q(data,0x38,9);
    q(data,0x70,base+0x300);q(data,0x78,9);
    q(native,0x800+0xb8,NATIVE+0x900);
    uint32_t count=9;memcpy(native+0x800+0xc0,&count,4);
    for (unsigned i=0;i<9;i++) {
        q(data,0x100+i*32+8,base+0x400+i*0x50+0x18);
        if (external) q(data,0x100+i*32+0x10,base+0x400+i*0x50);
        uint32_t format=0x100601+i;memcpy(data+0x400+i*0x50+0x40,&format,4);
    }
}
int main(void) {
    struct actor_texture_capture c;
    fixture(0);actor_texture_read(1,NATIVE,0,&c);assert(c.valid);
    fixture(1);actor_texture_read(1,OWNED,OWNED,&c);assert(c.valid);
    uint32_t format;memcpy(&format,c.objects[0]+0x40,4);assert(format==0x100601);
    /* The old 0x40-byte object read never populated this format word. */
    actor_texture_read(1,OWNED,0,&c);assert(!c.valid);
    fixture(1);q(owned,0x30,OWNED+0x800000-0x100);actor_texture_read(1,OWNED,OWNED,&c);assert(!c.valid);
    fixture(1);fail_address=OWNED+0x400;actor_texture_read(1,OWNED,OWNED,&c);assert(!c.valid);
    fixture(1);change_address=OWNED+0x418;actor_texture_read(1,OWNED,OWNED,&c);assert(!c.valid);
    fixture(1);change_address=OWNED+0x300;actor_texture_read(1,OWNED,OWNED,&c);assert(!c.valid);
    fixture(1);q(owned,0x38,10);actor_texture_read(1,OWNED,OWNED,&c);assert(!c.valid);
    assert(!actor_texture_pointer(OWNED+0x7ffff8,32,OWNED));
    assert(!actor_texture_pointer(OWNED+1,32,OWNED));
    puts("actor texture capture: external format, bounds, read failures and inconsistent rereads passed");
}
