#if OUTFIT_MESH_EQUIP_TEST
#include "mesh_cpu_shared.h"
#include "mesh_private_packet.h"
#if OUTFIT_COMBO_EXTRA
static int slot_combo_streams_early(pid_t pid);
#if !OUTFIT_COMBO_SPLIT
static int slot_combo_streams_intact(pid_t pid);
#endif
#endif
extern const uint8_t mesh_cpu_blob_start[],mesh_cpu_blob_end[];
#if OUTFIT_MESH_REGISTER_TEST
/* Native package registration with zero shader-key rows and six unstreamed
 * meshes. The established owned material is reused, not registered again. */
static int mesh_geometry_register(pid_t pid,uint64_t base,const struct resource_trace_session *session,
                                  const struct resource_pool_memory *pool,uint64_t mesh_address,uint64_t state_address,
                                  const struct mesh_cpu_state *group_rpc) {
    uint64_t fx=0,ids=0;uint8_t bank=0;uint32_t before=0,after=0;uint16_t tail[6];
    const uint64_t root=pool->root;
    if (rd(pid,pool->address+MATERIAL_FIXTURE_OFFSET+0x28,&fx,8) || rd(pid,fx+0x1c,&bank,1) || bank>3) return 1;
    const uint64_t bank_address=root+0x750+(uint64_t)bank*32;
    if (rd(pid,bank_address,&ids,8) || rd(pid,bank_address+0x18,&before,4) || before<6 || before>65535 ||
        rd(pid,ids+(uint64_t)(before-6)*2,tail,sizeof(tail))) return 1;
    printf("GEOMETRY mesh-bank preflight bank=%u free=%u next=%#x,%#x,%#x,%#x,%#x,%#x\n",
        (unsigned)bank,before,tail[5],tail[4],tail[3],tail[2],tail[1],tail[0]);fflush(stdout);
    for (unsigned i=0;i<6;i++) {
        if (tail[i]==0xffff) return 1;
        for (unsigned k=0;k<i;k++) if (tail[i]==tail[k]) return 1;
    }
    uint8_t package[0xb0]={0};const uint64_t package_address=state_address+0x100;
    mesh_private_pointer(package,0x48,package_address+0x80);
    const uint32_t count=6;memcpy(package+0x50,&count,4);
    for (unsigned i=0;i<6;i++) mesh_private_pointer(package,0x80+i*8,mesh_address+(uint64_t)i*512);
    struct mesh_cpu_state rpc=*group_rpc;rpc.function=base+0x15b2bf0;rpc.output=root;rpc.manager=package_address;rpc.binding=0;
    char path[192];snprintf(path,sizeof(path),"/data/yotei-outfit/mesh-registration-%lx.bin",(unsigned long)(mesh_address-pool->address));
    const uint64_t plan[]={UINT64_C(0x314745524d4f5959),(uint64_t)pid,session->sec,session->usec,pool->address,
        mesh_address,package_address,bank_address,before};
    const int fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0666);if (fd<0) return 1;
    const int failed=write(fd,plan,sizeof(plan))!=(ssize_t)sizeof(plan) || fsync(fd);close(fd);if (failed) return 1;
    if (wr(pid,package_address,package,sizeof(package)) || wr(pid,state_address,&rpc,sizeof(rpc))) return 1;
    actor_log(pid,"mesh-registration",before,"independent-handle-request");
    const uint32_t command=1;
    if (wr(pid,state_address+offsetof(struct mesh_cpu_state,request),&command,4)) return 1;
    for (unsigned poll=0;poll<1000;poll++) {
        if (resource_trace_identity(pid,session)) { actor_log(pid,"mesh-registration",poll,"process-died-awaiting-ack");return 1; }
        if (rd(pid,state_address,&rpc,sizeof(rpc))) return 1;
        if (!rpc.request) break;
        if (poll==999) { actor_log(pid,"mesh-registration",rpc.status,"timeout");return 1; }
        usleep(5000);
    }
    if (rpc.request || rpc.status!=2 || rd(pid,bank_address+0x18,&after,4) || after!=before-6) return 1;
    uint16_t handles[6];
    for (unsigned i=0;i<6;i++) {
        if (rd(pid,mesh_address+(uint64_t)i*512+0x48,&handles[i],2) || handles[i]!=tail[5-i]) return 1;
    }
    const int saved=open(path,O_WRONLY|O_APPEND);
    if (saved<0) return 1;
    const int save_failed=write(saved,handles,sizeof(handles))!=(ssize_t)sizeof(handles) || fsync(saved);close(saved);
    if (save_failed || wr(pid,state_address,group_rpc,sizeof(*group_rpc))) return 1;
    printf("GEOMETRY six independent mesh handles verified bank=%u free=%u->%u handles=%#x,%#x,%#x,%#x,%#x,%#x\n",
        (unsigned)bank,before,after,handles[0],handles[1],handles[2],handles[3],handles[4],handles[5]);fflush(stdout);
    actor_log(pid,"mesh-registration",6,"independent-handles-verified");return 0;
}
#endif
struct mesh_geometry_journal {
    uint64_t magic,pid,sec,usec,address,hero,entries,local,toggles,original[6],replacement[6];
    uint32_t model_active,group_flag;
};
static int mesh_geometry_group(pid_t pid,const struct resource_trace_session *session,
                               struct mesh_cpu_state *rpc,uint64_t state_address,uint64_t local,unsigned wanted) {
    uint64_t word=0,hero=0,current_local=0;
    if (resource_trace_identity(pid,session) || rd(pid,0x57c4308,&hero,8) || hero!=rpc->output ||
        rd(pid,hero+0x520,&current_local,8) || current_local!=local ||
        rd(pid,state_address,rpc,sizeof(*rpc)) || rpc->request || rd(pid,local+40,&word,8)) return 1;
    if (((word>>1)&1)==wanted) return 0;
    const uint32_t command=1;
    if (wr(pid,state_address+offsetof(struct mesh_cpu_state,request),&command,4)) return 1;
    actor_log(pid,"geometry-group",wanted,"native-toggle-published");
    for (unsigned i=0;i<1000;i++) {
        if (resource_trace_identity(pid,session)) { actor_log(pid,"geometry-group",wanted,"process-died-awaiting-ack");return 1; }
        if (rd(pid,state_address,rpc,sizeof(*rpc))) return 1;
        if (!rpc->request) {
            if (rpc->status!=2 || rd(pid,local+40,&word,8) || ((word>>1)&1)!=wanted) return 1;
            actor_log(pid,"geometry-group",wanted,"native-toggle-acked");return 0;
        }
        usleep(5000);
    }
    actor_log(pid,"geometry-group",rpc->status,"timeout");return 1;
}
static int mesh_geometry_swap(pid_t pid,const struct resource_trace_session *session,
                              const struct mesh_geometry_journal *j,int restoring) {
    const int lock=open("/data/yotei-outfit/torso.lock",O_CREAT|O_RDWR,0666);
    if (lock<0) return 1;
    if (({int _r=1;for(int _i=0;_i<60 && (_r=flock(lock,LOCK_EX|LOCK_NB));_i++) usleep(50000);_r;})) { close(lock);return 1; }
    int result=1,paused=0,uncertain=0,status=0;uint64_t sec,usec;
    if (resource_trace_identity(pid,session) || kill(pid,SIGSTOP)) goto done;
    paused=1;alarm(3);
    for (unsigned i=0;i<50;i++) {
        if (torso_identity(pid,&sec,&usec,&status) || sec!=j->sec || usec!=j->usec || torso_alarm) goto done;
        if (status==4) break;usleep(10000);
    }
    if (status!=4) goto done;
    struct outfit_control control;struct resource_trace trace;uint64_t hero=0,manager=0,entries=0;
    if (rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control)) || control.busy || control.command ||
        control.model_hero!=j->hero || control.toggles!=j->toggles || control.model_active!=(restoring?0u:j->model_active) ||
        rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace)) || trace.busy || rd(pid,0x57c4308,&hero,8) || hero!=j->hero ||
        rd(pid,hero+0x2d8,&manager,8) || rd(pid,manager+0x70,&entries,8) || entries!=j->entries) goto done;
    for (unsigned i=0;i<6;i++) {
        uint64_t current=0;if (rd(pid,j->entries+(uint64_t)(4282+i)*32,&current,8) ||
            current!=(restoring?j->replacement[i]:j->original[i])) goto done;
    }
    uint32_t inactive=0;struct torso_span spans[7];uint8_t scratch[8];
    for (unsigned i=0;i<6;i++) spans[i]=(struct torso_span){j->entries+(uint64_t)(4282+i)*32,8,
        (const uint8_t *)&j->original[i],(const uint8_t *)&j->replacement[i]};
    spans[6]=(struct torso_span){OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,model_active),4,
        (const uint8_t *)&j->model_active,(const uint8_t *)&inactive};
    const int transfer=torso_transfer(spans,7,restoring,torso_io_read,torso_io_write,&pid,scratch,sizeof(scratch));
    if (transfer) { uncertain=transfer==3;actor_log(pid,"geometry-transfer",transfer,"failed");goto done; }
    result=0;
