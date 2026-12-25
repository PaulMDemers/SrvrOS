#include "pro112_isolation.h"
#include <stddef.h>

enum {
    VER=0, CAP=8, ECAP=0x10, GCMD=0x18, GSTS=0x1c, ROOT=0x20, FSTS=0x34,
    IQH=0x80, IQT=0x88, IQA=0x90, IRTA=0xb8,
    SET_ROOT=1u<<30, SET_IR=1u<<24, QI=1u<<26, IR=1u<<25, TE=1u<<31,
    POINTERS=SET_ROOT|SET_IR, ACTIVE=POINTERS|QI|IR|TE,
    PAGE=4096, IR_SIZE=7, TAIL=64, END=128, COMPLETE=0x5149444e, DRAIN=0x51494452, POLLS=256
};
_Static_assert(sizeof(struct pro112_deny_pages)==4*PAGE,"dedicated VT-d pages");

static bool base_valid(uint32_t base) {
    return base>=0x100000 && !(base&(PAGE-1)) && base<=0x80000000-4*PAGE;
}

bool pro112_deny_prepare(struct pro112_deny_pages *p,uint32_t base) {
    if(!p || !base_valid(base))return false;
    for(unsigned i=0;i<512;i++)p->root[i]=p->interrupts[i]=p->queue[i]=0;
    for(unsigned i=0;i<1024;i++)p->completion[i]=0;
    /* Global context, IOTLB with read/write drains, global interrupt
     * entry cache, then fenced wait with a separate status write. */
    p->queue[0]=0x11;
    p->queue[2]=0xd2;
    p->queue[4]=4;
    p->queue[6]=((uint64_t)COMPLETE<<32)|0x65;
    p->queue[7]=base+3*PAGE;
    return true;
}

_Static_assert(sizeof(struct pro112_usb_pages)==8*PAGE,"Q35 USB table layout");

bool pro112_usb_prepare(struct pro112_usb_pages *p,uint32_t base) {
    /* Fixed, disjoint VM addresses. No context for bus 02. */
    if(!p || base!=0x1000000 || !pro112_deny_prepare(&p->tables,base))return false;
    for(unsigned i=0;i<512;i++)
        p->context[i]=p->directory_pointer[i]=p->directory[i]=p->leaves[i]=0;
    p->tables.root[0]=(base+4*PAGE)|1;
    p->context[2*0xa0]=(base+5*PAGE)|1; /* 00:14.0 only */
    p->context[2*0xa0+1]=(1u<<8)|1;    /* domain 1, 39-bit walk */
    p->directory_pointer[0]=(base+6*PAGE)|3;
    p->directory[2]=(base+7*PAGE)|3;
    p->leaves[0]=0x1800000|1; /* IOVA 400000: command ring and ERST, read only */
    p->leaves[1]=0x1801000|2; /* IOVA 401000: event ring, write only */
    /* IRTE 0: fixed vector 97 to APIC 0, validate all 16 source bits. */
    p->tables.interrupts[0]=(97u<<16)|1;
    p->tables.interrupts[1]=(1u<<18)|0xa0;
    return true;
}

bool pro112_storage_prepare(struct pro112_usb_pages *p,uint32_t base) {
    if(!pro112_usb_prepare(p,base))return false;
    p->leaves[2]=0x1802000|3; /* xHCI output context */
    /* Same global context, IOTLB with both drains and IEC sequence.
     * Separate cache line and token for this single retirement. */
    for(unsigned i=0;i<6;i++)p->tables.queue[8+i]=p->tables.queue[i];
    p->tables.queue[14]=((uint64_t)DRAIN<<32)|0x65;
    p->tables.queue[15]=base+3*PAGE+64;
    return true;
}

_Static_assert(sizeof(struct pro112_live_pages)==11*PAGE,"Q35 peer layout");

