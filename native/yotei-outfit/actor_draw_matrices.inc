/* Read-only inputs consumed by c53d80, not a GPU skin-palette claim.
 * RSI=manager, RDX=binding entry:
 * source rows = [manager+48]+10, stride48, index=u16(entry+1c)
 * actor rows  = [manager+68]+268, stride64, index=u16(entry+1e).
 * The native routine has no count read on these paths. We cap survey indices,
 * validate pointer arithmetic and record read failures instead of inventing a
 * palette length. Mutable matrix contents need not match between frames. */
struct actor_draw_matrix_sample {
    uint32_t binding_index;
    uint16_t source_index,actor_index;
    uint64_t source_address,actor_address;
    uint8_t source[48],actor[64];
    unsigned source_readable,actor_readable;
};
struct actor_draw_matrix_capture {
    uint64_t definition,owner,source_rows,actor_rows;
    unsigned chains_readable,identity_stable,count;
    struct actor_draw_matrix_sample samples[5];
};
static void actor_draw_matrices_read(pid_t pid,uint64_t manager,uint64_t hero,
                                     const uint8_t *entries,uint32_t count,
                                     struct actor_draw_matrix_capture *capture) {
    memset(capture,0,sizeof(*capture));
    if (rd(pid,manager+0x48,&capture->definition,8) || !gpu_pool_cpu_pointer(capture->definition) ||
        rd(pid,manager+0x68,&capture->owner,8) || capture->owner!=hero ||
        rd(pid,capture->definition+0x10,&capture->source_rows,8) || !gpu_pool_cpu_pointer(capture->source_rows) ||
        rd(pid,hero+0x268,&capture->actor_rows,8) || !gpu_pool_cpu_pointer(capture->actor_rows)) return;
    capture->chains_readable=1;
    const unsigned selected[]={0,4282,4287,4324,4340};
    for (unsigned i=0;i<sizeof(selected)/sizeof(selected[0]);i++) {
        const unsigned index=selected[i];if (index>=count) continue;
        struct actor_draw_matrix_sample *sample=&capture->samples[capture->count++];
        sample->binding_index=index;
        memcpy(&sample->source_index,entries+(size_t)index*32+0x1c,2);
        memcpy(&sample->actor_index,entries+(size_t)index*32+0x1e,2);
        if (sample->source_index<4096 && capture->source_rows<=UINT64_MAX-(uint64_t)sample->source_index*48-48) {
            sample->source_address=capture->source_rows+(uint64_t)sample->source_index*48;
            sample->source_readable=!rd(pid,sample->source_address,sample->source,sizeof(sample->source));
        }
        if (sample->actor_index<4096 && capture->actor_rows<=UINT64_MAX-(uint64_t)sample->actor_index*64-64) {
            sample->actor_address=capture->actor_rows+(uint64_t)sample->actor_index*64;
            sample->actor_readable=!rd(pid,sample->actor_address,sample->actor,sizeof(sample->actor));
        }
    }
    uint64_t definition=0,owner=0,source_rows=0,actor_rows=0;
    capture->identity_stable=!rd(pid,manager+0x48,&definition,8) && definition==capture->definition &&
        !rd(pid,manager+0x68,&owner,8) && owner==hero &&
        !rd(pid,definition+0x10,&source_rows,8) && source_rows==capture->source_rows &&
        !rd(pid,hero+0x268,&actor_rows,8) && actor_rows==capture->actor_rows;
}
static void actor_draw_matrices_json(FILE *out,const struct actor_draw_matrix_capture *capture) {
    fprintf(out,"{\"scope\":\"CPU draw transform inputs; GPU skin palette unverified\","
        "\"chains_readable\":%u,\"identity_stable\":%u,\"source_rows\":\"%#lx\",\"actor_rows\":\"%#lx\",\"samples\":[",
        capture->chains_readable,capture->identity_stable,(unsigned long)capture->source_rows,(unsigned long)capture->actor_rows);
    for (unsigned i=0;i<capture->count;i++) {
        const struct actor_draw_matrix_sample *sample=&capture->samples[i];
        fprintf(out,"%s{\"binding_index\":%u,\"source_index\":%u,\"actor_index\":%u,"
            "\"source_address\":\"%#lx\",\"actor_address\":\"%#lx\",\"source_readable\":%u,\"actor_readable\":%u,\"source_hex\":\"",
            i?",":"",sample->binding_index,sample->source_index,sample->actor_index,
            (unsigned long)sample->source_address,(unsigned long)sample->actor_address,sample->source_readable,sample->actor_readable);
        if (sample->source_readable) actor_info_hex(out,sample->source,sizeof(sample->source));
        fprintf(out,"\",\"actor_hex\":\"");
        if (sample->actor_readable) actor_info_hex(out,sample->actor,sizeof(sample->actor));
        fprintf(out,"\"}");
    }
    fprintf(out,"]}");
}
