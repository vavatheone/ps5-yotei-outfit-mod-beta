/* Owned, unbound GPU-memory preparation. Called after the real streaming wait. */
#include "resource_pool_memory.h"
#include "gpu_pool.h"
#include "actor_binding_shared.h"
#define LOAD64(p,o) (*(volatile uint64_t *)((uintptr_t)(p)+(o)))
#define LOAD32(p,o) (*(volatile uint32_t *)((uintptr_t)(p)+(o)))
#include "material_control.inc"
__attribute__((section(".entry"),used,noinline))
uint64_t resource_pool_test(void) {
    uintptr_t state;
    __asm__("movabs $0x1122334455667788, %0" : "=r"(state));
    volatile struct resource_pool_memory *s=(void *)state;
    const uint64_t tid=((uint64_t (*)(void))(uintptr_t)s->get_tid)();
    uint32_t command=s->request;
    if (!command) return tid;
    const uint64_t root=s->root,bytes=RESOURCE_POOL_TEST_PAGES*GPU_POOL_PAGE_BYTES;
    if (s->magic!=RESOURCE_POOL_MAGIC || tid!=s->expected_tid || root!=UINT64_C(0x7550f20) ||
        LOAD32(root,0xe24) || LOAD32(root,0xf1c) || LOAD32(root,0xffc) || LOAD32(root,0x1094) ||
        LOAD32(root,0xed4)!=1 || LOAD32(root,0xfb4)!=1 || LOAD32(root,0x104c)!=1 ||
        LOAD32(root,0xaf0)!=GPU_POOL_PAGES) { s->status=4; goto complete; }
    if (command==4 || command==5 || command==6) { resource_material_control(s,root,command); goto complete; }
    if (s->material.registered) { s->status=4; goto complete; }
    typedef int32_t (*batch_fn)(struct resource_pool_map *,int32_t,int32_t *,int32_t);
    struct resource_pool_map entries[RESOURCE_POOL_TEST_PAGES];
    if (command==1 || command==3) {
        if (s->owned_pages || s->address) { s->status=4; goto complete; }
        const uint32_t count=LOAD32(root,0xae8);
        /* Deferred retirement credits the byte budget before physical IDs
         * rejoin the free list. Preserve its independent native accounting. */
        if (count<RESOURCE_POOL_TEST_PAGES || count>GPU_POOL_PAGES || LOAD64(root,0x6f0)<bytes ||
            LOAD64(root,0x6f0)>GPU_POOL_PAGES*GPU_POOL_PAGE_BYTES) {
            s->status=4; goto complete;
        }
        const volatile uint16_t *ids=(const void *)(uintptr_t)LOAD64(root,0xae0);
        for (unsigned i=0;i<RESOURCE_POOL_TEST_PAGES;i++) {
            s->ids[i]=ids[count-RESOURCE_POOL_TEST_PAGES+i];
            if (s->ids[i]>=GPU_POOL_PAGES) { s->status=4; goto complete; }
            for (unsigned j=0;j<i;j++) if (s->ids[j]==s->ids[i]) { s->status=4; goto complete; }
        }
        s->before_pages=count;
        s->address=((uint64_t (*)(void *,uint32_t,uint32_t))(uintptr_t)s->reserve_fn)(
            (void *)(uintptr_t)(root+0xab0),(uint32_t)bytes,(uint32_t)GPU_POOL_PAGE_BYTES);
        if (!s->address) { s->status=4; goto complete; }
        if (!gpu_pool_span_valid(s->address,bytes) || (s->address&(GPU_POOL_PAGE_BYTES-1))) { s->status=4; goto complete; }
        if (LOAD32(root,0xae8)!=count) { s->status=4; goto release_virtual; }
        for (unsigned i=0;i<RESOURCE_POOL_TEST_PAGES;i++)
            if (ids[count-RESOURCE_POOL_TEST_PAGES+i]!=s->ids[i]) { s->status=4; goto release_virtual; }
        s->owned_pages=RESOURCE_POOL_TEST_PAGES;
        LOAD32(root,0xae8)=count-RESOURCE_POOL_TEST_PAGES;
        LOAD64(root,0x6f0)-=bytes;
        for (unsigned i=0;i<RESOURCE_POOL_TEST_PAGES;i++) {
            entries[i].start=s->address+i*GPU_POOL_PAGE_BYTES;
            entries[i].offset=LOAD64(root,0xad8)+(uint64_t)s->ids[i]*GPU_POOL_PAGE_BYTES;
            entries[i].length=GPU_POOL_PAGE_BYTES; entries[i].protection=0xd3;
            entries[i].operation=0; entries[i].type=0; entries[i].reserved=0;
        }
        int32_t processed=-1;
        s->rc=((batch_fn)(uintptr_t)s->batch_fn)(entries,RESOURCE_POOL_TEST_PAGES,&processed,0x10);
        s->processed=processed;
        if (processed<0 || processed>(int32_t)RESOURCE_POOL_TEST_PAGES) {
            s->mapped_pages=UINT32_MAX; s->status=4; goto complete;
        }
        s->mapped_pages=(uint32_t)processed;
        s->status=4;
        if (!s->rc && processed==(int32_t)RESOURCE_POOL_TEST_PAGES) {
            volatile uint8_t *first=(void *)(uintptr_t)s->address,*last=first+bytes-4096;
            s->probe_ok=1;
            for (unsigned i=0;i<4096;i++) { first[i]=(uint8_t)(i*37u); last[i]=(uint8_t)(i*79u+13u); }
            for (unsigned i=0;i<4096;i++)
                if (first[i]!=(uint8_t)(i*37u) || last[i]!=(uint8_t)(i*79u+13u)) s->probe_ok=0;
            if (s->probe_ok) {
                s->status=2;
                if (command==3) { s->after_pages=LOAD32(root,0xae8); goto complete; }
            }
        }
    } else if (command!=2) { s->status=4; goto complete; }
    /* No GPU command ever references this allocation. It can be unmapped now,
     * without borrowing a texture's deferred-retirement/refcount record. */
    if (s->mapped_pages) {
        if (s->mapped_pages>RESOURCE_POOL_TEST_PAGES) { s->status=4; goto complete; }
        entries[0].start=s->address; entries[0].offset=0;
        entries[0].length=s->mapped_pages*GPU_POOL_PAGE_BYTES;
        entries[0].protection=0; entries[0].operation=1; entries[0].type=0; entries[0].reserved=0;
        int32_t processed=-1;
        const int32_t rc=((batch_fn)(uintptr_t)s->batch_fn)(entries,1,&processed,0x10);
        if (rc || processed!=1) { s->rc=rc; s->status=4; goto complete; }
        s->mapped_pages=0;
    }
    if (s->owned_pages) {
        const uint32_t count=LOAD32(root,0xae8);
        if (s->owned_pages!=RESOURCE_POOL_TEST_PAGES || count>GPU_POOL_PAGES-RESOURCE_POOL_TEST_PAGES ||
            LOAD64(root,0x6f0)>GPU_POOL_PAGES*GPU_POOL_PAGE_BYTES-bytes) { s->status=4; goto complete; }
        volatile uint16_t *ids=(void *)(uintptr_t)LOAD64(root,0xae0);
        for (unsigned i=0;i<count;i++)
            for (unsigned j=0;j<RESOURCE_POOL_TEST_PAGES;j++)
                if (ids[i]==s->ids[j]) { s->status=4; goto complete; }
        s->release_before=count;
        for (unsigned i=0;i<RESOURCE_POOL_TEST_PAGES;i++) ids[count+i]=s->ids[i];
        LOAD64(root,0x6f0)+=bytes;
        LOAD32(root,0xae8)=count+RESOURCE_POOL_TEST_PAGES;
        s->owned_pages=0;
    }
release_virtual:
    if (s->address) {
        ((void (*)(void *,uint64_t))(uintptr_t)s->release_fn)((void *)(uintptr_t)(root+0xab0),s->address);
        s->released_address=s->address; s->address=0;
    }
    s->after_pages=LOAD32(root,0xae8);
    if (command==2 || s->status==2) s->status=3;
complete:
    __atomic_store_n(&s->request,0,__ATOMIC_RELEASE);
    return tid;
}
