/* Existing native texture cache only: no slot creation or descriptor writes. */
struct texture_registry_array { uint64_t data; uint32_t count,tag,capacity,padding; };
struct texture_registry_tables { struct texture_registry_array metadata,descriptors,bookkeeping; };
struct texture_registry_sample { uint64_t key,node; uint32_t index,found; uint8_t metadata[128],descriptor[32],bookkeeping[8],hash_node[24]; };
_Static_assert(sizeof(struct texture_registry_tables)==72,"texture registry table layout");
static int texture_registry_info_main(pid_t pid,uint64_t base) {
    const uint64_t root=base+RESOURCE_TRACE_ROOT;
    const uint64_t keys[]={UINT64_C(0x819602aa335ec59a),UINT64_C(0x819602aa335ec5a4),UINT64_C(0x819602aa335ec59d)};
    uint64_t sec,usec,end_sec,end_usec; int status;
    if (torso_identity(pid,&sec,&usec,&status)) return 1;
    for (unsigned attempt=0;attempt<5;attempt++) {
        struct texture_registry_tables tables,after;
        uint8_t hash_header[16],hash_after[16];
        if (rd(pid,root+0xa0,&tables,sizeof(tables)) || rd(pid,root+0x1c0,hash_header,sizeof(hash_header))) return 1;
        uint32_t buckets; memcpy(&buckets,hash_header,4);
        const uint64_t bucket_data=gpu_pool_q(hash_header,8);
        if (!tables.metadata.count || tables.metadata.count>65535 || tables.metadata.count>tables.metadata.capacity ||
            tables.descriptors.count!=tables.metadata.count || tables.bookkeeping.count!=tables.metadata.count ||
            tables.descriptors.count>tables.descriptors.capacity || tables.bookkeeping.count>tables.bookkeeping.capacity ||
            !gpu_pool_cpu_pointer(tables.metadata.data) || !gpu_pool_cpu_pointer(tables.descriptors.data) ||
            !gpu_pool_cpu_pointer(tables.bookkeeping.data) || !buckets || buckets>(1u<<20) || !gpu_pool_cpu_pointer(bucket_data)) return 1;
        struct texture_registry_sample samples[3]={0}; int valid=1;
        for (unsigned i=0;i<3 && valid;i++) {
            struct texture_registry_sample *sample=&samples[i]; sample->key=keys[i];
            const uint32_t hash=(uint32_t)keys[i]^(uint32_t)(keys[i]>>32);
            uint64_t node=0;
            if (rd(pid,bucket_data+(hash%buckets)*8,&node,8)) { valid=0; break; }
            unsigned steps=0;
            while (node) {
                uint8_t bytes[24];
                if (++steps>4096 || !gpu_pool_cpu_pointer(node) || rd(pid,node,bytes,sizeof(bytes))) { valid=0; break; }
                uint32_t observed; memcpy(&observed,bytes+12,4);
                if (gpu_pool_q(bytes,0)==keys[i] && observed==hash) {
                    uint16_t index,duplicate; memcpy(&duplicate,bytes+8,2); memcpy(&index,bytes+10,2);
                    if (index!=duplicate || index>=tables.metadata.count) { valid=0; break; }
                    sample->found=1; sample->index=index; sample->node=node; memcpy(sample->hash_node,bytes,24);
                    if (rd(pid,tables.metadata.data+(uint64_t)index*128,sample->metadata,128) ||
                        rd(pid,tables.descriptors.data+(uint64_t)index*32,sample->descriptor,32) ||
                        rd(pid,tables.bookkeeping.data+(uint64_t)index*8,sample->bookkeeping,8)) valid=0;
                    break;
                }
                const uint64_t next=gpu_pool_q(bytes,16);
                if (next==node) { valid=0; break; }
                node=next;
            }
        }
        for (unsigned i=0;i<3 && valid;i++) if (samples[i].found) {
            const struct texture_registry_sample *sample=&samples[i]; uint8_t bytes[128];
            if (rd(pid,sample->node,bytes,24) || memcmp(bytes,sample->hash_node,24) ||
                rd(pid,tables.metadata.data+(uint64_t)sample->index*128,bytes,128) || memcmp(bytes,sample->metadata,128) ||
                rd(pid,tables.descriptors.data+(uint64_t)sample->index*32,bytes,32) || memcmp(bytes,sample->descriptor,32) ||
                rd(pid,tables.bookkeeping.data+(uint64_t)sample->index*8,bytes,8) || memcmp(bytes,sample->bookkeeping,8)) valid=0;
        }
        if (rd(pid,root+0xa0,&after,sizeof(after)) || rd(pid,root+0x1c0,hash_after,16)) return 1;
        if (!valid || memcmp(&tables,&after,sizeof(tables)) || memcmp(hash_header,hash_after,16)) { usleep(20000); continue; }
        if (torso_identity(pid,&end_sec,&end_usec,&status) || sec!=end_sec || usec!=end_usec) return 1;
        FILE *out=fopen("/data/yotei-outfit/texture-registry-info.json","w"); if (!out) return 1;
        fprintf(out,"{\"pid\":%d,\"start_sec\":%lu,\"start_usec\":%lu,\"read_only\":true,\"consistent_reread\":true,"
            "\"metadata_base\":\"%#lx\",\"descriptor_base\":\"%#lx\",\"count\":%u,\"hash_buckets\":%u,\"textures\":[",
            (int)pid,(unsigned long)sec,(unsigned long)usec,(unsigned long)tables.metadata.data,
            (unsigned long)tables.descriptors.data,tables.metadata.count,buckets);
        for (unsigned i=0;i<3;i++) {
            const struct texture_registry_sample *sample=&samples[i];
            fprintf(out,"%s{\"key\":\"%#lx\",\"found\":%s",i?",":"",(unsigned long)sample->key,sample->found?"true":"false");
            if (sample->found) {
                fprintf(out,",\"index\":%u,\"metadata_key\":\"%#lx\",\"descriptor_address\":\"%#lx\",\"metadata_hex\":\"",
                    sample->index,(unsigned long)gpu_pool_q(sample->metadata,0x18),
                    (unsigned long)(tables.descriptors.data+(uint64_t)sample->index*32));
                for (unsigned j=0;j<128;j++) fprintf(out,"%02x",sample->metadata[j]);
                fprintf(out,"\",\"descriptor_hex\":\"");
                for (unsigned j=0;j<32;j++) fprintf(out,"%02x",sample->descriptor[j]);
                fprintf(out,"\",\"bookkeeping_hex\":\"");
                for (unsigned j=0;j<8;j++) fprintf(out,"%02x",sample->bookkeeping[j]);
                fprintf(out,"\"");
                printf("TEXTURE registry key=%#lx index=%u descriptor=%#lx mip=%u flags=%#x pending-retire=%u\n",
                    (unsigned long)sample->key,sample->index,(unsigned long)(tables.descriptors.data+(uint64_t)sample->index*32),
                    sample->metadata[0x5a],sample->metadata[0x5b],sample->metadata[0x78]);
            }
            fprintf(out,"}");
        }
        fprintf(out,"]}\n"); const int failed=ferror(out); const int closed=fclose(out);
        return failed || closed;
    }
    puts("TEXTURE registry snapshot unstable; no title changes made"); return 1;
}
