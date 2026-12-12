#if REQUEST_MODE==39 || OUTFIT_MESH_DRAW_TRACE
#include "draw_trace_shared.h"
#if OUTFIT_MESH_EQUIP_TEST
extern const uint8_t draw_trace_blob_start[],draw_trace_blob_end[];
struct draw_trace_journal {
    uint64_t magic,pid,sec,usec,state,hero,manager,entries,code_hash;
    uint32_t protection,group_flag;
    uint8_t saved_actor[0x600];
};
static int draw_trace_stopped;
static uint64_t draw_trace_destination=ACTOR_BINDING_CODE;
#if OUTFIT_TRANSFORM_TRACE && REQUEST_MODE!=39
#define DRAW_CAPTURE_SITE UINT64_C(0xc42bef)
#define DRAW_CAPTURE_NATIVE UINT64_C(0xc53d80)
#define DRAW_CAPTURE_JOURNAL "/data/yotei-outfit/mesh-preview-transform-trace-session.bin"
#define DRAW_CAPTURE_REPORT "/data/yotei-outfit/mesh-preview-transform-trace.json"
#elif OUTFIT_VERTEX_BIND_TRACE && REQUEST_MODE!=39
#define DRAW_CAPTURE_SITE UINT64_C(0x13db5e8)
#define DRAW_CAPTURE_NATIVE UINT64_C(0x17e7a60)
#define DRAW_CAPTURE_JOURNAL "/data/yotei-outfit/mesh-preview-vertex-trace-session.bin"
#define DRAW_CAPTURE_REPORT "/data/yotei-outfit/mesh-preview-vertex-set-trace.json"
#elif OUTFIT_TEXTURE_BIND_TRACE && REQUEST_MODE!=39
#define DRAW_CAPTURE_SITE UINT64_C(0x13da98d)
#define DRAW_CAPTURE_NATIVE UINT64_C(0x1727010)
#define DRAW_CAPTURE_JOURNAL "/data/yotei-outfit/mesh-preview-texture-trace-session.bin"
#if OUTFIT_ALPHA_BIND_TEST && OUTFIT_TEXTURE_BIND_TRACE_SLOT==8
#define DRAW_CAPTURE_REPORT "/data/yotei-outfit/mesh-preview-alpha-set-trace.json"
#else
#define DRAW_CAPTURE_REPORT "/data/yotei-outfit/mesh-preview-texture-set-trace.json"
#endif
#else
#define DRAW_CAPTURE_SITE UINT64_C(0xc42c9b)
#define DRAW_CAPTURE_NATIVE UINT64_C(0xc429f0)
#define DRAW_CAPTURE_JOURNAL "/data/yotei-outfit/mesh-preview-draw-trace-session.bin"
#define DRAW_CAPTURE_REPORT "/data/yotei-outfit/mesh-preview-draw-key-trace.json"
#endif
static int draw_trace_patch(pid_t pid,uint64_t base,const struct resource_trace_session *session,unsigned protection,int restore) {
    const uint64_t site=base+DRAW_CAPTURE_SITE,page=site&~UINT64_C(0x3fff);
    uint8_t original[5]={0xe8},redirect[5]={0xe8},current[5],verify[5];
    const int32_t native_displacement=(int32_t)(DRAW_CAPTURE_NATIVE-DRAW_CAPTURE_SITE-5);
    memcpy(original+1,&native_displacement,4);
    int32_t displacement=(int32_t)(draw_trace_destination-site-5);memcpy(redirect+1,&displacement,4);
    const uint8_t *before=restore?redirect:original,*after=restore?original:redirect;
    if (resource_trace_identity(pid,session) || rd(pid,site,current,5)) return 1;
    if (!memcmp(current,after,5) && resource_trace_protection(pid,site)==(int)protection) return 0;
    if (memcmp(current,before,5)) { puts("DRAW TRACE callsite ownership differs");return 1; }
    const int lock=open("/data/yotei-outfit/torso.lock",O_CREAT|O_RDWR,0666);if (lock<0) return 1;
    if (flock(lock,LOCK_EX|LOCK_NB)) { close(lock);return 1; }
    int result=1,paused=0,changed=0,uncertain=0,status=0;uint64_t sec,usec;
    if (kill(pid,SIGSTOP)) goto done;
    paused=1;alarm(3);
    for (unsigned i=0;i<50;i++) {
        if (resource_trace_identity(pid,session) || torso_identity(pid,&sec,&usec,&status) || torso_alarm) goto done;
        if (status==4) break;usleep(10000);
    }
    if (status!=4 || rd(pid,site,current,5) || memcmp(current,before,5) ||
        resource_trace_protection(pid,site)!=(int)protection || kernel_mprotect(pid,page,0x4000,7)) goto done;
    changed=1;
    if (!wr(pid,site,after,5) && !rd(pid,site,verify,5) && !memcmp(verify,after,5)) result=0;
    else {
        uncertain=1;
        for (unsigned i=0;i<3;i++) if (!wr(pid,site,before,5) && !rd(pid,site,verify,5) && !memcmp(verify,before,5)) { uncertain=0;break; }
    }
done:
    if (changed && kernel_mprotect(pid,page,0x4000,(int)protection)) { uncertain=1;result=1; }
    alarm(0);
    if (paused && !uncertain && !resource_trace_identity(pid,session)) (void)kill(pid,SIGCONT);
    if (uncertain) { draw_trace_stopped=1;puts("DRAW TRACE patch rollback/protection uncertain: title left stopped, journal retained"); }
    close(lock);return result;
}
#endif
#if REQUEST_MODE==39
static int draw_trace_main(pid_t pid,uint64_t base) {
    (void)resource_trace_main;
#if !OUTFIT_MESH_EQUIP_TEST
    (void)pid;(void)base;puts("DRAW TRACE requires explicit OUTFIT_MESH_EQUIP_TEST=1");return 1;
#else
    int result=1,code_staged=0,resource_installed=0,draw_installed=0,client_linked=0,group_changed=0;
    const char *stage="retained-session preflight";
    const int lock=open("/data/yotei-outfit/resource-trace.lock",O_CREAT|O_RDWR,0666);if (lock<0) return 1;
    if (flock(lock,LOCK_EX|LOCK_NB)) { close(lock);return 1; }
    struct resource_trace_session session={0};struct outfit_control control,model={0};
    struct resource_pool_memory pool;struct actor_binding_state actor;struct resource_trace trace;
    struct mesh_cpu_state saved_rpc,rpc;struct draw_trace_state state={0};struct draw_trace_journal journal={0};
    uint8_t code[0x600]={0},check[0x600],mesh_code[MESH_CPU_CODE_BYTES]={0};
    uint8_t pool_expected[0x9c0],pool_observed[0x9c0];
    FILE *input=fopen(RESOURCE_TRACE_JOURNAL,"rb");if (!input) goto done;
    const int valid=fread(&session,1,sizeof(session),input)==sizeof(session) && fgetc(input)==EOF;fclose(input);
    if (!valid || session.actor_padding!=1 || resource_trace_identity(pid,&session) ||
        rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control)) || control.magic!=OUTFIT_CONTROL_MAGIC || control.base!=base ||
        control.model_active || control.active || control.command || control.mode!=OUTFIT_MODEL_TOGGLE ||
        model_configure(pid,base,&model,0) || control.model_hero!=model.model_hero ||
        rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool)) || pool.magic!=RESOURCE_POOL_MAGIC || pool.request ||
        pool.get_tid!=control.get_tid || pool.expected_tid!=control.allowed_tid || pool.owned_pages!=64 || pool.mapped_pages!=64 ||
        !pool.address || !pool.material.registered || rd(pid,ACTOR_BINDING_STATE,&actor,sizeof(actor)) ||
        actor.magic!=ACTOR_BINDING_MAGIC || actor.bound || actor.request ||
        rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace)) || trace.magic!=RESOURCE_TRACE_MAGIC || trace.busy ||
        trace.get_tid!=RESOURCE_POOL_CODE || trace.sync_fn!=base+RESOURCE_TRACE_SYNC) goto done;
    size_t size=actor_binding_prepare(check);
    if (!size || size!=session.actor_size || code_hash(check,size)!=session.actor_hash ||
        rd(pid,ACTOR_BINDING_CODE,journal.saved_actor,sizeof(journal.saved_actor)) || memcmp(check,journal.saved_actor,size)) goto done;
    size=resource_trace_prepare(check);
    if (!size || size!=session.size || code_hash(check,size)!=session.hash || rd(pid,RESOURCE_TRACE_CODE,code,size) || memcmp(check,code,size)) goto done;
    const uint8_t sync_call[]={0xe8,0x49,0x53,0xff,0xff};
    if (rd(pid,base+RESOURCE_TRACE_SITE,check,5) || memcmp(check,sync_call,5)) goto done;
    size=resource_pool_prepare(pool_expected);
    if (!size || size!=session.pool_size || code_hash(pool_expected,size)!=session.pool_hash ||
        rd(pid,RESOURCE_POOL_CODE,pool_observed,size) || memcmp(pool_expected,pool_observed,size)) goto done;
    uint64_t manager=0,definition=0,entries=0,shader=0,group_word=0;uint32_t count=0;
    if (rd(pid,model.model_hero+0x2d8,&manager,8) || rd(pid,manager+0x48,&definition,8) ||
        rd(pid,manager+0x70,&entries,8) || rd(pid,definition+8,&count,4) || count!=16552 ||
        rd(pid,model.model_local+40,&group_word,8) || rd(pid,pool.material.source_mesh+0x10,&shader,8) || shader!=pool.material.source_shader) goto done;
    const uint64_t address=pool.address+DRAW_TRACE_OFFSET,rpc_address=pool.address+MESH_CPU_STATE_OFFSET;
    if (rd(pid,address,&state,sizeof(state))) goto done;
    const uint8_t *bytes=(const void *)&state;int state_empty=1;
    for (unsigned i=0;i<sizeof(state);i++) if (bytes[i]) state_empty=0;
    const uint8_t native_draw_call[]={0xe8,0x50,0xfd,0xff,0xff};
    if (rd(pid,base+0xc42c9b,check,5) || memcmp(check,native_draw_call,5)) goto done;
    /* A prior completed trace can reuse its CPU-only state after the original
     * actor blob/callsite have both matched. Active trace journal O_EXCL below
     * still refuses an interrupted session. No GPU-visible bytes are reset. */
    if (!state_empty && (state.magic!=DRAW_TRACE_MAGIC || state.busy || state.original!=base+0xc429f0)) {
        puts("DRAW TRACE state region is not empty/owned");goto done;
    }
    if (rd(pid,rpc_address,&saved_rpc,sizeof(saved_rpc)) || saved_rpc.request) goto done;
    const size_t mesh_size=(size_t)(mesh_cpu_blob_end-mesh_cpu_blob_start);
    if (!mesh_size || mesh_size>sizeof(mesh_code)) goto done;
    memcpy(mesh_code,mesh_cpu_blob_start,mesh_size);unsigned hits=0;
    for (size_t i=0;i+8<=mesh_size;i++) if (gpu_pool_q(mesh_code,i)==OUTFIT_CONTROL_PLACEHOLDER) { memcpy(mesh_code+i,&rpc_address,8);hits++; }
    if (hits!=1 || rd(pid,MESH_CPU_CODE,check,sizeof(mesh_code)) || memcmp(mesh_code,check,sizeof(mesh_code))) goto done;
    memset(code,0,sizeof(code));size=(size_t)(draw_trace_blob_end-draw_trace_blob_start);
    if (!size || size>sizeof(code)) goto done;
    memcpy(code,draw_trace_blob_start,size);hits=0;
    for (size_t i=0;i+8<=size;i++) if (gpu_pool_q(code,i)==OUTFIT_CONTROL_PLACEHOLDER) { memcpy(code+i,&address,8);hits++; }
    const int protection=resource_trace_protection(pid,base+0xc42c9b);
    if (hits!=1 || (protection!=4 && protection!=5)) goto done;
    memset(&state,0,sizeof(state));state.magic=DRAW_TRACE_MAGIC;state.original=base+0xc429f0;
    state.entries=entries;state.source_shader=shader;state.binding_count=count;
    journal.magic=DRAW_TRACE_MAGIC;journal.pid=pid;journal.sec=session.sec;journal.usec=session.usec;journal.state=address;
    journal.hero=model.model_hero;journal.manager=manager;journal.entries=entries;
    journal.code_hash=code_hash(code,sizeof(code));journal.protection=(uint32_t)protection;journal.group_flag=(uint32_t)((group_word>>1)&1);
    const int fd=open("/data/yotei-outfit/draw-trace-session.bin",O_CREAT|O_EXCL|O_WRONLY,0666);if (fd<0) goto done;
    const int journal_failed=write(fd,&journal,sizeof(journal))!=(ssize_t)sizeof(journal) || fsync(fd);close(fd);if (journal_failed) goto done;
    rpc=saved_rpc;rpc.magic=MESH_CPU_MAGIC;rpc.get_tid=control.get_tid;rpc.expected_tid=control.allowed_tid;rpc.address=pool.address;
    rpc.function=base+0x14211b0;rpc.output=model.model_hero;rpc.manager=321;rpc.binding=0;rpc.request=0;rpc.status=0;
    torso_alarm=0;signal(SIGALRM,torso_emergency);signal(SIGINT,torso_emergency);signal(SIGTERM,torso_emergency);signal(SIGPIPE,SIG_IGN);
    stage="draw tracer staging";
    if (wr(pid,address,&state,sizeof(state)) || wr(pid,rpc_address,&rpc,sizeof(rpc))) goto done;
    code_staged=1;
    if (wr(pid,ACTOR_BINDING_CODE,code,sizeof(code)) || rd(pid,ACTOR_BINDING_CODE,check,sizeof(check)) || memcmp(code,check,sizeof(code))) goto done;
    const uint64_t client=MESH_CPU_CODE;
    if (wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&client,8)) goto done;
    client_linked=1;resource_installed=1;
    if (resource_trace_patch(pid,base,&session,0)) goto done;
    stage="draw-key callsite installation";draw_installed=1;
    if (draw_trace_patch(pid,base,&session,journal.protection,0)) goto done;
    actor_log(pid,"draw-trace",0,"installed");
    stage="native donor activation for trace";
    group_changed=1;
    if (mesh_geometry_group(pid,&session,&rpc,rpc_address,model.model_local,0)) goto done;
    puts("DRAW TRACE observing native donor draws for five seconds; imported mesh/material bytes unchanged");fflush(stdout);
    for (unsigned i=0;i<50 && !torso_alarm;i++) {
        usleep(100000);uint64_t hero=0;
        if (resource_trace_identity(pid,&session)) { actor_log(pid,"draw-trace",i,"process-died");goto done; }
        if (rd(pid,base+OUTFIT_HERO_GLOBAL,&hero,8) || hero!=model.model_hero) goto done;
    }
    stage="native donor group restoration";
    if (mesh_geometry_group(pid,&session,&rpc,rpc_address,model.model_local,journal.group_flag)) goto done;
    group_changed=0;result=0;
