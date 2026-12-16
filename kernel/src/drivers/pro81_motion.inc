/* Fixed-mode Sandy Bridge backend. Keep the display pin and wake
 * request throughout each session. Only the staging image is linear. */
enum { COLS = 10, ROWS = 100, TILE_W = 128, TILE_H = 8,
       SWIZZLE = 1u << 13, MOTION_FRAMES = 160 };
_Static_assert(COLS * ROWS == PAGES && TILE_W * TILE_H * 4 == 4096, "X tile geometry");

static struct {
    bool ready, active, fault;
#ifdef SRVROS_PRO81_NORMAL
    uint64_t sleeping_pid;
    unsigned resumes;
#endif
    uint16_t dirty[2][ROWS];
    uint32_t front, frames, first, last, gaps, max_gap, tiles;
    uint64_t started, elapsed;
#if SRVROS_PRO81_PRIVATE == 7
    unsigned begins, ends, streak, longest;
    uint64_t previous_us, streak_us, longest_us;
#endif
} motion;

static bool motion_fail(void) {
    motion.fault = true;
    return false;
}

static bool motion_prepare(uint64_t physical, uint32_t width, uint32_t height) {
    if (motion.ready || physical != APERTURE || width != 1280 || height != 800 ||
        trial.written) return false;
#ifdef SRVROS_PRO81_NORMAL
    if (trial.awake || !trial.published || !trial.mapped) return false;
#else
    if (!trial.awake || !route(0, trial.flips)) return false;
#endif
    motion.ready = true;
    return true;
}

static bool motion_available(void) { return motion.ready && !motion.fault; }
static bool motion_active(void) { return motion.active; }

/* Each surface must absorb all changes since its own last presentation. */
static void motion_damage(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!motion.active || !w || !h || x >= 1280 || y >= 800 || w > 1280-x || h > 800-y) return;
    uint16_t mask = 0;
    for (unsigned col = x/TILE_W; col <= (x+w-1)/TILE_W; col++) mask |= 1u << col;
    for (unsigned row = y/TILE_H; row <= (y+h-1)/TILE_H; row++) {
        motion.dirty[0][row] |= mask;
        motion.dirty[1][row] |= mask;
    }
}

#ifdef SRVROS_PRO81_NORMAL
/* Console use may span an arbitrary interval. Trust no register sample
 * across it. Only touch the wake register after checking the whole view. */
static bool session_wake(void) {
    if (!held() || trial.awake || trial.written || motion.active || motion.front ||
        trial.latched != trial.arms || !framebuffer(trial.fb, trial.root)) return false;
    for (unsigned i = 0; i < trial.mapped; ++i)
        if (!page_ok(trial.offsets[i])) return false;
    if (!route(0, trial.flips) || RD(FORCE) || RD(ACK)) return false;
    request_wake(true);
    trial.awake = wake_ack(true);
    return trial.awake;
}
#endif

static bool motion_begin(void) {
#ifdef SRVROS_PRO81_NORMAL
    DESKTOP_PHASE("session-wake");
    if (!motion_available() || !session_wake()) return motion_fail();
#endif
    if (!motion_available() || motion.active || motion.front || trial.written ||
        !engines_idle() || !route(0, trial.flips) || !census(false) || !bind()) return motion_fail();
    motion.frames = motion.tiles = motion.gaps = motion.max_gap = 0;
#if SRVROS_PRO81_PRIVATE == 7
    motion.begins++;
    motion.streak = motion.longest = motion.streak_us = motion.longest_us = 0;
#endif
    motion.active = true;
    motion_damage(0, 0, 1280, 800);
    return true;
}

/* Revalidate the current reader before touching RAM. Even the correct
 * live offset would be unsafe if a changed PTE pointed into the back image. */
static bool motion_front_intact(void) {
    unsigned first = motion.front == SECOND ? SLOT_PAGES : 0;
    uint32_t base = GGTT_OFFSET + motion.front / 1024;
    for (unsigned i = 0; i < (motion.front ? SLOT_PAGES : PAGES); i++) {
        if (!(i % 1024) && !page_ok(base + i*4)) return false;
        uint32_t expected = motion.front ? binding(first+i) : samples[1].entries[i];
        if (!reg_matches(base + i*4, UINT32_MAX, expected)) return false;
    }
    return route(motion.front, trial.flips) && engines_idle();
}

