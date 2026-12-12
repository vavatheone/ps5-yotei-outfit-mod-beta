#include <assert.h>
#include <stdio.h>
#include "watcher_policy.h"

int main(void) {
    /* Home screen / launch / loading must not install into an absent model. */
    assert(watcher_decide(0, 0, 0, 0, 0, 0) == WATCH_WAIT);
    assert(watcher_decide(1, 0, 0, 0, 0, 0) == WATCH_WAIT);
    assert(watcher_decide(1, 1, 0, 0, 0, 0) == WATCH_INSTALL);
    /* Never replace a callback that owns an active appearance. */
    assert(watcher_decide(1, 1, 1, 1, 1, 1) == WATCH_KEEP);
    assert(watcher_decide(1, 1, 1, 1, 0, 0) == WATCH_KEEP);
    /* An already armed, same-model hook is idempotent. A changed hero or a
     * disarmed callback needs configuration; a later process needs installation. */
    assert(watcher_decide(1, 1, 1, 0, 1, 1) == WATCH_KEEP);
    assert(watcher_decide(1, 1, 1, 0, 1, 0) == WATCH_INSTALL);
    assert(watcher_decide(1, 1, 1, 0, 0, 1) == WATCH_INSTALL);
    assert(watcher_decide(1, 1, 0, 0, 1, 1) == WATCH_INSTALL);
    assert(watcher_decide(0, 0, 1, 1, 1, 1) == WATCH_WAIT);
    puts("Watcher lifecycle policy: 10 checks passed");
    return 0;
}
