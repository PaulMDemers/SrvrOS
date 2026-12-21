/* Linux host only, included after the actual VMM and Pro CPU fixture.
 * No MMIO dereference. Read generated words for the translated page only.
 * Keep the guard ACTIVE with a selective, owner-bound mutation filter. */
#include "../kernel/diagnostics/pro121_efi_fixture.h"
enum { WINDOW_VA=0x3000, TABLE_PAGES=2048, TABLE_OFF=0x800000 };
static const uint64_t window_flags=VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE;
static struct {
    uint64_t epoch,serial,translation;
    unsigned completed,invalidations,cycles,other_invalidations;
    bool busy,injected,changing,attached;
    const char *fault;
} window;
static bool parallel_permits(enum reserved_mutation,uint64_t,uint64_t,uint64_t);
static void parallel_invlpg(uint64_t);
static _Thread_local unsigned cpu_index;
static bool parallel_active,shoot_pending,lifecycle;
#include "pro121_selective_guard.inc"
static bool inject(const char *name) {
    if(strcmp(window.fault,name))return false;
    window.injected=true;
    return true;
}
static void interrupt_callback(bool mapped);
static void inspect_invlpg(uint64_t address) {
    if(cpu_index) {parallel_invlpg(address);return;}
    if(address!=WINDOW_VA) {
        assert(reserved_mutations==1 && !window.changing);
        ++window.other_invalidations;
        assert(!vmm_map_page_in_space(root,0x9000,RAM_FIRST,0)); /* nested writer */
        return;
    }
    assert(window.busy && window.changing);
    assert(!vmm_map_page_in_space(root,OTHER_VA,RAM_FIRST,0));
    ++window.invalidations;
    interrupt_callback(tables[3][3]!=0);
    /* Simulate a stale CPU translation even after the leaf was cleared. */
    if(!tables[3][3] && window.completed==17 && inject("invalidate"))return;
    window.translation=tables[3][3];
}
static bool owner_live(void) {
    return !shoot_pending && !parallel_active && inspection_context() && !reserved_mutations && !window.changing && unique_path();
}
/* Require the rest of the MMIO table to remain absent, even for a
 * different page or a huge alias. No reserved RAM tags for the GGTT. */
