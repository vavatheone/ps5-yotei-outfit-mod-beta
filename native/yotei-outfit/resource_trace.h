#ifndef YOTEI_RESOURCE_TRACE_H
#define YOTEI_RESOURCE_TRACE_H
#include <stdint.h>
#define RESOURCE_TRACE_MAGIC UINT64_C(0x31435254524f5959)
#define RESOURCE_TRACE_CODE UINT64_C(0x757ee00)
#define RESOURCE_TRACE_STATE UINT64_C(0x757fc00)
#define RESOURCE_TRACE_SITE UINT64_C(0x15bb8c2)
#define RESOURCE_TRACE_SYNC UINT64_C(0x15b0c10)
#define RESOURCE_TRACE_ROOT UINT64_C(0x7150f20)
struct resource_trace {
    uint64_t magic,sync_fn,get_tid,expected_root;
    uint64_t calls,first_tid,last_tid;
    uint32_t switches,busy,overlaps,bad_context;
    uint32_t job_counts[4],parent_refs[3],free_pages;
    uint32_t nonempty_jobs,unexpected_refs;
};
#endif