done:
    alarm(0);
    if (paused && !uncertain && !resource_trace_identity(pid,session)) (void)kill(pid,SIGCONT);
    if (uncertain) { mesh_geometry_stopped=1;puts("GEOMETRY rollback uncertain; title left stopped and journals retained"); }
    close(lock);return result;
}
static int mesh_geometry_fixture_test(pid_t pid,uint64_t base,const struct resource_trace_session *session,
                                     const struct resource_pool_memory *pool,const struct actor_binding_state *actor) {
    uint8_t packet[MESH_PRIVATE_BYTES],relative[MESH_PRIVATE_BYTES],check[4096];
    uint8_t code[MESH_CPU_CODE_BYTES]={0},old[MESH_CPU_CODE_BYTES];
    struct mesh_geometry_journal j={0};struct mesh_cpu_state rpc={0};struct resource_pool_memory current_pool;
    struct outfit_control control;int result=1,linked=0,swapped=0,journal=-1;const char *stage="geometry preflight";
#if OUTFIT_ALPHA_BIND_TEST
    int alpha_linked=0;
#if OUTFIT_SLOT_OVERRIDE_TEST
    int slot_linked=0;
#endif
#endif
#if OUTFIT_MESH_DRAW_FILTER
    int filter_installed=0;
#endif
    const uint64_t state_address=pool->address+MESH_CPU_STATE_OFFSET;
    uint64_t mesh_offset=MESH_PRIVATE_OFFSET;
    struct mesh_geometry_journal previous_snapshot={0};
    if (REQUEST_MODE==38) {
        FILE *previous_file=fopen("/data/yotei-outfit/mesh-geometry-session.bin","rb");if (!previous_file) return 1;
        const int valid_previous=fread(&previous_snapshot,1,sizeof(previous_snapshot),previous_file)==sizeof(previous_snapshot) && fgetc(previous_file)==EOF;
        fclose(previous_file);
        if (!valid_previous || previous_snapshot.magic!=UINT64_C(0x314f45474f595959) || previous_snapshot.pid!=(uint64_t)pid ||
            previous_snapshot.sec!=session->sec || previous_snapshot.usec!=session->usec || previous_snapshot.address!=pool->address ||
            previous_snapshot.replacement[0]<pool->address+MESH_PRIVATE_OFFSET) return 1;
        const uint64_t previous_offset=previous_snapshot.replacement[0]-pool->address;
        if ((previous_offset&0xfff) || previous_offset>0x7ee000 || (previous_offset!=MESH_PRIVATE_OFFSET && previous_offset<0x704000)) return 1;
        for (unsigned i=0;i<6;i++) if (previous_snapshot.replacement[i]!=pool->address+previous_offset+(uint64_t)i*512) return 1;
        mesh_offset=previous_offset<0x704000?0x704000:previous_offset+0x1000;
        if (mesh_offset+MESH_PRIVATE_BYTES>0x7f0000) return 1;
    }
    /* Fresh process: donor header bytes (+0x18 flags, +0x48 handles) differ
     * per launch, so mode 36 also builds a refreshed shadow generation. */
    if (REQUEST_MODE==36) mesh_offset=0x704000;
    const uint64_t mesh_address=pool->address+mesh_offset;
    uint32_t native_event=0;
    if (!actor->bound || !garment_upload_owned(pid,session,pool->address) ||
        rd(pid,RESOURCE_POOL_STATE,&current_pool,sizeof(current_pool)) || current_pool.get_tid!=ACTOR_BINDING_CODE) { puts("GEOMETRY preflight: ownership/pool");return 1; }
    if (rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control)) || control.magic!=OUTFIT_CONTROL_MAGIC || control.base!=base ||
        control.model_hero!=actor->hero || control.model_mesh!=actor->mesh_set || control.model_count>32 || control.command ||
        control.model_active>1) { printf("GEOMETRY preflight: control hero=%#lx/%#lx mesh=%#lx/%#lx command=%u active=%u\n",
        (unsigned long)control.model_hero,(unsigned long)actor->hero,(unsigned long)control.model_mesh,(unsigned long)actor->mesh_set,
        (unsigned)control.command,(unsigned)control.model_active);return 1; }
    if (rd(pid,base+0x50927c0,&native_event,4) || native_event) { printf("GEOMETRY preflight: native event %u\n",native_event);return 1; }
