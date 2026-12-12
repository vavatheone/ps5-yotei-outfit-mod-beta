/* Read the ordinal->stage/register plans selected by13da9d0 and consumed by
 *13da860. No native method is called. These plans establish intended binding;
 * they are not a capture of the GPU command stream. */
#include "actor_vertex_plan.inc"
struct actor_texture_plan {
    uint64_t effect,address;
    uint64_t setup_method,draw_method;
    uint32_t draw_type;
    unsigned draw_type_readable;
    uint8_t raw[2+32*4];
    unsigned valid;
    struct actor_vertex_plan vertex;
};
struct actor_texture_plans {
    uint64_t table;
    unsigned count,table_stable;
    struct actor_texture_plan plans[16];
};
static void actor_texture_plans_read(pid_t pid,uint64_t fx,const uint64_t *effects,unsigned count,
                                     struct actor_texture_plans *capture) {
    memset(capture,0,sizeof(*capture));
    if (!count || count>16 || rd(pid,fx+0xa0,&capture->table,8) || !gpu_pool_cpu_pointer(capture->table)) return;
    capture->count=count;
    uint64_t pointers[16],after[16];
    if (rd(pid,capture->table,pointers,(size_t)count*8)) return;
    for (unsigned i=0;i<count;i++) {
        struct actor_texture_plan *plan=&capture->plans[i];
        plan->effect=effects[i];plan->address=pointers[i];
        actor_vertex_plan_read(pid,fx,plan->effect,&plan->vertex);
        if (gpu_pool_cpu_pointer(plan->effect)) plan->draw_type_readable=!rd(pid,plan->effect+0xe4,&plan->draw_type,4);
        uint64_t vtable=0;
        if (!rd(pid,plan->effect,&vtable,8) && vtable && vtable<=UINT64_MAX-0x40) {
            (void)rd(pid,vtable+0x30,&plan->draw_method,8);
            (void)rd(pid,vtable+0x38,&plan->setup_method,8);
        }
        /* Plans are packed byte streams, unlike the aligned pointer table. */
        if (!gpu_pool_cpu_pointer(plan->address&~UINT64_C(7)) || rd(pid,plan->address,plan->raw,2) || plan->raw[0]>32) continue;
        const size_t bytes=2+(size_t)plan->raw[0]*4;
        uint8_t check[sizeof(plan->raw)];
        if (rd(pid,plan->address,plan->raw,bytes) || plan->raw[0]>32 ||
            bytes!=2+(size_t)plan->raw[0]*4 || rd(pid,plan->address,check,bytes) || memcmp(plan->raw,check,bytes)) continue;
        plan->valid=1;
    }
    uint64_t table=0;
    capture->table_stable=!rd(pid,fx+0xa0,&table,8) && table==capture->table &&
        !rd(pid,table,after,(size_t)count*8) && !memcmp(pointers,after,(size_t)count*8);
}
static void actor_texture_plans_json(FILE *out,const struct actor_texture_plans *capture) {
    fprintf(out,"{\"scope\":\"native texture ordinal/stage/register plan; not a live GPU command capture\","
        "\"table\":\"%#lx\",\"table_stable\":%u,\"effects\":[",(unsigned long)capture->table,capture->table_stable);
    for (unsigned i=0;i<capture->count;i++) {
        const struct actor_texture_plan *plan=&capture->plans[i];
        fprintf(out,"%s{\"effect\":\"%#lx\",\"plan\":\"%#lx\",\"valid\":%u,\"draw_type_readable\":%u,\"draw_type\":%u,"
            "\"draw_method\":\"%#lx\",\"setup_method\":\"%#lx\",\"bindings\":[",
            i?",":"",(unsigned long)plan->effect,(unsigned long)plan->address,plan->valid,plan->draw_type_readable,plan->draw_type,
            (unsigned long)plan->draw_method,(unsigned long)plan->setup_method);
        for (unsigned j=0;plan->valid && j<plan->raw[0];j++) {
            uint16_t destination,ordinal;
            memcpy(&destination,plan->raw+2+j*4,2);memcpy(&ordinal,plan->raw+4+j*4,2);
            fprintf(out,"%s{\"ordinal\":%u,\"stage_mask\":%u,\"register\":%u,\"within_nine_texture_records\":%s}",
                j?",":"",ordinal,destination>>8,destination&255,ordinal<9?"true":"false");
        }
        fprintf(out,"],\"vertex_plan\":");actor_vertex_plan_json(out,&plan->vertex);fprintf(out,"}");
    }
    fprintf(out,"]}");
}
