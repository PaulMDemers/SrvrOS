#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_PRO112_BIND
#define SRVROS_PRO112_GT
#define SRVROS_PRO112_OPREGION
#define SRVROS_PRO112_ROUTE
#define SRVROS_PRO112_WAKE
#define PRO112_HOST
#include "../kernel/diagnostics/pro112_display.c"
#include "../kernel/diagnostics/pro112_route_profile.h"

static struct pci_device gpu={.device=2,.vendor_id=0x8086,.device_id=0x0d26,.class_code=3,
    .revision=8,.bar={0xa0000004,0,0x9000000c}};
static struct limine_framebuffer fb={.address=(void *)0x90000000,.width=2880,.height=1800,.pitch=11776,
    .bpp=32,.memory_model=1,.red_mask_size=8,.red_mask_shift=16,.green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
static struct limine_memmap_entry region={.base=BASE,.length=0x400000,.type=LIMINE_MEMMAP_RESERVED};
static struct limine_memmap_entry *entries[]={&region};
static struct limine_memmap_response map={.entries=entries,.entry_count=1};
static uint64_t slot[COUNT(pages)+TABLE_PAGES],clock_us;
static unsigned reads,fail_map,fail_unmap,bad_reg,route,drift,fence_reads;
static struct pci_device host;
static unsigned mode,ptes;
static bool board=true,off,wrong,stopped,frozen,skip;
bool display_profile_is_pro112_board(void){return board;}
bool timer_reference_ready(void){return true;}
uint64_t timer_monotonic_us(void){return clock_us+=frozen ? 0 : 5;}
uint64_t vmm_kernel_address_space(void){return 0x1000;}
uint64_t vmm_current_address_space(void){return 0x1000;}
const struct pci_device *pci_find_by_class(uint8_t c,uint8_t s){if(c==6 && !s)return &host;assert(c==3 && !s);return &gpu;}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t reg) {
    if(p==&host) {
        switch(reg) {
        case 0:return 0x0d048086;
        case 8:return 0x06000008;
        case 0x50:return mode==1 ? 0 : 0x211;
        case 0xb0:return STOLEN|1;
        case 0xb4:return TABLE|1;
        case 0xbc:return TOP|1;
        default:assert(0);
        }
    }
    assert(p==&gpu);
    if(reg==0xfc)return OP112;
    if(reg==0xe8)return 0x8000;
    if(reg==0x50)return 0x211;
    if(reg==0x5c)return STOLEN|1;
    switch(reg) {
    case 0:return 0x0d268086;
    case 4:return 0x100002;
    case 8:return 0x03000008;
    case 12:return 0;
    case 0x2c:return wrong ? 0x011a106b : 0x012e106b;
    case 0x34:return 0x40;
    case 0x40:return 0x30001;
    case 0x44:return off ? 3 : 0;
    default:assert(reg>=16 && reg<32);return p->bar[(reg-16)/4];
    }
}
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa){*pa=va;return true;}
static unsigned index_of(uint64_t cr3,uint64_t va) {
    assert(cr3==0x1000 && va>=WINDOW && va<WINDOW+sizeof(slot)/sizeof(*slot)*4096 && !(va&4095));
    return (va-WINDOW)/4096;
}
bool vmm_virt_to_phys_in_space(uint64_t cr3,uint64_t va,uint64_t *pa) {
    *pa=slot[index_of(cr3,va)];return *pa!=0;
}
static bool wake_fixture;
#ifdef SRVROS_PRO112_FLIP
static bool plane_rw;
static uint32_t test_surf,test_live,test_frame,test_count,ticks;
#endif
bool vmm_map_page_in_space(uint64_t cr3,uint64_t va,uint64_t pa,uint64_t flags) {
    unsigned i=index_of(cr3,va);
#ifdef SRVROS_PRO112_FLIP
    if (wake_fixture && i==6 && (flags&VMM_PAGE_WRITABLE)) {
        assert(pa==BASE+0x70000 && !plane_rw);
        plane_rw=true;
        flags&=~(uint64_t)VMM_PAGE_WRITABLE;
    }
#endif
    if (wake_fixture && i>=COUNT(pages) && pa!=page_pa(i)) {
        assert(!slot[i] && i<COUNT(pages)+COUNT(wake_pages112) && pa==BASE+wake_pages112[i-COUNT(pages)]);
        assert(flags==(VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE|(wake_writable112(i-COUNT(pages))?VMM_PAGE_WRITABLE:0)));
    } else assert(!slot[i] && (pa==page_pa(i) || (!i && (pa==BASE+0xa000 || pa==BASE+0x130000))) && flags==(VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE));
    if (i+1==fail_map) return false;
    slot[i]=pa;return true;
}
bool vmm_unmap_page_in_space(uint64_t cr3,uint64_t va,uint64_t *pa) {
    unsigned i=index_of(cr3,va);
    assert(slot[i]);
    if (i+1==fail_unmap) return false;
#ifdef SRVROS_PRO112_FLIP
    if (i==6) plane_rw=false;
#endif
    *pa=slot[i];slot[i]=0;return true;
}
void console_printf(const char *fmt, ...){(void)fmt;}
static unsigned route_reads,well_reads,drop_well;
static bool routing;
uint32_t pro112_test_read(unsigned reg) {
    if (wake_fixture) {
        if (reg>=0x45400 && reg<=0x4540c) return reg==0x45400 ? 0xc0000000 : 0x40000000;
        const uint32_t raw[]={0,0,0,0xc0000008,0x30000,0x30000,0x30000,0x82010006,0x98000400,
            0,0,0,0,0,0,0,0,0x800000,0,0,0x80000017,0,0,0,0x80,0x80002900};
        for (unsigned i=0;i<26;i++) if (reg==display_resource_offsets[i]) return raw[i]^(reg==bad_reg);
#ifdef SRVROS_PRO112_REHEARSE
#ifdef SRVROS_PRO112_FLIP
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
        if (reg==START112_DSL) return (1799+(ticks%160)*1852/160)%1852;
#endif
        if (reg==FP112_SURF) return test_surf;
        if (reg==FP112_LIVE) return test_live;
        if (reg==FP112_FRAME) return test_frame;
        if (reg==FP112_COUNT) return test_count;
#endif
        if (reg==0x6001c) return 0x0b3f0707;
        if (reg==0x70188) return 11776^(reg==bad_reg);
        if (reg==0x100000) return 1;
        if (reg==0x100004) return 0x021ff05b;
        if ((reg>=0x100000 && reg<0x100100) || reg==0x6f000 || reg==0x6f00c || reg==0x6f010) return 0;
        for (unsigned i=0;i<COUNT(plane_regs);i++) if (reg==0x70000+plane_regs[i]) return 0;
#endif
        assert(0);
    }
    if (routing) {
        if (reg>=0x45400 && reg<=0x4540c) return ++well_reads==drop_well ? 0 : 1u<<30;
        unsigned i=route_reads++%DISPLAY_RESOURCE_COUNT;
        assert(reg==display_resource_offsets[i]);
        if (reg==bad_reg) return UINT32_MAX;
        if (i==3) return 0xc0000008;
        if (i==7) return 0x82010006;
        if (i==8) return 0x98000400;
        return 0;
    }
    unsigned pipe=route ? route-4 : 0;
    unsigned base=0x70000+4096*pipe;
    reads++;
    for(unsigned i=0;i<COUNT(pages);i++) assert(slot[i]==BASE+pages[i]);
    if (bad_reg==reg) return UINT32_MAX;
    if (reg>=0x45400 && reg<=0x4540c) return 1u<<30;
    if (reg==0x6f400) return 0x82010006|(route<<12);
    if (reg==0x7f008) return 0xc0000008;
    if (reg==0x6f000) return (3039u<<16)|2879;
    if (reg==0x6f00c || reg==0x6f010) return (1851u<<16)|1799;
    if (reg==0x6001c+4096*pipe) return (2879u<<16)|1799;
    if (reg==base+0x40) return stopped ? 1 : 0xfffffffeu+(skip?2:1)*(clock_us/16667);
    if (reg==base) return 1800;
    if (reg>=0x100000 && reg<0x100100 && !(reg&3)) {
        fence_reads++;
        if (reg==0x100000) return 1;
        if (reg==0x100004) return 0x021ff05b;
        return reg==drift && fence_reads>64 ? 1 : 0;
    }
    for(unsigned i=0;i<8;i++) if(reg==base+plane_regs[i])
        return i==0 ? 0x98000400 : i==2 ? 11776 : 0;
    assert(0);return 0;
}
static void run(const char *expected,unsigned mapped) {
    struct observation o={.gpu=&gpu,.cr3=0x1000};
    clock_us=reads=fence_reads=0;
    const char *result=observe(&o,&fb,&map);
    assert(!strcmp(result,expected) && o.mapped==mapped);
    if (!strcmp(result,"observed")) {
        assert(o.samples==2 && o.edges==5 && fence_reads==128);
        assert(o.edge[4].frame==3 && o.s[0].plane[2]==11776);
    }
    if (mapped<COUNT(pages)) assert(!reads);
    assert(retire(&o)==!fail_unmap);
    for(unsigned i=0;i<COUNT(pages);i++)assert(!!slot[i]==(fail_unmap==i+1));
}
bool pmm_frames_have_tag(uint64_t pa,uint64_t count,enum pmm_frame_tag tag) {
    assert(tag==PMM_FRAME_FREE && (count==4096 || count==RAM112_PAGES%4096));
    assert(pa>=0x400000 && pa+count*4096<=TABLE);
    if (mode==9 && ptes==2*FULL) return false;
    return mode!=10 && pa>=0x600000;
}
#ifdef SRVROS_PRO112_REHEARSE
static uint32_t live_table[FULL];
#endif
uint32_t pro112_test_pte(unsigned i) {
#ifdef SRVROS_PRO112_REHEARSE
    if (wake_fixture) return live_table[i];
#endif
    assert(i==ptes%FULL && slot[COUNT(pages)+i/1024]==BASE+0x200000+4096*(i/1024));
    ptes++;
    if (mode==2 && i==19) return UINT32_MAX;
    if (mode==3 && ptes==2*FULL) return 1;
    if (mode==4) clock_us+=4;
    if (i==FULL-1) return 0x200001;
    if (i==APERTURE) return STOLEN|1;
    if (i<LIVE) return (STOLEN+4096*i)|0x801;
    if (i==LIVE || i==FENCED) return STOLEN|1;
    if (i==FENCED+1) return STOLEN|0x11;
    return 0;
}
static void audit_test(unsigned scenario,const char *expected) {
    struct observation o={.gpu=&gpu,.cr3=0x1000};
    struct ggtt_audit a={0};
    mode=scenario;clock_us=ptes=fence_reads=0;
    assert(!strcmp(observe(&o,&fb,&map),"observed"));
    if (mode==5) o.s[1].plane[3]=4096;
    if (mode==6) fail_map=COUNT(slot);
    if (mode==7) drift=0x1000fc;
    struct limine_memmap_entry ram={.base=0x100000,.length=0x4000000,.type=LIMINE_MEMMAP_USABLE};
    entries[0]=&ram;
    assert(!strcmp(audit_ggtt(&o,&map,&a),expected));
    entries[0]=&region;
    if (mode==9) assert(a.candidate==0x600000 && !a.rechecked);
    if (mode==10) assert(!a.candidate && !a.rechecked);
    if (!mode) {
        assert(a.candidate==0x600000 && a.rechecked && a.runs==9);
        assert(a.part[3].live_alias==1 && a.part[3].present==2);
        assert(a.upper_start==APERTURE+1 && a.upper_longest==FULL-APERTURE-2);
        assert(a.reads==2*FULL && a.passes==2 && a.unique==LIVE);
        assert(a.part[0].stolen==LIVE && !a.part[0].breaks && a.part[0].cache_mask==256);
        assert(a.part[1].live_alias==1 && a.part[2].live_alias==1 && a.part[2].stolen==1);
        assert(a.start==FENCED+2 && a.longest==APERTURE-a.start);
        assert(!a.reserved_ram && !a.reserved_table);
    }
    if (mode==1 || mode==5 || mode==6) assert(!ptes);
    if (mode==8) fail_unmap=COUNT(slot);
    assert(retire(&o)==(mode!=8));
    for(unsigned i=0;i<COUNT(slot);i++)assert(!!slot[i]==(fail_unmap==i+1));
    fail_map=drift=0;
}
static unsigned reservation_calls;
bool pro112_reservation_trial(uint64_t base) {
    assert(base==0x600000);
    reservation_calls++;
    return false; /* A cleanup failure must reach the boot caller. */
}
void console_write(const char *text) { (void)text; }
static void bind_test(void) {
    struct snapshot plane={.ddi=0x82010006,.conf=0xc0000008,.source=0x0b3f0707,
        .plane={0x98000400,0,11776},.fence={1,0x021ff05b}};
    uint64_t base=0x800000;
    struct ggtt_audit a={.rechecked=true,.candidate=base,.passes=2,.runs=3,
        .reserved_ram=true,.reserved_table=true};
    for (unsigned i=0;i<FULL;i++) entries112[i]=STOLEN+1+(i<FENCED ? i*4096 : 0);
    a.hash=hash112(entries112,FULL);
    plane.plane[6]=1; assert(!plan112(&a,&plane)); plane.plane[6]=0;
    plane.fence[4]=1; assert(!plan112(&a,&plane)); plane.fence[4]=0;
    for (unsigned i=0;i<3;i++) {
        unsigned index=i==0 ? APERTURE-1 : FULL-1;
        entries112[index]=i==0 ? base+4096*(RAM112_PAGES-1)+1 : i==1 ? 0 : STOLEN+4097;
        a.hash=hash112(entries112,FULL);
        assert(!plan112(&a,&plane));
        entries112[index]=STOLEN+1;
    }
    assert(!plan112(&a,&plane));
    a.hash=hash112(entries112,FULL);
    assert(plan112(&a,&plane) && !plan112(&a,&plane));
    assert(!apply112(0,LIVE) && !apply112(1,RAM112_PAGES+1));
    unsigned prefixes[]={0,1,1023,1024,LIVE/2,LIVE-1,LIVE,PARTIAL112,RAM112_PAGES-1,RAM112_PAGES};
    for (unsigned i=0;i<COUNT(prefixes);i++) {
        assert(apply112(5,prefixes[i]) && !apply112(6,LIVE) && !undo112(4));
        assert(undo112(5) && !undo112(5) && matches112(0));
    }
    assert(!pro112_bind_begin(base+4096,7) && pro112_bind_begin(base,7));
    assert(!pro112_bind_end(base,6) && !pro112_bind_end(base+4096,7));
    for (unsigned b=0;b<FRAME112_COUNT;b++) {
        for (unsigned i=0;i<SLOT112_PAGES;i++) {
            unsigned expected=i<LIVE ? base+(b*LIVE+i)*4096+1 : STOLEN+1;
            assert(lease112.copy[1+b*SLOT112_PAGES+i]==expected);
        }
    }
    unsigned corrupt[]={0,1,LIVE,LIVE+1,LIVE+128,WORDS112-SLOT112_PAGES+1,
                        WORDS112-SLOT112_PAGES+LIVE,WORDS112-SLOT112_PAGES+LIVE+128,WORDS112+1};
    for (unsigned i=0;i<COUNT(corrupt);i++) {
        lease112.copy[corrupt[i]]^=1;
        assert(!pro112_bind_end(base,7) && lease112.generation==7);
        lease112.copy[corrupt[i]]^=1;
    }
    entries112[1]^=1;
    assert(!pro112_bind_end(base,7));
    entries112[1]^=1;
    assert(pro112_bind_end(base,7) && matches112(0) && !lease112.generation);
}

