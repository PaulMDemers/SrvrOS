/* Called from the boot CPU while the other surface is live. Each buffer
 * still contains its own frame from two flips ago, not the previous flip. */
bool pro112_motion_draw(uint64_t base,uint64_t ticket,unsigned n,unsigned slot) {
    if (n>=M112_N || n!=motion_draws112 || slot!=(n&1) || !retain112 ||
        !pro112_pinned(base,ticket) || !pattern_mapping(base)) return false;
    uint64_t *data=(uint64_t *)pmm_phys_to_virt(base)+slot*M112_WORDS;
    unsigned x=m112_x(n),old=n<2 ? x : m112_x(n-2);
    unsigned left=old<x ? old : x,right=(old>x ? old : x)+M112_WIDTH;
    if ((left|right)&15 || right>2880) return false;
    for (unsigned y=M112_TOP;y<M112_END;y++) {
        for (unsigned col=left;col<right;col+=16) {
            uint64_t *line=data+m112_offset(col,y);
            uint64_t color=m112_pixel(col,y,n)*0x100000001ull;
            for (unsigned i=0;i<8;i++) line[i]=color;
#ifndef SRVROS_PMM_HOST_TEST
            __asm__ volatile("clflush (%0)"::"r"(line):"memory");
#endif
        }
    }
#ifndef SRVROS_PMM_HOST_TEST
    __asm__ volatile("mfence":::"memory");
#endif
    motion_draws112++;
    return pro112_pinned(base,ticket);
}
