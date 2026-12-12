#ifndef YOTEI_RETAINED_CPU_DETACH_H
#define YOTEI_RETAINED_CPU_DETACH_H
#include "actor_binding_shared.h"
/* This retires only the dormant controller's bound marker after an actor
 * replacement. It does not assert restoration of the previous actor or GPU
 * retirement. The parent resource journal must continue to prohibit release. */
static inline int retained_cpu_detach_plan(const struct actor_binding_state *before,
                                         uint64_t current_hero,uint64_t pool_client,uint64_t native_client,
                                         struct actor_binding_state *after) {
    if (before->magic!=ACTOR_BINDING_MAGIC || !before->bound || before->request ||
        before->status!=4 || !before->hero || !current_hero || current_hero==before->hero ||
        pool_client!=ACTOR_BINDING_CODE || !native_client || before->get_tid!=native_client) return 1;
    *after=*before;after->bound=0;
    /* restored/status/old hero are deliberately retained as historical facts. */
    return 0;
}
#endif
