/* Sole CPU, automatic Pro desktop only. Kernel-private supervisor views
 * are never registered in the mappings copied to user address spaces. */
#include "pro121_upload.h"
enum { UP_WELL=0, UP_PIPE=5, UP_LIMIT=80 };
struct upload_stamp { uint64_t begin,end; uint32_t line,frame,after; };
struct upload_pair {
    uint32_t x,y,w,h;
    struct upload_stamp pre,post;
};
static struct {
    struct adapter a;
    struct upload_pair pair[UP_LIMIT];
    unsigned count,dropped;
    bool active,failed;
    const char *stage,*reason;
    uint32_t field,value;
} upload;

/* Save only the first failure, using values already read by admission.
 * Delay output until after cleanup, never log inside the timed blit. */
static bool upload_refuse(const char *reason,uint32_t field,uint32_t value) {
    if(!upload.reason) {
        upload.reason=reason;
        upload.field=field;
        upload.value=value;
    }
    return false;
}
static bool upload_identity(void) {
    struct intel_capture_identity id;
    if(!timer_reference_ready())return upload_refuse("clock",0,0);
    if(!p121_ring_held())return upload_refuse("ring",0,0);
    if(!identity(&upload.a,&id))return upload_refuse("identity",0,0);
    const uint32_t actual[]={id.id,id.class_rev,id.subsystem,id.pch,id.command,id.pm,
        !!id.power_valid,!!id.firmware_match,!!id.mmio_safe,id.bar[0],id.bar[1],id.bar[2],id.bar[3]};
    const uint32_t expected[]={0x162b8086,0x03000009,0x013f106b,0x9cc38086,7,0,
        1,1,1,0xc0000004,0,0xb000000c,0};
    _Static_assert(sizeof(actual)==sizeof(expected),"Pro upload identity field count");
    for(unsigned i=0;i<sizeof(actual)/sizeof(actual[0]);i++)
        if(actual[i]!=expected[i])return upload_refuse("identity-field",i,actual[i]);
    return true;
}
static bool upload_leaf(unsigned i) {
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    bool ok=vmm_kernel_mmio_page_matches(upload.a.cr3,capture_page_va(&upload.a,i),
        upload.a.physical[i],39,false);
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    if(flags&512)__asm__ volatile("sti":::"memory");
#endif
    return ok;
}
static bool upload_mode(void) {
    static const uint32_t expected[][2]={
        {0x45400,0xc0000000},{0x45404,0x40000000},{0x45408,0x40000000},{0x4540c,0x40000000},
        {0x70180,0x98000400},{0x70188,10240},{0x7019c,0},{0x701a4,0},{0x701ac,0}
    };
    if(!upload_leaf(UP_WELL))return upload_refuse("leaf",UP_WELL,0);
    if(!upload_leaf(UP_PIPE))return upload_refuse("leaf",UP_PIPE,0);
    for(unsigned i=0;i<sizeof(expected)/sizeof(expected[0]);i++) {
        uint32_t v;
        if(!read_word(&upload.a,expected[i][0],&v))return upload_refuse("read",expected[i][0],0);
        if(v!=expected[i][1])return upload_refuse("mode",expected[i][0],v);
    }
    return true;
}
static bool upload_unmap(void) {
    bool clean=true;
    for(int i=UP_PIPE;i>=0;i-=UP_PIPE) {
        uint64_t old;
        if(upload.a.owned[i] && (!upload_leaf(i) || !unmap_page(&upload.a,i) ||
           vmm_virt_to_phys_in_space(upload.a.cr3,capture_page_va(&upload.a,i),&old)))clean=false;
    }
    return clean;
}
void pro121_upload_open(void) {
    struct adapter *a=&upload.a;
    upload.stage="entry";
    if(!upload_boot_ok || a->cr3) {
        upload_refuse("boot",0,upload_boot_ok);
        return;
    }
    a->desktop_upload=true;
    a->cr3=vmm_kernel_address_space();
    a->verify_pro121=laptop_pro121_identity;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(!p || p->bus || p->function)continue;
        if(p->device==2)a->gpu=p;
        if(p->device==31 && p->class_code==6 && p->subclass==1)a->pch=p;
    }
    if(!a->cr3 || vmm_current_address_space()!=a->cr3) {
        upload_refuse("kernel-root",0,0);
        return;
    }
    upload.stage="before-map";
    if(!upload_identity())return;
    for(unsigned i=UP_WELL;i<=UP_PIPE;i+=UP_PIPE) {
        uint64_t pa=0xc0000000ull+intel_capture_pages[i];
        bool reserved=backing_range_reserved(pa,4096);
        if(!reserved || !map_page(a,i,pa)) {
            upload_refuse(reserved?"map":"reservation",i,0);
            (void)upload_unmap();
            return;
        }
    }
    upload.stage="after-map";
    if(!upload_identity() || !upload_mode()) {
        (void)upload_unmap();
        return;
    }
    upload.active=true;
}

