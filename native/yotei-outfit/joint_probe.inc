/* Mode 42: read-only sampling of the hero's per-joint 64-byte rows at
 * hero+0x268 for a few joints over time (animated vs static, layout). */
static int joint_probe_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0};
    if (model_configure(pid,base,&state,0)) return 1;
    uint64_t rows=0;
    if (rd(pid,state.model_hero+0x268,&rows,8) || !rows) { puts("JOINT probe: no rows"); return 1; }
    printf("JOINT probe hero=%#lx rows=%#lx\n",(unsigned long)state.model_hero,(unsigned long)rows);
    const unsigned joints[]={0,1,2,4,5,6,7,8,9,50,91,104,117,129};
    for (unsigned t=0;t<6;t++) {
        for (unsigned k=0;k<sizeof(joints)/sizeof(joints[0]);k++) {
            float m[16];
            if (rd(pid,rows+(uint64_t)joints[k]*64,m,64)) { printf("t%u j%u unreadable\n",t,joints[k]); continue; }
            printf("t%u j%3u r0(%.3f %.3f %.3f %.3f) r1(%.3f %.3f %.3f %.3f) r2(%.3f %.3f %.3f %.3f) r3(%.3f %.3f %.3f %.3f)\n",t,joints[k],
                m[0],m[1],m[2],m[3],m[4],m[5],m[6],m[7],m[8],m[9],m[10],m[11],m[12],m[13],m[14],m[15]);
        }
        fflush(stdout);usleep(400000);
    }
    return 0;
}
