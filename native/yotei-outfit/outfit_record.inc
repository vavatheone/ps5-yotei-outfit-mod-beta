/* External-process polling only. Never writes or calls into the game. */
#include "control_shared.h"
#define R_PAGE 0x4000u
#define R_BLOCK 128u
#define R_FIXED_MAX 96u
#define R_DYNAMIC_MAX 32u
#define R_PAGES (R_FIXED_MAX + R_DYNAMIC_MAX)
#define R_ROOTS 256u
#define R_INTERVAL_MS 100u
#define R_SECONDS 300u
#define R_LIMIT (UINT64_C(256) << 20)

struct record_header {
    char magic[8]; uint32_t version, pid; uint64_t base, start_ns;
    uint32_t interval_ms, seconds, page_limit, block_size;
};
struct record_frame { uint64_t time_ns; uint32_t sequence; uint16_t pages, records; };
_Static_assert(sizeof(struct record_header) == 48, "trace header ABI");
_Static_assert(sizeof(struct record_frame) == 16, "trace frame ABI");
struct record_page { uint64_t address; int valid, last_rc; uint8_t bytes[R_PAGE]; };
static struct record_page r_cache[R_PAGES];
static uint64_t r_roots[R_ROOTS], r_wanted[R_DYNAMIC_MAX];
static unsigned r_root_count, r_fixed_count, r_wanted_count;
static uint8_t r_frame_bytes[R_PAGES * (R_PAGE + (R_PAGE / R_BLOCK) * sizeof(struct snapshot_record))];