static bool motion_frame(const void *pixels, uint64_t pitch) {
    DESKTOP_PHASE("front");
    if (!motion_available() || !motion.active || !pixels || pitch != 5120 ||
        !route(motion.front, trial.flips) || !motion_front_intact()) return motion_fail();
    unsigned back = motion.front == FIRST ? 1 : 0;
    uint32_t target = back ? SECOND : FIRST;
    uint32_t *dest = (void *)(uintptr_t)trial.buffers[back].virtual_base;
    const uint32_t *source = pixels;
    DESKTOP_PHASE("copy");
    bool changed = false;
    for (unsigned row = 0; row < ROWS; row++) {
        uint16_t mask = motion.dirty[back][row];
        if (!mask) continue;
        for (unsigned col = 0; col < COLS; col++) {
            if (!(mask & (1u << col))) continue;
            uint32_t *tile = dest + (row * COLS + col) * 1024;
            for (unsigned y = 0; y < TILE_H; y++) {
                const uint32_t *line = source + (row*TILE_H + y)*1280 + col*TILE_W;
                /* DISP_ARB_CTL[13]. In an X tile, byte address bits 9 and
                 * 10 are the low two row bits. XOR their parity into bit 6. */
                unsigned swap = (trial.arb & SWIZZLE) && ((y ^ (y >> 1)) & 1) ? 16 : 0;
                for (unsigned x = 0; x < TILE_W; x++) tile[y*TILE_W + (x ^ swap)] = line[x];
            }
            for (unsigned i = 0; i < 1024; i += 16)
                __asm__ volatile("clflush (%0)" :: "r"(tile+i) : "memory");
            motion.tiles++;
            changed = true;
        }
        motion.dirty[back][row] = 0;
#if SRVROS_PRO81_PRIVATE == 7
        if (!(row % 8) && !desktop_checkpoint()) return motion_fail();
#endif
    }
    if (!changed) return true;
    __asm__ volatile("mfence" ::: "memory");
    if (!present(motion.front, target, 0)) return motion_fail();
    DESKTOP_PHASE("timing");
    uint64_t now = timer_monotonic_us();
    bool first = !motion.frames;
#ifdef SRVROS_PRO81_NORMAL
    /* The panel frame counter can restart across S3. */
    first |= motion.sleeping_pid != 0;
#endif
    if (first) {
        motion.first = trial.latch;
        motion.started = now;
    } else {
        uint32_t delta = trial.latch - motion.last;
        if (!delta || now <= motion.started) return motion_fail();
        if (delta > 1) motion.gaps++;
        if (delta > motion.max_gap) motion.max_gap = delta;
    }
#if SRVROS_PRO81_PRIVATE == 7
    /* Idle time is expected in an interactive session. Count consecutive
     * panel refreshes separately from the whole-session timestamps. */
    if (!first && trial.latch - motion.last == 1 && now > motion.previous_us &&
        now - motion.previous_us < 100000) {
        motion.streak++;
        motion.streak_us += now - motion.previous_us;
        if (motion.streak > motion.longest) {
            motion.longest = motion.streak;
            motion.longest_us = motion.streak_us;
        }
    } else motion.streak = motion.streak_us = 0;
    motion.previous_us = now;
#endif
    motion.elapsed = now - motion.started;
    motion.last = trial.latch;
    motion.frames++;
    motion.front = target;
    return true;
}

#ifdef SRVROS_PRO81_NORMAL
/* Both lid parking and normal exit use this path. Log only cached samples
 * after a failure, including when the ACK poll exhausted its budget. */
static bool session_release(void) {
    struct wake_poll poll = {0};
    bool requested = false, ok = false;
    DESKTOP_PHASE("release-state");
    if (trial.arms != trial.latched || trial.written) goto done;
    DESKTOP_PHASE("release-mapping");
    if (!page_ok(0xa000) || !page_ok(0x130000) || !page_ok(0x138000)) goto done;
    DESKTOP_PHASE("release-awake");
    uint32_t ack = RD(ACK);
    if (!sample_matches(ACK, ack, ack == UINT32_MAX ? UINT32_MAX : 1, 1) ||
        !reg_matches(0x13805c, 7, 0) || !reg_matches(0x138060, 7, 0)) goto done;
    DESKTOP_PHASE("release-poll");
    request_wake(false);
    requested = true;
    if (!poll_wake_ack(false, &poll)) {
        if (poll.count) sample_matches(ACK, poll.last, 1, 0);
        goto done;
    }
    DESKTOP_PHASE("release-readback");
    if (!reg_matches(FORCE, UINT32_MAX, 0) || !reg_matches(ACK, UINT32_MAX, 0)) goto done;
    DESKTOP_PHASE("release-route");
    if (!route(0, trial.flips)) goto done;
    trial.awake = false;
    ok = true;
done:
    console_printf("pro81-power: release cycle=%u ok=%u phase=%s requested=%u polls=%u last_ack=%x reg=%x mask=%x expected=%x observed=%x\n",
        (uint64_t)motion.resumes, (uint64_t)ok, trial.phase, (uint64_t)requested,
        (uint64_t)poll.count, (uint64_t)poll.last, (uint64_t)trial.bad_reg,
        (uint64_t)trial.mask, (uint64_t)trial.expected, (uint64_t)trial.observed);
    return ok;
}
#endif

