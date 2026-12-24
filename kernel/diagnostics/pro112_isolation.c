#include "pro112_isolation.h"

enum {
    VER=0, CAP=8, ECAP=0x10, GCMD=0x18, GSTS=0x1c, ROOT=0x20, FSTS=0x34,
    IQH=0x80, IQT=0x88, IQA=0x90, IRTA=0xb8,
    SET_ROOT=1u<<30, SET_IR=1u<<24, QI=1u<<26, IR=1u<<25, TE=1u<<31,
    POINTERS=SET_ROOT|SET_IR, ACTIVE=POINTERS|QI|IR|TE,
    PAGE=4096, IR_SIZE=7, TAIL=64, COMPLETE=0x5149444e, POLLS=256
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

static bool pages(struct pro112_deny *o,bool complete) {
    return guard(o) && o->io.pages(o->io.ctx,o->base,complete);
}

static bool valid(struct pro112_deny *o,uint32_t status) {
    return check(o,GSTS,status) && pair(o,ROOT,o->base) &&
           pair(o,IRTA,o->base+PAGE+IR_SIZE) && pair(o,IQA,o->base+2*PAGE) &&
           pair(o,IQH,TAIL) && pair(o,IQT,TAIL) && pages(o,true) &&
           check(o,FSTS,0) && check(o,GSTS,status) && guard(o);
}

bool pro112_deny_verify(struct pro112_deny *o) {
    if(!o || o->self!=o || o->state!=DENY_INSTALLED)return false;
    o->state=DENY_RETAINED;
    if(!valid(o,ACTIVE))return false;
    o->state=DENY_INSTALLED;
    return true;
}

bool pro112_deny_install(struct pro112_deny *o,struct pro112_deny_io io,
                         uint32_t base,uint64_t deadline) {
    if(!o || o->self || o->state!=DENY_UNUSED || !io.guard || !io.read ||
       !io.write || !io.pages || !base_valid(base) || !deadline)return false;
    *o=(struct pro112_deny){.self=o,.io=io,.state=DENY_REFUSED,.base=base,.deadline=deadline};
    /* Exact cold Q35 profile, including QI, IR, DR and DW. A Pro starts
     * with firmware pointers already latched and must never enter here. */
    if(!check(o,VER,0x10) || !check(o,CAP,0x22260206) || !check(o,CAP+4,0x80d2008c) ||
       !pair(o,ECAP,0xf00f4a) || !check(o,GSTS,0) || !check(o,FSTS,0) ||
       !pair(o,ROOT,0) || !pair(o,IRTA,0) || !pair(o,IQA,0) ||
       !pair(o,IQH,0) || !pair(o,IQT,0) || !pages(o,false))return false;

    if(!put(o,ROOT,base) || !pair(o,ROOT,base) || !command(o,0,SET_ROOT) ||
       !put(o,IRTA,base+PAGE+IR_SIZE) || !pair(o,IRTA,base+PAGE+IR_SIZE) ||
       !command(o,SET_ROOT,SET_IR) || !put(o,IQA,base+2*PAGE) ||
       !command(o,POINTERS,QI) || !pair(o,IQA,base+2*PAGE) ||
       !pair(o,IQH,0) || !pair(o,IQT,0) || !pages(o,false) || !put(o,IQT,TAIL))return false;

    for(unsigned i=0;i<POLLS;i++) {
        uint32_t head;
        if(!check(o,FSTS,0) || !read_reg(o,IQH,&head) || head>TAIL || (head&15))return false;
        if(head!=TAIL)continue;
        if(!valid(o,POINTERS|QI) || !command(o,POINTERS|QI,IR) ||
           !valid(o,POINTERS|QI|IR) || !command(o,POINTERS|QI|IR,TE) ||
           !valid(o,ACTIVE))return false;
        o->state=DENY_INSTALLED;
        return true;
    }
    return false;
}
