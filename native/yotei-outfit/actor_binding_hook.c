/* Actor-binding apply/restore controller. Live entry points default to disabled.
 * Title text may be execute-only: execute type getters, never inspect their
 * opcode bytes from inside the title. */
#include "actor_binding_shared.h"
#include "resource_pool_memory.h"
#define Q(p,o) (*(volatile uint64_t *)((uintptr_t)(p)+(o)))
#define U(p,o) (*(volatile uint32_t *)((uintptr_t)(p)+(o)))
#define H(p,o) (*(volatile uint16_t *)((uintptr_t)(p)+(o)))
#define B(p,o) (*(volatile uint8_t *)((uintptr_t)(p)+(o)))
static int actor_components_safe(uint64_t hero,uint64_t shader) {
    uint64_t component=Q(hero,0x288);
    for (unsigned i=0;component && i<1024;i++) {
        const uint64_t getter=Q(Q(component,0),0x28);
        const uint32_t type=((uint32_t (*)(void *))(uintptr_t)getter)((void *)(uintptr_t)component);
        if (type==0x126 && !(B(component,0xd6)&0x20)) {
            const uint64_t data=Q(component,0x30);
            if (!data || Q(data,0x178)==Q(shader,0x18)) return 0;
        }
        if (type==0x1ad) {
            const uint64_t data=Q(component,0x30),owner=data?Q(data,0x50):0,entry=owner?Q(owner,8):0;
            if (!data || (entry && Q(entry,0x10)==shader)) return 0;
        }
        component=Q(component,0x48);
    }
    return component==0;
}
static int actor_binding_restored(volatile struct actor_binding_state *s) {
    const volatile struct actor_binding_saved *saved=(const void *)(uintptr_t)s->saved;
    const uint64_t reference=s->direct_cache?Q(s->manager,0x30):0,data=reference?Q(reference,0x18):0;
    if (s->direct_cache && !data) return 0;
    for (unsigned i=0;i<s->matches;i++) {
        const uint64_t entry=s->entries+(uint64_t)saved[i].index*32;
        for (unsigned j=0;j<4;j++) if (Q(entry,j*8)!=saved[i].words[j]) return 0;
        if (s->direct_cache && H(data,(uint64_t)(saved[i].index/4)*64+0x30+(saved[i].index%4)*2)!=H(s->source_shader,0x88)) return 0;
    }
    for (unsigned i=0;i<s->nodes*6;i++) if (B(s->auxiliary,i)!=B(s->auxiliary_saved,i)) return 0;
    return 1;
}
__attribute__((section(".entry"),used,noinline))
uint64_t actor_binding_poll(void) {
    uintptr_t state;
    __asm__("movabs $0x1122334455667788, %0" : "=r"(state));
    volatile struct actor_binding_state *s=(void *)state;
    const uint64_t tid=((uint64_t (*)(void))(uintptr_t)s->get_tid)();
    const uint32_t command=s->request;
    if (!command) return tid;
    s->stage=ACTOR_ENTERED;
    volatile struct resource_pool_memory *pool=(void *)(uintptr_t)RESOURCE_POOL_STATE;
    s->status=4;
    if (s->magic!=ACTOR_BINDING_MAGIC || tid!=s->expected_tid || pool->magic!=RESOURCE_POOL_MAGIC ||
        pool->owned_pages!=64 || pool->mapped_pages!=64 || !pool->material.registered ||
        s->private_shader!=pool->address+MATERIAL_FIXTURE_OFFSET || s->hero!=pool->material.hero ||
        s->matches==0 || s->matches>ACTOR_BINDING_MAX || s->nodes!=1795 || s->binding_count>65536 ||
        s->saved!=s->private_shader+0x1000 || s->auxiliary_saved!=s->private_shader+0x2000 ||
        Q(0x57c4308,0)!=s->hero || Q(s->hero,0x480)!=s->mesh_set || Q(s->hero,0x2d8)!=s->manager ||
        Q(s->manager,0x70)!=s->entries || Q(s->manager,0x48)!=s->definition ||
        U(s->definition,8)!=s->binding_count || Q(s->mesh_set,0x28)!=s->auxiliary ||
        Q(s->source_shader,0x28)!=s->fx || Q(s->private_shader,0x28)!=s->fx || U(s->fx,0xe0)!=0 ||
        s->direct_cache!=((B(Q(s->manager,0xc8),0xe)&2)?0u:1u)) goto done;
    if (!actor_components_safe(s->hero,s->source_shader)) { s->status=5;goto done; }
    s->stage=ACTOR_COMPONENTS_OK;
    const uint32_t callbacks=U(s->fx,0x88);const uint64_t callback_table=Q(s->fx,0x90);
    if (callbacks>32) goto done;
    for (unsigned i=0;i<callbacks;i++) if (Q(Q(Q(callback_table,i*8),0),0x20)!=ACTOR_BINDING_NOOP) { s->status=6;goto done; }
    s->stage=ACTOR_CALLBACKS_OK;
    const volatile struct actor_binding_saved *saved=(const void *)(uintptr_t)s->saved;
    for (unsigned i=0;i<s->matches;i++) {
        if (saved[i].index>=s->binding_count) goto done;
        const uint64_t entry=s->entries+(uint64_t)saved[i].index*32,current=Q(entry,8);
        if (Q(entry,0)!=saved[i].words[0] || Q(Q(entry,0),0x10)!=s->source_shader ||
            (current!=s->source_shader && current!=s->private_shader)) goto done;
    }
    typedef void (*replace_fn)(void *,void *,void *);
    s->stage=ACTOR_BINDINGS_OK;
    if (command==1) {
        /* Apply only: leave the private shader bound so the host can observe
         * it and, on a crash, log exactly which half faulted. */
        if (s->bound || !actor_binding_restored(s)) { s->status=7;goto done; }
        s->bound=1;
        s->stage=ACTOR_APPLY_ENTER;
        ((replace_fn)(uintptr_t)s->replace_fn)((void *)(uintptr_t)s->hero,(void *)(uintptr_t)s->source_shader,(void *)(uintptr_t)s->private_shader);
        s->stage=ACTOR_APPLY_RETURN;
        s->seen_private=0;s->cached_private=0;
        const uint64_t reference=s->direct_cache?Q(s->manager,0x30):0,data=reference?Q(reference,0x18):0;
        for (unsigned i=0;i<s->matches;i++) {
            if (Q(s->entries+(uint64_t)saved[i].index*32,8)==s->private_shader) s->seen_private++;
            if (data && H(data,(uint64_t)(saved[i].index/4)*64+0x30+(saved[i].index%4)*2)==pool->material.handle) s->cached_private++;
        }
        s->status=2; /* applied, holding */
        goto done;
    }
    if (command==2) {
        /* Restore only: only valid after a successful apply. */
        if (!s->bound) { s->status=8;goto done; }
        s->stage=ACTOR_RESTORE_ENTER;
        ((replace_fn)(uintptr_t)s->replace_fn)((void *)(uintptr_t)s->hero,(void *)(uintptr_t)s->source_shader,(void *)(uintptr_t)s->source_shader);
        s->stage=ACTOR_RESTORE_RETURN;
        if (actor_binding_restored(s)) { s->bound=0;s->restored=1;s->status=3; }
        else s->status=4;
        goto done;
    }
done:
    __atomic_store_n(&s->request,0,__ATOMIC_RELEASE);return tid;
}
