#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/src/drivers/intel_peer_rcs.inc"

enum { WORDS=BDW_RENDER_BYTES/4, DMA=0x9dd000 };
static _Alignas(4096) uint32_t ram[WORDS+1024];
static unsigned calls, fail, flushes, damage, phase, drift;
static struct scanout_interval upper;
static uint64_t inherited[BDW_PRIVATE_PAGES];

static bool held(void *ctx)
{
    assert(ctx == ram && peer_rcs_held());
    return ++calls != fail;
}

static bool flush(void *base, uint32_t size)
{
    if (size==4096) {
        assert(peer_rcs.vm_started && peer_rcs.vm.state==BDW_VM_BUSY);
        assert(base==ram+26*1024 || base==ram+2*1024 || base==ram+3*1024);
        return ++calls!=fail;
    }
    assert(base == ram && size == BDW_RENDER_BYTES && flushes < 3);
    if (!flushes) {
        const uint32_t *batch=ram+4096, *state=ram+7*1024;
        assert(batch[6] == 0xb118 && batch[7] == 0x40600000);
        assert(batch[8] == 0x7a000004 && batch[9] == 0x00100020);
        assert(batch[3] == 0x10005100 && batch[20] == batch[3]);
        assert(batch[14]==0x12400002 && batch[15]==0xb118 && batch[16]==0x10005140 && !batch[17]);
        assert(peer_rcs.descriptor == 0x11000612dull);
        assert(state[1]==0x1100101b && state[3]==0xf0009 && state[7]==24 &&
            state[9]==0x10000000 && state[11]==1 && state[26]==0x21c4 &&
            state[27]==0x10004002 && state[29]==0x5c0 && state[33]==0x11001011 &&
            state[65]==0x11000001 && state[66]==0x20c8 && state[68]==0x05000000);
        for (unsigned i=0; i<4; ++i)
            assert(!state[37+4*i] && state[39+4*i]==DMA+(30-i)*4096);
        assert(ram[0]==0x7a000004 && ram[1]==0x1050a1 && ram[2]==0x20002000 && !ram[3]);
        assert(((uint64_t)ram[5]<<32 | ram[4])==peer_rcs.serial);
        for (unsigned i=26*1024; i<WORDS; ++i)
            assert(ram[i]==(i==26*1024+4 ? DMA+31*4096+27 : i==27*1024+512 ? DMA+26*4096+27 :
                i==27*1024+514 ? DMA+2*4096+27 : i==27*1024+516 ? DMA+3*4096+27 : 0));
    }
    if (phase==flushes) ram[damage]^=1;
    ++flushes;
    return ++calls != fail;
}

static void reset(void)
{
    if (peer_rcs.serial) {
        if (peer_rcs.fault || (peer_rcs.vm_started && !peer_rcs.scrubbed)) {
            /* Only a fixture reset may discard an interrupted lease. */
            assert(!peer_rcs_release());
            scanout_interval_release(&peer_rcs.range);
        } else assert(peer_rcs_release());
    }
    memset(ram,0xa5,sizeof ram);
    memset(&peer_rcs,0,sizeof peer_rcs);
    peer_rcs.selected = peer_rcs.drained = true;
    calls = fail = flushes = damage = 0;
    phase = 3;
    drift = 0;
    peer_rcs.table_pinned=true;
    assert(peer_rcs_claim(&upper,inherited) && !peer_rcs_claim(&upper,inherited));
    assert(!peer_rcs_capture(BDW_RENDER_FIRST,0));
    for (unsigned i=0; i<32; ++i)
        assert(peer_rcs_capture(BDW_RENDER_FIRST+i,0x8c001001ull));
    assert(!peer_rcs_capture(BDW_RENDER_FIRST,0x8c001001ull));
}

static bool match(void *ctx,uint32_t offset,uint64_t expected)
{
    assert(ctx==ram && expected==0x8c001001 && offset==0x880000+8*(peer_rcs.pairs%32));
    return peer_rcs.pairs+1!=drift;
}

static bool run(void)
{
    return peer_rcs_inspect(0,ram,held,match) &&
        peer_rcs_stage(ram,ram,DMA,held,flush) &&
        peer_rcs_inspect(1,ram,held,match) && peer_rcs_inspect(2,ram,held,match) &&
        peer_rcs_finish(ram,ram,DMA,held,flush) && peer_rcs_inspect(3,ram,held,match);
}