#if OUTFIT_COMBO_EXTRA
    /* Large outfits: streams + physics go into the spa clothing group's streamed geometry
     * block (game memory). The game maps it while the spa look is on; every native draw
     * from it is excluded by the draw filter, and it is unmapped by the game on spa off. */
    {   struct outfit_control model={0}; struct donor_arena arena;
        /* the arena streams in once the group is shown (outfit.txt show=321); wait up to 5 s */
        for (unsigned w=0;w<50;w++) {
            if (!model_configure(pid,base,&model,0) && !donor_arena_find(pid,&model,DONOR_GROUP,&arena) &&
                kernel_get_vmem_protection(pid,(intptr_t)(arena.lo&~UINT64_C(0x3fff)),0x4000)!=-1 &&
                kernel_get_vmem_protection(pid,(intptr_t)((arena.hi-1)&~UINT64_C(0x3fff)),0x4000)!=-1) break;
            usleep(100000);
        }
        if (model_configure(pid,base,&model,0) || donor_arena_find(pid,&model,DONOR_GROUP,&arena) ||
            arena.hi-arena.lo<UINT64_C(0x2d0000) || (arena.lo&0xffff) || donor_guard_arm(pid,&model,&arena)) { puts("GEOMETRY preflight: donor arena unavailable");return 1; }
        mesh_private_extra_base=arena.lo;mesh_private_extra_bytes=(arena.hi-arena.lo)&~UINT64_C(0xfff);
        printf("GEOMETRY donor arena %#lx bytes %#lx (group %u, %u meshes)\n",(unsigned long)mesh_private_extra_base,
            (unsigned long)mesh_private_extra_bytes,DONOR_GROUP,arena.meshes);
        if (slot_combo_streams_early(pid)) { puts("GEOMETRY preflight: early donor-arena stream write failed");return 1; }
    }
