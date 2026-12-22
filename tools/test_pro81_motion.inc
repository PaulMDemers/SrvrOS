/* Link the real presentation broker, including its pinned staging path. */
#include <srvros/display_present.h>
#include <sys/mman.h>
static _Alignas(4096) uint32_t linear[1280*800];
static unsigned sessions, releases;
static bool staged;
uint64_t service_window_test_irq_save(void) { return 0; }
void service_window_test_irq_restore(uint64_t flags) { assert(!flags); }
#if SRVROS_PRO81_PRIVATE == 7
static bool servicing, parked;
static uint64_t cr3 = 4096;
static unsigned checks;
bool scheduler_io_begin(void) {
    assert(!servicing && user_roots);
    servicing = true;
    return true;
}
void scheduler_io_end(void) { assert(servicing && cr3 == 8192); servicing = false; }
void scheduler_io_checkpoint(void) {
    assert(servicing && cr3 == 8192 && !display_present_can_write(81));
    checks++;
    if (scenario == LIVE_ROOT && arms == 2) wrong_root = true;
}
uint64_t vmm_current_address_space(void) { return cr3; }
void vmm_switch_address_space(uint64_t root) { assert(servicing && root != cr3); cr3 = root; }
bool vmm_kernel_root_current(uint64_t root) { return root == cr3 && cr3 == 4096 && !wrong_root; }
bool vmm_kernel_mmio_pat3_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool wr) {
    assert((servicing || parked) && user_roots && cr3 == root && root == 4096 && bits == 36);
    assert(pa >= MMIO && pa < MMIO + TEST_LIMIT);
    unsigned page = (pa-MMIO)/4096;
    assert(aliases[page] == va && writable[page] == wr);
    return !(scenario == LIVE_MMIO && arms == 1 && pa == MMIO + 0x70000);
}

bool pro81_desktop_client(unsigned pass) {
    uint64_t pid = 81 + pass;
    assert(!user_roots && !servicing && cr3 == 4096);
    user_roots = true;
    cr3 = 8192;
    bool ok = display_present_begin(pid);
    if (ok) assert(!display_present_can_write(pid+1) && !display_present_owned_staging(pid+1));
    for (unsigned frame = 0; ok && frame < (scenario == POST_LATCH ? 1456u : 160u); frame++) {
        assert(display_present_owned_staging(pid)->address == linear);
        unsigned x = (frame%160)*8;
        linear[x] = frame + 1;
        display_present_damage(x,0,1,1);
        ok = display_present_frame(pid);
        if (ok && scenario == CLIENT_ABORT && frame == 3) break;
    }
    if (!pass) display_present_release(pid);
    else if (ok) ok = display_present_end(pid);
    assert(!servicing && cr3 == 8192 && checks);
    cr3 = 4096;
    user_roots = scenario == ROOT_LEAK;
    return ok && scenario != CLIENT_ABORT;
}
#else
bool scheduler_io_begin(void) { return false; }
void scheduler_io_end(void) { assert(false); }
void scheduler_io_checkpoint(void) { assert(false); }
uint64_t vmm_current_address_space(void) { return 4096; }
void vmm_switch_address_space(uint64_t root) { assert(root == 4096); }
#endif
#include "test_root_scope.inc"
bool vmm_virt_to_phys(uint64_t addr, uint64_t *pa) { return vmm_virt_to_phys_in_space(4096, addr, pa); }
void console_set_graphics_framebuffer(struct limine_framebuffer *image) { (void)image; assert(false); }

uint64_t pmm_alloc_frames_tagged(uint64_t count, enum pmm_frame_tag tag) {
    assert(count == 1000 && tag == PMM_FRAME_GENERAL && !staged && !regs[LIVE/4]);
    if (scenario == REOPEN_FAIL && sessions) return 0;
    sessions++;
    staged = true;
    return 0x12000000;
}

