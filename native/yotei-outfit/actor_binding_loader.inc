#include "actor_binding_shared.h"
#if OUTFIT_MESH_EQUIP_TEST
static int mesh_geometry_published;
static int mesh_geometry_stopped;
#if OUTFIT_ALPHA_BIND_TEST
static int private_alpha_begin(pid_t,uint64_t,const struct resource_trace_session *,
                               const struct resource_pool_memory *,const struct actor_binding_state *);
static int private_alpha_end(pid_t,const struct resource_trace_session *);
#if OUTFIT_SLOT_OVERRIDE_TEST
static int slot_prepare(pid_t,const struct resource_trace_session *,const struct resource_pool_memory *,const struct actor_binding_state *);
static int slot_apply(pid_t,const struct resource_trace_session *,size_t);
static int slot_restore(pid_t,const struct resource_trace_session *);
static size_t slot_variant_count(void);
static const char *slot_variant_name(size_t);
#if defined(OUTFIT_SLOT_COMBO) && OUTFIT_SLOT_COMBO && defined(OUTFIT_SLOT_PHYSICS) && OUTFIT_SLOT_PHYSICS
static int slot_phys_init(void);
static int slot_phys_tick_current(pid_t,uint64_t,float);
static int slot_phys_rest_current(pid_t);
static void slot_phys_records_set(const uint64_t[6]);
static void slot_phys_body_start(pid_t,uint64_t);
#endif
#define OUTFIT_EQUIP_STOP "/data/yotei-outfit/equip.stop"
#ifndef OUTFIT_SLOT_EQUIP
#define OUTFIT_SLOT_EQUIP 0
#endif
#ifndef OUTFIT_SLOT_VARIANT_SECONDS
#define OUTFIT_SLOT_VARIANT_SECONDS 14
#endif
#endif
#endif
#if OUTFIT_MESH_DRAW_TRACE
static int mesh_geometry_trace_window(pid_t,uint64_t,const struct resource_trace_session *,
                                      const struct resource_pool_memory *,const struct actor_binding_state *);
#endif
#if OUTFIT_MESH_DRAW_FILTER
static int mesh_draw_filter_begin(pid_t,uint64_t,const struct resource_trace_session *,
                                  const struct resource_pool_memory *,const struct actor_binding_state *);
static int mesh_draw_filter_end(pid_t,uint64_t,const struct resource_trace_session *);
#endif
static int mesh_geometry_fixture_test(pid_t,uint64_t,const struct resource_trace_session *,
                                     const struct resource_pool_memory *,const struct actor_binding_state *);
