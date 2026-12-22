/* Host only. No MMIO callbacks, GPU mappings, device IDs passed as another
 * model, or native owner. The plane, reader proofs and visibility are inputs.
 * RAM contents and Broadwell X-tile updates are real. */
#include <assert.h>
#include "pro121_simulated_readers.h"
#include <stdio.h>
#include <string.h>
#include <srvros/intel_bdw_surface.h>
#include <srvros/intel_bdw_primary_flip.h>

enum { W=2560, H=1600, IMAGE=4000, COMMON=IMAGE+BDW_FETCH_TAIL, SLOT=4160,
       FENCE_END=8704, RING=16111, ALIGN=64, WORDS=1024, ORIGINAL=0, SPARE=1 };
_Static_assert(W*H==IMAGE*WORDS && COMMON==4128 && SLOT==4160,"Pro layout");
enum phase { READY, PREPARED, PENDING, DRAIN, HELD, CLOSED };
enum proof { OWNER=1, MAPPINGS=2, EXCLUSIVE_WRITERS=4, PEERS=8, ROUTE=16,
             CACHE=32, ALL=63 };
struct observation {
    uint64_t ticket,now;
    uint32_t frame,programmed,live[2];
    bool retired;
};
/* The original has only COMMON verified translations. Its last 32 pages
 * here are host canaries for the family helper's padded band contract. */
static uint32_t ram[2][SLOT*WORDS],backup[2][IMAGE*WORDS],pixels[W*H];
static struct {
    enum phase phase;
    struct simulated_readers aux;
    unsigned fail_row,fail_restore,restored;
    unsigned proof,front,target,readers,spare,arms,polls,checks,deny_row;
    bool saved,modified[2],visible,closing,seen_target;
    uint32_t frame,origin;
    uint64_t saved_sum[2];
    uint64_t ticket,start,last,tiles,flushes;
    struct bdw_damage damage;
} m;
static uint64_t serial;

static unsigned base(unsigned slot) {return slot ? m.spare*4096u : 0;}
static bool hold(void) {m.phase=HELD;return false;}
static bool writable(unsigned slot) {
    return m.saved && m.proof==ALL && m.phase==READY &&
           slot!=m.front && m.readers==(1u<<m.front);
}
static bool held(void) {
    if(++m.checks==m.fail_row)m.aux.next=FBC_SEGMENT;
    return writable(m.target) && m.checks!=m.deny_row && reader_pair(&m.aux);
}
static void flush(uint32_t *tile) {
    assert(writable(m.target));
    assert(tile>=ram[m.target] && tile+WORDS<=ram[m.target]+IMAGE*WORDS);
    ++m.flushes;
}
static void check_guards(void) {
    for(unsigned b=0;b<2;b++)
        for(unsigned i=IMAGE*WORDS;i<SLOT*WORDS;i++)
            assert(ram[b][i]==(0xa5100000u ^ (b<<20) ^ i));
}
static bool candidate(unsigned page) {
    return page>=FENCE_END && page<=RING-SLOT && page%ALIGN==0;
}
/* A deterministic corruption check for the model's private snapshots. */
static uint64_t checksum(const uint32_t *p) {
    uint64_t sum=0;
    for(unsigned i=0;i<IMAGE*WORDS;i++)sum+=((uint64_t)i+1)*p[i];
    return sum;
}
static bool begin(unsigned page,unsigned proof) {
    if(m.phase!=CLOSED || !candidate(page) || proof!=ALL)return false;
    if(!reader_pair(&m.aux))return false;
    struct simulated_readers admitted=m.aux;
    memset(&m,0,sizeof(m));
    m.aux=admitted;
    m.spare=page;m.proof=proof;m.readers=1;m.phase=READY;
    for(unsigned b=0;b<2;b++) {
        memcpy(backup[b],ram[b],sizeof(backup[b]));
        m.saved_sum[b]=checksum(ram[b]);
        if(checksum(backup[b])!=m.saved_sum[b])return hold();
    }
    m.saved=true;
    return bdw_damage_add(&m.damage,BDW_PANEL_PRO121,0,0,W,H);
}
/* Mark both slots on every change, even if only one is updated this time. */
static bool draw(void) {
    if(m.phase!=READY || m.closing)return false;
    unsigned b=m.target=m.front^1;
    if(!writable(b) || !reader_pair(&m.aux))return hold();
    struct bdw_band bands[BDW_MAX_BANDS];
    unsigned off=0;
    for(unsigned i=0;i<BDW_MAX_BANDS;i++) {
        unsigned n=bdw_band_pages(BDW_PANEL_PRO121,i);
        bands[i]=(struct bdw_band){ram[b]+off*WORDS,n};
        off+=n;
    }
    assert(off==SLOT);
    m.modified[b]=true;m.visible=false;
    if(!bdw_surface_update(BDW_PANEL_PRO121,&m.damage,b,bands,BDW_MAX_BANDS,
          pixels,sizeof(pixels),held,flush,&m.tiles) || !writable(b) || !reader_pair(&m.aux))return hold();
    m.phase=PREPARED;
    return true;
}
static bool arm(uint64_t now,bool visible,bool certain) {
    if(m.phase!=PREPARED)return false;
    if(!visible || now<=m.last || m.proof!=ALL || m.front==m.target ||
       m.readers!=(1u<<m.front) || serial==UINT64_MAX || !reader_pair(&m.aux))return hold();
    m.visible=true;m.seen_target=false;m.ticket=++serial;m.start=m.last=now;m.polls=0;
    m.origin=m.frame;m.readers=3;m.arms++;m.phase=PENDING;
    return certain || hold();
}
/* The programmed address alone never confirms display completion.
 * Keep the previous buffer pinned until a separate retirement sample. */
