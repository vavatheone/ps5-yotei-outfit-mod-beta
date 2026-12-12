#if OUTFIT_MESH_EQUIP_TEST
static int resource_trace_patch(pid_t pid,uint64_t base,const struct resource_trace_session *session,int restore);
/* Mode 46: restore the six donor mesh-table entries recorded in the geometry
 * journal when the normal unequip refused only because the appearance-toggle
 * counter changed (e.g. a cutscene reapplied clothes while equipped). Every
 * other journal identity (session, hero, entries, replacement pointers) must
 * still match; the transfer runs with the title paused, then the journal is
 * archived. GPU backing stays retained. */
__attribute__((unused)) static int geometry_pointer_recover_main(pid_t pid,uint64_t base) {
    (void)base;(void)resource_trace_main;
    struct resource_trace_session session;struct mesh_geometry_journal j;struct outfit_control control;
    FILE *f=fopen(RESOURCE_TRACE_JOURNAL,"rb");
    if (!f || fread(&session,1,sizeof(session),f)!=sizeof(session)) { if (f) fclose(f);puts("RECOVER no resource session");return 1; }
    fclose(f);
    f=fopen("/data/yotei-outfit/mesh-geometry-session.bin","rb");
    if (!f || fread(&j,1,sizeof(j),f)!=sizeof(j)) { if (f) fclose(f);puts("RECOVER no geometry journal");return 1; }
    fclose(f);
    if (resource_trace_identity(pid,&session) || j.pid!=(uint64_t)pid || j.sec!=session.sec || j.usec!=session.usec ||
        rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control))) { puts("RECOVER identity refused");return 1; }
    printf("RECOVER journal toggles=%#lx live=%#lx model_active=%u live=%u\n",(unsigned long)j.toggles,(unsigned long)control.toggles,
        j.model_active,(unsigned)control.model_active);
    j.toggles=control.toggles;              /* the only field allowed to differ */
    j.model_active=control.model_active;    /* restore writes 0 only if it was ours to clear */
    if (mesh_geometry_swap(pid,&session,&j,1)) { puts("RECOVER mesh pointer restoration refused");return 1; }
    char archive[160];snprintf(archive,sizeof(archive),"/data/yotei-outfit/mesh-geometry-session.recovered-%lu.bin",(unsigned long)time(NULL));
    (void)rename("/data/yotei-outfit/mesh-geometry-session.bin",archive);(void)unlink(OUTFIT_GARMENT_ACTIVE);
    puts("RECOVER original mesh pointers restored; journal archived");return 0;
}
/* Mode 47: re-run the native actor-binding restore (hook command 2) for a
 * binding left applied by an interrupted unequip; reports the hook status. */
__attribute__((unused)) static int actor_rebind_restore_main(pid_t pid,uint64_t base) {
    struct resource_trace_session session;struct actor_binding_state state;
    FILE *f=fopen(RESOURCE_TRACE_JOURNAL,"rb");
    if (!f || fread(&session,1,sizeof(session),f)!=sizeof(session)) { if (f) fclose(f);return 1; }
    fclose(f);
    if (resource_trace_identity(pid,&session) || rd(pid,ACTOR_BINDING_STATE,&state,sizeof(state))) return 1;
    printf("REBIND before bound=%u status=%u restored=%u request=%u\n",state.bound,state.status,state.restored,state.request);
    if (state.magic!=ACTOR_BINDING_MAGIC || !state.matches || state.matches>ACTOR_BINDING_MAX) return 1;
    struct actor_binding_saved saved[ACTOR_BINDING_MAX];
    if (rd(pid,state.saved,saved,(size_t)state.matches*sizeof(*saved))) return 1;
    for (unsigned i=0;i<state.matches;i++) {
        uint64_t current=0,shader=0;const uint64_t entry=state.entries+(uint64_t)saved[i].index*32;
        if (rd(pid,entry,&current,8) || current==saved[i].words[0]) continue;
        /* Only the six garment slots, only back to a mesh of the same source shader. */
        if (saved[i].index<4282 || saved[i].index>=4288 || rd(pid,current+0x10,&shader,8) || shader!=state.source_shader) {
            printf("REBIND binding %u differs unexpectedly; refusing\n",saved[i].index);return 1; }
        if (wr(pid,state.saved+(uint64_t)i*sizeof(*saved)+offsetof(struct actor_binding_saved,words),&current,8)) return 1;
        printf("REBIND saved mesh for binding %u updated %#lx -> %#lx\n",saved[i].index,(unsigned long)saved[i].words[0],(unsigned long)current);
    }
    /* The in-game command poll runs from the streaming-wait call site, which a
     * killed equip may already have restored: patch it for this restore only. */
    signal(SIGPIPE,SIG_IGN);
    if (resource_trace_patch(pid,base,&session,0)) { puts("REBIND callback installation refused");return 1; }
    const int rc=actor_binding_detach_client(pid,&session,&state);
    const int unpatched=resource_trace_patch(pid,base,&session,1);
    printf("REBIND callback restored=%d\n",!unpatched);
    printf("REBIND after rc=%d bound=%u status=%u restored=%u stage=%u\n",rc,state.bound,state.status,state.restored,state.stage);
    return rc;
}
#else
__attribute__((unused)) static int geometry_pointer_recover_main(pid_t pid,uint64_t base) { (void)pid;(void)base;(void)resource_trace_main;puts("needs OUTFIT_MESH_EQUIP_TEST build");return 1; }
__attribute__((unused)) static int actor_rebind_restore_main(pid_t pid,uint64_t base) { (void)pid;(void)base;return 1; }
#endif
