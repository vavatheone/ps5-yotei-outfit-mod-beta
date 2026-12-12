/* In-game pad-read forwarding; native model-group experiment. */
#include <stddef.h>
#include <stdint.h>
#include "control_shared.h"

static inline int arena_pointer(uint64_t pointer) {
    return pointer >= UINT64_C(0x1000000000) && pointer < UINT64_C(0x1026bff000) && !(pointer & 7);
}
static inline uint64_t qword(uint64_t address) { return *(volatile uint64_t *)(uintptr_t)address; }
static inline uint32_t dword(uint64_t address) { return *(volatile uint32_t *)(uintptr_t)address; }

#ifndef OUTFIT_LEGACY_PROFILE_HOOK
#define OUTFIT_LEGACY_PROFILE_HOOK 0
#endif
#if OUTFIT_LEGACY_PROFILE_HOOK
static int modifier_valid(volatile struct outfit_control *s) {
    return arena_pointer(s->modifier) && qword(s->modifier) == s->base + OUTFIT_HIDE_VTABLE &&
           dword(s->modifier + 12) == UINT32_C(0xbedfad96) && dword(s->modifier + 8) == 1;
}
static void set_enabled(volatile struct outfit_control *s, int enabled) {
    ((void (*)(void *, int))(uintptr_t)(s->base + 0xdca3b0))((void *)(uintptr_t)s->modifier, enabled);
    s->active = (uint32_t)enabled;
    s->status = enabled ? OUTFIT_HIDDEN : OUTFIT_IDLE;
}
static int toggle(volatile struct outfit_control *s) {
    const uint64_t hero = qword(s->base + OUTFIT_HERO_GLOBAL);
    if (!arena_pointer(hero) || qword(hero) != s->base + OUTFIT_HERO_VTABLE ||
        dword(hero + 12) != UINT32_C(0xbedfad96)) {
        s->status = OUTFIT_NO_HERO;
        return -1;
    }
    if (s->modifier) {
        if (!modifier_valid(s)) { s->status = OUTFIT_BAD_OBJECT; return -1; }
        if (qword(s->modifier + 0x38) == hero) {
            ((void (*)(void *, uint32_t))(uintptr_t)(s->base + 0xdca630))(
                (void *)(uintptr_t)s->modifier, OUTFIT_ARMOR_MASK);
            set_enabled(s, !s->active);
            return 0;
        }
        /* Our strong reference owns this object. Its hero link is weak and can
         * have been cleared by the engine on a scene transition. */
        set_enabled(s, 0);
        *(volatile uint32_t *)(uintptr_t)(s->modifier + 8) = 0;
        *(volatile uint32_t *)(uintptr_t)(s->modifier + 12) = UINT32_C(0xdeadb0d1);
        ((void (*)(void *))(uintptr_t)(s->base + 0xdca5c0))((void *)(uintptr_t)s->modifier);
        s->modifier = 0;
    }
    void *object = ((void *(*)(size_t))(uintptr_t)(s->base + 0x16aed50))(0x68);
    if (!object) { s->status = OUTFIT_ALLOC_FAILED; return -1; }
    struct { uint64_t pointer; int32_t count; int32_t padding; } empty = {0, 0, 0};
    typedef void (*constructor_fn)(void *, void *, uint32_t, const void *, uint64_t, int);
    /* Preserve BOTH observed spring arguments. The last hash participates in
     * mesh filtering; it is not an arbitrary identity for our owned object. */
    ((constructor_fn)(uintptr_t)(s->base + 0xdc9fb0))(object, (void *)(uintptr_t)hero,
        OUTFIT_ARMOR_MASK, &empty, OUTFIT_NATIVE_FILTER, 1);
    (*(volatile uint32_t *)((uint8_t *)object + 8))++;
    s->modifier = (uintptr_t)object;
    s->hero = hero;
    s->active = 1;
    s->status = OUTFIT_HIDDEN;
    return 0;
}

#include "body_control.inc"
#endif
#include "model_groups.inc"
#include "garment_memory_hook.inc"

