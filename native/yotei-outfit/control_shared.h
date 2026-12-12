#ifndef YOTEI_OUTFIT_CONTROL_SHARED_H
#define YOTEI_OUTFIT_CONTROL_SHARED_H
#include <stdint.h>
#define OUTFIT_CONTROL_MAGIC UINT64_C(0x314c544354554f59)
#define OUTFIT_CONTROL_PLACEHOLDER UINT64_C(0x1122334455667788)
#define OUTFIT_CONTROL_CODE UINT64_C(0x757e000)
#define OUTFIT_CONTROL_STATE UINT64_C(0x757f000)
#define OUTFIT_PAD_GOT UINT64_C(0x1e7a0f8)
#define OUTFIT_HERO_GLOBAL UINT64_C(0x53c4308)
#define OUTFIT_HIDE_VTABLE UINT64_C(0x1cdac88)
#define OUTFIT_HERO_VTABLE UINT64_C(0x1cdc658)
#define OUTFIT_CHORD 0x24u /* R3 (0x4) + D-pad Right (0x20) */
#define OUTFIT_TORSO_CHORD 0x404u /* R3 (0x4) + L1 (0x400) */
#define OUTFIT_SWITCH_CHORD 0x84u /* R3 (0x4) + D-pad Left (0x80) */
#define OUTFIT_CONTROL_REVISION 11u
#define OUTFIT_NATIVE_FILTER UINT64_C(0xb8e14e33aa481ee4)
#define OUTFIT_OLD_PRIVATE_FILTER UINT64_C(0x3154494654554f59)
#define OUTFIT_GADGET_MANAGER_VTABLE UINT64_C(0x1cda5a8)
#define OUTFIT_GADGET_VTABLE UINT64_C(0x1cd9ec0)
/* Historical candidate: enum decoding identifies 0x12 as Interact, NOT a
 * verified body target. Its prototype arming path is disabled. */
#define OUTFIT_SPA_BODY_KIND 0x12u
#define OUTFIT_SPA_PROFILE_INDEX 40u
#define OUTFIT_SPA_PROFILE_HASH UINT64_C(0xb5db1cbd4dbf0744)
#define OUTFIT_ARMOR_MASK 0x3ffu
#define OUTFIT_MODEL_GROUP_MAX 32u
struct outfit_model_group { uint32_t index, normal, spa, reserved; uint64_t key; };
struct outfit_control {
    uint64_t magic, base, original_pad, get_tid;
    uint64_t calls, caller, tid, frames[6];
    uint64_t modifier, hero, toggles, failures, allowed_tid;
    uint32_t mode, active, busy, buttons;
    int32_t handle, last_rc;
    uint32_t chord_held, connected, command, status;
    uint64_t body, body_manager, body_hero;
    uint32_t body_owned, body_pending, body_ticks, revision;
    uint32_t code_size, reserved;
    uint64_t code_hash;
    uint64_t original_profile, spa_profile;
    uint32_t profile_stable, profile_padding;
    uint64_t model_hero, model_mesh, model_info, model_source, model_table, model_alias;
    uint64_t model_local, model_effective;
    uint32_t model_bits, model_count, model_active, model_status;
    struct outfit_model_group model_target[OUTFIT_MODEL_GROUP_MAX];
    uint32_t model_preset_loaded, model_preset_nodes;
    uint8_t model_preset_flags[160];
    uint32_t model_native_wait, model_reserved;
    uint32_t torso_enabled, torso_held, torso_request, torso_ack;
    uint32_t torso_status, torso_active; /* active preset ID: 0, 1, 2 */
    uint64_t garment_alloc_fn, garment_map_fn, garment_unmap_fn, garment_release_fn, garment_dms_fn;
    uint64_t garment_memory_address, garment_memory_physical, garment_memory_bytes;
    uint32_t garment_memory_command, garment_memory_status;
    int32_t garment_memory_rc;
    uint32_t garment_memory_reserved;
    uint64_t garment_available_fn, garment_available_address, garment_available_bytes;
    int32_t garment_available_rc;
    uint32_t garment_available_reserved;
};
enum { OUTFIT_TRACE = 0, OUTFIT_TOGGLE = 1, OUTFIT_BODY_TOGGLE = 2, OUTFIT_MODEL_TOGGLE = 3 };
enum { OUTFIT_CMD_NONE = 0, OUTFIT_CMD_OFF = 1, OUTFIT_CMD_TEST_ON = 2, OUTFIT_CMD_MODEL_ON = 3 };
enum { OUTFIT_IDLE = 0, OUTFIT_HIDDEN = 1, OUTFIT_NO_HERO = 2, OUTFIT_BAD_OBJECT = 3,
       OUTFIT_ALLOC_FAILED = 4, OUTFIT_NATIVE_BODY_PRESENT = 5, OUTFIT_BODY_PENDING = 6,
       OUTFIT_BODY_CREATE_FAILED = 7, OUTFIT_BODY_INVALID = 8, OUTFIT_BODY_NOT_BOUND = 9 };
#endif
