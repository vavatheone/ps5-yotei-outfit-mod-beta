/* FAILED CANDIDATE, retained for research/emulated call-protocol tests only.
 * Enum decoding proves kind 0x12 is Interact, not a verified body target.
 * Injector arming is disabled. See INVESTIGATION.md's latest correction. */
static int body_data_pointer(uint64_t p) {
    return arena_pointer(p) || (p >= UINT64_C(0x8000000000) && p < UINT64_C(0x9000000000) - 0x1000);
}
static int body_valid(volatile struct outfit_control *s) {
    if (!arena_pointer(s->body) || qword(s->body) != s->base + OUTFIT_GADGET_VTABLE ||
        dword(s->body + 12) != UINT32_C(0xbedfad96)) return 0;
    const uint64_t definition = qword(s->body + 0x30);
    return body_data_pointer(definition) && dword(definition + 0x360) == OUTFIT_SPA_BODY_KIND &&
           qword(s->body + 0x608) == UINT64_MAX && qword(s->body + 0x628) == s->body_manager;
}
static uint64_t body_find(uint64_t base, uint64_t manager) {
    if (!arena_pointer(manager) || qword(manager) != base + OUTFIT_GADGET_MANAGER_VTABLE) return 0;
    const uint32_t count = dword(manager + 0x68);
    const uint64_t list = qword(manager + 0x60);
    if (count > 512 || (count && !body_data_pointer(list))) return 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint64_t gadget = qword(list + i * 8);
        if (!arena_pointer(gadget) || qword(gadget) != base + OUTFIT_GADGET_VTABLE ||
            dword(gadget + 12) != UINT32_C(0xbedfad96)) continue;
        const uint64_t definition = qword(gadget + 0x30);
        if (body_data_pointer(definition) && dword(definition + 0x360) == OUTFIT_SPA_BODY_KIND &&
            qword(gadget + 0x608) == UINT64_MAX) return gadget;
    }
    return 0;
}
static int body_profile_valid(volatile struct outfit_control *s, uint64_t profile) {
    if (!body_valid(s)) return 0;
    const uint64_t definition = qword(s->body + 0x30);
    const uint64_t profiles = qword(definition + 0x3e0);
    const uint32_t count = dword(definition + 0x3e8);
    return count > OUTFIT_SPA_PROFILE_INDEX && count < 256 && body_data_pointer(profiles) &&
           profile >= profiles && profile - profiles < (uint64_t)count * 0x138 &&
           (profile - profiles) % 0x138 == 0;
}
static void body_set_profile(volatile struct outfit_control *s, uint64_t profile) {
    /* Match the native default transition-info initializer used at 0xcf0206.
     * It carries no animation-window owner/context and no forced hero pose. */
    struct { uint32_t flags, value, kind, padding; uint64_t context, extra, tail; } info = {0, 0, 0x61, 0, 0, 0, 0};
    ((void (*)(void *, const void *, const void *, void *))(uintptr_t)(s->base + 0xce9740))(
        (void *)(uintptr_t)s->body, (const void *)(uintptr_t)profile, &info, NULL);
}
static void body_off(volatile struct outfit_control *s) {
    /* A native event may have adopted the same attachment after we created it.
     * In that case leave it to the native event's lifecycle. */
    const int native_event = dword(s->base + 0x50927c0) > (s->active ? 1u : 0u);
    if (s->modifier && modifier_valid(s)) set_enabled(s, 0);
    if (!native_event && s->original_profile && body_profile_valid(s, s->original_profile))
        body_set_profile(s, s->original_profile);
    if (s->body_owned && body_valid(s) && !native_event) {
        void *body = (void *)(uintptr_t)s->body;
        ((void (*)(void *, int, void *))(uintptr_t)(s->base + 0xcdf3f0))(body, -1, NULL);
        ((void (*)(void *))(uintptr_t)(s->base + 0xefa300))(body);
    }
    s->body = 0; s->body_manager = 0; s->body_hero = 0;
    s->body_owned = 0; s->body_pending = 0; s->body_ticks = 0;
    s->original_profile = 0; s->spa_profile = 0; s->profile_stable = 0;
    s->active = 0; s->status = OUTFIT_IDLE;
}
static void body_poll(volatile struct outfit_control *s) {
    if ((s->active || s->body_pending) &&
        dword(s->base + 0x50927c0) > (s->active ? 1u : 0u)) {
        body_off(s);
        return;
    }
    if (!s->body_pending && !s->active) return;
    if (!body_profile_valid(s, s->spa_profile) || qword(s->base + OUTFIT_HERO_GLOBAL) != s->body_hero) {
        body_off(s); s->status = OUTFIT_BODY_INVALID; s->failures++;
        return;
    }
    const uint64_t profile = qword(s->body + 0x680);
    if (profile != s->spa_profile) {
        if (body_profile_valid(s, profile)) s->original_profile = profile;
        s->profile_stable = 0;
        body_set_profile(s, s->spa_profile);
    } else s->profile_stable++;
    /* Require three separate samples without having to reapply the profile.
     * A constantly overridden/rejected profile must never hide the armour. */
    if (s->body_pending && s->profile_stable >= 3 && dword(s->body + 0x610) == 2) {
        if (toggle(s)) {
            body_off(s); s->status = OUTFIT_BAD_OBJECT; s->failures++;
        } else {
            s->body_pending = 0; s->status = OUTFIT_HIDDEN;
        }
    } else if (s->body_pending && ++s->body_ticks >= 120) {
        body_off(s); s->status = OUTFIT_BODY_NOT_BOUND; s->failures++;
    }
}
static int body_request(volatile struct outfit_control *s) {
    if (s->active || s->body_pending || s->body_owned) { body_off(s); return 0; }
    const uint64_t hero = qword(s->base + OUTFIT_HERO_GLOBAL);
    if (!arena_pointer(hero) || qword(hero) != s->base + OUTFIT_HERO_VTABLE ||
        dword(hero + 12) != UINT32_C(0xbedfad96)) { s->status = OUTFIT_NO_HERO; return -1; }
    const uint64_t manager = qword(hero + 0x788);
    if (!arena_pointer(manager) || qword(manager) != s->base + OUTFIT_GADGET_MANAGER_VTABLE) {
        s->status = OUTFIT_BODY_INVALID; return -1;
    }
    if (dword(s->base + 0x50927c0)) {
        s->status = OUTFIT_NATIVE_BODY_PRESENT; return -1;
    }
    typedef void *(*ensure_fn)(void *, uint32_t, uint64_t, void *);
    uint64_t cached = body_find(s->base, manager);
    void *body = (void *)(uintptr_t)cached;
    if (!body) body = ((ensure_fn)(uintptr_t)(s->base + 0xd3b1f0))((void *)(uintptr_t)manager,
        OUTFIT_SPA_BODY_KIND, UINT64_MAX, NULL);
    if (!body) { s->status = OUTFIT_BODY_CREATE_FAILED; return -1; }
    s->body = (uintptr_t)body; s->body_manager = manager; s->body_hero = hero;
    s->body_owned = !cached; s->body_pending = 1; s->body_ticks = 0; s->profile_stable = 0;
    if (!body_valid(s)) { body_off(s); s->status = OUTFIT_BODY_INVALID; return -1; }
    const uint64_t profiles = qword(qword(s->body + 0x30) + 0x3e0);
    s->spa_profile = profiles + (uint64_t)OUTFIT_SPA_PROFILE_INDEX * 0x138;
    s->original_profile = qword(s->body + 0x680);
    if (!body_profile_valid(s, s->spa_profile) || !body_profile_valid(s, s->original_profile) ||
        qword(s->spa_profile) != OUTFIT_SPA_PROFILE_HASH || s->original_profile == s->spa_profile) {
        body_off(s); s->status = OUTFIT_BODY_INVALID; return -1;
    }
    body_set_profile(s, s->spa_profile);
    s->status = OUTFIT_BODY_PENDING;
    return 0;
}
