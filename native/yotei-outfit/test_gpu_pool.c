#include <assert.h>
#include <stdio.h>
#include "gpu_pool.h"

int main(void) {
    uint16_t ids[GPU_POOL_PAGES];
    for (unsigned i=0;i<GPU_POOL_PAGES;i++) ids[i]=(uint16_t)(GPU_POOL_PAGES-1-i);
    assert(gpu_pool_ids_valid(ids,GPU_POOL_PAGES,GPU_POOL_PAGES));
    assert(gpu_pool_ids_valid(NULL,0,GPU_POOL_PAGES));
    assert(!gpu_pool_ids_valid(NULL,1,GPU_POOL_PAGES));
    assert(!gpu_pool_ids_valid(ids,GPU_POOL_PAGES+1,GPU_POOL_PAGES));
    assert(!gpu_pool_ids_valid(ids,1,GPU_POOL_PAGES-1));
    ids[3]=ids[0];
    assert(!gpu_pool_ids_valid(ids,4,GPU_POOL_PAGES));
    ids[3]=UINT16_MAX;
    assert(!gpu_pool_ids_valid(ids,4,GPU_POOL_PAGES));
    ids[3]=GPU_POOL_PAGES;
    assert(!gpu_pool_ids_valid(ids,4,GPU_POOL_PAGES));

    uint64_t candidate=UINT64_MAX;
    const uint64_t wanted=UINT64_C(0x800000),start=GPU_POOL_VA_BEGIN;
    assert(gpu_pool_first_fit(start,wanted,wanted,&candidate) && candidate==start);
    assert(!gpu_pool_first_fit(start+1,wanted,wanted,&candidate));
    assert(gpu_pool_first_fit(start+1,wanted+GPU_POOL_PAGE_BYTES,wanted,&candidate));
    assert(candidate==start+GPU_POOL_PAGE_BYTES);
    assert(!gpu_pool_first_fit(GPU_POOL_VA_END-GPU_POOL_PAGE_BYTES,GPU_POOL_PAGE_BYTES,wanted,&candidate));
    assert(!gpu_pool_first_fit(start-1,wanted,wanted,&candidate));
    assert(!gpu_pool_first_fit(start,UINT64_MAX,wanted,&candidate));
    assert(!gpu_pool_first_fit(start,wanted,0,&candidate));
    assert(!gpu_pool_first_fit(start,wanted,wanted,NULL));
    assert(!gpu_pool_span_valid(start,0));
    assert(!gpu_pool_span_valid(GPU_POOL_VA_END,1));
    assert(gpu_pool_span_valid(start,GPU_POOL_VA_END-start));
    puts("GPU pool: full ID set, duplicates, range/capacity refusal, alignment loss and overflow checks passed");
    return 0;
}