int main(void)
{
    assert(scanout_interval_protect_boot_framebuffer(0xc0000000,0xb0000000,0x10000000,0x2200000));
    assert(scanout_interval_claim_gpu_only(&upper,0xc0000000,0xb0000000,0x10000000,
        0x2200000,0x800000,(struct scanout_space_range){1047040,1484}));
    for (unsigned i=0;i<1484;++i) inherited[i]=0x8c001001;
    reset();
    struct scanout_interval other={0};
    assert(!scanout_interval_claim_gpu_only(&other,0xc0000000,0xb0000000,0x10000000,
        0x2200000,0x800000,render_space));
    peer_rcs.drained = false;
    assert(!run() && !flushes);
    peer_rcs.drained = true;
    assert(!peer_rcs_stage(ram,ram+1,DMA,held,flush) && !flushes);
    reset();
    assert(run() && flushes==3 && peer_rcs.verified && peer_rcs.scrubbed);
    assert(peer_rcs.vm.state==BDW_VM_CLOSED && peer_rcs.vm.stores==2970 &&
        peer_rcs.vm.returns==2 && peer_rcs.page_serial==1 && peer_rcs.frame_serial==2);
    assert(!run());
    assert(peer_rcs.display_pages==1484);
    for (unsigned i=0;i<1484;++i)
        assert(peer_rcs.display_ptes[i]==DMA-1484*4096+i*4096+1 && inherited[i]==0x8c001001);
    assert(peer_rcs.planned==24);
    for (unsigned i=0; i<24; ++i) {
        unsigned slot=i<2 ? i : i+2;
        struct intel_bdw_ggtt_page *p=&peer_rcs.entries[i];
        assert(p->index==65536+slot && p->replacement==DMA+4096*slot+1 &&
            p->original==0x8c001001ull && p->mmio_offset==0x880000+8*slot);
        p->replacement^=4096;
        assert(!peer_rcs_bindings(true));
        p->replacement^=4096;
    }
    for (unsigned i=0; i<WORDS+1024; ++i) assert(ram[i]==(i<WORDS ? 0 : 0xa5a5a5a5u));
    assert(peer_rcs.inspections==4 && peer_rcs.pairs==128 && !peer_rcs.fault);
    unsigned count=calls;
    for (unsigned i=1;i<=128;++i) {
        reset();
        drift=i;
        assert(!run() && peer_rcs.pairs==i-1 && peer_rcs.inspections==(i-1)/32);
        assert(peer_rcs.fault==2+(i-1)%32 && !run());
    }
    reset();
    peer_rcs.table_pinned=false;
    assert(!run() && !calls);
    reset();
    assert(!peer_rcs_inspect(1,ram,held,match) && !calls);
    reset();
    assert(peer_rcs_stage(ram,ram,DMA,held,flush));
    ++upper.serial;
    assert(!peer_rcs_finish(ram,ram,DMA,held,flush) && !peer_rcs.vm_started &&
           !peer_rcs_release() && !peer_rcs.display_pages);
    --upper.serial;
    reset();
    inherited[1483]^=4096;
    assert(!run() && !peer_rcs.display_pages && peer_rcs.vm.state==BDW_VM_BOUND &&
           peer_rcs.pin.vm==&peer_rcs.vm && !peer_rcs_release());
    inherited[1483]^=4096;
    for (unsigned i=1; i<=count; ++i) {
        reset();
        fail=i;
        assert(!run() && (!peer_rcs.scrubbed || peer_rcs.fault) && calls==i);
    }
    for (unsigned i=0; i<4096; ++i) {
        reset();
        phase=i/2048*2;
        damage=4096+i%2048;
        assert(!run() && !peer_rcs.scrubbed && !run());
    }
    for (unsigned i=0; i<32; ++i) {
        reset();
        phase=1;
        damage=i*1024;
        assert(!run() && peer_rcs.verified && !peer_rcs.scrubbed);
    }
    reset();
    assert(peer_rcs_stage(ram,ram,DMA,held,flush));
    assert(!peer_rcs_finish(ram,ram,DMA+4096,held,flush));
    struct bdw_render_config c=peer_rcs.config;
    uint64_t d=peer_rcs.descriptor;
    assert(!intel_bdw_render_verify(&c,ram,d^32));
    assert(!intel_bdw_render_build(&c,ram,(uint64_t *)ram));
    uint32_t restored[8];
    for (unsigned i=0;i<8;++i) restored[i]=0x40400000;
    assert(!intel_bdw_render_flush_observed(&c,ram,d,restored));
    ram[31*1024]=(uint32_t)c.marker;
    ram[31*1024+1]=c.marker>>32;
    assert(!intel_bdw_render_flush_observed(&c,ram,d,restored));
    ram[5*1024+64]=0x40400000;
    assert(!intel_bdw_render_flush_observed(&c,ram,d,restored));
    ram[5*1024+80]=0x40600000;
    assert(intel_bdw_render_flush_observed(&c,ram,d,restored));
    assert(!intel_bdw_render_flush_observed(&c,ram,d^1,restored));
    for (unsigned i=0;i<8;++i) {
        restored[i]^=1u<<21;
        assert(!intel_bdw_render_flush_observed(&c,ram,d,restored));
        restored[i]^=1u<<21;
    }
    const unsigned pages[]={0,4,5,31};
    for (unsigned n=0;n<4;++n) for (unsigned i=0;i<1024;++i) {
        unsigned pos=pages[n]*1024+i;
        ram[pos]^=1;
        assert(!intel_bdw_render_flush_observed(&c,ram,d,restored));
        ram[pos]^=1;
    }
    assert(!intel_bdw_render_verify(&c,ram,d));
    c.first=0xffa00;
    assert(!intel_bdw_render_build(&c,ram,&d));
    c.first=BDW_RENDER_FIRST;
    c.physical=0x8b800000ull-BDW_RENDER_BYTES+4096;
    assert(!intel_bdw_render_build(&c,ram,&d));
    assert(peer_rcs_release() && !peer_rcs_held() && !run());
    printf("PASS RCS context and VM, 128 GGTT changes, %u interrupted steps, 4096 batch/scrub and 32 post-draw corruptions\n",count);
}