bool pro112_live_prepare(struct pro112_live_pages *p,uint32_t base) {
    if(!p || !pro112_storage_prepare(&p->usb,base))return false;
    for(unsigned i=0;i<512;i++)
        p->directory_pointer[i]=p->directory[i]=p->leaves[i]=0;
    /* EDU 00:06.0, domain 2. Reuse USB IOVAs with distinct backing. */
    p->usb.context[2*0x30]=(base+8*PAGE)|1;
    p->usb.context[2*0x30+1]=(2u<<8)|1;
    p->directory_pointer[0]=(base+9*PAGE)|3;
    p->directory[2]=(base+10*PAGE)|3;
    p->leaves[0]=0x1900000|1;
    p->leaves[1]=0x1901000|2;
    struct pro112_deny_pages *t=&p->usb.tables;
    t->interrupts[2]=(113u<<16)|1; /* IRTE 1, exact source */
    t->interrupts[3]=(1u<<18)|0x30;

    /* Installation remains global. Retirement targets only USB's
     * requester (no function mask), domain with both drains, and IRTE 0. */
    t->queue[8]=((uint64_t)0xa0<<32)|(1u<<16)|0x31;
    t->queue[10]=(1u<<16)|0xe2;
    t->queue[12]=0x14;
    return true;
}

static bool guard(struct pro112_deny *o) {
    uint64_t now=o->io.guard(o->io.ctx);
    if(!now || now<o->last || now>o->deadline)return false;
    o->last=now;
    return true;
}

static bool read_reg(struct pro112_deny *o,unsigned reg,uint32_t *word) {
    return guard(o) && o->io.read(o->io.ctx,reg,word) && *word!=UINT32_MAX;
}

static bool check(struct pro112_deny *o,unsigned reg,uint32_t expected) {
    uint32_t word;
    return read_reg(o,reg,&word) && word==expected;
}

static bool pair(struct pro112_deny *o,unsigned reg,uint32_t expected) {
    return check(o,reg+4,0) && check(o,reg,expected) && check(o,reg+4,0);
}

static bool put(struct pro112_deny *o,unsigned reg,uint32_t word) {
    if(!guard(o))return false;
    o->state=DENY_RETAINED;
    o->writes++;
    return o->io.write(o->io.ctx,reg,word);
}

static bool command(struct pro112_deny *o,uint32_t current,uint32_t bit) {
    if(!check(o,GSTS,current) || !check(o,FSTS,0) ||
       !put(o,GCMD,(current&~POINTERS)|bit))return false;
    for(unsigned i=0;i<POLLS;i++) {
        uint32_t status;
        if(!read_reg(o,GSTS,&status))return false;
        if(status==(current|bit))return true;
        if(status!=current)return false;
    }
    return false;
}

static bool pages(struct pro112_deny *o,enum pro112_image image) {
    if(o->epoch) {
        if(image==IMAGE_INITIAL)return false;
        enum pro112_image first=IMAGE_INHERITED;
        if(o->walk==FOUR_HIGH)first=IMAGE_FOUR;
        if(o->walk==FOUR_LOW)first=IMAGE_LOW;
        image=(enum pro112_image)(first+(image-IMAGE_ACTIVE));
    }
    return guard(o) && o->io.pages(o->io.ctx,o->base,image);
}

static bool valid(struct pro112_deny *o,uint32_t status,enum pro112_image image) {
    uint32_t tail=image==IMAGE_DRAINED?END:TAIL;
    return check(o,GSTS,status) && pair(o,ROOT,o->base) &&
           pair(o,IRTA,o->base+PAGE+IR_SIZE) && pair(o,IQA,o->base+2*PAGE) &&
           pair(o,IQH,tail) && pair(o,IQT,tail) && pages(o,image) &&
           check(o,FSTS,0) && check(o,GSTS,status) && guard(o);
}

static bool q35(struct pro112_deny *o) {
    return check(o,VER,0x10) && check(o,CAP,o->walk!=THREE_LEVEL?0x222f0606:0x22260206) && check(o,CAP+4,0x80d2008c) &&
           pair(o,ECAP,0xf00f4a);
}

static bool witness(struct pro112_deny *o,enum pro112_stage stage,uint32_t flags) {
    uint64_t expected=((uint64_t)o->epoch<<32)|flags;
    return guard(o) && o->io.observe(o->io.ctx,stage)==expected && guard(o);
}

