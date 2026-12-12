/* Unused independent material registration round trip at the native post-wait
 * point. No actor, draw or GPU submission references this fixture. */
static void resource_material_control(volatile struct resource_pool_memory *s,uint64_t root,int command) {
    volatile struct resource_material_test *m=&s->material;
    const int cleanup=command==5;
    const uint64_t shader=s->address+MATERIAL_FIXTURE_OFFSET,records=shader+0x100,refs=shader+0x300,objects=shader+0x400;
    m->status=4;
    if (s->owned_pages!=RESOURCE_POOL_TEST_PAGES || s->mapped_pages!=RESOURCE_POOL_TEST_PAGES ||
        !s->address || m->bank>3 || m->count!=9 || !m->register_fn || !m->unregister_fn) return;
    const uint64_t bank=root+0x7d0+(uint64_t)m->bank*32;
    if (!cleanup) {
        m->verified=0;
        if (m->registered || !m->hero || !m->source_mesh || !m->source_shader || !m->source_fx ||
            LOAD64(UINT64_C(0x57c4308),0)!=m->hero ||
            LOAD64(m->hero,0x480)!=m->mesh_set || LOAD64(m->source_mesh,0x10)!=m->source_shader ||
            LOAD64(m->source_shader,0x28)!=m->source_fx ||
            *(volatile uint16_t *)(uintptr_t)(m->source_shader+0x88)!=m->source_handle ||
            *(volatile uint8_t *)(uintptr_t)(m->source_fx+0x1c)!=m->bank ||
            LOAD64(shader,0x28)!=m->source_fx || LOAD64(shader,0x30)!=records || LOAD64(shader,0x70)!=refs ||
            LOAD32(shader,0x38)!=9 || LOAD32(shader,0x78)!=9) return;
        const uint32_t count=LOAD32(bank,0x18);
        if (!count || count>16384) return;
        const uint16_t id=*(volatile uint16_t *)(uintptr_t)(LOAD64(bank,0)+(uint64_t)(count-1)*2);
        if (id>=16384) return;
        const uint32_t handle=(m->bank<<14)|id;
        if (handle==m->source_handle || handle==m->sentinel || handle>=LOAD32(root,0x120)) return;
        const uint64_t slot=LOAD64(root,0x118)+(uint64_t)handle*16;
        if (LOAD64(slot,0) || LOAD64(slot,8)) return;
        m->bank_before=count;m->handle=handle;
        ((void (*)(void *,void *))(uintptr_t)m->register_fn)((void *)(uintptr_t)root,(void *)(uintptr_t)shader);
        m->registered=1;
        m->verified=*(volatile uint16_t *)(uintptr_t)(shader+0x88)==handle &&
            LOAD64(slot,0)==refs && LOAD64(slot,8)==9 && LOAD32(bank,0x18)==count-1;
        for (unsigned i=0;i<3;i++)
            if (LOAD64(records+i*32,0x10)!=objects+i*0x50 || LOAD64(records+i*32,8)!=objects+i*0x50+0x18)
                m->verified=0;
        if (command==6 && m->verified) { m->status=2;return; }
    }
    if (!m->registered) { m->status=3; return; }
    if (LOAD64(ACTOR_BINDING_STATE,0)==ACTOR_BINDING_MAGIC &&
        LOAD32(ACTOR_BINDING_STATE,offsetof(struct actor_binding_state,bound))) return;
    const uint32_t handle=*(volatile uint16_t *)(uintptr_t)(shader+0x88);
    if (handle!=m->handle || handle==m->source_handle || handle>=LOAD32(root,0x120)) return;
    const uint64_t slot=LOAD64(root,0x118)+(uint64_t)handle*16;
    if (LOAD64(slot,0)!=refs || LOAD64(slot,8)!=9) return;
    ((void (*)(void *,void *))(uintptr_t)m->unregister_fn)((void *)(uintptr_t)root,(void *)(uintptr_t)shader);
    m->bank_after=LOAD32(bank,0x18);
    if (LOAD64(slot,0) || LOAD64(slot,8) || m->bank_after!=m->bank_before ||
        *(volatile uint16_t *)(uintptr_t)(shader+0x88)!=m->sentinel) return;
    m->registered=0;
    m->status=(cleanup || m->verified)?3:4;
}
