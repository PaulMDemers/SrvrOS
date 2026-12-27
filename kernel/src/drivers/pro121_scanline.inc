/* Automatic diagnostic and passive Home observer. Borrow the existing 20 ms gap and
 * read-only mappings. Never wait for a particular line or extend the gap. */
#include <srvros/console.h>

struct pro121_point {
    uint64_t begin,end;
    uint32_t line,frame;
};
struct pro121_trace {
    struct pro121_point point[64],last;
    uint64_t start,next,anchor,max_width,max_gap;
    unsigned used,attempts,accepted,torn,wraps,edges,overflow;
};
static struct pro121_trace scan;

static bool scan_mode(const struct intel_capture_sample *s) {
    return s->source[0]==0x09ff063f && s->pipe[0][2]==0x98000400 &&
        s->pipe[0][3]==10240 && !s->pipe[0][4] && !s->pipe[0][5] && !s->pipe[0][6] &&
        !(s->pipe[1][2]>>31) && !(s->pipe[2][2]>>31) &&
        s->trans[3][0]==0x0a9f09ff && s->trans[3][1]==0x066d063f &&
        s->trans[3][2]==0x066d063f && s->trans[3][3]==0x82010006 &&
        s->trans[3][4]==0xc0000000;
}

static void scan_save(struct pro121_point p) {
    if(scan.used && scan.point[scan.used-1].begin==p.begin)return;
    if(scan.used<64)scan.point[scan.used++]=p;
    else scan.overflow=1;
}

static bool scan_step(const struct intel_capture_io *io,uint64_t at) {
    if(at<scan.next || scan.attempts>=2000)return true;
    scan.next=at+10;
    scan.attempts++;
    struct pro121_point p={.begin=at};
    uint32_t after;
    if(!io->read(io->ctx,0x70040,&p.frame) || !io->read(io->ctx,0x70000,&p.line) ||
       !io->read(io->ctx,0x70040,&after))return false;
    p.end=io->now(io->ctx);
    if(p.end<at || p.end-at>100000 || p.line>=1646)return false;
    if(p.end-at>scan.max_width)scan.max_width=p.end-at;
    if(after!=p.frame) {
        scan.torn++;
        return after-p.frame==1u;
    }
    if(scan.accepted) {
        if(at<scan.last.end || p.frame-scan.last.frame>1u)return false;
        if(at-scan.last.begin>scan.max_gap)scan.max_gap=at-scan.last.begin;
        bool wrap=p.line<scan.last.line,edge=p.frame!=scan.last.frame;
        scan.wraps+=wrap;
        scan.edges+=edge;
        if(wrap || edge) {
            scan_save(scan.last);
            scan_save(p);
        }
    }
    if(at>=scan.anchor) {
        scan_save(p);
        scan.anchor=at+500;
    }
    scan.last=p;
    scan.accepted++;
    return true;
}

static void scan_report(void) {
    if(scan.accepted)scan_save(scan.last);
    console_printf("pro121-dsl: v=1 start=%u attempts=%u ok=%u torn=%u wraps=%u edges=%u width=%u gap=%u count=%u overflow=%u writes=0 grant=0\n",
        scan.start,(uint64_t)scan.attempts,(uint64_t)scan.accepted,(uint64_t)scan.torn,
        (uint64_t)scan.wraps,(uint64_t)scan.edges,scan.max_width,scan.max_gap,
        (uint64_t)scan.used,(uint64_t)scan.overflow);
    for(unsigned i=0;i<scan.used;i++) {
        const struct pro121_point *p=&scan.point[i];
        console_printf("pro121-dsl: i=%u begin=%u end=%u line=%u frame=%u\n",
            (uint64_t)i,p->begin,p->end,(uint64_t)p->line,(uint64_t)p->frame);
    }
}

#ifdef SRVROS_PRO121_HOME_SCAN
#include "pro121_home_clock.h"
bool pro121_home_clock(void) {
    if(scan.overflow || scan.accepted<1000 || !scan.used ||
       !scan.wraps || scan.wraps>2 || !scan.edges || scan.edges>2 ||
       scan.max_width>50 || scan.max_gap>100)return false;
    const struct pro121_point *a=scan.point,*b=&scan.last;
    return b->begin>=a->end && home_clock_span(1646*scan.wraps+b->line-a->line,
        b->begin-a->end,b->end-a->begin);
}
#endif
