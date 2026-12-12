/* Same-session, read-only audit of equipped gear activation fields and native
 * gear-stat accumulator arrays. This is not a combat/bonus-effect test. */
struct equipment_audit_row {
    uint64_t address, definition; uint32_t slot, active;
};
struct equipment_audit {
    uint64_t magic, base, hero; uint32_t pid, count;
    uint8_t gear_stats[0x180];
    struct equipment_audit_row rows[256];
};
static int equipment_audit_main(pid_t pid, uint64_t base, int compare_saved) {
    struct equipment_audit now;
    memset(&now, 0, sizeof(now));
    now.magic = UINT64_C(0x3154494455414759); now.base = base; now.pid = (uint32_t)pid;
    if (rd(pid, base + OUTFIT_HERO_GLOBAL, &now.hero, 8) ||
        rd(pid, now.hero + 0x3040, now.gear_stats, sizeof(now.gear_stats))) return 1;
    FILE *roots = fopen("/data/yotei-outfit/record-targets.txt", "r");
    if (!roots) return 1;
    unsigned expected_pid; unsigned long long expected_base, address;
    if (fscanf(roots, "%u %llx", &expected_pid, &expected_base) != 2 || expected_pid != (unsigned)pid || expected_base != base) {
        fclose(roots); return 1;
    }
    while (fscanf(roots, "%llx", &address) == 1) {
        uint8_t header[0x1c0];
        if (rd(pid, address, header, sizeof(header))) continue;
        uint64_t vtable, owner, definition; uint32_t marker, slot, active;
        memcpy(&vtable, header, 8); memcpy(&marker, header + 12, 4);
        memcpy(&owner, header + 0xf8, 8); memcpy(&definition, header + 0x30, 8);
        memcpy(&slot, header + 0x100, 4); memcpy(&active, header + 0x1b8, 4);
        if (marker != UINT32_C(0xbedfad96) || owner != now.hero ||
            (vtable != base + 0x1cdaa50 && vtable != base + 0x1cfbd90)) continue;
        if (now.count == 256) { fclose(roots); return 1; }
        now.rows[now.count++] = (struct equipment_audit_row){address, definition, slot, active};
    }
    fclose(roots);
    if (!now.count) { puts("Equipment audit found no matching hero gear objects"); return 1; }
    const char *path = "/data/yotei-outfit/equipment-audit.bin";
    if (!compare_saved) {
        FILE *out = fopen(path, "wb");
        if (!out) return 1;
        const int ok = fwrite(&now, 1, sizeof(now), out) == sizeof(now);
        const int closed = fclose(out);
        if (!ok || closed) return 1;
        printf("EQUIPMENT AUDIT baseline saved: %u hero gear objects, 384 gear-stat accumulator bytes\n", now.count);
        return 0;
    }
    struct equipment_audit before;
    FILE *input = fopen(path, "rb");
    if (!input) return 1;
    const int ok = fread(&before, 1, sizeof(before), input) == sizeof(before) && fgetc(input) == EOF;
    fclose(input);
    if (!ok || before.magic != now.magic || before.base != base || before.pid != (unsigned)pid || before.hero != now.hero) return 1;
    const int gear_same = before.count == now.count && !memcmp(before.rows, now.rows, now.count * sizeof(now.rows[0]));
    const int stats_same = !memcmp(before.gear_stats, now.gear_stats, sizeof(now.gear_stats));
    printf("EQUIPMENT AUDIT gear_objects=%u selection/activation_fields=%s gear_stat_accumulators=%s\n",
        now.count, gear_same ? "unchanged" : "CHANGED", stats_same ? "unchanged" : "CHANGED");
    puts("This checks native gear state/accumulators, not every possible gameplay bonus in combat.");
    return gear_same && stats_same ? 0 : 1;
}