static void motion_write(uint32_t reg, uint32_t value) {
    assert((regs[0x2203c/4] == 0xf000 || (scenario == S3_WAKE && !regs[0x2203c/4])) &&
           regs[0x130090/4] == 1);
    if (reg == SURF) {
        unsigned n = arms % 161, pass = arms / 161;
        if (scenario == POST_LATCH) { pass = 0; n = arms % 160; }
        if (scenario >= S3_WAKE) {
            assert(staged && sessions == 1 && invalidations == 3 + 2*(arms/3));
            n = arms%3 == 2 ? 160 : arms%3;
        } else assert(staged && pass < 2 && sessions == pass+1 && invalidations == 3 + 2*pass);
        assert(regs[LIVE/4] == regs[SURF/4]);
        if (scenario == CLIENT_ABORT && arms == 4) n = 160;
        assert(value == (n == 160 ? 0 : SLOT + (n%2)*0x800000));
        assert(value != regs[LIVE/4]);
        if (value) {
            /* Independently decode scanout memory, including tile edges,
             * row parity, damage left two flips ago and the guard page. */
            uint32_t *buf = backing[n%2];
            for (unsigned y=0; y<800; y++) {
                if (y > 8 && y != 79 && y != 799) continue;
                for (unsigned x=0; x<1280; x++) {
                    unsigned byte = (y/8*10 + x/128)*4096 + (y%8)*512 + (x%128)*4;
                    if ((scenario == SWIZZLED || (scenario == S3_WAKE && arms >= 3)) && ((byte & 1536) == 512 || (byte & 1536) == 1024))
                        byte ^= 64;
                    assert(buf[byte/4] == linear[1280*y+x]);
                }
            }
            assert(buf[1024*1000] == (n%2 ? 0x322050u : 0x096370u));
            /* An accidental write to a pending or live image must fault. */
            assert(!mprotect(buf, sizeof backing[0], PROT_READ));
        }
        arms++;
        if (scenario == FOREIGN_FLIP && arms == 4) regs[FLIPS/4]++;
        if (scenario == SWIZZLE_DRIFT && arms == 3) regs[0x45000/4] ^= 8192;
        if (scenario == FRONT_ALIAS && arms == 1) regs[PTE/4+999] = 0x10800003;
        if (scenario == BAD_SECOND && arms == 1) regs[PTE/4+2048+1000]++;
        regs[FLIPS/4]++;
    } else if (reg == 0x101008) {
        assert(value == 1 && invalidations < (scenario >= S3_WAKE ? 8u : 6u) && !regs[LIVE/4]);
        invalidations++;
        if (scenario == BAD_REHEARSAL && invalidations == 2) regs[PTE/4+1500]++;
    } else {
        assert(!regs[LIVE/4] && !regs[SURF/4] && reg >= PTE);
        unsigned page = (reg - PTE)/4;
        assert(page < 1152 || (page >= 2048 && page < 2048+1152));
        unsigned j = page < 1152 ? page : page-2048+1152;
        unsigned private_entry = 0x10000003 + page*4096;
        if (value == 0x8ba00003) {
            assert(regs[reg/4] == private_entry && j == 2303 - cleared%2304);
            assert(arms == (cleared/2304)*(scenario >= S3_WAKE ? 3u : scenario == CLIENT_ABORT ? 5u : 161u));
            cleared++;
            if (scenario == FAILED_CLEAR && cleared == 1153) return;
        } else {
            assert(value == private_entry && regs[reg/4] == 0x8ba00003);
            assert(j == bound%2304 && bound < (scenario >= S3_WAKE ? 9216u : 6912u));
            bound++;
            if (scenario == LOST && bound == 1170) return;
        }
    }
    regs[reg/4] = value;
}

#ifdef SRVROS_PRO81_NORMAL
static void power_client(void) {
    user_roots = true;
    cr3 = 8192;
    assert(display_present_begin(81));
    for (unsigned cycle = 0; cycle < 3; ++cycle) {
        assert(display_present_active() && !display_access_allowed());
        assert(display_present_owned_staging(81)->address == linear);
        if (!cycle) {
            linear[1280*799+1279] = 0x0055bbaa;
            assert(display_present_frame(81));
        }
        linear[1280+cycle] = cycle+1;
        display_present_damage(cycle, 1, 1, 1);
        assert(display_present_frame(81));
        if (scenario == S3_WAKE) {
            assert(backlight_percent(0) == 50 + (int)cycle);
            assert(backlight_percent(51 + cycle) == 51 + (int)cycle);
        }
        if (cycle == 2) break;

        parked = true;
        cr3 = 4096;
        assert(!pro81_display_suspend(82));
        if (scenario == S3_UNMAP) {
            fail_unmap = unmaps + 2;
            assert(!pro81_display_suspend(81) && !display_present_available());
            assert(!display_access_allowed() && !regs[LIVE/4] && !regs[0xa18c/4]);
            return;
        }
        if (cycle == 1 && scenario >= S3_RELEASE_STUCK) {
            assert(!pro81_display_suspend(81) && !display_present_available());
            assert(!display_access_allowed() && !regs[LIVE/4] && bound == cleared);
            assert(arms == 6 && faults == 1 && !freed && !releases);
            return;
        }
        assert(pro81_display_suspend(81));
        assert(backlight_percent(25) == -1);
        assert(maps == unmaps && !regs[LIVE/4] && !regs[0xa18c/4] && bound == cleared);
        assert(!display_access_allowed() && !releases && !freed && !display_present_active());
        assert(!pro81_display_suspend(81) && !pro81_display_resume(82, true));
        for (unsigned i = 0; i < TEST_LIMIT/4096; ++i) assert(!aliases[i]);
        for (unsigned i = 32784; i < 524288; ++i) assert(regs[GTT/4+i] == 0x8ba00003);
        /* Neither private image can be trusted on return. */
        for (unsigned k = 0; k < 2; ++k) memset(backing[k], 0xcc, sizeof linear);
        if (scenario != S3_ABORT) {
            regs[0x60100/4] = 0xb0044000;
            regs[FENCE/4+2] = regs[FENCE/4+3] = 0;
            regs[FLIPS/4] = regs[FRAME/4] = 0;
            if (scenario == S3_WAKE) {
                regs[0x45000/4] = 8192;
                memset(regs+0x22030/4, 0, 16);
            }
            if (scenario == S3_REMAP) fail_map = maps + 2;
            if (scenario == S3_CHANGED) regs[GTT/4+400000]++;
            if (scenario == S3_RING) regs[0x2203c/4] |= 1;
            if (scenario == S3_PANEL) regs[0x70188/4] += 512;
        }
        unsigned before = arms;
        bool ok = pro81_display_resume(81, scenario != S3_ABORT);
        if (scenario > S3_ABORT && scenario < S3_RELEASE_STUCK) {
            assert(!ok && !display_present_available() && !display_access_allowed());
            assert(!freed && arms == before && bound == cleared && !regs[LIVE/4]);
            return;
        }
        assert(ok && arms == before+1 && regs[LIVE/4] == SLOT && regs[0x130090/4] == 1);
        assert(!pro81_display_resume(81, true));
        cr3 = 8192;
        parked = false;
    }
    assert(display_present_end(81) && pro81_display_session_restored(1));
    assert(display_access_allowed() && !regs[0xa18c/4] && !regs[LIVE/4]);
    assert(!staged && sessions == 1 && releases == 1 && !freed && maps-unmaps == (scenario == S3_WAKE ? 540u : 538u));
    assert(arms == 9 && invalidations == 8 && bound == 9216 && bound == cleared);
}
#endif

