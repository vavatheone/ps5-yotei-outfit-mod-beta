/* Mode 43: reversible 2-second test. Offsets a spare joint's REFERENCE local
 * translation (skeleton data+0x10, 48-byte quat/trans/scale records) and
 * samples its world row (hero+0x268, row = joint+1) to see whether the game
 * rebuilds that joint from the reference pose each frame. Exact restore. */
#ifndef BONE_NUDGE_JOINT
#define BONE_NUDGE_JOINT 8u
#endif
static void bone_nudge_sample(pid_t pid,uint64_t rows,const char *tag) {
    float m[16],p[16];
    if (rd(pid,rows+(uint64_t)(BONE_NUDGE_JOINT+1)*64,m,64) || rd(pid,rows+(uint64_t)(7+1)*64,p,64)) { printf("%s unreadable\n",tag); return; }
    printf("%s joint%u world(%.2f %.2f %.2f) parent7(%.2f %.2f %.2f) delta(%.2f %.2f %.2f)\n",tag,BONE_NUDGE_JOINT,
        m[12],m[13],m[14],p[12],p[13],p[14],m[12]-p[12],m[13]-p[13],m[14]-p[14]);fflush(stdout);
}
static int bone_nudge_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0};
    uint64_t source=0,skeleton=0,data=0,bind=0,rows=0;uint32_t count=0;
    if (model_configure(pid,base,&state,0)) return 1;
    source=state.model_source;
    if (rd(pid,source+0x1b0,&skeleton,8) || !skeleton_cpu_pointer(skeleton) || rd(pid,skeleton+0x18,&data,8) ||
        !skeleton_cpu_pointer(data) || rd(pid,data+0x18,&count,4) || count!=677 || rd(pid,data+0x10,&bind,8) ||
        !skeleton_cpu_pointer(bind) || rd(pid,state.model_hero+0x268,&rows,8) || !rows) { puts("BONE nudge: chain refused"); return 1; }
    const uint64_t record=bind+(uint64_t)BONE_NUDGE_JOINT*48;
    float original[12],changed[12],check[12];
    if (rd(pid,record,original,48)) return 1;
    printf("BONE nudge joint%u record=%#lx trans(%.3f %.3f %.3f) scale(%.3f %.3f %.3f)\n",BONE_NUDGE_JOINT,(unsigned long)record,
        original[4],original[5],original[6],original[8],original[9],original[10]);
    for (unsigned i=0;i<3;i++) { bone_nudge_sample(pid,rows,"before");usleep(150000); }
    memcpy(changed,original,48);changed[4]+=10.0f;changed[5]+=10.0f;changed[6]+=10.0f;
    if (wr(pid,record+16,changed+4,12)) { puts("BONE nudge write failed"); return 1; }
    for (unsigned i=0;i<8;i++) { usleep(250000);bone_nudge_sample(pid,rows,"nudged"); }
    int restored=0;
    for (unsigned i=0;i<5 && !restored;i++) restored=!wr(pid,record+16,original+4,12) && !rd(pid,record,check,48) && !memcmp(check,original,48);
    printf("BONE nudge restore %s\n",restored?"verified":"FAILED");
    for (unsigned i=0;i<3;i++) { usleep(250000);bone_nudge_sample(pid,rows,"after"); }
    return restored?0:1;
}
