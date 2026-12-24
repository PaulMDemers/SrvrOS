/* Only a complete panel repaint supersedes pending line masks. A slot
 * waiting for that repaint will read the newest raster on its next use. */
static bool sel_add(struct sel_damage *d,struct sel_rect r) {
    if(!d || !r.w || !r.h || r.x>=2560 || r.y>=1600)return false;
    if(r.w>2560-r.x)r.w=2560-r.x;
    if(r.h>1600-r.y)r.h=1600-r.y;
    if(r.w==2560 && r.h==1600) {
        for(unsigned slot=0;slot<2;slot++) {
            if(d->full[slot])continue;
            /* Clear only superseded masks. Empty slots need no 32 KiB sweep. */
            for(unsigned row=0;row<200;row++) {
                uint32_t bits=d->tiles.bits[slot][row];
                if(bits>>20)return false;
                for(;bits;bits&=bits-1)d->lines[slot][row*20+__builtin_ctz(bits)]=0;
            }
            d->full[slot]=true;
        }
    }
    if(!bdw_damage_add(&d->tiles,BDW_PANEL_PRO121,r.x,r.y,r.w,r.h))return false;
    if(d->full[0] && d->full[1])return true;

    /* Each tile has eight rows of eight cache lines. Repeat the clipped
     * horizontal byte across rows, then intersect it with the row span. */
    unsigned x0=r.x/128,x1=(r.x+r.w-1)/128,y0=r.y/8,y1=(r.y+r.h-1)/8;
    unsigned left=r.x%128/16,right=(r.x+r.w-1)%128/16;
    for(unsigned y=y0;y<=y1;y++) {
        unsigned top=y==y0?r.y%8:0,bottom=y==y1?(r.y+r.h-1)%8:7;
        uint64_t rows=(UINT64_MAX<<(8*top)) & (UINT64_MAX>>(8*(7-bottom)));
        for(unsigned x=x0;x<=x1;x++) {
            unsigned lo=x==x0?left:0,hi=x==x1?right:7;
            uint64_t cols=((2u<<hi)-1)&~((1u<<lo)-1);
            uint64_t mask=rows & (cols*0x0101010101010101ull);
            unsigned tile=y*20+x;
            for(unsigned slot=0;slot<2;slot++)
                if(!d->full[slot])d->lines[slot][tile]|=mask;
        }
    }
    return true;
}