static bool stopped(struct pro112_deny *o) {
    if(o->epoch)return witness(o,OLD_HELD,OLD_BYTES|OLD_SERVED|OLD_RELEASED);
    return guard(o) && o->io.stopped(o->io.ctx);
}

bool pro112_deny_verify(struct pro112_deny *o) {
    if(!o || o->self!=o)return false;
    enum pro112_deny_state prior=o->state;
    if(prior!=DENY_INSTALLED && prior!=DENY_RETIRED)return false;
    o->state=DENY_RETAINED;
    if(prior==DENY_RETIRED) {
        if(!stopped(o) || !valid(o,ACTIVE,IMAGE_DRAINED) || !stopped(o))return false;
    } else if(!valid(o,ACTIVE,IMAGE_ACTIVE))return false;
    o->state=prior;
    return true;
}

static bool revoke(struct pro112_deny *o) {
    /* Remove present words before clearing the remaining fields. The
     * shared bus 00 root, any live peer context, its page tables and
     * adjacent interrupt entry stay intact. */
    /* Only the inherited profile has a bus 02 context page. */
    uint32_t context=o->epoch?11*PAGE:offsetof(struct pro112_usb_pages,context[2*0xa0]);
    const uint32_t offsets[]={
        offsetof(struct pro112_usb_pages,tables.interrupts[0]), context,
        offsetof(struct pro112_usb_pages,tables.interrupts[1]), context+8,
        offsetof(struct pro112_usb_pages,leaves[0]),
        offsetof(struct pro112_usb_pages,leaves[1]),
        offsetof(struct pro112_usb_pages,leaves[2]),
        offsetof(struct pro112_usb_pages,directory[2]),
        offsetof(struct pro112_usb_pages,directory_pointer[0])
    };
    for(unsigned i=0;i<sizeof offsets/sizeof *offsets;i++) {
        if(!stopped(o) || !o->io.clear64(o->io.ctx,o->base+offsets[i]))return false;
    }
    if(o->walk!=THREE_LEVEL) {
        /* Clear only the chosen PML4 slot. Leave peer page 13 intact.
         * A CPU readback alone cannot prove visibility to a walker. */
        unsigned slot=o->walk==FOUR_HIGH?1:0;
        if(!stopped(o) || !o->io.clear64(o->io.ctx,o->base+12*PAGE+8*slot) ||
           !stopped(o) || !o->io.publish(o->io.ctx) || !stopped(o))return false;
    }
    /* Require all pinned pages, including an untouched second status
     * word, before advancing the queue. Never replay a lost doorbell. */
    if(!valid(o,ACTIVE,IMAGE_REVOKED) || !stopped(o) || !put(o,IQT,END))return false;
    uint32_t previous=TAIL;
    for(unsigned i=0;i<POLLS;i++) {
        uint32_t head;
        if(!stopped(o) || !check(o,FSTS,0) || !read_reg(o,IQH,&head) ||
           head<previous || head>END || (head&15))return false;
        previous=head;
        if(head!=END)continue;
        if(o->walk!=THREE_LEVEL) {
            /* A consumed wait descriptor and an observable status write
             * are separate conditions. Only the untouched zero can wait.
             * Share one deadline and poll budget, never rewrite IQT. */
            uint32_t word;
            if(!pair(o,IQT,END) || !guard(o) || !o->io.completion(o->io.ctx,&word) ||
               !guard(o))return false;
            if(!word)continue;
            if(word!=DRAIN)return false;
        }
        if(!valid(o,ACTIVE,IMAGE_DRAINED) || !stopped(o))return false;
        o->state=DENY_RETIRED;
        return true;
    }
    return false;
}

bool pro112_storage_retire(struct pro112_deny *o) {
    if(!o || o->self!=o || o->state!=DENY_INSTALLED)return false;
    o->state=DENY_RETAINED;
    if(o->base!=0x1000000 || !o->io.stopped || !o->io.clear64 ||
       !stopped(o) || !valid(o,ACTIVE,IMAGE_ACTIVE))return false;

    return revoke(o);
}

