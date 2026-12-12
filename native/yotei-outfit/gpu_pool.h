#ifndef YOTEI_GPU_POOL_H
#define YOTEI_GPU_POOL_H
#include <stdint.h>
#include <stddef.h>

#define GPU_POOL_PAGES 0x92c0u
#define GPU_POOL_PAGE_BYTES UINT64_C(0x20000)
#define GPU_POOL_VA_BEGIN UINT64_C(0x9000000000)
#define GPU_POOL_VA_END UINT64_C(0xfc00000000)

/* A consistent sample is observational: none of these helpers reserves pages. */
static inline int gpu_pool_ids_valid(const uint16_t *ids,uint32_t count,uint32_t capacity) {
    uint8_t seen[(GPU_POOL_PAGES+7)/8]={0};
    if (capacity!=GPU_POOL_PAGES || count>capacity || (!ids && count)) return 0;
    for (uint32_t i=0;i<count;i++) {
        const uint32_t id=ids[i];
        if (id>=capacity || (seen[id/8]&(1u<<(id%8)))) return 0;
        seen[id/8]|=(uint8_t)(1u<<(id%8));
    }
    return 1;
}
static inline int gpu_pool_span_valid(uint64_t start,uint64_t size) {
    return start>=GPU_POOL_VA_BEGIN && start<GPU_POOL_VA_END && size && size<=GPU_POOL_VA_END-start;
}
static inline int gpu_pool_first_fit(uint64_t start,uint64_t size,uint64_t wanted,uint64_t *candidate) {
    if (!candidate || !wanted || !gpu_pool_span_valid(start,size)) return 0;
    const uint64_t aligned=(start+GPU_POOL_PAGE_BYTES-1)&~(GPU_POOL_PAGE_BYTES-1);
    if (aligned-start>size || wanted>size-(aligned-start)) return 0;
    *candidate=aligned;
    return 1;
}
#endif
