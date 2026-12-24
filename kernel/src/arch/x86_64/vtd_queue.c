#include <srvros/vtd_queue.h>

enum { GSTS=0x1c, RTADDR=0x20, FSTS=0x34, IQH=0x80, IQT=0x88, IQA=0x90, IRTA=0xb8,
       ACTIVE=0xc7000000, MAX_POLLS=256 };

struct submission {
    struct vtd_ticket *ticket;
    struct vtd_job job;
    struct vtd_queue_io io;
    struct vtd_batch batch;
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
    uint32_t at=s->job.tail+(complete?64:0);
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

static bool submit(struct submission *s) {
    const struct vtd_job *j=&s->job;
    struct vtd_ticket *t=s->ticket;
    if (!s->io.ctx || !s->io.guard || !s->io.read32 || !s->io.verify || !s->io.write_tail ||
        !s->io.sample || !valid(j) || !vtd_legacy_batch(&s->batch,&j->target,j->completion,j->token))
        return false;
    uint32_t value;
    if (!verify(s,false) || !read_completion(s,&value) || value || !held(s)) return false;
    t->state=VTD_SUBMITTED;
    t->attempts=1;
    uint32_t end=j->tail+64;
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

bool vtd_queue_submit(struct vtd_ticket *ticket,const struct vtd_job *job,const struct vtd_queue_io *io) {
    if (!ticket || !job || !io || ticket->self || ticket->state!=VTD_UNUSED ||
        ticket->attempts || ticket->polls || ticket->last) return false;
    ticket->self=ticket;
    ticket->state=VTD_CHECKING;
    struct submission s={.ticket=ticket,.job=*job,.io=*io};
    bool ok=submit(&s);
    if (ok) ticket->target=s.job.target;
    ticket->state=ok ? VTD_CONFIRMED : VTD_RETAINED;
    return ok;
}
