#include <srvros/vtd_queue.h>

enum { GSTS=0x1c, RTADDR=0x20, FSTS=0x34, IQH=0x80, IQT=0x88, IQA=0x90, IRTA=0xb8,
       ACTIVE=0xc7000000, MAX_POLLS=256 };

struct submission {
    struct vtd_ticket *ticket;
    struct vtd_job job;
    struct vtd_queue_io io;
    struct vtd_batch batch;
    struct vtd_block block;
    unsigned length;
};

static bool held(struct submission *s) {
    struct vtd_ticket *t=s->ticket;
    uint64_t now=s->io.guard(s->io.ctx);
    if (t->self!=t || !now || now<t->last || now>s->job.deadline) return false;
    t->last=now;
    return true;
}

static bool read_word(struct submission *s,uint32_t reg,uint32_t *value) {
    return held(s) && s->io.read32(s->io.ctx,reg,value) && *value!=UINT32_MAX && held(s);
}
static bool word(struct submission *s,uint32_t reg,uint32_t value) {
    uint32_t current;
    return read_word(s,reg,&current) && current==value;
}
static bool pair(struct submission *s,uint32_t reg,uint64_t value) {
    return word(s,reg,(uint32_t)value) && word(s,reg+4,(uint32_t)(value>>32));
}
static bool stable(struct submission *s) {
    return word(s,GSTS,ACTIVE) && word(s,FSTS,0) && pair(s,RTADDR,s->job.root) &&
           pair(s,IRTA,s->job.interrupts|7) && pair(s,IQA,s->job.queue);
}
static bool verify(struct submission *s,bool complete) {
    uint32_t at=s->job.tail+(complete?s->length:0);
    return stable(s) && pair(s,IQT,at) && pair(s,IQH,at) &&
           held(s) && s->io.verify(s->io.ctx,&s->job,&s->batch,complete) &&
           stable(s) && pair(s,IQH,at) && pair(s,IQT,at);
}
static bool read_completion(struct submission *s,uint32_t *v) {
    return held(s) && s->io.sample(s->io.ctx,s->job.completion,v) && held(s);
}

static bool valid(const struct vtd_job *j) {
    uint64_t pages[]={j->root,j->interrupts,j->queue,j->completion&~4095ull};
    for (unsigned i=0;i<4;++i) {
        if (!pages[i] || pages[i]>>52 || (pages[i]&4095) ||
            (pages[i]>=0xfee00000 && pages[i]<0xfef00000)) return false;
        for (unsigned k=0;k<i;++k) if (pages[i]==pages[k]) return false;
    }
    return !(j->tail&63) && j->tail<4096-64 && j->deadline && j->token;
}

bool vtd_block_batch(struct vtd_batch *batch,const struct vtd_job *j) {
    if (!batch || !j || !valid(j) || !j->target.domain || j->target.vector ||
        j->target.interrupt_index || (j->completion&63)) return false;
    /* Device context, domain IOTLB with both drains and a fenced wait.
     * No interrupt entry exists for this polled source. */
    uint64_t did=(uint64_t)j->target.domain<<16;
    *batch=(struct vtd_batch){{((uint64_t)j->target.source<<32)|did|0x31,0,
        did|0xe2,0,((uint64_t)j->token<<32)|0x65,j->completion,0,0}};
    return true;
}

static bool page_in_arena(const struct submission *s,uint64_t entry) {
    return (entry&4095)==1 && entry>s->job.root+4*4096 &&
        entry<s->job.root+s->block.pages*4096;
}

static bool check_context(struct submission *s,bool revoke) {
    const struct vtd_job *j=&s->job;
    const struct vtd_block *b=&s->block;
    if (!b->arena || ((uintptr_t)b->arena&4095) || b->pages<9 || b->pages>1024 ||
        !b->publish || j->root+b->pages*4096>(1ull<<52) || j->interrupts!=j->root+4096 ||
        j->queue!=j->root+8192 || (j->completion&~4095ull)!=j->root+12288) return false;
    unsigned slot=2*(j->target.source>>8);
    uint64_t root=b->arena[slot];
    if (!page_in_arena(s,root) || b->arena[slot+1]) return false;
    uint64_t address=(root-1)+16*(j->target.source&255);
    volatile uint64_t *context=b->arena+(address-j->root)/8;
    uint64_t low=context[0],high=((uint64_t)j->target.domain<<8)|2;
    if (!page_in_arena(s,low) || low==root || context[1]!=high || !held(s) ||
        b->arena[slot]!=root || b->arena[slot+1] || context[1]!=high) return false;
    /* This legacy format supports one fixed, edge-triggered vector to
     * CPU0 with full source validation. Check both entries before either
     * store. A partial change retains the ticket without a second tail. */
    uint64_t irq_addr=j->interrupts+16*j->target.interrupt_index;
    volatile uint64_t *irq=b->arena+(irq_addr-j->root)/8;
    uint64_t vector=((uint64_t)j->target.vector<<16)|1;
    uint64_t source=(1u<<18)|j->target.source;
    bool msi=j->target.vector!=0;
    if (msi && (irq[0]!=vector || irq[1]!=source)) return false;
    if (!revoke) return context[0]==low;
    s->ticket->state=VTD_BLOCKING;
    if (!__atomic_compare_exchange_n(context,&low,low-1,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST)) return false;
    if (msi && (irq[1]!=source ||
        !__atomic_compare_exchange_n(irq,&vector,vector-1,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST))) return false;
    if (!b->publish(s->io.ctx,address) || !held(s)) return false;
    if (msi && (!b->publish(s->io.ctx,irq_addr) || !held(s) ||
                irq[0]!=vector-1 || irq[1]!=source)) return false;
    return context[0]==low-1 && context[1]==high && verify(s,false) && held(s);
}

