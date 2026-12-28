/* Resident outfit manager (OUTFIT_MANAGER=1 build of the watcher, mode 13).
 *
 * - R3 + L1 opens the PS5 browser on the local UI (the chord is already
 *   consumed by the input hook as torso_request).
 * - R3 + D-pad Left toggles the outfit system on/off (hook masks the chord,
 *   the manager reads it from the recorded button state).
 * - Keeps the selected outfit applied: re-applies the spa preset after
 *   cutscenes/respawns and re-runs the existing, separately built equip
 *   programs (setup = mode 36, equip = mode 38, detach = mode 40) through the
 *   local ELF loader whenever the garment is not on.
 * - Serves the UI and a small JSON API on port 8174.
 *
 * Outfits live in /data/yotei-outfit/outfits/<id>/outfit.txt (key=value:
 * name, desc, kind=naked|garment, chest=<preset the garment needs>, order)
 * with preview.jpg and, for garments, native-private-mesh.bin, setup.elf,
 * equip.elf, detach.elf built from the same tree as this manager. */
#if OUTFIT_MANAGER
#include <pthread.h>
#include <dirent.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "model_preset.h"
int sceSystemServiceLaunchWebBrowser(const char *uri);
int sceUserServiceInitialize(void *reserved);

#define MGR_DIR "/data/yotei-outfit"
#define MGR_PORT 8174
static volatile int mgr_port = MGR_PORT;
#define MGR_CFG MGR_DIR "/manager.cfg"
#define MGR_OUTFITS MGR_DIR "/outfits"
#define MGR_UI MGR_DIR "/ui"
#define MGR_EQUIP_STOP MGR_DIR "/equip.stop"
#define MGR_MAX 24
#define MGR_SESSION MGR_DIR "/resource-trace-session.bin"
/* Leading fields of struct resource_trace_session (resource_trace_loader.inc). */
struct mgr_session_head { uint64_t magic, pid, sec, usec; };

struct mgr_outfit { char id[40], name[64], desc[200], kind[16]; int chest, order; uint8_t hide[160], show[160]; };
enum { MGR_CHILD_SETUP = 1, MGR_CHILD_EQUIP = 2, MGR_CHILD_DETACH = 3 };
static struct {
    pthread_mutex_t lock;
    /* desired (UI + hotkeys, persisted) */
    int enabled, chest, autore; char outfit[40];
    struct mgr_outfit list[MGR_MAX]; int count;
    /* observed, for the UI */
    int game, attached, spa, equipped, busy, chest_active, native_event;
    char message[200];
    unsigned long revision;
} mgr = { .lock = PTHREAD_MUTEX_INITIALIZER, .enabled = 0, .chest = 0, .autore = 1, .outfit = "naked" };

static struct {
    volatile int running, equipped, failed, preflight, done, hero_changed;
    int kind; char outfit[40]; char last[200];
} mgr_child;

static uint64_t mgr_now_ms(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}
static void mgr_message(const char *text) {
    pthread_mutex_lock(&mgr.lock);
    if (strcmp(mgr.message, text)) { snprintf(mgr.message, sizeof(mgr.message), "%s", text); mgr.revision++;
        printf("MANAGER %s\n", text); }
    pthread_mutex_unlock(&mgr.lock);
}