#else
#define mesh_geometry_published 0
#define mesh_geometry_stopped 0
#endif
extern const uint8_t actor_binding_blob_start[],actor_binding_blob_end[];
_Static_assert(sizeof(struct outfit_control)<=0x600,"actor code must follow input state");
_Static_assert(ACTOR_BINDING_CODE+0x600==RESOURCE_TRACE_STATE,"actor code scratch boundary");
_Static_assert(ACTOR_BINDING_STATE+sizeof(struct actor_binding_state)<=UINT64_C(0x7580000),"actor state boundary");
_Static_assert(RESOURCE_POOL_STATE+sizeof(struct resource_pool_memory)<=ACTOR_BINDING_STATE,"pool/actor state overlap");
static size_t actor_binding_prepare(uint8_t *code) {
    const size_t size=(size_t)(actor_binding_blob_end-actor_binding_blob_start);
    if (!size || size>0x600) return 0;
    memcpy(code,actor_binding_blob_start,size);unsigned hits=0;
    for (size_t i=0;i+8<=size;i++) {
        uint64_t word;memcpy(&word,code+i,8);
        if (word==OUTFIT_CONTROL_PLACEHOLDER) { word=ACTOR_BINDING_STATE;memcpy(code+i,&word,8);hits++; }
    }
    return hits==1?size:0;
}
static void actor_log(pid_t pid,const char *phase,uint32_t value,const char *note) {
    FILE *file=fopen(ACTOR_BINDING_LOG,"a");
    if (!file) return;
    fprintf(file,"pid=%d phase=%s value=%u note=%s\n",(int)pid,phase,value,note);
    fflush(file);(void)fsync(fileno(file));fclose(file);
}
static int actor_binding_stage(pid_t pid,struct resource_trace_session *session,uint64_t native_tid,uint64_t tid) {
    uint8_t code[0x600],old[0x600];const size_t size=actor_binding_prepare(code);
    if (!size || rd(pid,ACTOR_BINDING_CODE,old,sizeof(old))) return 1;
    int empty=1;for (unsigned i=0;i<sizeof(old);i++) if (old[i]) empty=0;
    if (!empty && memcmp(code,old,size)) {
        /* Accept known previous implementations, including the split controller
         * whose guards read execute-only text. Require zero scratch padding. */
        unsigned old_size=0;
        if (code_hash(old,1455)==UINT64_C(0xed4487958853e6d0)) old_size=1455;
        else if (code_hash(old,1535)==UINT64_C(0x416c4a3dca931e45)) old_size=1535;
        else if (code_hash(old,1527)==UINT64_C(0x5520bf93d2f6ceff)) old_size=1527;
        if (!old_size) return 1;
        for (unsigned i=old_size;i<sizeof(old);i++) if (old[i]) return 1;
    }
    struct actor_binding_state state;
    if (rd(pid,ACTOR_BINDING_STATE,&state,sizeof(state))) return 1;
    const uint8_t *bytes=(const void *)&state;empty=1;
    for (unsigned i=0;i<sizeof(state);i++) if (bytes[i]) empty=0;
    if (!empty && (state.magic!=ACTOR_BINDING_MAGIC || state.bound || state.request)) return 1;
    memset(&state,0,sizeof(state));state.magic=ACTOR_BINDING_MAGIC;state.get_tid=native_tid;state.expected_tid=tid;
    session->actor_size=(uint32_t)size;session->actor_hash=code_hash(code,size);
    if (wr(pid,ACTOR_BINDING_CODE,code,size) || rd(pid,ACTOR_BINDING_CODE,old,size) || memcmp(code,old,size) ||
        wr(pid,ACTOR_BINDING_STATE,&state,sizeof(state)) || rd(pid,ACTOR_BINDING_STATE,old,sizeof(state)) ||
        memcmp(old,&state,sizeof(state))) return 1;
    return 0;
}
static int actor_binding_command(pid_t pid,const struct resource_trace_session *session,uint32_t command,
                                 struct actor_binding_state *state,const char *phase) {
    if (resource_trace_identity(pid,session)) { actor_log(pid,phase,0,"process-unreadable-before-publish");return 1; }
    if (rd(pid,ACTOR_BINDING_STATE,state,sizeof(*state)) ||
        state->magic!=ACTOR_BINDING_MAGIC || (command && state->request)) {
        actor_log(pid,phase,command,"state-refused");return 1;
    }
    if (command && wr(pid,ACTOR_BINDING_STATE+offsetof(struct actor_binding_state,request),&command,4)) {
        actor_log(pid,phase,command,"publish-write-failed");return 1;
    }
    actor_log(pid,phase,command,"published");
    uint32_t last_stage=UINT32_MAX;
    for (unsigned i=0;i<1000;i++) {
        if (resource_trace_identity(pid,session)) { actor_log(pid,phase,command,"process-died-awaiting-ack");return 1; }
        if (rd(pid,ACTOR_BINDING_STATE,state,sizeof(*state))) { actor_log(pid,phase,command,"state-read-failed-awaiting-ack");return 1; }
        if (state->stage!=last_stage) { actor_log(pid,phase,state->stage,"in-game-stage");last_stage=state->stage; }
        if (!state->request) { actor_log(pid,phase,state->status,"acked");return 0; }
        usleep(5000);
    }
    actor_log(pid,phase,command,"timeout");return 1;
}
static int actor_binding_detach_client(pid_t pid,const struct resource_trace_session *session,struct actor_binding_state *state) {
    const uint64_t actor_code=ACTOR_BINDING_CODE;
    if (wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&actor_code,8) ||
        actor_binding_command(pid,session,0,state,"detach") ||
        (state->bound && (actor_binding_command(pid,session,2,state,"detach-restore") || state->bound))) return 1;
    return wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&state->get_tid,8);
}
/* Read-only watchdog for the active equip program: every binding row that was
 * switched to the private shader, and the renderer's cached material handle,
 * must still be intact. A gear/scene refresh can rebuild either one without
 * raising the native appearance event. Returns nonzero when re-apply is needed. */
