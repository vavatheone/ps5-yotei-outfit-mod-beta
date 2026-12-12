/* Standalone, read-only outfit research. No hooks, calls into the game, memory
 * writes, process suspension, wardrobe changes, or frame-generation code. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>

#define TITLE "PPSA26344"
#define OUTPUT "/data/yotei-outfit"
#define CHUNK 0x10000u
#define HEAP_BUDGET (UINT64_C(64) << 20)
#ifndef OUTFIT_MAP_ONLY
#define OUTFIT_MAP_ONLY 0
#endif
#ifndef OUTFIT_ARENA_ONLY
#define OUTFIT_ARENA_ONLY 0
#endif
#ifndef OUTFIT_TARGETS_ONLY
#define OUTFIT_TARGETS_ONLY 0
#endif
#ifndef OUTFIT_RECORDER
#define OUTFIT_RECORDER 0
#endif

typedef struct app_info { uint8_t bytes[0x60]; } app_info_t;
int sceKernelGetAppInfo(pid_t, app_info_t *);
static FILE *log_file;
static void log_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void log_line(const char *fmt, ...) {
    char text[768];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    fputs(text, stdout);
    fflush(stdout);
    if (log_file) { fputs(text, log_file); fflush(log_file); }
}
static pid_t find_title(void) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t n = 0;
    if (sysctl(mib, 4, NULL, &n, NULL, 0) || !n) return 0;
    n += n / 4;
    uint8_t *data = malloc(n);
    if (!data || sysctl(mib, 4, data, &n, NULL, 0)) { free(data); return 0; }
    pid_t found = 0;
    for (size_t at = 0; at + sizeof(int) <= n;) {
        const struct kinfo_proc *p = (const void *)(data + at);
        if (p->ki_structsize <= 0 || (size_t)p->ki_structsize > n - at) break;
        app_info_t app = {{0}};
        if (strstr(p->ki_comm, "eboot") && !sceKernelGetAppInfo(p->ki_pid, &app))
            for (unsigned j = 0; j + 9 <= sizeof(app); j++)
                if (!memcmp(app.bytes + j, TITLE, 9)) found = p->ki_pid;
        at += (size_t)p->ki_structsize;
    }
    free(data);
    return found;
}
static int write_all(int fd, const void *data, size_t bytes) {
    size_t at = 0;
    while (at < bytes) {
        const ssize_t n = write(fd, (const uint8_t *)data + at, bytes - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        at += (size_t)n;
    }
    return 0;
}
/* File: 32-byte header, then {u64 address,u32 size,i32 read_rc} followed by
 * size bytes only when read_rc==0. Missing/unreadable memory stays explicit. */