static bool upload_stamp(struct upload_stamp *s) {
    struct adapter *a=&upload.a;
    if(!intel_bdw_bcs_port_sealed() || vmm_current_address_space()!=a->cr3)return false;
    s->begin=now(a);
    if(!read_word(a,0x70040,&s->frame) || !read_word(a,0x70000,&s->line) ||
       !read_word(a,0x70040,&s->after))return false;
    s->end=now(a);
    return s->begin && s->end>=s->begin && s->line<1646 && s->after-s->frame<=1u;
}
#ifdef SRVROS_PRO121_SCAN_PRESENT
/* No waiting for an edge. A torn bracket invalidates this opportunity.
 * A failed mapping or mode check disables further sampling for the run. */
int pro121_current_line(void) {
    struct upload_stamp s;
    if(!upload.active || upload.failed)return -1;
    if(vmm_current_address_space()!=upload.a.cr3 || !upload_mode() || !upload_stamp(&s)) {
        upload.failed=true;
        return -1;
    }
    return s.frame==s.after && s.end-s.begin<=5 ? (int)s.line : -1;
}
#endif
#ifdef SRVROS_PRO121_PASS
#include "pro121_pass.inc"
#endif
unsigned pro121_upload_begin(uint64_t x,uint64_t y,uint64_t w,uint64_t h,uint64_t scale) {
    if(!upload.active || upload.failed || scale!=1)return 0;
    if(upload.count==UP_LIMIT) {upload.dropped++;return 0;}
    if(!w || !h || w>2560 || h>1600 || x>2560-w || y>1600-h)return 0;
    unsigned n=upload.count++;
    struct upload_pair *p=&upload.pair[n];
    p->x=x;p->y=y;p->w=w;p->h=h;
    if(!upload_stamp(&p->pre)) {upload.failed=true;return 0;}
    return n+1;
}
void pro121_upload_end(unsigned token) {
    if(!token || token>upload.count || !upload.active || upload.failed)return;
    struct upload_pair *p=&upload.pair[token-1];
    if(!upload_stamp(&p->post) || p->post.begin<p->pre.end)upload.failed=true;
}
bool pro121_upload_close(void) {
    bool active=upload.active;
    upload.active=false;
    if(active)upload.stage="close";
    bool valid=active && upload_identity() && upload_mode() && !upload.failed;
    bool clean=upload_unmap();
    if(!valid || !clean) {
        console_printf("pro121-upload-check: stage=%s reason=%s field=%u value=%u clean=%u\n",
            upload.stage?upload.stage:"not-entered",upload.reason?upload.reason:
            (!upload.stage?"exit-fence":!clean?"cleanup":"sample"),
            (uint64_t)upload.field,(uint64_t)upload.value,(uint64_t)clean);
    }
#ifdef SRVROS_PRO121_SCAN_PRESENT
    console_printf("pro121-scan-check: active=%u valid=%u clean=%u\n",
        (uint64_t)active,(uint64_t)valid,(uint64_t)clean);
#else
    console_printf("pro121-blit: v=1 active=%u valid=%u clean=%u count=%u dropped=%u writes=0 schedule=0\n",
        (uint64_t)active,(uint64_t)valid,(uint64_t)clean,(uint64_t)upload.count,(uint64_t)upload.dropped);
    for(unsigned i=0;i<upload.count;i++) {
        const struct upload_pair *p=&upload.pair[i];
        const struct upload_stamp *a=&p->pre,*b=&p->post;
        console_printf("pro121-blit: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,(uint64_t)p->x,(uint64_t)p->y,(uint64_t)p->w,(uint64_t)p->h,
            a->begin,a->end,(uint64_t)a->line,(uint64_t)a->frame,(uint64_t)a->after,
            b->begin,b->end,(uint64_t)b->line,(uint64_t)b->frame,(uint64_t)b->after);
    }
#endif
    return clean;
}