__attribute__((unused)) static int actor_binding_lost(pid_t pid,const struct actor_binding_state *s) {
    if (!s->bound) return 0;
    if (!s->matches || s->matches>ACTOR_BINDING_MAX) return 1;
    struct actor_binding_saved saved[ACTOR_BINDING_MAX];
    if (rd(pid,s->saved,saved,(size_t)s->matches*sizeof(*saved))) return 1;
    uint64_t manager=0,entries=0,definition=0,mesh_set=0,auxiliary=0;
    uint32_t bindings=0;
    if (rd(pid,s->hero+0x2d8,&manager,8) || manager!=s->manager ||
        rd(pid,manager+0x70,&entries,8) || entries!=s->entries ||
        rd(pid,manager+0x48,&definition,8) || definition!=s->definition ||
        rd(pid,definition+8,&bindings,4) || bindings!=s->binding_count ||
        rd(pid,s->hero+0x480,&mesh_set,8) || mesh_set!=s->mesh_set ||
        rd(pid,mesh_set+0x28,&auxiliary,8) || auxiliary!=s->auxiliary) return 1;
    uint32_t private_handle=0; uint64_t cache=0;
    if (s->direct_cache) {
        uint64_t reference=0;
        if (rd(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,material)+offsetof(struct resource_material_test,handle),&private_handle,4) ||
            rd(pid,s->manager+0x30,&reference,8) || !reference || rd(pid,reference+0x18,&cache,8) || !cache) return 1;
    }
    for (unsigned i=0;i<s->matches;i++) {
        if (saved[i].index>=s->binding_count) return 1;
        const uint64_t entry=s->entries+(uint64_t)saved[i].index*32,definition_word=saved[i].words[0];
        uint64_t current_definition=0,current_shader=0;
        if (rd(pid,entry,&current_definition,8) || rd(pid,entry+8,&current_shader,8) ||
            current_shader!=s->private_shader) return 1;
        /* Entries 4282..4287 are the six garment LOD slots; geometry_swap
         * replaces their mesh-record pointer (word0) on purpose. Their exact
         * value is checked against the active journal by the equip loop. */
        if (!(saved[i].index>=4282 && saved[i].index<4288) && current_definition!=definition_word) return 1;
        if (s->direct_cache) {
            uint16_t handle=0;
            if (rd(pid,cache+(uint64_t)(saved[i].index/4)*64+0x30+(saved[i].index%4)*2,&handle,2) || handle!=(uint16_t)private_handle) return 1;
        }
    }
    return 0;
}
static int actor_binding_fixture_test(pid_t pid,uint64_t base,const struct resource_trace_session *session,
                                    struct resource_pool_memory *pool,struct actor_binding_state *state) {
    if (!garment_upload_owned(pid,session,pool->address) || !pool->material.registered ||
        rd(pid,ACTOR_BINDING_STATE,state,sizeof(*state)) || state->magic!=ACTOR_BINDING_MAGIC || state->bound || state->request) return 1;
    actor_log(pid,"fixture-begin",state->matches,"prepared");
    const struct resource_material_test *material=&pool->material;
    state->hero=material->hero;state->mesh_set=material->mesh_set;state->source_shader=material->source_shader;
    state->private_shader=pool->address+MATERIAL_FIXTURE_OFFSET;state->fx=material->source_fx;state->replace_fn=base+0x142c4d0;
    uint64_t hero=0,mesh_set=0;
    if (rd(pid,base+OUTFIT_HERO_GLOBAL,&hero,8) || hero!=state->hero || rd(pid,hero+0x480,&mesh_set,8) || mesh_set!=state->mesh_set ||
        rd(pid,hero+0x2d8,&state->manager,8) || rd(pid,state->manager+0x48,&state->definition,8) ||
        rd(pid,state->definition+8,&state->binding_count,4) || !state->binding_count || state->binding_count>65536 ||
        rd(pid,state->manager+0x70,&state->entries,8) || rd(pid,mesh_set+0x10,&state->nodes,4) || state->nodes!=1795 ||
        rd(pid,mesh_set+0x28,&state->auxiliary,8)) return 1;
    uint32_t runtime=0,callbacks=0;
    if (rd(pid,state->fx+0xe0,&runtime,4) || runtime || rd(pid,state->fx+0x88,&callbacks,4) || callbacks>32) return 1;
    uint64_t callback_table=0;if (callbacks && rd(pid,state->fx+0x90,&callback_table,8)) return 1;
    for (unsigned i=0;i<callbacks;i++) {
        uint64_t object,vtable,method;uint8_t code;
        if (rd(pid,callback_table+(uint64_t)i*8,&object,8) || rd(pid,object,&vtable,8) || rd(pid,vtable+0x20,&method,8) ||
            method!=ACTOR_BINDING_NOOP || rd(pid,method,&code,1) || code!=0xc3) return 1;
    }
    const size_t size=(size_t)state->binding_count*32,aux_size=(size_t)state->nodes*6;
    uint8_t *entries=malloc(size),*aux=malloc(aux_size),*again=malloc(aux_size);int result=1,linked=0;
    const char *stage="binding/auxiliary snapshot";
    if (!entries || !aux || !again || actor_binding_read(pid,state->entries,entries,size) || rd(pid,state->auxiliary,aux,aux_size)) goto done;
    struct actor_binding_saved saved[ACTOR_BINDING_MAX];state->matches=0;
    uint64_t reference=0,data=0;uint32_t packed_count=0;
    stage="renderer material-reference table";
    uint64_t descriptor=0;uint8_t flags=0;
    if (rd(pid,state->manager+0xc8,&descriptor,8) || rd(pid,descriptor+0xe,&flags,1)) goto done;
    state->direct_cache=(flags&2)?0u:1u;
    if (state->direct_cache && (rd(pid,state->manager+0x30,&reference,8) || rd(pid,reference+0x18,&data,8) || rd(pid,reference+0x20,&packed_count,4))) goto done;
    for (unsigned i=0;i<state->binding_count;i++) {
        stage="matched binding/cache validation";
        const uint8_t *entry=entries+(size_t)i*32;const uint64_t definition=gpu_pool_q(entry,0);uint64_t source=0;
        if (!gpu_pool_cpu_pointer(definition) || rd(pid,definition+0x10,&source,8)) goto done;
        if (source!=state->source_shader) continue;
        uint16_t handle=0;
        if (state->matches==ACTOR_BINDING_MAX || gpu_pool_q(entry,8)!=source || (state->direct_cache && (i/4>=packed_count ||
            rd(pid,data+(uint64_t)(i/4)*64+0x30+(i%4)*2,&handle,2) || handle!=material->source_handle))) {
            printf("ACTOR baseline cache refusal index=%u current=%#lx source=%#lx cached=%#x expected=%#x packed-count=%u\n",
                i,(unsigned long)gpu_pool_q(entry,8),(unsigned long)source,handle,material->source_handle,packed_count);goto done;
        }
        struct actor_binding_saved *row=&saved[state->matches++];row->index=i;row->reserved=0;memcpy(row->words,entry,32);
    }
    if (!state->matches) goto done;
    stage="baseline staging";
    state->saved=state->private_shader+0x1000;state->auxiliary_saved=state->private_shader+0x2000;
    if (wr(pid,state->saved,saved,(size_t)state->matches*sizeof(*saved)) || wr(pid,state->auxiliary_saved,aux,aux_size) ||
        rd(pid,state->auxiliary,again,aux_size) || memcmp(aux,again,aux_size)) goto done;
    uint8_t prologue[8];const uint8_t expected[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56};
    stage="actor API/state preflight";
    if (rd(pid,state->replace_fn,prologue,8) || memcmp(prologue,expected,8) ||
        wr(pid,ACTOR_BINDING_STATE,state,sizeof(*state))) goto done;
    struct actor_binding_state readback;
    if (rd(pid,ACTOR_BINDING_STATE,&readback,sizeof(readback)) || memcmp(state,&readback,sizeof(readback))) goto done;
    const uint64_t actor_code=ACTOR_BINDING_CODE;
    if (wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,get_tid),&actor_code,8)) goto done;
    linked=1;
    stage="native apply";
    printf("ACTOR private material round trip: %u matching bindings; auxiliary=%lu bytes; no-op FX callbacks=%u deferred-cache=%u\n",
        state->matches,(unsigned long)aux_size,callbacks,!state->direct_cache);fflush(stdout);
    actor_log(pid,"apply-begin",state->matches,"publishing");
    if (actor_binding_command(pid,session,1,state,"apply")) { actor_log(pid,"apply-begin",state->status,"failed");goto done; }
    printf("ACTOR applied status=%u switched=%u/%u cached-private=%u bound=%u\n",
        state->status,state->seen_private,state->matches,state->cached_private,state->bound);
    if (state->status!=2 || !state->bound || state->seen_private!=state->matches) {
        actor_log(pid,"apply-check",state->status,"bind-incomplete");goto done;
    }
    actor_log(pid,"apply-check",state->seen_private,"bound-verified");
