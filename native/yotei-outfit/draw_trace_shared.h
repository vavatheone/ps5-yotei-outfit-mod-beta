#ifndef YOTEI_DRAW_TRACE_SHARED_H
#define YOTEI_DRAW_TRACE_SHARED_H
#include <stdint.h>
#include <stddef.h>
#define DRAW_TRACE_MAGIC UINT64_C(0x3143525444575959)
#define DRAW_TRACE_OFFSET UINT64_C(0x780000)
#define DRAW_TRACE_MAX 64u
struct draw_trace_row { uint64_t entry,definition,shader,key;uint32_t effect,actor_index;uint64_t context; };
struct draw_trace_state {
    uint64_t magic,original,entries,source_shader;
    uint32_t binding_count,busy,total,actor_hits,donor_hits,sampled;
    struct draw_trace_row rows[DRAW_TRACE_MAX];
};
_Static_assert(sizeof(struct draw_trace_state)<=4096,"draw trace owned state page");
_Static_assert(offsetof(struct draw_trace_state,busy)==36 && offsetof(struct draw_trace_state,total)==40 &&
    offsetof(struct draw_trace_state,donor_hits)==48 && offsetof(struct draw_trace_state,sampled)==52 &&
    offsetof(struct draw_trace_state,rows)==56 && sizeof(struct draw_trace_row)==48,"texture setter trace assembly ABI");
#endif
