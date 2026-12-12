#include "garment_upload.h"
#include "texture_descriptors.h"
struct garment_upload_result {
    uint64_t bytes,hash,source_hash,relocation_base,first_call,last_call;
    uint32_t sections,verified,claimed_before,claimed_after,descriptors;
};
static uint8_t *garment_upload_load(void) {
    FILE *file=fopen("/data/yotei-outfit/garment-upload.bin","rb");
    if (!file) return NULL;
    struct stat status;
    if (fstat(fileno(file),&status) || status.st_size!=(off_t)GARMENT_UPLOAD_BYTES) { fclose(file); return NULL; }
    uint8_t *image=malloc((size_t)GARMENT_UPLOAD_BYTES);
    const int loaded=image && fread(image,1,(size_t)GARMENT_UPLOAD_BYTES,file)==(size_t)GARMENT_UPLOAD_BYTES;
    fclose(file);
    if (!loaded) { free(image); return NULL; }
    const int parsed=garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES);
    if (parsed) { printf("GARMENT upload image validation failed code=%d\n",parsed); free(image); return NULL; }
    return image;
}
static int resource_pool_command(pid_t pid,const struct resource_trace_session *session,uint32_t command,
                                 struct resource_pool_memory *pool) {
    if (resource_trace_identity(pid,session) || rd(pid,RESOURCE_POOL_STATE,pool,sizeof(*pool)) ||
        pool->magic!=RESOURCE_POOL_MAGIC || (command && pool->request)) return 1;
    if (command && wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,request),&command,4)) return 1;
    for (unsigned i=0;i<100;i++) {
        if (resource_trace_identity(pid,session) || rd(pid,RESOURCE_POOL_STATE,pool,sizeof(*pool))) return 1;
        if (!pool->request) return 0;
        usleep(50000);
    }
    return 1;
}
static int garment_upload_owned(pid_t pid,const struct resource_trace_session *session,uint64_t address) {
    struct resource_pool_memory pool;
    return !resource_trace_identity(pid,session) && !rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool)) &&
        pool.magic==RESOURCE_POOL_MAGIC && pool.address==address && pool.status==2 && !pool.request &&
        pool.owned_pages==RESOURCE_POOL_TEST_PAGES && pool.mapped_pages==RESOURCE_POOL_TEST_PAGES;
}
static int garment_upload_transfer(pid_t pid,const struct resource_trace_session *session,
                                   const struct resource_pool_memory *pool,uint8_t *image,
                                   struct garment_upload_result *result,int relocate) {
    const uint64_t address=pool->address;
    if (!image || !address || !torso_mapped(pid,address,(size_t)GARMENT_UPLOAD_BYTES) ||
        !garment_upload_owned(pid,session,address)) return 1;
    const struct garment_upload_header *header=(const void *)image;
    result->source_hash=garment_upload_hash(image,(size_t)GARMENT_UPLOAD_BYTES);
    if (relocate) {
        const int fixed=texture_descriptors_relocate(image,(size_t)GARMENT_UPLOAD_BYTES,address);
        if (fixed) { printf("TEXTURE private descriptor relocation refused code=%d\n",fixed); return 1; }
        result->descriptors=5; result->relocation_base=address;
    }
    result->sections=header->count; result->hash=garment_upload_hash(image,(size_t)GARMENT_UPLOAD_BYTES);
    result->claimed_before=pool->before_pages; result->claimed_after=pool->after_pages;
    struct resource_trace trace;
    if (rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace))) return 1;
    result->first_call=trace.calls;
    uint8_t *scratch=malloc(16384); if (!scratch) return 1;
    int failed=1;
    for (size_t offset=0;offset<(size_t)GARMENT_UPLOAD_BYTES;offset+=16384) {
        if (torso_alarm || !garment_upload_owned(pid,session,address) ||
            wr(pid,address+offset,image+offset,16384) || rd(pid,address+offset,scratch,16384) ||
            memcmp(image+offset,scratch,16384)) {
            printf("GARMENT upload/write-readback refused at offset=%#lx\n",(unsigned long)offset); goto done;
        }
        result->bytes=offset+16384;
        if (!(result->bytes&0xfffff)) {
            printf("GARMENT uploaded+verified %lu/8MiB\n",(unsigned long)(result->bytes>>20)); fflush(stdout);
        }
    }
    /* Leave this private, unbound mapping across normal resource updates, then
     * verify every byte a second time without republishing any upload writes. */
    for (unsigned i=0;i<20 && !torso_alarm;i++) usleep(100000);
    for (size_t offset=0;offset<(size_t)GARMENT_UPLOAD_BYTES;offset+=16384) {
        if (torso_alarm || !garment_upload_owned(pid,session,address) ||
            rd(pid,address+offset,scratch,16384) || memcmp(image+offset,scratch,16384)) {
            printf("GARMENT retained-image verification refused at offset=%#lx\n",(unsigned long)offset); goto done;
        }
    }
    if (rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace)) || trace.calls<=result->first_call) goto done;
    result->last_call=trace.calls; result->verified=1; failed=0;
    printf("GARMENT %u sections verified twice; upload/hold window=%lu native updates; base=%#lx\n",
        result->sections,(unsigned long)(result->last_call-result->first_call),(unsigned long)address);
done:
    free(scratch); return failed;
}
