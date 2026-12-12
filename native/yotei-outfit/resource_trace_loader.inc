#if (REQUEST_MODE >= 25 && REQUEST_MODE <= 30) || REQUEST_MODE == 32 || REQUEST_MODE == 33 || REQUEST_MODE == 34 || REQUEST_MODE == 36 || REQUEST_MODE == 37 || REQUEST_MODE == 38 || REQUEST_MODE == 39 || REQUEST_MODE == 40 || REQUEST_MODE == 46 || REQUEST_MODE == 47
#include "resource_trace.h"
#include "resource_pool_memory.h"
#define RESOURCE_TRACE_JOURNAL "/data/yotei-outfit/resource-trace-session.bin"
extern const uint8_t resource_trace_blob_start[],resource_trace_blob_end[];
extern const uint8_t resource_pool_blob_start[],resource_pool_blob_end[];
_Static_assert(OUTFIT_CONTROL_CODE+0xe00==RESOURCE_TRACE_CODE,"trace code follows input slot");
_Static_assert(sizeof(struct outfit_control)<=0xc00,"input state must not overlap trace state");
_Static_assert(sizeof(struct resource_trace)<=0x400,"trace state slot overflow");
_Static_assert(RESOURCE_TRACE_STATE+sizeof(struct resource_trace)<=RESOURCE_POOL_STATE,"trace/memory state overlap");
_Static_assert(RESOURCE_POOL_STATE+sizeof(struct resource_pool_memory)<=UINT64_C(0x7580000),"pool state overflow");
struct resource_trace_session { uint64_t magic,pid,sec,usec,hash; uint32_t size,protection; uint64_t pool_hash; uint32_t pool_size,padding; uint64_t actor_hash;uint32_t actor_size,actor_padding; };
static int resource_trace_protection(pid_t pid,uint64_t address) {
    int mib[4]={CTL_KERN,KERN_PROC,KERN_PROC_VMMAP,(int)pid}; size_t size=0;
    if (sysctl(mib,4,NULL,&size,NULL,0) || !size || size>(16u<<20)) return -1;
    size+=size/4; uint8_t *bytes=malloc(size); int result=-1;
    if (!bytes || sysctl(mib,4,bytes,&size,NULL,0)) { free(bytes); return -1; }
    for (size_t off=0;off+sizeof(int)<=size;) {
        int length; memcpy(&length,bytes+off,4);
        if (length<(int)(offsetof(struct kinfo_vmentry,kve_protection)+4) || (size_t)length>size-off) break;
        struct kinfo_vmentry entry={0};
        memcpy(&entry,bytes+off,(size_t)length<sizeof(entry)?(size_t)length:sizeof(entry)); off+=(size_t)length;
        if (entry.kve_start<=address && address+5<=entry.kve_end) { result=entry.kve_protection&7; break; }
    }
    free(bytes); return result;
}
static size_t resource_trace_prepare(uint8_t *code) {
    const size_t size=(size_t)(resource_trace_blob_end-resource_trace_blob_start);
    if (!size || size>0x200) return 0;
    memcpy(code,resource_trace_blob_start,size); unsigned hits=0;
    for (size_t i=0;i+8<=size;i++) {
        uint64_t word; memcpy(&word,code+i,8);
        if (word==OUTFIT_CONTROL_PLACEHOLDER) { word=RESOURCE_TRACE_STATE; memcpy(code+i,&word,8); hits++; }
    }
    return hits==1?size:0;
}
static size_t resource_pool_prepare(uint8_t *code) {
    const size_t size=(size_t)(resource_pool_blob_end-resource_pool_blob_start);
    if (!size || size>OUTFIT_CONTROL_CODE-RESOURCE_POOL_CODE) return 0;
    memcpy(code,resource_pool_blob_start,size); unsigned hits=0;
    for (size_t i=0;i+8<=size;i++) {
        uint64_t word; memcpy(&word,code+i,8);
        if (word==OUTFIT_CONTROL_PLACEHOLDER) { word=RESOURCE_POOL_STATE; memcpy(code+i,&word,8); hits++; }
    }
    return hits==1?size:0;
}
static int resource_trace_identity(pid_t pid,const struct resource_trace_session *session) {
    uint64_t sec,usec; int status;
    return session->magic!=RESOURCE_TRACE_MAGIC || session->pid!=(uint64_t)pid ||
        torso_identity(pid,&sec,&usec,&status) || sec!=session->sec || usec!=session->usec;
}
#include "garment_upload_loader.inc"
#include "material_loader.inc"
#include "actor_binding_loader.inc"
#include "mesh_cpu_loader.inc"
#include "mesh_geometry_loader.inc"
/* A five-byte call is changed only while every title CPU thread is stopped. */
static int resource_trace_patch(pid_t pid,uint64_t base,const struct resource_trace_session *session,int restore) {
    uint8_t original[5]={0xe8},redirect[5]={0xe8},current[5],verify[5],owned[5];
    int32_t displacement=(int32_t)(RESOURCE_TRACE_SYNC-RESOURCE_TRACE_SITE-5);
    memcpy(original+1,&displacement,4);
    displacement=(int32_t)(RESOURCE_TRACE_CODE-(base+RESOURCE_TRACE_SITE+5));
    memcpy(redirect+1,&displacement,4);
    const uint8_t *before=restore?redirect:original,*after=restore?original:redirect;
    if (resource_trace_identity(pid,session) || rd(pid,base+RESOURCE_TRACE_SITE,current,5)) return 1;
    if (!restore && !memcmp(current,redirect,5)) {
        const int protection=resource_trace_protection(pid,base+RESOURCE_TRACE_SITE);
        return protection==(int)session->protection?0:
            protection==7?kernel_mprotect(pid,(base+RESOURCE_TRACE_SITE)&~UINT64_C(0x3fff),0x4000,(int)session->protection):1;
    }
    if (restore && !memcmp(current,original,5) && resource_trace_protection(pid,base+RESOURCE_TRACE_SITE)==(int)session->protection) return 0;
    if (restore && memcmp(current,redirect,5)) {
        /* A failed owned five-byte write can leave a mixture of its two known images. */
        for (unsigned i=0;i<5;i++) if (current[i]!=original[i] && current[i]!=redirect[i]) return 1;
        memcpy(owned,current,5); before=owned;
    }
    if (memcmp(current,before,5)) { puts("RESOURCE TRACE callsite ownership differs"); return 1; }
    int status=0,result=1,paused=0,protection_changed=0,corrupt_call=0; uint64_t sec,usec;
    const int pause_lock=open("/data/yotei-outfit/torso.lock",O_CREAT|O_RDWR,0666);
    if (pause_lock<0) return 1;
    if (flock(pause_lock,LOCK_EX|LOCK_NB)) { close(pause_lock); return 1; }
    if (kill(pid,SIGSTOP)) { close(pause_lock); return 1; }
    paused=1; alarm(3);
    for (unsigned i=0;i<50;i++) {
        if (resource_trace_identity(pid,session) || torso_identity(pid,&sec,&usec,&status) || torso_alarm) goto done;
        if (status==4) break;
        usleep(10000);
    }
    if (status!=4 || torso_alarm || rd(pid,base+RESOURCE_TRACE_SITE,current,5) || memcmp(current,before,5)) goto done;
    const uint64_t page=(base+RESOURCE_TRACE_SITE)&~UINT64_C(0x3fff);
    const int protection=resource_trace_protection(pid,base+RESOURCE_TRACE_SITE);
    if ((protection!=(int)session->protection && !(restore && protection==7)) ||
        kernel_mprotect(pid,page,0x4000,7)) goto done;
    protection_changed=1;
    if (!wr(pid,base+RESOURCE_TRACE_SITE,after,5) && !rd(pid,base+RESOURCE_TRACE_SITE,verify,5) && !memcmp(after,verify,5)) result=0;
    else {
        /* Installation failure must not resume into a partially written call. */
        corrupt_call=1;
        for (unsigned attempt=0;attempt<3;attempt++) {
            const uint8_t *rollback=restore?original:before;
            (void)wr(pid,base+RESOURCE_TRACE_SITE,rollback,5);
            if (!rd(pid,base+RESOURCE_TRACE_SITE,verify,5) && !memcmp(rollback,verify,5)) { corrupt_call=0; break; }
        }
        if (corrupt_call) puts("RESOURCE TRACE call rollback failed; title remains stopped and journal retained");
    }
done:
    if (protection_changed && kernel_mprotect(pid,(base+RESOURCE_TRACE_SITE)&~UINT64_C(0x3fff),0x4000,(int)session->protection)) result=1;
    alarm(0);
    if (paused && !corrupt_call && !resource_trace_identity(pid,session)) (void)kill(pid,SIGCONT);
    close(pause_lock);
    return result;
}
static int resource_trace_main(pid_t pid,uint64_t base,int recovery) {
    int result=1,installed=0,journal_fd=-1;
    const int memory=(REQUEST_MODE>=27 && REQUEST_MODE<=30) || REQUEST_MODE==32 || REQUEST_MODE==33 || REQUEST_MODE==34 || REQUEST_MODE==36 || REQUEST_MODE==37;
    const int upload=REQUEST_MODE==29 || REQUEST_MODE==32 || REQUEST_MODE==33 || REQUEST_MODE==36;
    int material_failed=1;
    int actor_failed=1;struct actor_binding_state actor={0};
    int upload_failed=1;
    uint8_t *upload_image=NULL; struct garment_upload_result upload_result={0};
    const char *stage="blob";
    const int lock=open("/data/yotei-outfit/resource-trace.lock",O_CREAT|O_RDWR,0666);
    if (lock<0) return 1;
    if (flock(lock,LOCK_EX|LOCK_NB)) { close(lock); return 1; }
    struct resource_trace_session session={0}; struct resource_trace state={0};
    struct resource_pool_memory pool={0}; uint8_t pool_code[0x9c0],pool_check[0x9c0];
    const size_t pool_size=memory?resource_pool_prepare(pool_code):0;
    uint8_t code[512],check[512]; const size_t size=resource_trace_prepare(code);
    if (!size || (memory && !pool_size)) goto done;
    if (upload) {
        stage="garment upload package";
        upload_image=garment_upload_load(); if (!upload_image) goto done;
    }
    FILE *old=fopen(RESOURCE_TRACE_JOURNAL,"rb");
    stage="existing session";
    if (old) {
        const int valid=fread(&session,1,sizeof(session),old)==sizeof(session) && fgetc(old)==EOF;
        fclose(old);
        if (!recovery || !valid || (session.protection!=4 && session.protection!=5) || resource_trace_identity(pid,&session) || session.size!=size ||
            session.hash!=code_hash(code,size) || rd(pid,RESOURCE_TRACE_CODE,check,size) || memcmp(check,code,size)) {
            puts("RESOURCE TRACE existing journal requires matching recovery"); goto done;
        }
        if (!!session.pool_size!=!!memory || (memory && (session.pool_size!=pool_size ||
            session.pool_hash!=code_hash(pool_code,pool_size) || rd(pid,RESOURCE_POOL_CODE,pool_check,pool_size) ||
            memcmp(pool_code,pool_check,pool_size) || rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool)) || pool.magic!=RESOURCE_POOL_MAGIC))) {
            puts("RESOURCE TRACE recovery mode/backend differs; use the matching pool-memory recovery"); goto done;
        }
        if (session.actor_padding) {
            puts("GEOMETRY session retains rendered backing: GPU retirement is not verified; generic release refused");goto done;
        }
        if (session.actor_size) {
            uint8_t expected[0x600],observed[0x600];const size_t actor_size=actor_binding_prepare(expected);
            if (!actor_size || session.actor_size!=actor_size || session.actor_hash!=code_hash(expected,actor_size) ||
                rd(pid,ACTOR_BINDING_CODE,observed,actor_size) || memcmp(expected,observed,actor_size) ||
                rd(pid,ACTOR_BINDING_STATE,&actor,sizeof(actor)) || actor.magic!=ACTOR_BINDING_MAGIC) goto done;
        }
    } else if (recovery) { puts("RESOURCE TRACE no recovery journal"); result=0; goto done; }
    else {
        stage="input callback/process identity";
        struct outfit_control control; uint64_t got; int status;
        if (rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control)) || control.magic!=OUTFIT_CONTROL_MAGIC ||
            control.base!=base || control.code_size>0xe00 || !control.get_tid ||
            rd(pid,base+OUTFIT_PAD_GOT,&got,8) || got!=OUTFIT_CONTROL_CODE ||
            torso_identity(pid,&session.sec,&session.usec,&status) || status==4) goto done;
        uint8_t input[4096],resident[4096]; const size_t input_size=prepared_blob(input);
        stage="resident input callback bytes";
        if (!input_size || control.code_size!=input_size || control.code_hash!=code_hash(input,input_size) ||
            rd(pid,OUTFIT_CONTROL_CODE,resident,input_size) || memcmp(input,resident,input_size)) goto done;
        session.magic=RESOURCE_TRACE_MAGIC; session.pid=(uint64_t)pid;
        session.size=(uint32_t)size; session.hash=code_hash(code,size);
        const int protection=resource_trace_protection(pid,base+RESOURCE_TRACE_SITE);
        const int scratch_protection=resource_trace_protection(pid,RESOURCE_TRACE_CODE);
        stage="code mapping protections";
        if ((protection!=4 && protection!=5) || scratch_protection!=7) {
            printf("RESOURCE TRACE protection site=%d scratch=%d\n",protection,scratch_protection); goto done;
        }
        session.protection=(uint32_t)protection;
        uint8_t sync[8]; const uint8_t expected_sync[]={0x83,0xbf,0x90,0x10,0x00,0x00,0x00,0x75};
        stage="native sync bytes";
        if (rd(pid,base+RESOURCE_TRACE_SYNC,sync,8) || memcmp(sync,expected_sync,8)) goto done;
        uint8_t original_call[5]; const uint8_t expected_call[]={0xe8,0x49,0x53,0xff,0xff};
        if (rd(pid,base+RESOURCE_TRACE_SITE,original_call,5) || memcmp(original_call,expected_call,5)) goto done;
        if (rd(pid,RESOURCE_TRACE_CODE,check,sizeof(check))) goto done;
        stage="scratch code ownership";
        int empty=1; for (unsigned i=0;i<sizeof(check);i++) if (check[i]) empty=0;
        if (!empty && memcmp(check,code,size)) { puts("RESOURCE TRACE scratch code is not empty/owned"); goto done; }
        struct resource_trace previous;
        stage="scratch state ownership";
        if (rd(pid,RESOURCE_TRACE_STATE,&previous,sizeof(previous))) goto done;
        const uint8_t *bytes=(const uint8_t *)&previous; empty=1;
        for (unsigned i=0;i<sizeof(previous);i++) if (bytes[i]) empty=0;
        if (!empty && (previous.magic!=RESOURCE_TRACE_MAGIC || previous.busy)) goto done;
        state.magic=RESOURCE_TRACE_MAGIC; state.sync_fn=base+RESOURCE_TRACE_SYNC;
        state.get_tid=control.get_tid; state.expected_root=base+RESOURCE_TRACE_ROOT;
        if (memory) {
            stage="pool backend scratch/native API preflight";
            unsigned legacy_size=0;
            if (rd(pid,RESOURCE_POOL_CODE,pool_check,sizeof(pool_check))) goto done;
            empty=1; for (unsigned i=0;i<sizeof(pool_check);i++) if (pool_check[i]) empty=0;
            if (!empty && memcmp(pool_check,pool_code,pool_size)) {
                /* The earlier successful1228-byte round-trip component may be
                 * upgraded only with no active callsite, journal or ownership. */
                unsigned old_size=0;
                if (code_hash(pool_check,1228)==UINT64_C(0x948745045b9436dc)) old_size=1228;
                else if (code_hash(pool_check,1304)==UINT64_C(0x510f6711f82fcf48)) old_size=1304;
                else if (code_hash(pool_check,1340)==UINT64_C(0x3c337fb34f365406)) old_size=1340;
                else if (code_hash(pool_check,2391)==UINT64_C(0xf4c8e8b88eaa8207)) old_size=2391;
                if (!old_size) goto done;
                for (unsigned i=old_size;i<sizeof(pool_check);i++) if (pool_check[i]) goto done;
                legacy_size=old_size;
            }
            if (rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool))) goto done;
            bytes=(const uint8_t *)&pool; empty=1;
            if (legacy_size && legacy_size<=1340) for (unsigned i=offsetof(struct resource_pool_memory,material);i<sizeof(pool);i++) if (bytes[i]) goto done;
            for (unsigned i=0;i<sizeof(pool);i++) if (bytes[i]) empty=0;
            if (!empty && (pool.magic!=RESOURCE_POOL_MAGIC || pool.address || pool.owned_pages || pool.mapped_pages || pool.request || pool.material.registered)) goto done;
            uint64_t batch=0; const uint64_t batch_export=kernel_symbol(pid,"sceKernelBatchMap2");
            uint8_t actual[8]; const uint8_t reserve[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56};
            const uint8_t release[]={0x4c,0x8b,0x0f,0x48,0x85,0xf6,0x0f,0x94};
            if (!batch_export || rd(pid,base+0x1e7a088,&batch,8) || batch!=batch_export ||
                rd(pid,base+0x942f90,actual,8) || memcmp(actual,reserve,8) ||
                rd(pid,base+0x943090,actual,8) || memcmp(actual,release,8)) goto done;
            memset(&pool,0,sizeof(pool)); pool.magic=RESOURCE_POOL_MAGIC; pool.get_tid=control.get_tid;
            pool.expected_tid=control.allowed_tid; pool.root=base+RESOURCE_TRACE_ROOT;
            pool.reserve_fn=base+0x942f90; pool.release_fn=base+0x943090; pool.batch_fn=batch;
            pool.request=upload?3u:1u; state.get_tid=RESOURCE_POOL_CODE;
            session.pool_size=(uint32_t)pool_size; session.pool_hash=code_hash(pool_code,pool_size);
        }
        stage="durable journal";
        if (REQUEST_MODE==36 && actor_binding_stage(pid,&session,control.get_tid,control.allowed_tid)) goto done;
        journal_fd=open(RESOURCE_TRACE_JOURNAL,O_CREAT|O_EXCL|O_WRONLY,0666);
        if (journal_fd<0 || write(journal_fd,&session,sizeof(session))!=(ssize_t)sizeof(session) || fsync(journal_fd)) goto done;
        close(journal_fd); journal_fd=-1;
        stage="scratch installation";
        if (memory && (wr(pid,RESOURCE_POOL_CODE,pool_code,pool_size) || rd(pid,RESOURCE_POOL_CODE,pool_check,pool_size) ||
            memcmp(pool_code,pool_check,pool_size) || wr(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool)))) goto done;
        if (wr(pid,RESOURCE_TRACE_CODE,code,size) || rd(pid,RESOURCE_TRACE_CODE,check,size) || memcmp(check,code,size) ||
            wr(pid,RESOURCE_TRACE_STATE,&state,sizeof(state))) goto done;
    }
    torso_alarm=0; signal(SIGALRM,torso_emergency); signal(SIGINT,torso_emergency); signal(SIGTERM,torso_emergency);
    signal(SIGPIPE,SIG_IGN);
    if (recovery && !memory) installed=1;
    else {
        stage="callsite installation";
        if (resource_trace_patch(pid,base,&session,0)) { installed=1; goto done; }
        installed=1;
        if (recovery) {
            if (resource_pool_command(pid,&session,0,&pool) ||
                (session.actor_size && actor_binding_detach_client(pid,&session,&actor)) ||
                (pool.material.registered && (resource_pool_command(pid,&session,5,&pool) || pool.material.registered)) ||
                resource_pool_command(pid,&session,2,&pool)) goto done;
        }
        if (upload) {
            stage="owned garment upload";
            if (!resource_pool_command(pid,&session,0,&pool) && pool.status==2 &&
                pool.owned_pages==RESOURCE_POOL_TEST_PAGES && pool.mapped_pages==RESOURCE_POOL_TEST_PAGES)
                upload_failed=garment_upload_transfer(pid,&session,&pool,upload_image,&upload_result,REQUEST_MODE==32 || REQUEST_MODE==33 || REQUEST_MODE==36);
            if ((REQUEST_MODE==33 || REQUEST_MODE==36) && !upload_failed)
                material_failed=material_fixture_test(pid,base,&session,&pool,upload_image,REQUEST_MODE==36);
            if (REQUEST_MODE==36 && !material_failed) actor_failed=actor_binding_fixture_test(pid,base,&session,&pool,&actor);
            if (mesh_geometry_stopped) goto done;
#if OUTFIT_MESH_CPU_TEST
            if (REQUEST_MODE==29 && !upload_failed && mesh_cpu_fixture_test(pid,base,&session,&pool)) goto done;
#endif
            /* A dead process ends this attempt. Preserve its journal; never
             * issue detach/restore commands against a relaunched title. */
            if (REQUEST_MODE==36 && resource_trace_identity(pid,&session)) goto done;
            const sig_atomic_t interrupted=torso_alarm; torso_alarm=0;
            if (session.actor_size && actor_binding_detach_client(pid,&session,&actor)) {
                torso_alarm=interrupted; goto done;
            }
            const int retain_geometry=(REQUEST_MODE==36 && mesh_geometry_published!=0);
            if (retain_geometry) puts("GEOMETRY backing/material retained; no GPU retirement fence has been established");
            if (!retain_geometry && pool.material.registered && (resource_pool_command(pid,&session,5,&pool) || pool.material.registered)) {
                torso_alarm=interrupted; goto done;
            }
            if (!retain_geometry && resource_pool_command(pid,&session,2,&pool)) {
                torso_alarm=interrupted; goto done;
            }
            torso_alarm=interrupted;
        } else for (unsigned i=0;i<100 && !torso_alarm;i++) {
            usleep(100000);
            if (resource_trace_identity(pid,&session)) goto done;
        }
    }
    stage="callsite restoration";
    if (resource_trace_patch(pid,base,&session,1)) goto done;
    installed=0;
    if (memory) {
        /* Cancel a request not yet entered before deciding whether ownership
         * remains. The detached scratch code stays valid for delayed returns. */
        const uint32_t idle=0;
        if (wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,request),&idle,4)) goto done;
    }
    stage="callback quiescence/report";
    for (unsigned i=0;i<20;i++) {
        usleep(50000);
        if (rd(pid,RESOURCE_TRACE_STATE,&state,sizeof(state))) goto done;
        if (!state.busy) break;
    }
    if (state.busy || state.magic!=RESOURCE_TRACE_MAGIC) goto done;
    if (memory && rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool))) goto done;
    const int geometry_retained=(REQUEST_MODE==36 && mesh_geometry_published!=0);
    if (!memory || (!pool.owned_pages && !pool.address && !pool.mapped_pages && !pool.material.registered && !actor.bound)) (void)unlink(RESOURCE_TRACE_JOURNAL);
    printf("RESOURCE TRACE calls=%lu tid=%lu..%lu switches=%u overlaps=%u bad-context=%u\n",
        (unsigned long)state.calls,(unsigned long)state.first_tid,(unsigned long)state.last_tid,
        state.switches,state.overlaps,state.bad_context);
    printf("RESOURCE TRACE after-wait jobs=%u,%u,%u,%u refs=%u,%u,%u nonempty=%u unexpected-refs=%u free-pages=%u\n",
        state.job_counts[0],state.job_counts[1],state.job_counts[2],state.job_counts[3],
        state.parent_refs[0],state.parent_refs[1],state.parent_refs[2],state.nonempty_jobs,state.unexpected_refs,state.free_pages);
    if (memory) printf("RESOURCE POOL memory status=%u rc=%#x processed=%d probe=%u pages=%u->%u owned=%u mapped=%u VA=%#lx released=%#lx\n",
        pool.status,(unsigned)pool.rc,pool.processed,pool.probe_ok,pool.before_pages,pool.after_pages,pool.owned_pages,pool.mapped_pages,
        (unsigned long)pool.address,(unsigned long)pool.released_address);
    if (upload && !geometry_retained) printf("GARMENT pool accounting: claim=%u->%u release=%u->%u\n",
        upload_result.claimed_before,upload_result.claimed_after,pool.release_before,pool.after_pages);
    if (geometry_retained) printf("GEOMETRY retained: owned=%u mapped=%u material-registered=%u VA=%#lx\n",
        pool.owned_pages,pool.mapped_pages,pool.material.registered,(unsigned long)pool.address);
    FILE *out=fopen(REQUEST_MODE==36?"/data/yotei-outfit/actor-binding-result.json":
        REQUEST_MODE==33?"/data/yotei-outfit/material-test-result.json":
        REQUEST_MODE==32?"/data/yotei-outfit/texture-upload-result.json":
        upload?"/data/yotei-outfit/garment-upload-result.json":"/data/yotei-outfit/resource-context.json","w");
    if (!out) goto done;
    fprintf(out,"{\"pid\":%d,\"start_sec\":%lu,\"start_usec\":%lu,\"calls\":%lu,\"first_tid\":%lu,\"last_tid\":%lu,"
        "\"tid_switches\":%u,\"overlaps\":%u,\"bad_context\":%u,\"nonempty_jobs\":%u,\"unexpected_refs\":%u,"
        "\"job_counts\":[%u,%u,%u,%u],\"parent_refs\":[%u,%u,%u],\"free_pages\":%u,\"callsite_restored\":true,"
        "\"allocations_attempted\":%s",(int)pid,(unsigned long)session.sec,(unsigned long)session.usec,
        (unsigned long)state.calls,(unsigned long)state.first_tid,(unsigned long)state.last_tid,state.switches,state.overlaps,
        state.bad_context,state.nonempty_jobs,state.unexpected_refs,state.job_counts[0],state.job_counts[1],state.job_counts[2],
        state.job_counts[3],state.parent_refs[0],state.parent_refs[1],state.parent_refs[2],state.free_pages,memory?"true":"false");
    if (REQUEST_MODE==36) fprintf(out,",\"geometry_backing_retained\":%s",geometry_retained?"true":"false");
    if (memory) fprintf(out,",\"memory\":{\"status\":%u,\"rc\":%d,\"processed\":%d,\"probe_ok\":%u,\"before_pages\":%u,"
        "\"after_pages\":%u,\"release_before_pages\":%u,\"owned_pages\":%u,\"mapped_pages\":%u,\"address\":\"%#lx\",\"released_address\":\"%#lx\"}",
        pool.status,pool.rc,pool.processed,pool.probe_ok,pool.before_pages,pool.after_pages,pool.release_before,pool.owned_pages,pool.mapped_pages,
        (unsigned long)pool.address,(unsigned long)pool.released_address);
    if (upload) fprintf(out,",\"upload\":{\"bytes\":%lu,\"sections\":%u,\"image_fnv64\":\"%016lx\",\"source_fnv64\":\"%016lx\",\"verified_twice\":%s,"
        "\"first_update\":%lu,\"last_update\":%lu,\"claimed_before_pages\":%u,\"claimed_after_pages\":%u,\"render_bound\":false}",
        (unsigned long)upload_result.bytes,upload_result.sections,(unsigned long)upload_result.hash,(unsigned long)upload_result.source_hash,
        upload_result.verified?"true":"false",(unsigned long)upload_result.first_call,(unsigned long)upload_result.last_call,
        upload_result.claimed_before,upload_result.claimed_after);
    if (upload_result.descriptors) {
        const struct garment_upload_section *table=texture_section(upload_image,"texture-fixups");
        const struct texture_descriptor_fixup *fixups=(const void *)(upload_image+table->offset);
        fprintf(out,",\"private_descriptors\":{\"count\":%u,\"base\":\"%#lx\",\"registry_published\":false,\"textures\":[",
            upload_result.descriptors,(unsigned long)upload_result.relocation_base);
        for (unsigned i=0;i<upload_result.descriptors;i++) {
            const struct texture_descriptor_fixup *fixup=&fixups[i];
            const uint32_t *words=(const void *)(upload_image+fixup->descriptor_offset);
            fprintf(out,"%s{\"texture\":\"%s\",\"descriptor_address\":\"%#lx\",\"texture_address\":\"%#lx\",\"format\":%u,\"words\":[",
                i?",":"",fixup->name,(unsigned long)(upload_result.relocation_base+fixup->descriptor_offset),
                (unsigned long)(upload_result.relocation_base+fixup->texture_offset),fixup->format);
            for (unsigned j=0;j<8;j++) fprintf(out,"%s%u",j?",":"",words[j]);
            fprintf(out,"]}");
        }
        fprintf(out,"]}");
    }
    if (REQUEST_MODE==33 || pool.material.register_fn) fprintf(out,",\"material\":{\"status\":%u,\"verified\":%s,\"registered\":%u,"
        "\"handle\":%u,\"source_handle\":%u,\"bank\":%u,\"bank_before\":%u,\"bank_after\":%u,"
        "\"source_shader\":\"%#lx\",\"source_fx\":\"%#lx\",\"external_records\":5,\"external_slots\":3,\"actor_bound\":false}",
        pool.material.status,pool.material.verified?"true":"false",pool.material.registered,pool.material.handle,
        pool.material.source_handle,pool.material.bank,pool.material.bank_before,pool.material.bank_after,
        (unsigned long)pool.material.source_shader,(unsigned long)pool.material.source_fx);
    if (session.actor_size) fprintf(out,",\"actor_binding\":{\"status\":%u,\"bound\":%s,\"matched\":%u,\"seen_private\":%u,"
        "\"cached_private\":%u,\"direct_cache\":%s,\"restored\":%s,\"hero\":\"%#lx\",\"manager\":\"%#lx\",\"binding_count\":%u,\"nodes\":%u,\"same_callback\":true}",
        actor.status,actor.bound?"true":"false",actor.matches,actor.seen_private,actor.cached_private,actor.direct_cache?"true":"false",actor.restored?"true":"false",
        (unsigned long)actor.hero,(unsigned long)actor.manager,actor.binding_count,actor.nodes);
    fprintf(out,"}\n");
    const int failed=ferror(out); const int closed=fclose(out);
    result=failed || closed || (!recovery && !state.calls);
    if (memory && !geometry_retained && (pool.status!=3 || pool.owned_pages || pool.mapped_pages || pool.address || (!recovery && !pool.probe_ok))) result=1;
    if (geometry_retained && (pool.owned_pages!=64 || pool.mapped_pages!=64 || !pool.address || !pool.material.registered)) result=1;
    if (upload && (upload_failed || !upload_result.verified || (!geometry_retained && pool.after_pages!=pool.release_before+RESOURCE_POOL_TEST_PAGES))) result=1;
    if (REQUEST_MODE==33 && (material_failed || pool.material.status!=3 || !pool.material.verified || pool.material.registered)) result=1;
    if (REQUEST_MODE==36 && (material_failed || actor_failed || actor.status!=3 || actor.bound || !actor.restored)) result=1;
done:
    if (result) printf("RESOURCE TRACE incomplete stage=%s\n",stage);
    if (installed && !mesh_geometry_stopped && !resource_trace_identity(pid,&session)) {
        const sig_atomic_t interrupted=torso_alarm; torso_alarm=0;
        if (!resource_trace_patch(pid,base,&session,1)) {
            puts("RESOURCE TRACE original resource-sync call restored; scratch retained");
            /* The blob remains intact even if a previously entered call has not returned. */
        } else puts("RESOURCE TRACE recovery journal retained; use resource-context-recover ELF");
        torso_alarm=interrupted;
    }
    alarm(0);
    if (journal_fd>=0) close(journal_fd);
    free(upload_image);
    close(lock); return result;
}
#include "mesh_geometry_replay.inc"
#include "draw_trace_loader.inc"
#include "draw_filter_loader.inc"
#include "retained_cpu_detach.inc"
#include "geometry_pointer_recover.inc"
#include "private_alpha_loader.inc"
#include "slot_override_loader.inc"
#endif