struct snapshot_header { char magic[8]; uint32_t version, pid; uint64_t base, time_ns; };
struct snapshot_record { uint64_t address; uint32_t size; int32_t rc; };
_Static_assert(sizeof(struct snapshot_header) == 32, "snapshot header ABI");
_Static_assert(sizeof(struct snapshot_record) == 16, "snapshot record ABI");
static uint64_t captured, unreadable;
static int same_process_alive(pid_t pid) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid};
    union { struct kinfo_proc info; uint8_t bytes[8192]; } state;
    size_t n = sizeof(state);
    if (sysctl(mib, 4, &state, &n, NULL, 0) || n < offsetof(struct kinfo_proc, ki_stat) + 1) return 0;
    return state.info.ki_pid == pid && state.info.ki_stat != 5 && !(state.info.ki_flag & 0x02000);
}
static int capture_range(pid_t pid, int fd, uintptr_t first, uintptr_t last) {
    static uint8_t bytes[CHUNK];
    log_line("RANGE [%#lx,%#lx) %lu MiB\n", (unsigned long)first, (unsigned long)last,
             (unsigned long)((last - first) >> 20));
    for (uintptr_t at = first; at < last;) {
        const size_t n = last - at > CHUNK ? CHUNK : (size_t)(last - at);
        if (!same_process_alive(pid)) { log_line("ABORT: original game process exited\n"); return -1; }
        struct snapshot_record record = {at, (uint32_t)n, 0};
        record.rc = mdbg_copyout(pid, (intptr_t)at, bytes, n);
        if (write_all(fd, &record, sizeof(record)) || (!record.rc && write_all(fd, bytes, n))) return -1;
        if (record.rc) unreadable += n;
        else captured += n;
        at += n;
    }
    return 0;
}
static int capture_heaps(pid_t pid, int fd) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, (int)pid};
    size_t bytes = 0;
    if (sysctl(mib, 4, NULL, &bytes, NULL, 0) || !bytes || bytes > (16u << 20)) {
        log_line("VM map unavailable (errno=%d)\n", errno);
        return OUTFIT_ARENA_ONLY || OUTFIT_MAP_ONLY ? -1 : 0;
    }
    bytes += bytes / 4;
    uint8_t *map = malloc(bytes);
    if (!map || sysctl(mib, 4, map, &bytes, NULL, 0)) { free(map); return -1; }
    uint64_t budget = HEAP_BUDGET;
    int arena_found = 0;
    for (size_t off = 0; off + sizeof(int) <= bytes;) {
        int size;
        memcpy(&size, map + off, sizeof(size));
        if (size < (int)(offsetof(struct kinfo_vmentry, kve_protection) + sizeof(int)) ||
            (size_t)size > bytes - off) break;
        struct kinfo_vmentry entry;
        memset(&entry, 0, sizeof(entry));
        memcpy(&entry, map + off, (size_t)size < sizeof(entry) ? (size_t)size : sizeof(entry));
        off += (size_t)size;
        if (OUTFIT_MAP_ONLY) {
            log_line("VM_MAP [%#lx,%#lx) prot=%x type=%d path=%.*s\n",
                (unsigned long)entry.kve_start, (unsigned long)entry.kve_end,
                entry.kve_protection, entry.kve_type, (int)sizeof(entry.kve_path), entry.kve_path);
            continue;
        }
        if (OUTFIT_ARENA_ONLY) {
            if (entry.kve_start != UINT64_C(0x1000000000)) continue;
            if ((entry.kve_protection & 7) != 3 || entry.kve_end <= entry.kve_start ||
                entry.kve_end - entry.kve_start > (UINT64_C(640) << 20)) {
                log_line("ABORT: arena mapping differs from the inspected writable, non-executable range\n");
                free(map);
                return -1;
            }
            arena_found = 1;
            log_line("ARENA mapping verified: [%#lx,%#lx) prot=%x type=%d\n",
                (unsigned long)entry.kve_start, (unsigned long)entry.kve_end,
                entry.kve_protection, entry.kve_type);
            if (capture_range(pid, fd, (uintptr_t)entry.kve_start, (uintptr_t)entry.kve_end)) {
                free(map);
                return -1;
            }
            break;
        }
        if ((entry.kve_protection & 3) != 3 || (entry.kve_protection & 4) ||
            entry.kve_start < UINT64_C(0x8000000000) || entry.kve_end > UINT64_C(0x9000000000) ||
            entry.kve_end <= entry.kve_start) continue;
        log_line("CPU_HEAP [%#lx,%#lx) prot=%x\n", (unsigned long)entry.kve_start,
            (unsigned long)entry.kve_end, entry.kve_protection);
        if (!budget) continue;
        uint64_t n = entry.kve_end - entry.kve_start;
        if (n > (UINT64_C(8) << 20)) n = UINT64_C(8) << 20;
        if (n > budget) n = budget;
        if (capture_range(pid, fd, (uintptr_t)entry.kve_start, (uintptr_t)(entry.kve_start + n))) { free(map); return -1; }
        budget -= n;
    }
    free(map);
    if (OUTFIT_ARENA_ONLY) {
        if (!arena_found) log_line("ABORT: inspected arena mapping is absent\n");
        return arena_found ? 0 : -1;
    }
    if (OUTFIT_MAP_ONLY) log_line("VM metadata only; no game memory ranges were captured.\n");
    else log_line("Heap coverage is bounded: at most 8 MiB per region, 64 MiB total; it is not a full process dump.\n");
    return 0;
}

/* Manifest: decimal PID, hexadecimal runtime base, then up to 128 distinct
 * 16-KiB-aligned pages. Validate every page before the first target read. */
static int capture_targets(pid_t pid, uintptr_t base, int fd) {
    FILE *manifest = fopen(OUTPUT "/targets.txt", "r");
    if (!manifest) { log_line("ABORT: targets.txt unavailable\n"); return -1; }
    unsigned expected_pid;
    unsigned long long expected_base;
    uint64_t pages[128];
    unsigned count = 0;
    if (fscanf(manifest, "%u %llx", &expected_pid, &expected_base) != 2 ||
        expected_pid != (unsigned)pid || expected_base != base) {
        fclose(manifest);
        log_line("ABORT: target manifest process identity differs\n");
        return -1;
    }
    unsigned long long page;
    int parsed;
    while ((parsed = fscanf(manifest, "%llx", &page)) == 1) {
        if (count == 128 || (page & 0x3fff) ||
            !((page >= base && page < base + 0x7180000u && page + 0x4000 <= base + 0x7180000u) ||
              (page >= UINT64_C(0x1000000000) && page < UINT64_C(0x1028000000)) ||
              (page >= UINT64_C(0x8000000000) && page < UINT64_C(0x9000000000)) ||
              /* Observed mesh vertex streams. Still require CPU-readable,
               * non-executable VM coverage for every requested page below. */
              (page >= UINT64_C(0x9000000000) && page < UINT64_C(0xa000000000)) ||
              /* Streamed clothing texture descriptors also resolve here.
               * Every target still needs readable/nonexec CPU VM coverage. */
              (page >= UINT64_C(0xa000000000) && page < UINT64_C(0xb000000000)))) {
            fclose(manifest);
            log_line("ABORT: invalid or excessive target page\n");
            return -1;
        }
        unsigned at = count;
        while (at && pages[at - 1] > page) { pages[at] = pages[at - 1]; at--; }
        if (at && pages[at - 1] == page) {
            fclose(manifest);
            log_line("ABORT: duplicate target page\n");
            return -1;
        }
        pages[at] = page;
        count++;
    }
    fclose(manifest);
    if (parsed != EOF || !count) { log_line("ABORT: empty or malformed target manifest\n"); return -1; }
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, (int)pid};
    size_t bytes = 0;
    if (sysctl(mib, 4, NULL, &bytes, NULL, 0) || !bytes || bytes > (16u << 20)) return -1;
    bytes += bytes / 4;
    uint8_t *map = malloc(bytes);
    if (!map || sysctl(mib, 4, map, &bytes, NULL, 0)) { free(map); return -1; }
    unsigned char valid[128] = {0};
    for (size_t off = 0; off + sizeof(int) <= bytes;) {
        int size;
        memcpy(&size, map + off, sizeof(size));
        if (size < (int)(offsetof(struct kinfo_vmentry, kve_protection) + sizeof(int)) ||
            (size_t)size > bytes - off) break;
        struct kinfo_vmentry entry;
        memset(&entry, 0, sizeof(entry));
        memcpy(&entry, map + off, (size_t)size < sizeof(entry) ? (size_t)size : sizeof(entry));
        off += (size_t)size;
        if (!(entry.kve_protection & 1) || (entry.kve_protection & 4)) continue;
        for (unsigned i = 0; i < count; i++)
            if (entry.kve_start <= pages[i] && pages[i] + 0x4000 <= entry.kve_end) valid[i] = 1;
    }
    free(map);
    for (unsigned i = 0; i < count; i++)
        if (!valid[i]) { log_line("ABORT: target page %#lx is not mapped readable/non-executable\n", (unsigned long)pages[i]); return -1; }
    log_line("TARGETS: %u pages, %u KiB; manifest PID/base verified\n", count, count * 16);
    for (unsigned i = 0; i < count; i++)
        if (capture_range(pid, fd, pages[i], pages[i] + 0x4000)) return -1;
    return 0;
}