done:
    if (session.magic==RESOURCE_TRACE_MAGIC && !resource_trace_identity(pid,&session) && !draw_trace_stopped) {
        if (group_changed && mesh_geometry_group(pid,&session,&rpc,pool.address+MESH_CPU_STATE_OFFSET,model.model_local,journal.group_flag)) result=1;
        if (draw_installed && draw_trace_patch(pid,base,&session,journal.protection,1)) { result=1;draw_trace_stopped=1; }
        if (resource_installed && !draw_trace_stopped && resource_trace_patch(pid,base,&session,1)) { result=1;draw_trace_stopped=1; }
        if (!draw_trace_stopped && client_linked && wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&control.get_tid,8)) result=1;
        if (!draw_trace_stopped && code_staged) {
            unsigned i;int quiet=0;
            /* Let pre-detach calls finish after the source callsite is back to
             * native. Require repeated idle observations before scratch reuse. */
            unsigned quiet_samples=0;
            for (i=0;i<100;i++) {
                if (rd(pid,journal.state,&state,sizeof(state)) || rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace))) break;
                if (!state.busy && !trace.busy) quiet_samples++;else quiet_samples=0;
                if (quiet_samples==20) { quiet=1;break; }usleep(10000);
            }
            if (!quiet) { result=1;draw_trace_stopped=1; }
            else if (wr(pid,ACTOR_BINDING_CODE,journal.saved_actor,sizeof(journal.saved_actor)) ||
                rd(pid,ACTOR_BINDING_CODE,check,sizeof(check)) || memcmp(check,journal.saved_actor,sizeof(check)) ||
                wr(pid,pool.address+MESH_CPU_STATE_OFFSET,&saved_rpc,sizeof(saved_rpc))) result=1;
        }
    } else result=1;
    if (code_staged && !draw_trace_stopped && !resource_trace_identity(pid,&session)) {
        printf("DRAW TRACE calls=%u actor-entry-hits=%u donor-shader-hits=%u samples=%u busy=%u\n",
            state.total,state.actor_hits,state.donor_hits,state.sampled,state.busy);
        FILE *out=fopen("/data/yotei-outfit/draw-key-trace.json","w");
        if (!out) result=1;
        else {
            fprintf(out,"{\"pid\":%d,\"start_sec\":%lu,\"start_usec\":%lu,\"hero\":\"%#lx\",\"entries\":\"%#lx\","
                "\"result\":%d,\"calls\":%u,\"actor_hits\":%u,\"donor_hits\":%u,\"sampled\":%u,\"rows\":[",
                (int)pid,(unsigned long)session.sec,(unsigned long)session.usec,(unsigned long)journal.hero,(unsigned long)journal.entries,
                result,state.total,state.actor_hits,state.donor_hits,state.sampled);
            for (unsigned i=0;i<state.sampled && i<DRAW_TRACE_MAX;i++) {
                const struct draw_trace_row *r=&state.rows[i];
                fprintf(out,"%s{\"entry\":\"%#lx\",\"definition\":\"%#lx\",\"shader\":\"%#lx\",\"key\":\"%#lx\",\"effect\":%u,\"actor_index\":%u,\"context\":\"%#lx\"}",
                    i?",":"",(unsigned long)r->entry,(unsigned long)r->definition,(unsigned long)r->shader,(unsigned long)r->key,r->effect,r->actor_index,(unsigned long)r->context);
            }
            fprintf(out,"],\"context_snapshots\":[");
            uint64_t seen[8];unsigned seen_count=0;
            for (unsigned i=0;i<state.sampled && i<DRAW_TRACE_MAX && seen_count<8;i++) {
                const uint64_t context=state.rows[i].context;unsigned duplicate=0;
                for (unsigned j=0;j<seen_count;j++) if (seen[j]==context) duplicate=1;
                if (!context || duplicate || !gpu_pool_cpu_pointer(context)) continue;
                uint8_t raw[0x180],node[0x180];
                if (rd(pid,context,raw,sizeof(raw))) continue;
                const uint64_t node_address=gpu_pool_q(raw,0xc8);
                const unsigned node_ok=gpu_pool_cpu_pointer(node_address) && !rd(pid,node_address,node,sizeof(node));
                fprintf(out,"%s{\"context\":\"%#lx\",\"raw\":\"",seen_count?",":"",(unsigned long)context);
                for (unsigned j=0;j<sizeof(raw);j++) fprintf(out,"%02x",raw[j]);
                fprintf(out,"\",\"c8\":\"%#lx\",\"c8_raw\":\"",(unsigned long)node_address);
                if (node_ok) for (unsigned j=0;j<sizeof(node);j++) fprintf(out,"%02x",node[j]);
                fprintf(out,"\"}");seen[seen_count++]=context;
            }
            fprintf(out,"]}\n");const int io_failed=ferror(out);const int closed=fclose(out);if (io_failed || closed) result=1;
        }
        if (!result) {
            char archive[160];snprintf(archive,sizeof(archive),"/data/yotei-outfit/draw-trace-session.%lu.bin",(unsigned long)control.calls);
            if (!access(archive,F_OK) || rename("/data/yotei-outfit/draw-trace-session.bin",archive)) result=1;
        }
    }
    if (result) printf("DRAW TRACE incomplete stage=%s; journal retained, no automatic retry\n",stage);
    else puts("DRAW TRACE original code/calls/group/client restored; retained renderer backing untouched");
    alarm(0);close(lock);return result;