static bool observe(struct observation o) {
    if(m.phase!=PENDING && m.phase!=DRAIN)return false;
    if(m.proof!=ALL || !m.visible || o.ticket!=m.ticket || o.now<=m.last ||
       o.now-m.start>BDW_FLIP_US || ++m.polls>BDW_FLIP_POLLS ||
       o.frame-m.origin>8u || o.frame-m.frame>8u ||
       o.programmed!=base(m.target) || !reader_pair(&m.aux))return hold();
    m.last=o.now;m.frame=o.frame;
    for(unsigned i=0;i<2;i++)
        if(o.live[i]!=base(m.front) && o.live[i]!=base(m.target))return hold();
    if(m.phase==PENDING) {
        if((m.seen_target && o.live[0]!=base(m.target)) ||
           (o.live[0]==base(m.target) && o.live[1]==base(m.front)))return hold();
        m.seen_target=o.live[1]==base(m.target);
        if(o.frame!=m.origin && o.live[0]==base(m.target) && o.live[1]==base(m.target))
            m.phase=DRAIN;
    } else {
        if(o.live[0]!=base(m.target) || o.live[1]!=base(m.target))return hold();
        if(o.retired) {
            m.front=m.target;m.readers=1u<<m.front;m.phase=READY;
            return true;
        }
    }
    if(m.polls==BDW_FLIP_POLLS || o.now-m.start==BDW_FLIP_US)return hold();
    return true;
}

static bool restore(unsigned b,bool visible) {
    if(!writable(b))return hold();
    if(m.modified[b]) {
        /* Recheck before each bounded copy and after the last one. */
        m.restored=0;
        for(unsigned page=0;page<IMAGE;page+=ALIGN) {
            if(page && page==m.fail_restore)m.aux.next=PSR_BUSY;
            if(!reader_pair(&m.aux))return hold();
            unsigned count=IMAGE-page<ALIGN?IMAGE-page:ALIGN;
            memcpy(ram[b]+page*WORDS,backup[b]+page*WORDS,count*4096u);
            m.restored+=count;
        }
        if(!reader_pair(&m.aux))return hold();
        if(!visible || memcmp(ram[b],backup[b],sizeof(backup[b])))return hold();
        m.modified[b]=false;
    }
    return true;
}
/* A cancellation before posting can discard the prepared image. Once
 * posted, completion and reader retirement are mandatory even on exit. */
static bool cancel_prepared(void) {
    if(m.phase!=PREPARED || m.closing)return false;
    m.phase=READY;
    if(!writable(m.target) || !reader_pair(&m.aux))return hold();
    return bdw_damage_add(&m.damage,BDW_PANEL_PRO121,0,0,W,H);
}
/* One handback step. A caller must explicitly complete each queued flip.
 * When the original is live and dirty, pivot via a fresh spare first. */
