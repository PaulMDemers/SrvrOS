/* Opt-in CPU experiment only. The two slots have independent pending
 * work. Each bit covers 16 horizontal pixels inside a 128x8 X tile. */
#if !defined(SRVROS_PRO121_PUBLISH) || !defined(SRVROS_PRO121_CACHE_INVENTORY)
#error Selective publication requires both passive checks
#endif
enum { SEL_TILES=4000, SEL_WORDS=4096000 };
struct sel_rect { unsigned x,y,w,h; };
#ifdef SRVROS_PRO121_DAMAGE
#if !defined(SRVROS_PRO121_HYBRID) || !defined(SRVROS_PRO121_PATHS)
#error Recorded damage requires both complete update paths
#endif
static const struct {
    unsigned lines,tiles,rows,full,count;
    struct sel_rect rect[16];
} sel_trace[]={
#include "pro121_damage.inc"
#ifdef SRVROS_PRO121_SHAPES
#include "pro121_shapes.inc"
#endif
};
#ifdef SRVROS_PRO121_SHAPES
#include "pro121_shape_order.inc"
#else
enum { SEL_STEPS=sizeof(sel_trace)/sizeof(sel_trace[0]), SEL_TOTAL=2*SEL_STEPS };
_Static_assert(SEL_STEPS==636,"wrong damage trace length");
static unsigned sel_index(unsigned step) { return step%SEL_STEPS; }
#endif
#else
enum { SEL_STEPS=9 };
#ifdef SRVROS_PRO121_BALANCED
/* First pair warms up the exact workload. Pairs 1..20 alternate BA/AB. */
enum { SEL_PAIRS=21 };
#else
enum { SEL_PAIRS=1 };
#endif
enum { SEL_COMPARE=2*SEL_PAIRS*SEL_STEPS };
#ifdef SRVROS_PRO121_HYBRID
#ifndef SRVROS_PRO121_PATHS
#error Hybrid updates require the complete CPU path
#endif
enum { SEL_TOTAL=SEL_COMPARE+6 };
#else
enum { SEL_TOTAL=SEL_COMPARE };
#endif
#endif
struct sel_step {
    unsigned lines,tiles,flushed;
#ifdef SRVROS_PRO121_PATHS
    unsigned rows;
#endif
#ifdef SRVROS_PRO121_HYBRID
    bool whole;
#endif
    bool precise;
    uint64_t begin,marked,filled,fenced,end;
};
struct sel_damage {
    uint64_t lines[2][SEL_TILES];
    struct bdw_damage tiles;
#ifdef SRVROS_PRO121_HYBRID
    bool full[2];
#endif
};
static struct {
    struct sel_damage pending;
    struct sel_step step[SEL_TOTAL];
    unsigned done;
    bool failed;
    /* Reference raster. Keep distinct generations above 255 in a long trace. */
#ifdef SRVROS_PRO121_DAMAGE
    uint16_t version[SEL_WORDS];
#else
    uint8_t version[SEL_WORDS];
#endif
} sel;

#ifdef SRVROS_PRO121_HYBRID
#include "pro121_hybrid.inc"
#else
static bool sel_add(struct sel_damage *d,struct sel_rect r) {
    if(!bdw_damage_add(&d->tiles,BDW_PANEL_PRO121,r.x,r.y,r.w,r.h))return false;
    if(r.w>2560-r.x)r.w=2560-r.x;
    if(r.h>1600-r.y)r.h=1600-r.y;
    for(unsigned y=r.y;y<r.y+r.h;y++) {
        for(unsigned line=r.x/16;line<=(r.x+r.w-1)/16;line++) {
            unsigned tile=(y/8)*20+line/8;
            uint64_t bit=1ull<<((y%8)*8+line%8);
            d->lines[0][tile]|=bit;
            d->lines[1][tile]|=bit;
        }
    }
    return true;
}

#endif

#ifdef SRVROS_PRO121_DAMAGE
static unsigned sel_count(unsigned step) {
    return sel_trace[sel_index(step)].count;
}

static struct sel_rect sel_rect_at(unsigned step,unsigned i) {
    return sel_trace[sel_index(step)].rect[i];
}
#else
static unsigned sel_count(unsigned step) { (void)step;return 3; }

/* Cursor straddling both tile axes and a band boundary, clipped
 * corners, overlapping window positions, reversal, catch-up, no-op,
 * then a full repaint on both slots. No live desktop input. */