#include "outfit_record.inc"

int main(void) {
    puts("Yotei outfit probe: independent READ-ONLY snapshot; launch the game normally first.");
    const pid_t pid = find_title();
    const uintptr_t base = pid ? (uintptr_t)kernel_dynlib_mapbase_addr(pid, 0) : 0;
    if (!pid || !base) { puts("Yotei is not running. No snapshot taken."); return 1; }
    /* Reject the known modified resource-pool state so the old FG regression
     * cannot contaminate outfit/component observations. This does not undo it. */
    uint64_t pool = 0;
    if (mdbg_copyout(pid, (intptr_t)(base + 0x15af9a3), &pool, sizeof(pool)) || pool != UINT64_C(0x125800000)) {
        puts("Game pool is not the original Yotei value. Close/relaunch without an FG payload, then use this probe.");
        return 1;
    }
    if (OUTFIT_RECORDER) return outfit_record_main(pid, base);
    if (mkdir(OUTPUT, 0777) && errno != EEXIST) return 1;
    char directory[128];
    unsigned number;
    for (number = 1; number < 10000; number++) {
        snprintf(directory, sizeof(directory), OUTPUT "/capture-%04u", number);
        if (mkdir(directory, 0777) == 0) break;
        if (errno != EEXIST) return 1;
    }
    if (number == 10000) return 1;
    char path[160];
    snprintf(path, sizeof(path), "%s/report.txt", directory);
    log_file = fopen(path, "w");
    if (!log_file) return 1;
    log_line("YOTEI OUTFIT CAPTURE %04u pid=%d base=%#lx original_pool=%#lx\n", number, (int)pid,
             (unsigned long)base, (unsigned long)pool);
    log_line("Keep the outfit/menu state unchanged until COMPLETE. Comparing separate captures requires the same game process.\n");
    if (OUTFIT_MAP_ONLY) log_line("MODE: VM metadata only (not an appearance-state snapshot)\n");
    if (OUTFIT_ARENA_ONLY) log_line("MODE: expanded arena only; compare with other arena captures\n");
    if (OUTFIT_TARGETS_ONLY) log_line("MODE: targeted read-only pages from targets.txt\n");
    snprintf(path, sizeof(path), "%s/memory.snap", directory);
    const int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) { fclose(log_file); return 1; }
    struct timespec now = {0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    struct snapshot_header header = {{'Y','O','U','T','F','I','T','1'}, 1, (uint32_t)pid, base,
        (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec};
    int rc = write_all(fd, &header, sizeof(header));
    if (!rc && !OUTFIT_MAP_ONLY && !OUTFIT_ARENA_ONLY && !OUTFIT_TARGETS_ONLY)
        rc = capture_range(pid, fd, base + 0x20ac000u, base + 0x7180000u);
    if (!rc) rc = OUTFIT_TARGETS_ONLY ? capture_targets(pid, base, fd) : capture_heaps(pid, fd);
    close(fd);
    log_line("%s: readable=%lu MiB unreadable=%lu MiB saved=%s\n", rc ? "INCOMPLETE" : "COMPLETE",
        (unsigned long)(captured >> 20), (unsigned long)(unreadable >> 20), directory);
    fclose(log_file);
    return rc ? 1 : 0;
}