static bool retire_surfaces(void) {
    if (!motion_available() || !motion.active ||
        (motion.front && !present(motion.front, 0, 3))) return motion_fail();
    DESKTOP_PHASE("unbind");
    if (!framebuffer(trial.fb, trial.root) || !clear_bindings() ||
        !engines_idle()) return motion_fail();
#if SRVROS_PRO81_PRIVATE == 7
#ifdef SRVROS_PRO81_NORMAL
    if (!session_release()) return motion_fail();
#endif
    /* The complete alias walk requires the last user root to be gone. */
#else
    if (!memory_ok(true)) return motion_fail();
#endif
    motion.front = 0;
    motion.active = false;
    return true;
}

static bool motion_end(void) {
    if (!retire_surfaces()) return false;
#if SRVROS_PRO81_PRIVATE == 7
    motion.ends++;
#endif
    return true;
}

#if SRVROS_PRO81_PRIVATE == 7
static void motion_checkpoint(void (*fn)(void *), void *arg) {
    trial.checkpoint = fn;
    trial.checkpoint_arg = fn ? arg : NULL;
}
#endif

#ifdef SRVROS_PRO81_NORMAL
#include "pro81_resume.inc"
#include <srvros/backlight.h>

/* These pages follow exactly the same mapping lifetime as the presenter.
 * The GUI has already checked its server PID and disabled interrupts. */
static bool owns_pwm(void) {
    return pwm_requested && trial.registered && trial.mapped && motion.active &&
        !motion.sleeping_pid && !motion.fault && display_access_pinned(&trial.display);
}
static uint32_t pwm_read(void *ctx, unsigned reg) {
    (void)ctx;
    const uint32_t registers[] = {CPU_PWM_CTL, PCH_PWM_CTL, PCH_PWM_PERIOD, CPU_PWM_DUTY};
    return RD(registers[reg]);
}
static void pwm_write(void *ctx, uint32_t duty) {
    (void)ctx;
    store_reg(CPU_PWM_DUTY, duty);
}

static void session_report(bool restored) {
    console_printf("pro81-display: session=%u restored=%u frames=%u arms=%u latched=%u bound=%u wake=%u streak=%u streak_us=%u fitter=%u\n",
        (uint64_t)motion.begins, (uint64_t)restored, (uint64_t)motion.frames,
        (uint64_t)trial.arms, (uint64_t)trial.latched, (uint64_t)trial.written, (uint64_t)trial.awake,
        (uint64_t)motion.longest, motion.longest_us, (uint64_t)trial.fitter_high);
    if (!restored) console_printf("pro81-display: fault phase=%s reg=%x expected=%x observed=%x\n",
        trial.phase, (uint64_t)trial.bad_reg, (uint64_t)trial.expected, (uint64_t)trial.observed);
}

bool pro81_display_session_restored(unsigned count) {
    return count && display_present_available() && display_present_handoff_idle() &&
        !trial.display.epoch && !trial.checkpoint && !trial.awake && !trial.written && !motion.sleeping_pid &&
        !motion.active && !motion.front && motion.begins == count && motion.ends == count &&
        trial.latched == trial.arms && motion.frames >= 2;
}
#endif

static const struct display_present_backend motion_backend = {
#ifdef SRVROS_PRO81_NORMAL
    .report_end = session_report,
#endif
#if SRVROS_PRO81_PRIVATE == 7
    .set_checkpoint = motion_checkpoint,
#endif
    .prepare = motion_prepare, .available = motion_available, .active = motion_active,
    .begin = motion_begin, .damage = motion_damage, .frame = motion_frame, .end = motion_end,
};