#endif
}
#endif
#if OUTFIT_MESH_DRAW_TRACE && OUTFIT_MESH_EQUIP_TEST
/* Temporarily repurpose the idle group-RPC code ONLY after switching its pool
 * client back to the original actor poll. No resource call enters that padding
 * while it contains the draw-key trace. All GPU bytes stay unchanged. */
static int mesh_geometry_trace_window(pid_t pid,uint64_t base,const struct resource_trace_session *session,
                                      const struct resource_pool_memory *pool,const struct actor_binding_state *actor) {
    uint8_t expected[MESH_CPU_CODE_BYTES]={0},saved[MESH_CPU_CODE_BYTES],code[MESH_CPU_CODE_BYTES]={0},verify[MESH_CPU_CODE_BYTES];
    struct draw_trace_state state={0};struct resource_trace trace;struct resource_pool_memory current;
    const uint64_t address=pool->address+DRAW_TRACE_OFFSET,rpc_address=pool->address+MESH_CPU_STATE_OFFSET;
    const uint64_t actor_client=ACTOR_BINDING_CODE,rpc_client=MESH_CPU_CODE;
    int result=1,detached=0,staged=0,installed=0,protection=0;unsigned hits=0;
    size_t size=(size_t)(mesh_cpu_blob_end-mesh_cpu_blob_start);
    if (!size || size>sizeof(expected)) return 1;
    memcpy(expected,mesh_cpu_blob_start,size);
    for (size_t i=0;i+8<=size;i++) if (gpu_pool_q(expected,i)==OUTFIT_CONTROL_PLACEHOLDER) { memcpy(expected+i,&rpc_address,8);hits++; }
    struct mesh_cpu_state rpc;
    if (hits!=1 || resource_trace_identity(pid,session) || rd(pid,RESOURCE_POOL_STATE,&current,sizeof(current)) ||
        current.get_tid!=rpc_client || rd(pid,rpc_address,&rpc,sizeof(rpc)) || rpc.request || rpc.get_tid!=actor_client ||
        rd(pid,MESH_CPU_CODE,saved,sizeof(saved)) || memcmp(expected,saved,sizeof(saved))) return 1;
    size=(size_t)(draw_trace_blob_end-draw_trace_blob_start);
    if (!size || size>sizeof(code)) { puts("GEOMETRY draw tracer exceeds idle RPC slot");return 1; }
    memcpy(code,draw_trace_blob_start,size);hits=0;
    for (size_t i=0;i+8<=size;i++) if (gpu_pool_q(code,i)==OUTFIT_CONTROL_PLACEHOLDER) { memcpy(code+i,&address,8);hits++; }
    uint8_t original[5]={0xe8},got[5];
    const int32_t native_displacement=(int32_t)(DRAW_CAPTURE_NATIVE-DRAW_CAPTURE_SITE-5);
    memcpy(original+1,&native_displacement,4);
    protection=resource_trace_protection(pid,base+DRAW_CAPTURE_SITE);
    if (hits!=1 || (protection!=4 && protection!=5) || rd(pid,base+DRAW_CAPTURE_SITE,got,5) || memcmp(got,original,5)) return 1;
    if (rd(pid,address,&state,sizeof(state))) return 1;
    const uint8_t *bytes=(const void *)&state;int empty=1;for (unsigned i=0;i<sizeof(state);i++) if (bytes[i]) empty=0;
    if (!empty && (state.magic!=DRAW_TRACE_MAGIC || state.busy ||
        (state.original!=base+0xc429f0 && state.original!=base+0x1727010 && state.original!=base+0x17e7a60 && state.original!=base+0xc53d80))) return 1;
    uint64_t capture_token=0;
    if (rd(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,calls),&capture_token,8)) return 1;
    const uint64_t plan[]={DRAW_TRACE_MAGIC,(uint64_t)pid,session->sec,session->usec,address,MESH_CPU_CODE,actor->hero,actor->entries,
        (uint64_t)protection,capture_token,base+DRAW_CAPTURE_SITE,base+DRAW_CAPTURE_NATIVE};
    const int fd=open(DRAW_CAPTURE_JOURNAL,O_CREAT|O_EXCL|O_WRONLY,0666);if (fd<0) return 1;
    const int failed=write(fd,plan,sizeof(plan))!=(ssize_t)sizeof(plan) || write(fd,saved,sizeof(saved))!=(ssize_t)sizeof(saved) || fsync(fd);
    close(fd);if (failed) return 1;
    if (wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&actor_client,8)) goto done;
    detached=1;unsigned quiet=0;
    for (unsigned i=0;i<100;i++) {
        if (resource_trace_identity(pid,session) || rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace))) goto done;
        if (!trace.busy) quiet++;else quiet=0;
        if (quiet==10) break;usleep(10000);
    }
    if (quiet<10) goto done;
    memset(&state,0,sizeof(state));state.magic=DRAW_TRACE_MAGIC;state.original=base+DRAW_CAPTURE_NATIVE;
    state.entries=actor->entries;state.binding_count=actor->binding_count;state.source_shader=actor->private_shader;
