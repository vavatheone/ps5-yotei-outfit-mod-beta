/* Replay selected local group states through CSo's native virtual toggle.
 * These calls propagate hierarchy and notify binding/animation clients. */
static int model_cpu(uint64_t p) {
    return arena_pointer(p) || (p >= UINT64_C(0x8000000000) && p < UINT64_C(0x9000000000) - 0x1000);
}
static uint64_t model_source_data(volatile struct outfit_control *s) {
    const uint64_t context = qword(s->model_hero + 0x5d0);
    if (!context) return s->model_alias ? 0 : qword(s->model_hero + 0x30);
    if (!arena_pointer(context) || qword(context + 0x38) != s->model_alias) return 0;
    const uint64_t key = s->model_alias;
    const uint32_t count = dword(s->base + 0x540c470);
    const uint64_t buckets = qword(s->base + 0x540c478);
    if (!count || count > 65536 || !model_cpu(buckets)) return 0;
    const uint32_t hash = (uint32_t)key ^ (uint32_t)(key >> 32);
    uint64_t node = qword(buckets + (uint64_t)(hash % count) * 8);
    for (unsigned i = 0; node && i < 128; i++) {
        if (!arena_pointer(node)) return 0;
        if (qword(node) == key && dword(node + 0x28) == hash) return qword(node + 8);
        node = qword(node + 0x30);
    }
    return 0;
}
static int model_valid(volatile struct outfit_control *s) {
    const uint64_t hero = qword(s->base + OUTFIT_HERO_GLOBAL);
    if (!arena_pointer(hero) || hero != s->model_hero || qword(hero) != s->base + OUTFIT_HERO_VTABLE ||
        dword(hero + 12) != UINT32_C(0xbedfad96) || qword(hero + 0x480) != s->model_mesh ||
        !arena_pointer(s->model_mesh) || qword(s->model_mesh) != hero ||
        qword(s->model_mesh + 8) != s->model_info ||
        dword(s->model_mesh + 0x10) != s->model_preset_nodes ||
        qword(qword(hero) + 0x220) != s->base + 0x14211b0 ||
        dword(hero + 0x518) != s->model_bits || qword(hero + 0x520) != s->model_local ||
        dword(hero + 0x530) != s->model_bits || qword(hero + 0x538) != s->model_effective ||
        !arena_pointer(s->model_local) || s->model_preset_loaded != 1 ||
        s->model_count > OUTFIT_MODEL_GROUP_MAX)
        return 0;
    const uint64_t source = model_source_data(s);
    if (source != s->model_source || !model_cpu(source) || qword(source + 0x90) != s->model_table ||
        dword(source + 0x98) != s->model_bits || !model_cpu(s->model_table)) return 0;
    for (unsigned i = 0; i < s->model_count; i++) {
        const uint32_t index = s->model_target[i].index;
        if (index >= s->model_bits || qword(s->model_table + (uint64_t)index * 0x68) != s->model_target[i].key)
            return 0;
    }
    return 1;
}
static unsigned model_flag(volatile struct outfit_control *s, unsigned index) {
    return (unsigned)((qword(s->model_local + (index / 64) * 8) >> (index % 64)) & 1);
}
static int model_set(volatile struct outfit_control *s, unsigned index, unsigned wanted) {
    if (model_flag(s, index) != wanted) {
        typedef unsigned char (*toggle_group_fn)(void *, int);
        ((toggle_group_fn)(uintptr_t)(s->base + 0x14211b0))((void *)(uintptr_t)s->model_hero, (int)index);
    }
    return model_flag(s, index) == wanted ? 0 : -1;
}
static int model_restore(volatile struct outfit_control *s) {
    if (!s->model_active) return 0;
    if (dword(s->base + 0x50927c0)) { s->model_native_wait = 1; s->model_status = 9; return -1; }
    if (!model_valid(s)) { s->model_status = 3; return -1; }
    int failed = 0;
    for (unsigned i = s->model_count; i > 0; i--)
        if (model_set(s, s->model_target[i - 1].index, s->model_target[i - 1].normal)) failed = 1;
    if (failed) { s->model_status = 5; return -1; }
    s->model_active = 0; s->active = 0; s->model_status = 1; s->status = OUTFIT_IDLE;
    s->model_native_wait = 0;
    return 0;
}
static int model_request(volatile struct outfit_control *s) {
    if (s->model_active) return model_restore(s);
    if (!model_valid(s) || dword(s->base + 0x50927c0)) { s->model_status = 3; return -1; }
    /* Rebuild the delta from the current outfit on every activation. The
     * address-free preset describes the spa state, not one armour baseline. */
    s->model_count = 0;
    for (unsigned index = 0; index < s->model_bits; index++) {
        const unsigned normal = model_flag(s, index);
        const unsigned spa = (s->model_preset_flags[index / 8] >> (index % 8)) & 1;
        if (normal == spa) continue;
        if (s->model_count == OUTFIT_MODEL_GROUP_MAX) { s->model_count = 0; s->model_status = 8; return -1; }
        volatile struct outfit_model_group *target = &s->model_target[s->model_count++];
        target->index = index; target->normal = normal; target->spa = spa;
        target->key = qword(s->model_table + (uint64_t)index * 0x68);
    }
    if (!s->model_count) { s->model_status = 7; return -1; }
    for (unsigned i = 0; i < s->model_count; i++)
        if (model_flag(s, s->model_target[i].index) != s->model_target[i].normal) {
            s->model_status = 4; return -1;
        }
    s->model_active = 1;
    s->model_native_wait = 0;
    for (unsigned i = 0; i < s->model_count; i++) {
        if (model_set(s, s->model_target[i].index, s->model_target[i].spa)) {
            (void)model_restore(s); s->model_status = 5; return -1;
        }
    }
    s->active = 1; s->model_status = 2; s->status = OUTFIT_HIDDEN;
    return 0;
}
static void model_poll(volatile struct outfit_control *s) {
    /* A native cinematic may temporarily replace bindings. Keep our original
     * baseline intact while that event owns the appearance; never recapture
     * a partially reset spa state as a new equipped outfit. */
    if (s->model_active && dword(s->base + 0x50927c0)) {
        s->model_native_wait = 1; s->model_status = 9;
        return;
    }
    /* Respawn can replace only the alias/table or effective buffer while the
     * hero and local buffer addresses remain unchanged. Validate even OFF:
     * otherwise a stale inactive configuration appears armed indefinitely. */
    if (!model_valid(s)) {
        s->model_active = 0; s->active = 0; s->mode = OUTFIT_TRACE; s->model_status = 3;
        s->model_count = 0; s->model_preset_loaded = 0;
        s->model_native_wait = 0;
        return;
    }
    if (!s->model_active) return;
    if (s->model_native_wait) {
        /* End of a cinematic: restore the entire saved outfit delta first.
         * A later hotkey can apply the spa preset from a clean baseline. */
        if (!model_restore(s)) s->model_status = 10;
        return;
    }
    for (unsigned i = 0; i < s->model_count; i++)
        if (model_flag(s, s->model_target[i].index) != s->model_target[i].spa) {
            /* Partial native resets (e.g. only mask becoming visible) must
             * restore the saved armour/body groups, not silently abandon them.
             * Otherwise the next activation saves a mask-only baseline. */
            if (!model_restore(s)) s->model_status = 10;
            return;
        }
}
