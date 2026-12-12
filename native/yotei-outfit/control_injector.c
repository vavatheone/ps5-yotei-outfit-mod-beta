/* Standalone visual-only control. The default ELF installs an input observer;
 * the arm variant enables the already-inspected game-thread callback. */
#include <stddef.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <unistd.h>
#include <signal.h>
#include <math.h>
#include <time.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
#include "control_shared.h"
/* Marker (game pid) while an imported garment preview has model_active cleared. */
#define OUTFIT_GARMENT_ACTIVE "/data/yotei-outfit/garment-active"
#ifndef REQUEST_MODE
#define REQUEST_MODE 0
#endif
#ifndef OUTFIT_ALLOW_BODY_TEST
#define OUTFIT_ALLOW_BODY_TEST 0
#endif
#ifndef OUTFIT_ALLOW_MODEL_TEST
#define OUTFIT_ALLOW_MODEL_TEST 1
#endif
#ifndef OUTFIT_RESIDENT
#define OUTFIT_RESIDENT 0
#endif
#ifndef OUTFIT_MANAGER
#define OUTFIT_MANAGER 0
#endif
#ifndef OUTFIT_ALLOW_ACTOR_TEST
#define OUTFIT_ALLOW_ACTOR_TEST 0
#endif
#ifndef OUTFIT_MESH_CPU_TEST
#define OUTFIT_MESH_CPU_TEST 0
#endif
#ifndef OUTFIT_MESH_EQUIP_TEST
#define OUTFIT_MESH_EQUIP_TEST 0
#endif
#ifndef OUTFIT_MESH_REGISTER_TEST
#define OUTFIT_MESH_REGISTER_TEST 0
#endif
#ifndef OUTFIT_MESH_DRAW_TRACE
#define OUTFIT_MESH_DRAW_TRACE 0
#endif
#ifndef OUTFIT_TEXTURE_BIND_TRACE
#define OUTFIT_TEXTURE_BIND_TRACE 0
#endif
#ifndef OUTFIT_VERTEX_BIND_TRACE
#define OUTFIT_VERTEX_BIND_TRACE 0
#endif
#ifndef OUTFIT_TRANSFORM_TRACE
#define OUTFIT_TRANSFORM_TRACE 0
#endif
#ifndef OUTFIT_ALPHA_BIND_TEST
#define OUTFIT_ALPHA_BIND_TEST 0
#endif
#ifndef OUTFIT_TEXTURE_BIND_TRACE_SLOT
#define OUTFIT_TEXTURE_BIND_TRACE_SLOT 0
#endif
#if OUTFIT_TEXTURE_BIND_TRACE_SLOT < 0 || OUTFIT_TEXTURE_BIND_TRACE_SLOT > 8
#error Texture trace slot must be in0..8
#endif
#if OUTFIT_TRANSFORM_TRACE && (!OUTFIT_MESH_DRAW_TRACE || OUTFIT_VERTEX_BIND_TRACE || OUTFIT_TEXTURE_BIND_TRACE)
#error Transform trace requires an exclusive draw-trace window
#endif
#ifndef OUTFIT_MESH_PREVIEW_SECONDS
#define OUTFIT_MESH_PREVIEW_SECONDS 60
#endif
#if OUTFIT_MESH_PREVIEW_SECONDS < 0 || OUTFIT_MESH_PREVIEW_SECONDS > 60
#error Mesh preview hold must be between zero and60 seconds
#endif
#if OUTFIT_MESH_PREVIEW_SECONDS == 0 && !OUTFIT_MESH_DRAW_TRACE && !OUTFIT_SLOT_EQUIP
#error Zero additional preview hold is allowed only for a bounded draw-trace diagnostic
#endif
#if OUTFIT_VERTEX_BIND_TRACE && (!OUTFIT_MESH_DRAW_TRACE || OUTFIT_TEXTURE_BIND_TRACE)
#error Vertex trace requires the draw-trace window and excludes simultaneous texture tracing
#endif
#if OUTFIT_TEXTURE_BIND_TRACE && !OUTFIT_MESH_DRAW_TRACE
#error OUTFIT_TEXTURE_BIND_TRACE requires OUTFIT_MESH_DRAW_TRACE
#endif
#ifndef OUTFIT_MESH_DRAW_FILTER
#define OUTFIT_MESH_DRAW_FILTER 0
#endif
extern const uint8_t outfit_hook_blob_start[], outfit_hook_blob_end[];
typedef struct { uint8_t bytes[0x60]; } app_info_t;
int sceKernelGetAppInfo(pid_t, app_info_t *);

