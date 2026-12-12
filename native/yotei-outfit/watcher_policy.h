#ifndef YOTEI_WATCHER_POLICY_H
#define YOTEI_WATCHER_POLICY_H
/* Pure lifecycle decision: leave an active appearance alone; reconfigure an
 * inactive callback when a scene has replaced its hero/model configuration. */
enum watcher_action { WATCH_WAIT, WATCH_KEEP, WATCH_INSTALL };
static inline enum watcher_action watcher_decide(int alive, int loaded, int attached,
                                                 int active, int armed, int same_model) {
    if (!alive) return WATCH_WAIT;
    if (attached && active) return WATCH_KEEP;
    if (!loaded) return WATCH_WAIT;
    if (attached && armed && same_model) return WATCH_KEEP;
    return WATCH_INSTALL;
}
#endif