/* ---------- configuration ---------- */
static void mgr_save(void) {
    FILE *f = fopen(MGR_CFG ".tmp", "w"); if (!f) return;
    fprintf(f, "enabled=%d\noutfit=%s\nchest=%d\nauto=%d\n", mgr.enabled, mgr.outfit, mgr.chest, mgr.autore);
    fclose(f); rename(MGR_CFG ".tmp", MGR_CFG);
}
static void mgr_trim(char *s) {
    size_t n = strlen(s); while (n && (s[n-1] == '\n' || s[n-1] == '\r' || s[n-1] == ' ')) s[--n] = 0;
}
static void mgr_load(void) {
    FILE *f = fopen(MGR_CFG, "r"); char line[256];
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        mgr_trim(line); char *eq = strchr(line, '='); if (!eq) continue; *eq++ = 0;
        if (!strcmp(line, "enabled")) mgr.enabled = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "chest")) { int c = atoi(eq); mgr.chest = c < 0 ? 0 : c > 2 ? 2 : c; }
        else if (!strcmp(line, "outfit")) snprintf(mgr.outfit, sizeof(mgr.outfit), "%s", eq);
        else if (!strcmp(line, "auto")) mgr.autore = atoi(eq) ? 1 : 0;
    }
    fclose(f);
}
static int mgr_id_ok(const char *id) {
    if (!*id || strlen(id) >= 40) return 0;
    for (const char *p = id; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_')) return 0;
    return 1;
}
static void mgr_scan(void) {
    struct mgr_outfit found[MGR_MAX]; int count = 0;
    DIR *dir = opendir(MGR_OUTFITS); struct dirent *e;
    while (dir && (e = readdir(dir)) && count < MGR_MAX) {
        if (!mgr_id_ok(e->d_name)) continue;
        char path[256]; snprintf(path, sizeof(path), MGR_OUTFITS "/%s/outfit.txt", e->d_name);
        FILE *f = fopen(path, "r"); if (!f) continue;
        struct mgr_outfit o; memset(&o, 0, sizeof(o));
        snprintf(o.id, sizeof(o.id), "%s", e->d_name); snprintf(o.name, sizeof(o.name), "%s", e->d_name);
        snprintf(o.kind, sizeof(o.kind), "garment"); o.chest = -1; o.order = 50;
        char line[320];
        while (fgets(line, sizeof(line), f)) {
            mgr_trim(line); char *eq = strchr(line, '='); if (!eq) continue; *eq++ = 0;
            if (!strcmp(line, "name")) snprintf(o.name, sizeof(o.name), "%s", eq);
            else if (!strcmp(line, "desc")) snprintf(o.desc, sizeof(o.desc), "%s", eq);
            else if (!strcmp(line, "kind")) snprintf(o.kind, sizeof(o.kind), "%s", eq);
            else if (!strcmp(line, "chest")) o.chest = atoi(eq);
            else if (!strcmp(line, "order")) o.order = atoi(eq);
            else if (!strcmp(line, "hide")) {   /* model groups hidden while worn, e.g. hide=8,10,64 */
                for (char *t = strtok(eq, ", "); t; t = strtok(NULL, ", ")) {
                    const int g = atoi(t); if (g >= 0 && g < (int)MODEL_PRESET_BITS) o.hide[g / 8] |= (uint8_t)(1u << (g % 8));
                }
            }
            else if (!strcmp(line, "show")) {   /* model groups shown with the spa look, e.g. show=321 (loads its memory) */
                for (char *t = strtok(eq, ", "); t; t = strtok(NULL, ", ")) {
                    const int g = atoi(t); if (g >= 0 && g < (int)MODEL_PRESET_BITS) o.show[g / 8] |= (uint8_t)(1u << (g % 8));
                }
            }
        }
        fclose(f); found[count++] = o;
    }
    if (dir) closedir(dir);
    for (int i = 1; i < count; i++)        /* insertion sort by order, then id */
        for (int j = i; j > 0 && (found[j].order < found[j-1].order ||
             (found[j].order == found[j-1].order && strcmp(found[j].id, found[j-1].id) < 0)); j--) {
            struct mgr_outfit t = found[j]; found[j] = found[j-1]; found[j-1] = t;
        }
    pthread_mutex_lock(&mgr.lock);
    memcpy(mgr.list, found, sizeof(found)); mgr.count = count; mgr.revision++;
    pthread_mutex_unlock(&mgr.lock);
}
static int mgr_find(const char *id, struct mgr_outfit *out) {
    pthread_mutex_lock(&mgr.lock);
    int hit = 0;
    for (int i = 0; i < mgr.count; i++) if (!strcmp(mgr.list[i].id, id)) { *out = mgr.list[i]; hit = 1; break; }
    pthread_mutex_unlock(&mgr.lock);
    return hit;
}

/* ---------- child equip programs through the local ELF loader ---------- */
struct mgr_spawn { int fd; FILE *log; };
static void *mgr_child_reader(void *opaque) {
    struct mgr_spawn *spawn = opaque; char buffer[2048], line[512]; size_t used = 0; ssize_t n;
    while ((n = recv(spawn->fd, buffer, sizeof(buffer), 0)) > 0) {
        if (spawn->log) { fwrite(buffer, 1, (size_t)n, spawn->log); fflush(spawn->log); }
        for (ssize_t i = 0; i < n; i++) {
            if (buffer[i] != '\n' && used < sizeof(line) - 1) { line[used++] = buffer[i]; continue; }
            line[used] = 0; used = 0;
            if (!line[0]) continue;
            if (!strncmp(line, "EQUIP ", 6) && strstr(line, " active;")) mgr_child.equipped = 1;
            else if (!strncmp(line, "EQUIP ", 6) && mgr_child.kind != MGR_CHILD_DETACH)
                snprintf(mgr_child.last, sizeof(mgr_child.last), "%s", line);
            if (strstr(line, "incomplete") || strstr(line, "refused") || strstr(line, "unavailable")) {
                mgr_child.failed = 1; snprintf(mgr_child.last, sizeof(mgr_child.last), "%s", line); }
            if (strstr(line, "preflight")) mgr_child.preflight = 1;
            if (strstr(line, "hero changed") || strstr(line, "slots replaced")) mgr_child.hero_changed = 1;
            printf("CHILD %s\n", line);
        }
    }
    close(spawn->fd); if (spawn->log) fclose(spawn->log); free(spawn);
    mgr_child.running = 0; mgr_child.done = 1;
    return NULL;
}
static int mgr_spawn_elf(const char *outfit, const char *file, int kind) {
    char path[256]; snprintf(path, sizeof(path), MGR_OUTFITS "/%s/%s", outfit, file);
    FILE *in = fopen(path, "rb"); if (!in) { printf("MANAGER missing %s\n", path); return 1; }
    fseek(in, 0, SEEK_END); const long size = ftell(in); fseek(in, 0, SEEK_SET);
    uint8_t *elf = size > 0 && size < (64l << 20) ? malloc((size_t)size) : NULL;
    if (!elf || fread(elf, 1, (size_t)size, in) != (size_t)size) { fclose(in); free(elf); return 1; }
    fclose(in);
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(9021) };
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (fd < 0 || connect(fd, (struct sockaddr *)&to, sizeof(to))) {
        if (fd >= 0) close(fd); free(elf); puts("MANAGER ELF loader unreachable on 127.0.0.1:9021"); return 1; }
    for (long off = 0; off < size;) {
        const ssize_t sent = send(fd, elf + off, (size_t)(size - off), 0);
        if (sent <= 0) { close(fd); free(elf); return 1; }
        off += sent;
    }
    free(elf);
    struct mgr_spawn *spawn = malloc(sizeof(*spawn));
    if (!spawn) { close(fd); return 1; }
    spawn->fd = fd; spawn->log = fopen(MGR_DIR "/manager-child.log", kind == MGR_CHILD_DETACH ? "a" : "w");
    memset((void *)&mgr_child, 0, sizeof(mgr_child));
    mgr_child.kind = kind; snprintf(mgr_child.outfit, sizeof(mgr_child.outfit), "%s", outfit);
    mgr_child.running = 1;
    pthread_t thread;
    if (pthread_create(&thread, NULL, mgr_child_reader, spawn)) { mgr_child.running = 0; close(fd); free(spawn); return 1; }
    pthread_detach(thread);
    printf("MANAGER started %s for %s\n", file, outfit);
    return 0;
}

