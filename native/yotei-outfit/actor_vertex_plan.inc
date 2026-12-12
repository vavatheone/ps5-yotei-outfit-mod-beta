/* Inputs consumed by13db4d0: [effect+10]+78/+80 is a signed semantic list;
 * [SFx+a8] remaps each semantic to an SMesh GPU-descriptor ordinal. Semantic-1
 * emits a native default descriptor. Read-only; no shader method is called. */
struct actor_vertex_plan {
    uint64_t metadata,semantics,remap;
    int32_t count;
    int8_t semantic[16],ordinal[16];
    unsigned valid,stable;
};
static void actor_vertex_plan_read(pid_t pid,uint64_t fx,uint64_t effect,struct actor_vertex_plan *capture) {
    memset(capture,0,sizeof(*capture));
    if (rd(pid,effect+0x10,&capture->metadata,8) || !gpu_pool_cpu_pointer(capture->metadata) ||
        rd(pid,capture->metadata+0x78,&capture->semantics,8) || rd(pid,capture->metadata+0x80,&capture->count,4) ||
        capture->count<0 || capture->count>16 || rd(pid,fx+0xa8,&capture->remap,8)) return;
    const size_t count=(size_t)capture->count;
    if (count && (!gpu_pool_cpu_pointer(capture->semantics&~UINT64_C(7)) ||
        rd(pid,capture->semantics,capture->semantic,count))) return;
    for (size_t i=0;i<count;i++) {
        const int semantic=capture->semantic[i];capture->ordinal[i]=-1;
        if (semantic==-1) continue;
        if (semantic<0 || semantic>=64 || !gpu_pool_cpu_pointer(capture->remap&~UINT64_C(7)) ||
            rd(pid,capture->remap+(unsigned)semantic,&capture->ordinal[i],1)) return;
    }
    capture->valid=1;
    uint64_t metadata=0,semantics=0,remap=0;int32_t observed_count=-1;int8_t check[16];
    capture->stable=!rd(pid,effect+0x10,&metadata,8) && metadata==capture->metadata &&
        !rd(pid,metadata+0x78,&semantics,8) && semantics==capture->semantics &&
        !rd(pid,metadata+0x80,&observed_count,4) && observed_count==capture->count &&
        !rd(pid,fx+0xa8,&remap,8) && remap==capture->remap &&
        (!count || (!rd(pid,semantics,check,count) && !memcmp(check,capture->semantic,count)));
    for (size_t i=0;capture->stable && i<count;i++) if (capture->semantic[i]>=0) {
        int8_t ordinal=0;
        if (rd(pid,remap+(unsigned)capture->semantic[i],&ordinal,1) || ordinal!=capture->ordinal[i]) capture->stable=0;
    }
}
static void actor_vertex_plan_json(FILE *out,const struct actor_vertex_plan *capture) {
    fprintf(out,"{\"valid\":%u,\"stable\":%u,\"metadata\":\"%#lx\",\"semantic_table\":\"%#lx\","
        "\"remap_table\":\"%#lx\",\"count\":%d,\"fetches\":[",capture->valid,capture->stable,
        (unsigned long)capture->metadata,(unsigned long)capture->semantics,(unsigned long)capture->remap,capture->count);
    for (int32_t i=0;capture->valid && i<capture->count;i++)
        fprintf(out,"%s{\"fetch\":%d,\"semantic_id\":%d,\"descriptor_ordinal\":%d,\"native_default\":%s}",
            i?",":"",i,(int)capture->semantic[i],(int)capture->ordinal[i],capture->semantic[i]==-1?"true":"false");
    fprintf(out,"]}");
}