static const struct sel_rect sel_updates[SEL_STEPS][3]={
    {{119,551,24,24}},
    {{119,551,24,24},{135,563,24,24},{2551,1590,24,24}},
    {{15,1119,2,2},{0,0,1,1},{2559,1599,1,1}},
    {{421,517,800,608},{672,631,800,608}},
    {{672,631,800,608},{391,493,800,608},{391,493,800,608}},
    {{0}},{{0}},{{0,0,2560,1600}},{{0}}
};

static struct sel_rect sel_rect_at(unsigned step,unsigned i) {
#ifdef SRVROS_PRO121_HYBRID
    /* Untimed for comparison purposes. Supersede a pending cursor,
     * change a corner during full catch-up, then restore both patterns. */
    static const struct sel_rect extra[6]={
        {119,551,24,24},{0,0,2560,1600},{2559,1599,2,2},{0},{0,0,2560,1600},{0}
    };
    if(step>=SEL_COMPARE)return i?(struct sel_rect){0}:extra[step-SEL_COMPARE];
#endif
    return sel_updates[step%SEL_STEPS][i];
}

#endif

static bool sel_mark(unsigned step) {
#ifdef SRVROS_PRO121_DAMAGE
    if(sel_count(step)>16)return false;
#ifdef SRVROS_PRO121_SHAPES
    unsigned k=sel_index(step);
    unsigned version=k==SEL_STEPS-2?0:(step<SHAPE_START?k:step)+1;
#else
    unsigned version=step%SEL_STEPS==SEL_STEPS-2?0:step%SEL_STEPS+1;
#endif
#else
    /* Every balanced sweep starts and finishes with the baseline raster.
     * Reuse the same version bytes in both orders, even past step 255. */
#ifdef SRVROS_PRO121_BALANCED
    unsigned version=step%SEL_STEPS==SEL_STEPS-2?0:step%SEL_STEPS+1;
#ifdef SRVROS_PRO121_HYBRID
    if(step>=SEL_COMPARE)version=step==SEL_TOTAL-2?0:step-SEL_COMPARE+1;
#endif
#else
    unsigned version=step==SEL_TOTAL-2?0:step+1;
#endif
#endif
    for(unsigned i=0;i<sel_count(step);i++) {
        struct sel_rect r=sel_rect_at(step,i);
        if(!r.w)continue;
#ifndef SRVROS_PRO121_PATHS
        if(!sel_add(&sel.pending,r))return false;
#endif
        for(unsigned y=r.y;y<1600 && y-r.y<r.h;y++)
            for(unsigned x=r.x;x<2560 && x-r.x<r.w;x++)
                sel.version[y*2560+x]=version;
    }
    return true;
}

static bool sel_live(struct private_trial *t,unsigned slot,const struct scanout_memory_cpu leases[3]) {
    if(t->verified!=6 || t->watch.passes!=2 || t->watch.changed || publication.done!=12 ||
       slot>1 || sel.failed)return false;
    for(unsigned i=0;i<3;i++)
        if(!publish_live(t,slot*3+i,leases+i,6))return false;
    return true;
}

#ifdef SRVROS_PRO121_PATHS
#include "pro121_paths.inc"
#endif