static void check_motion(enum pro81_display_result result) {
#ifdef SRVROS_PRO81_NORMAL
    bool idle = display_present_available() && maps > unmaps;
#else
    bool idle = !display_present_available() && maps == unmaps;
#endif
    if (scenario == GOOD || scenario == SWIZZLED || scenario == PF_RESERVED) {
#if SRVROS_PRO81_PRIVATE == 7
        if (scenario == PF_RESERVED) assert(mismatch_reads > 1);
#endif
        assert(result == PRO81_CAPTURED && display_access_allowed() && display_present_handoff_idle());
        assert(arms == 322 && regs[FLIPS/4] == 321 && !regs[SURF/4] && !regs[LIVE/4]);
        assert(!staged && sessions == 2 && releases == 2 && idle);
        assert(!freed && bound == 6912 && cleared == bound && invalidations == 6);
        assert(!regs[0xa18c/4] && regs[0x2203c/4] == 0xf000);
        for (unsigned i=32784; i<524288; i++) assert(regs[GTT/4+i] == 0x8ba00003);
#if SRVROS_PRO81_PRIVATE == 7
    } else if (scenario == REOPEN_FAIL || scenario == CLIENT_ABORT) {
        assert(result == PRO81_REFUSED && display_access_allowed() && display_present_handoff_idle());
        assert(releases == 1 && !staged && cleared == 4608 && idle && !regs[LIVE/4]);
        assert(arms == (scenario == CLIENT_ABORT ? 5u : 161u));
#endif
    } else if (scenario == PLATFORM || scenario == DMA || scenario == NO_ALIAS ||
               scenario == DIRTY || scenario == BUSY || scenario == FOREIGN_PANEL ||
               scenario == FOREIGN_COMMAND || scenario == WRONG_TAIL || scenario == BAD_FIFO) {
        assert(result == PRO81_REFUSED && !arms && !bound && !cleared && maps == unmaps);
    } else {
        assert(result == PRO81_MAPPING_FAULT && !display_access_allowed() && !freed);
        if (scenario == LOST || scenario == FAILED_CLEAR || scenario == BAD_REHEARSAL) assert(!arms);
        if (scenario == LIVE_ACK_LOST) assert(arms == 3 && polls == 301);
        if (scenario == SWIZZLE_DRIFT) assert(arms == 3);
        if (scenario == FRONT_ALIAS) assert(arms == 1 && backing[1][0] == 0x322050);
        if (scenario == STUCK || scenario == BAD_SECOND) assert(arms == 1);
        if (scenario == NO_RESTORE) assert(arms == 161 && cleared == 2304);
        if (scenario == REOPEN_FAIL) assert(arms == 161 && releases == 1 && cleared == 4608);
        if (scenario == FOREIGN_FLIP) assert(arms == 4);
        if (scenario == LIVE_ROOT) assert(arms == 2 && cleared == 2304);
        if (scenario == LIVE_MMIO) assert(arms == 1 && cleared == 2304);
        if (scenario == ROOT_LEAK) assert(arms == 161 && cleared == 4608);
#if SRVROS_PRO81_PRIVATE == 7
        if (scenario == PF_ENABLED || scenario == PF_FILTER || scenario == OTHER_BIT29)
            assert(arms == 270 && releases == 1 && mismatch_reads == 1 && cleared == 4608);
        if (scenario == POST_LATCH) {
            assert(arms == 1456 && cleared == 2304 && regs[LIVE/4] == SLOT + 0x800000);
#ifndef SRVROS_PRO81_NORMAL
            assert(faults == 2);
#endif
            assert(mismatch_reads == 1 && !releases);
        }
#endif
    }
}