static uint64_t r_now(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}
static int r_cpu_address(uint64_t address) {
    return (address >= UINT64_C(0x1000000000) && address < UINT64_C(0x1026bfc000)) ||
           (address >= UINT64_C(0x8000000000) && address < UINT64_C(0x9000000000) - R_PAGE);
}
static int r_fixed(uint64_t address) {
    address &= ~(uint64_t)(R_PAGE - 1);
    for (unsigned i = 0; i < r_fixed_count; i++)
        if (r_cache[i].address == address) return 0;
    if (r_fixed_count == R_FIXED_MAX) return -1;
    r_cache[r_fixed_count++].address = address;
    return 0;
}
static void r_dynamic(uint64_t address) {
    if (!r_cpu_address(address)) return;
    address &= ~(uint64_t)(R_PAGE - 1);
    for (unsigned i = 0; i < r_fixed_count; i++) if (r_cache[i].address == address) return;
    for (unsigned i = 0; i < r_wanted_count; i++) if (r_wanted[i] == address) return;
    if (r_wanted_count < R_DYNAMIC_MAX) r_wanted[r_wanted_count++] = address;
}
static int r_ref_object(pid_t pid, uint64_t base, uint64_t address, uint64_t *vtable) {
    if (!r_cpu_address(address) || (address & 7)) return 0;
    uint64_t header[2];
    if (mdbg_copyout(pid, (intptr_t)address, header, sizeof(header))) return 0;
    if (header[0] < base + 0x17ec000 || header[0] >= base + 0x20ac000 ||
        (uint32_t)(header[1] >> 32) != UINT32_C(0xbedfad96)) return 0;
    if (vtable) *vtable = header[0];
    return 1;
}
static void r_discover(pid_t pid, uint64_t base) {
    r_wanted_count = 0;
    uint64_t hero = 0;
    if (!mdbg_copyout(pid, (intptr_t)(base + OUTFIT_HERO_GLOBAL), &hero, 8) &&
        r_ref_object(pid, base, hero, NULL)) {
        r_dynamic(hero);
        r_dynamic(hero + R_PAGE - 1);
        uint64_t fields[0x800 / 8];
        if (!mdbg_copyout(pid, (intptr_t)hero, fields, sizeof(fields))) {
            /* Keep actual mesh-set/model-adjacent data separate from the
             * gadget manager. Private geometry structures need not have the
             * reflected-object header used by r_ref_object(). */
            const uint64_t mesh = fields[0x480 / 8];
            if (r_cpu_address(mesh)) {
                r_dynamic(mesh);
                uint64_t geometry[6];
                if (!mdbg_copyout(pid, (intptr_t)mesh, geometry, sizeof(geometry)))
                    for (unsigned j = 1; j < 6; j++) r_dynamic(geometry[j]);
            }
            static const unsigned adjacent[] = {0x490, 0x500, 0x510, 0x520, 0x538, 0x770};
            for (unsigned j = 0; j < sizeof(adjacent) / sizeof(adjacent[0]); j++)
                r_dynamic(fields[adjacent[j] / 8]);
            const uint64_t manager = fields[0x788 / 8];
            if (r_cpu_address(manager)) { r_dynamic(manager); r_dynamic(manager + 0x2500); }
            /* Direct live references, plus a bounded proxy-file chain. */
            for (unsigned i = 0x30 / 8; i < 0xc0 / 8; i++) {
                uint64_t vt;
                if (!r_ref_object(pid, base, fields[i], &vt)) continue;
                r_dynamic(fields[i]);
                if (vt == base + 0x1d03988) {
                    uint64_t proxy = fields[i];
                    for (unsigned depth = 0; depth < 6; depth++) {
                        uint64_t data[0x68 / 8];
                        if (mdbg_copyout(pid, (intptr_t)proxy, data, sizeof(data))) break;
                        const uint64_t child = data[0x58 / 8], sibling = data[0x60 / 8];
                        if (r_ref_object(pid, base, sibling, NULL)) r_dynamic(sibling);
                        if (!r_ref_object(pid, base, child, NULL)) break;
                        r_dynamic(child);
                        proxy = child;
                    }
                }
            }
        }
    }
    /* Gear-side mask objects are allocated/released during the transition. */
    for (unsigned i = 0; i < r_root_count; i++) {
        uint64_t vt, effect;
        if (!r_ref_object(pid, base, r_roots[i], &vt) ||
            (vt != base + 0x1cdaa50 && vt != base + 0x1cfbd90)) continue;
        if (!mdbg_copyout(pid, (intptr_t)(r_roots[i] + 0x128), &effect, 8) &&
            r_ref_object(pid, base, effect, NULL)) r_dynamic(effect);
    }
    /* Retain caches for pages still watched; evicted pages become explicitly
     * absent from the next frame's watch list. */
    for (unsigned i = R_FIXED_MAX; i < R_PAGES; i++) {
        int keep = 0;
        for (unsigned j = 0; j < r_wanted_count; j++) if (r_cache[i].address == r_wanted[j]) keep = 1;
        if (!keep) { r_cache[i].address = 0; r_cache[i].valid = 0; r_cache[i].last_rc = 0; }
    }
    for (unsigned j = 0; j < r_wanted_count; j++) {
        int exists = 0;
        for (unsigned i = R_FIXED_MAX; i < R_PAGES; i++) if (r_cache[i].address == r_wanted[j]) exists = 1;
        if (exists) continue;
        for (unsigned i = R_FIXED_MAX; i < R_PAGES; i++)
            if (!r_cache[i].address) { r_cache[i].address = r_wanted[j]; break; }
    }
}
static int r_load_manifest(pid_t pid, uint64_t base) {
    FILE *input = fopen(OUTPUT "/record-targets.txt", "r");
    if (!input) return -1;
    unsigned expected;
    unsigned long long expected_base, address;
    if (fscanf(input, "%u %llx", &expected, &expected_base) != 2 || expected != (unsigned)pid || expected_base != base) {
        fclose(input); return -1;
    }
    int rc;
    while ((rc = fscanf(input, "%llx", &address)) == 1) {
        if (!r_cpu_address(address) || r_root_count == R_ROOTS || r_fixed(address)) { fclose(input); return -1; }
        r_roots[r_root_count++] = address;
    }
    const int bad = rc != EOF || ferror(input) || !r_root_count;
    fclose(input);
    return bad ? -1 : 0;
}
static int outfit_record_main(pid_t pid, uint64_t base) {
    if (mkdir(OUTPUT, 0777) && errno != EEXIST) return 1;
    /* Monitor the current hero pointer, scene counters, native hide list, and
     * our disarmed control state. These are data pages, never executable code. */
    if (r_fixed(base + OUTFIT_HERO_GLOBAL) || r_fixed(base + 0x50927c0) ||
        r_fixed(base + 0x6e3d574) || r_fixed(OUTFIT_CONTROL_STATE) || r_load_manifest(pid, base)) {
        puts("RECORDER ABORT: missing/invalid same-process record-targets.txt or excessive fixed coverage"); return 1;
    }
    struct outfit_control control;
    if (!mdbg_copyout(pid, OUTFIT_CONTROL_STATE, &control, sizeof(control)) &&
        control.magic == OUTFIT_CONTROL_MAGIC && (control.mode || control.active)) {
        puts("RECORDER ABORT: experimental appearance control must be disarmed first"); return 1;
    }
    char directory[160], path[192], stop[192], marker[192];
    unsigned number;
    for (number = 1; number < 10000; number++) {
        snprintf(directory, sizeof(directory), OUTPUT "/recording-%04u", number);
        if (!mkdir(directory, 0777)) break;
        if (errno != EEXIST) return 1;
    }
    if (number == 10000) return 1;
    snprintf(path, sizeof(path), "%s/report.txt", directory);
    log_file = fopen(path, "w");
    if (!log_file) return 1;
    snprintf(stop, sizeof(stop), "%s/stop", directory);
    snprintf(marker, sizeof(marker), "%s/mark", directory);
    snprintf(path, sizeof(path), "%s/trace.bin", directory);
    const int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) { fclose(log_file); return 1; }
    const uint64_t start = r_now();
    struct record_header header = {{'Y','O','T','R','A','C','E','1'}, 1, (uint32_t)pid, base, start,
        R_INTERVAL_MS, R_SECONDS, R_PAGES, R_BLOCK};
    int failed = write_all(fd, &header, sizeof(header));
    uint64_t total = sizeof(header), last_log = start, marker_size = 0;
    uint32_t sequence = 0;
    int ready = 0;
    log_line("PASSIVE RECORDING pid=%d base=%#lx fixed_pages=%u interval_ms=%u max_seconds=%u session=%s\n",
        (int)pid, (unsigned long)base, r_fixed_count, R_INTERVAL_MS, R_SECONDS, directory);
    log_line("No game writes, remote calls, appearance changes, or process suspension.\n");
    while (!failed) {
        const uint64_t now = r_now();
        if (now - start >= (uint64_t)R_SECONDS * 1000000000ull || !access(stop, F_OK)) break;
        if (!same_process_alive(pid)) { log_line("ABORT: original process exited\n"); failed = 1; break; }
        if (!mdbg_copyout(pid, OUTFIT_CONTROL_STATE, &control, sizeof(control)) &&
            control.magic == OUTFIT_CONTROL_MAGIC && (control.mode || control.active)) {
            log_line("ABORT: experimental appearance control became active\n"); failed = 1; break;
        }
        if (sequence % 5 == 0) r_discover(pid, base);
        uint64_t watched[R_PAGES];
        unsigned pages = 0, records = 0;
        size_t used = 0;
        for (unsigned i = 0; i < R_PAGES; i++) {
            struct record_page *cache = &r_cache[i];
            if (!cache->address) continue;
            watched[pages++] = cache->address;
            uint8_t bytes[R_PAGE];
            const int rc = mdbg_copyout(pid, (intptr_t)cache->address, bytes, sizeof(bytes));
            if (rc) {
                if (cache->valid || cache->last_rc != rc) {
                    struct snapshot_record entry = {cache->address, R_PAGE, rc};
                    memcpy(r_frame_bytes + used, &entry, sizeof(entry)); used += sizeof(entry); records++;
                }
                cache->valid = 0; cache->last_rc = rc;
                continue;
            }
            for (unsigned off = 0; off < R_PAGE; off += R_BLOCK) {
                if (cache->valid && !memcmp(bytes + off, cache->bytes + off, R_BLOCK)) continue;
                struct snapshot_record entry = {cache->address + off, R_BLOCK, 0};
                memcpy(r_frame_bytes + used, &entry, sizeof(entry)); used += sizeof(entry);
                memcpy(r_frame_bytes + used, bytes + off, R_BLOCK); used += R_BLOCK; records++;
            }
            memcpy(cache->bytes, bytes, R_PAGE);
            cache->valid = 1; cache->last_rc = 0;
        }
        struct record_frame frame = {now, sequence, (uint16_t)pages, (uint16_t)records};
        const uint64_t frame_size = sizeof(frame) + pages * sizeof(uint64_t) + used;
        if (frame_size > R_LIMIT - total) { log_line("LIMIT: 256-MiB trace budget reached\n"); break; }
        failed = write_all(fd, &frame, sizeof(frame)) || write_all(fd, watched, pages * sizeof(uint64_t)) ||
                 write_all(fd, r_frame_bytes, used);
        if (failed) break;
        total += frame_size;
        sequence++;
        if (!ready && now - start >= UINT64_C(3000000000)) {
            ready = 1;
            log_line("RECORDING READY session=%s baseline_frames=%u pages=%u\n", directory, sequence, pages);
        }
        struct stat st;
        if (!stat(marker, &st) && (uint64_t)st.st_size != marker_size) {
            marker_size = (uint64_t)st.st_size;
            log_line("USER MARK elapsed_ms=%lu frame=%u bytes=%lu\n", (unsigned long)((now - start) / 1000000),
                sequence - 1, (unsigned long)marker_size);
        }
        if (now - last_log >= UINT64_C(5000000000)) {
            log_line("RECORDING elapsed_ms=%lu frames=%u pages=%u trace_bytes=%lu\n",
                (unsigned long)((now - start) / 1000000), sequence, pages, (unsigned long)total);
            last_log = now;
        }
        const uint64_t deadline = now + (uint64_t)R_INTERVAL_MS * 1000000;
        const uint64_t done = r_now();
        if (done < deadline) usleep((useconds_t)((deadline - done) / 1000));
    }
    close(fd);
    log_line("%s RECORDING frames=%u bytes=%lu elapsed_ms=%lu session=%s\n", failed ? "INCOMPLETE" : "COMPLETE",
        sequence, (unsigned long)total, (unsigned long)((r_now() - start) / 1000000), directory);
    fclose(log_file); log_file = NULL;
    return failed ? 1 : 0;
}
