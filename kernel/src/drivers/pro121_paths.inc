/* Passive CPU path comparison. No desktop callbacks, display writes or
 * device addresses. The two synchronous callbacks below exist only while
 * the single early-boot probe holds all three leases for this slot. */
#if !defined(SRVROS_PRO121_BALANCED)
#error Complete path comparison requires balanced sweeps
#endif
static uint32_t path_pixels[SEL_WORDS] __attribute__((aligned(4096)));
struct path_context {
    struct private_trial *trial;
    const struct scanout_memory_cpu *leases;
    struct sel_step *record;
    unsigned slot;
#ifdef PRO121_SELECT_MODEL
    struct bdw_band *bands;
#endif
};
static struct path_context *path_active;

static bool path_held(void) {
    struct path_context *c=path_active;
    if(!c || !sel_live(c->trial,c->slot,c->leases))return false;
    ++c->record->rows;
#ifdef PRO121_SELECT_MODEL
#ifdef SRVROS_PRO121_SHAPES
    if(c->record->rows==2 && ((select_cut==10 && sel.done==1) ||
       (select_cut==11 && sel.done==SEL_STEPS+2) || (select_cut==12 && sel.done==SEL_STEPS+1)))return false;
#elif defined(SRVROS_PRO121_DAMAGE)
    if(c->record->rows==2 && ((select_cut==10 && sel.done==SEL_STEPS+1) ||
       (select_cut==11 && sel.done==2) || (select_cut==12 && sel.done==1)))return false;
#else
#ifdef SRVROS_PRO121_HYBRID
    if(select_cut==12 && sel.done==17 && c->record->rows==2)return false;
#endif
    if(c->record->rows==2 && ((select_cut==10 && sel.done==3) ||
                              (select_cut==11 && sel.done==12)))return false;
#endif
#endif
    return true;
}

static void path_flush(uint32_t *tile,uint64_t mask) {
    /* Same 64-line CLFLUSH loop as desk_flush for whole tiles. */
    if(mask==UINT64_MAX) {
        for(unsigned i=0;i<1024;i+=16)
            __asm__ volatile("clflush (%0)"::"r"(tile+i):"memory");
        path_active->record->flushed+=64;
    } else {
        for(uint64_t bits=mask;bits;bits&=bits-1) {
            __asm__ volatile("clflush (%0)"::"r"(tile+16*__builtin_ctzll(bits)):"memory");
            ++path_active->record->flushed;
        }
    }
#ifdef PRO121_SELECT_MODEL
    unsigned b=0;
    while(b<3 && ((uintptr_t)tile-(uintptr_t)path_active->bands[b].words >=
                  4096ull*path_active->bands[b].pages))++b;
    assert(b<3);
    unsigned word=tile-path_active->bands[b].words;
    for(;mask;mask&=mask-1)select_model_line(sel.done,b,word+16*__builtin_ctzll(mask));
#endif
}

static void path_flush_tile(uint32_t *tile) {
    path_flush(tile,UINT64_MAX);
}

/* Coalesce adjacent 64-byte lines on a scanline, never across the
 * 512-byte tile row. Copy the current neighbors on partially dirty lines. */
static bool path_lines(unsigned slot,const struct bdw_band bands[3],uint64_t *tiles) {
    for(unsigned row=0;row<200;row++) {
        uint32_t bits=sel.pending.tiles.bits[slot][row];
        if(!bits)continue;
        if((bits>>20) || !path_held())return false;
        for(;bits;bits&=bits-1) {
            unsigned col=__builtin_ctz(bits),index=row*20+col;
            uint64_t mask=sel.pending.lines[slot][index];
            if(!mask)return false;
            uint32_t *tile=bands[row/70].words+1024*(index%1400);
            for(unsigned y=0;y<8;y++) {
                const uint32_t *src=path_pixels+(row*8+y)*2560+col*128;
                unsigned spans=(mask>>(8*y))&255;
                while(spans) {
                    unsigned first=__builtin_ctz(spans);
                    unsigned count=__builtin_ctz(~(spans>>first));
                    ram_copy(tile+y*128+16*first,src+16*first,64*count);
                    path_active->record->lines+=count;
                    spans&=~(((1u<<count)-1)<<first);
                }
            }
            path_flush(tile,mask);
            sel.pending.lines[slot][index]=0;
            ++*tiles;
        }
        sel.pending.tiles.bits[slot][row]=0;
    }
    return true;
}

