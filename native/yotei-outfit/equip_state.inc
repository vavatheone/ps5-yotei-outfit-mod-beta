/* Mode 45: read-only equip state (control flags, hero, mesh entries 4282..4287). */
static int equip_state_main(pid_t pid,uint64_t base) {
    struct outfit_control c;uint64_t hero=0,manager=0,entries=0;
    if (rd(pid,OUTFIT_CONTROL_STATE,&c,sizeof(c)) || rd(pid,base+OUTFIT_HERO_GLOBAL,&hero,8)) return 1;
    printf("STATE hero=%#lx control.hero=%#lx active=%u model_active=%u toggles=%#lx busy=%u command=%u\n",(unsigned long)hero,
        (unsigned long)c.model_hero,(unsigned)c.active,(unsigned)c.model_active,(unsigned long)c.toggles,(unsigned)c.busy,(unsigned)c.command);
    printf("INPUT mode=%u calls=%lu tid=%lu allowed=%lu handle=%d connected=%u buttons=%#x failures=%lu native_wait=%u torso_req=%u ack=%u\n",c.mode,(unsigned long)c.calls,
        (unsigned long)c.tid,(unsigned long)c.allowed_tid,c.handle,(unsigned)c.connected,c.buttons,(unsigned long)c.failures,(unsigned)c.model_native_wait,(unsigned)c.torso_request,(unsigned)c.torso_ack);
    { uint32_t ev=0;rd(pid,base+0x50927c0,&ev,4);printf("INPUT native_event=%u model_status=%u status=%u count=%u preset_loaded=%u\n",ev,(unsigned)c.model_status,(unsigned)c.status,(unsigned)c.model_count,(unsigned)c.model_preset_loaded); }
    for (unsigned i=0;i<c.model_count && i<OUTFIT_MODEL_GROUP_MAX;i++) {
        uint64_t w=0; const unsigned ix=c.model_target[i].index; rd(pid,c.model_local+(ix/64)*8,&w,8);
        printf("TARGET %u group %u normal %u spa %u now %u\n",i,ix,(unsigned)c.model_target[i].normal,(unsigned)c.model_target[i].spa,(unsigned)((w>>(ix%64))&1));
    }
    /* One-shot repair: the hook lost its "spa on" flag while the body kept the
     * spa groups (every press then reports status 7 = nothing to change).
     * /data/yotei-outfit/mark-spa re-marks it on with an empty delta. */
    if (!access("/data/yotei-outfit/mark-spa",F_OK)) {
        uint32_t ev=1;rd(pid,base+0x50927c0,&ev,4);unlink("/data/yotei-outfit/mark-spa");
        if (!ev && !c.active && !c.model_active && c.model_status==7 && c.model_preset_loaded==1) {
            const uint32_t zero=0,one=1,two=2;
            if (wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,model_count),&zero,sizeof(c.model_count)) ||
                wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,model_status),&two,sizeof(c.model_status)) ||
                wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,model_active),&one,sizeof(c.model_active)) ||
                wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,active),&one,sizeof(c.active))) puts("MARKSPA write failed");
            else puts("MARKSPA spa marked active (empty delta)");
        } else puts("MARKSPA refused: state is not the lost-flag case");
    }
    /* While the garment is swapped in, the swap itself holds model_active=0. */
    if (!access("/data/yotei-outfit/clear-model-active",F_OK)) {
        unlink("/data/yotei-outfit/clear-model-active");const uint32_t zero=0;
        if (c.active && c.model_active && !c.model_count &&
            !wr(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,model_active),&zero,4)) puts("MARKSPA model_active cleared");
        else puts("MARKSPA clear refused");
    }
    if (!rd(pid,hero+0x2d8,&manager,8) && !rd(pid,manager+0x70,&entries,8)) {
        printf("STATE manager=%#lx entries=%#lx\n",(unsigned long)manager,(unsigned long)entries);
        for (unsigned i=0;i<6;i++) { uint64_t e=0;rd(pid,entries+(uint64_t)(4282+i)*32,&e,8);printf("STATE entry%u=%#lx\n",4282+i,(unsigned long)e); }
    }
    uint64_t local=0;rd(pid,hero+0x520,&local,8);uint64_t w=0;rd(pid,local+(321/64)*8,&w,8);
    printf("STATE group321 bit=%u\n",(unsigned)((w>>(321%64))&1));
    return 0;
}