#ifndef SRVROS_PRO81_NORMAL
#if SRVROS_PRO81_PRIVATE == 7
static bool motion_session(unsigned pass, const char **stage) {
    *stage = "desktop-entry";
    if (!root_ok() || !route(0, trial.flips) || !engines_idle() || !memory_ok(true) ||
        motion.active || motion.fault || motion.begins != pass || motion.ends != pass) return false;
    unsigned arms = trial.arms;
    motion.frames = motion.tiles = 0;
    *stage = "desktop-client";
    DESKTOP_PHASE("begin");
    trial.runtime = true;
    bool completed = pro81_desktop_client(pass);
    trial.runtime = false;
    /* The client is gone. Emit saved data only, outside the presentation
     * transaction, even if no further register access is safe. */
    if (motion.fault) {
        console_printf("pro81-fault: phase=%s frames=%u last=%u arm=%u poll=%u live=%x delta=%u latch=%u flip=%u\n",
            trial.phase, (uint64_t)motion.frames, (uint64_t)motion.last, (uint64_t)trial.arm_frame,
            (uint64_t)trial.poll_frame, (uint64_t)trial.poll_live, (uint64_t)trial.poll_delta,
            (uint64_t)trial.latch, (uint64_t)trial.flips);
        console_printf("pro81-fault: reg=%x mask=%x expected=%x observed=%x start_us=%u previous_us=%u\n",
            (uint64_t)trial.bad_reg, (uint64_t)trial.mask, (uint64_t)trial.expected,
            (uint64_t)trial.observed, motion.started, motion.previous_us);
    }
    *stage = "desktop-return";
    if (!root_ok() || trial.checkpoint || trial.checkpoint_arg || motion.active || motion.fault ||
        motion.front || trial.written || trial.latched != trial.arms || !display_present_available() ||
        !route(0, trial.flips) || !engines_idle() || !memory_ok(true) || !census(false)) return false;
    unsigned transitions = trial.arms - arms;
    bool passed = completed && motion.begins == pass+1 && motion.ends == pass+1 &&
        motion.frames >= 2 && transitions == motion.frames+1;
    console_printf("pro81-desktop: pass=%u ok=%u frames=%u tiles=%u transitions=%u streak=%u streak_us=%u flip=%u bound=0\n",
        (uint64_t)pass+1, (uint64_t)passed, (uint64_t)motion.frames, (uint64_t)motion.tiles,
        (uint64_t)transitions, (uint64_t)motion.longest, motion.longest_us, (uint64_t)trial.flips);
    trial.incomplete = !passed;
    return true;
}
#else
/* Two independent clients exercise the same staged writes and clipped damage
 * as the desktop, without admitting other address spaces into this trial. */
static bool motion_session(unsigned pass, const char **stage) {
    const uint64_t client = 81 + pass;
    *stage = "motion-begin";
    if (!display_present_begin(client) || !display_present_active() ||
        display_present_can_write(client+1)) return false;
    *stage = "motion-frame";
    uint32_t color = pass ? 0x503074 : 0x066875;
    for (unsigned frame = 0; frame < MOTION_FRAMES; frame++) {
        struct limine_framebuffer *image = display_present_owned_staging(client);
        if (!image || image->pitch != 5120 || image->width != 1280 || image->height != 800) return false;
        uint32_t *pixels = image->address;
        unsigned x = 8 * (pass ? MOTION_FRAMES-1-frame : frame);
        unsigned lo = !frame ? 0 : pass ? x : x-8;
        unsigned hi = !frame ? 1280 : lo+16;
        for (unsigned y = 0; y < 800; y++) {
            for (unsigned col = lo; col < hi; col++)
                pixels[y*1280+col] = col >= x && col < x+8 ? 0xffffff :
                    (col % 128 == 0 || y % 80 == 0 ? color + 0x202020 : color);
        }
        display_present_damage(lo, 0, hi-lo, 800);
        if (!display_present_frame(client) || motion.frames != frame+1) return false;
    }
    *stage = "motion-return";
    if (!pass) display_present_release(client);
    else if (!display_present_end(client)) return false;
    if (motion.active || !display_present_available() || display_present_can_write(client) ||
        trial.written || motion.front || !route(0, trial.flips)) return false;
    console_printf("pro81-motion: session=%u frames=%u tiles=%u first=%u last=%u elapsed_us=%u gaps=%u max_delta=%u returned=%u flip=%u bound=0\n",
        (uint64_t)pass+1, (uint64_t)motion.frames, (uint64_t)motion.tiles,
        (uint64_t)motion.first, (uint64_t)motion.last, motion.elapsed, (uint64_t)motion.gaps,
        (uint64_t)motion.max_gap, (uint64_t)trial.latch, (uint64_t)trial.flips);
    return true;
}

#endif

static bool motion_trial(const char **stage) {
    *stage = "motion-register";
    if (!display_present_prepare_owned(trial.fb, &motion_backend, &trial.display)) return false;
    trial.registered = true;
    console_printf("pro81-motion: arb=%x swizzle=%u buffers=2\n", (uint64_t)trial.arb,
        (uint64_t)!!(trial.arb & SWIZZLE));
    if (!motion_session(0, stage)) return false;
#if SRVROS_PRO81_PRIVATE == 7
    if (!trial.incomplete && !motion_session(1, stage)) return false;
#else
    if (!motion_session(1, stage) || trial.arms != 2*(MOTION_FRAMES+1)) return false;
#endif
    *stage = "motion-retire";
    if (!display_present_unprepare_owned(&trial.display)) return false;
    trial.registered = false;
    motion.ready = false;
    return display_present_handoff_idle() &&
        trial.latched == trial.arms && route(0, trial.flips) && engines_idle() && census(false);
}
#endif /* !SRVROS_PRO81_NORMAL */
