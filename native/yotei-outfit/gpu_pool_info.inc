/* Read-only native-pool inventory. No target writes, suspension or engine calls. */
#include "gpu_pool.h"
#include "resource_trace.h"
struct gpu_pool_header {
    uint64_t allocated,free_head,free_tail,allocator,node_pool,physical,ids;
    uint32_t count,tag,capacity,padding;
    uint64_t aux_physical,aux_ids;
    uint32_t aux_count,aux_tag,aux_capacity,aux_padding;
};
_Static_assert(sizeof(struct gpu_pool_header)==0x68,"pool snapshot layout");
_Static_assert(offsetof(struct gpu_pool_header,count)==0x38,"pool count offset");
struct gpu_pool_node { uint64_t address; uint8_t data[0x50]; };
static uint64_t gpu_pool_q(const uint8_t *bytes,size_t offset) {
    uint64_t value; memcpy(&value,bytes+offset,sizeof(value)); return value;
}
static int gpu_pool_cpu_pointer(uint64_t address) {
    return !(address&7) && ((address>=UINT64_C(0x1000000000) && address<UINT64_C(0x1028000000)-0x50) ||
        (address>=UINT64_C(0x8000000000) && address<UINT64_C(0x9000000000)-0x50));
}
static int gpu_pool_info_main(pid_t pid,uint64_t base) {
    const uint64_t header_address=base+0x71519d0;
    const uint64_t wanted=UINT64_C(0x800000);
    uint64_t sec,usec,end_sec,end_usec; int status;
    if (torso_identity(pid,&sec,&usec,&status)) return 1;
    const struct { uint64_t va; uint8_t bytes[8]; } fingerprints[]={
        {0x942f90,{0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56}},
        {0x943090,{0x4c,0x8b,0x0f,0x48,0x85,0xf6,0x0f,0x94}},
        {0x15a86c0,{0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56}}
    };
    for (unsigned i=0;i<sizeof(fingerprints)/sizeof(fingerprints[0]);i++) {
        uint8_t bytes[8];
        if (rd(pid,base+fingerprints[i].va,bytes,8) || memcmp(bytes,fingerprints[i].bytes,8)) {
            puts("GPU POOL native code fingerprint differs"); return 1;
        }
    }
    uint16_t *ids=malloc(GPU_POOL_PAGES*2),*again=malloc(GPU_POOL_PAGES*2);
    struct gpu_pool_node *nodes=calloc(4096,sizeof(*nodes));
    int result=1;
    if (!ids || !again || !nodes) goto done;
    for (unsigned attempt=0;attempt<5;attempt++) {
        struct gpu_pool_header header,after;
        if (rd(pid,header_address,&header,sizeof(header))) break;
        if (header.capacity!=GPU_POOL_PAGES || header.count>header.capacity ||
            header.aux_capacity!=0x1540 || header.aux_count>header.aux_capacity ||
            (header.physical&(GPU_POOL_PAGE_BYTES-1)) || !gpu_pool_cpu_pointer(header.ids)) {
            puts("GPU POOL header layout/counts refused"); break;
        }
        const size_t id_bytes=(size_t)header.count*2;
        if (id_bytes && rd(pid,header.ids,ids,id_bytes)) break;
        unsigned count=0; uint64_t cursor=header.free_head,previous=0,candidate=0;
        int valid=1;
        while (cursor) {
            if (count==4096 || !gpu_pool_cpu_pointer(cursor)) { valid=0; break; }
            for (unsigned i=0;i<count;i++) if (nodes[i].address==cursor) valid=0;
            if (!valid) break;
            struct gpu_pool_node *node=&nodes[count]; node->address=cursor;
            if (rd(pid,cursor,node->data,sizeof(node->data))) { valid=0; break; }
            const uint64_t start=gpu_pool_q(node->data,0x28),size=gpu_pool_q(node->data,0x30);
            if (gpu_pool_q(node->data,0x48)!=previous || node->data[0x3a] || !gpu_pool_span_valid(start,size)) {
                valid=0; break;
            }
            if (!candidate) (void)gpu_pool_first_fit(start,size,wanted,&candidate);
            count++; previous=cursor; cursor=gpu_pool_q(node->data,0x40);
        }
        if (previous!=header.free_tail) valid=0;
        for (unsigned i=0;valid && i<count;i++) {
            uint8_t bytes[0x50];
            if (rd(pid,nodes[i].address,bytes,sizeof(bytes)) || memcmp(bytes,nodes[i].data,sizeof(bytes))) valid=0;
        }
        if ((id_bytes && rd(pid,header.ids,again,id_bytes)) ||
            rd(pid,header_address,&after,sizeof(after))) break;
        if (!valid || memcmp(&header,&after,sizeof(header)) || memcmp(ids,again,id_bytes)) {
            usleep(20000); continue;
        }
        if (!gpu_pool_ids_valid(ids,header.count,header.capacity)) {
            puts("GPU POOL duplicate/out-of-range free page IDs refused"); break;
        }
        if (torso_identity(pid,&end_sec,&end_usec,&status) || sec!=end_sec || usec!=end_usec) break;
        uint64_t original=0;
        if (rd(pid,base+0x15af9a3,&original,8) || original!=UINT64_C(0x125800000)) break;
        uint8_t call[5]; int32_t displacement;
        if (rd(pid,base+RESOURCE_TRACE_SITE,call,sizeof(call)) || call[0]!=0xe8) break;
        memcpy(&displacement,call+1,4);
        const uint64_t sync_target=(uint64_t)((int64_t)(base+RESOURCE_TRACE_SITE+5)+displacement);
        const char *path="/data/yotei-outfit/gpu-pool-info.json";
        FILE *out=fopen(path,"w"); if (!out) break;
        fprintf(out,"{\n  \"pid\":%d,\"base\":\"%#lx\",\"start_sec\":%lu,\"start_usec\":%lu,\n"
            "  \"read_only\":true,\"consistent_reread\":true,\"reservation\":false,\n"
            "  \"pool_header\":\"%#lx\",\"physical_base\":\"%#lx\",\"page_bytes\":%lu,\n"
            "  \"free_pages\":%u,\"capacity_pages\":%u,\"free_bytes\":%lu,\"free_ids_pointer\":\"%#lx\",\n"
            "  \"probe_bytes\":%lu,\"probe_pages\":%lu,\"virtual_first_fit\":\"%#lx\",\n"
            "  \"virtual_reserve_va\":\"0x942f90\",\"virtual_release_va\":\"0x943090\",\"page_commit_va\":\"0x15a86c0\",\n"
            "  \"resource_sync_target\":\"%#lx\",\"resource_sync_callsite_original\":%s,\n"
            "  \"free_spans\":[",
            (int)pid,(unsigned long)base,(unsigned long)sec,(unsigned long)usec,
            (unsigned long)header_address,(unsigned long)header.physical,(unsigned long)GPU_POOL_PAGE_BYTES,
            header.count,header.capacity,(unsigned long)(header.count*GPU_POOL_PAGE_BYTES),(unsigned long)header.ids,
            (unsigned long)wanted,(unsigned long)(wanted/GPU_POOL_PAGE_BYTES),(unsigned long)candidate,
            (unsigned long)sync_target,sync_target==base+RESOURCE_TRACE_SYNC?"true":"false");
        for (unsigned i=0;i<count;i++) fprintf(out,"%s{\"node\":\"%#lx\",\"start\":\"%#lx\",\"bytes\":%lu}",i?",":"",
            (unsigned long)nodes[i].address,(unsigned long)gpu_pool_q(nodes[i].data,0x28),
            (unsigned long)gpu_pool_q(nodes[i].data,0x30));
        fprintf(out,"],\n  \"free_page_ids\":[");
        for (uint32_t i=0;i<header.count;i++) fprintf(out,"%s%u",i?",":"",ids[i]);
        fprintf(out,"]\n}\n");
        const int failed=ferror(out); const int closed=fclose(out);
        if (failed || closed) break;
        printf("GPU POOL read-only pid=%d free=%u/%u pages (%luKiB) virtual-spans=%u first-fit=%#lx\n",
            (int)pid,header.count,header.capacity,(unsigned long)(header.count*GPU_POOL_PAGE_BYTES/1024),
            count,(unsigned long)candidate);
        printf("GPU POOL %luMiB proposal needs %lu pages; physical-capacity=%s; candidate is NOT reserved\n",
            (unsigned long)(wanted>>20),(unsigned long)(wanted/GPU_POOL_PAGE_BYTES),
            header.count>=wanted/GPU_POOL_PAGE_BYTES?"available in sample":"insufficient");
        puts(path); result=0; goto done;
    }
    puts("GPU POOL inventory incomplete/unstable; no target changes made");
done:
    free(nodes); free(again); free(ids); return result;
}