#endif
    FILE *input=fopen("/data/yotei-outfit/native-private-mesh.bin","rb");if (!input) return 1;
    const int valid=fread(relative,1,sizeof(relative),input)==sizeof(relative) && fgetc(input)==EOF;fclose(input);
    memcpy(packet,relative,sizeof(packet));
    if (!valid || mesh_private_prepare(packet,sizeof(packet),pool->address)) { puts("GEOMETRY preflight: private mesh packet");return 1; }
    struct actor_binding_saved saved[6];
    if (actor->matches<6 || rd(pid,actor->saved,saved,sizeof(saved))) return 1;
    for (unsigned i=0;i<6;i++) {
        if (saved[i].index!=4282+i || rd(pid,saved[i].words[0],check,0xd0) || gpu_pool_q(check,0x10)!=actor->source_shader) { printf("GEOMETRY preflight: saved row %u\n",i);return 1; }
        if ((REQUEST_MODE==38 || REQUEST_MODE==36)) {
            /* These borrowed donor header bytes change with streaming/scene
             * generation. Copy the fresh template into NEW unused storage;
             * never patch the previous GPU-visible mesh records in place. */
            memcpy(relative+i*512+0x48,check+0x48,8);
            memcpy(relative+i*512+0x18,check+0x18,8);
            if (mesh_private_shadow_record(packet+i*512,check,pool->address,mesh_offset,i)) return 1;
        }
        for (unsigned b=0;b<0xd0;b++) if (b<0x10 || (b>=0x18 && b<0x20) || (b>=0x48 && b<0x50) ||
            (b>=0x70 && b<0x74) || b>=0x78) if (check[b]!=relative[i*512+b]) { printf("GEOMETRY preflight: donor header lod%u byte %#x %02x!=%02x\n",i,b,check[b],relative[i*512+b]);return 1; }
        j.original[i]=saved[i].words[0];j.replacement[i]=mesh_address+(uint64_t)i*512;
#if OUTFIT_MESH_REGISTER_TEST
        /* Unstreamed/procedural registration branch, covered by native-code
         * tests. Preserve owned GPU buffers instead of resolving donor files. */
        mesh_private_pointer(packet+i*512,0x50,0);
        const uint16_t invalid=0xffff;
        memcpy(packet+i*512+0x48,&invalid,2);memcpy(packet+i*512+0x4a,&invalid,2);
#endif
    }
    uint64_t vtable=0,method=0,word=0;
    if (rd(pid,actor->hero,&vtable,8) || rd(pid,vtable+0x220,&method,8) || method!=base+0x14211b0 ||
        rd(pid,control.model_local+40,&word,8)) return 1;
    j.magic=UINT64_C(0x314f45474f595959);j.pid=pid;j.sec=session->sec;j.usec=session->usec;
    j.address=pool->address;j.hero=actor->hero;j.entries=actor->entries;j.local=control.model_local;
    j.toggles=control.toggles;j.model_active=control.model_active;j.group_flag=(uint32_t)((word>>1)&1);
    const size_t size=(size_t)(mesh_cpu_blob_end-mesh_cpu_blob_start);
    if (!size || size>sizeof(code) || session->size>0x120 || rd(pid,MESH_CPU_CODE,old,sizeof(old))) return 1;
    memcpy(code,mesh_cpu_blob_start,size);unsigned hits=0;
    for (size_t i=0;i+8<=size;i++) if (gpu_pool_q(code,i)==OUTFIT_CONTROL_PLACEHOLDER) {
        /* Ignore the previous RPC's state relocation only; all other bytes and
         * padding must be the exact known component before replacing it. */
        memset(old+i,0,8);memset(code+i,0,8);hits++;
    }
    int empty=1;for (unsigned i=0;i<sizeof(old);i++) if (old[i]) empty=0;
    if (hits!=1 || (!empty && memcmp(code,old,sizeof(code)))) return 1;
    memcpy(code,mesh_cpu_blob_start,size);
    for (size_t i=0;i+8<=size;i++) if (gpu_pool_q(code,i)==OUTFIT_CONTROL_PLACEHOLDER) memcpy(code+i,&state_address,8);
    rpc.magic=MESH_CPU_MAGIC;rpc.get_tid=ACTOR_BINDING_CODE;rpc.expected_tid=current_pool.expected_tid;rpc.address=pool->address;
    rpc.function=method;rpc.output=actor->hero;rpc.manager=321;rpc.binding=0;
    stage="private geometry staging";
    if ((REQUEST_MODE==38 || REQUEST_MODE==36)) {
        if (rd(pid,mesh_address,check,sizeof(packet))) goto done;
        for (unsigned i=0;i<sizeof(packet);i++) if (check[i]) { puts("GEOMETRY replay shadow slot is not empty; refused");goto done; }
        printf("GEOMETRY replay new header generation at=%#lx; previous mesh generations retained\n",(unsigned long)mesh_address);
    }
    if (wr(pid,mesh_address,packet,sizeof(packet)) || rd(pid,mesh_address,check,sizeof(packet)) || memcmp(packet,check,sizeof(packet)) ||
        wr(pid,state_address,&rpc,sizeof(rpc)) || rd(pid,state_address,check,sizeof(rpc)) || memcmp(&rpc,check,sizeof(rpc)) ||
        wr(pid,MESH_CPU_CODE,code,sizeof(code)) || rd(pid,MESH_CPU_CODE,old,sizeof(old)) || memcmp(code,old,sizeof(old))) goto done;
    if (REQUEST_MODE==38) {
        struct mesh_geometry_journal previous;
        FILE *old_journal=fopen("/data/yotei-outfit/mesh-geometry-session.bin","rb");
        if (!old_journal) goto done;
        const int valid_old=fread(&previous,1,sizeof(previous),old_journal)==sizeof(previous) && fgetc(old_journal)==EOF;
        fclose(old_journal);
        if (!valid_old || memcmp(&previous,&previous_snapshot,sizeof(previous))) goto done;
        char archive[192];snprintf(archive,sizeof(archive),"/data/yotei-outfit/mesh-geometry-session.before-replay-%lu.bin",(unsigned long)control.calls);
        if (!access(archive,F_OK) || rename("/data/yotei-outfit/mesh-geometry-session.bin",archive)) goto done;
        actor_log(pid,"geometry-replay",0,"previous-geometry-journal-archived");
    }
    journal=open("/data/yotei-outfit/mesh-geometry-session.bin",O_CREAT|O_EXCL|O_WRONLY,0666);
    if (journal<0 || write(journal,&j,sizeof(j))!=(ssize_t)sizeof(j) || fsync(journal)) goto done;
    close(journal);journal=-1;
    /* A published mesh may be referenced by GPU submissions. Mark the parent
     * journal before publication; generic recovery must not free its backing. */
    FILE *parent=fopen(RESOURCE_TRACE_JOURNAL,"r+b");if (!parent) goto done;
    struct resource_trace_session stored,retained=*session;retained.actor_padding=1;
    int failed=fread(&stored,1,sizeof(stored),parent)!=sizeof(stored) || memcmp(&stored,session,sizeof(stored)) ||
        fseek(parent,0,SEEK_SET) || fwrite(&retained,1,sizeof(retained),parent)!=sizeof(retained) || fflush(parent) || fsync(fileno(parent));
    const int closed=fclose(parent);if (failed || closed) goto done;
    mesh_geometry_published=1;
    const uint64_t client=MESH_CPU_CODE;
    if (wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&client,8)) goto done;
    linked=1;