static bool path_run(struct private_trial *t,unsigned slot,const struct scanout_memory_cpu leases[3],
                     volatile uint32_t *const p[3],struct sel_step *r) {
    struct bdw_band bands[3];
    if(path_active || !sel_mark(sel.done))return false;
    /* Use the slot-specific baseline sentinels from publication. Prepare
     * the linear input identically in either order, before starting time. */
    for(unsigned i=0;i<3;i++) {
        unsigned pages=bdw_band_pages(BDW_PANEL_PRO121,i);
        uintptr_t addr=(uintptr_t)p[i],src=(uintptr_t)path_pixels;
        if(leases[i].bytes!=4096ull*pages || addr>UINTPTR_MAX-leases[i].bytes ||
           (addr<src+sizeof(path_pixels) && src<addr+leases[i].bytes))return false;
        for(unsigned j=0;j<i;j++)
            if(addr<(uintptr_t)p[j]+leases[j].bytes && (uintptr_t)p[j]<addr+leases[i].bytes)return false;
        bands[i]=(struct bdw_band){(uint32_t *)p[i],pages};
    }
    for(unsigned i=0;i<SEL_WORDS;i++)path_pixels[i]=private_pattern(slot*SEL_WORDS+i)^sel.version[i];
    __asm__ volatile("mfence":::"memory");
    if(!sel_live(t,slot,leases))return false;
    struct path_context ctx={.trial=t,.leases=leases,.slot=slot,.record=r};
#ifdef PRO121_SELECT_MODEL
    ctx.bands=bands;
#endif
    path_active=&ctx;
    bool ok=true;
    uint64_t tiles=0;
    r->begin=now(NULL);
    for(unsigned i=0;i<sel_count(sel.done);i++) {
        struct sel_rect d=sel_rect_at(sel.done,i);
        if(!d.w)continue;
        if(!(r->precise?sel_add(&sel.pending,d):
             bdw_damage_add(&sel.pending.tiles,BDW_PANEL_PRO121,d.x,d.y,d.w,d.h))) {
            ok=false;
            break;
        }
    }
    bool selective=r->precise;
#ifdef SRVROS_PRO121_HYBRID
    r->whole=sel.pending.full[slot];
    if(r->whole) {
        if(!r->precise)ok=false;
        selective=false;
        for(unsigned row=0;row<200;row++)
            if(sel.pending.tiles.bits[slot][row]!=0xfffffu)ok=false;
    }
#endif
    r->marked=now(NULL);
    if(ok)ok=selective?path_lines(slot,bands,&tiles):
        bdw_surface_update(BDW_PANEL_PRO121,&sel.pending.tiles,slot,bands,3,
                           path_pixels,sizeof(path_pixels),path_held,path_flush_tile,&tiles);
    __asm__ volatile("mfence":::"memory");
#ifdef SRVROS_PRO121_HYBRID
    if(ok && r->whole) {
        ok=tiles==SEL_TILES && r->rows==200 && r->flushed==SEL_TILES*64;
        if(ok)sel.pending.full[slot]=false;
    }
#endif
    r->fenced=now(NULL);
    path_active=NULL;
    if(!ok || tiles>SEL_TILES || r->rows>200 || r->rows>tiles)return false;
    r->tiles=tiles;
    if(!selective)r->lines=tiles*64;
    if(r->lines!=r->flushed || r->lines>64*tiles || r->lines<tiles)return false;
    /* Both implementations must consume just this slot. Never repair
     * stale state between policies or after a partial failure. */
    for(unsigned i=0;i<200;i++)if(sel.pending.tiles.bits[slot][i])return false;
    for(unsigned i=0;i<SEL_TILES;i++)if(sel.pending.lines[slot][i])return false;
    return r->begin>=(sel.done?sel.step[sel.done-1].end:publication.runs[11].end)
        && sel_live(t,slot,leases);
}