static pid_t find_game(void) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t size = 0;
    if (sysctl(mib, 4, NULL, &size, NULL, 0) || !size) return 0;
    size += size / 4;
    uint8_t *bytes = malloc(size);
    if (!bytes || sysctl(mib, 4, bytes, &size, NULL, 0)) { free(bytes); return 0; }
    pid_t pid = 0;
    for (size_t off = 0; off + sizeof(int) <= size;) {
        const struct kinfo_proc *p = (const void *)(bytes + off);
        if (p->ki_structsize <= 0 || (size_t)p->ki_structsize > size - off) break;
        app_info_t info = {{0}};
        if (strstr(p->ki_comm, "eboot") && !sceKernelGetAppInfo(p->ki_pid, &info))
            for (unsigned i = 0; i + 9 <= sizeof(info); i++)
                if (!memcmp(info.bytes + i, "PPSA26344", 9)) pid = p->ki_pid;
        off += (size_t)p->ki_structsize;
    }
    free(bytes);
    return pid;
}
static int rd(pid_t pid, uint64_t address, void *data, size_t size) {
    return mdbg_copyout(pid, (intptr_t)address, data, size);
}
static int wr(pid_t pid, uint64_t address, const void *data, size_t size) {
    if (!kernel_proc_copyin(pid, data, (intptr_t)address, size)) return 0;
    return mdbg_copyin(pid, data, (intptr_t)address, size);
}
static uint64_t kernel_symbol(pid_t pid, const char *name) {
    static const char *const libraries[] = {"libkernel.sprx", "libkernel_sys.sprx", "libkernel_web.sprx"};
    for (unsigned i = 0; i < 3; i++) {
        uint32_t handle;
        if (!kernel_dynlib_handle(pid, libraries[i], &handle)) {
            const intptr_t address = kernel_dynlib_dlsym(pid, handle, name);
            if (address) return (uint64_t)address;
        }
    }
    return 0;
}
static void report_threads(pid_t pid, uint64_t tid) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID | KERN_PROC_INC_THREAD, (int)pid};
    size_t size = 0;
    if (sysctl(mib, 4, NULL, &size, NULL, 0) || !size) return;
    size += size / 4;
    uint8_t *bytes = malloc(size);
    if (!bytes || sysctl(mib, 4, bytes, &size, NULL, 0)) { free(bytes); return; }
    for (size_t off = 0; off + sizeof(int) <= size;) {
        const struct kinfo_proc *p = (const void *)(bytes + off);
        if (p->ki_structsize <= 0 || (size_t)p->ki_structsize > size - off) break;
        if ((uint64_t)p->ki_tid == tid)
            printf("INPUT THREAD tid=%d name=%.*s%.*s comm=%.*s\n", p->ki_tid,
                (int)sizeof(p->ki_tdname), p->ki_tdname,
                (int)sizeof(p->ki_moretdname), p->ki_moretdname, (int)sizeof(p->ki_comm), p->ki_comm);
        off += (size_t)p->ki_structsize;
    }
    free(bytes);
}
static void report(pid_t pid, const struct outfit_control *s) {
    printf("CONTROL pid=%d mode=%u calls=%lu tid=%lu handle=%d connected=%u buttons=%#x rc=%d\n",
        (int)pid, s->mode, (unsigned long)s->calls, (unsigned long)s->tid,
        s->handle, s->connected, s->buttons, s->last_rc);
    printf("APPEARANCE active=%u status=%u modifier=%#lx hero=%#lx toggles=%lu failures=%lu\n",
        s->active, s->status, (unsigned long)s->modifier, (unsigned long)s->hero,
        (unsigned long)s->toggles, (unsigned long)s->failures);
    printf("BODY revision=%u owned=%u pending=%u pointer=%#lx manager=%#lx code_bytes=%u\n",
        s->revision, s->body_owned, s->body_pending, (unsigned long)s->body,
        (unsigned long)s->body_manager, s->code_size);
    printf("BODY PROFILE original=%#lx requested=%#lx stable_samples=%u\n",
        (unsigned long)s->original_profile, (unsigned long)s->spa_profile, s->profile_stable);
    printf("MODEL groups=%u active=%u status=%u source=%#lx\n", s->model_count,
        s->model_active, s->model_status, (unsigned long)s->model_source);
    printf("MODEL native_event_wait=%u\n", s->model_native_wait);
    if (s->revision>=8) printf("TORSO enabled=%u request=%u ack=%u active=%u status=%u held=%u\n",
        s->torso_enabled,s->torso_request,s->torso_ack,s->torso_active,s->torso_status,s->torso_held);
    if (s->revision>=10) printf("GARMENT memory command=%u status=%u rc=%#x address=%#lx bytes=%#lx\n",
        s->garment_memory_command,s->garment_memory_status,(unsigned)s->garment_memory_rc,
        (unsigned long)s->garment_memory_address,(unsigned long)s->garment_memory_bytes);
    for (unsigned i = 0; i < 6; i++)
        if (s->frames[i]) printf("FRAME[%u]=%#lx image=%#lx\n", i,
            (unsigned long)s->frames[i], (unsigned long)(s->frames[i] - s->base));
    report_threads(pid, s->tid);
}
static uint64_t code_hash(const uint8_t *bytes, size_t size) {
    uint64_t hash = UINT64_C(0xcbf29ce484222325);
    for (size_t i = 0; i < size; i++) hash = (hash ^ bytes[i]) * UINT64_C(0x100000001b3);
    return hash;
}
static size_t prepared_blob(uint8_t *code) {
    const size_t size = (size_t)(outfit_hook_blob_end - outfit_hook_blob_start);
    if (!size || size > 0x1000) return 0;
    memcpy(code, outfit_hook_blob_start, size);
    unsigned patched = 0;
    for (size_t i = 0; i + 8 <= size; i++) {
        uint64_t value;
        memcpy(&value, code + i, 8);
        if (value == OUTFIT_CONTROL_PLACEHOLDER) {
            value = OUTFIT_CONTROL_STATE;
            memcpy(code + i, &value, 8); patched++;
        }
    }
    return patched == 1 ? size : 0;
}
static int upgrade_observer(pid_t pid, struct outfit_control *s) {
    if (s->revision>=10 && (s->garment_memory_bytes || s->garment_memory_command)) {
        puts("Release owned garment test memory before observer replacement"); return 1;
    }
    if (s->mode || s->active || s->body_owned || s->body_pending || s->model_active) {
        puts("Restore/disarm the current experiment before replacing the observer"); return 1;
    }
    uint8_t old[0x1000], next[0x1000], check[0x1000];
    const size_t old_size = s->revision >= 2 ? s->code_size : 1296;
    const uint64_t old_hash = s->revision >= 2 ? s->code_hash : UINT64_C(0xb1305ed99c816b75);
    const size_t next_size = prepared_blob(next);
    if (!old_size || old_size > sizeof(old) || !next_size ||
        rd(pid, OUTFIT_CONTROL_CODE, old, old_size) || code_hash(old, old_size) != old_hash) {
        puts("Resident observer fingerprint differs; no code replaced"); return 1;
    }
    const uint64_t got = s->base + OUTFIT_PAD_GOT;
    if (wr(pid, got, &s->original_pad, 8)) return 1;
    uint64_t previous = UINT64_MAX;
    unsigned quiet = 0;
    for (unsigned i = 0; i < 30 && quiet < 3; i++) {
        usleep(100000);
        if (rd(pid, OUTFIT_CONTROL_STATE, s, sizeof(*s))) return 1;
        quiet = !s->busy && s->calls == previous ? quiet + 1 : 0;
        previous = s->calls;
    }
    if (quiet < 3) { puts("Observer did not quiesce; original input forwarding remains restored"); return 1; }
    s->mode = OUTFIT_TRACE; s->active = 0;
    s->body = 0; s->body_manager = 0; s->body_hero = 0;
    s->body_owned = 0; s->body_pending = 0; s->body_ticks = 0;
    if (s->revision<8) {
        s->torso_enabled=0; s->torso_held=0; s->torso_request=0;
        s->torso_ack=0; s->torso_status=0; s->torso_active=0;
    }
    if (s->revision<10) memset((uint8_t *)s+offsetof(struct outfit_control,garment_alloc_fn),0,
        sizeof(*s)-offsetof(struct outfit_control,garment_alloc_fn));
    else if (s->revision<11) memset((uint8_t *)s+offsetof(struct outfit_control,garment_available_fn),0,
        sizeof(*s)-offsetof(struct outfit_control,garment_available_fn));
    s->revision = OUTFIT_CONTROL_REVISION;
    s->original_profile = 0; s->spa_profile = 0; s->profile_stable = 0;
    s->model_active = 0; s->model_count = 0; s->model_status = 0;
    s->model_preset_loaded = 0;
    s->model_native_wait = 0;
    s->code_size = (uint32_t)next_size; s->code_hash = code_hash(next, next_size);
    if (kernel_mprotect(pid, 0x757c000, 0x4000, 7) || wr(pid, OUTFIT_CONTROL_CODE, next, next_size) ||
        rd(pid, OUTFIT_CONTROL_CODE, check, next_size) || memcmp(next, check, next_size) ||
        wr(pid, OUTFIT_CONTROL_STATE, s, sizeof(*s))) {
        puts("Observer update failed; original input GOT remains restored"); return 1;
    }
    const uint64_t hook = OUTFIT_CONTROL_CODE;
    if (wr(pid, got, &hook, 8)) return 1;
    usleep(300000);
    if (rd(pid, OUTFIT_CONTROL_STATE, s, sizeof(*s))) return 1;
    puts("Native-group observer installed, disarmed; no model group changed");
    report(pid, s);
    return 0;
}
static int detach_observer(pid_t pid, struct outfit_control *s) {
    if (s->active || s->body_pending || s->body_owned || s->body || s->mode) {
        puts("Restore/disarm the active appearance experiment before detaching"); return 1;
    }
    uint32_t handle;
    if (kernel_dynlib_handle(pid, "libScePad.sprx", &handle)) return 1;
    const uint64_t original = (uint64_t)kernel_dynlib_dlsym(pid, handle, "scePadReadState");
    if (!original || original != s->original_pad || wr(pid, s->base + OUTFIT_PAD_GOT, &original, 8)) return 1;
    uint64_t previous = UINT64_MAX;
    unsigned quiet = 0;
    for (unsigned i = 0; i < 30 && quiet < 3; i++) {
        usleep(100000);
        if (rd(pid, OUTFIT_CONTROL_STATE, s, sizeof(*s))) return 1;
        quiet = !s->busy && s->calls == previous ? quiet + 1 : 0;
        previous = s->calls;
    }
    if (quiet < 3) { puts("Original input GOT restored; callback quiescence not yet confirmed"); return 1; }
    if (kernel_mprotect(pid, 0x757c000, 0x4000, 3)) {
        puts("Original input restored and callback quiescent; restoring padding-page RW protection failed"); return 1;
    }
    puts("Observer detached and quiescent. Original game input is restored; unused private code/state retained until game exit.");
    return 0;
}
static int repair_filter(pid_t pid, const struct outfit_control *s) {
    if (s->mode != OUTFIT_TRACE || s->active) {
        puts("Filter repair requires the modifier disabled and input toggling disarmed"); return 1;
    }
    const size_t size = (size_t)(outfit_hook_blob_end - outfit_hook_blob_start);
    uint8_t expected[0x1000], resident[0x1000];
    if (!size || size > sizeof(expected) || rd(pid, OUTFIT_CONTROL_CODE, resident, size)) return 1;
    memcpy(expected, outfit_hook_blob_start, size);
    unsigned relocated = 0;
    for (size_t i = 0; i + 8 <= size; i++) {
        uint64_t value;
        memcpy(&value, expected + i, 8);
        if (value == OUTFIT_CONTROL_PLACEHOLDER) {
            value = OUTFIT_CONTROL_STATE;
            memcpy(expected + i, &value, 8);
            relocated++;
        }
    }
    if (relocated != 1) return 1;
    size_t patch = 0;
    unsigned found = 0;
    for (size_t i = 0; i + 8 <= size; i++) {
        uint64_t value;
        memcpy(&value, resident + i, 8);
        if (value == OUTFIT_OLD_PRIVATE_FILTER) {
            value = OUTFIT_NATIVE_FILTER;
            memcpy(resident + i, &value, 8);
            patch = i;
            found++;
        }
    }
    if (found > 1 || memcmp(expected, resident, size)) {
        puts("Resident hook differs beyond the known filter immediate; no repair attempted"); return 1;
    }
    uint64_t old_filter = OUTFIT_NATIVE_FILTER;
    if (s->modifier) {
        uint8_t header[0x38];
        if (s->modifier < UINT64_C(0x1000000000) || s->modifier >= UINT64_C(0x1026bff000) ||
            rd(pid, s->modifier, header, sizeof(header))) return 1;
        uint64_t vtable;
        uint32_t refs, marker;
        memcpy(&vtable, header, 8);
        memcpy(&refs, header + 8, 4);
        memcpy(&marker, header + 12, 4);
        memcpy(&old_filter, header + 0x30, 8);
        if (vtable != s->base + OUTFIT_HIDE_VTABLE || refs != 1 || marker != UINT32_C(0xbedfad96) ||
            (old_filter != OUTFIT_OLD_PRIVATE_FILTER && old_filter != OUTFIT_NATIVE_FILTER)) {
            puts("Owned modifier identity/filter differs; no repair attempted"); return 1;
        }
    }
    const uint64_t correct = OUTFIT_NATIVE_FILTER;
    /* Only the cold constructor's immediate is changed in executable memory.
     * TRACE mode cannot enter it; the forwarding callback is left intact. */
    if (found && wr(pid, OUTFIT_CONTROL_CODE + patch, &correct, 8)) return 1;
    if (rd(pid, OUTFIT_CONTROL_CODE, resident, size) || memcmp(expected, resident, size)) return 1;
    if (s->modifier && old_filter != correct) {
        if (wr(pid, s->modifier + 0x30, &correct, 8) || rd(pid, s->modifier + 0x30, &old_filter, 8) ||
            old_filter != correct) return 1;
    }
    puts("Native mesh-filter argument restored in the cold constructor and owned disabled modifier; toggle remains disarmed.");
    return 0;
}
static int report_body(pid_t pid, uint64_t base) {
    uint64_t hero = 0, manager = 0, list = 0;
    uint32_t count = 0;
    if (rd(pid, base + OUTFIT_HERO_GLOBAL, &hero, 8) ||
        rd(pid, hero + 0x788, &manager, 8) || rd(pid, manager + 0x60, &list, 8) ||
        rd(pid, manager + 0x68, &count, 4) || count > 512) return 1;
    printf("BODY INFO hero=%#lx gadget_manager=%#lx available=%u\n",
        (unsigned long)hero, (unsigned long)manager, count);
    for (unsigned i = 0; i < count; i++) {
        uint64_t gadget, definition, style;
        uint32_t kind, state;
        if (rd(pid, list + i * 8, &gadget, 8) || rd(pid, gadget + 0x30, &definition, 8) ||
            rd(pid, definition + 0x360, &kind, 4)) continue;
        if (rd(pid, gadget + 0x608, &style, 8) || rd(pid, gadget + 0x610, &state, 4)) return 1;
        uint64_t profile = 0;
        uint32_t flags = 0;
        (void)rd(pid, gadget + 0x680, &profile, 8);
        (void)rd(pid, gadget + 0xd4, &flags, 4);
        printf("GADGET pointer=%#lx definition=%#lx kind=%#x style=%#lx state=%u profile=%#lx flags=%#x\n",
            (unsigned long)gadget, (unsigned long)definition, kind, (unsigned long)style, state,
            (unsigned long)profile, flags);
    }
    uint64_t factories = 0;
    if (rd(pid, base + 0x4ff5790, &factories, 8) || rd(pid, base + 0x4ff5798, &count, 4) ||
        count > 4096) return 1;
    printf("GADGET FACTORIES table=%#lx count=%u\n", (unsigned long)factories, count);
    for (unsigned i = 0; i < count; i++) {
        uint64_t entry[3], definition = 0, vtable = 0;
        if (rd(pid, factories + i * 24, entry, sizeof(entry))) return 1;
        if ((uint32_t)entry[1] != 0x12) continue;
        (void)rd(pid, entry[0], &vtable, 8);
        (void)rd(pid, entry[0] + 0x30, &definition, 8);
        printf("BODY FACTORY creator=%#lx vtable=%#lx kind=%#x style=%#lx definition=%#lx\n",
            (unsigned long)entry[0], (unsigned long)vtable, (uint32_t)entry[1],
            (unsigned long)entry[2], (unsigned long)definition);
    }
    return 0;
}
#include "mesh_mask.inc"
#include "model_loader.inc"
#include "equipment_audit.inc"
#include "skeleton_info.inc"
#include "torso_control.inc"
#include "mesh_dump.inc"
#include "mesh_census.inc"
#include "donor_arena.inc"
#include "joint_probe.inc"
#include "bone_nudge.inc"
#include "pattern_scan.inc"
#include "equip_state.inc"
#include "torso_records.inc"
#include "garment_memory_loader.inc"
#include "gpu_pool_info.inc"
#include "texture_registry_info.inc"
#include "actor_binding_info.inc"
#include "resource_trace_loader.inc"
static int arm_model(pid_t pid, uint64_t base, struct outfit_control *s, int test) {
    if (!OUTFIT_ALLOW_MODEL_TEST || s->revision < OUTFIT_CONTROL_REVISION || s->active || s->model_active || !s->tid ||
        s->caller != base + 0x160f1a0) {
        puts("Native-group control is unavailable, already active, or unverified"); return 1;
    }
    uint8_t expected[0x1000], resident[0x1000];
    const size_t size = prepared_blob(expected);
    if (!size || s->code_size != size || s->code_hash != code_hash(expected, size) ||
        rd(pid, OUTFIT_CONTROL_CODE, resident, size) || memcmp(expected, resident, size)) {
        puts("Native-group callback fingerprint differs; update required"); return 1;
    }
    int main_stack = 0;
    for (unsigned i = 0; i < 6; i++) if (s->frames[i] == base + 0xaf) main_stack = 1;
    uint32_t native_hide;
    if (!main_stack || rd(pid, base + 0x50927c0, &native_hide, 4) || native_hide || model_configure(pid, base, s, 1)) return 1;
    const uint32_t mode = OUTFIT_MODEL_TOGGLE;
    if (wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, allowed_tid), &s->tid, 8) ||
        wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, mode), &mode, 4)) return 1;
    puts("SPA MODEL armed: R3 + D-pad Right applies/restores the native model preset");
    if (test) {
        const uint32_t command = OUTFIT_CMD_MODEL_ON;
        if (wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, command), &command, 4)) return 1;
        for (unsigned i = 0; i < 50; i++) {
            usleep(100000);
            if (rd(pid, OUTFIT_CONTROL_STATE, s, sizeof(*s))) return 1;
            if (!s->command) { report(pid, s); return s->model_active ? 0 : 1; }
        }
        puts("Native group command still pending"); return 1;
    }
    return 0;
}
static int control_run(void) {
    if ((REQUEST_MODE==36 || REQUEST_MODE==37 || REQUEST_MODE==38 || REQUEST_MODE==39 || REQUEST_MODE==40 || REQUEST_MODE==46 || REQUEST_MODE==47) && !OUTFIT_ALLOW_ACTOR_TEST) {
        puts("ACTOR binding live fixture disabled: explicit OUTFIT_ALLOW_ACTOR_TEST=1 build required. No game memory changed.");
        return 1;
    }
    const pid_t pid = find_game();
    const uint64_t base = pid ? (uint64_t)kernel_dynlib_mapbase_addr(pid, 0) : 0;
    if (!pid || base != 0x400000) { puts("Expected Yotei build/process is unavailable"); return 1; }
    uint64_t pool, current;
    if (rd(pid, base + 0x15af9a3, &pool, 8) || pool != UINT64_C(0x125800000) ||
        rd(pid, base + OUTFIT_PAD_GOT, &current, 8)) {
        puts("Original-pool/input checks failed"); return 1;
    }
    if (REQUEST_MODE == 14 || REQUEST_MODE == 15) return equipment_audit_main(pid, base, REQUEST_MODE == 15);
    if (REQUEST_MODE == 16) return skeleton_info_main(pid, base);
    if (REQUEST_MODE == 41) return mesh_dump_main(pid, base);
    if (REQUEST_MODE == 49) return mesh_census_main(pid, base);
    if (REQUEST_MODE == 50) return donor_watch_main(pid, base);
    if (REQUEST_MODE == 51) return donor_dump_main(pid, base);
    if (REQUEST_MODE == 52) return donor_check_main(pid, base);
    if (REQUEST_MODE == 53) return donor_pages_main(pid, base);
    if (REQUEST_MODE == 42) return joint_probe_main(pid, base);
    if (REQUEST_MODE == 43) return bone_nudge_main(pid, base);
    if (REQUEST_MODE == 44) return pattern_scan_main(pid, base);
    if (REQUEST_MODE == 45) return equip_state_main(pid, base);
    if (REQUEST_MODE == 48) return torso_records_main(pid, base);
    if (REQUEST_MODE >= 17 && REQUEST_MODE <= 19) return torso_run(pid, base, REQUEST_MODE);
    if (REQUEST_MODE==22 || REQUEST_MODE==23) return garment_memory_test(pid,base,REQUEST_MODE==23);
    if (REQUEST_MODE==24) return gpu_pool_info_main(pid,base);
    if (REQUEST_MODE==31) return texture_registry_info_main(pid,base);
    if (REQUEST_MODE==35) return actor_binding_info_main(pid,base);
#if REQUEST_MODE==47
    return actor_rebind_restore_main(pid,base);
#elif REQUEST_MODE==46
    return geometry_pointer_recover_main(pid,base);
#elif REQUEST_MODE==40
    return retained_cpu_detach_main(pid,base);
#elif REQUEST_MODE==39
    return draw_trace_main(pid,base);
#elif REQUEST_MODE==38
    return mesh_geometry_replay_main(pid,base);
#elif (REQUEST_MODE >= 25 && REQUEST_MODE <= 30) || REQUEST_MODE == 32 || REQUEST_MODE == 33 || REQUEST_MODE == 34 || REQUEST_MODE==36 || REQUEST_MODE==37
    return resource_trace_main(pid,base,REQUEST_MODE==26 || REQUEST_MODE==28 || REQUEST_MODE==30 || REQUEST_MODE==34 || REQUEST_MODE==37);
#endif
    if (REQUEST_MODE == 21) {
        struct outfit_control state;
        if (rd(pid,OUTFIT_CONTROL_STATE,&state,sizeof(state)) || state.magic!=OUTFIT_CONTROL_MAGIC ||
            state.revision!=OUTFIT_CONTROL_REVISION || !state.torso_enabled ||
            state.torso_request!=state.torso_ack) return 1;
        const uint32_t request=state.torso_request+1;
        if (torso_state_word(pid,offsetof(struct outfit_control,torso_request),request)) return 1;
        for (unsigned i=0;i<100;i++) {
            usleep(100000);
            if (rd(pid,OUTFIT_CONTROL_STATE,&state,sizeof(state))) return 1;
            if (state.torso_ack==request) {
                printf("TORSO queued toggle acknowledged: active=%u status=%u\n",state.torso_active,state.torso_status);
                return state.torso_status==4?1:0;
            }
        }
        puts("TORSO toggle acknowledgement timed out"); return 1;
    }
    if (REQUEST_MODE == 20) {
        signal(SIGPIPE, SIG_IGN);
        if (torso_run(pid, base, 18)) return 1;
        puts("TORSO ten-second visual pulse; automatic original restore follows");
        fflush(stdout);
        for (unsigned i = 0; i < 100 && !torso_alarm; i++) usleep(100000);
        return torso_run(pid, base, 19);
    }
    if (REQUEST_MODE >= 7 && REQUEST_MODE <= 9) {
        struct outfit_control state;
        if (!rd(pid, OUTFIT_CONTROL_STATE, &state, sizeof(state)) && state.magic == OUTFIT_CONTROL_MAGIC &&
            (state.mode || state.active || state.body_pending || state.body_owned || current != state.original_pad)) {
            puts("Detach/restore the earlier appearance prototype before a mesh-data experiment"); return 1;
        }
        return mesh_mask_main(pid, base, REQUEST_MODE == 7 ? 0 : (REQUEST_MODE == 8 ? 1 : -1));
    }
    const uint8_t constructor[] = {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x50};
    const uint8_t setter[] = {0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x0f,0xb6,0x47,0x40};
    const uint8_t profile_setter[] = {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,
        0x41,0x54,0x53,0x48,0x81,0xec,0x18,0x0a,0x00,0x00};
    uint8_t verify[32];
    if (rd(pid, base + 0xdc9fb0, verify, sizeof(constructor)) || memcmp(verify, constructor, sizeof(constructor)) ||
        rd(pid, base + 0xdca3b0, verify, sizeof(setter)) || memcmp(verify, setter, sizeof(setter))) {
        puts("CHideGearMod code fingerprint differs"); return 1;
    }
    if (rd(pid, base + 0xce9740, verify, sizeof(profile_setter)) ||
        memcmp(verify, profile_setter, sizeof(profile_setter))) {
        puts("Native gadget-profile setter fingerprint differs"); return 1;
    }
    struct outfit_control s;
    if (rd(pid, OUTFIT_CONTROL_STATE, &s, sizeof(s))) return 1;
    if (REQUEST_MODE == 13 && s.magic == OUTFIT_CONTROL_MAGIC) {
        if (s.base != base || (current != OUTFIT_CONTROL_CODE && current != s.original_pad)) return 1;
        report(pid, &s);
        if (s.model_active) { puts("Spa model toggle is already active"); return 0; }
        if (s.active || s.body_owned || s.body_pending) return 1;
        const uint32_t mode = OUTFIT_TRACE;
        if (wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, mode), &mode, 4)) return 1;
        usleep(100000);
        if (rd(pid, OUTFIT_CONTROL_STATE, &s, sizeof(s))) return 1;
        if (s.active || s.model_active) {
            const uint32_t previous_mode = OUTFIT_MODEL_TOGGLE;
            (void)wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, mode), &previous_mode, 4);
            return 1;
        }
        if (upgrade_observer(pid, &s)) return 1;
        return arm_model(pid, base, &s, 0);
    }
    if (s.magic == OUTFIT_CONTROL_MAGIC) {
        if (s.base == base && current == s.original_pad) {
            report(pid, &s);
            puts("Observer is detached; game uses its original input function");
            if (REQUEST_MODE == 3) return upgrade_observer(pid, &s);
            if (REQUEST_MODE == 6) {
                if (kernel_mprotect(pid, 0x757c000, 0x4000, 3)) return 1;
                puts("Original RW protection restored on the former hook's padding page");
            }
            if (REQUEST_MODE == 4) return report_body(pid, base);
            return REQUEST_MODE == 0 || REQUEST_MODE == 6 ? 0 : 1;
        }
        if (s.base != base || current != OUTFIT_CONTROL_CODE) {
            puts("Control state and input hook disagree; no changes made"); return 1;
        }
        report(pid, &s);
        if ((REQUEST_MODE==-1 || REQUEST_MODE==6) && s.revision>=10 &&
            (s.garment_memory_bytes || s.garment_memory_command) && garment_memory_request(pid,base,2,&s)) return 1;
        if (REQUEST_MODE == 6) return detach_observer(pid, &s);
        if (REQUEST_MODE == 4) return report_body(pid, base);
        if (REQUEST_MODE == 3) return upgrade_observer(pid, &s);
        if (REQUEST_MODE == 2) return repair_filter(pid, &s);
        if (REQUEST_MODE == 11 || REQUEST_MODE == 12) return arm_model(pid, base, &s, REQUEST_MODE == 12);
        if (REQUEST_MODE == 1 || REQUEST_MODE == 5) {
            if (OUTFIT_SPA_BODY_KIND == 0x12) {
                puts("Arming disabled: kind 0x12 is Interact, not a verified body target. Do not repeat this profile experiment.");
                return 1;
            }
            if (!OUTFIT_ALLOW_BODY_TEST || s.revision < 3) {
                puts("Hide-only arming is disabled. Install the body-aware observer before its controlled visual test.");
                return 1;
            }
            if (!s.calls || !s.tid || s.caller != base + 0x160f1a0) {
                puts("Input callback identity is not verified"); return 1;
            }
            int main_stack = 0;
            for (unsigned i = 0; i < 6; i++)
                if (s.frames[i] == base + 0xaf) main_stack = 1;
            if (!main_stack) { puts("Expected main-loop stack is absent; toggle remains disarmed"); return 1; }
            uint64_t hero = 0, vtable = 0;
            if (rd(pid, base + OUTFIT_HERO_GLOBAL, &hero, 8) ||
                hero < UINT64_C(0x1000000000) || hero >= UINT64_C(0x1026bff000) ||
                rd(pid, hero, &vtable, 8) || vtable != base + OUTFIT_HERO_VTABLE) {
                puts("Current hero identity differs; toggle remains disarmed"); return 1;
            }
            printf("VERIFIED main-loop tid=%lu current hero=%#lx\n", (unsigned long)s.tid, (unsigned long)hero);
            uint32_t native_hide = 0;
            if (rd(pid, base + 0x50927c0, &native_hide, 4) || native_hide) {
                puts("Native appearance event is active; leave the spa before the outside-spa test"); return 1;
            }
            uint8_t expected[0x1000], resident[0x1000];
            const size_t size = prepared_blob(expected);
            if (!size || s.code_size != size || s.code_hash != code_hash(expected, size) ||
                rd(pid, OUTFIT_CONTROL_CODE, resident, size) || memcmp(expected, resident, size)) {
                puts("Body-aware code fingerprint differs; observer update required"); return 1;
            }
            const uint32_t mode = OUTFIT_BODY_TOGGLE;
            if (wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, allowed_tid), &s.tid, 8) ||
                wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, mode), &mode, 4)) return 1;
            puts("ARMED: R3 + D-pad Down requests native spa body, then hides gear only after its binding is ready");
            if (REQUEST_MODE == 5) {
                const uint32_t command = OUTFIT_CMD_TEST_ON;
                if (wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, command), &command, 4)) return 1;
                for (unsigned i = 0; i < 50; i++) {
                    usleep(100000);
                    if (rd(pid, OUTFIT_CONTROL_STATE, &s, sizeof(s))) return 1;
                    if (!s.command && !s.body_pending) {
                        report(pid, &s);
                        return s.active ? 0 : 1;
                    }
                }
                puts("Body-profile test still pending; use off payload to cancel");
                return 1;
            }
        } else if (REQUEST_MODE == -1) {
            if (!s.active && !s.body_owned && !s.body_pending && !s.model_active) {
                const uint32_t mode = OUTFIT_TRACE;
                if (wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, mode), &mode, 4)) return 1;
                puts("Appearance already restored; toggle disarmed.");
                return 0;
            }
            const uint32_t off = OUTFIT_CMD_OFF;
            if (wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, command), &off, 4)) return 1;
            for (unsigned i = 0; i < 100; i++) {
                usleep(100000);
                if (rd(pid, OUTFIT_CONTROL_STATE, &s, sizeof(s))) return 1;
                if (!s.command && !s.active && !s.body_owned && !s.body_pending && !s.model_active) {
                    puts("Appearance restored; toggle disarmed. Forwarding observer remains resident."); return 0;
                }
            }
            puts("Restore command still pending; input callback has not acknowledged it"); return 1;
        }
        return 0;
    }
    if (REQUEST_MODE && REQUEST_MODE != 13) { puts("Install the observer and inspect its calling thread first"); return 1; }
    uint32_t handle;
    if (kernel_dynlib_handle(pid, "libScePad.sprx", &handle)) return 1;
    const uint64_t pad = (uint64_t)kernel_dynlib_dlsym(pid, handle, "scePadReadState");
    uint64_t tid = kernel_symbol(pid, "scePthreadGetthreadid");
    if (!tid) tid = kernel_symbol(pid, "pthread_getthreadid_np");
    printf("EXPORTS pad=%#lx current=%#lx thread_id=%#lx pad_handle=%u\n",
        (unsigned long)pad, (unsigned long)current, (unsigned long)tid, handle);
    if (!pad || current != pad || !tid) { puts("Input export/GOT or thread-id export check failed"); return 1; }
    uint8_t old[0x2000];
    if (rd(pid, OUTFIT_CONTROL_CODE, old, sizeof(old))) return 1;
    for (unsigned i = 0; i < sizeof(old); i++)
        if (old[i]) { puts("Build padding contains data; no hook installed"); return 1; }
    const size_t size = (size_t)(outfit_hook_blob_end - outfit_hook_blob_start);
    if (!size || size > 0x1000 || sizeof(s) > 0x1000) return 1;
    uint8_t code[0x1000], check[0x1000];
    memcpy(code, outfit_hook_blob_start, size);
    unsigned patched = 0;
    for (size_t i = 0; i + 8 <= size; i++) {
        uint64_t value;
        memcpy(&value, code + i, 8);
        if (value == OUTFIT_CONTROL_PLACEHOLDER) {
            value = OUTFIT_CONTROL_STATE;
            memcpy(code + i, &value, 8);
            patched++;
        }
    }
    printf("HOOK bytes=%lu state-pointer sites=%u\n", (unsigned long)size, patched);
    if (patched != 1) { puts("Unexpected state-pointer relocation count"); return 1; }
    memset(&s, 0, sizeof(s));
    s.magic = OUTFIT_CONTROL_MAGIC;
    s.base = base;
    s.original_pad = pad;
    s.get_tid = tid;
    s.handle = -1;
    s.revision = OUTFIT_CONTROL_REVISION; s.code_size = (uint32_t)size; s.code_hash = code_hash(code, size);
    if (kernel_mprotect(pid, 0x757c000, 0x4000, 7) ||
        wr(pid, OUTFIT_CONTROL_CODE, code, size) || wr(pid, OUTFIT_CONTROL_STATE, &s, sizeof(s)) ||
        rd(pid, OUTFIT_CONTROL_CODE, check, size) || memcmp(code, check, size)) {
        puts("Observer preparation failed; input GOT was not changed"); return 1;
    }
    const uint64_t hook = OUTFIT_CONTROL_CODE;
    if (wr(pid, base + OUTFIT_PAD_GOT, &hook, 8)) return 1;
    usleep(500000);
    if (rd(pid, OUTFIT_CONTROL_STATE, &s, sizeof(s))) return 1;
    puts("INPUT OBSERVER installed; appearance changes are disabled");
    report(pid, &s);
    if (REQUEST_MODE == 13) return arm_model(pid, base, &s, 0);
    return 0;
}

#include "manager.inc"
#include "watcher.inc"

int main(void) {
    if (OUTFIT_RESIDENT) return watcher_main();
    if ((REQUEST_MODE == -1 || REQUEST_MODE == 6) && watcher_stop_running()) return 1;
    return control_run();
}
