/* Trace the actual packed-key call, without altering arguments, return value,
 * actor pointers, native flags or GPU-visible data. The entry is also consumed
 * immediately by the original native function. */
#include "draw_trace_shared.h"
#if DRAW_TRACE_CONTEXT
__attribute__((section(".entry"),used,naked))
uint64_t draw_trace_key(uint32_t effect,uint32_t sub,uint64_t entry,uint32_t flags,uint32_t category) {
    /* At this exact native callsite R14 is the c42b10 draw-instance argument.
     * Capture it before any compiler prologue repurposes callee-saved registers. */
    __asm__("mov %r14, %r9; jmp draw_trace_key_context");
}
__attribute__((used,noinline))
static uint64_t draw_trace_key_context(uint32_t effect,uint32_t sub,uint64_t entry,uint32_t flags,uint32_t category,uint64_t context) {
#else
__attribute__((section(".entry"),used,noinline))
uint64_t draw_trace_key(uint32_t effect,uint32_t sub,uint64_t entry,uint32_t flags,uint32_t category) {
#endif
    uintptr_t address;
    __asm__("movabs $0x1122334455667788, %0" : "=r"(address));
    volatile struct draw_trace_state *s=(void *)address;
    __atomic_add_fetch(&s->busy,1,__ATOMIC_SEQ_CST);
    typedef uint64_t (*key_fn)(uint32_t,uint32_t,uint64_t,uint32_t,uint32_t);
    const uint64_t key=((key_fn)(uintptr_t)s->original)(effect,sub,entry,flags,category);
    if (s->magic==DRAW_TRACE_MAGIC) {
        __atomic_add_fetch(&s->total,1,__ATOMIC_RELAXED);
        const uint64_t delta=entry-s->entries;
        const uint32_t index=(uint32_t)(delta/32);
        const unsigned actor=entry>=s->entries && !(delta&31) && delta/32<s->binding_count;
        const volatile uint64_t *binding=(const void *)(uintptr_t)entry;
        const uint64_t definition=binding[0],shader=binding[1];
        const unsigned donor=shader==s->source_shader;
        if (actor) __atomic_add_fetch(&s->actor_hits,1,__ATOMIC_RELAXED);
        if (donor) __atomic_add_fetch(&s->donor_hits,1,__ATOMIC_RELAXED);
        /* Reserve the bounded buffer for the selected shader, not thousands of
         * unrelated body/weapon draws that otherwise consume every slot. */
        if (donor) {
            const uint32_t slot=__atomic_fetch_add(&s->sampled,1,__ATOMIC_RELAXED);
            if (slot<DRAW_TRACE_MAX) {
                volatile struct draw_trace_row *row=&s->rows[slot];
                row->entry=entry;row->definition=definition;row->shader=shader;row->key=key;
                row->effect=effect;row->actor_index=actor?index:UINT32_MAX;
#if DRAW_TRACE_CONTEXT
                row->context=context;
#endif
            }
        }
    }
    __atomic_sub_fetch(&s->busy,1,__ATOMIC_SEQ_CST);return key;
}