#if OUTFIT_TRANSFORM_TRACE
    uint64_t mesh=0;
    if (rd(pid,actor->entries+(uint64_t)4282*32,&mesh,8) || mesh<pool->address+0x700000 || mesh>pool->address+0x77f000) goto done;
    state.source_shader=mesh;
#elif OUTFIT_VERTEX_BIND_TRACE
    uint64_t mesh=0,descriptors=0;
    if (rd(pid,actor->entries+(uint64_t)4282*32,&mesh,8) || mesh<pool->address+0x700000 || mesh>pool->address+0x77f000 ||
        rd(pid,mesh+0x68,&descriptors,8) || descriptors!=mesh+0x180 ||
        rd(pid,descriptors,&state.source_shader,8) || rd(pid,descriptors+8,&state.entries,8)) goto done;
#elif OUTFIT_TEXTURE_BIND_TRACE
    /* Match the selected owned SRD's first64 bits, not a texture index. */
    uint64_t records=0,srd=0;
    if (rd(pid,actor->private_shader+0x30,&records,8) || records!=actor->private_shader+0x100 ||
        rd(pid,records+(uint64_t)OUTFIT_TEXTURE_BIND_TRACE_SLOT*32+8,&srd,8) ||
        srd<pool->address || srd>pool->address+0x800000-32 || (srd&7) || rd(pid,srd,&state.source_shader,8)) goto done;
