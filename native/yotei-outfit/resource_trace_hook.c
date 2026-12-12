/* Temporary observation immediately after the game's existing streaming wait. */
#include "resource_trace.h"
__attribute__((section(".entry"),used,noinline))
void resource_trace_sync(void *context) {
    uintptr_t state;
    __asm__("movabs $0x1122334455667788, %0" : "=r"(state));
    volatile struct resource_trace *s=(void *)state;
    if (__atomic_add_fetch(&s->busy,1,__ATOMIC_SEQ_CST)!=1) s->overlaps++;
    ((void (*)(void *))(uintptr_t)s->sync_fn)(context);
    const uint64_t tid=((uint64_t (*)(void))(uintptr_t)s->get_tid)();
    if (!s->first_tid) s->first_tid=tid;
    if (s->last_tid && s->last_tid!=tid) s->switches++;
    s->last_tid=tid;
    if ((uintptr_t)context==s->expected_root) {
        const volatile uint32_t *p=context;
        s->job_counts[0]=p[0xe24/4]; s->job_counts[1]=p[0xf1c/4];
        s->job_counts[2]=p[0xffc/4]; s->job_counts[3]=p[0x1094/4];
        s->parent_refs[0]=p[0xed4/4]; s->parent_refs[1]=p[0xfb4/4]; s->parent_refs[2]=p[0x104c/4];
        s->free_pages=p[0xae8/4];
        if (s->job_counts[0] || s->job_counts[1] || s->job_counts[2] || s->job_counts[3]) s->nonempty_jobs++;
        if (s->parent_refs[0]!=1 || s->parent_refs[1]!=1 || s->parent_refs[2]!=1) s->unexpected_refs++;
    } else s->bad_context++;
    s->calls++;
    __atomic_sub_fetch(&s->busy,1,__ATOMIC_SEQ_CST);
}
