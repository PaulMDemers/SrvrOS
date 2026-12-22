/* Alternate wrapper semantics, not measured BCM4360 behavior. Relative
 * times start when the release reaches the wrapper. Before that point
 * the release experiment starts with both wrapper and core in reset. */
enum reporting { CORE_FEEDBACK, COMMAND_LATCH };
struct propagation {
    enum reporting reports;
    unsigned release_us, feedback_us, decision_gap_us;
    bool stuck;
    /* Offset from actual core release. Zero disables reassertion.
     * A zero width means persistent. Intervals are [begin, end). */
    unsigned reassert_us, width_us;
};

static bool core_reset_at(const struct propagation *p,uint64_t elapsed) {
    if(p->stuck || elapsed<p->release_us)return true;
    uint64_t since=elapsed-p->release_us;
    if(!p->reassert_us || since<p->reassert_us)return false;
    return !p->width_us || since-p->reassert_us<p->width_us;
}

/* Only this observation reaches the polling logic. A fresh load may
 * accurately read a command latch that never reports core state. */
static unsigned wrapper_reset_at(const struct propagation *p,uint64_t elapsed) {
    if(p->reports==COMMAND_LATCH)return 0;
    return elapsed<p->feedback_us || core_reset_at(p,elapsed-p->feedback_us);
}
