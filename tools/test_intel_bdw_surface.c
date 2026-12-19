#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <srvros/intel_bdw_surface.h>

static unsigned checks,flushes,refuse;
static bool held(void) { return ++checks!=refuse; }
static void flush(uint32_t *tile) { assert(tile); ++flushes; }

static void exercise(enum bdw_panel panel,unsigned w,unsigned h,unsigned pitch,
                     unsigned pages,unsigned bands)
{
    struct bdw_surface_plan p=bdw_surface_plan(panel);
    assert(p.width==w && p.height==h && p.columns*512==pitch && p.rows==(h+7)/8);
    assert(p.bands==bands && p.pages==pages && p.rows*p.columns+128<=pages);
    assert(bdw_band_pages(panel,bands)==0);
    struct bdw_band dst[3]={0};
    unsigned total=0;
    for (unsigned i=0;i<bands;i++) {
        unsigned n=bdw_band_pages(panel,i);
        assert(n==(bands==1?pages:i==2?1360u:1400u));
        dst[i]=(struct bdw_band){calloc(n,4096),n};
        assert(dst[i].words);
        total+=n;
    }
    assert(total==pages);
    unsigned bytes=w*h*4;
    uint32_t *src=malloc(bytes);
    assert(src);
    for (unsigned i=0;i<w*h;i++) src[i]=i+1;
    struct bdw_damage d={0};
    uint64_t tiles=0;
    checks=flushes=refuse=0;
    assert(!bdw_damage_add(&d,panel,w,0,1,1) && !bdw_damage_add(&d,panel,0,h,1,1));
    assert(!bdw_damage_add(&d,panel,0,0,0,1));
    assert(bdw_damage_add(&d,panel,0,0,UINT32_MAX,UINT32_MAX));
    assert(!bdw_surface_update(panel,&d,2,dst,bands,src,bytes,held,flush,&tiles));
    assert(!bdw_surface_update(panel,&d,1,dst,bands-1,src,bytes,held,flush,&tiles));
    assert(!bdw_surface_update(panel,&d,1,dst,bands,src,bytes-1,held,flush,&tiles));
    assert(!bdw_surface_update(panel,&d,1,dst,bands,dst[0].words,bytes,held,flush,&tiles));
    dst[bands-1].pages--;
    assert(!bdw_surface_update(panel,&d,1,dst,bands,src,bytes,held,flush,&tiles));
    dst[bands-1].pages++;
    if (bands==3) {
        uint32_t *save=dst[1].words;
        dst[1].words=dst[0].words+1024;
        assert(!bdw_surface_update(panel,&d,1,dst,bands,src,bytes,held,flush,&tiles));
        dst[1].words=save;
    }
    assert(!checks && !flushes && !tiles);
    refuse=2;
    assert(!bdw_surface_update(panel,&d,1,dst,bands,src,bytes,held,flush,&tiles));
    assert(tiles==p.columns && checks==2 && d.bits[1][1] && d.bits[0][0]);
    /* A fresh full refresh is required after the simulated refusal. */
    assert(bdw_damage_add(&d,panel,0,0,w,h));
    checks=flushes=refuse=0;
    tiles=0;
    assert(bdw_surface_update(panel,&d,1,dst,bands,src,bytes,held,flush,&tiles));
    assert(tiles==p.rows*p.columns && flushes==tiles && checks==p.rows);
    /* Decode in physical order, including partial columns, bottom and tail. */
    unsigned page=0;
    for (unsigned i=0;i<bands;i++)
        for (unsigned j=0;j<dst[i].pages;j++,page++)
            for (unsigned k=0;k<1024;k++) {
                unsigned x=page%(pitch/512)*128+k%128,y=page/(pitch/512)*8+k/128;
                assert(dst[i].words[j*1024+k]==(x<w && y<h ? y*w+x+1 : 0));
            }
    assert(d.bits[0][p.rows-1]==(1u<<p.columns)-1 && !d.bits[1][p.rows-1]);
    src[w*h-1]=0xdeadbeef;
    assert(bdw_damage_add(&d,panel,w-1,h-1,UINT32_MAX,UINT32_MAX));
    assert(d.bits[1][p.rows-1]==(1u<<(p.columns-1)));
    tiles=0;
    assert(bdw_surface_update(panel,&d,1,dst,bands,src,bytes,held,flush,&tiles));
    assert(tiles==1);
    unsigned last=(p.rows-1)%p.band_rows*p.columns+p.columns-1;
    assert(dst[bands-1].words[last*1024+(h-1)%8*128+(w-1)%128]==0xdeadbeef);
    if (panel==BDW_PANEL_PRO121) {
        for (unsigned y=560;y<=1120;y+=560) {
            assert(bdw_damage_add(&d,panel,2047,y-1,2,2));
            assert(d.bits[1][y/8-1]==0x18000 && d.bits[1][y/8]==0x18000);
        }
        assert(bdw_surface_update(panel,&d,1,dst,bands,src,bytes,held,flush,&tiles));
        assert(tiles==9);
    }
    for (unsigned i=0;i<bands;i++) free(dst[i].words);
    free(src);
}