/* ---------- game-side helpers (main thread only) ---------- */
static int mgr_copy_if_differs(const char *from, const char *to) {
    FILE *a = fopen(from, "rb"); if (!a) return 1;
    uint8_t x[4096], y[4096]; size_t nx = fread(x, 1, sizeof(x), a); fclose(a);
    FILE *b = fopen(to, "rb"); size_t ny = 0;
    if (b) { ny = fread(y, 1, sizeof(y), b); fclose(b); }
    if (nx == ny && !memcmp(x, y, nx)) return 0;
    FILE *o = fopen(MGR_DIR "/native-private-mesh.tmp", "wb"); if (!o) return 1;
    fwrite(x, 1, nx, o); fclose(o);
    return rename(MGR_DIR "/native-private-mesh.tmp", to);
}
static int mgr_session_current(pid_t pid) {
    struct mgr_session_head session; uint64_t sec, usec; int status;
    FILE *f = fopen(MGR_SESSION, "rb"); if (!f) return 0;
    const int valid = fread(&session, 1, sizeof(session), f) == sizeof(session); fclose(f);
    return valid && !torso_identity(pid, &sec, &usec, &status) && session.pid == (uint64_t)pid &&
        session.sec == sec && session.usec == usec;
}
/* A new game process leaves the previous process's journals behind; they
 * must be archived or setup/equip refuse. Only archive foreign journals. */
static void mgr_archive_stale(pid_t pid) {
    if (access(MGR_SESSION, F_OK) || mgr_session_current(pid)) return;
    char suffix[48]; snprintf(suffix, sizeof(suffix), ".ended-%lu", (unsigned long)time(NULL));
    static const char *const names[] = { "resource-trace-session.bin", "mesh-geometry-session.bin",
        "private-alpha-resource.bin", "draw-filter-session.bin", "private-alpha-bind-session.bin", "garment-active" };
    char from[256], to[320];
    for (unsigned i = 0; i < sizeof(names) / sizeof(*names); i++) {
        snprintf(from, sizeof(from), MGR_DIR "/%s", names[i]); snprintf(to, sizeof(to), "%s%s", from, suffix);
        if (!access(from, F_OK)) rename(from, to);
    }
    DIR *dir = opendir(MGR_DIR); struct dirent *e;
    while (dir && (e = readdir(dir))) {
        const size_t len = strlen(e->d_name);
        if (len != 28 || strncmp(e->d_name, "mesh-registration-", 18) || strcmp(e->d_name + len - 4, ".bin")) continue;
        snprintf(from, sizeof(from), MGR_DIR "/%s", e->d_name); snprintf(to, sizeof(to), "%s%s", from, suffix);
        rename(from, to);
    }
    if (dir) closedir(dir);
    puts("MANAGER archived journals of a previous game process");
}
static int mgr_garment_owner(pid_t pid) {
    FILE *marker = fopen(OUTFIT_GARMENT_ACTIVE, "r"); int owner = 0;
    if (marker) { if (fscanf(marker, "%d", &owner) != 1) owner = 0; fclose(marker); }
    return owner == (int)pid;
}
static int mgr_chest_set(pid_t pid, uint64_t base, unsigned wanted) {
    int selected = torso_current_preset();
    if (selected < 0) return 1;
    if ((unsigned)selected == wanted) return 0;
    (void)torso_state_word(pid, offsetof(struct outfit_control, torso_status), 1);
    struct torso_select_context context = { pid, base };
    const int rc = torso_select_preset((unsigned)selected, wanted, torso_select_native, &context);
    selected = torso_current_preset();
    const uint32_t active = selected >= 0 ? (uint32_t)selected : 0;
    (void)torso_state_word(pid, offsetof(struct outfit_control, torso_active), active);
    (void)torso_state_word(pid, offsetof(struct outfit_control, torso_status), rc ? 4u : (active ? 2u : 3u));
    printf("MANAGER chest preset %u -> %s\n", wanted, rc ? "failed" : "applied");
    return rc;
}
static void mgr_command(pid_t pid, uint32_t command) {
    (void)wr(pid, OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, command), &command, 4);
}
/* Launch on its own thread: the system call can block, and the reconcile
 * loop must keep running while the popup is open. */
