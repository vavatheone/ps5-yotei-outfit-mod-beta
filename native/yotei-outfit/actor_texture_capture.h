#ifndef YOTEI_ACTOR_TEXTURE_CAPTURE_H
#define YOTEI_ACTOR_TEXTURE_CAPTURE_H
/* Host observer only. rd(), gpu_pool_q() and gpu_pool_cpu_pointer() are provided
 * by the injector (or by the bounded-memory regression fixture). */
struct actor_texture_capture {
    uint64_t shader;
    uint8_t header[0xb0],records[9][32],parameters[9][16],descriptors[9][32],objects[9][0x48],references[9*4];
    unsigned valid;
};
static int actor_texture_pointer(uint64_t address,size_t bytes,uint64_t owned_base) {
    return gpu_pool_cpu_pointer(address) || (owned_base && !(address&7) && address>=owned_base &&
        bytes<=0x800000 && address-owned_base<=0x800000-bytes);
}
static void actor_texture_read(pid_t pid,uint64_t shader,uint64_t owned_base,struct actor_texture_capture *capture) {
    memset(capture,0,sizeof(*capture));capture->shader=shader;
    if (!actor_texture_pointer(shader,sizeof(capture->header),owned_base) || rd(pid,shader,capture->header,sizeof(capture->header)) ||
        gpu_pool_q(capture->header,0x38)!=9) return;
    const uint64_t fx=gpu_pool_q(capture->header,0x28),records=gpu_pool_q(capture->header,0x30),refs=gpu_pool_q(capture->header,0x70);
    uint64_t parameters=0;uint32_t count=0;
    if (!gpu_pool_cpu_pointer(fx) || !actor_texture_pointer(records,sizeof(capture->records),owned_base) ||
        !actor_texture_pointer(refs,sizeof(capture->references),owned_base) || gpu_pool_q(capture->header,0x78)!=9 ||
        rd(pid,fx+0xb8,&parameters,8) || !gpu_pool_cpu_pointer(parameters) ||
        rd(pid,fx+0xc0,&count,4) || count!=9 ||
        rd(pid,parameters,capture->parameters,sizeof(capture->parameters)) ||
        rd(pid,records,capture->records,sizeof(capture->records)) || rd(pid,refs,capture->references,sizeof(capture->references))) return;
    for (unsigned i=0;i<9;i++) {
        const uint64_t srd=gpu_pool_q(capture->records[i],8),object=gpu_pool_q(capture->records[i],0x10);
        if (!actor_texture_pointer(srd,32,owned_base) || rd(pid,srd,capture->descriptors[i],32)) return;
        if (object && (!actor_texture_pointer(object,sizeof(capture->objects[i]),owned_base) ||
            rd(pid,object,capture->objects[i],sizeof(capture->objects[i])))) return;
    }
    uint8_t check[sizeof(capture->records)];
    if (rd(pid,shader,check,sizeof(capture->header)) || memcmp(check,capture->header,sizeof(capture->header)) ||
        rd(pid,records,check,sizeof(capture->records)) || memcmp(check,capture->records,sizeof(capture->records)) ||
        rd(pid,parameters,check,sizeof(capture->parameters)) || memcmp(check,capture->parameters,sizeof(capture->parameters)) ||
        rd(pid,refs,check,sizeof(capture->references)) || memcmp(check,capture->references,sizeof(capture->references))) return;
    for (unsigned i=0;i<9;i++) {
        if (rd(pid,gpu_pool_q(capture->records[i],8),check,32) || memcmp(check,capture->descriptors[i],32)) return;
        const uint64_t object=gpu_pool_q(capture->records[i],0x10);
        if (object && (rd(pid,object,check,sizeof(capture->objects[i])) || memcmp(check,capture->objects[i],sizeof(capture->objects[i])))) return;
    }
    capture->valid=1;
}
#endif
