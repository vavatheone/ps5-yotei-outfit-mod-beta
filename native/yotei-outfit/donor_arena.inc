/* Donor arena: the equipped clothing group's streamed geometry block (game memory).
 * donor_arena_find resolves [lo,hi) from the group's mesh records; read-only. */
#ifndef DONOR_GROUP
#define DONOR_GROUP 321
#endif
struct donor_arena { uint64_t lo,hi,id,first_mesh,first_idx,rec[6],idx[6]; unsigned meshes,valid; };
static int donor_arena_find(pid_t pid,const struct outfit_control *state,unsigned group,struct donor_arena *arena) {
    memset(arena,0,sizeof(*arena));
    uint64_t array=0; uint32_t count=0; uint8_t g[0x68];
    if (rd(pid,state->model_source+0xc0,&array,8) || rd(pid,state->model_source+0xc8,&count,4) || !count || count>65536 ||
        group>=state->model_bits || rd(pid,state->model_table+(uint64_t)group*0x68,g,sizeof(g))) return 1;
    uint16_t range[2]; memcpy(range,g+8,4);
    if (range[1]<=range[0] || range[1]>count || range[1]-range[0]>256) return 1;
    uint64_t lo=~UINT64_C(0),hi=0,total=0;
    for (unsigned m=range[0];m<range[1];m++) {
        uint64_t mesh=0,id=0,indices=0,attrs=0; uint8_t header[0x80]; uint16_t nattr=0; uint32_t nidx=0;
        struct { uint64_t pointer; uint32_t format,gpu_format,stride,count; } attr[16];
        if (rd(pid,array+(uint64_t)m*8,&mesh,8) || !skeleton_cpu_pointer(mesh) || rd(pid,mesh,header,sizeof(header))) return 1;
        memcpy(&id,header,8); memcpy(&indices,header+0x58,8); memcpy(&attrs,header+0x60,8); memcpy(&nattr,header+0x70,2); memcpy(&nidx,header+0x74,4);
        if (!nattr || nattr>16 || !skeleton_cpu_pointer(attrs) || rd(pid,attrs,attr,(size_t)nattr*24) || !indices) return 1;
        if (arena->id && arena->id!=id) return 1;
        arena->id=id; if (!arena->first_mesh) { arena->first_mesh=mesh; arena->first_idx=indices; }
        if (m-range[0]<6) { arena->rec[m-range[0]]=mesh; arena->idx[m-range[0]]=indices; }
        uint64_t a=indices,b=indices+(uint64_t)nidx*2;
        for (unsigned k=0;k<nattr;k++) { if (attr[k].pointer<a) a=attr[k].pointer; if (attr[k].pointer+(uint64_t)attr[k].stride*attr[k].count>b) b=attr[k].pointer+(uint64_t)attr[k].stride*attr[k].count; }
        if (a<lo) lo=a; if (b>hi) hi=b; total+=b-a; arena->meshes++;
    }
    if (hi<=lo || total!=hi-lo) { printf("DONOR arena not contiguous lo %#lx hi %#lx sum %#lx\n",(unsigned long)lo,(unsigned long)hi,(unsigned long)total); return 1; }
    arena->lo=lo; arena->hi=hi; arena->valid=1; return 0;
}
static uint64_t donor_arena_hash(pid_t pid,uint64_t lo,uint64_t hi) {
    static uint8_t buffer[0x10000]; uint64_t h=UINT64_C(0xcbf29ce484222325);
    for (uint64_t at=lo;at<hi;) {
        const size_t n=hi-at>sizeof(buffer)?sizeof(buffer):(size_t)(hi-at);
        if (kernel_proc_copyout(pid,(intptr_t)at,buffer,n)) return 0;
        for (size_t i=0;i<n;i+=8) { uint64_t w=0; memcpy(&w,buffer+i,n-i>=8?8:n-i); h=(h^w)*UINT64_C(0x100000001b3); }
        at+=n;
    }
    return h;
}
/* Guard for writes into a borrowed arena: the game streams the spa clothing out when the
 * spa look ends (cutscene, respawn, our own off), and may reuse the memory. Every write
 * re-checks: the group is still shown, the first donor mesh still points at the same
 * index stream, and the arena's first and last pages are mapped with the same protection. */
/* kernel_get_vmem_protection intermittently reports -1 for mapped pages (seen moving
 * between queries); a page counts as changed only if four queries in a row disagree. */