__attribute__((section(".entry"), used, noinline))
int outfit_pad_read(int handle, void *data) {
    uintptr_t state;
    __asm__("movabs $0x1122334455667788, %0" : "=r"(state));
    volatile struct outfit_control *s = (void *)state;
    __atomic_add_fetch(&s->busy, 1, __ATOMIC_SEQ_CST);
    const int rc = ((int (*)(int, void *))(uintptr_t)s->original_pad)(handle, data);
    s->calls++;
    s->last_rc = rc;
    s->caller = (uintptr_t)__builtin_return_address(0);
    if (s->get_tid) s->tid = ((uint64_t (*)(void))(uintptr_t)s->get_tid)();
    /* Capture only upward, aligned frame links within the current stack span. */
    const uintptr_t low = (uintptr_t)__builtin_frame_address(0);
    uintptr_t frame = low;
    for (unsigned i = 0; i < 6; i++) {
        if (frame < low || frame - low > 0x10000 || (frame & 7)) break;
        const uintptr_t next = *(const uintptr_t *)frame;
        s->frames[i] = *(const uintptr_t *)(frame + 8);
        if (next <= frame) break;
        frame = next;
    }
    if (rc == 0 && data && ((const uint8_t *)data)[76]) {
        const uint32_t buttons = *(const uint32_t *)data;
        if (s->handle == -1) s->handle = handle;
        if (s->handle == handle) {
            s->buttons = buttons;
            s->connected = 1;
            const uint32_t held = (buttons & OUTFIT_CHORD) == OUTFIT_CHORD;
#if OUTFIT_LEGACY_PROFILE_HOOK
            if (s->mode == OUTFIT_BODY_TOGGLE && s->tid == s->allowed_tid &&
                __atomic_load_n(&s->busy, __ATOMIC_SEQ_CST) == 1) body_poll(s);
            if (s->mode == OUTFIT_BODY_TOGGLE && s->tid == s->allowed_tid &&
                __atomic_load_n(&s->busy, __ATOMIC_SEQ_CST) == 1 && held && !s->chord_held) {
                if (body_request(s)) s->failures++;
                else s->toggles++;
            }
#endif
            if (s->mode == OUTFIT_MODEL_TOGGLE && s->tid == s->allowed_tid &&
                __atomic_load_n(&s->busy, __ATOMIC_SEQ_CST) == 1) {
                model_poll(s);
                const uint32_t torso_held = (buttons & OUTFIT_TORSO_CHORD) == OUTFIT_TORSO_CHORD;
                if (s->mode == OUTFIT_MODEL_TOGGLE && s->torso_enabled && torso_held) {
                    if (!s->torso_held && s->torso_request == s->torso_ack) s->torso_request++;
                    *(uint32_t *)data = buttons & ~OUTFIT_TORSO_CHORD;
                }
                s->torso_held = torso_held;
                /* Size chord wins if both combinations share R3 this frame. */
                if (s->mode == OUTFIT_MODEL_TOGGLE && held && !s->chord_held && !torso_held) {
                    if (model_request(s)) s->failures++;
                    else s->toggles++;
                }
                if (s->mode == OUTFIT_MODEL_TOGGLE && held)
                    *(uint32_t *)data &= ~OUTFIT_CHORD;
                /* Outfit on/off chord: the resident manager reads s->buttons;
                 * the game must not also see R3 + D-pad Left. */
                if ((buttons & OUTFIT_SWITCH_CHORD) == OUTFIT_SWITCH_CHORD)
                    *(uint32_t *)data &= ~OUTFIT_SWITCH_CHORD;
            }
            s->chord_held = held;
        }
    } else if (s->handle == handle) {
        s->connected = 0;
        s->chord_held = 0;
        s->torso_held = 0;
    }
    if (s->command == OUTFIT_CMD_OFF && s->tid == s->allowed_tid &&
        __atomic_load_n(&s->busy, __ATOMIC_SEQ_CST) == 1) {
        int restored = 1;
        if (s->model_active) restored = model_restore(s) == 0;
#if OUTFIT_LEGACY_PROFILE_HOOK
        else if (s->revision >= 2) body_off(s);
        else if (s->modifier && modifier_valid(s)) set_enabled(s, 0);
#endif
        if (restored) {
            s->mode = OUTFIT_TRACE;
            s->command = OUTFIT_CMD_NONE;
        }
    }
#if OUTFIT_LEGACY_PROFILE_HOOK
    if (s->command == OUTFIT_CMD_TEST_ON && s->mode == OUTFIT_BODY_TOGGLE &&
        s->tid == s->allowed_tid && __atomic_load_n(&s->busy, __ATOMIC_SEQ_CST) == 1) {
        if (body_request(s)) s->failures++;
        else s->toggles++;
        s->command = OUTFIT_CMD_NONE;
    }
#endif
    if (s->command == OUTFIT_CMD_MODEL_ON && s->mode == OUTFIT_MODEL_TOGGLE &&
        s->tid == s->allowed_tid && __atomic_load_n(&s->busy, __ATOMIC_SEQ_CST) == 1) {
        if (model_request(s)) s->failures++;
        else s->toggles++;
        s->command = OUTFIT_CMD_NONE;
    }
    if (s->garment_memory_command && s->tid==s->allowed_tid &&
        __atomic_load_n(&s->busy,__ATOMIC_SEQ_CST)==1) garment_memory_poll(s);
    __atomic_sub_fetch(&s->busy, 1, __ATOMIC_SEQ_CST);
    return rc;
}
