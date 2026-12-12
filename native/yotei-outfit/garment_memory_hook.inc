/* Owned direct-memory preparation only. No render/material binding occurs. */
static void garment_memory_poll(volatile struct outfit_control *s) {
    const uint32_t request=s->garment_memory_command;
    if (!request) return;
    s->garment_memory_status=1;
    s->garment_memory_rc=0;
    if (!s->garment_alloc_fn || !s->garment_map_fn || !s->garment_unmap_fn ||
        !s->garment_release_fn || !s->garment_dms_fn) {
        s->garment_memory_status=4; goto complete;
    }
    typedef int32_t (*alloc_fn)(int64_t,int64_t,uint64_t,uint64_t,int32_t,int64_t *);
    typedef int32_t (*map_fn)(void **,uint64_t,int32_t,int32_t,int64_t,uint64_t);
    typedef int32_t (*unmap_fn)(void *,uint64_t);
    typedef int32_t (*release_fn)(int64_t,uint64_t);
    if (request==1 || request==3) {
        if (s->garment_memory_bytes) { s->garment_memory_status=4; goto complete; }
        int64_t total=((int64_t (*)(void))(uintptr_t)s->garment_dms_fn)();
        if (total<=INT64_C(0x20000000)) { s->garment_memory_status=4; goto complete; }
        const uint64_t bytes=UINT64_C(0x800000);
        int64_t physical=0;
        const int64_t end=total&~INT64_C(0x1ffff);
        s->garment_memory_reserved=(uint32_t)((uint64_t)total>>20);
        if (s->garment_available_fn) {
            int64_t available_address=0; uint64_t available_bytes=0;
            typedef int32_t (*available_fn)(int64_t,int64_t,uint64_t,int64_t *,uint64_t *);
            s->garment_available_rc=((available_fn)(uintptr_t)s->garment_available_fn)(0,end,0x20000,&available_address,&available_bytes);
            s->garment_available_address=(uint64_t)available_address; s->garment_available_bytes=available_bytes;
        }
        if (request==3) { s->garment_memory_status=5; goto complete; }
        /* Prefer high free memory. This probe runs after the supported actor is
         * loaded, so a failed high search may use normal free-memory first-fit;
         * it never shrinks or reconfigures the game's existing pool. */
        int32_t rc=((alloc_fn)(uintptr_t)s->garment_alloc_fn)(end-INT64_C(0x20000000),end,bytes,0x20000,12,&physical);
        if (rc) rc=((alloc_fn)(uintptr_t)s->garment_alloc_fn)(0,end,bytes,0x20000,12,&physical);
        s->garment_memory_rc=rc;
        if (rc) { s->garment_memory_status=4; goto complete; }
        s->garment_memory_physical=(uint64_t)physical; s->garment_memory_bytes=bytes;
        void *address=0;
        rc=((map_fn)(uintptr_t)s->garment_map_fn)(&address,bytes,0x33,0,physical,0x20000);
        s->garment_memory_rc=rc;
        if (!rc && address && (uintptr_t)address!=UINT64_MAX) {
            s->garment_memory_address=(uintptr_t)address;
            s->garment_memory_status=2; goto complete;
        }
        rc=((release_fn)(uintptr_t)s->garment_release_fn)(physical,bytes);
        if (!rc) { s->garment_memory_physical=0; s->garment_memory_bytes=0; }
        else s->garment_memory_rc=rc;
        s->garment_memory_status=4;
    } else if (request==2) {
        if (s->garment_memory_address) {
            const int32_t rc=((unmap_fn)(uintptr_t)s->garment_unmap_fn)(
                (void *)(uintptr_t)s->garment_memory_address,s->garment_memory_bytes);
            s->garment_memory_rc=rc;
            if (rc) { s->garment_memory_status=4; goto complete; }
            s->garment_memory_address=0;
        }
        if (s->garment_memory_bytes) {
            const int32_t rc=((release_fn)(uintptr_t)s->garment_release_fn)(
                (int64_t)s->garment_memory_physical,s->garment_memory_bytes);
            s->garment_memory_rc=rc;
            if (rc) { s->garment_memory_status=4; goto complete; }
            s->garment_memory_physical=0; s->garment_memory_bytes=0;
        }
        s->garment_memory_status=3;
    } else s->garment_memory_status=4;
complete:
    __atomic_store_n(&s->garment_memory_command,0,__ATOMIC_RELEASE);
}