static unsigned gt_reads,gt_bad;
uint32_t pro112_test_gt(uint32_t reg) {
    assert(reg==(gt_reads%2 ? INTEL_GT_ACK : INTEL_GT_REQUEST));
    assert(slot[0]==BASE+(reg&~4095u));
    gt_reads++;
    return gt_reads==gt_bad ? UINT32_MAX : 0;
}
static bool op_wb=true,op_user;
static unsigned op_reads,op_boxes;
bool pro112_opregion_wb(uint64_t root) {return root==0x1000 && op_wb;}
bool vmm_diagnostic_kernel_alias(uint64_t root,uint64_t va,uint64_t pa,uint32_t n,unsigned bits,
        struct vmm_alias_observation *a,struct vmm_range_observation *d) {
    assert(root==0x1000 && va==OP_VA112 && pa==OP_PAGE112 && n==1 && bits==39 && !d);
    *a=(struct vmm_alias_observation){.pages=1,.leaves=1,.leaf_sizes=2,.user=op_user};
    return true;
}
uint32_t pro112_test_fw(unsigned i) {
    uint32_t words[13]={0x65746e49,0x6172476c,0x63696870,0x6d654d73,8,0x02000000,op_boxes};
    assert(i<13 && (i<7 || op_boxes));
    op_reads++;
    return words[i];
}
static void op_test(struct gt112 *g) {
    struct limine_memmap_entry e={.base=OP_NVS112,.length=OP_SIZE112,.type=LIMINE_MEMMAP_ACPI_NVS};
    entries[0]=&e;
    op_report(g,&map,false);
    op_user=true;op_report(g,&map,true);op_user=false;
    op_wb=false;op_report(g,&map,true);op_wb=true;
    e.length--;op_report(g,&map,true);e.length++;
    struct op112 f={.gt=g,.mem=&map};
    uint32_t v;
    assert(!op_reads && !op_read(&f,0,&v) && !op_open(&f,OP_PAGE112+4096));
    assert(op_open(&f,OP_PAGE112) && !op_read(&f,0x308,&v) && op_close(&f));
    op_report(g,&map,true);
    assert(op_reads==14);
    op_boxes=31;op_reads=0;
    struct intel_fw_result result;
    f.checks=0;
    assert(op_probe(&f,&result) && !f.active && op_reads==26 && f.checks==3);
    entries[0]=&region;
}
static void gt_test(void) {
    struct observation o={.gpu=&gpu,.cr3=0x1000};
    struct gt112 g={.o=&o};
    struct intel_gt_preflight_result a,b;
    uint32_t word;
    assert(!gt_map(&g,0x22000) && !gt_read(&g,INTEL_GT_THREAD,&word));
    assert(gt_probe(&g,&a,0) && gt_probe(&g,&b,1) && gt_equal(&a,&b));
    op_test(&g);
    assert(gt_reads==8 && g.retired==8 && !slot[0]);
    b.endpoint.asls++;
    assert(!gt_equal(&a,&b));
    b=a;b.sample[0].begin_us=a.sample[1].end_us;b.sample[0].ack=1;
    assert(!gt_equal(&a,&b));
    for (gt_bad=1;gt_bad<=4;gt_bad++) {
        gt_reads=0;
        assert(!gt_probe(&g,&a,0) && a.status==GTP_READ && gt_reads==gt_bad && !slot[0]);
    }
    gt_reads=gt_bad=0;
    wrong=true;assert(!gt_probe(&g,&a,0));wrong=false;
    slot[0]=123;assert(!gt_probe(&g,&a,0) && slot[0]==123);slot[0]=0;
    fail_map=1;assert(!gt_probe(&g,&a,0) && !g.reg && !gt_reads);fail_map=0;
    frozen=true;assert(!gt_probe(&g,&a,0) && a.status==GTP_CLOCK && !slot[0]);frozen=false;
    fail_unmap=1;
    assert(!gt_probe(&g,&a,0) && g.poison && a.retained && slot[0]);
    assert(!gt_probe(&g,&b,1));
    fail_unmap=0;slot[0]=0;
    struct limine_memmap_entry e={.base=0x7fa00000,.length=12288,.type=LIMINE_MEMMAP_ACPI_NVS};
    entries[0]=&e;
    assert(gt_nvs(&map,0x7fa00190) && !gt_nvs(&map,0xfffffff0));
    e.length=8192;assert(!gt_nvs(&map,0x7fa00190));
    e.length=12288;e.type=LIMINE_MEMMAP_USABLE;assert(!gt_nvs(&map,0x7fa00190));
    entries[0]=&region;
}

