#if REQUEST_MODE==38
/* Reuse the retained allocation/material. No allocation, registration, upload,
 * unregister or release request exists on this path. A fresh header generation
 * is placed only in verified-empty backing; prior GPU-visible records and all
 * texture/vertex/index streams are preserved. */
#if OUTFIT_SLOT_EQUIP
/* The imported top is fitted to chest preset 2: step the resident watcher's
 * chest cycle (one queued request at a time) until preset 2 is active. */
static int equip_chest_preset(pid_t pid,uint32_t wanted) {
    for (unsigned step=0;step<3;step++) {
        struct outfit_control s;
        if (rd(pid,OUTFIT_CONTROL_STATE,&s,sizeof(s)) || s.magic!=OUTFIT_CONTROL_MAGIC) return 1;
        if (s.torso_active==wanted && s.torso_request==s.torso_ack) { if (step) printf("EQUIP chest preset %u active\n",wanted);return 0; }
        if (!s.torso_enabled) { puts("EQUIP chest presets unavailable (watcher packages missing)");return 1; }
        if (s.torso_request==s.torso_ack) {
            const uint32_t next=s.torso_request+1;
            if (wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,torso_request),&next,4)) return 1;
        }
        for (unsigned i=0;i<80;i++) {
            usleep(100000);
            if (rd(pid,OUTFIT_CONTROL_STATE,&s,sizeof(s))) return 1;
            if (s.torso_request==s.torso_ack && s.torso_status!=1) break;
        }
        printf("EQUIP chest step %u -> preset %u (status %u)\n",step+1,s.torso_active,s.torso_status);fflush(stdout);
    }
    struct outfit_control s;
    return rd(pid,OUTFIT_CONTROL_STATE,&s,sizeof(s)) || s.torso_active!=wanted;
}
#endif
static int mesh_geometry_replay_main(pid_t pid,uint64_t base) {
    (void)resource_trace_main;
#if !OUTFIT_MESH_EQUIP_TEST
    (void)pid;(void)base;puts("GEOMETRY replay requires OUTFIT_MESH_EQUIP_TEST=1");return 1;
#else
    const int lock=open("/data/yotei-outfit/resource-trace.lock",O_CREAT|O_RDWR,0666);
    if (lock<0) return 1;
    if (flock(lock,LOCK_EX|LOCK_NB)) { close(lock);return 1; }
    int result=1,installed=0;const char *stage="retained-session preflight";
    struct resource_trace_session session;struct resource_pool_memory pool;
    struct actor_binding_state actor;struct outfit_control control,model={0};struct resource_trace trace;
    FILE *journal=fopen(RESOURCE_TRACE_JOURNAL,"rb");if (!journal) goto done;
    const int valid=fread(&session,1,sizeof(session),journal)==sizeof(session) && fgetc(journal)==EOF;fclose(journal);
    if (!valid || session.actor_padding!=1 || resource_trace_identity(pid,&session)) goto done;
    uint8_t expected[0x9c0],observed[0x9c0];size_t size=resource_trace_prepare(expected);
    if (!size || size!=session.size || code_hash(expected,size)!=session.hash ||
        rd(pid,RESOURCE_TRACE_CODE,observed,size) || memcmp(expected,observed,size)) goto done;
    size=resource_pool_prepare(expected);
    if (!size || size!=session.pool_size || code_hash(expected,size)!=session.pool_hash ||
        rd(pid,RESOURCE_POOL_CODE,observed,size) || memcmp(expected,observed,size)) goto done;
    size=actor_binding_prepare(expected);
    if (!size || size!=session.actor_size || code_hash(expected,size)!=session.actor_hash ||
        rd(pid,ACTOR_BINDING_CODE,observed,size) || memcmp(expected,observed,size) ||
        rd(pid,ACTOR_BINDING_STATE,&actor,sizeof(actor)) || actor.magic!=ACTOR_BINDING_MAGIC || actor.request || actor.bound ||
        rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool)) || pool.magic!=RESOURCE_POOL_MAGIC || pool.request || pool.status!=2 ||
        pool.owned_pages!=64 || pool.mapped_pages!=64 || !pool.address || !pool.material.registered ||
        rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace)) || trace.magic!=RESOURCE_TRACE_MAGIC || trace.busy ||
        trace.sync_fn!=base+RESOURCE_TRACE_SYNC || trace.get_tid!=RESOURCE_POOL_CODE || trace.expected_root!=pool.root ||
        rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control)) || control.magic!=OUTFIT_CONTROL_MAGIC || control.base!=base ||
        control.command || pool.get_tid!=control.get_tid || pool.expected_tid!=control.allowed_tid ||
        model_configure(pid,base,&model,0) || control.model_hero!=model.model_hero || control.model_mesh!=model.model_mesh) {
        printf("GEOMETRY replay preflight detail: actor magic=%d request=%u bound=%u pool status=%u request=%u pages=%u/%u registered=%u "
               "trace busy=%u control command=%u hero control=%#lx live=%#lx mesh control=%#lx live=%#lx\n",
               actor.magic==ACTOR_BINDING_MAGIC,(unsigned)actor.request,(unsigned)actor.bound,(unsigned)pool.status,(unsigned)pool.request,
               (unsigned)pool.owned_pages,(unsigned)pool.mapped_pages,(unsigned)pool.material.registered,(unsigned)trace.busy,(unsigned)control.command,
               (unsigned long)control.model_hero,(unsigned long)model.model_hero,(unsigned long)control.model_mesh,(unsigned long)model.model_mesh);
        printf("GEOMETRY replay preflight detail2: sync=%d get_tid=%d root=%d control magic=%d base=%d pool.get_tid=%#lx control.get_tid=%#lx expected=%#lx allowed=%#lx model_configure=%d\n",
               trace.sync_fn==base+RESOURCE_TRACE_SYNC,trace.get_tid==RESOURCE_POOL_CODE,trace.expected_root==pool.root,
               control.magic==OUTFIT_CONTROL_MAGIC,control.base==base,(unsigned long)pool.get_tid,(unsigned long)control.get_tid,
               (unsigned long)pool.expected_tid,(unsigned long)control.allowed_tid,model_configure(pid,base,&model,0));
        goto done;
    }
