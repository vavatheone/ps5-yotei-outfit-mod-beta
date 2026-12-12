#if REQUEST_MODE==40
#include "retained_cpu_detach.h"
static int retained_cpu_detach_main(pid_t pid,uint64_t base) {
    (void)resource_trace_main;
#if !OUTFIT_MESH_EQUIP_TEST
    (void)pid;(void)base;puts("RETAINED CPU detach requires explicit actor/equip opt-in");return 1;
#else
    int result=1,paused=0,uncertain=0,fd=-1,lock=-1,pause_lock=-1;const char *stage="retained ownership";
    struct resource_trace_session session={0};struct resource_pool_memory pool;struct resource_trace trace;
    struct outfit_control control,model={0};struct actor_binding_state actor,after;
    uint8_t expected[0x9c0],observed[0x9c0];
    lock=open("/data/yotei-outfit/resource-trace.lock",O_CREAT|O_RDWR,0666);
    if (lock<0 || flock(lock,LOCK_EX|LOCK_NB)) goto done;
    FILE *journal=fopen(RESOURCE_TRACE_JOURNAL,"rb");if (!journal) goto done;
    const int valid=fread(&session,1,sizeof(session),journal)==sizeof(session) && fgetc(journal)==EOF;fclose(journal);
    if (!valid || session.actor_padding!=1 || resource_trace_identity(pid,&session)) goto done;
    size_t size=actor_binding_prepare(expected);
    if (!size || size!=session.actor_size || code_hash(expected,size)!=session.actor_hash ||
        rd(pid,ACTOR_BINDING_CODE,observed,size) || memcmp(expected,observed,size)) goto done;
    size=resource_pool_prepare(expected);
    if (!size || size!=session.pool_size || code_hash(expected,size)!=session.pool_hash ||
        rd(pid,RESOURCE_POOL_CODE,observed,size) || memcmp(expected,observed,size)) goto done;
    size=resource_trace_prepare(expected);
    if (!size || size!=session.size || code_hash(expected,size)!=session.hash ||
        rd(pid,RESOURCE_TRACE_CODE,observed,size) || memcmp(expected,observed,size)) goto done;
    stage="pause title CPU";
    pause_lock=open("/data/yotei-outfit/torso.lock",O_CREAT|O_RDWR,0666);
    if (pause_lock<0 || flock(pause_lock,LOCK_EX|LOCK_NB) || kill(pid,SIGSTOP)) goto done;
    paused=1;torso_alarm=0;signal(SIGALRM,torso_emergency);alarm(3);
    int status=0;uint64_t sec,usec;
    for (unsigned i=0;i<50;i++) {
        if (resource_trace_identity(pid,&session) || torso_identity(pid,&sec,&usec,&status) || torso_alarm) goto done;
        if (status==4) break;usleep(10000);
    }
    if (status!=4) goto done;
    stage="native code and current actor verification";
    const uint8_t resource_call[]={0xe8,0x49,0x53,0xff,0xff},texture_call[]={0xe8,0x7e,0xc6,0x34,0};
    const uint8_t vertex_call[]={0xe8,0x73,0xc4,0x40,0};
    const uint8_t transform_call[]={0xe8,0x8c,0x11,1,0};
    const uint8_t emitter[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x81,0xec,0xc8,0,0,0};
    if (rd(pid,base+RESOURCE_TRACE_SITE,observed,5) || memcmp(observed,resource_call,5) ||
        rd(pid,base+0x13da98d,observed,5) || memcmp(observed,texture_call,5) ||
        rd(pid,base+0x13db5e8,observed,5) || memcmp(observed,vertex_call,5) ||
        rd(pid,base+0xc42bef,observed,5) || memcmp(observed,transform_call,5) ||
        rd(pid,base+0xc42b10,observed,20) || memcmp(observed,emitter,20)) goto done;
    stage="idle CPU components";
    if (rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace)) || trace.magic!=RESOURCE_TRACE_MAGIC || trace.busy ||
        rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool)) || pool.magic!=RESOURCE_POOL_MAGIC || pool.request ||
        pool.owned_pages!=64 || pool.mapped_pages!=64 || !pool.address || !pool.material.registered ||
        rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control)) || control.magic!=OUTFIT_CONTROL_MAGIC || control.busy || control.command) {
        printf("RETAINED idle detail: trace busy=%u pool request=%u pages=%u/%u registered=%u control busy=%u command=%u active=%u model_active=%u\n",
            (unsigned)trace.busy,(unsigned)pool.request,(unsigned)pool.owned_pages,(unsigned)pool.mapped_pages,(unsigned)pool.material.registered,
            (unsigned)control.busy,(unsigned)control.command,(unsigned)control.active,(unsigned)control.model_active);fflush(stdout);
        goto done;
    }
    const int preset_on=control.active || control.model_active;
    stage="stale actor marker policy";
    if (pool.root!=base+RESOURCE_TRACE_ROOT || trace.expected_root!=pool.root || trace.get_tid!=RESOURCE_POOL_CODE ||
        trace.sync_fn!=base+RESOURCE_TRACE_SYNC || pool.expected_tid!=control.allowed_tid || model_configure(pid,base,&model,0) ||
        rd(pid,ACTOR_BINDING_STATE,&actor,sizeof(actor)) || actor.matches>ACTOR_BINDING_MAX || !actor.matches ||
        actor.expected_tid!=control.allowed_tid || actor.source_shader!=pool.material.source_shader ||
        actor.private_shader!=pool.address+MATERIAL_FIXTURE_OFFSET || actor.saved!=actor.private_shader+0x1000 ||
        (actor.bound && model.model_hero!=actor.hero && retained_cpu_detach_plan(&actor,model.model_hero,pool.get_tid,control.get_tid,&after))) goto done;
    stage="current native binding table";
    uint64_t manager=0,entries=0,meshes=0;
    const int same_hero_stale=actor.bound && model.model_hero==actor.hero;
    /* A teleport can replace the hero object while the binding manager/table
     * survive: still a replaced hero, so take the reference-scan path. */
    const int replaced_hero=actor.bound && model.model_hero!=actor.hero;
    if (same_hero_stale || replaced_hero || rd(pid,model.model_hero+0x2d8,&manager,8) || manager!=actor.manager ||
        rd(pid,manager+0x70,&entries,8) || entries!=actor.entries || rd(pid,model.model_source+0xc0,&meshes,8)) {
        printf("RETAINED binding detail: hero live=%#lx actor=%#lx manager live=%#lx actor=%#lx entries live=%#lx actor=%#lx\n",
            (unsigned long)model.model_hero,(unsigned long)actor.hero,(unsigned long)manager,(unsigned long)actor.manager,
            (unsigned long)entries,(unsigned long)actor.entries);fflush(stdout);
        /* The bound hero was replaced (scene reload). Its bindings died with it.
         * Clear the stale CPU marker only if nothing live references our memory. */
        uint64_t live_entries=0,live_meshes=0;
        if (!same_hero_stale && model.model_hero==actor.hero) goto done;
        if ((same_hero_stale || replaced_hero) && rd(pid,model.model_hero+0x2d8,&manager,8)) goto done;
        if (!manager || rd(pid,manager+0x70,&live_entries,8) || !live_entries ||
            !actor.binding_count || actor.binding_count>65536 || rd(pid,model.model_source+0xc0,&live_meshes,8)) goto done;
        stage="replaced-hero reference scan";
        static uint8_t rows[0x8000];
        for (uint32_t first=0;first<actor.binding_count;first+=sizeof(rows)/32) {
            const uint32_t n=actor.binding_count-first<sizeof(rows)/32?actor.binding_count-first:(uint32_t)(sizeof(rows)/32);
            if (rd(pid,live_entries+(uint64_t)first*32,rows,(size_t)n*32)) goto done;
            for (uint32_t r=0;r<n;r++) { const uint64_t shader=gpu_pool_q(rows,(size_t)r*32+8);
                if (shader==actor.private_shader || (shader>=pool.address && shader<pool.address+GARMENT_UPLOAD_BYTES)) {
                    printf("RETAINED live binding %u still references private memory; refusing\n",first+r);goto done; } }
        }
        for (unsigned m=4282;m<4288;m++) { uint64_t mesh=0;
            if (rd(pid,live_meshes+(uint64_t)m*8,&mesh,8) || (mesh>=pool.address && mesh<pool.address+GARMENT_UPLOAD_BYTES)) {
                printf("RETAINED mesh entry %u still private; refusing\n",m);goto done; } }
        const uint32_t cleared[3]={0,0,0};
        const uint32_t restored=1,status=3;
        /* Same CPU bookkeeping as the normal detach transaction: return the pool's
         * thread-id client from the binding hook to the native function. */
        if (pool.get_tid!=control.get_tid) {
            const uint64_t pool_field=RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid);uint64_t check=0;
            if (pool.get_tid!=ACTOR_BINDING_CODE || !control.get_tid || actor.get_tid!=control.get_tid ||
                wr(pid,pool_field,&control.get_tid,8) || rd(pid,pool_field,&check,8) || check!=control.get_tid) goto done;
            puts("RETAINED pool thread-id client returned to native");
        }
        if (wr(pid,ACTOR_BINDING_STATE+offsetof(struct actor_binding_state,bound),cleared,4) ||
            wr(pid,ACTOR_BINDING_STATE+offsetof(struct actor_binding_state,restored),&restored,4) ||
            wr(pid,ACTOR_BINDING_STATE+offsetof(struct actor_binding_state,status),&status,4)) goto done;
        printf("RETAINED replaced hero: no live reference to private memory in %u bindings/6 meshes; stale bound marker cleared\n",
            actor.binding_count);fflush(stdout);
        result=0;goto done;
    }
    if (preset_on) { puts("RETAINED full detach requires the appearance preset off");goto done; }
    stage="current binding vs archived baseline";
    struct actor_binding_saved saved[ACTOR_BINDING_MAX];
    if (rd(pid,actor.saved,saved,(size_t)actor.matches*sizeof(*saved))) goto done;
    uint64_t source_records=0,private_records=0,source_alpha=0,private_alpha=0;
    if (rd(pid,actor.source_shader+0x30,&source_records,8) || rd(pid,actor.private_shader+0x30,&private_records,8) ||
        rd(pid,source_records+8*32+8,&source_alpha,8) || rd(pid,private_records+8*32+8,&private_alpha,8) ||
        source_alpha!=private_alpha) goto done;
    for (unsigned i=0;i<actor.matches;i++) {
        uint8_t row[32];uint64_t original=0;
        if (saved[i].index>=actor.binding_count || saved[i].reserved ||
            rd(pid,entries+(uint64_t)saved[i].index*32,row,sizeof(row)) ||
            gpu_pool_q(row,0)!=saved[i].words[0] || gpu_pool_q(row,8)!=actor.source_shader) goto done;
        if (saved[i].index>=4282 && saved[i].index<4288 &&
            (rd(pid,meshes+(uint64_t)saved[i].index*8,&original,8) || original!=gpu_pool_q(row,0))) goto done;
    }
    /* The texture tracer and group RPC share a code slot. Require the exact
     * original group-RPC image before relinking its CPU client bookkeeping. */
    stage="idle RPC code ownership";
    const uint64_t rpc_address=pool.address+MESH_CPU_STATE_OFFSET;
    const size_t rpc_size=(size_t)(mesh_cpu_blob_end-mesh_cpu_blob_start);
    if (!rpc_size || rpc_size>MESH_CPU_CODE_BYTES) goto done;
    memset(expected,0,MESH_CPU_CODE_BYTES);memcpy(expected,mesh_cpu_blob_start,rpc_size);unsigned hits=0;
    for (size_t i=0;i+8<=rpc_size;i++) if (gpu_pool_q(expected,i)==OUTFIT_CONTROL_PLACEHOLDER) { memcpy(expected+i,&rpc_address,8);hits++; }
    if (hits!=1 || rd(pid,MESH_CPU_CODE,observed,MESH_CPU_CODE_BYTES) || memcmp(expected,observed,MESH_CPU_CODE_BYTES)) goto done;
    stage="archive stale CPU ownership";
    char path[192];snprintf(path,sizeof(path),"/data/yotei-outfit/orphaned-actor-cpu.%lu.%lx.bin",(unsigned long)session.sec,(unsigned long)actor.hero);
    fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0666);if (fd<0) goto done;
    const uint64_t record[]={UINT64_C(0x3155504341544f59),(uint64_t)pid,session.sec,session.usec,model.model_hero,pool.address,pool.get_tid,control.get_tid};
    if (write(fd,record,sizeof(record))!=(ssize_t)sizeof(record) || write(fd,&actor,sizeof(actor))!=(ssize_t)sizeof(actor) ||
        write(fd,saved,(size_t)actor.matches*sizeof(*saved))!=(ssize_t)((size_t)actor.matches*sizeof(*saved)) || fsync(fd)) goto done;
    stage="CPU-only detach transaction";
    const uint64_t pool_field=RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid);
    const uint64_t bound_field=ACTOR_BINDING_STATE+offsetof(struct actor_binding_state,bound);
    const uint32_t unbound=0;
    uncertain=1;
    if (wr(pid,pool_field,&control.get_tid,8) || wr(pid,bound_field,&unbound,4) ||
        rd(pid,ACTOR_BINDING_STATE,observed,sizeof(actor)) || memcmp(observed,&after,sizeof(actor)) ||
        rd(pid,pool_field,observed,8) || gpu_pool_q(observed,0)!=control.get_tid) {
        /* Restore only the two CPU bookkeeping fields on a partial write. */
        for (unsigned i=0;i<3;i++) if (!wr(pid,bound_field,&actor.bound,4) && !wr(pid,pool_field,&pool.get_tid,8) &&
            !rd(pid,ACTOR_BINDING_STATE,observed,sizeof(actor)) && !memcmp(observed,&actor,sizeof(actor)) &&
            !rd(pid,pool_field,observed,8) && gpu_pool_q(observed,0)==pool.get_tid) { uncertain=0;break; }
        goto done;
    }
    uncertain=0;result=0;
    printf("RETAINED CPU detached previous hero=%#lx; current hero=%#lx verified native for%u matched bindings\n",
        (unsigned long)actor.hero,(unsigned long)model.model_hero,actor.matches);
    puts("Previous actor restoration remains unverified; old state archived; all GPU backing/handles and release prohibition retained");
done:
    alarm(0);
    if (paused && !uncertain && !resource_trace_identity(pid,&session)) (void)kill(pid,SIGCONT);
    if (uncertain) puts("RETAINED CPU rollback uncertain; title left stopped, ownership journal retained");
    if (result) printf("RETAINED CPU detach refused/incomplete stage=%s\n",stage);
    if (fd>=0) close(fd);if (pause_lock>=0) close(pause_lock);if (lock>=0) close(lock);
    return result;
#endif
}
#endif
