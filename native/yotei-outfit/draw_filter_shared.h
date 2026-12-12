#ifndef YOTEI_DRAW_FILTER_SHARED_H
#define YOTEI_DRAW_FILTER_SHARED_H
#include <stddef.h>
#include <stdint.h>
#include "actor_binding_shared.h"
#define DRAW_FILTER_CODE UINT64_C(0x757ff40)
#define DRAW_FILTER_CODE_BYTES 0xc0u
#define DRAW_FILTER_TRAMPOLINE 0x80u
#define DRAW_FILTER_OFFSET UINT64_C(0x781000)
#define DRAW_FILTER_MAGIC UINT64_C(0x31544c4644575959)
struct draw_filter_state { uint64_t trampoline,entries,total,skipped,magic,hero; };
_Static_assert(offsetof(struct draw_filter_state,entries)==8,"filter entry ABI");
_Static_assert(offsetof(struct draw_filter_state,total)==16,"filter count ABI");
_Static_assert(offsetof(struct draw_filter_state,skipped)==24,"filter skip ABI");
_Static_assert(ACTOR_BINDING_STATE+sizeof(struct actor_binding_state)<=DRAW_FILTER_CODE,"filter must follow actor state");
_Static_assert(DRAW_FILTER_CODE+DRAW_FILTER_CODE_BYTES==UINT64_C(0x7580000),"filter scratch boundary");
#endif
