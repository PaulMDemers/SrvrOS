/* Two alternating X-tiled surfaces. The third CPU-only run is a reference
 * copy of the original framebuffer and never has a GGTT slot. */
enum { BAR_WIDTH=96, BAR_STEP=22, BAR_MARGIN=12, BG=0x00383e };
#ifdef SRVROS_AIR62_PRESENT
static uint32_t tile_check[2][TILE_PAGES];
static uint32_t tile_digest(const volatile uint32_t *p) {
    uint32_t v=2166136261u;
    for(unsigned i=0;i<1024;i++)v=(v^p[i])*16777619u;
    return v;
}
#else
_Static_assert(2*BAR_MARGIN+BAR_STEP*60+BAR_WIDTH==1440 && MOTION_N==180,"bar travel");
#endif
static unsigned motion_draws;
static uint64_t slowest_draw;

static bool motion_pinned(void) {
    if(rh_pa<0x10000000 || rh_pa>0x80000000-2*CHUNK-HSW_COPY_BYTES || rh_pa%CHUNK)return false;
    for(unsigned k=0;k<PRIVATE_RUNS;k++) {
        uint64_t pa=rh_pa+k*CHUNK;
        if(!outside_external(pa) || !pmm_frames_have_tag(pa,HSW_SLOT_PAGES,PMM_FRAME_DMA) ||
           !pmm_phys_to_virt(pa))return false;
    }
    return true;
}

static bool motion_guards(void) {
    if(!motion_pinned())return false;
    for(unsigned k=0;k<PRIVATE_RUNS;k++) {
        volatile const uint32_t *p=pmm_phys_to_virt(rh_pa+k*CHUNK);
        for(unsigned i=TILE_PAGES*1024;i<HSW_COPY_BYTES/4;i++)
            if(p[i]!=0x62aacceeu)return false;
    }
    return true;
}

#ifndef SRVROS_AIR62_PRESENT
static unsigned motion_x(unsigned n) {
    unsigned phase=n%120;
    return BAR_MARGIN+BAR_STEP*(phase<=60?phase:120-phase);
}
#endif
static unsigned tile_index(unsigned x,unsigned y) {
    return (y/8*12+x/128)*1024+(y%8)*128+x%128;
}
#ifndef SRVROS_AIR62_PRESENT
static uint32_t stripe(unsigned dx) {
    if(dx>=BAR_WIDTH)return BG;
    return dx<8 || dx>=BAR_WIDTH-8?0xffffff:0xff8018;
}
#endif
static void flush_lines(uint32_t *p,unsigned words) {
#ifndef AIR62_MAP_TEST
    for(unsigned i=0;i<words;i+=16)__asm__ volatile("clflush (%0)"::"r"(p+i):"memory");
#else
    (void)p;(void)words;
#endif
}
static bool motion_prepare(void) {
    if(!motion_pinned())return false;
    for(unsigned k=0;k<2;k++) {
        uint32_t *p=pmm_phys_to_virt(rh_pa+k*CHUNK);
        for(unsigned y=0;y<904;y++)
            for(unsigned x=0;x<1536;x++)p[tile_index(x,y)]=x<1440 && y<900?BG:0;
        for(unsigned i=TILE_PAGES*1024;i<HSW_COPY_BYTES/4;i++)p[i]=0x62aaccee;
#ifdef SRVROS_AIR62_PRESENT
        for(unsigned i=0;i<TILE_PAGES;i++)tile_check[k][i]=tile_digest(p+1024*i);
#endif
        flush_lines(p,HSW_COPY_BYTES/4);
    }
    __asm__ volatile("mfence":::"memory");
    return true;
}
static bool motion_intact(void) {
#ifdef SRVROS_AIR62_PRESENT
    if(!motion_guards())return false;
    for(unsigned k=0;k<2;k++) {
        const uint32_t *p=pmm_phys_to_virt(rh_pa+k*CHUNK);
        for(unsigned i=0;i<TILE_PAGES;i++)if(tile_check[k][i]!=tile_digest(p+1024*i))return false;
    }
    return true;
}
#else
    if(!motion_guards() || (motion_draws && motion_draws!=MOTION_N))return false;
    for(unsigned k=0;k<2;k++) {
        volatile const uint32_t *p=pmm_phys_to_virt(rh_pa+k*CHUNK);
        unsigned left=motion_draws?motion_x(MOTION_N-2+k):1440;
        for(unsigned y=0;y<904;y++)
            for(unsigned x=0;x<1536;x++)
                if(p[tile_index(x,y)]!=(x<1440 && y<900?stripe(x-left):0))return false;
    }
    return true;
}

/* flip_check has already verified both complete PTE vectors and live A.
 * Erase the position last drawn into this slot, two frames earlier. */
static bool motion_draw(unsigned n) {
    if(n!=motion_draws || n>=MOTION_N || !motion_guards())return false;
    unsigned back=n&1, target=SLOT*4096+back*CHUNK;
    if(expected_surface==target || reg(trial.s,4,0x19c)!=expected_surface ||
       reg(trial.s,4,0x1ac)!=expected_surface)return false;
    uint64_t begin=timer_monotonic_us();
    uint32_t *p=pmm_phys_to_virt(rh_pa+back*CHUNK);
    unsigned left=motion_x(n),old=n<2?left:motion_x(n-2);
    unsigned lo=(old<left?old:left)&~15u,hi=((old>left?old:left)+BAR_WIDTH+15)&~15u;
    for(unsigned y=0;y<900;y++) {
        for(unsigned x=lo;x<hi;x+=16) {
            uint32_t *line=p+tile_index(x,y);
            for(unsigned j=0;j<16;j++)line[j]=stripe(x+j-left);
            flush_lines(line,16);
        }
    }
    __asm__ volatile("mfence":::"memory");
    uint64_t end=timer_monotonic_us();
    if(end<begin)return false;
    if(end-begin>slowest_draw)slowest_draw=end-begin;
    motion_draws++;
    return true;
}
#endif