static bool handback(uint64_t now,bool visible) {
    if(m.phase!=READY)return false;
    if(m.proof!=ALL || !m.saved || m.readers!=(1u<<m.front) || !reader_pair(&m.aux))return hold();
    /* Check both recovery copies and any untouched/restored image before
     * modifying the other slot, including the last spare restore. */
    for(unsigned i=0;i<2;i++)
        if(checksum(backup[i])!=m.saved_sum[i] ||
           (!m.modified[i] && memcmp(ram[i],backup[i],sizeof(backup[i]))))return hold();
    if(m.front==ORIGINAL && m.modified[ORIGINAL]) {
        if(m.closing || !draw())return hold();
        m.closing=true;
        return arm(now,visible,true);
    }
    m.closing=true;
    if(m.front==SPARE) {
        if(!restore(ORIGINAL,visible))return false;
        m.target=ORIGINAL;m.phase=PREPARED;
        return arm(now,visible,true);
    }
    if(!restore(SPARE,visible))return false;
    for(unsigned i=0;i<2;i++)
        if(memcmp(ram[i],backup[i],sizeof(backup[i])))return hold();
    if(!reader_pair(&m.aux))return hold();
    m.saved=false;m.phase=CLOSED;
    return true;
}

static struct observation sample(unsigned slot,unsigned frames,bool retired) {
    unsigned addr=base(slot);
    return (struct observation){m.ticket,m.last+1,m.frame+frames,base(m.target),
                                {addr,addr},retired};
}
static void check_pixels(unsigned slot) {
    for(unsigned y=0;y<H;y++)for(unsigned x=0;x<W;x++) {
        unsigned tile=(y/8)*(W/128)+x/128;
        assert(ram[slot][tile*WORDS+(y%8)*128+x%128]==pixels[y*W+x]);
    }
    check_guards();
}
static void blocked(void) {
    struct observation o=sample(m.target,1,true);
    unsigned arms=m.arms;
    uint64_t tiles=m.tiles;
    assert(!draw() && !handback(m.last+1,true) && !arm(m.last+1,true,true));
    assert(!cancel_prepared());
    assert(!begin(FENCE_END,ALL) && !writable(0) && !writable(1));
    if(m.phase==HELD)assert(!observe(o) && m.saved);
    assert(m.arms==arms && m.tiles==tiles);
}
static void complete(void) {
    assert(m.phase==PENDING);
    unsigned old=m.front;
    blocked();
    assert(observe(sample(old,0,true)) && m.phase==PENDING);
    assert(observe(sample(old,1,true)) && m.phase==PENDING);
    struct observation mixed=sample(old,0,false);
    mixed.live[1]=base(m.target);
    assert(observe(mixed) && m.phase==PENDING);
    assert(observe(sample(m.target,0,true)) && m.phase==DRAIN);
    assert(observe(sample(m.target,0,false)) && m.phase==DRAIN);
    assert(m.front==old && m.readers==3);
    blocked();
    assert(observe(sample(m.target,0,true)) && m.phase==READY);
    assert(m.front!=old && writable(old) && !writable(m.front));
}
static void start(unsigned page) {
    /* Independent fixtures only. Never reset a retained session in the model. */
    memset(&m,0,sizeof(m));m.phase=CLOSED;
    for(unsigned b=0;b<2;b++)
        for(unsigned i=0;i<SLOT*WORDS;i++)ram[b][i]=(0xa5100000u ^ (b<<20) ^ i);
    assert(begin(page,ALL));
    m.frame=UINT32_MAX; /* exercise wrap on first switch */
}
static void finish(void) {
    unsigned steps=0;
    while(m.phase!=CLOSED) {
        assert(++steps<=3 && handback(m.last+1,true));
        if(m.phase==PENDING) {
            if(m.target==ORIGINAL)assert(!memcmp(backup[0],ram[0],sizeof(backup[0])));
            else check_pixels(SPARE);
            complete();
        }
    }
    assert(!m.saved && m.front==ORIGINAL && !m.modified[0] && !m.modified[1]);
    for(unsigned b=0;b<2;b++)
        for(unsigned i=0;i<SLOT*WORDS;i++)assert(ram[b][i]==(0xa5100000u ^ (b<<20) ^ i));
    assert(m.tiles==m.flushes);
}
static void present(void) {
    assert(draw() && arm(m.last+1,true,true));
    complete();
    check_pixels(m.front);
}
static void rotation(unsigned frames) {
    start(frames==1?FENCE_END:11904);
    for(unsigned i=0;i<frames;i++) {
        /* Both band seams, the last tile column and disjoint old damage. */
        unsigned x=(i%3==0)?W-1:(i*127)%W;
        unsigned y=(i%4==0)?H-1:(i%4==1)?559:(i%4==2)?1119:0;
        pixels[y*W+x]^=0x0055aa33;
        assert(bdw_damage_add(&m.damage,BDW_PANEL_PRO121,x,y,2,2));
        uint64_t before=m.tiles;
        present();
        if(i<2)assert(m.tiles-before==IMAGE);
        else assert(m.tiles>before && m.tiles-before<=8);
        if(!i)assert(!memcmp(ram[0],backup[0],sizeof(backup[0])));
    }
    finish();
    assert(m.arms==frames+(frames==0?0:(frames%2?1:2)));
    printf("frames=%u flips_including_return=%u tiles=%llu restored=both\n",
           frames,m.arms,(unsigned long long)m.tiles);
}