static bool sel_update(struct private_trial *t,unsigned step,const struct scanout_memory_cpu leases[3]) {
#ifdef SRVROS_PRO121_SHAPES
    unsigned k=sel_index(step),slot=step%2;
    bool precise=shape_hybrid(step);
#else
    unsigned k=step%SEL_STEPS,slot=k%2;
    unsigned sweep=step/SEL_STEPS;
#ifdef SRVROS_PRO121_DAMAGE
    bool precise=sweep==0;
#else
    bool precise=step>=SEL_COMPARE || ((sweep%2)^(sweep/2%2));
#endif
#endif
    if(step>=SEL_TOTAL || step!=sel.done || !sel_live(t,slot,leases))return false;
    volatile uint32_t *p[3];
    for(unsigned i=0;i<3;i++) {
        p[i]=pmm_phys_to_virt(leases[i].physical);
        if(!p[i] || (uintptr_t)p[i]%4096)return false;
    }
    struct sel_step *r=&sel.step[step];
    r->precise=precise;
#ifdef SRVROS_PRO121_PATHS
    uint64_t prepare=now(NULL);
    if(!path_run(t,slot,leases,p,r) || r->begin<prepare)return false;
#else
    uint64_t *pending=sel.pending.lines[slot];
    uint32_t *tiles=sel.pending.tiles.bits[slot];
    r->begin=now(NULL);
    if(r->begin<(step?sel.step[step-1].end:publication.runs[11].end) || !sel_mark(step))return false;
    r->marked=now(NULL);
    for(unsigned tile=0;tile<SEL_TILES;tile++) {
        uint64_t mask=pending[tile];
        if(!!mask!=!!(tiles[tile/20]&(1u<<(tile%20))))return false;
        if(!mask)continue;
        ++r->tiles;
        for(;mask;mask&=mask-1) {
            unsigned line=__builtin_ctzll(mask);
            unsigned x=tile%20*128+line%8*16,y=tile/20*8+line/8;
            unsigned j=2560*y+x,off=pro121_tile_word(x,y%560);
            for(unsigned i=0;i<16;i++)
                p[y/560][off+i]=private_pattern(slot*SEL_WORDS+j+i)^sel.version[j+i];
            ++r->lines;
        }
    }
    __asm__ volatile("mfence":::"memory");
    r->filled=now(NULL);
    if(!sel_live(t,slot,leases))return false;
    for(unsigned tile=0;tile<SEL_TILES;tile++) {
        if(!pending[tile])continue;
        uint64_t mask=precise?pending[tile]:UINT64_MAX;
        for(;mask;mask&=mask-1) {
            unsigned word=tile%1400*1024+16*__builtin_ctzll(mask);
            __asm__ volatile("clflush (%0)"::"r"(p[tile/1400]+word):"memory");
#ifdef PRO121_SELECT_MODEL
            select_model_line(step,tile/1400,word);
#endif
            ++r->flushed;
        }
    }
    __asm__ volatile("mfence":::"memory");
    r->fenced=now(NULL);
    if(r->flushed!=(precise?r->lines:64*r->tiles) || !sel_live(t,slot,leases))return false;
#endif
#ifdef PRO121_SELECT_MODEL
    if(!select_model_barrier(step,slot,p))return false;
#endif
    /* Independently invert physical word order, including untouched
     * neighbors, retained regions and the 160-page zero tail. */
    for(unsigned i=0;i<SEL_WORDS;i++) {
        unsigned y=i/20480*8+i%1024/128,x=i/1024%20*128+i%128;
        unsigned j=2560*y+x;
        if(p[i/(1400*1024)][i%(1400*1024)]!=
           (private_pattern(slot*SEL_WORDS+j)^sel.version[j]))return false;
    }
    for(unsigned i=1200*1024;i<1360*1024;i++)if(p[2][i])return false;
    r->end=now(NULL);
#ifdef SRVROS_PRO121_PATHS
    if(r->end-prepare>250000 || r->marked<r->begin || r->fenced<r->marked)return false;
#ifdef SRVROS_PRO121_DAMAGE
    /* Independent expected unions include damage still pending for this slot. */
    if(r->whole!=(precise && sel_trace[k].full) || r->tiles!=sel_trace[k].tiles ||
       r->rows!=sel_trace[k].rows || r->flushed!=r->lines ||
       r->lines!=(precise?sel_trace[k].lines:64*r->tiles))return false;
#else
    if(sweep && step<SEL_COMPARE && (r->tiles!=sel.step[k].tiles || r->rows!=sel.step[k].rows))return false;
#endif
#else
    if(r->marked<r->begin || r->filled<r->marked || r->fenced<r->filled ||
       (sweep && (r->lines!=sel.step[k].lines || r->tiles!=sel.step[k].tiles)))return false;
#endif
    if(r->end<=r->fenced || r->end-r->begin>250000 || !sel_live(t,slot,leases))return false;
    return true;
}

static bool sel_trial(struct private_trial *t) {
    if(sel.done || sel.failed || publication.done!=12 || t->verified!=6)return false;
    for(unsigned step=0;step<SEL_TOTAL;step++) {
#if defined(SRVROS_PRO121_SHAPES) && !defined(PRO121_PRIVATE_TEST)
        if(step==0 || step==SEL_STEPS || step==SHAPE_START)
            console_printf("pro121-replay: starting step %u of %u\n",(uint64_t)step,(uint64_t)SEL_TOTAL);
#endif
        unsigned slot=(step%SEL_STEPS)%2,acquired=0;
        struct scanout_memory_cpu leases[3]={0};
        for(;acquired<3;acquired++) {
            struct private_band *b=&t->band[slot*3+acquired];
            if(!scanout_memory_cpu_begin(&b->memory,&b->token,&leases[acquired]))break;
        }
        bool ok=acquired==3 && sel_update(t,step,leases);
        while(acquired) {
            --acquired;
            if(!scanout_memory_cpu_end(&t->band[slot*3+acquired].memory,&leases[acquired]))ok=false;
        }
        if(!ok) {sel.failed=true;return false;}
#ifndef SRVROS_PRO121_PATHS
        for(unsigned i=0;i<SEL_TILES;i++)sel.pending.lines[slot][i]=0;
        for(unsigned i=0;i<200;i++)sel.pending.tiles.bits[slot][i]=0;
#endif
        ++sel.done;
    }
    return true;
}

