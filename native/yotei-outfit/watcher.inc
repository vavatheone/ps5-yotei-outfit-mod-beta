#include "watcher_policy.h"

#define WATCHER_DIR "/data/yotei-outfit"
#define WATCHER_STOP WATCHER_DIR "/watcher.stop"

static int watcher_stop_running(void) {
    const int lock = open(WATCHER_DIR "/watcher.lock", O_RDWR);
    if (lock < 0) return errno == ENOENT ? 0 : -1;
    if (!flock(lock, LOCK_EX | LOCK_NB)) { close(lock); return 0; }
    if (errno != EWOULDBLOCK && errno != EAGAIN) { close(lock); return -1; }
    const int stop = open(WATCHER_STOP, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (stop < 0) { close(lock); return -1; }
    close(stop);
    for (unsigned i = 0; i < 50; i++) {
        if (!flock(lock, LOCK_EX | LOCK_NB)) {
            puts("Resident Yotei watcher stopped before off/detach.");
            close(lock); return 0;
        }
        usleep(100000);
    }
    close(lock);
    puts("Watcher stop requested but not yet acknowledged; retry off/detach.");
    return -1;
}

struct watcher_identity { pid_t pid; uint64_t started_sec, started_usec; };

static int watcher_identity(pid_t pid, struct watcher_identity *identity) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid};
    union { struct kinfo_proc info; uint8_t bytes[8192]; } result;
    size_t size = sizeof(result);
    if (!pid || sysctl(mib, 4, &result, &size, NULL, 0) ||
        size < offsetof(struct kinfo_proc, ki_start) + sizeof(result.info.ki_start) ||
        result.info.ki_pid != pid || result.info.ki_stat == 5 || (result.info.ki_flag & 0x02000)) return 0;
    identity->pid = pid;
    identity->started_sec = (uint64_t)result.info.ki_start.tv_sec;
    identity->started_usec = (uint64_t)result.info.ki_start.tv_usec;
    return 1;
}
static int watcher_same(const struct watcher_identity *a, const struct watcher_identity *b) {
    return a->pid == b->pid && a->started_sec == b->started_sec && a->started_usec == b->started_usec;
}
static int watcher_main(void) {
    if (REQUEST_MODE != 13) { puts("Resident mode requires the standalone model launcher"); return 1; }
    signal(SIGPIPE, SIG_IGN);
    if (mkdir(WATCHER_DIR, 0777) && errno != EEXIST) return 1;
    const int lock = open(WATCHER_DIR "/watcher.lock", O_RDWR | O_CREAT, 0666);
    if (lock < 0) return 1;
    if (flock(lock, LOCK_EX | LOCK_NB)) {
        puts("Yotei outfit watcher is already running; no second watcher started.");
        close(lock); return 0;
    }
    if (unlink(WATCHER_STOP) && errno != ENOENT) { close(lock); return 1; }
    puts("Yotei outfit watcher started. Waiting for PPSA26344 / loaded adult Atsu.");
    fflush(stdout);
    /* The ELF loader connection can now close without affecting this process.
     * Keep diagnostics in a bounded-by-session log, not on its dead socket. */
    const int log = open(WATCHER_DIR "/watcher.log", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (log < 0 || dup2(log, STDOUT_FILENO) < 0 || dup2(log, STDERR_FILENO) < 0) {
        if (log >= 0) close(log);
        close(lock); return 1;
    }
    close(log);
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IOLBF, 0);
    /* Do not retain the loader connection through inherited standard streams. */
    (void)close(STDIN_FILENO);
    printf("WATCHER RUNNING own_pid=%d target=PPSA26344 interval_ms=1000\n", (int)getpid());
#if OUTFIT_MANAGER
    manager_start();
#endif
    struct watcher_identity observed = {0}, current = {0};
    unsigned ready_streak = 0, retry_ticks = 0, attempts = 0;
    int reported_waiting = 0, reported_ready = 0;
    unsigned log_ticks = 0;
    uint64_t candidate_hero = 0;
    while (access(WATCHER_STOP, F_OK)) {
        /* Avoid unlimited growth during unsupported-build/repeated-load waits. */
        if (++log_ticks >= 60) {
            struct stat log_state;
            if (!fstat(STDOUT_FILENO, &log_state) && log_state.st_size > (4 << 20)) {
                fflush(stdout); fflush(stderr);
                if (!ftruncate(STDOUT_FILENO, 0) && lseek(STDOUT_FILENO, 0, SEEK_SET) >= 0)
                    puts("WATCHER diagnostic log rotated at 4 MiB");
            }
            log_ticks = 0;
        }
        const pid_t pid = find_game();
        if (!watcher_identity(pid, &current)) {
            if (!reported_waiting) puts("WATCHER waiting for a running Yotei process");
            reported_waiting = 1; reported_ready = 0; ready_streak = 0; retry_ticks = 0;
            candidate_hero = 0;
#if OUTFIT_MANAGER
            manager_idle();
#endif
            sleep(1); continue;
        }
        if (!watcher_same(&observed, &current)) {
            observed = current; ready_streak = 0; retry_ticks = 0; attempts = 0;
            candidate_hero = 0; reported_ready = 0; reported_waiting = 0;
            printf("WATCHER detected Yotei pid=%d start=%lu.%06lu; waiting for supported model\n",
                (int)pid, (unsigned long)current.started_sec, (unsigned long)current.started_usec);
        }
        const uint64_t base = (uint64_t)kernel_dynlib_mapbase_addr(pid, 0);
        uint64_t pool = 0, hero = 0, vtable = 0, got = 0, mesh = 0, local = 0;
        uint32_t native_event = 0;
        struct outfit_control state;
        memset(&state, 0, sizeof(state));
        const int loaded = base == 0x400000 &&
            !rd(pid, base + 0x15af9a3, &pool, 8) && pool == UINT64_C(0x125800000) &&
            !rd(pid, base + OUTFIT_HERO_GLOBAL, &hero, 8) && hero >= UINT64_C(0x1000000000) &&
            hero < UINT64_C(0x1026bff000) && !rd(pid, hero, &vtable, 8) && vtable == base + OUTFIT_HERO_VTABLE &&
            !rd(pid, hero + 0x480, &mesh, 8) && mesh && !rd(pid, hero + 0x520, &local, 8) && local &&
            !rd(pid, base + OUTFIT_PAD_GOT, &got, 8) &&
            !rd(pid, base + 0x50927c0, &native_event, 4) &&
            !rd(pid, OUTFIT_CONTROL_STATE, &state, sizeof(state));
        const int attached = loaded && state.magic == OUTFIT_CONTROL_MAGIC && state.base == base && got == OUTFIT_CONTROL_CODE;
        int same_model = attached && state.revision >= OUTFIT_CONTROL_REVISION && state.model_preset_loaded &&
            state.model_hero == hero && state.model_mesh == mesh && state.model_local == local;
        /* Compare the complete resolved configuration after death/load, not
         * merely the actor pointer. This remains read-only while checking. */
        if (same_model && !state.model_active && !state.active) {
            struct outfit_control live = state;
            same_model = !model_configure(pid, base, &live, 0) &&
                live.model_info == state.model_info && live.model_source == state.model_source &&
                live.model_alias == state.model_alias && live.model_table == state.model_table &&
                live.model_effective == state.model_effective && live.model_bits == state.model_bits;
        }
        const enum watcher_action action = watcher_decide(1, loaded, attached,
            state.active || state.model_active, state.mode == OUTFIT_MODEL_TOGGLE, same_model);
        if (action == WATCH_KEEP) {
            if (!reported_ready) printf("WATCHER ready pid=%d; R3 + D-pad Right: spa; R3 + L1: chest 0 -> 1 -> 2 -> 0\n", (int)pid);
            reported_ready = 1; attempts = 0; ready_streak = 0;
        } else if (action == WATCH_INSTALL && !native_event) {
            reported_ready = 0;
            if (candidate_hero != hero) { candidate_hero = hero; ready_streak = 0; }
            ready_streak++;
            if (retry_ticks) retry_ticks--;
            if (ready_streak >= 2 && !retry_ticks) {
                struct outfit_control candidate = state;
                struct watcher_identity checked;
                /* Full group schema validation before installing even a passive
                 * callback; ensure that a relaunch has not replaced this PID. */
                if (!model_configure(pid, base, &candidate, 0) && watcher_identity(pid, &checked) &&
                    watcher_same(&checked, &observed) && find_game() == pid) {
                    printf("WATCHER installing/arming pid=%d attempt=%u\n", (int)pid, ++attempts);
                    const int rc = control_run();
                    printf("WATCHER install result=%d; awaiting verified callback state\n", rc);
                }
                retry_ticks = 4; ready_streak = 0;
            }
        } else {
            ready_streak = 0; candidate_hero = 0; reported_ready = 0;
        }
#if OUTFIT_MANAGER
        for (unsigned poll=0;poll<20 && access(WATCHER_STOP,F_OK);poll++) {
            manager_tick(pid,base,attached);
            if (attached && state.revision==OUTFIT_CONTROL_REVISION) torso_hotkey_poll(pid,base);
            usleep(50000);
        }
#else
        for (unsigned poll=0;poll<10 && access(WATCHER_STOP,F_OK);poll++) {
            if (attached && state.revision==OUTFIT_CONTROL_REVISION) torso_hotkey_poll(pid,base);
            usleep(100000);
        }
#endif
    }
    puts("WATCHER stopped by watcher.stop; any installed hotkey remains until game exit or explicit off/detach.");
    if (watcher_identity(observed.pid,&current) && watcher_same(&observed,&current)) {
        struct outfit_control state;
        if (!rd(observed.pid,OUTFIT_CONTROL_STATE,&state,sizeof(state)) &&
            state.magic==OUTFIT_CONTROL_MAGIC && state.revision==OUTFIT_CONTROL_REVISION) {
            (void)torso_state_word(observed.pid,offsetof(struct outfit_control,torso_enabled),0);
            if (!access(TORSO_SESSION,F_OK)) (void)torso_run(observed.pid,state.base,19);
        }
    }
    close(lock);
    return 0;
}