static int donor_prot_same(pid_t pid,uint64_t page,int want) {
    for (unsigned k=0;k<4;k++) { if (kernel_get_vmem_protection(pid,(intptr_t)page,0x4000)==want) return 1; usleep(2000); }
    return 0;
}
static struct { int armed,lost,seen_shown; uint64_t lo,hi,mesh,idx,id,rec[6],idx_lod[6],effective; unsigned bit,meshes,why; int prot_lo,prot_hi; } donor_guard;
__attribute__((unused)) static int donor_guard_arm(pid_t pid,const struct outfit_control *state,const struct donor_arena *a) {
    memset(&donor_guard,0,sizeof(donor_guard));
    int plo=-1,phi=-1;
    for (unsigned k=0;k<4 && (plo==-1 || phi==-1);k++) {
        if (plo==-1) plo=kernel_get_vmem_protection(pid,(intptr_t)(a->lo&~UINT64_C(0x3fff)),0x4000);
        if (phi==-1) phi=kernel_get_vmem_protection(pid,(intptr_t)((a->hi-1)&~UINT64_C(0x3fff)),0x4000);
        usleep(2000);
    }
    if (plo==-1 || phi==-1 || !(plo&2) || !(phi&2)) { printf("DONOR guard: arena not mapped writable (%#x/%#x)\n",(unsigned)plo,(unsigned)phi); return 1; }
    donor_guard.lo=a->lo; donor_guard.hi=a->hi; donor_guard.mesh=a->first_mesh; donor_guard.idx=a->first_idx;
    donor_guard.id=a->id; donor_guard.meshes=a->meshes;
    for (unsigned i=0;i<6;i++) { donor_guard.rec[i]=a->rec[i]; donor_guard.idx_lod[i]=a->idx[i]; }
    donor_guard.effective=state->model_effective+(uint64_t)(DONOR_GROUP/64)*8; donor_guard.bit=DONOR_GROUP%64;
    donor_guard.prot_lo=plo; donor_guard.prot_hi=phi;
    uint64_t w=0; if (rd(pid,donor_guard.effective,&w,8)) return 1;
    donor_guard.seen_shown=!((w>>donor_guard.bit)&1);
    donor_guard.armed=1; return 0;
}
__attribute__((unused)) static int donor_guard_ok(pid_t pid) {
    if (!donor_guard.armed) return 1;
    if (donor_guard.lost) return 0;
    uint64_t w=1,idx=0; int why=0;
    const int ew=rd(pid,donor_guard.effective,&w,8); const unsigned hidden=(unsigned)((w>>donor_guard.bit)&1);
    if (!ew && !hidden) donor_guard.seen_shown=1;
    /* page protection is a slow kernel query: check it about once a second */
    static unsigned prot_tick; int slo=1,shi=1;
    if (++prot_tick>=60) { prot_tick=0;
        slo=donor_prot_same(pid,donor_guard.lo&~UINT64_C(0x3fff),donor_guard.prot_lo);
        shi=donor_prot_same(pid,(donor_guard.hi-1)&~UINT64_C(0x3fff),donor_guard.prot_hi); }
    const int plo=slo?donor_guard.prot_lo:-1,phi=shi?donor_guard.prot_hi:-1;
    if (ew) why=1; else if (donor_guard.seen_shown && hidden) why=2;
    else if (rd(pid,donor_guard.mesh+0x58,&idx,8)) why=3; else if (idx!=donor_guard.idx) why=4;
    else if (plo!=donor_guard.prot_lo || phi!=donor_guard.prot_hi) why=5;
    if (why) {
        donor_guard.lost=1;
        donor_guard.why=(unsigned)why;
        printf("DONOR guard: arena no longer ours (reason %d: hidden=%u idx %#lx/%#lx prot %#x/%#x was %#x/%#x); all writes into it stopped\n",why,hidden,
            (unsigned long)idx,(unsigned long)donor_guard.idx,(unsigned)plo,(unsigned)phi,(unsigned)donor_guard.prot_lo,(unsigned)donor_guard.prot_hi);
        fflush(stdout); return 0;
    }
    return 1;
}
__attribute__((unused)) static unsigned donor_guard_reason(void) {
    return donor_guard.armed && donor_guard.lost ? donor_guard.why : 0;
}
/* All six donor LOD records replaced by our garment must still describe the
 * same index stream inside the armed arena. */
