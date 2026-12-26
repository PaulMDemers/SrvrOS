// Drive the actual inventory, sampling, cleanup and receipt code against RAM.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define PRO121_VTD_PAIR
#define main original_probe_tests
#include "../../test_bcm43602_probe.c"
#undef main
#include "../../../kernel/diagnostics/pro121_efi_pair.c"

static _Alignas(4096) uint32_t regs[1024];
static unsigned bad_pat, checks, bad_read;
uint32_t pair_test_register(uint32_t off) {
    assert(off==0 || off==8 || off==12 || off==16 || off==20 || off==28 || off==32 || off==36);
    return reg_reads==bad_read?UINT32_MAX:regs[off/4];
}
bool vmm_kernel_mmio_pat3_matches(uint64_t r,uint64_t a,uint64_t pa,unsigned bits,bool writable) {
    assert(r==1 && a==aperture && pa==0xfed91000 && bits==39 && !writable && mapped);
    return ++checks!=bad_pat;
}

static void seal(struct pro121_vtd_wire *w) {
    sha256_digest((const uint8_t *)w,offsetof(struct pro121_vtd_wire,check),w->check);
}

static void pair_case(unsigned failure) {
    reset();
    cfg[1]=6;
    observing=true;
    isolation_fault=IDLE;
    checks=reg_reads=unit_maps=bad_pat=bad_read=0;
    aperture=(uintptr_t)regs;
    regs[0]=16; regs[2]=0x20660462; regs[3]=0xd2008c; regs[4]=0xf010da;
    regs[7]=0x41000000; regs[8]=0x123000; regs[9]=1; regs[46]=0x456007; regs[47]=2;
    uint64_t now=pro121_ticks();
    struct pro121_efi_expected x={.release=123,.nonce=now-1000,.page=0x100000,.exited=now-100};
    struct pro121_vtd_wire w={.tag=0x3132315654440001ull,.release=x.release,.nonce=x.nonce,
        .page=x.page,.measured=now-500,.unit=0xfed91000,.status=0xc3000000};
    uint64_t words[]={123,x.nonce,0x100123000ull,0x200456007ull};
    sha256_digest((const uint8_t *)words,sizeof(words),w.pointers);
    seal(&w);
    for(unsigned i=0;i<sizeof(w);++i) {
        struct pro121_vtd_wire bad=w;
        ((uint8_t *)&bad)[i]^=1;
        assert(!pro121_pair_valid(&bad,&x));
    }
#define BAD(field,value) do {struct pro121_vtd_wire bad=w; bad.field=value; seal(&bad); \
    assert(!pro121_pair_valid(&bad,&x));} while(0)
    BAD(nonce,x.nonce-1); BAD(page,x.page+4096); BAD(release,1); BAD(synthetic,1);
    BAD(measured,x.nonce); BAD(measured,x.exited); BAD(unit,0xfed90000); BAD(status,0x41000000);
    assert(!pro121_pair_ready() && pro121_pair_bind(&w,&x,true));
    assert(!pro121_pair_bind(&w,&x,true));
    struct pro121_vtd_wire other=w;
    other.pointers[9]^=1;seal(&other);
    assert(!pro121_pair_bind(&other,&x,false));
    assert(pro121_pair_bind(&w,&x,false));
    struct limine_memmap_entry entry={.base=INTEL_DMA_AIR_PEER_UNIT,.length=4096,
                                      .type=LIMINE_MEMMAP_RESERVED},*entries[]={&entry};
    struct limine_memmap_response map={.entry_count=1,.entries=entries};
    memmap_request.response=&map;
    switch(failure) {
        case 0:break;
        case 1:case 2:case 3:bad_pat=failure;break;
        case 4:regs[9]^=1;break;
        case 5:regs[47]^=1;break;
        case 6:regs[46]^=1;break;
        case 7:regs[7]=0xc3000000;break;
        case 8:regs[7]=0x43000000;break;
        case 9:isolation_fault=MAP_ERROR;break;
        case 10:isolation_fault=UNMAP_ERROR;break;
        case 11:regs[4]=0;break;
        case 12:entry.type=LIMINE_MEMMAP_USABLE;break;
        default:bad_read=failure-12;break;
    }
    bcm43602_inventory(false,false,BCM43602_ISOLATION);
    assert(success==(failure==0) && wifi_untranslated==success);
    assert(mapped==(failure==10) && writes==1 && cfg[1]==MEMORY && !reads && !wrapper_writes);
    assert(unit_maps==(failure!=12));
    if(!failure)assert(pro121_pair_ready() && reg_reads==48 && checks==3);
}
int main(int argc,char **argv) {
    assert(argc==2);
    pair_case((unsigned)atoi(argv[1]));
    return 0;
}