static void route_profile_test(void) {
    struct display_resource_snapshot s={
        .begin=372280,.end=372292,.state=1,.read_count=26,
        .before={0xc0000000,0x40000000,0x40000000,0x40000000},
        .after={0xc0000000,0x40000000,0x40000000,0x40000000},
        .raw={0,0,0,0xc0000008,0x30000,0x30000,0x30000,0x82010006,0x98000400,
              0,0,0,0,0,0,0,0,0x800000,0,0,0x80000017,0,0,0,0x80,0x80002900}
    };
    struct display_resource_snapshot last=s;
    last.begin=498931;
    last.end=498946;
    assert(pro112_route_pair_matches(&s,&last));
    assert(!pro112_route_pair_matches(&last,&s) && !pro112_route_pair_matches(&s,&s));
    last.begin=s.end;
    last.end=last.begin+15;
    assert(!pro112_route_pair_matches(&s,&last));
    last.begin++;
    assert(pro112_route_pair_matches(&s,&last));
    last.raw[20]=0x80000011;
    assert(!pro112_route_pair_matches(&s,&last));
    assert(!pro112_route_pair_matches(NULL,&last) && !pro112_route_pair_matches(&s,NULL));
    for (unsigned i=0;i<26;i++) for (unsigned bit=0;bit<32;bit++) {
        s.raw[i]^=1u<<bit;
        assert(!pro112_route_matches(&s));
        s.raw[i]^=1u<<bit;
    }
    for (unsigned i=0;i<4;i++) {
        s.before[i]^=1;
        assert(!pro112_route_matches(&s));
        s.before[i]^=1;
        s.after[i]^=1;
        assert(!pro112_route_matches(&s));
        s.after[i]^=1;
    }
    s.read_count--;
    assert(!pro112_route_matches(&s));
    s.read_count++;
    s.raw[3]=0xc0000018;s.raw[7]=0x82200000;s.raw[8]=0x98004400;s.raw[20]=0x80000011;
    assert(!pro112_route_matches(&s));
}

