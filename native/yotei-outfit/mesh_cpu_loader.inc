#if OUTFIT_MESH_CPU_TEST
#include "mesh_cpu_shared.h"
#include "mesh_private_packet.h"
extern const uint8_t mesh_cpu_blob_start[],mesh_cpu_blob_end[];
_Static_assert(MESH_CPU_CODE==RESOURCE_TRACE_CODE+0x120,"mesh CPU code follows trace blob");
_Static_assert(MESH_CPU_CODE+MESH_CPU_CODE_BYTES==OUTFIT_CONTROL_STATE,"mesh CPU code padding boundary");
static void mesh_cpu_pointer(uint8_t *bytes,size_t offset,uint64_t pointer) {
    memcpy(bytes+offset,&pointer,8);
}
static int mesh_cpu_fixture_test(pid_t pid,uint64_t base,const struct resource_trace_session *session,
                                 const struct resource_pool_memory *pool) {
    enum { MESH_BYTES=3072,RECORD=512 };
    uint8_t meshes[MESH_BYTES],contexts[4096]={0},old[MESH_CPU_CODE_BYTES],code[MESH_CPU_CODE_BYTES]={0},check[4096];
    const uint64_t state_address=pool->address+MESH_CPU_STATE_OFFSET;
    const uint64_t mesh_address=pool->address+0x700000;
    const uint64_t native_tid=pool->get_tid;
    int result=1,linked=0;const char *stage="owned mesh/input preflight";
    if (!garment_upload_owned(pid,session,pool->address) || pool->material.registered || native_tid==MESH_CPU_CODE) return 1;
    FILE *input=fopen("/data/yotei-outfit/native-private-mesh.bin","rb");if (!input) return 1;
    const int valid=fread(meshes,1,sizeof(meshes),input)==sizeof(meshes) && fgetc(input)==EOF;
    fclose(input);
    if (!valid || mesh_private_prepare(meshes,sizeof(meshes),pool->address)) return 1;
    const size_t size=(size_t)(mesh_cpu_blob_end-mesh_cpu_blob_start);
    if (!size || size>sizeof(code) || session->size>0x120 || rd(pid,MESH_CPU_CODE,old,sizeof(old))) return 1;
    memcpy(code,mesh_cpu_blob_start,size);unsigned hits=0;
    for (size_t i=0;i+8<=size;i++) if (gpu_pool_q(code,i)==OUTFIT_CONTROL_PLACEHOLDER) {
        mesh_cpu_pointer(code,i,state_address);hits++;
    }
    if (hits!=1) return 1;
    int empty=1;for (unsigned i=0;i<sizeof(old);i++) if (old[i]) empty=0;
    if (!empty && memcmp(old,code,sizeof(old))) return 1;
    struct mesh_cpu_state state={0};state.magic=MESH_CPU_MAGIC;state.get_tid=native_tid;
    state.expected_tid=pool->expected_tid;state.address=pool->address;state.function=base+0xc53d80;
    state.output=state_address+0x100;state.manager=state_address+0x200;state.binding=state_address+0xa00;
    const uint8_t prefix[]={0x44,0x0f,0xb7,0x42,0x1c,0x48,0x8b,0x4e};uint8_t actual[8];
    if (rd(pid,state.function,actual,sizeof(actual)) || memcmp(actual,prefix,sizeof(actual))) return 1;
    memcpy(contexts,&state,sizeof(state));
    mesh_cpu_pointer(contexts,0x200+0x48,state_address+0x300);
    mesh_cpu_pointer(contexts,0x300+0x10,state_address+0x340);
    mesh_cpu_pointer(contexts,0x200+0x68,state_address+0x400);
    mesh_cpu_pointer(contexts,0x400+0x268,state_address+0x800);
    mesh_cpu_pointer(contexts,0x200+0xc8,state_address+0x900);
    const float transform[]={1,0,0,0,0,1,0,0,0,0,1,0};
    const float pose[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    memcpy(contexts+0x340,transform,sizeof(transform));
    memcpy(contexts+0x800,pose,sizeof(pose));memcpy(contexts+0x840,pose,sizeof(pose));
    const uint32_t bone_indices=0x00010000;memcpy(contexts+0xa00+0x1c,&bone_indices,4);
    stage="private CPU fixture staging";
    if (wr(pid,mesh_address,meshes,sizeof(meshes)) || rd(pid,mesh_address,check,sizeof(meshes)) || memcmp(meshes,check,sizeof(meshes)) ||
        wr(pid,state_address,contexts,sizeof(contexts)) || rd(pid,state_address,check,sizeof(contexts)) || memcmp(contexts,check,sizeof(contexts)) ||
        wr(pid,MESH_CPU_CODE,code,sizeof(code)) || rd(pid,MESH_CPU_CODE,old,sizeof(old)) || memcmp(code,old,sizeof(old))) goto done;
    const uint64_t client=MESH_CPU_CODE;
    if (wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&client,8)) goto done;
    linked=1;
    for (unsigned lod=0;lod<6;lod++) {
        stage="native unbound mesh transform";
        uint64_t binding_mesh=mesh_address+(uint64_t)lod*RECORD;
        if (resource_trace_identity(pid,session) || wr(pid,state.binding,&binding_mesh,8)) goto done;
        const uint32_t command=1;
        actor_log(pid,"mesh-cpu-begin",lod,"publishing");
        if (wr(pid,state_address+offsetof(struct mesh_cpu_state,request),&command,4)) goto done;
        unsigned poll;
        for (poll=0;poll<1000;poll++) {
            if (resource_trace_identity(pid,session)) { actor_log(pid,"mesh-cpu",lod,"process-died-awaiting-ack");goto done; }
            if (rd(pid,state_address,&state,sizeof(state))) goto done;
            if (!state.request) break;
            usleep(5000);
        }
        if (poll==1000 || state.status!=2) { actor_log(pid,"mesh-cpu",state.status,"failed-or-timeout");goto done; }
        float output[16],position[4];
        if (rd(pid,state.output,output,sizeof(output))) goto done;
        memcpy(position,meshes+lod*RECORD+0x38,sizeof(position));const float s=position[3];
        const float expected[]={s,0,0,0,0,s,0,0,0,0,s,0,position[0],position[1],position[2],1};
        for (unsigned i=0;i<16;i++) if (!(output[i]-expected[i]<0.0001f && output[i]-expected[i]>-0.0001f)) {
            printf("MESH CPU matrix differs lod=%u item=%u actual=%g expected=%g\n",lod,i,output[i],expected[i]);goto done;
        }
        printf("MESH CPU native draw transform verified lod=%u vertices=1659 indices=8793; not attached\n",lod);fflush(stdout);
        actor_log(pid,"mesh-cpu",lod,"matrix-verified");
    }
    {
        FILE *out=fopen("/data/yotei-outfit/mesh-cpu-result.json","w");if (!out) goto done;
        fprintf(out,"{\"pid\":%d,\"start_sec\":%lu,\"start_usec\":%lu,\"unbound\":true,\"actor_attached\":false,"
            "\"native_transform\":\"0xc53d80\",\"verified_lods\":6,\"vertices\":1659,\"indices\":8793,"
            "\"input_pose\":\"synthetic identity\",\"base\":\"%#lx\",\"mesh_hash\":\"53b32489f72c6d8e\"}\n",
            (int)pid,(unsigned long)session->sec,(unsigned long)session->usec,(unsigned long)pool->address);
        const int failed=ferror(out);const int closed=fclose(out);if (failed || closed) goto done;
    }
    result=0;
done:
    if (linked && !resource_trace_identity(pid,session) &&
        wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&native_tid,8)) result=1;
    if (result) printf("MESH CPU fixture incomplete stage=%s; owned mapping retained on failure\n",stage);
    return result;
}
#endif
