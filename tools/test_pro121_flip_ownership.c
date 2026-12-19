/* Host-only reservation and negative admission tests. No framebuffer, hardware callbacks or
 * writable mapping. These objects live in an isolated test process. */
#include <assert.h>
#include <stdio.h>
#include <srvros/scanout_transfer.h>
#include <srvros/intel_bdw_bcs_port.h>
#include <srvros/intel_bdw_surface.h>

#define ENDPOINT 0xc0000000ull,0xb0000000ull,0x10000000ull,8704ull*4096
enum { FIRST=8704, RING=16111, SLOT=4160, IMAGE=4000, ALIGN=64 };
static const uint64_t placeholder[SLOT+1]; /* Geometry only. No live PTEs. */

static void admission(unsigned first,const struct display_access_token *display)
{
    const struct bdw_surface_plan p=bdw_surface_plan(BDW_PANEL_PRO121);
    assert(p.pages==SLOT && p.columns*p.rows==IMAGE);
    struct scanout_transfer_manifest m={
        .mmio=0xc0000000,.aperture=0xb0000000,.aperture_bytes=0x10000000,
        .fence_end=FIRST*4096,.source_epoch=1,.first=first,.original=placeholder
    };
    _Static_assert(SCANOUT_TRANSFER_PAGES==SLOT,"one complete Pro slot");
    m.pages=SLOT;
    assert(scanout_transfer_admission(&m)==TRANSFER_ASSURANCE);
    for(unsigned bit=1;bit<=HANDOFF_CACHE;bit<<=1) {
        m.assurances=HANDOFF_ALL ^ bit;
        assert(scanout_transfer_admission(&m)==TRANSFER_ASSURANCE);
    }
    m.assurances=HANDOFF_ALL;
    for(unsigned bit=0;bit<8;bit++) {
        m.obligations=1u<<bit;
        assert(scanout_transfer_admission(&m)==TRANSFER_ASSURANCE);
    }
    m.obligations=0;
    assert(scanout_transfer_admission(&m)==TRANSFER_OK);
    static struct scanout_transfer transfer,competitor;
    static struct scanout_transfer_pool pool;
    struct scanout_transfer_token token={0};
    m.pages=SLOT+1;
    assert(scanout_transfer_admission(&m)==TRANSFER_INPUT);
    assert(!scanout_transfer_reserve(&transfer,&pool,display,&m,&token));
    assert(!token.object && !transfer.pinned);
    m.pages=SLOT;
    assert(scanout_transfer_reserve(&transfer,&pool,display,&m,&token));
    struct scanout_interval other={0};
    assert(!scanout_interval_claim(&other,ENDPOINT,(struct scanout_space_range){first+SLOT-1,1}));
    /* Every aligned alternative overlaps this slot. Even with a valid
     * display owner, no rival transfer may acquire any of them. */
    struct scanout_transfer_token denied={0};
    uint64_t epoch=pool.epoch;
    for(unsigned i=FIRST;i+SLOT<=RING;i+=ALIGN) {
        m.first=i;
        assert(scanout_transfer_admission(&m)==TRANSFER_OK);
        assert(!scanout_transfer_reserve(&competitor,&pool,display,&m,&denied));
        assert(!denied.object && !competitor.pinned && pool.epoch==epoch);
    }
    assert(scanout_interval_held(&transfer.interval,ENDPOINT,(struct scanout_space_range){first,SLOT}));
    assert(scanout_transfer_close(&transfer,&token));
    assert(!scanout_transfer_close(&transfer,&token) && !transfer.pinned);
}

int main(void)
{
    struct scanout_interval ring={0},candidate={0},other={0};
    const struct scanout_space_range firmware={RING,16};
    struct display_access_token display={0},rival={0};
    assert(intel_bdw_bcs_port_seal() && intel_bdw_bcs_port_sealed());
    assert(!intel_bdw_bcs_port_claim(&other));
    assert(scanout_interval_protect_boot_framebuffer(ENDPOINT));
    assert(scanout_interval_import_firmware(&ring,ENDPOINT,firmware));
    assert(display_access_enter());
    assert(!display_access_acquire(1,&display));
    display_access_leave();
    assert(display_access_acquire(1,&display) && display_access_pin(&display));
    assert(!display_access_enter() && !display_access_acquire(2,&rival));
    assert(!display_access_release(&display,true));
    uint64_t gate=scanout_boot_gate_enter(&candidate,ENDPOINT);
    assert(gate && !scanout_boot_gate_enter(&other,ENDPOINT));
    assert(!scanout_boot_gate_leave(&other,gate));
    assert(!scanout_interval_claim(&other,ENDPOINT,(struct scanout_space_range){FIRST-1,SLOT}));
    assert(!scanout_interval_claim(&other,ENDPOINT,(struct scanout_space_range){RING-SLOT+1,SLOT}));
    unsigned count=0;
    for(unsigned first=FIRST;first+SLOT<=RING;first+=ALIGN) {
        struct scanout_space_range span={first,SLOT};
        /* Test size without a competing claim, then prove the software
         * registry independently accepts this full interval. */
        admission(first,&display);
        assert(scanout_interval_claim(&candidate,ENDPOINT,span));
        assert(scanout_interval_held(&candidate,ENDPOINT,span));
        for(unsigned i=FIRST;i+SLOT<=RING;i+=ALIGN)
            assert(!scanout_interval_claim(&other,ENDPOINT,(struct scanout_space_range){i,SLOT}));
        assert(display_access_pinned(&display) && scanout_boot_gate_held(&candidate,gate));
        assert(scanout_interval_held(&ring,ENDPOINT,firmware));
        scanout_interval_release(&candidate);
        assert(!scanout_interval_held(&candidate,ENDPOINT,span));
        ++count;
    }
    assert(count==51);
    assert(scanout_boot_gate_leave(&candidate,gate));
    assert(display_access_unpin(&display) && display_access_release(&display,true));
    assert(display_access_enter());
    display_access_leave();
    /* A different operation cannot reuse the prior owner's tokens.
     * End this process with a sticky hold after an uncertain handback. */
    assert(display_access_acquire(2,&rival));
    assert(!display_access_held(&display) && !display_access_release(&display,true));
    assert(!display_access_release(&rival,false));
    assert(!display_access_enter() && !display_access_acquire(3,&display));
    assert(scanout_interval_held(&ring,ENDPOINT,firmware));
    assert(intel_bdw_bcs_port_sealed());
    printf("Pro single-flip ownership PASS slots=%u transfer_conflicts=%u capacity=%u required=%u reserved=%u hardware_grants=0\n",
           count,count*count,SCANOUT_TRANSFER_PAGES,IMAGE+BDW_FETCH_TAIL,SLOT);
}