static volatile int mgr_browser_busy;
static void *mgr_browser_thread(void *unused) {
    (void)unused;
    puts("MANAGER browser launch requested");
    char url[64]; snprintf(url, sizeof(url), "http://127.0.0.1:%d/", mgr_port);
    const int rc = sceSystemServiceLaunchWebBrowser(url);
    printf("MANAGER browser launch rc=%#x\n", (unsigned)rc);
    mgr_browser_busy = 0;
    return NULL;
}
static void mgr_open_ui(void) {
    if (mgr_browser_busy) return;
    mgr_browser_busy = 1;
    pthread_t thread;
    if (pthread_create(&thread, NULL, mgr_browser_thread, NULL)) { mgr_browser_busy = 0; return; }
    pthread_detach(thread);
}

/* ---------- reconcile loop (called every ~50 ms from the watcher) ---------- */
static struct {
    uint64_t hero, hero_since, event_seen, next_action, spa_sync_at, fail_until, stop_at, external_hero, last_removal;
    int switch_held, spa_held, stop_sent, stop_sent_by_user, failures, need_detach, spa_seen;
    unsigned removals;
    unsigned cand[16], cand_normal[16], ncand, trial, spa_attempt;
    uint8_t keep[160], keepval[160];   /* gear groups the game refuses to toggle: left as they are in the spa look */
    pid_t pid;
} mgr_run;

static void mgr_toggle(void) {
    pthread_mutex_lock(&mgr.lock); mgr.enabled = !mgr.enabled; mgr.revision++; const int on = mgr.enabled;
    mgr_save(); pthread_mutex_unlock(&mgr.lock);
    mgr_run.failures = 0; mgr_run.fail_until = 0; mgr_run.next_action = 0;
    mgr_run.removals = 0; mgr_run.last_removal = 0;
    printf("MANAGER outfit %s (R3 + D-pad Left)\n", on ? "ON" : "OFF");
}
/* Ask whichever equip program holds the garment (ours, or one left by an
 * earlier manager instance) to take it off; it removes the marker when done. */
