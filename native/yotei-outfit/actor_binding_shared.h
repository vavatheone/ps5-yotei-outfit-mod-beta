#ifndef YOTEI_ACTOR_BINDING_SHARED_H
#define YOTEI_ACTOR_BINDING_SHARED_H
#include <stdint.h>
#define ACTOR_BINDING_CODE UINT64_C(0x757f600)
#define ACTOR_BINDING_STATE UINT64_C(0x757fe80)
#define ACTOR_BINDING_MAGIC UINT64_C(0x31444e42414f5959)
/* Supported title's single-ret FX callback. Compare code identity without data
 * reads from execute-only title text (the host verifies the loaded build). */
#define ACTOR_BINDING_NOOP UINT64_C(0x17d9a20)
/* One corrected live round trip succeeded. Further live fixture runs require
 * explicit build opt-in; progress logging is retained for each attempt. */
#define ACTOR_BINDING_LOG "/data/yotei-outfit/actor-binding-progress.log"
#define ACTOR_BINDING_MAX 32u
struct actor_binding_saved { uint32_t index,reserved; uint64_t words[4]; };
struct actor_binding_state {
    uint64_t magic,get_tid,expected_tid,replace_fn;
    uint64_t hero,mesh_set,manager,entries,definition,source_shader,private_shader,fx;
    uint64_t saved,auxiliary,auxiliary_saved;
    uint32_t request,status,bound,matches,binding_count,nodes,seen_private,restored;
    uint32_t cached_private;
    uint32_t direct_cache;
    uint32_t stage;
};
enum actor_binding_phase {
    ACTOR_ENTERED=1,ACTOR_COMPONENTS_OK,ACTOR_CALLBACKS_OK,ACTOR_BINDINGS_OK,
    ACTOR_APPLY_ENTER,ACTOR_APPLY_RETURN,ACTOR_RESTORE_ENTER,ACTOR_RESTORE_RETURN
};
#endif
