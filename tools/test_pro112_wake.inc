#include "../kernel/diagnostics/pro112_wake_recipe.h"

enum fault112 { NORMAL112, CACHE112, MAPPING112, ROUTE112, FW112, BUSY112, NOACK112,
                THREAD112, LOST112, DRIFT112, STUCK112, IDENTITY112 };
static enum fault112 fault112;
static unsigned stores112,words112;
bool vmm_diagnostic_sole_kernel_root(uint64_t root) {
    return root==0x1000 && !(fault112==IDENTITY112 && stores112);
}
bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool writable) {
    assert(bits==39 && writable==(va==WAKE112_VA));
    return slot[index_of(root,va)]==pa && !(fault112==MAPPING112 && va==WAKE112_VA+4096);
}
bool pro112_wake_cache(uint64_t root,const unsigned *offsets,unsigned count) {
    assert(root==0x1000 && ((offsets==pages && count==14) || (offsets==wake_pages112 && count==8)));
    return fault112!=CACHE112;
}
void pro112_test_wake_store(uint32_t value) {
    assert(stores112<2 && value==(stores112 ? 0x10000u : 0x10001u));
    assert(slot[COUNT(pages)]==BASE+0xa000);
    stores112++;
}
uint32_t pro112_test_wake_read(unsigned offset) {
    if (offset==HSW_REQ) return fault112==BUSY112 ? 2 : stores112==1;
    if (offset==HSW_ACK) {
        if (fault112==NOACK112 || (fault112==LOST112 && words112==7)) return 0;
        return stores112==1 || (fault112==STUCK112 && stores112==2);
    }
    assert(stores112==1);
    if (offset==HSW_THREAD) return fault112==THREAD112 ? 7 : 0;
    unsigned i=words112++%22;
    assert(offset==(i<16 ? hsw_engines[i/4]+0x30+4*(i%4) : hsw_extra[i-16]));
    return fault112==DRIFT112 && words112==44 ? 8 : i;
}
static void wake_test112(void) {
    char cmd[]="srvros.storage=ram srvros.workspace-volume=0e535900 srvros.trackpad=gestures "
        "srvros.desktop=retina-trial srvros.desktop-release=e24fd3b003d41c43 "
        "srvros.vtd-window=pro112-no-read srvros.pro112-wake=once";
    assert(pro112_wake_recipe(cmd) && !pro112_wake_recipe(NULL) && !pro112_wake_recipe(cmd+1));
    cmd[sizeof(cmd)-2]=0;
    assert(!pro112_wake_recipe(cmd));
    struct limine_memmap_entry e={.base=OP_NVS112,.length=OP_SIZE112,.type=LIMINE_MEMMAP_ACPI_NVS};
    entries[0]=&e;
    struct observation o={.gpu=&gpu,.cr3=0x1000,.complete=true};
    o.s[1]=(struct snapshot){.well={0xc0000000,0x40000000,0x40000000,0x40000000},
        .ddi=0x82010006,.conf=0xc0000008,.source=0x0b3f0707,.plane={0x98000400,0,11776},
        .fence={1,0x021ff05b}};
    struct gt112 g={.o=&o};
    wake_fixture=true;
    assert(wake_trial112(&g,&map,false) && !wake_used112 && !stores112);
    for (fail_map=1;fail_map<=22;fail_map++) {
        wake_used112=false;
        assert(wake_trial112(&g,&map,true) && !stores112);
        for (unsigned i=0;i<22;i++) assert(!slot[i]);
    }
    fail_map=0;
    for (fault112=NORMAL112;fault112<=IDENTITY112;fault112++) {
        wake_used112=false;
        stores112=words112=0;
        op_boxes=fault112==FW112 ? 0 : 31;
        bad_reg=fault112==ROUTE112 ? 0x64000 : 0;
        bool clean=wake_trial112(&g,&map,true);
        assert(clean==(fault112!=STUCK112 && fault112!=IDENTITY112));
        assert(stores112==(fault112>=CACHE112 && fault112<=BUSY112 ? 0u :
                           fault112==IDENTITY112 ? 1u : 2u));
        assert(words112==(fault112>=CACHE112 && fault112<=THREAD112 ? 0u :
                          fault112==LOST112 ? 7u : 44u));
        if (clean) for (unsigned i=0;i<22;i++) assert(!slot[i]);
        else memset(slot,0,sizeof(slot)); /* Simulate a cold reset after the halt. */
        if (fault112==NORMAL112) assert(wake_trial112(&g,&map,true) && stores112==2);
    }
    fault112=NORMAL112;
    stores112=words112=0;
    wake_used112=false;
    fail_unmap=COUNT(pages)+1;
    assert(!wake_trial112(&g,&map,true) && stores112==2);
    memset(slot,0,sizeof(slot));
    fail_unmap=0;
    wake_fixture=false;
    entries[0]=&region;
}
