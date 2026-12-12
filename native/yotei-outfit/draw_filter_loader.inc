#if OUTFIT_MESH_DRAW_FILTER && OUTFIT_MESH_EQUIP_TEST
#include "draw_filter_shared.h"
extern const uint8_t draw_filter_blob_start[],draw_filter_blob_end[];
static const uint8_t draw_filter_original[20]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,
    0x41,0x54,0x53,0x48,0x81,0xec,0xc8,0,0,0};
struct draw_filter_journal {
    uint64_t magic,pid,sec,usec,state,hero,entries,token;
    uint32_t protection,reserved;
    uint8_t redirect[20];
};
static struct draw_filter_journal draw_filter_session;
static int mesh_draw_filter_patch(pid_t pid,uint64_t base,const struct resource_trace_session *session,int restore) {
    const uint64_t site=base+0xc42b10,page=site&~UINT64_C(0x3fff);
    const uint8_t *before=restore?draw_filter_session.redirect:draw_filter_original;
    const uint8_t *after=restore?draw_filter_original:draw_filter_session.redirect;
    uint8_t current[20],check[20];int result=1,paused=0,changed=0,uncertain=0,status=0;uint64_t sec,usec;
    if (resource_trace_identity(pid,session) || rd(pid,site,current,sizeof(current))) return 1;
    if (!memcmp(current,after,sizeof(current)) && resource_trace_protection(pid,site)==(int)draw_filter_session.protection) return 0;
    if (memcmp(current,before,sizeof(current))) return 1;
    const int lock=open("/data/yotei-outfit/torso.lock",O_CREAT|O_RDWR,0666);if (lock<0) return 1;
    if (({int _r=1;for(int _i=0;_i<60 && (_r=flock(lock,LOCK_EX|LOCK_NB));_i++) usleep(50000);_r;})) { close(lock);return 1; }
    if (kill(pid,SIGSTOP)) goto done;
    paused=1;alarm(3);
    for (unsigned i=0;i<50;i++) {
        if (resource_trace_identity(pid,session) || torso_identity(pid,&sec,&usec,&status) || torso_alarm) goto done;
        if (status==4) break;usleep(10000);
    }
    if (status!=4 || rd(pid,site,current,sizeof(current)) || memcmp(current,before,sizeof(current)) ||
        resource_trace_protection(pid,site)!=(int)draw_filter_session.protection || kernel_mprotect(pid,page,0x4000,7)) goto done;
    changed=1;
    if (!wr(pid,site,after,sizeof(current)) && !rd(pid,site,check,sizeof(check)) && !memcmp(check,after,sizeof(check))) result=0;
    else {
        uncertain=1;
        for (unsigned i=0;i<3;i++) if (!wr(pid,site,before,sizeof(current)) && !rd(pid,site,check,sizeof(check)) &&
            !memcmp(check,before,sizeof(check))) { uncertain=0;break; }
    }
done:
    if (changed && kernel_mprotect(pid,page,0x4000,(int)draw_filter_session.protection)) { uncertain=1;result=1; }
    alarm(0);
    if (paused && !uncertain && !resource_trace_identity(pid,session)) (void)kill(pid,SIGCONT);
    if (uncertain) { mesh_geometry_stopped=1;puts("DRAW FILTER rollback uncertain; title left stopped and journal retained"); }
    close(lock);return result;
}
static int mesh_draw_filter_begin(pid_t pid,uint64_t base,const struct resource_trace_session *session,
                                  const struct resource_pool_memory *pool,const struct actor_binding_state *actor) {
    uint8_t code[DRAW_FILTER_CODE_BYTES]={0},old[DRAW_FILTER_CODE_BYTES],check[DRAW_FILTER_CODE_BYTES];
    const size_t size=(size_t)(draw_filter_blob_end-draw_filter_blob_start);
    struct outfit_control control;uint16_t range[2];uint8_t prologue[20];
    const uint64_t address=pool->address+DRAW_FILTER_OFFSET;
    if (!size || size>DRAW_FILTER_TRAMPOLINE || resource_trace_identity(pid,session) || !actor->bound ||
        rd(pid,OUTFIT_CONTROL_STATE,&control,sizeof(control)) || control.model_hero!=actor->hero || control.model_active ||
        rd(pid,control.model_table+(uint64_t)321*0x68+8,range,4) || range[0]!=4282 || range[1]!=4341 ||
        rd(pid,base+0xc42b10,prologue,sizeof(prologue)) || memcmp(prologue,draw_filter_original,sizeof(prologue)) ||
        rd(pid,DRAW_FILTER_CODE,old,sizeof(old))) return 1;
    memcpy(code,draw_filter_blob_start,size);unsigned hits=0;
    for (size_t i=0;i+8<=size;i++) if (gpu_pool_q(code,i)==OUTFIT_CONTROL_PLACEHOLDER) { memcpy(code+i,&address,8);hits++; }
    if (hits!=1) return 1;
    memcpy(code+DRAW_FILTER_TRAMPOLINE,draw_filter_original,sizeof(draw_filter_original));
    code[DRAW_FILTER_TRAMPOLINE+20]=0x49;code[DRAW_FILTER_TRAMPOLINE+21]=0xbb;
    const uint64_t continuation=base+0xc42b24;
    memcpy(code+DRAW_FILTER_TRAMPOLINE+22,&continuation,8);
    code[DRAW_FILTER_TRAMPOLINE+30]=0x41;code[DRAW_FILTER_TRAMPOLINE+31]=0xff;code[DRAW_FILTER_TRAMPOLINE+32]=0xe3;
    int empty=1;for (unsigned i=0;i<sizeof(old);i++) if (old[i]) empty=0;
    if (!empty && memcmp(old,code,sizeof(old))) { puts("DRAW FILTER scratch is not empty/exactly owned");return 1; }
    struct draw_filter_state previous,state={0};
    if (rd(pid,address,&previous,sizeof(previous))) return 1;
    const uint8_t *bytes=(const void *)&previous;empty=1;for (unsigned i=0;i<sizeof(previous);i++) if (bytes[i]) empty=0;
    if (!empty && (previous.magic!=DRAW_FILTER_MAGIC || previous.trampoline!=DRAW_FILTER_CODE+DRAW_FILTER_TRAMPOLINE)) return 1;
    const int protection=resource_trace_protection(pid,base+0xc42b10);
    if (protection!=4 && protection!=5) return 1;
    state.trampoline=DRAW_FILTER_CODE+DRAW_FILTER_TRAMPOLINE;state.entries=actor->entries+(uint64_t)4282*32;
    state.magic=DRAW_FILTER_MAGIC;state.hero=actor->hero;
    memset(&draw_filter_session,0,sizeof(draw_filter_session));
    draw_filter_session.magic=DRAW_FILTER_MAGIC;draw_filter_session.pid=pid;draw_filter_session.sec=session->sec;
    draw_filter_session.usec=session->usec;draw_filter_session.state=address;draw_filter_session.hero=actor->hero;
    draw_filter_session.entries=state.entries;draw_filter_session.token=control.calls;draw_filter_session.protection=(uint32_t)protection;
    memset(draw_filter_session.redirect,0x90,sizeof(draw_filter_session.redirect));
    draw_filter_session.redirect[0]=0x49;draw_filter_session.redirect[1]=0xbb;
    const uint64_t target=DRAW_FILTER_CODE;memcpy(draw_filter_session.redirect+2,&target,8);
    draw_filter_session.redirect[10]=0x41;draw_filter_session.redirect[11]=0xff;draw_filter_session.redirect[12]=0xe3;
    const int fd=open("/data/yotei-outfit/draw-filter-session.bin",O_CREAT|O_EXCL|O_WRONLY,0666);if (fd<0) return 1;
    const int failed=write(fd,&draw_filter_session,sizeof(draw_filter_session))!=(ssize_t)sizeof(draw_filter_session) || fsync(fd);
    close(fd);if (failed) return 1;
    if (wr(pid,address,&state,sizeof(state)) || wr(pid,DRAW_FILTER_CODE,code,sizeof(code)) ||
        rd(pid,DRAW_FILTER_CODE,check,sizeof(check)) || memcmp(code,check,sizeof(code)) ||
        mesh_draw_filter_patch(pid,base,session,0)) return 1;
    puts("DRAW FILTER active: imported LOD entries4282..4287 kept; native donor entries4288..4340 excluded");fflush(stdout);
    actor_log(pid,"draw-filter",53,"native-donor-exclusion-active");return 0;
}
static int mesh_draw_filter_end(pid_t pid,uint64_t base,const struct resource_trace_session *session) {
    if (resource_trace_identity(pid,session) || draw_filter_session.magic!=DRAW_FILTER_MAGIC ||
        mesh_draw_filter_patch(pid,base,session,1)) { mesh_geometry_stopped=1;return 1; }
    struct draw_filter_state state;
    if (rd(pid,draw_filter_session.state,&state,sizeof(state)) || state.magic!=DRAW_FILTER_MAGIC) {
        puts("DRAW FILTER original emitter restored; statistics unavailable, journal retained");return 0;
    }
    /* Keep the detached filter/trampoline code intact, just like the normal
     * input/trace components: no in-flight native tail call sees freed code. */
    printf("DRAW FILTER detached: calls=%lu excluded-native-draws=%lu\n",(unsigned long)state.total,(unsigned long)state.skipped);fflush(stdout);
    FILE *out=fopen("/data/yotei-outfit/draw-filter-result.json","w");
    if (!out) { puts("DRAW FILTER emitter restored; report open failed, journal retained");return 0; }
    fprintf(out,"{\"pid\":%d,\"start_sec\":%lu,\"start_usec\":%lu,\"hero\":\"%#lx\",\"entries\":\"%#lx\","
        "\"kept\":[4282,4288],\"excluded\":[4288,4341],\"calls\":%lu,\"excluded_draws\":%lu,\"original_entry_restored\":true,\"scratch_retained\":true}\n",
        (int)pid,(unsigned long)session->sec,(unsigned long)session->usec,(unsigned long)state.hero,(unsigned long)state.entries,
        (unsigned long)state.total,(unsigned long)state.skipped);
    const int failed=ferror(out);const int closed=fclose(out);
    if (failed || closed) { puts("DRAW FILTER emitter restored; report write failed, journal retained");return 0; }
    char archive[160];snprintf(archive,sizeof(archive),"/data/yotei-outfit/draw-filter-session.%lu.bin",(unsigned long)draw_filter_session.token);
    if (!access(archive,F_OK) || rename("/data/yotei-outfit/draw-filter-session.bin",archive)) {
        puts("DRAW FILTER emitter restored; journal archival failed");return 0;
    }
    actor_log(pid,"draw-filter",53,"original-emitter-restored");return 0;
}
#endif
