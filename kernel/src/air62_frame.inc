/* Only the firmware's fenced CPU aperture is linear. The primary plane
 * consumes 512-byte by 8-row X tiles. Never read past the Limine extent. */
enum { FRAME_WIDTH=1440, FRAME_HEIGHT=900, FRAME_STRIDE=1536 };
_Static_assert(TILE_PAGES*1024==FRAME_STRIDE*904,"Air6,2 padded surface");
#ifdef AIR62_MAP_TEST
static uint32_t frame_pixel(unsigned i);
#else
static uint32_t frame_pixel(unsigned i) {
    const volatile uint32_t *src=framebuffer_request.response->framebuffers[0]->address;
    return src[i];
}
#endif

static bool frame_copy(volatile uint32_t *dst,bool write) {
    struct survey fb={.root=trial.s->root};
    if(!valid(trial.s) || !descriptor(&fb) || fb.pa!=APERTURE || fb.pitch!=FRAME_STRIDE*4 ||
       fb.kind!=LIMINE_MEMMAP_FRAMEBUFFER || !checkpoint(trial.s,trial.b))return false;
    __asm__ volatile("mfence":::"memory");
    uint64_t start=timer_monotonic_us();
    for(unsigned y=0;y<904;y++) {
        for(unsigned x=0;x<FRAME_STRIDE;x++) {
            unsigned index=(y/8*12+x/128)*1024+(y%8)*128+x%128;
            uint32_t pixel=y<FRAME_HEIGHT && x<FRAME_WIDTH?frame_pixel(y*FRAME_STRIDE+x):0;
            if(write)dst[index]=pixel;
            else if(dst[index]!=pixel)return false;
        }
        if(!(y%32) && (!valid(trial.s) || timer_monotonic_us()-start>2000000))return false;
    }
    if(timer_monotonic_us()-start>2000000 || !checkpoint(trial.s,trial.b))return false;
    if(!write)pixel_checks++;
    return true;
}