static bool handoff(struct pro112_deny *o,struct pro112_deny_io io,
                    uint32_t epoch,uint64_t deadline,enum pro112_walk walk) {
    if(!o || o->self || o->state!=DENY_UNUSED || !epoch || !deadline ||
       !io.guard || !io.read || !io.write || !io.pages || !io.observe || !io.clear64 ||
       (walk!=THREE_LEVEL && (!io.publish || !io.completion)))return false;
    /* Inherited work is already exposed. Even a preflight failure
     * retains the entire predecessor image and consumes this owner. */
    *o=(struct pro112_deny){.self=o,.io=io,.state=DENY_RETAINED,.base=0x1000000,
                            .epoch=epoch,.deadline=deadline,.walk=walk};
    if(!q35(o) || !valid(o,ACTIVE,IMAGE_ACTIVE) ||
       !witness(o,OLD_BUSY,OLD_MASTER|OLD_MSI|OLD_RUNNING) ||
       !witness(o,OLD_INTERRUPT,OLD_MASTER|OLD_MSI|OLD_BYTES|OLD_SOURCE|OLD_PENDING) ||
       !witness(o,OLD_RELEASE,OLD_BYTES|OLD_SERVED|OLD_RELEASED) ||
       !stopped(o) || !valid(o,ACTIVE,IMAGE_ACTIVE) || !stopped(o))return false;
    return revoke(o);
}

bool pro112_handoff_retire(struct pro112_deny *o,struct pro112_deny_io io,
                            uint32_t epoch,uint64_t deadline) {
    return handoff(o,io,epoch,deadline,THREE_LEVEL);
}

bool pro112_four_retire(struct pro112_deny *o,struct pro112_deny_io io,
                        uint32_t epoch,uint64_t deadline,enum pro112_walk walk) {
    if(walk!=FOUR_HIGH && walk!=FOUR_LOW)return false;
    return handoff(o,io,epoch,deadline,walk);
}

bool pro112_deny_install(struct pro112_deny *o,struct pro112_deny_io io,
                         uint32_t base,uint64_t deadline) {
    if(!o || o->self || o->state!=DENY_UNUSED || !io.guard || !io.read ||
       !io.write || !io.pages || !base_valid(base) || !deadline)return false;
    *o=(struct pro112_deny){.self=o,.io=io,.state=DENY_REFUSED,.base=base,.deadline=deadline};
    /* Exact cold Q35 profile, including QI, IR, DR and DW. A Pro starts
     * with firmware pointers already latched and must never enter here. */
    if(!q35(o) || !check(o,GSTS,0) || !check(o,FSTS,0) ||
       !pair(o,ROOT,0) || !pair(o,IRTA,0) || !pair(o,IQA,0) ||
       !pair(o,IQH,0) || !pair(o,IQT,0) || !pages(o,IMAGE_INITIAL))return false;

    if(!put(o,ROOT,base) || !pair(o,ROOT,base) || !command(o,0,SET_ROOT) ||
       !put(o,IRTA,base+PAGE+IR_SIZE) || !pair(o,IRTA,base+PAGE+IR_SIZE) ||
       !command(o,SET_ROOT,SET_IR) || !put(o,IQA,base+2*PAGE) ||
       !command(o,POINTERS,QI) || !pair(o,IQA,base+2*PAGE) ||
       !pair(o,IQH,0) || !pair(o,IQT,0) || !pages(o,IMAGE_INITIAL) || !put(o,IQT,TAIL))return false;

    for(unsigned i=0;i<POLLS;i++) {
        uint32_t head;
        if(!check(o,FSTS,0) || !read_reg(o,IQH,&head) || head>TAIL || (head&15))return false;
        if(head!=TAIL)continue;
        if(!valid(o,POINTERS|QI,IMAGE_ACTIVE) || !command(o,POINTERS|QI,IR) ||
           !valid(o,POINTERS|QI|IR,IMAGE_ACTIVE) || !command(o,POINTERS|QI|IR,TE) ||
           !valid(o,ACTIVE,IMAGE_ACTIVE))return false;
        o->state=DENY_INSTALLED;
        return true;
    }
    return false;
}