static void last_poll(void) {
    start(FENCE_END);
    assert(draw() && arm(1,true,true));
    assert(observe(sample(SPARE,1,false)));
    while(m.polls<BDW_FLIP_POLLS-1)assert(observe(sample(SPARE,0,false)));
    struct observation o=sample(SPARE,0,true);
    o.now=m.start+BDW_FLIP_US;
    assert(observe(o) && m.phase==READY && m.front==SPARE);
    assert(!observe(o));
    finish();
}
static void cancellation(void) {
    for(unsigned phase=0;phase<3;phase++) {
        start(FENCE_END);
        for(unsigned n=0;n<phase;n++)present();
        assert(draw() && cancel_prepared() && m.arms==phase);
        finish();
    }
}
enum fault { PARTIAL, INVISIBLE, UNCERTAIN, STALE, TIMEOUT, STALLED, CLOCK_BACK,
    FRAME_BACK, WRONG_POST, UNKNOWN_LIVE, REVERSED, REGRESSION, NO_VBLANK,
    NO_RETIRE, LOST_OWNER, RETURN_TIMEOUT, RETURN_LOST, SPARE_INVISIBLE,
    ORIGINAL_INVISIBLE, PIVOT_LOST, ORIGINAL_DRIFT, BACKUP_LOST, FAILED_RELEASE, FAULT_COUNT };