static bool prepared(struct submission *s) {
    const struct vtd_job *j=&s->job;
    if (!s->io.ctx || !s->io.guard || !s->io.read32 || !s->io.verify || !s->io.write_tail ||
        !s->io.sample || !valid(j) ||
        !(s->length==48 ? vtd_block_batch(&s->batch,j) :
          vtd_legacy_batch(&s->batch,&j->target,j->completion,j->token)))
        return false;
    uint32_t value;
    return verify(s,false) && read_completion(s,&value) && !value && held(s);
}

static bool fresh(const struct vtd_ticket *t) {
    return t && !t->self && t->state==VTD_UNUSED && !t->attempts && !t->polls && !t->last;
}

bool vtd_queue_block_ready(const struct vtd_ticket *ticket,const struct vtd_job *job,
                           const struct vtd_queue_io *io,const struct vtd_block *block) {
    if (!fresh(ticket) || !job || !io || !block) return false;
    struct vtd_ticket probe={.self=&probe,.state=VTD_CHECKING};
    struct submission s={.ticket=&probe,.job=*job,.io=*io,.block=*block,.length=job->target.vector?64:48};
    return prepared(&s) && check_context(&s,false) && fresh(ticket);
}

static bool submit(struct submission *s) {
    const struct vtd_job *j=&s->job;
    struct vtd_ticket *t=s->ticket;
    uint32_t value;
    if (!prepared(s)) return false;
    if (s->block.arena && (!check_context(s,true) || !read_completion(s,&value) || value || !held(s))) return false;
    t->state=VTD_SUBMITTED;
    t->attempts=1;
    uint32_t end=j->tail+s->length;
    if (!s->io.write_tail(s->io.ctx,end) || !held(s)) return false;
    uint32_t previous=j->tail;
    bool seen=false;
    for (unsigned i=0;i<MAX_POLLS;++i) {
        ++t->polls;
        uint32_t head,tail;
        if (!stable(s) || !word(s,IQT+4,0) || !read_word(s,IQT,&tail) ||
            (tail!=j->tail && tail!=end) || (seen && tail!=end) ||
            !word(s,IQH+4,0) || !read_word(s,IQH,&head) ||
            (head&15) || head<previous || head>end) return false;
        seen=tail==end;
        previous=head;
        if (!seen || head!=end) continue;
        if (!read_completion(s,&value)) return false;
        if (!value) continue;
        return value==j->token && verify(s,true) && read_completion(s,&value) &&
               value==j->token && held(s);
    }
    return false;
}

static bool execute(struct vtd_ticket *ticket,const struct vtd_job *job,const struct vtd_queue_io *io,
                    const struct vtd_block *block) {
    if (!fresh(ticket) || !job || !io || (block && !block->arena)) return false;
    ticket->self=ticket;
    ticket->state=VTD_CHECKING;
    struct submission s={.ticket=ticket,.job=*job,.io=*io,.length=block && !job->target.vector?48:64};
    if (block) s.block=*block;
    bool ok=submit(&s);
    if (ok) ticket->target=s.job.target;
    ticket->state=!ok ? VTD_RETAINED :
        block && job->target.vector ? VTD_MSI_BLOCKED : VTD_CONFIRMED;
    return ok;
}

bool vtd_queue_submit(struct vtd_ticket *ticket,const struct vtd_job *job,const struct vtd_queue_io *io) {
    return execute(ticket,job,io,NULL);
}

bool vtd_queue_block(struct vtd_ticket *ticket,const struct vtd_job *job,const struct vtd_queue_io *io,
                     const struct vtd_block *block) {
    return block && execute(ticket,job,io,block);
}