#endif
    if (wr(pid,address,&state,sizeof(state))) goto done;
    staged=1;
    if (wr(pid,MESH_CPU_CODE,code,sizeof(code)) || rd(pid,MESH_CPU_CODE,verify,sizeof(verify)) || memcmp(verify,code,sizeof(code))) goto done;
    draw_trace_destination=MESH_CPU_CODE;installed=1;
    if (draw_trace_patch(pid,base,session,(unsigned)protection,0)) goto done;
    actor_log(pid,"imported-draw-trace",0,"installed");
    for (unsigned i=0;i<50 && !torso_alarm;i++) {
        usleep(100000);uint64_t hero=0;
        if (resource_trace_identity(pid,session)) { actor_log(pid,"imported-draw-trace",i,"process-died");goto done; }
        if (rd(pid,base+OUTFIT_HERO_GLOBAL,&hero,8) || hero!=actor->hero) goto done;
    }
    result=0;
done:
    if (resource_trace_identity(pid,session)) return 1;
    if (installed && draw_trace_patch(pid,base,session,(unsigned)protection,1)) { result=1;draw_trace_stopped=1; }
    if (!draw_trace_stopped && staged) {
        quiet=0;
        for (unsigned i=0;i<100;i++) {
            if (rd(pid,address,&state,sizeof(state))) break;
            if (!state.busy) quiet++;else quiet=0;
            if (quiet==20) break;usleep(10000);
        }
        if (quiet<20 || wr(pid,MESH_CPU_CODE,saved,sizeof(saved)) ||
            rd(pid,MESH_CPU_CODE,verify,sizeof(verify)) || memcmp(verify,saved,sizeof(saved))) { result=1;draw_trace_stopped=1; }
    }
    if (draw_trace_stopped) { mesh_geometry_stopped=1;puts("GEOMETRY tracer cleanup incomplete; no further group RPC issued");return 1; }
    if (detached && wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&rpc_client,8)) return 1;
    if (staged) {
#if OUTFIT_TRANSFORM_TRACE
        printf("GEOMETRY transform trace calls=%u private-mesh-hits=%u matrix-samples=%u\n",state.total,state.donor_hits,state.sampled/2);fflush(stdout);
#elif OUTFIT_VERTEX_BIND_TRACE
        printf("GEOMETRY vertex-set trace calls=%u private-position-hits=%u samples=%u\n",state.total,state.donor_hits,state.sampled);fflush(stdout);
#elif OUTFIT_TEXTURE_BIND_TRACE
        printf("GEOMETRY texture-set trace slot=%u calls=%u private-texture-hits=%u samples=%u\n",
            (unsigned)OUTFIT_TEXTURE_BIND_TRACE_SLOT,state.total,state.donor_hits,state.sampled);fflush(stdout);
#else
        printf("GEOMETRY draw trace calls=%u actor-entry-hits=%u PRIVATE-shader-hits=%u samples=%u\n",
            state.total,state.actor_hits,state.donor_hits,state.sampled);fflush(stdout);
#endif
        FILE *out=fopen(DRAW_CAPTURE_REPORT,"w");if (!out) return 1;
        fprintf(out,"{\"pid\":%d,\"start_sec\":%lu,\"start_usec\":%lu,\"hero\":\"%#lx\",\"entries\":\"%#lx\","
            "\"private_shader\":\"%#lx\",\"calls\":%u,\"actor_hits\":%u,\"private_hits\":%u,\"sampled\":%u,"
            "\"native_callsite\":\"%#lx\",\"native_function\":\"%#lx\",\"match_key\":\"%#lx\",\"texture_set_trace\":%s,\"matched_texture_slot\":%u,\"vertex_set_trace\":%s,\"transform_trace\":%s,\"rows\":[",
            (int)pid,(unsigned long)session->sec,(unsigned long)session->usec,(unsigned long)actor->hero,(unsigned long)actor->entries,
            (unsigned long)actor->private_shader,state.total,state.actor_hits,state.donor_hits,state.sampled,
            (unsigned long)(base+DRAW_CAPTURE_SITE),(unsigned long)(base+DRAW_CAPTURE_NATIVE),(unsigned long)state.source_shader,
            OUTFIT_TEXTURE_BIND_TRACE?"true":"false",(unsigned)OUTFIT_TEXTURE_BIND_TRACE_SLOT,
            OUTFIT_VERTEX_BIND_TRACE?"true":"false",OUTFIT_TRANSFORM_TRACE?"true":"false");
        for (unsigned i=0;i<state.sampled && i<DRAW_TRACE_MAX;i+=OUTFIT_TRANSFORM_TRACE?2u:1u) {
            const struct draw_trace_row *r=&state.rows[i];
#if OUTFIT_TRANSFORM_TRACE
            if (i+1>=state.sampled || i+1>=DRAW_TRACE_MAX) break;
            const uint8_t *sample=(const void *)r;
            fprintf(out,"%s{\"mesh\":\"%#lx\",\"binding\":\"%#lx\",\"dequant_hex\":\"",i?",":"",
                (unsigned long)gpu_pool_q(sample,0),(unsigned long)gpu_pool_q(sample,8));
            for (unsigned j=16;j<32;j++) fprintf(out,"%02x",sample[j]);
            fprintf(out,"\",\"matrix_hex\":\"");for (unsigned j=32;j<96;j++) fprintf(out,"%02x",sample[j]);
            fprintf(out,"\"}");
#elif OUTFIT_VERTEX_BIND_TRACE
            fprintf(out,"%s{\"destination_address\":\"%#lx\",\"source_first\":\"%#lx\",\"source_second\":\"%#lx\","
                "\"destination_first\":\"%#lx\",\"destination_second\":\"%#lx\",\"copied_bytes\":%u,\"active_descriptor_count\":%u}",
                i?",":"",(unsigned long)r->entry,(unsigned long)r->shader,(unsigned long)r->definition,(unsigned long)r->key,
                (unsigned long)r->context,r->effect,r->actor_index);
#elif OUTFIT_TEXTURE_BIND_TRACE
            fprintf(out,"%s{\"stage_state\":\"%#lx\",\"hardware_program\":\"%#lx\",\"source_srd_key\":\"%#lx\","
                "\"destination_srd_key\":\"%#lx\",\"register\":%u,\"hardware_dword_offset\":%u,\"destination_address\":\"%#lx\"}",
                i?",":"",(unsigned long)r->entry,(unsigned long)r->definition,(unsigned long)r->shader,(unsigned long)r->key,
                r->effect,r->actor_index,(unsigned long)r->context);
#else
            fprintf(out,"%s{\"entry\":\"%#lx\",\"definition\":\"%#lx\",\"shader\":\"%#lx\",\"key\":\"%#lx\",\"effect\":%u,\"actor_index\":%u}",
                i?",":"",(unsigned long)r->entry,(unsigned long)r->definition,(unsigned long)r->shader,(unsigned long)r->key,r->effect,r->actor_index);
#endif
        }
        fprintf(out,"]}\n");const int io_failed=ferror(out);const int closed=fclose(out);if (io_failed || closed) result=1;
    }
    if (!result) {
        char archive[192];snprintf(archive,sizeof(archive),"%s.%lu",DRAW_CAPTURE_JOURNAL,(unsigned long)capture_token);
        if (!access(archive,F_OK) || rename(DRAW_CAPTURE_JOURNAL,archive)) result=1;
    }
    draw_trace_destination=ACTOR_BINDING_CODE;
    return result;
}
#endif
#endif