static void fault(enum fault f) {
    start(FENCE_END);
    if(f==PARTIAL) {
        m.deny_row=72;
        assert(!draw() && m.tiles==1420 && !m.arms);
    } else if(f==INVISIBLE || f==UNCERTAIN) {
        assert(draw() && !arm(1,f!=INVISIBLE,f!=UNCERTAIN));
        assert(m.arms==(f==UNCERTAIN));
    } else if(f>=RETURN_TIMEOUT) {
        present();
        if(f==ORIGINAL_DRIFT) {
            ram[ORIGINAL][0]^=1;
            assert(!handback(m.last+1,true) && m.arms==1);
        } else if(f==BACKUP_LOST) {
            present();
            assert(handback(m.last+1,true));
            complete();
            uint32_t old=ram[ORIGINAL][0];
            backup[ORIGINAL][0]^=1;
            assert(!handback(m.last+1,true) && ram[ORIGINAL][0]==old && m.arms==3);
        } else if(f==ORIGINAL_INVISIBLE || f==PIVOT_LOST) {
            present();
            assert(handback(m.last+1,true) && m.target==SPARE);
            if(f==PIVOT_LOST) {
                m.proof^=EXCLUSIVE_WRITERS;
                assert(!observe(sample(SPARE,1,true)));
            } else {
                complete();
                assert(!handback(m.last+1,false) && m.front==SPARE);
            }
        } else {
            assert(handback(m.last+1,true) && m.target==ORIGINAL);
            if(f==RETURN_TIMEOUT) {
                struct observation o=sample(SPARE,0,false);
                o.now=m.start+BDW_FLIP_US;
                assert(!observe(o));
            } else if(f==RETURN_LOST) {
                assert(observe(sample(ORIGINAL,1,false)));
                assert(!observe(sample(SPARE,0,true)));
            } else {
                complete();
                uint32_t old=ram[SPARE][0];
                if(f==FAILED_RELEASE)ram[ORIGINAL][0]^=1;
                assert(!handback(m.last+1,f!=SPARE_INVISIBLE));
                if(f==FAILED_RELEASE)assert(ram[SPARE][0]==old && m.modified[SPARE]);
            }
        }
    } else {
        assert(draw() && arm(100,true,true));
        struct observation o=sample(SPARE,1,true);
        switch(f) {
        case STALE: --o.ticket;break;
        case TIMEOUT:o.now=m.start+BDW_FLIP_US+1;break;
        case STALLED:o.now=m.last;break;
        case CLOCK_BACK:o.now=m.last-1;break;
        case FRAME_BACK:o.frame=m.frame-1;break;
        case WRONG_POST:o.programmed=0;break;
        case UNKNOWN_LIVE:o.live[0]=RING*4096;break;
        case REVERSED:o.live[1]=0;break;
        case REGRESSION:
            assert(observe(sample(SPARE,0,false)));
            o=sample(ORIGINAL,1,true);break;
        case LOST_OWNER:m.proof^=OWNER;break;
        case NO_RETIRE:
        case NO_VBLANK:
            for(unsigned i=1;i<BDW_FLIP_POLLS;i++)
                assert(observe(sample(SPARE,f==NO_RETIRE && i==1,false)));
            assert(m.phase==(f==NO_RETIRE?DRAIN:PENDING));
            o=sample(SPARE,0,false);break;
        default:assert(false);
        }
        assert(!observe(o));
    }
    assert(m.phase==HELD);
    blocked();
    check_guards();
}
static void reader_faults(void) {
    /* Never grant admission based on the other proofs alone. */
    m.aux.next=AIR_ROUTE;
    assert(!begin(FENCE_END,ALL) && m.phase==CLOSED && !m.saved);
    start(FENCE_END);
    m.fail_row=72;
    assert(!draw() && m.tiles==1420 && !m.arms && m.aux.blockers);
    blocked();
    start(FENCE_END);
    assert(draw());
    m.aux.next=PAIR_STALE;
    assert(!cancel_prepared() && m.phase==HELD && !m.arms);
    blocked();
    start(FENCE_END);
    assert(draw());
    m.aux.next=FBC_ACTIVE;
    assert(!arm(1,true,true) && m.phase==HELD && !m.arms);
    blocked();
    for(unsigned returning=0;returning<2;returning++) {
        for(unsigned drain=0;drain<2;drain++) {
            start(FENCE_END);
            if(returning) {
                present();
                assert(handback(m.last+1,true));
            } else assert(draw() && arm(1,true,true));
            assert(m.phase==PENDING && m.readers==3);
            if(drain)assert(observe(sample(m.target,1,false)) && m.phase==DRAIN);
            m.aux.next=drain?PSR_ENABLED:PANEL_CHANGED;
            assert(!observe(sample(m.target,1,true)) && m.phase==HELD);
            assert(m.readers==3 && m.front==returning && m.arms==returning+1);
            blocked();
        }
    }
    /* Both restore destinations in the rotation-only RAM model. */
    for(unsigned b=ORIGINAL;b<=SPARE;b++) {
        start(FENCE_END);
        present();
        if(b==ORIGINAL)present();
        assert(handback(m.last+1,true));
        complete();
        assert(m.front!=b && m.modified[b]);
        m.fail_restore=ALIGN;
        unsigned arms=m.arms;
        /* The unmodified suffix must still match the tiled desktop. */
        check_pixels(b);
        assert(!handback(m.last+1,true) && m.phase==HELD && m.modified[b]);
        assert(m.restored==ALIGN && arms==m.arms && m.aux.blockers);
        assert(!memcmp(ram[b],backup[b],ALIGN*4096u));
        for(unsigned i=ALIGN*WORDS;i<IMAGE*WORDS;i++) {
            unsigned tile=i/WORDS;
            unsigned y=(tile/(W/128))*8+(i%WORDS)/128;
            unsigned x=(tile%(W/128))*128+i%128;
            assert(ram[b][i]==pixels[y*W+x]);
        }
        blocked();
        check_guards();
    }
    puts("PASS paired reader admission, partial draw, cancel, arm, both latches and drains, both partial restores");
}

int main(void) {
    m.phase=CLOSED;
    unsigned count=0;
    for(unsigned page=0;page<=RING;page++)count+=candidate(page);
    assert(count==51 && !candidate(UINT32_MAX));
    assert(!begin(FENCE_END-ALIGN,ALL) && !begin(FENCE_END+1,ALL) &&
           !begin(11904+ALIGN,ALL));
    for(unsigned bit=1;bit<=ALL;bit<<=1)assert(!begin(FENCE_END,ALL^bit));
    for(unsigned i=0;i<W*H;i++)pixels[i]=i*17u;
    reader_faults();
    rotation(0);rotation(1);rotation(32);rotation(33);
    last_poll();cancellation();
    for(unsigned i=0;i<FAULT_COUNT;i++)fault((enum fault)i);
    printf("original-plus-one PASS candidates=%u retained_faults=%u native=0 mapping_writes=0\n",
           count,FAULT_COUNT);
    return 0;
}