#if OUTFIT_MESH_REGISTER_TEST
    stage="independent mesh registration";
    if (mesh_geometry_register(pid,base,session,pool,mesh_address,state_address,&rpc)) goto done;
#endif
    stage="resident private mesh metadata verification";
    for (unsigned i=0;i<6;i++) {
        uint64_t flags=0;uint32_t indices=0;
        if (rd(pid,mesh_address+(uint64_t)i*512+0x18,&flags,8) || rd(pid,mesh_address+(uint64_t)i*512+0x74,&indices,4) ||
            !mesh_private_indices_ok(indices) || (flags&MESH_PRIVATE_UNRESIDENT) || (flags&0xffffff)!=indices/3) goto done;
        if (!i) { printf("GEOMETRY six private meshes resident: bit46 cleared, triangle count=%u\n",indices/3);fflush(stdout); }
    }
    stage="geometry pointer publication";
    if (mesh_geometry_swap(pid,session,&j,0)) goto done;
    swapped=1;actor_log(pid,"geometry",6,"mesh-pointers-published");
    { /* Tell the resident watcher not to auto-restore the chest preset while
       * the garment temporarily clears model_active. */
      FILE *marker=fopen(OUTFIT_GARMENT_ACTIVE,"w");if (marker) { fprintf(marker,"%d\n",(int)pid);fclose(marker); } }
    stage="native group activation";
    if (mesh_geometry_group(pid,session,&rpc,state_address,j.local,0)) goto done;