#if OUTFIT_MESH_EQUIP_TEST
    stage="imported geometry preview";
    if (mesh_geometry_fixture_test(pid,base,session,pool,state)) goto done;
#endif
    stage="native restore";
    if (actor_binding_command(pid,session,2,state,"restore")) { actor_log(pid,"restore",state->status,"failed");goto done; }
    printf("ACTOR restored status=%u restored=%u bound=%u\n",state->status,state->restored,state->bound);
    actor_log(pid,"restore-check",state->status,state->restored?"restored":"not-restored");
    if (state->status!=3 || state->bound || !state->restored ||
        rd(pid,state->auxiliary,again,aux_size) || memcmp(aux,again,aux_size)) goto done;
    for (unsigned i=0;i<state->matches;i++) {
        uint8_t row[32];if (rd(pid,state->entries+(uint64_t)saved[i].index*32,row,32) || memcmp(row,saved[i].words,32)) goto done;
    }
    puts("ACTOR all matching shader records, material IDs and node auxiliary metadata restored");result=0;
done:
    if (result) printf("ACTOR fixture incomplete stage=%s\n",stage);
    if (linked && !mesh_geometry_stopped && !resource_trace_identity(pid,session) && actor_binding_detach_client(pid,session,state)) result=1;
    free(again);free(aux);free(entries);return result;
}