static void route_test(void) {
    struct observation o={.gpu=&gpu,.cr3=0x1000};
    struct display_resource_snapshot r[2]={0};
    assert(!strcmp(observe(&o,&fb,&map),"observed"));
    for (unsigned i=0;i<DISPLAY_RESOURCE_PAGES;i++) {
        unsigned found=0;
        for (unsigned j=0;j<COUNT(pages);j++) found+=pages[j]==display_resource_pages[i];
        assert(found==1);
    }
    routing=true;
    for (unsigned n=0;n<2;n++) assert(route112_capture(&o,&r[n]));
    assert(route112_same(r) && route_reads==52 && well_reads==16);
    for (unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i++) {
        r[1].raw[i]^=1;
        assert(!route112_same(r));
        r[1].raw[i]^=1;
        struct display_resource_snapshot bad={0};
        bad_reg=display_resource_offsets[i];route_reads=well_reads=0;
        assert(!route112_capture(&o,&bad) && !bad.state && route_reads==i+1 && well_reads==8);
    }
    bad_reg=0;
    for (drop_well=1;drop_well<=8;drop_well++) {
        struct display_resource_snapshot bad={0};
        route_reads=well_reads=0;
        assert(!route112_capture(&o,&bad) && route_reads==(drop_well<=4 ? 0u : 26u));
    }
    drop_well=0;
    routing=false;
    assert(retire(&o));
    assert(!route112_capture(&o,&r[0]));
}