#if OUTFIT_MESH_DRAW_FILTER
    stage="remaining native donor draw exclusion";
    if (mesh_draw_filter_begin(pid,base,session,pool,actor)) goto done;
    filter_installed=1;
#endif
#if OUTFIT_ALPHA_BIND_TEST
    /* Bind only after owned geometry/group setup; restore before teardown. */
    stage="imported alpha staging/binding";
    if (private_alpha_begin(pid,base,session,pool,actor)) goto done;
    alpha_linked=1;
#endif
#if OUTFIT_MESH_DRAW_TRACE
    stage="imported draw-key observation";
    if (mesh_geometry_trace_window(pid,base,session,pool,actor)) goto done;
#endif
#if OUTFIT_SLOT_OVERRIDE_TEST
    stage="material slot variants";
    if (slot_prepare(pid,session,pool,actor)) goto done;
    slot_linked=1;
#if OUTFIT_SLOT_EQUIP
    /* Persistent equip: apply the single verified look and hold until an
     * unequip request, a native appearance/cutscene event (restore while the
     * hero is still valid), a hero change or process exit. */
    if (slot_apply(pid,session,0)) goto done;
    /* Do not clear equip.stop here: an unequip requested while this equip was
     * still starting must take effect (the manager clears stale ones first). */
    printf("EQUIP %s active; create %s to unequip\n",slot_variant_name(0),OUTFIT_EQUIP_STOP);fflush(stdout);
    actor_log(pid,"equip",1,"equipped");
#if OUTFIT_SLOT_COMBO && OUTFIT_SLOT_PHYSICS
    const int physics=!slot_phys_init();
    if (physics && OUTFIT_PHYS_FLIP) slot_phys_records_set(j.replacement);
    if (physics) slot_phys_body_start(pid,base);
    printf("EQUIP physics %s\n",physics?"running (skirt + cups springs)":"unavailable");fflush(stdout);
    unsigned phys_errors=0;
#endif
#if OUTFIT_COMBO_EXTRA
    unsigned watchdog_ticks=0;
