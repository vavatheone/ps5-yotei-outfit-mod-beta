#include <assert.h>
#include <stdio.h>
#include "torso_transfer.h"
#include "torso_vm.h"
struct mock { uint8_t memory[16]; unsigned writes,fail_at; int persistent,corrupt_readback; };
static int read_mock(void *ctx,uint64_t address,void *bytes,size_t size) {
    struct mock *m=ctx; memcpy(bytes,m->memory+address,size);
    if (m->corrupt_readback && m->writes==1) ((uint8_t *)bytes)[0]^=1;
    return 0;
}
static int write_mock(void *ctx,uint64_t address,const void *bytes,size_t size) {
    struct mock *m=ctx; m->writes++;
    if (m->fail_at && (m->writes==m->fail_at || (m->persistent && m->writes>m->fail_at))) {
        memcpy(m->memory+address,bytes,size/2); return -1;
    }
    memcpy(m->memory+address,bytes,size); return 0;
}
int main(void) {
    uint64_t cursor=0x1800;
    cursor=torso_vm_cover(cursor,0x1000,0x2000,3);
    cursor=torso_vm_cover(cursor,0x2000,0x3000,3);
    assert(cursor==0x3000);
    assert(torso_vm_cover(0x2000,0x2100,0x3000,3)==0x2000); /* gap */
    assert(torso_vm_cover(0x2000,0x2000,0x3000,1)==0x2000); /* read-only */
    assert(torso_vm_cover(0x2000,0x2000,0x3000,7)==0x2000); /* executable */
    const uint8_t before[]={1,2,3,4,5,6,7,8},after[]={11,12,13,14,15,16,17,18};
    struct torso_span spans[]={{0,4,before,after},{4,4,before+4,after+4}};
    uint8_t scratch[8]; struct mock m={0};
    memcpy(m.memory,before,8);
    assert(!torso_transfer(spans,2,0,read_mock,write_mock,&m,scratch,8));
    assert(!memcmp(m.memory,after,8));
    assert(!torso_transfer(spans,2,1,read_mock,write_mock,&m,scratch,8));
    assert(!memcmp(m.memory,before,8));
    m=(struct mock){0}; memcpy(m.memory,before,8); m.memory[0]=99;
    assert(torso_transfer(spans,2,0,read_mock,write_mock,&m,scratch,8)==1 && !m.writes);
    for (unsigned failure=1;failure<=2;failure++) {
        m=(struct mock){.fail_at=failure}; memcpy(m.memory,before,8);
        assert(torso_transfer(spans,2,0,read_mock,write_mock,&m,scratch,8)==2);
        assert(!memcmp(m.memory,before,8));
    }
    m=(struct mock){.fail_at=2,.persistent=1}; memcpy(m.memory,before,8);
    assert(torso_transfer(spans,2,0,read_mock,write_mock,&m,scratch,8)==3);
    m=(struct mock){0}; memcpy(m.memory,before,8); memcpy(m.memory,after,2);
    assert(!torso_transfer(spans,2,1,read_mock,write_mock,&m,scratch,8));
    assert(!memcmp(m.memory,before,8));
    m=(struct mock){.corrupt_readback=1}; memcpy(m.memory,before,8);
    assert(torso_transfer(spans,2,0,read_mock,write_mock,&m,scratch,8)==2);
    assert(!memcmp(m.memory,before,8));
    puts("torso transfer: apply/restore, refusal, partial failure and rollback tests passed");
    return 0;
}
