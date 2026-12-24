/* Q35-only simulated consumer. No implicit propagation of CPU stores.
 * Start from the last independently checked full-image generation. */
static unsigned select_cut,select_seen;
#ifdef SRVROS_PRO121_DAMAGE
/* Both orders start with a full catch-up on slot 1. */
enum { MODEL_LINE_START=0 };
#elif defined(SRVROS_PRO121_BALANCED)
/* Inject faults during the first reversed pair after warm-up. */
enum { MODEL_LINE_START=18 };
#else
enum { MODEL_LINE_START=9 };
#endif
static uint32_t visible_pair[2][4160*1024];
static uint64_t offered[4000];
static bool skipped;
static void select_model_line(unsigned step,unsigned band,unsigned word) {
    assert(select_seen==step && band<3 && !(word%16));
    unsigned i=band*1400*1024+word;
    assert(i<4096000);
    uint64_t bit=1ull<<(i%1024/16);
    assert(!(offered[i/1024]&bit));
    if(!skipped && ((select_cut==1 && step==MODEL_LINE_START+0) || (select_cut==2 && step==MODEL_LINE_START+1 && band==2) ||
       (select_cut==3 && step==MODEL_LINE_START+2 && band==1 &&
#ifdef SRVROS_PRO121_SHAPES
        /* Skip a changed line inside the window even on the tile path. */
        (i/1024)%20==1 &&
#endif
        i%1024/128>=3))) {
        skipped=true;
        return;
    }
    offered[i/1024]|=bit;
}

static bool select_model_barrier(unsigned step,unsigned slot,volatile uint32_t *const p[3]) {
    assert(step==select_seen && slot<2);
    if(!step)for(unsigned s=0;s<2;s++)for(unsigned i=0;i<4096000;i++) {
        unsigned y=i/20480*8+(i/128)%8,x=i/1024%20*128+i%128;
        visible_pair[s][i]=(s*4096000+2560*y+x)*0x9e3779b1u+0x51a8b7c3u;
    }
    for(unsigned i=0;i<4000;i++) {
        uint64_t bits=offered[i];
        offered[i]=0;
        if(select_cut==4 && step==MODEL_LINE_START+3)continue;
        for(;bits;bits&=bits-1) {
            unsigned first=i*1024+16*__builtin_ctzll(bits);
            for(unsigned j=first;j<first+16;j++)
                visible_pair[slot][j]=p[j/(1400*1024)][j%(1400*1024)];
        }
    }
    for(unsigned i=0;i<4160*1024;i++)
        if(visible_pair[slot][i]!=p[i/(1400*1024)][i%(1400*1024)])return false;
    if(select_cut==5 && step==MODEL_LINE_START+4)p[0][1]^=1;
    if(select_cut==6 && step==MODEL_LINE_START+5)p[2][1360*1024-1]=1;
    if(select_cut==7 && step==MODEL_LINE_START+6)p[0][0]^=1;
    ++select_seen;
    return true;
}
