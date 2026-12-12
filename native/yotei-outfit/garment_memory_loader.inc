static int garment_memory_request(pid_t pid,uint64_t base,uint32_t command,struct outfit_control *state) {
    uint64_t got=0;
    if (rd(pid,OUTFIT_CONTROL_STATE,state,sizeof(*state)) || state->magic!=OUTFIT_CONTROL_MAGIC ||
        state->revision!=OUTFIT_CONTROL_REVISION || state->base!=base || !state->allowed_tid ||
        state->garment_memory_command || rd(pid,base+OUTFIT_PAD_GOT,&got,8) || got!=OUTFIT_CONTROL_CODE) return 1;
    uint8_t expected[4096],resident[4096]; const size_t size=prepared_blob(expected);
    if (!size || state->code_size!=size || state->code_hash!=code_hash(expected,size) ||
        rd(pid,OUTFIT_CONTROL_CODE,resident,size) || memcmp(expected,resident,size)) return 1;
    if (command==1 || command==3) {
        uint32_t native_event=0; struct outfit_control model={0};
        if (state->garment_memory_bytes || rd(pid,base+0x50927c0,&native_event,4) || native_event ||
            model_configure(pid,base,&model,0)) return 1;
    }
    uint64_t functions[5]={kernel_symbol(pid,"sceKernelAllocateDirectMemory"),
        kernel_symbol(pid,"sceKernelMapDirectMemory"),kernel_symbol(pid,"sceKernelMunmap"),
        kernel_symbol(pid,"sceKernelReleaseDirectMemory"),kernel_symbol(pid,"sceKernelGetDirectMemorySize")};
    if (!functions[2]) functions[2]=kernel_symbol(pid,"munmap");
    for (unsigned i=0;i<5;i++) if (!functions[i]) {
        printf("GARMENT memory API resolution failed index=%u\n",i); return 1;
    }
    const uint64_t available=kernel_symbol(pid,"sceKernelAvailableDirectMemorySize");
    if (wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,garment_available_fn),&available,8) ||
        wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,garment_alloc_fn),functions,sizeof(functions)) ||
        wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,garment_memory_command),&command,4)) return 1;
    for (unsigned i=0;i<100;i++) {
        usleep(100000);
        if (rd(pid,OUTFIT_CONTROL_STATE,state,sizeof(*state))) return 1;
        if (!state->garment_memory_command) {
            printf("GARMENT private memory command=%u status=%u rc=%#x address=%#lx physical=%#lx bytes=%#lx\n",
                command,state->garment_memory_status,(unsigned)state->garment_memory_rc,
                (unsigned long)state->garment_memory_address,(unsigned long)state->garment_memory_physical,
                (unsigned long)state->garment_memory_bytes);
            if (!available || state->garment_available_rc)
                printf("GARMENT direct total=%uMiB largest-free=unknown query-rc=%#x\n",
                    state->garment_memory_reserved,(unsigned)state->garment_available_rc);
            else printf("GARMENT direct total=%uMiB largest-free=%#lx at=%#lx query-rc=0\n",state->garment_memory_reserved,
                (unsigned long)state->garment_available_bytes,(unsigned long)state->garment_available_address);
            return state->garment_memory_status==(command==1?2u:command==3?5u:3u)?0:1;
        }
    }
    puts("GARMENT memory request still pending; release tool can recover owned state"); return 1;
}
static int garment_memory_test(pid_t pid,uint64_t base,int release_only) {
    struct outfit_control state={0};
    if (release_only) return garment_memory_request(pid,base,2,&state);
    if (garment_memory_request(pid,base,1,&state)) {
        if (!state.garment_memory_command && state.garment_memory_bytes)
            (void)garment_memory_request(pid,base,2,&state);
        return 1;
    }
    int result=1;
    const uint64_t address=state.garment_memory_address,bytes=state.garment_memory_bytes;
    if (bytes==UINT64_C(0x800000) && address && !(address&0x1ffff) &&
        address+bytes>address && address+bytes<UINT64_C(0x800000000000) && torso_mapped(pid,address,bytes)) {
        uint8_t expected[4096],observed[4096]; int checked=1;
        for (unsigned sample=0;sample<2;sample++) {
            const uint64_t target=address+(sample?bytes-sizeof(expected):0);
            for (unsigned i=0;i<sizeof(expected);i++) expected[i]=(uint8_t)(i*37u+sample*79u);
            if (wr(pid,target,expected,sizeof(expected)) || rd(pid,target,observed,sizeof(observed)) ||
                memcmp(expected,observed,sizeof(expected))) checked=0;
        }
        if (checked) { puts("GARMENT owned mapping: first/last4KiB CPU write/readback passed; no render resources bound"); result=0; }
    }
    if (garment_memory_request(pid,base,2,&state)) result=1;
    return result;
}