static bool absent_except(unsigned block) {
    struct vmm_physical_span q[2];
    unsigned n=0;
    if(block)q[n++]=(struct vmm_physical_span){ggtt,block};
    if(block+1<TABLE_PAGES)q[n++]=(struct vmm_physical_span){
        ggtt+(block+1)*4096ull,TABLE_PAGES-block-1};
    struct vmm_unmapped_detail why;
    return vmm_diagnostic_kernel_physical_unmapped(root,q,n,39,state.ram,state.count,&result,&why);
}
static bool vacant_window(void) {
    uint64_t physical;
    return owner_live() && !tables[3][3] && !window.translation &&
        !vmm_virt_to_phys_in_space(root,WINDOW_VA,&physical) &&
        absent_except(TABLE_PAGES) && owner_live();
}
static bool exact_leaf(uint64_t serial,unsigned block) {
    uint64_t physical;
    struct vmm_alias_span leaf={WINDOW_VA,ggtt+block*4096ull,1};
    return owner_live() && window.busy && serial==window.serial &&
        block==window.completed%TABLE_PAGES && window.translation==tables[3][3] &&
        window.translation==(leaf.physical|window_flags|VMM_PAGE_PRESENT) &&
        vmm_virt_to_phys_in_space(root,WINDOW_VA,&physical) && physical==leaf.physical &&
        vmm_diagnostic_readonly_register_aliases(root,&leaf,1,39,state.ram,state.count) &&
        absent_except(block) && owner_live();
}
#include "pro121_parallel.inc"
#include "pro121_preemption.inc"
static void interrupt_callback(bool mapped) {
    interrupt_at(mapped?MAP_CALLBACK:UNMAP_CALLBACK);
}
#include "pro121_peer_switch.inc"
static void competitors(uint64_t page) {
    struct vmm_unmapped_detail why;
    uint64_t old=42;
    if(peers.enabled) {
        peers.serial=window.serial;
        assert(!handoff(1));
    }
    assert(!vmm_map_page_in_space(root,0x5000,page,VMM_PAGE_WRITABLE));
    assert(!vmm_map_page_in_space(root,WINDOW_VA,RAM_FIRST,0));
    assert(!vmm_map_page_in_space(root,0x403000,RAM_FIRST,0)); /* sparse hole */
    assert(!vmm_map_page_in_space(root,0x40003000,RAM_FIRST,0)); /* another directory */
    assert(!vmm_map_page_in_space(root,0xffff800000003000ull,RAM_FIRST,0));
    assert(!vmm_map_page_in_space(root,OTHER_VA,ggtt+(2047-window.completed%2048)*4096ull,0));
    assert(!vmm_map_page_in_space(root,OTHER_VA,root+3*4096,0));
    assert(!vmm_map_page_in_space(root,OTHER_VA,RAM_FIRST,VMM_PAGE_USER));
    assert(!vmm_map_page_in_space(root,OTHER_VA,RAM_FIRST,ggtt));
    assert(!vmm_map_page_in_space(root+4096,OTHER_VA,RAM_FIRST,0));
    assert(!vmm_map_page_in_space(root,OTHER_VA,0xc0070000,0));
    assert(!vmm_map_page_in_space(root,OTHER_VA,0xb0000000ull+16111*4096,0));
    assert(!vmm_ensure_page_in_space(root,WINDOW_VA,page,window_flags));
    assert(!vmm_map_page_in_space(root,0x5000,data,VMM_PAGE_WRITABLE));
    assert(!vmm_map_page_in_space(root,0x5000,aperture,VMM_PAGE_WRITABLE));
    assert(!vmm_map_page_in_space(root,0x5000,ring_data,VMM_PAGE_WRITABLE));
    assert(!vmm_protect_page_in_space(root,WINDOW_VA,VMM_PAGE_WRITABLE));
    assert(!vmm_unmap_page_in_space(root,WINDOW_VA,&old) && old==42);
    assert(!vmm_reserved_guard_close(&state.guard,&result,&why) && why.walk.reason==VMM_ALIAS_BUSY);
    assert(!vmm_reserved_guard_unpin_io_page(&state.guard,root,aperture,&window));
    ordinary_cycle(tables[3][3]?WINDOW_VA+4096:WINDOW_VA-4096,
                   tables[3][3]?RAM_END-4096:RAM_FIRST);
    /* Reuse the exact slot index in independent tables, including the
     * final directory entry. A wrong-table lookup would hit the slot. */
    for(unsigned i=1;i<INSPECTION_LEAVES;i++) {
        uint64_t sibling=regions[i]+WINDOW_VA;
        assert(!vmm_map_page_in_space(root,sibling,page,window_flags));
        assert(!vmm_map_page_in_space(root,sibling,(uint64_t)tables[3+i],0));
        ordinary_cycle(sibling,RAM_FIRST+(16+i)*4096ull);
    }
    for(unsigned i=0;i<INSPECTION_LEAVES;i++) {
        uint64_t physical=0;
        assert(vmm_virt_to_phys_in_space(root,regions[i]+OTHER_VA+4096,&physical));
        assert(physical==RAM_FIRST+(1+i)*4096ull);
    }
    assert(owner_live());
}
static void corrupt_leaf(void) {
    if(inject("crosslink"))tables[2][511]=tables[2][1];
    if(inject("detach"))tables[2][1]=0;
    if(inject("swap")) {
        uint64_t tmp=tables[2][1];
        tables[2][1]=tables[2][511];
        tables[2][511]=tmp;
    }
    if(inject("extra"))tables[2][2]=tables[2][0];
    if(inject("superpage"))tables[2][511]=RAM_FIRST|0x83;
    if(inject("siblingpt"))tables[4][3]=(uint64_t)tables[5]|3;
    if(inject("siblingggtt"))tables[5][3]=tables[3][3];
    if(inject("latept"))tables[3][4]=(root+3*4096)|3;
    if(inject("lostepoch"))window.epoch=0;
    if(inject("shared"))tables[2][1]=tables[2][0];
    if(inject("borrower"))reserved_guard.io_borrower=&state;
    if(inject("root"))test_cr3^=4096;
    if(inject("irq"))test_rflags|=512;
    if(inject("wp"))inspect_cr0=0;
    if(inject("epoch"))++state.guard.epoch;
    if(inject("writable"))tables[3][3]|=VMM_PAGE_WRITABLE;
    if(inject("user"))tables[3][3]|=VMM_PAGE_USER;
    if(inject("execute"))tables[3][3]&=~VMM_PAGE_NO_EXECUTE;
    if(inject("cache"))tables[3][3]^=VMM_PAGE_WRITE_THROUGH;
    if(inject("redirect"))tables[3][3]^=4096;
    if(inject("duplicate"))tables[3][4]=tables[3][3];
    if(inject("remote"))tables[3][4]=(ggtt+2047*4096ull)|3;
}
static bool window_words(unsigned off,unsigned n,uint32_t *out) {
    if(!out || window.busy || schedule.suspended || schedule.failed || schedule.cancelled ||
       !vacant_window())return false;
    if(off<TABLE_OFF)return model_words(off,n,out);
    unsigned block=window.completed%TABLE_PAGES;
    if(n!=1024 || window.completed>=2*TABLE_PAGES || off!=TABLE_OFF+block*4096)return false;
    interrupt_at(BEFORE_MAP);
    if(!dispatch_inspection())return false;
    uint64_t page=ggtt+block*4096ull,old=0,serial=++window.serial;
    window.busy=true;
    competitors(page);
    /* Private VMM implementation only inside this host translation unit.
     * No public mapping exception, owner token or native entry point. */
    window.changing=true;
    if(!vmm_map_page_in_space_impl(root,WINDOW_VA,page,window_flags))return false;
    window.changing=false;
    if(!exact_leaf(serial,block))return false;
    assert(!exact_leaf(serial-1,block) && !window_words(off,n,out));
    if(serial>TABLE_PAGES)assert(!exact_leaf(serial-TABLE_PAGES,block));
    competitors(page);
    interrupt_at(MAPPED);
    uint32_t scratch[1024]={0};
    unsigned mapped=TABLE_OFF+(unsigned)((window.translation&PAGE_MASK)-ggtt);
    if(!schedule.cancel) {
        uint32_t source[1024];
        if(!model_words(mapped,n,source))return false;
        memcpy(scratch,source,sizeof(scratch)/2);
        interrupt_at(HALF_READ);
        if(!schedule.cancel)memcpy(scratch+512,source+512,sizeof(scratch)/2);
    }
    if(window.completed==17) {
        corrupt_leaf();
        if(!owner_live())assert(!vmm_map_page_in_space(root,OTHER_VA,RAM_FIRST,0));
    }
    if(!exact_leaf(serial,block))return false;
    bool parallel=window.completed==17 && (lifecycle || !strncmp(window.fault,"smp-",4));
    if(parallel && !parallel_trial()) {
        stop_cpus();
        return false;
    }
    if(window.completed==17 && (inject("unmap") || (schedule.cancel && inject("pause-unmap"))))tables[3][3]=0;
    window.changing=true;
    if(!vmm_unmap_page_in_space_impl(root,WINDOW_VA,&old) || old!=page)return false;
    window.changing=false;
    if(parallel) {
        bool flushed=shoot(WINDOW_VA);
        stop_cpus();
        if(!flushed)return false;
    }
    if(!vacant_window() || window.invalidations!=2*serial)return false;
    if(window.completed==4095 && inject("drift"))scratch[1022]^=2;
    window.busy=false;
    interrupt_at(AFTER_UNMAP);
    if(!dispatch_inspection())return false;
    if(!schedule.enabled && peers.enabled && (window.completed==17 || (window.completed+1)%64==0) &&
       !peer_round())return false;
    interrupt_at(PUBLISH);
    if(!dispatch_inspection())return false;
    memcpy(out,scratch,sizeof(scratch));
    ++window.completed;
    return true;
}
static bool scheduled_words(unsigned off,unsigned n,uint32_t *out) {
    if(off<TABLE_OFF)return window_words(off,n,out);
    uint32_t before[1024];
    assert(n==1024);
    memcpy(before,out,sizeof(before));
    if(window_words(off,n,out))return true;
    assert(!memcmp(before,out,sizeof(before)));
    if(!schedule.cancelled)schedule.failed=true;
    assert(!window_words(off,n,out) && !resumable(schedule.saved));
    return false;
}
static int inspection_case(const char *fault) {
    reset_cpu();
    with_ring=true;
    window.fault=fault;
    struct pro121_efi_expected x={.synthetic=true,.release=1,.nonce=44,.exited=55,
                                   .page=0x203000,.cpu=0,.smi=5};
    assert(pro121_collect(&model,&x));
    x.initial=x.live;
    memset(&x.live,0,sizeof(x.live));
    struct pro121_reader reader=model;
    reader.words=window_words;
    const struct vmm_physical_span backing[]={{data,4000},{data+4000*4096ull,160},{ring_data,16}};
    const struct vmm_physical_span image={aperture,4000},tail={aperture+4000*4096ull,160};
    uint64_t ring[16];
    for(unsigned i=0;i<16;i++)ring[i]=0xb0000000ull+(16111+i)*4096ull;
    install_siblings();
    if(inject("dag"))tables[2][1]=tables[2][0];
    if(inject("ptalias"))tables[3][4]=(root+3*4096)|3;
    if(inject("existing"))tables[3][4]=ggtt|3;
    if(inject("large"))tables[2][1]=ggtt|0x83;
    if(inject("occupied"))tables[3][3]=0x500003;
    struct vmm_unmapped_detail why;
    assert(vmm_reserved_guard_begin_dual_aperture_ports(&state.guard,root,backing,3,39,
        state.ram,state.count,image,tail,ring,16,&result,&why));
    assert(vmm_reserved_guard_check(&state.guard,&result,&why));
    bool attached=attach_inspection();
    if(attached) {
        assert(!attach_inspection());
        for(unsigned i=0;i<INSPECTION_LEAVES;i++)
            assert(vmm_map_page_in_space(root,regions[i]+OTHER_VA+4096,
                                         RAM_FIRST+(1+i)*4096ull,VMM_PAGE_NO_EXECUTE));
    }
    lifecycle=!strncmp(fault,"life-",5);
    inbox.enabled=!strncmp(fault,"async-",6);
    schedule.enabled=inbox.enabled || !strcmp(fault,"preempt") || !strncmp(fault,"cancel-",7) || !strncmp(fault,"pause-",6);
    if(lifecycle || schedule.enabled || !strncmp(fault,"smp-",4))reader.words=scheduled_words;
    bool multi=lifecycle || schedule.enabled || !strcmp(fault,"multi") || !strncmp(fault,"peer-",5);
    if(multi)register_peers();
    if(!strcmp(fault,"clean")) {
        uint32_t sentinel[1024]={42};
        assert(!window_words(TABLE_OFF+1,1024,sentinel));
        assert(!window_words(TABLE_OFF+4096,1024,sentinel));
        assert(!window_words(TABLE_OFF,1023,sentinel));
        assert(sentinel[0]==42 && !window.serial && !window.busy && vacant_window());
    }
    if(inbox.enabled)start_producer();
    bool collected=attached && vacant_window() && pro121_collect(&reader,&x);
    if(inbox.enabled) {
        stop_producer();
        if(collected || !strcmp(fault,"async-cleanup")) {
            assert(inbox.received==4 && inbox.extra==3 && inbox.served==1 &&
                   inbox.stale==1 && inbox.denied==9 && inbox.collisions==2);
            if(!collected) {
                uint64_t pa=0;
                assert(vmm_virt_to_phys_in_space(root,COMPETE_VA,&pa) && pa==inbox.queue[0].second);
            }
        } else {
            assert(!inbox.served && !inbox.denied);
            assert(inbox.received==(inbox.cancelling?3u:inbox.storm?5u:4u));
        }
    }
    if(schedule.enabled && !collected) {
        struct pro121_efi_snapshot empty={0};
        assert(window.injected && !memcmp(&x.live,&empty,sizeof(empty)));
        assert(window.completed==(!strcmp(fault,"cancel-last")?4095u:17u));
        assert(schedule.cancelled!=schedule.failed);
        if(schedule.cancelled) {
            assert((inbox.cancelling || !strncmp(fault,"cancel-",7)) && !window.busy && !schedule.suspended);
            assert(!schedule.pending && !peers.active && vacant_window());
        }
    }
    bool ok=(collected || schedule.cancelled) && !window.busy &&
        (window.completed==4096 || schedule.cancelled) && vacant_window() && finish_peers() &&
        vmm_reserved_guard_check(&state.guard,&result,&why) && owner_live() &&
        (schedule.cancelled || !memcmp(&x.initial,&x.live,sizeof(x.live)));
    if(!ok) {
        reserved_guard.state=VMM_GUARD_FAULT;
        assert(window.injected && reserved_guard.owner==&state.guard);
        assert(!vmm_reserved_guard_close(&state.guard,&result,&why));
        assert(!vmm_map_page_in_space(root,0x5000,ggtt,VMM_PAGE_WRITABLE));
        assert(!vacant_window());
        if(schedule.enabled) {
            assert((inbox.enabled || !strncmp(fault,"pause-",6)) && schedule.failed && peers.enabled);
            assert(!switch_ready(root) && !owner_live());
        } else if(lifecycle) {
            assert(peers.enabled && !peers.active && window.completed==17 && window.busy);
            assert(schedule.failed && !retire_count && shoot_pending);
            verify_destroy_refused();
        } else if(multi) {
            unsigned stranded=!strcmp(fault,"peer-resume")?0:
                (!strcmp(fault,"peer-return") || !strcmp(fault,"peer-remap") ||
                 !strcmp(fault,"peer-cache") || !strcmp(fault,"peer-irq"))?2:1;
            assert(peers.enabled && peers.active==stranded && window.completed==17 && !window.busy);
            assert(!switch_ready(root) && !owner_live());
            assert(!vmm_map_page_in_space(space_root(1),PEER_TEMP,peer_page(1)+4096,VMM_PAGE_NO_EXECUTE));
        } else if(!strcmp(fault,"drift"))assert(window.completed==4096 && !window.busy);
        else if(!strcmp(fault,"dag") || !strcmp(fault,"ptalias") || !strcmp(fault,"existing") || !strcmp(fault,"large") || !strcmp(fault,"occupied"))
            assert(!window.completed && !window.serial);
        else assert(window.completed==17 && window.busy && window.serial==18);
        if(!strcmp(fault,"invalidate"))assert(!tables[3][3] && window.translation);
        printf("Pro VMM retained %s after %u pages\n",fault,window.completed);
        return 0; /* Independent process per fault. Never recycle a failed guard. */
    }
    if(!schedule.cancelled) {
        assert(!strcmp(fault,"clean") || !strcmp(fault,"multi") || !strcmp(fault,"preempt") || !strcmp(fault,"async-run") || !strcmp(fault,"smp-run") || !strcmp(fault,"life-run"));
        assert(window.invalidations==8192 && window.completed==4096);
        if(schedule.enabled)assert(schedule.points==63 && schedule.requests==65+inbox.extra &&
            schedule.resumes==65 && schedule.deferred==44 && !schedule.pending);
    }
    assert(window.cycles==window.invalidations*INSPECTION_LEAVES && owner_live() && vacant_window());
    uint64_t old=0;
    for(unsigned i=0;i<INSPECTION_LEAVES;i++) {
        assert(vmm_unmap_page_in_space(root,regions[i]+OTHER_VA+4096,&old));
        assert(old==RAM_FIRST+(1+i)*4096ull);
    }
    assert(window.other_invalidations==3*(window.cycles+peers.visits)+2*(INSPECTION_LEAVES+inbox.served) && vacant_window());
    if(lifecycle) {
        verify_destroy_refused();
        peers.closing=true;
    }
    reserved_guard.io_borrower=NULL;
    assert(!vmm_map_page_in_space(root,OTHER_VA,RAM_FIRST,0)); /* detaching */
    assert(vmm_reserved_guard_close(&state.guard,&result,&why) && !reserved_guard.owner);
    if(lifecycle)retire_peers();
    window.epoch=0;
    window.attached=false;
    if(schedule.cancelled) {
        printf("Pro cancelled %s before page %u, guard closed\n",fault,window.completed);
        return 0;
    }
    if(schedule.enabled)printf("Pro preemption PASS requests=%u deferred=%u resumes=%u\n",
                                schedule.requests,schedule.deferred,schedule.resumes);
    if(multi)printf("Pro multi-root PASS rounds=%u peer_visits=%u switches=%u\n",
                    peers.rounds,peers.visits,3*peers.rounds);
    printf("Pro VMM PASS 4096 protected reads, %u RAM cycles across %u leaf tables, both walks match\n",
           window.cycles,INSPECTION_LEAVES);
    return 0;
}