static void mgr_request_stop(uint64_t now) {
    /* Keep the request present until the equip program exits: it can be
     * consumed or lost while that program is still starting up. */
    if (access(MGR_EQUIP_STOP, F_OK)) { FILE *f = fopen(MGR_EQUIP_STOP, "w"); if (f) fclose(f); }
    if (!mgr_run.stop_sent) { mgr_run.stop_sent = 1; mgr_run.stop_at = now; }
}
static void manager_idle(void) {
    pthread_mutex_lock(&mgr.lock);
    mgr.game = 0; mgr.attached = 0; mgr.spa = 0; mgr.equipped = 0; mgr.busy = 0;
    pthread_mutex_unlock(&mgr.lock);
    mgr_message("Waiting for Ghost of Yotei");
}
static void manager_tick(pid_t pid, uint64_t base, int attached) {
    const uint64_t now = mgr_now_ms();
    struct outfit_control s; uint64_t hero = 0; uint32_t native_event = 0;
    if (rd(pid, OUTFIT_CONTROL_STATE, &s, sizeof(s)) || s.magic != OUTFIT_CONTROL_MAGIC ||
        rd(pid, base + OUTFIT_HERO_GLOBAL, &hero, 8) || rd(pid, base + 0x50927c0, &native_event, 4)) attached = 0;
    if (mgr_run.pid != pid) {
        memset(&mgr_run, 0, sizeof(mgr_run)); mgr_run.pid = pid;
        mgr_archive_stale(pid);
        { uint64_t sec = 0, usec = 0; int status = 0;      /* chest journal of an earlier game */
          if (!torso_identity(pid, &sec, &usec, &status)) torso_expire_dead_session(pid, sec, usec); }
    }
    const int armed = attached && s.mode == OUTFIT_MODEL_TOGGLE && s.revision == OUTFIT_CONTROL_REVISION;
    if (armed) {
        /* hotkeys from the recorded pad state */
        const int sw = (s.buttons & OUTFIT_SWITCH_CHORD) == OUTFIT_SWITCH_CHORD;
        if (sw && !mgr_run.switch_held) mgr_toggle();
        mgr_run.switch_held = sw;
        const int spa_chord = (s.buttons & OUTFIT_CHORD) == OUTFIT_CHORD;
        if (spa_chord && !mgr_run.spa_held) mgr_run.spa_sync_at = now + 700;
        mgr_run.spa_held = spa_chord;
        /* R3 + L1 is the menu only: never a chest-size step (the manager sets
         * the chest itself before an equip program starts). */
        if (s.torso_request != s.torso_ack) {
            (void)torso_state_word(pid, offsetof(struct outfit_control, torso_ack), s.torso_request);
            s.torso_ack = s.torso_request;
            mgr_open_ui();
        }
    }
    const int equipped = (mgr_child.running && mgr_child.equipped) || mgr_garment_owner(pid);
    pthread_mutex_lock(&mgr.lock);
    mgr.game = 1; mgr.attached = armed; mgr.spa = armed && s.active; mgr.equipped = equipped;
    mgr.busy = mgr_child.running && !mgr_child.equipped; mgr.native_event = native_event != 0;
    { const int c = torso_current_preset(); mgr.chest_active = c < 0 ? 0 : c; }
    const int enabled = mgr.enabled, chest = mgr.chest, autore = mgr.autore; char want[40]; snprintf(want, sizeof(want), "%s", mgr.outfit);
    pthread_mutex_unlock(&mgr.lock);
    if (!armed) { mgr_message("Game found; waiting for the input hook (move the controller)"); return; }

    /* R3 + D-pad Right still toggles the raw spa preset: follow it. */
    if (mgr_run.spa_sync_at && now >= mgr_run.spa_sync_at && !mgr_child.running) {
        mgr_run.spa_sync_at = 0;
        if ((s.active != 0) != (enabled != 0)) mgr_toggle();
        return;
    }
    /* child finished: classify */
    if (mgr_child.done) {
        mgr_child.done = 0; (void)unlink(MGR_EQUIP_STOP);
        uint64_t retry_delay = 800;
        /* Our equip program has exited: a clean exit removes the marker, so
         * one left behind (e.g. "hero changed" after a teleport) is stale. */
        if (mgr_garment_owner(pid)) { (void)unlink(OUTFIT_GARMENT_ACTIVE); puts("MANAGER cleared the marker left by the exited equip program"); }
        mgr_run.stop_sent_by_user = mgr_run.stop_sent; mgr_run.stop_sent = 0;
        if (mgr_child.kind == MGR_CHILD_DETACH) mgr_run.need_detach = 0;
        else if (mgr_child.equipped) {
            mgr_run.failures = 0;
            /* teleport / death / respawn / load replaced the character: the old
             * one keeps a stale binding mark, so clean up first (mode 40). */
            if (mgr_child.hero_changed) mgr_run.need_detach = 1;
            if (!autore && enabled && !mgr_run.stop_sent_by_user) {
                pthread_mutex_lock(&mgr.lock); mgr.enabled = 0; mgr.revision++; mgr_save(); pthread_mutex_unlock(&mgr.lock);
                mgr_message("Outfit removed by the game; auto re-apply is off (R3 + D-pad Left to put it back)");
                mgr_run.next_action = now + 1500; return;
            }
            if (enabled && !mgr_run.stop_sent_by_user) {
                /* Keep a burst of game-side removals from burning a new mesh
                 * generation and six handles every second. */
                if (mgr_run.last_removal && now >= mgr_run.last_removal && now - mgr_run.last_removal < 12000 &&
                    mgr_run.removals < 8) mgr_run.removals++;
                else mgr_run.removals = 1;
                mgr_run.last_removal = now;
                if (mgr_run.removals >= 3) {
                    retry_delay = 4000ull * (uint64_t)(mgr_run.removals - 2);
                    if (retry_delay > 12000) retry_delay = 12000;
                }
                char text[240];
                snprintf(text, sizeof(text), "Outfit removed by the game (%.130s); will re-apply", mgr_child.last[0] ? mgr_child.last : "cutscene/respawn");
                mgr_message(text);
            } else {
                mgr_run.removals = 0;
                mgr_message("Outfit removed by the game (cutscene/respawn); will re-apply");
            }
        }
        else if (mgr_child.failed) {
            mgr_run.failures++;
            if (mgr_child.kind == MGR_CHILD_EQUIP && mgr_child.preflight) mgr_run.need_detach = 1;
            const unsigned wait = mgr_run.failures >= 6 ? 60000u : mgr_run.failures == 1 ? 1000u : 4000u * (unsigned)mgr_run.failures;
            mgr_run.fail_until = now + wait;
            char text[240]; snprintf(text, sizeof(text), "Equip failed (%d): %.150s", mgr_run.failures, mgr_child.last);
            mgr_message(text);
        }
        mgr_run.next_action = now + retry_delay;
    }
    const int external = !mgr_child.running && mgr_garment_owner(pid);
    if (mgr_run.stop_sent && !mgr_child.running) {
        if (!external) {                       /* an outside equip program finished */
            (void)unlink(MGR_EQUIP_STOP); mgr_run.stop_sent = 0; mgr_run.next_action = now + 1500;
        } else if (now - mgr_run.stop_at > 8000) {
            /* Nothing answered equip.stop: no equip program is holding it. */
            (void)unlink(MGR_EQUIP_STOP); (void)unlink(OUTFIT_GARMENT_ACTIVE); mgr_run.stop_sent = 0;
            mgr_message("Cleared a stale outfit marker");
            mgr_run.next_action = now + 1000; return;
        }
    }
    if (hero != mgr_run.hero) { mgr_run.hero = hero; mgr_run.hero_since = now; }
    if (native_event) mgr_run.event_seen = now;
    const int stable = !native_event && now - mgr_run.hero_since > 3000 && now - mgr_run.event_seen > 2000;
    struct mgr_outfit outfit;
    if (!mgr_find(want, &outfit)) { memset(&outfit, 0, sizeof(outfit)); snprintf(outfit.kind, sizeof(outfit.kind), "naked"); }
    const int garment = !strcmp(outfit.kind, "garment");

    if (!enabled) {
        mgr_run.spa_seen = 0;
        if (mgr_child.running || external) {
            mgr_request_stop(now);
            mgr_message("Turning off: removing the outfit"); return;
        }
        if (now < mgr_run.next_action) return;
        if (s.model_active && !s.command && !native_event) {
            mgr_command(pid, OUTFIT_CMD_MODEL_ON); mgr_run.next_action = now + 2500;
            mgr_message("Turning off: restoring the normal look"); return;
        }
        mgr_message("Off (R3 + D-pad Left to turn on)");
        return;
    }
    if (mgr_child.running) {
        if (garment && !strcmp(mgr_child.outfit, want) && mgr_run.stop_sent && !access(MGR_EQUIP_STOP, F_OK)) {
            /* turned back on before the pending stop was taken: withdraw it */
            (void)unlink(MGR_EQUIP_STOP); mgr_run.stop_sent = 0;
        }
        if ((!garment || strcmp(mgr_child.outfit, want)) && (mgr_child.equipped || mgr_run.stop_sent)) {
            mgr_request_stop(now);
            mgr_message("Switching outfit");
        } else if (mgr_child.equipped) mgr_message("Outfit on");
        else mgr_message("Putting the outfit on");
        return;
    }
    if (!external) mgr_run.external_hero = 0;
    else if (!mgr_run.external_hero) mgr_run.external_hero = hero;
    if (external) {
        /* worn by an equip program this instance did not start: keep it only
         * while a garment outfit is selected and the character is the same */
        if (!garment || hero != mgr_run.external_hero) {
            if (hero != mgr_run.external_hero) mgr_run.need_detach = 1;
            mgr_request_stop(now); mgr_message("Switching outfit");
        }
        else mgr_message("Outfit on");
        return;
    }
    if (native_event) { mgr_message("Cutscene/appearance event: waiting"); return; }
    if (!stable || now < mgr_run.next_action) return;
    if (!s.active && !s.model_active && !s.command && s.model_status == 5 && s.model_count <= OUTFIT_MODEL_GROUP_MAX &&
        mgr_run.spa_attempt && mgr_run.trial <= mgr_run.ncand) {
        mgr_run.spa_attempt = 0;
        /* the spa switch was rolled back because one group would not toggle (e.g. a weapon the
         * game keeps shown). Find it: leave one non-body group of the delta alone at a time,
         * then (last resort) all of them. Armour groups keep being hidden. */
        static const unsigned body[] = { 8, 10, 20, 22, 32, 34, 36, 38, 44, 50, 64, 321, 1119, 1121 };
        if (!mgr_run.ncand) {
            for (unsigned i = 0; i < s.model_count && mgr_run.ncand < 16; i++) {
                const unsigned ix = s.model_target[i].index; int is_body = 0;
                for (unsigned b = 0; b < sizeof(body) / sizeof(body[0]); b++) if (body[b] == ix) is_body = 1;
                if (is_body || ix >= 160 * 8) continue;
                mgr_run.cand_normal[mgr_run.ncand] = s.model_target[i].normal; mgr_run.cand[mgr_run.ncand++] = ix;
            }
            mgr_run.trial = 0;
        } else mgr_run.trial++;
        memset(mgr_run.keep, 0, sizeof(mgr_run.keep)); memset(mgr_run.keepval, 0, sizeof(mgr_run.keepval));
        char line[200];
        for (unsigned k = 0; k < mgr_run.ncand; k++) {
            if (mgr_run.trial < mgr_run.ncand && k != mgr_run.trial) continue;
            const unsigned ix = mgr_run.cand[k];
            mgr_run.keep[ix / 8] |= (uint8_t)(1u << (ix % 8));
            if (mgr_run.cand_normal[k]) mgr_run.keepval[ix / 8] |= (uint8_t)(1u << (ix % 8));
        }
        if (mgr_run.ncand) {
            if (mgr_run.trial < mgr_run.ncand) snprintf(line, sizeof(line), "Spa switch refused; trying with group %u left as is", mgr_run.cand[mgr_run.trial]);
            else snprintf(line, sizeof(line), "Spa switch refused; leaving all %u gear groups as they are", mgr_run.ncand);
            printf("MANAGER %s\n", line); fflush(stdout);
        }
    }
    {   /* per-outfit hidden body groups: spa preset + outfit.hide, written only while spa is off */
        uint8_t want_flags[160], cur[160]; const uint64_t at = OUTFIT_CONTROL_STATE + offsetof(struct outfit_control, model_preset_flags);
        for (unsigned i = 0; i < 160; i++) want_flags[i] = (uint8_t)((model_preset_flags[i] | (garment ? outfit.hide[i] : 0)) & ~(garment ? outfit.show[i] : 0));
        for (unsigned i = 0; i < 160; i++) want_flags[i] = (uint8_t)((want_flags[i] & ~mgr_run.keep[i]) | (mgr_run.keepval[i] & mgr_run.keep[i]));
        if (s.model_preset_loaded == 1 && !rd(pid, at, cur, sizeof(cur)) && memcmp(cur, want_flags, sizeof(cur))) {
            if (s.model_active) {
                if (!s.command) { mgr_command(pid, OUTFIT_CMD_MODEL_ON); mgr_run.next_action = now + 800; }
                mgr_run.spa_seen = 0;   /* our own off/on cycle, not the game restoring the look */
                mgr_message("Updating hidden body parts"); return;
            }
            if (wr(pid, at, want_flags, sizeof(want_flags))) { mgr_run.next_action = now + 2000; return; }
        }
    }
    if (!s.active) {
        if (mgr_run.spa_seen && !autore) {
            mgr_run.spa_seen = 0;
            pthread_mutex_lock(&mgr.lock); mgr.enabled = 0; mgr.revision++; mgr_save(); pthread_mutex_unlock(&mgr.lock);
            mgr_message("The game restored the normal look; auto re-apply is off");
            return;
        }
        if (!s.command && !s.model_active) {
            mgr_command(pid, OUTFIT_CMD_MODEL_ON); mgr_run.next_action = now + 600; mgr_run.spa_attempt = 1;
            mgr_message("Applying the base (spa) look");
        }
        return;
    }
    mgr_run.spa_seen = 1;
    if (!garment) {
        if (mgr_chest_set(pid, base, (unsigned)chest)) mgr_run.next_action = now + 5000;
        mgr_message("Naked look on");
        return;
    }
    if (now < mgr_run.fail_until) return;
    /* garment: the chest the garment was built for, the matching packet, then setup or equip */
    if (outfit.chest >= 0 && mgr_chest_set(pid, base, (unsigned)outfit.chest)) { mgr_run.next_action = now + 5000; return; }
    char packet[256]; snprintf(packet, sizeof(packet), MGR_OUTFITS "/%s/native-private-mesh.bin", outfit.id);
    if (mgr_copy_if_differs(packet, MGR_DIR "/native-private-mesh.bin")) { mgr_message("Outfit packet missing"); mgr_run.next_action = now + 10000; return; }
    (void)unlink(MGR_EQUIP_STOP);
    int rc;
    if (!mgr_session_current(pid)) rc = mgr_spawn_elf(outfit.id, "setup.elf", MGR_CHILD_SETUP);
    else if (mgr_run.need_detach) rc = mgr_spawn_elf(outfit.id, "detach.elf", MGR_CHILD_DETACH);
    else rc = mgr_spawn_elf(outfit.id, "equip.elf", MGR_CHILD_EQUIP);
    mgr_run.next_action = now + (rc ? 10000 : 2000);
    mgr_message(rc ? "Could not start the equip program" : "Putting the outfit on");
}