/* Alternate two physically independent images. A change made while a slot
 * was on screen must still be present when that slot is used again. */
static void rotate_pro(void)
{
    const unsigned width=2560,height=1600,bytes=width*height*4;
    const unsigned starts[]={0,560,1120},pages[]={1400,1400,1360};
    const unsigned damage[][4]={
        {0,0,2560,1600}, {2559,1599,1,1}, {2047,559,3,3},
        {2303,1119,129,9}, {121,6,30,13}, {0,0,1,1}
    };
    struct bdw_damage d={0};
    struct bdw_band image[2][3];
    uint32_t *src=calloc(1,bytes);
    assert(src);
    for (unsigned b=0;b<2;b++) for (unsigned i=0;i<3;i++) {
        image[b][i]=(struct bdw_band){calloc(pages[i],4096),pages[i]};
        assert(image[b][i].words);
    }
    uint64_t tiles=0;
    refuse=0;
    for (unsigned frame=0;frame<sizeof(damage)/sizeof(damage[0]);frame++) {
        unsigned back=frame%2;
        const unsigned *r=damage[frame];
        for (unsigned y=r[1];y<r[1]+r[3];y++)
            for (unsigned x=r[0];x<r[0]+r[2];x++) src[y*width+x]=frame+1;
        assert(bdw_damage_add(&d,BDW_PANEL_PRO121,r[0],r[1],r[2],r[3]));
        assert(bdw_surface_update(BDW_PANEL_PRO121,&d,back,image[back],3,
                                  src,bytes,held,flush,&tiles));
        for (unsigned y=0;y<height;y++) {
            unsigned band=y/560;
            for (unsigned x=0;x<width;x+=128) {
                unsigned tile=(y-starts[band])/8*20+x/128;
                const uint32_t *line=image[back][band].words+tile*1024+(y%8)*128;
                assert(!memcmp(line,src+y*width+x,512));
            }
        }
        uint64_t before=tiles;
        assert(bdw_surface_update(BDW_PANEL_PRO121,&d,back,image[back],3,
                                  src,bytes,held,flush,&tiles) && tiles==before);
    }
    for (unsigned b=0;b<2;b++) for (unsigned i=0;i<3;i++) free(image[b][i].words);
    free(src);
}

int main(void)
{
    struct bdw_damage d={0};
    assert(!bdw_damage_add(&d,0,0,0,1,1) && !bdw_band_pages(0,0));
    exercise(BDW_PANEL_AIR71,1366,768,5632,1184,1);
    exercise(BDW_PANEL_AIR72,1440,900,6144,1484,1);
    exercise(BDW_PANEL_PRO121,2560,1600,10240,4160,3);
    rotate_pro();
    puts("Broadwell surfaces PASS all pixels, two-slot damage, band boundaries and refusal");
}