#endif
    stage="garment active watch";
    for (;;) {
        /* A gear/LOD refresh can hide group 321, replace the six mesh slots or
         * refresh the renderer bindings without raising the native appearance
         * event. Keep the garment published; otherwise exit cleanly and let the
         * manager start a fresh equip pass. */
        uint32_t native_now=0; const int native_read=rd(pid,base+0x50927c0,&native_now,4);
#if OUTFIT_COMBO_EXTRA
        if (!donor_guard_ok(pid)) {
            printf("EQUIP donor arena lost (reason %u); re-applying\n",(unsigned)donor_guard_reason());fflush(stdout);break; }
        if (++watchdog_ticks%10==0) {
#if !OUTFIT_COMBO_SPLIT
            if (!slot_combo_streams_intact(pid)) { puts("EQUIP donor arena stream bytes were overwritten; re-applying");fflush(stdout);break; }
#endif
            if (!donor_guard_records_live(pid)) { puts("EQUIP donor arena mesh records moved; re-applying");fflush(stdout);break; }
        }
#endif
        if (!native_read && !native_now) {
            uint64_t group_word=0;
            if (rd(pid,j.local+40,&group_word,8)) { puts("EQUIP garment group state unreadable; re-applying");fflush(stdout);break; }
            if ((group_word>>1)&1) {
                puts("EQUIP garment group was hidden by the game; showing it again");fflush(stdout);
                if (mesh_geometry_group(pid,session,&rpc,state_address,j.local,0)) {
                    puts("EQUIP garment group could not be shown again; re-applying");fflush(stdout);break; }
            }
            int entries_changed=0;
            for (unsigned i=0;i<6;i++) { uint64_t cur=0;
                if (rd(pid,j.entries+(uint64_t)(4282+i)*32,&cur,8) || cur!=j.replacement[i]) { entries_changed=1; break; } }
            if (entries_changed) { puts("EQUIP garment slot table changed by the game; re-applying");fflush(stdout);break; }
            if (actor_binding_lost(pid,actor)) { puts("EQUIP actor shader bindings changed by the game; re-applying");fflush(stdout);break; }
        }
#if OUTFIT_SLOT_COMBO && OUTFIT_SLOT_PHYSICS
        if (physics && phys_errors<50) {
            struct timespec t0,t1;clock_gettime(CLOCK_MONOTONIC,&t0);
            for (unsigned tick=0;tick<6;tick++) {
                clock_gettime(CLOCK_MONOTONIC,&t1);
                static struct timespec last;const float dt=last.tv_sec?(float)(t1.tv_sec-last.tv_sec)+(float)(t1.tv_nsec-last.tv_nsec)*1e-9f:0.016f;last=t1;
                if (slot_phys_tick_current(pid,j.hero,dt)) phys_errors++;
                usleep(16000);
            }
        } else usleep(100000);
#else
        usleep(100000);
#endif
        if (torso_alarm) { puts("EQUIP interrupted; restoring");break; }
        if (resource_trace_identity(pid,session)) { actor_log(pid,"equip",0,"process-exited");goto done; }
        uint64_t hero=0;if (rd(pid,base+OUTFIT_HERO_GLOBAL,&hero,8) || hero!=j.hero) {
#if OUTFIT_SLOT_COMBO && OUTFIT_SLOT_PHYSICS
            (void)slot_phys_rest_current(pid);
#endif
            puts("EQUIP hero changed; restoring what remains");goto done; }
        /* Cutscenes raise the native appearance event for their whole length.
         * Keep the garment unless the game actually takes over: it rewrites our
         * six mesh slots, or it puts the clothes groups back (armour). */
        uint32_t event=0;if (!rd(pid,base+0x50927c0,&event,4) && event) {
            static int announced;if (!announced) { puts("EQUIP appearance event (cutscene): garment kept while the game leaves it alone");fflush(stdout);announced=1; }
            int replaced=0;
            for (unsigned i=0;i<6;i++) { uint64_t cur=0;
                if (rd(pid,j.entries+(uint64_t)(4282+i)*32,&cur,8) || cur!=j.replacement[i]) replaced=1; }
            if (replaced) { puts("EQUIP garment slots replaced by the game during the event; leaving them");goto done; }
            struct outfit_control live;unsigned reverted=0;
            if (!rd(pid,OUTFIT_CONTROL_STATE,&live,sizeof(live)) && live.model_count<=OUTFIT_MODEL_GROUP_MAX)
                for (unsigned i=0;i<live.model_count;i++) { uint64_t word=0;const unsigned idx=live.model_target[i].index;
                    if (!rd(pid,live.model_local+(uint64_t)(idx/64)*8,&word,8) && ((word>>(idx%64))&1)!=live.model_target[i].spa) reverted++; }
            if (reverted) { printf("EQUIP the game restored %u clothes groups; unequipping\n",reverted);break; }
        }
        if (!access(OUTFIT_EQUIP_STOP,F_OK)) { (void)unlink(OUTFIT_EQUIP_STOP);puts("EQUIP unequip requested");break; }
        { uint32_t preset=0;
          /* model_active is cleared by our own geometry swap; the spa toggle's
           * 'active' flag is what a cutscene/clothes restore turns off. */
          if (!rd(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,active),&preset,4) && !preset) {
              puts("EQUIP appearance preset turned off (clothes restored); unequipping");break; } }
    }
