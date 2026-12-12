/* Read-only chain follows the inspected GET_JOINT_NAME source resolution.
 * Names are engine identifiers (u64), not necessarily pointers to strings. */
static int skeleton_cpu_pointer(uint64_t value) {
    return (value >= UINT64_C(0x1000000000) && value < UINT64_C(0x1026c00000)) ||
        (value >= UINT64_C(0x8000000000) && value < UINT64_C(0x9000000000));
}
static int skeleton_info_main(pid_t pid, uint64_t base) {
    uint64_t hero, source, alias, skeleton, data, names, driver;
    uint32_t count;
    if (rd(pid, base + OUTFIT_HERO_GLOBAL, &hero, 8) || !skeleton_cpu_pointer(hero) ||
        model_read_source(pid, base, hero, &source, &alias) || !skeleton_cpu_pointer(source) ||
        rd(pid, source + 0x1b0, &skeleton, 8) || !skeleton_cpu_pointer(skeleton) ||
        rd(pid, skeleton + 0x18, &data, 8) || !skeleton_cpu_pointer(data) ||
        rd(pid, data + 0x18, &count, 4) || !count || count > 4096 ||
        rd(pid, data + 0x20, &names, 8) || !skeleton_cpu_pointer(names)) {
        puts("SKELETON READ refused: unloaded or unsupported skeleton metadata chain"); return 1;
    }
    printf("SKELETON READ ONLY pid=%d hero=%#lx source=%#lx alias=%#lx\n", (int)pid,
        (unsigned long)hero, (unsigned long)source, (unsigned long)alias);
    printf("SKELETON reference=%#lx data=%#lx joints=%u name_identifiers=%#lx\n",
        (unsigned long)skeleton, (unsigned long)data, count, (unsigned long)names);
    uint64_t bind_pose = 0, hierarchy = 0, hierarchy_end = 0, pose = 0;
    if (!rd(pid, data + 0x10, &bind_pose, 8) &&
        !rd(pid, skeleton + 0x20, &hierarchy, 8) &&
        !rd(pid, skeleton + 0x28, &hierarchy_end, 8))
        printf("SKELETON_TABLES bind_pose=%#lx hierarchy=%#lx hierarchy_end=%#lx\n",
            (unsigned long)bind_pose, (unsigned long)hierarchy, (unsigned long)hierarchy_end);
    if (!rd(pid, hero + 0x5b8, &pose, 8) && skeleton_cpu_pointer(pose)) {
        uint64_t transforms = 0, enabled = 0;
        uint32_t flags = 0;
        if (!rd(pid, pose, &transforms, 8) && !rd(pid, pose + 8, &enabled, 8) &&
            !rd(pid, pose + 0x20, &flags, 4))
            printf("HERO_POSE descriptor=%#lx transforms=%#lx enabled=%#lx flags=%#x\n",
                (unsigned long)pose, (unsigned long)transforms, (unsigned long)enabled, flags);
    } else printf("HERO_POSE unavailable outside evaluation or unreadable: descriptor=%#lx\n", (unsigned long)pose);
    if (!rd(pid, hero + 0x2e8, &driver, 8) && skeleton_cpu_pointer(driver)) {
        uint64_t vtable = 0;
        (void)rd(pid, driver, &vtable, 8);
        printf("ANIMATION driver=%#lx vtable=%#lx\n", (unsigned long)driver, (unsigned long)vtable);
        uint8_t fields[0x80];
        if (!rd(pid, driver, fields, sizeof(fields)))
            for (unsigned i = 0; i < sizeof(fields); i += 8) {
                uint64_t field; memcpy(&field, fields + i, 8);
                printf("DRIVER_FIELD offset=%#x value=%#lx\n", i, (unsigned long)field);
            }
        uint64_t callbacks = 0;
        int32_t callback_count = 0;
        if (!rd(pid, driver + 0x1050, &callbacks, 8) &&
            !rd(pid, driver + 0x1058, &callback_count, 4) &&
            callback_count >= 0 && callback_count <= 128 &&
            (!callback_count || skeleton_cpu_pointer(callbacks))) {
            printf("JOINT_CALLBACKS array=%#lx count=%d\n", (unsigned long)callbacks, callback_count);
            for (int32_t i = 0; i < callback_count; i++) {
                uint64_t entry[3], thunk_vtable = 0;
                if (rd(pid, callbacks + (uint64_t)i * 24, entry, sizeof(entry))) break;
                printf("JOINT_CALLBACK index=%d key=%#lx function=%#lx object=%#lx\n", i,
                    (unsigned long)entry[0], (unsigned long)entry[1], (unsigned long)entry[2]);
                if (!skeleton_cpu_pointer(entry[2]) || rd(pid, entry[2], &thunk_vtable, 8) ||
                    thunk_vtable != base + UINT64_C(0x1cfe258)) continue;
                uint64_t tracked = 0, owner = 0;
                int32_t tracked_count = 0, writable_count = 0;
                if (rd(pid, entry[2] + 0x128, &tracked, 8) ||
                    rd(pid, entry[2] + 0x130, &tracked_count, 4) ||
                    rd(pid, entry[2] + 0x140, &writable_count, 4) ||
                    rd(pid, entry[2] + 0x170, &owner, 8)) continue;
                printf("JOINT_THUNK object=%#lx owner=%#lx tracked=%#lx count=%d writable=%d\n",
                    (unsigned long)entry[2], (unsigned long)owner, (unsigned long)tracked,
                    tracked_count, writable_count);
                if (!skeleton_cpu_pointer(tracked) || tracked_count < 0 || tracked_count > 4096) continue;
                for (int32_t j = 0; j < tracked_count; j++) {
                    int32_t joint;
                    if (rd(pid, tracked + (uint64_t)j * 4, &joint, 4)) break;
                    printf("THUNK_JOINT object=%#lx slot=%d joint=%d\n", (unsigned long)entry[2], j, joint);
                }
            }
        }
    }
    for (uint32_t i = 0; i < count; i++) {
        uint64_t identifier;
        if (rd(pid, names + (uint64_t)i * 8, &identifier, 8)) return 1;
        printf("JOINT index=%u identifier=%#018lx\n", i, (unsigned long)identifier);
    }
    uint64_t hero_after = 0;
    if (rd(pid, base + OUTFIT_HERO_GLOBAL, &hero_after, 8) || hero_after != hero) {
        puts("Hero changed during inspection; retry before using dynamic-pointer observations.");
        return 1;
    }
    puts("No joint transforms or game memory were modified.");
    return 0;
}
