#pragma once
#include <srvros/air61_read_window.h>

static inline bool pro112_budget_failure(const char *fault,const char *reason) {
    if (!fault) return false;
    while (*reason && *reason==*fault) { reason++; fault++; }
    return !*reason && !*fault;
}

/* A timed-out graphics sample can leave the boot framebuffer usable.
 * Only accept a clean refusal before the first mapping was published.
 * No graphics register access, second attempt or grant to the flip path. */
static inline bool pro112_wifi_use_framebuffer(const struct air61_read_series_result *series,
                                               const struct air61_read_pass_result *first) {
    const struct air61_window_result *w=&first->window;
    return series->state==AIR61_READ_REFUSED && !series->busy && series->started==1 &&
        w->state==AIR61_WINDOW_REFUSED && !w->claimed && !w->parent_attempts &&
        first->census.status==1 && !first->census.target_leaves &&
        !first->attempts && !first->reads &&
        w->frees==(unsigned)(!!w->frames[0]+!!w->frames[1]) &&
        (pro112_budget_failure(w->fault,"allocation-budget") ||
         pro112_budget_failure(w->fault,"publication-budget"));
}