/* ---------- HTTP UI ---------- */
static void mgr_json_string(char **p, char *end, const char *s) {
    if (*p < end) *(*p)++ = '"';
    for (; *s && *p < end - 2; s++) {
        if (*s == '"' || *s == '\\') { *(*p)++ = '\\'; *(*p)++ = *s; }
        else if ((unsigned char)*s >= 0x20) *(*p)++ = *s;
    }
    if (*p < end) *(*p)++ = '"';
}
static size_t mgr_state_json(char *out, size_t cap) {
    char *p = out, *end = out + cap - 64;
    pthread_mutex_lock(&mgr.lock);
    p += snprintf(p, (size_t)(end - p), "{\"enabled\":%d,\"chest\":%d,\"auto\":%d,\"outfit\":", mgr.enabled, mgr.chest, mgr.autore);
    mgr_json_string(&p, end, mgr.outfit);
    p += snprintf(p, (size_t)(end - p), ",\"game\":%d,\"attached\":%d,\"spa\":%d,\"equipped\":%d,\"busy\":%d,"
        "\"chest_active\":%d,\"event\":%d,\"revision\":%lu,\"message\":", mgr.game, mgr.attached, mgr.spa,
        mgr.equipped, mgr.busy, mgr.chest_active, mgr.native_event, mgr.revision);
    mgr_json_string(&p, end, mgr.message);
    p += snprintf(p, (size_t)(end - p), ",\"outfits\":[");
    for (int i = 0; i < mgr.count && p < end - 600; i++) {
        p += snprintf(p, (size_t)(end - p), "%s{\"id\":", i ? "," : "");
        mgr_json_string(&p, end, mgr.list[i].id); p += snprintf(p, (size_t)(end - p), ",\"name\":");
        mgr_json_string(&p, end, mgr.list[i].name); p += snprintf(p, (size_t)(end - p), ",\"desc\":");
        mgr_json_string(&p, end, mgr.list[i].desc); p += snprintf(p, (size_t)(end - p), ",\"kind\":");
        mgr_json_string(&p, end, mgr.list[i].kind);
        p += snprintf(p, (size_t)(end - p), ",\"fixed_chest\":%d}", mgr.list[i].chest);
    }
    p += snprintf(p, (size_t)(end - p), "]}");
    pthread_mutex_unlock(&mgr.lock);
    return (size_t)(p - out);
}
static void mgr_send(int fd, const char *status, const char *type, const void *body, size_t size) {
    char head[256];
    const int n = snprintf(head, sizeof(head), "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
        "Cache-Control: no-store\r\nConnection: close\r\n\r\n", status, type, size);
    (void)send(fd, head, (size_t)n, 0);
    for (size_t off = 0; off < size;) { const ssize_t s = send(fd, (const char *)body + off, size - off, 0); if (s <= 0) break; off += (size_t)s; }
}
static void mgr_send_file(int fd, const char *path, const char *type) {
    FILE *f = fopen(path, "rb");
    if (!f) { mgr_send(fd, "404 Not Found", "text/plain", "missing", 7); return; }
    fseek(f, 0, SEEK_END); const long size = ftell(f); fseek(f, 0, SEEK_SET);
    char *data = size > 0 && size < (8l << 20) ? malloc((size_t)size) : NULL;
    if (!data || fread(data, 1, (size_t)size, f) != (size_t)size) { fclose(f); free(data); mgr_send(fd, "500 Error", "text/plain", "read", 4); return; }
    fclose(f); mgr_send(fd, "200 OK", type, data, (size_t)size); free(data);
}
static int mgr_query(const char *query, const char *key, char *out, size_t cap) {
    const size_t k = strlen(key);
    for (const char *p = query; p && *p; p = strchr(p, '&') ? strchr(p, '&') + 1 : NULL) {
        if (!strncmp(p, key, k) && p[k] == '=') {
            size_t n = 0; for (p += k + 1; *p && *p != '&' && *p != ' ' && n < cap - 1; p++) out[n++] = *p;
            out[n] = 0; return 1;
        }
    }
    return 0;
}
static void mgr_handle(int fd) {
    char req[4096]; ssize_t n = recv(fd, req, sizeof(req) - 1, 0);
    if (n <= 0) return;
    req[n] = 0;
    char method[8] = {0}, target[512] = {0};
    if (sscanf(req, "%7s %511s", method, target) != 2) return;
    char *query = strchr(target, '?'); if (query) *query++ = 0;
    static char body[64 << 10];
    if (!strcmp(target, "/") || !strcmp(target, "/index.html")) { mgr_send_file(fd, MGR_UI "/index.html", "text/html; charset=utf-8"); return; }
    if (!strcmp(target, "/api/state")) { const size_t size = mgr_state_json(body, sizeof(body)); mgr_send(fd, "200 OK", "application/json", body, size); return; }
    if (!strcmp(target, "/api/set") && query) {
        char value[48];
        pthread_mutex_lock(&mgr.lock);
        if (mgr_query(query, "enabled", value, sizeof(value))) mgr.enabled = atoi(value) ? 1 : 0;
        if (mgr_query(query, "auto", value, sizeof(value))) mgr.autore = atoi(value) ? 1 : 0;
        if (mgr_query(query, "chest", value, sizeof(value))) { const int c = atoi(value); if (c >= 0 && c <= 2) mgr.chest = c; }
        if (mgr_query(query, "outfit", value, sizeof(value)) && mgr_id_ok(value)) {
            for (int i = 0; i < mgr.count; i++) if (!strcmp(mgr.list[i].id, value)) { snprintf(mgr.outfit, sizeof(mgr.outfit), "%s", value); break; }
        }
        mgr.revision++; mgr_save();
        pthread_mutex_unlock(&mgr.lock);
        mgr_run.failures = 0; mgr_run.fail_until = 0; mgr_run.next_action = 0;
        mgr_run.removals = 0; mgr_run.last_removal = 0;
        const size_t size = mgr_state_json(body, sizeof(body)); mgr_send(fd, "200 OK", "application/json", body, size); return;
    }
    if (!strcmp(target, "/api/log") && query) {          /* UI diagnostics */
        char m[200]; if (mgr_query(query, "m", m, sizeof(m))) printf("UI %s\n", m);
        mgr_send(fd, "204 No Content", "text/plain", "", 0); return;
    }
    if (!strcmp(target, "/api/open")) { mgr_open_ui(); mgr_send(fd, "200 OK", "text/plain", "ok", 2); return; }
    if (!strcmp(target, "/api/rescan")) { mgr_scan(); const size_t size = mgr_state_json(body, sizeof(body)); mgr_send(fd, "200 OK", "application/json", body, size); return; }
    if (!strncmp(target, "/preview/", 9) && mgr_id_ok(target + 9)) {
        char path[256]; snprintf(path, sizeof(path), MGR_OUTFITS "/%s/preview.jpg", target + 9);
        mgr_send_file(fd, path, "image/jpeg"); return;
    }
    if (!strncmp(target, "/ui/", 4) && !strstr(target, "..")) {
        char path[256]; snprintf(path, sizeof(path), MGR_UI "/%s", target + 4);
        const char *type = strstr(path, ".png") ? "image/png" : strstr(path, ".svg") ? "image/svg+xml" :
            strstr(path, ".js") ? "text/javascript" : strstr(path, ".css") ? "text/css" : "application/octet-stream";
        mgr_send_file(fd, path, type); return;
    }
    mgr_send(fd, "404 Not Found", "text/plain", "not found", 9);
}
static void *mgr_http(void *unused) {
    (void)unused;
    for (;;) {
        int server = -1;
        /* A suspended earlier instance can keep 8174 bound: use the next free port. */
        for (int port = MGR_PORT; port < MGR_PORT + 6 && server < 0; port++) {
            server = socket(AF_INET, SOCK_STREAM, 0); int one = 1;
            setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
            struct sockaddr_in at = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
            at.sin_addr.s_addr = htonl(INADDR_ANY);
            if (server >= 0 && !bind(server, (struct sockaddr *)&at, sizeof(at)) && !listen(server, 8)) mgr_port = port;
            else { if (server >= 0) close(server); server = -1; }
        }
        if (server < 0) { puts("MANAGER http bind failed; retrying"); sleep(5); continue; }
        printf("MANAGER UI on port %d\n", mgr_port);
        for (;;) {
            const int client = accept(server, NULL, NULL);
            if (client < 0) { if (errno == EINTR) continue; break; }
            struct timeval tv = { 5, 0 }; setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            mgr_handle(client); close(client);
        }
        close(server); sleep(1);
    }
    return NULL;
}
static void manager_start(void) {
    printf("MANAGER user service init rc=%#x\n", (unsigned)sceUserServiceInitialize(NULL));
    mgr_load(); mgr_scan();
    pthread_t thread;
    if (!pthread_create(&thread, NULL, mgr_http, NULL)) pthread_detach(thread);
    printf("MANAGER started: enabled=%d outfit=%s chest=%d outfits=%d\n", mgr.enabled, mgr.outfit, mgr.chest, mgr.count);
}
#endif