#else
    for (size_t v=0;v<slot_variant_count();v++) {
        if (slot_apply(pid,session,v)) goto done;
        printf("SLOT VARIANT %zu %s active; %u-second hold\n",v,slot_variant_name(v),(unsigned)OUTFIT_SLOT_VARIANT_SECONDS);fflush(stdout);
        for (unsigned i=0;i<(unsigned)OUTFIT_SLOT_VARIANT_SECONDS*10 && !torso_alarm;i++) {
            usleep(100000);
            if (resource_trace_identity(pid,session)) goto done;
            uint64_t hero=0;if (rd(pid,base+OUTFIT_HERO_GLOBAL,&hero,8) || hero!=j.hero) goto done;
        }
    }
#endif
#if OUTFIT_SLOT_COMBO && OUTFIT_SLOT_PHYSICS
    (void)slot_phys_rest_current(pid);
#endif
    if (slot_restore(pid,session)) goto done;
    slot_linked=0;puts("SLOT original texture pointers restored");fflush(stdout);
#endif
    stage="geometry preview hold";
    printf("GEOMETRY imported breastplate preview active: six LOD slots, 1659 vertices, 2931 triangles; %u-second hold\n",
        (unsigned)OUTFIT_MESH_PREVIEW_SECONDS);fflush(stdout);
    actor_log(pid,"geometry-preview",OUTFIT_MESH_PREVIEW_SECONDS,"hold-begin");
    for (unsigned i=0;i<(unsigned)OUTFIT_MESH_PREVIEW_SECONDS*10 && !torso_alarm;i++) {
        usleep(100000);
        if (resource_trace_identity(pid,session)) { actor_log(pid,"geometry-preview",i,"process-died-during-hold");goto done; }
        uint64_t hero=0;if (rd(pid,base+OUTFIT_HERO_GLOBAL,&hero,8) || hero!=j.hero) goto done;
    }
    stage="native group restoration";
#if OUTFIT_ALPHA_BIND_TEST
    stage="original alpha pointer restoration";
    if (private_alpha_end(pid,session)) goto done;
    alpha_linked=0;
    stage="native group restoration";
#endif
#if OUTFIT_MESH_DRAW_FILTER
    if (mesh_draw_filter_end(pid,base,session)) goto done;
    filter_installed=0;
#endif
    if (mesh_geometry_group(pid,session,&rpc,state_address,j.local,j.group_flag)) goto done;
    stage="original mesh pointer restoration";
    if (mesh_geometry_swap(pid,session,&j,1)) goto done;
    swapped=0;actor_log(pid,"geometry",6,"mesh-pointers-restored");(void)unlink(OUTFIT_GARMENT_ACTIVE);
    puts("GEOMETRY original mesh pointers/group/controller state restored; backing retained pending GPU retirement");result=0;
done:
#if OUTFIT_SLOT_OVERRIDE_TEST
    if (slot_linked && !mesh_geometry_stopped && slot_restore(pid,session))
        puts("SLOT pointer restoration incomplete");
#endif
#if OUTFIT_ALPHA_BIND_TEST
    if (alpha_linked && !mesh_geometry_stopped && !resource_trace_identity(pid,session) && private_alpha_end(pid,session))
        puts("ALPHA pointer restoration incomplete; retained bind journal requires inspection");
#endif
#if OUTFIT_MESH_DRAW_FILTER
    if (filter_installed && !mesh_geometry_stopped && !resource_trace_identity(pid,session) &&
        mesh_draw_filter_end(pid,base,session)) mesh_geometry_stopped=1;
#endif
    if (result && swapped && !mesh_geometry_stopped && !resource_trace_identity(pid,session)) {
        if (!mesh_geometry_group(pid,session,&rpc,state_address,j.local,j.group_flag) && !mesh_geometry_swap(pid,session,&j,1)) { swapped=0;(void)unlink(OUTFIT_GARMENT_ACTIVE); }
    }
    if (linked && !resource_trace_identity(pid,session)) {
        const uint64_t actor_client=ACTOR_BINDING_CODE;
        if (wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&actor_client,8)) result=1;
    }
    if (journal>=0) close(journal);
    if (result) printf("GEOMETRY preview incomplete stage=%s; journals/backing retained\n",stage);
    return result;
}
#endif