__attribute__((unused)) static int donor_guard_records_live(pid_t pid) {
    if (!donor_guard.armed || donor_guard.lost) return 0;
    for (unsigned i=0;i<6;i++) {
        uint64_t idx=0;
        if (!donor_guard.rec[i] || rd(pid,donor_guard.rec[i]+0x58,&idx,8) || idx!=donor_guard.idx_lod[i]) return 0;
    }
    return 1;
}
/* Mode 50: watch the donor arena for 180 s (address + content hash), read-only. */
static int donor_watch_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0};
    if (model_configure(pid,base,&state,0)) return 1;
    struct donor_arena first,now; uint64_t h0=0;
    if (donor_arena_find(pid,&state,DONOR_GROUP,&first)) { puts("DONOR arena refused"); return 1; }
    h0=donor_arena_hash(pid,first.lo,first.hi);
    printf("DONOR group %u id %016lx meshes %u arena %#lx..%#lx (%#lx bytes) hash %016lx\n",DONOR_GROUP,(unsigned long)first.id,first.meshes,
        (unsigned long)first.lo,(unsigned long)first.hi,(unsigned long)(first.hi-first.lo),(unsigned long)h0);
    unsigned changes=0;
    for (unsigned t=0;t<90;t++) {
        sleep(2);
        struct outfit_control s2={0};
        if (model_configure(pid,base,&s2,0) || donor_arena_find(pid,&s2,DONOR_GROUP,&now)) { printf("DONOR t=%u resolve failed\n",t*2); changes++; continue; }
        const uint64_t h=donor_arena_hash(pid,now.lo,now.hi);
        if (now.lo!=first.lo || now.hi!=first.hi || h!=h0) { printf("DONOR t=%u changed arena %#lx..%#lx hash %016lx\n",t*2,(unsigned long)now.lo,(unsigned long)now.hi,(unsigned long)h); changes++; first=now; h0=h; }
    }
    printf("DONOR watch done: %u changes\n",changes);
    return 0;
}
/* Mode 51: dump the donor arena + per-mesh layout to /data/yotei-outfit/donor-arena.bin, read-only. */
static int donor_dump_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0}; struct donor_arena a;
    if (model_configure(pid,base,&state,0) || donor_arena_find(pid,&state,DONOR_GROUP,&a)) { puts("DONOR dump refused"); return 1; }
    FILE *out=fopen("/data/yotei-outfit/donor-arena.bin.tmp","wb"); if (!out) return 1;
    static uint8_t buffer[0x10000];
    fwrite(&a.lo,8,1,out); fwrite(&a.hi,8,1,out); unsigned fails=0,rdfails=0;
    printf("DONOR protection %#x\n",(unsigned)kernel_get_vmem_protection(pid,(intptr_t)(a.lo&~UINT64_C(0x3fff)),0x4000));
    for (uint64_t at=a.lo;at<a.hi;) {
        const size_t n=a.hi-at>sizeof(buffer)?sizeof(buffer):(size_t)(a.hi-at);
        if (kernel_proc_copyout(pid,(intptr_t)at,buffer,n)) { fails++; if (rd(pid,at,buffer,n)) { memset(buffer,0,n); rdfails++; } }
        fwrite(buffer,1,n,out); at+=n;
    }
    fclose(out); rename("/data/yotei-outfit/donor-arena.bin.tmp","/data/yotei-outfit/donor-arena.bin");
    printf("DONOR copyout fails %u rd fails %u\n",fails,rdfails);
    printf("DONOR dump %#lx..%#lx hash %016lx\n",(unsigned long)a.lo,(unsigned long)a.hi,(unsigned long)donor_arena_hash(pid,a.lo,a.hi));
    return 0;
}
/* Mode 52: donor arena status without touching its contents: address range from the
 * mesh records, page protection at both ends, and the group's effective bit. */
static int donor_check_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0}; struct donor_arena a;
    if (model_configure(pid,base,&state,0) || donor_arena_find(pid,&state,DONOR_GROUP,&a)) { puts("DONOR check: arena records refused"); return 1; }
    uint64_t w=0; rd(pid,state.model_effective+(uint64_t)(DONOR_GROUP/64)*8,&w,8);
    uint64_t lw=0; rd(pid,state.model_local+(uint64_t)(DONOR_GROUP/64)*8,&lw,8);
    printf("DONOR check arena %#lx..%#lx prot lo %#x hi %#x effective-bit %u local-bit %u\n",(unsigned long)a.lo,(unsigned long)a.hi,
        (unsigned)kernel_get_vmem_protection(pid,(intptr_t)(a.lo&~UINT64_C(0x3fff)),0x4000),
        (unsigned)kernel_get_vmem_protection(pid,(intptr_t)((a.hi-1)&~UINT64_C(0x3fff)),0x4000),
        (unsigned)((w>>(DONOR_GROUP%64))&1),(unsigned)((lw>>(DONOR_GROUP%64))&1));
    return 0;
}
/* Mode 53: page-by-page protection map of the donor arena (no content access). */
static int donor_pages_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0}; struct donor_arena a;
    if (model_configure(pid,base,&state,0) || donor_arena_find(pid,&state,DONOR_GROUP,&a)) { puts("DONOR pages: refused"); return 1; }
    uint64_t w=0; rd(pid,state.model_effective+(uint64_t)(DONOR_GROUP/64)*8,&w,8);
    printf("DONOR pages %#lx..%#lx shown=%u\n",(unsigned long)a.lo,(unsigned long)a.hi,(unsigned)!((w>>(DONOR_GROUP%64))&1));
    int last=-2; uint64_t start=0;
    for (uint64_t p=a.lo&~UINT64_C(0x3fff);p<a.hi;p+=0x4000) {
        const int pr=kernel_get_vmem_protection(pid,(intptr_t)p,0x4000);
        if (pr!=last) { if (last!=-2) printf("  %#lx..%#lx prot %#x\n",(unsigned long)start,(unsigned long)p,(unsigned)last); start=p; last=pr; }
    }
    printf("  %#lx..%#lx prot %#x\n",(unsigned long)start,(unsigned long)a.hi,(unsigned)last);
    return 0;
}
