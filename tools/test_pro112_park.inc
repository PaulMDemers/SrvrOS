#include "../kernel/diagnostics/pro112_wake_recipe.h"

enum injection { OK, PTE, BAD_PROFILE, LOW, FAULT, MOVED, WRONG_MAP, NO_POST, LOST,
                 POST_FAULT, POST_PTE, LATE, STUCK, HANDOFF, TIMEOUT, CLEANUP };
static enum injection problem;
static unsigned requests,disables;
static bool test_users;
#ifdef SRVROS_PRO112_INTERACTIVE
static bool lose_resume;
#endif
bool vmm_diagnostic_sole_kernel_root(uint64_t root) { return !test_users && root==0x1000; }
#ifdef SRVROS_PRO112_LIVE
bool vmm_kernel_root_current(uint64_t root) { return root==0x1000; }
#endif
bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool writable) {
#ifdef SRVROS_PRO112_REHEARSE
#ifdef SRVROS_PRO112_FLIP
    if (va==WINDOW+6*4096) assert(writable==plane_rw && bits==39);
    else
#endif
    assert(bits==39 && writable==(va>=WAKE112_VA && pa!=page_pa(index_of(root,va)) &&
           wake_writable112((va-WAKE112_VA)/4096)));
#else
    assert(bits==39 && writable==(va==WAKE112_VA || va==WAKE112_VA+6*4096));
#endif
    return slot[index_of(root,va)]==pa &&
           !(problem==WRONG_MAP && requests && va==WAKE112_VA+6*4096);
}
bool pro112_wake_cache(uint64_t root,const unsigned *offsets,unsigned count) {
    assert(root==0x1000 && ((offsets==pages && count==14) || (offsets==wake_pages112 && count==COUNT(wake_pages112))));
    return true;
}
void pro112_test_wake_store(uint32_t value) {
    assert(value==((requests&1) ? 0x10000u : 0x10001u));
#ifdef SRVROS_PRO112_INTERACTIVE
    if (requests>=2) assert(disables==1 && fp112.latches==fp112.arms);
#else
    assert(requests<2);
#endif
    if (++requests==2 && problem==HANDOFF) bad_reg=0x64000;
}
uint32_t pro112_test_park_entry(unsigned i) {
    assert(slot[COUNT(pages)+9]==BASE+0x20f000 && i>=0x3ef0 && i<0x3f00);
    return entries112[i]^(i==0x3eff && (problem==PTE || (problem==POST_PTE && disables)));
}
void pro112_test_disable(uint32_t value) {
    assert(requests==1 && !disables && value==0xf000 && park112.pre==1);
    assert(slot[COUNT(pages)+6]==BASE+0x22000);
    disables++;
    if (problem==TIMEOUT) clock_us+=11000;
}
uint32_t pro112_test_wake_read(unsigned offset) {
    if (offset==HSW_REQ) return requests&1;
#ifdef SRVROS_PRO112_INTERACTIVE
    if (lose_resume && requests==3 && offset==HSW_ACK) return 0;
#endif
    if (offset==HSW_ACK) return ((requests&1) && !(problem==LOST && disables)) ||
                                (requests==2 && problem==STUCK);
    assert(requests&1);
#ifdef SRVROS_PRO112_INTERACTIVE
    if (offset==GT112_RC6) {
        /* Include a rollover and an unreadable pair. */
        return requests==7 ? UINT32_MAX : (uint32_t)(clock_us/2-5000000u);
    }
#endif
    switch(offset) {
    case 0x22030: case 0x22034: case 0x22074:
        return problem==MOVED && park112.backing && offset==0x22034 ? 0x978 : 0x970;
    case 0x22038: return problem==BAD_PROFILE ? 0x1ef0000 : 0x3ef0000;
    case 0x2203c: return disables && problem!=NO_POST ? 0xf000 : 0xf001;
    case 0x2209c: return 0x200;
    case 0x120008: return problem==LOW && park112.backing ? 20 : 63-disables;
    case 0x4294: return (problem==FAULT && park112.backing) ||
                        (problem==POST_FAULT && disables) || (problem==LATE && park112.verified);
    default:return 0;
    }
}
static void reset_park(void) {
    memset(slot,0,sizeof(slot));
    memset(&park112,0,sizeof(park112));
    park112.gate="entry";
    wake_used112=false;
    bad_reg=disables=requests=park_attempts=fail_unmap=0;
}
#ifdef SRVROS_PRO112_REHEARSE
#include "test_pro112_rehearse.inc"
#else
static void wake_test112(void) {
    char cmd[]="srvros.storage=ram srvros.workspace-volume=0e535900 srvros.trackpad=gestures "
        "srvros.desktop=retina-trial srvros.desktop-release=50182200aeb47f6f "
        "srvros.vtd-window=pro112-no-read srvros.pro112-park=once";
    assert(pro112_wake_recipe(cmd));
    memcpy(strstr(cmd,"park"),"wake",4);
    assert(!pro112_wake_recipe(cmd));
    struct limine_memmap_entry e={.base=OP_NVS112,.length=OP_SIZE112,.type=LIMINE_MEMMAP_ACPI_NVS};
    entries[0]=&e;
    struct observation o={.gpu=&gpu,.cr3=0x1000,.complete=true};
    o.s[1]=(struct snapshot){.well={0xc0000000,0x40000000,0x40000000,0x40000000},
        .ddi=0x82010006,.conf=0xc0000008,.source=0x0b3f0707,.plane={0x98000400,0,11776},
        .fence={1,0x021ff05b}};
    struct gt112 g={.o=&o};
    wake_fixture=true;
    op_boxes=31;
    memset(entries112,0,sizeof(entries112));
    for (unsigned i=0x3ef0;i<0x3f00;i++) entries112[i]=STOLEN+4096*i+1;
    reset_park();
    assert(wake_trial112(&g,&map,false) && !requests);
    entries112[FULL-1]=entries112[0x3ef0];
    assert(wake_trial112(&g,&map,true) && !requests);
    entries112[FULL-1]=0;
    for (fail_map=1;fail_map<=24;fail_map++) {
        reset_park();
        assert(wake_trial112(&g,&map,true) && !requests && !disables);
        for (unsigned i=0;i<24;i++) assert(!slot[i]);
    }
    fail_map=0;
    for (problem=OK;problem<=CLEANUP;problem++) {
        reset_park();
        if (problem==CLEANUP) fail_unmap=COUNT(pages)+7;
        bool clean=wake_trial112(&g,&map,true);
        assert(clean==(problem<NO_POST));
        assert(disables==(problem==OK || problem>=NO_POST));
        assert(requests==((problem>=NO_POST && problem<=LATE) || problem==TIMEOUT ? 1u : 2u));
        if (clean) for (unsigned i=0;i<24;i++) assert(!slot[i]);
        if (problem==LATE) assert(park112.verified==1);
        if (problem==OK) {
            assert(park112.verified==2 && park112.control==0xf000 && park112.backing==3);
            assert(wake_trial112(&g,&map,true) && disables==1 && requests==2);
        }
    }
    reset_park();
    wake_fixture=false;
    entries[0]=&region;
}
#endif