#ifndef PRO121_PRIVATE_TEST
static void sel_report(bool ok) {
#ifdef SRVROS_PRO121_DAMAGE
    /* Keep both complete ordered traces in the bounded workspace snapshot.
     * Times following begin are relative to it, in microseconds. */
#ifdef SRVROS_PRO121_SHAPES
    console_printf("pro121-shapes: complete=%u steps=%u recorded=625 first=tiles cases=40 rounds=6 device_reads=0 grants=0\n",
#else
    console_printf("pro121-damage: complete=%u steps=%u recorded=625 stress=4 device_reads=0 grants=0\n",
#endif
        (uint64_t)(ok && !sel.failed && sel.done==SEL_TOTAL),(uint64_t)sel.done);
    for(unsigned i=0;i<sel.done;i++) {
        const struct sel_step *r=&sel.step[i];
        console_printf("p121d: %u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
            (uint64_t)i,(uint64_t)(i%2),(uint64_t)(r->whole?2:r->precise),
            (uint64_t)r->flushed,(uint64_t)r->tiles,(uint64_t)r->rows,
            r->begin,r->marked-r->begin,r->fenced-r->begin,r->end-r->begin);
    }
#elif defined(SRVROS_PRO121_PATHS)
#ifdef SRVROS_PRO121_HYBRID
#define PATH_TAG "pro121-hybrid: "
#else
#define PATH_TAG "pro121-paths: "
#endif
    console_printf(PATH_TAG "complete=%u steps=%u warmup=1 pairs=20 device_reads=0 grants=0\n",
        (uint64_t)(ok && !sel.failed && sel.done==SEL_TOTAL),(uint64_t)sel.done);
    for(unsigned i=0;i<sel.done;i++) {
        const struct sel_step *r=&sel.step[i];
        unsigned route=r->precise;
#ifdef SRVROS_PRO121_HYBRID
        if(r->whole)route=2;
#endif
        console_printf(PATH_TAG "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
            (uint64_t)i,(uint64_t)(i%SEL_STEPS%2),(uint64_t)route,
            (uint64_t)r->lines,(uint64_t)r->tiles,(uint64_t)r->flushed,(uint64_t)r->rows,
            r->begin,r->marked,r->fenced,r->end);
    }
#undef PATH_TAG
#elif defined(SRVROS_PRO121_BALANCED)
    /* Compact rows keep every raw timestamp in the existing capture.
     * Report only after the CPU checks, outside the measured interval. */
    console_printf("pro121-balance: complete=%u steps=%u warmup=1 pairs=20 device_reads=0 grants=0\n",
        (uint64_t)(ok && !sel.failed && sel.done==SEL_TOTAL),(uint64_t)sel.done);
    for(unsigned i=0;i<sel.done;i++) {
        const struct sel_step *r=&sel.step[i];
        console_printf("pro121-balance: %u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
            (uint64_t)i,(uint64_t)(i%SEL_STEPS%2),(uint64_t)r->precise,
            (uint64_t)r->lines,(uint64_t)r->tiles,(uint64_t)r->flushed,
            r->begin,r->marked,r->filled,r->fenced,r->end);
    }
#else
    console_printf("pro121-select: complete=%u steps=%u device_reads=0 grants=0\n",
        (uint64_t)(ok && !sel.failed && sel.done==SEL_TOTAL),(uint64_t)sel.done);
    for(unsigned i=0;i<sel.done;i++) {
        const struct sel_step *r=&sel.step[i];
        console_printf("pro121-select: step=%u slot=%u lines=%u tiles=%u flushed=%u begin=%u marked=%u filled=%u fenced=%u end=%u\n",
            (uint64_t)i,(uint64_t)(i%SEL_STEPS%2),(uint64_t)r->lines,(uint64_t)r->tiles,
            (uint64_t)r->flushed,r->begin,r->marked,r->filled,r->fenced,r->end);
    }
#endif
}
#endif
