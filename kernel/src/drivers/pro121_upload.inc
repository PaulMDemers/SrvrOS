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
} upload;

static bool upload_identity(void) {
    struct intel_capture_identity id;
    return timer_reference_ready() && p121_ring_held() && identity(&upload.a,&id) &&
        id.id==0x162b8086 && id.class_rev==0x03000009 && id.subsystem==0x013f106b &&
        id.pch==0x9cc38086 && id.command==7 && !id.pm && id.power_valid &&
        id.firmware_match && id.mmio_safe && id.bar[0]==0xc0000004 && !id.bar[1] &&
        id.bar[2]==0xb000000c && !id.bar[3];
}
static bool upload_leaf(unsigned i) {
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    bool ok=vmm_kernel_mmio_page_matches(upload.a.cr3,CAPTURE_VA+4096*i,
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
    if(!upload_leaf(UP_WELL) || !upload_leaf(UP_PIPE))return false;
    for(unsigned i=0;i<sizeof(expected)/sizeof(expected[0]);i++) {
        uint32_t v;
        if(!read_word(&upload.a,expected[i][0],&v) || v!=expected[i][1])return false;
    }
    return true;
}
static bool upload_unmap(void) {
    bool clean=true;
    for(int i=UP_PIPE;i>=0;i-=UP_PIPE) {
        uint64_t old;
        if(upload.a.owned[i] && (!upload_leaf(i) || !unmap_page(&upload.a,i) ||
           vmm_virt_to_phys_in_space(upload.a.cr3,CAPTURE_VA+4096*i,&old)))clean=false;
    }
    return clean;
}
void pro121_upload_open(void) {
    struct adapter *a=&upload.a;
    if(!upload_boot_ok || a->cr3)return;
    a->cr3=vmm_kernel_address_space();
    a->verify_pro121=laptop_pro121_identity;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(!p || p->bus || p->function)continue;
        if(p->device==2)a->gpu=p;
        if(p->device==31 && p->class_code==6 && p->subclass==1)a->pch=p;
    }
    if(!a->cr3 || vmm_current_address_space()!=a->cr3 || !upload_identity())return;
    for(unsigned i=UP_WELL;i<=UP_PIPE;i+=UP_PIPE) {
        uint64_t pa=0xc0000000ull+intel_capture_pages[i];
        if(!backing_range_reserved(pa,4096) || !map_page(a,i,pa)) {
            (void)upload_unmap();
            return;
        }
    }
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
    bool valid=active && upload_identity() && upload_mode() && !upload.failed;
    bool clean=upload_unmap();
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
    return clean;
}