#ifdef SRVROS_PRO112_PARK_ONCE
#include "test_pro112_park.inc"
#else
#include "test_pro112_wake.inc"
#endif
int main(void) {
    bind_test();
    struct ggtt_audit a={.passes=2,.runs=5,.reserved_ram=true,.reserved_table=true,
        .candidate=0x600000,.rechecked=true};
    assert(!reserve_after_retirement(&a,false) && !reservation_calls);
    a.rechecked=false;
    assert(reserve_after_retirement(&a,true) && !reservation_calls);
    a.rechecked=true;a.runs=0;
    assert(reserve_after_retirement(&a,true) && !reservation_calls);
    a.runs=5;
    assert(!reserve_after_retirement(&a,true) && reservation_calls==1);
    assert(intel_boot_select(INTEL_BOOT_OBSERVER));
    board=false;run("host",0);board=true;
    region.type=LIMINE_MEMMAP_USABLE;run("host",0);region.type=LIMINE_MEMMAP_RESERVED;
    wrong=true;run("identity",0);wrong=false;
    off=true;run("identity",0);off=false;
    for(fail_map=1;fail_map<=COUNT(pages);fail_map++)run("mapping",fail_map-1);
    fail_map=0;
    bad_reg=0x45400;run("well",COUNT(pages));
    bad_reg=0x701ac;run("plane",COUNT(pages));
    bad_reg=0x1000fc;run("fence",COUNT(pages));bad_reg=0;
    drift=0x1000fc;run("unstable",COUNT(pages));drift=0;
    stopped=true;run("clock",COUNT(pages));stopped=false;
    frozen=true;run("poll-limit",COUNT(pages));frozen=false;
    skip=true;run("frame-gap",COUNT(pages));skip=false;
    route=7;run("edp",COUNT(pages));
    for(route=4;route<=6;route++)run("observed",COUNT(pages));
    route=0;run("observed",COUNT(pages));
    gt_test();
    route_test();
    route_profile_test();
    wake_test112();
    struct limine_memmap_entry memory={.base=TABLE,.length=TOP-TABLE,.type=LIMINE_MEMMAP_RESERVED};
    entries[0]=&memory;
    assert(covered(&map,TABLE,STOLEN) && covered(&map,STOLEN,TOP));
    memory.type=LIMINE_MEMMAP_USABLE;assert(!covered(&map,TABLE,STOLEN));
    entries[0]=&region;
    audit_test(0,"observed");audit_test(1,"bridge");audit_test(2,"ambiguous");
    audit_test(3,"unstable");audit_test(4,"timeout");audit_test(5,"plane");
    audit_test(6,"mapping");audit_test(7,"changed");audit_test(9,"observed");audit_test(10,"observed");audit_test(8,"observed");
    puts("Pro11,2 display: identity, RO mappings, eDP A/B/C, fences, full GGTT, PMM exclusions, clock, wrap and cleanup passed");
}