#if OUTFIT_SLOT_EQUIP
    if (!control.active) { puts("EQUIP refused: the naked appearance preset is off (press R3 + D-pad Right first)");goto done; }
    /* With body physics the size-2 chest is drawn from private buffers and the
     * game's own torso stays at preset 0; otherwise patch the game to preset 2. */
    { const uint32_t wanted=(OUTFIT_SLOT_COMBO && OUTFIT_SLOT_PHYSICS && OUTFIT_PHYS_BODY)?0u:2u;
      if (equip_chest_preset(pid,wanted)) printf("EQUIP chest preset %u could not be selected; continuing\n",wanted); }
#endif
    /* Resolve/stage actor pointers only AFTER the user-facing countdown. A
     * scene/gear change during that wait must not leave a stale actor staged. */
    const uint64_t retained_address=pool.address;const uint32_t retained_handle=pool.material.handle;
#ifndef OUTFIT_EQUIP_COUNTDOWN
#define OUTFIT_EQUIP_COUNTDOWN 10
#endif
    printf("GEOMETRY replay reuses mapping=%#lx material=%#x; preview starts in %d seconds; actor will be resolved afterward\n",
        (unsigned long)pool.address,pool.material.handle,OUTFIT_EQUIP_COUNTDOWN);fflush(stdout);
    if (OUTFIT_EQUIP_COUNTDOWN) sleep(OUTFIT_EQUIP_COUNTDOWN);
    stage="post-countdown actor preflight";
    {
        const int bad_identity=resource_trace_identity(pid,&session);
        const int bad_actor_rd=rd(pid,ACTOR_BINDING_STATE,&actor,sizeof(actor));
        const int bad_control_rd=rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control));
        const int bad_pool_rd=rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool));
        const int bad_model=model_configure(pid,base,&model,0);
        if (bad_identity || bad_actor_rd || actor.magic!=ACTOR_BINDING_MAGIC || actor.request || actor.bound ||
            bad_control_rd || control.magic!=OUTFIT_CONTROL_MAGIC || control.base!=base || control.command ||
            bad_pool_rd || pool.magic!=RESOURCE_POOL_MAGIC || pool.request ||
            pool.owned_pages!=64 || pool.mapped_pages!=64 || pool.address!=retained_address || !pool.material.registered ||
            pool.material.handle!=retained_handle || pool.get_tid!=control.get_tid || pool.expected_tid!=control.allowed_tid ||
            bad_model || control.model_hero!=model.model_hero || control.model_mesh!=model.model_mesh) {
            printf("GEOMETRY replay post-countdown detail: identity=%d actor_rd=%d actor(magic=%d req=%u bound=%u) control_rd=%d control(magic=%d base=%d cmd=%u hero=%#lx mesh=%#lx get_tid=%#lx allowed=%#lx) pool_rd=%d pool(magic=%d req=%u pages=%u/%u addr=%#lx was=%#lx reg=%u handle=%#x was=%#x get_tid=%#lx exp_tid=%#lx) model=%d live(hero=%#lx mesh=%#lx)\n",
                bad_identity,bad_actor_rd,actor.magic==ACTOR_BINDING_MAGIC,(unsigned)actor.request,(unsigned)actor.bound,
                bad_control_rd,control.magic==OUTFIT_CONTROL_MAGIC,control.base==base,(unsigned)control.command,
                (unsigned long)control.model_hero,(unsigned long)control.model_mesh,(unsigned long)control.get_tid,(unsigned long)control.allowed_tid,
                bad_pool_rd,pool.magic==RESOURCE_POOL_MAGIC,(unsigned)pool.request,(unsigned)pool.owned_pages,(unsigned)pool.mapped_pages,
                (unsigned long)pool.address,(unsigned long)retained_address,pool.material.registered,pool.material.handle,(unsigned)retained_handle,
                (unsigned long)pool.get_tid,(unsigned long)pool.expected_tid,bad_model,(unsigned long)model.model_hero,(unsigned long)model.model_mesh);
            fflush(stdout);goto done;
        }
    }
    /* Native gear/scene changes can replace the hero within the same process.
     * Retarget only CPU bookkeeping and fresh actor baselines; retain GPU bytes. */
    uint64_t meshes=0,source_mesh=0,shader=0,fx=0,private_fx=0,table=0,slot[2]={0,0};uint32_t slots=0;
    uint16_t private_handle=0,source_handle=0;
    {
        const int r_meshes=rd(pid,model.model_source+0xc0,&meshes,8);
        const int r_source_mesh=!r_meshes && rd(pid,meshes+(uint64_t)4282*8,&source_mesh,8);
        const int r_shader=!r_source_mesh && rd(pid,source_mesh+0x10,&shader,8);
        const int r_fx=!r_shader && rd(pid,shader+0x28,&fx,8);
        const int r_pfx=!r_fx && rd(pid,pool.address+MATERIAL_FIXTURE_OFFSET+0x28,&private_fx,8);
        const int r_sh=!r_pfx && rd(pid,shader+0x88,&source_handle,2);
        const int r_ph=!r_sh && rd(pid,pool.address+MATERIAL_FIXTURE_OFFSET+0x88,&private_handle,2);
        const int r_slots=!r_ph && rd(pid,pool.root+0x120,&slots,4);
        const int r_table=!r_slots && rd(pid,pool.root+0x118,&table,8);
        int r_slot=0;
        if (!r_table) {
            if (private_handle>=slots) r_slot=1;
            else r_slot=rd(pid,table+(uint64_t)private_handle*16,slot,sizeof(slot));
        }
        const int slot_ok=!r_slot && slot[0]==pool.address+MATERIAL_FIXTURE_OFFSET+0x300 && slot[1]==9;
        /* A respawn/scene reload can rebuild the hero's source material object
         * while keeping the same FX. The owned private shader was cloned from
         * the previous source object and remains valid against that FX, so an
         * equivalent replacement shader can be retargeted instead of refusing
         * forever. */
        int shader_ok=1;
        if (!r_meshes && !r_source_mesh && !r_shader && shader!=pool.material.source_shader) {
            uint8_t shader_header[0xb0]; uint32_t shader_type=0;
            if (rd(pid,shader,shader_header,sizeof(shader_header))) shader_ok=0;
            else {
                memcpy(&shader_type,shader_header+0x10,4);
                if (shader_type!=0x3da || gpu_pool_q(shader_header,0x38)!=9 || gpu_pool_q(shader_header,0x78)!=9 ||
                    gpu_pool_q(shader_header,0x28)!=pool.material.source_fx) shader_ok=0;
            }
        }
        if (r_meshes || r_source_mesh || r_shader || r_fx || r_pfx || r_sh || r_ph || r_slots || r_table || r_slot || !slot_ok ||
            !shader_ok || fx!=pool.material.source_fx || private_fx!=fx ||
            source_handle==0xffff || source_handle==pool.material.handle || private_handle!=pool.material.handle) {
            printf("GEOMETRY replay retarget detail: rd meshes=%d source_mesh=%d shader=%d fx=%d pfx=%d sh=%d ph=%d slots=%d table=%d slot=%d slot_ok=%d shader_ok=%d; "
                   "source_mesh=%#lx shader=%#lx want_shader=%#lx fx=%#lx want_fx=%#lx private_fx=%#lx source_handle=%#x private_handle=%#x want_handle=%#x slots=%u slot0=%#lx slot1=%lu\n",
                   r_meshes,r_source_mesh,r_shader,r_fx,r_pfx,r_sh,r_ph,r_slots,r_table,r_slot,slot_ok,shader_ok,
                   (unsigned long)source_mesh,(unsigned long)shader,(unsigned long)pool.material.source_shader,
                   (unsigned long)fx,(unsigned long)pool.material.source_fx,(unsigned long)private_fx,
                   (unsigned)source_handle,(unsigned)private_handle,(unsigned)pool.material.handle,(unsigned)slots,
                   (unsigned long)slot[0],(unsigned long)slot[1]);
            fflush(stdout);goto done;
        }
        {
            uint64_t old_const=0,new_const=0; uint8_t private_block[16]={0},constant_block[16]={0};
            float pc0=0,pc3=0,c0=0,c3=0;
            int private_const_ok=0,const_ok=0;
            if (!rd(pid,pool.address+MATERIAL_FIXTURE_OFFSET+0x50,&old_const,8) && old_const &&
                !rd(pid,old_const,private_block,sizeof(private_block))) {
                memcpy(&pc0,private_block,4); memcpy(&pc3,private_block+12,4);
                if (pc0==15.0f && pc3==15.0f) private_const_ok=1;
            }
            if (shader!=pool.material.source_shader || !private_const_ok) {
                if (!rd(pid,shader+0x50,&new_const,8) && new_const &&
                    !rd(pid,new_const,constant_block,sizeof(constant_block))) {
                    memcpy(&c0,constant_block,4); memcpy(&c3,constant_block+12,4);
                    if (c0==15.0f && c3==15.0f) const_ok=1;
                }
                if (!const_ok) {
                    printf("GEOMETRY replay retarget: source material constant block unusable (old=%#lx new=%#lx private=%g/%g source=%g/%g)\n",
                        (unsigned long)old_const,(unsigned long)new_const,(double)pc0,(double)pc3,(double)c0,(double)c3);fflush(stdout);goto done;
                }
                if (new_const!=old_const && wr(pid,pool.address+MATERIAL_FIXTURE_OFFSET+0x50,&new_const,8)) {
                    puts("GEOMETRY replay retarget: private material constant pointer write failed");fflush(stdout);goto done;
                }
                if (shader!=pool.material.source_shader) {
                    printf("GEOMETRY replay retargeted source material shader %#lx -> %#lx (fx %#lx shared)\n",
                        (unsigned long)pool.material.source_shader,(unsigned long)shader,(unsigned long)fx);fflush(stdout);
                    pool.material.source_shader=shader;
                }
                if (new_const!=old_const) {
                    printf("GEOMETRY replay retargeted private material constants %#lx -> %#lx\n",
                        (unsigned long)old_const,(unsigned long)new_const);fflush(stdout);
                }
            }
        }
    }
    pool.material.hero=model.model_hero;pool.material.mesh_set=model.model_mesh;pool.material.source_mesh=source_mesh;
    pool.material.source_handle=source_handle;
    const uint64_t material_address=RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,material);
    if (wr(pid,material_address+offsetof(struct resource_material_test,hero),&pool.material.hero,24) ||
        wr(pid,material_address+offsetof(struct resource_material_test,source_shader),&pool.material.source_shader,8) ||
        wr(pid,material_address+offsetof(struct resource_material_test,source_handle),&pool.material.source_handle,4)) {
        puts("GEOMETRY replay retarget: pool material metadata write failed");fflush(stdout);goto done;
    }
    stage="actor binding staging";
    if (actor_binding_stage(pid,&session,control.get_tid,control.allowed_tid)) {
        puts("GEOMETRY replay actor binding staging failed");fflush(stdout);goto done;
    }
    printf("GEOMETRY replay resolved current-hero=%#lx after countdown\n",(unsigned long)model.model_hero);fflush(stdout);
    actor_log(pid,"geometry-replay",pool.material.handle,"retained-material-verified");
    if (resource_trace_identity(pid,&session)) goto done;
    torso_alarm=0;signal(SIGALRM,torso_emergency);signal(SIGINT,torso_emergency);signal(SIGTERM,torso_emergency);signal(SIGPIPE,SIG_IGN);
    stage="replay callback installation";
    if (resource_trace_patch(pid,base,&session,0)) goto done;
    installed=1;
    stage="replayed actor/geometry preview";
    const int failed=actor_binding_fixture_test(pid,base,&session,&pool,&actor);
    if (mesh_geometry_stopped || resource_trace_identity(pid,&session)) goto done;
    stage="replay callback restoration";
    if (resource_trace_patch(pid,base,&session,1)) goto done;
    installed=0;
    for (unsigned i=0;i<20;i++) {
        if (rd(pid,RESOURCE_TRACE_STATE,&trace,sizeof(trace))) goto done;
        if (!trace.busy) break;usleep(50000);
    }
    if (trace.busy || rd(pid,RESOURCE_POOL_STATE,&pool,sizeof(pool)) ||
        pool.get_tid!=control.get_tid || pool.owned_pages!=64 || pool.mapped_pages!=64 || !pool.material.registered) goto done;
    FILE *out=fopen("/data/yotei-outfit/mesh-equip-replay-result.json","w");if (!out) goto done;
    fprintf(out,"{\"pid\":%d,\"start_sec\":%lu,\"start_usec\":%lu,\"allocation_reused\":true,\"material_handle\":%u,"
        "\"hero\":\"%#lx\",\"status\":%u,\"bound\":%u,\"restored\":%u,\"matched\":%u,\"seen_private\":%u,"
        "\"geometry_published\":%s,\"backing_retained\":true,\"owned_pages\":%u,\"mapped_pages\":%u,\"callsite_restored\":true}\n",
        (int)pid,(unsigned long)session.sec,(unsigned long)session.usec,pool.material.handle,(unsigned long)actor.hero,
        actor.status,actor.bound,actor.restored,actor.matches,actor.seen_private,mesh_geometry_published?"true":"false",pool.owned_pages,pool.mapped_pages);
    const int io_failed=ferror(out);const int closed=fclose(out);
    result=failed || io_failed || closed || actor.status!=3 || actor.bound || !actor.restored || !mesh_geometry_published;
    printf("GEOMETRY replay complete result=%d restored=%u bound=%u; existing material/64 pages retained\n",result,actor.restored,actor.bound);
done:
    if (result) printf("GEOMETRY replay incomplete stage=%s; retained allocation was not freed\n",stage);
    if (installed && !mesh_geometry_stopped && !resource_trace_identity(pid,&session)) (void)resource_trace_patch(pid,base,&session,1);
    alarm(0);close(lock);return result;
#endif
}
#endif
