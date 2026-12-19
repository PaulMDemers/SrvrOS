#ifndef SRVROS_INTEL_BDW_SURFACE_H
#define SRVROS_INTEL_BDW_SURFACE_H

#include <stdbool.h>
#include <stdint.h>
#include <srvros/ram_copy.h>

/* CPU-side geometry only. The display owner selects an already verified
 * panel and keeps all aliases, reader exclusions and visibility guarantees
 * live through the last flush. No PCI discovery or mapping authority here. */
enum bdw_panel { BDW_PANEL_AIR71=1, BDW_PANEL_AIR72, BDW_PANEL_PRO121 };
enum { BDW_MAX_BANDS=3, BDW_MAX_TILE_ROWS=200, BDW_FETCH_TAIL=128 };
struct bdw_surface_plan {
    unsigned width,height,columns,rows,band_rows,bands,pages;
};

static inline struct bdw_surface_plan bdw_surface_plan(enum bdw_panel panel)
{
    /* Tile rows per allocation. The Pro's last band also holds 32 pages
     * of alignment padding after the 128-page translation tail. */
    switch (panel) {
    case BDW_PANEL_AIR71: return (struct bdw_surface_plan){1366,768,11,96,96,1,1184};
    case BDW_PANEL_AIR72: return (struct bdw_surface_plan){1440,900,12,113,113,1,1484};
    case BDW_PANEL_PRO121: return (struct bdw_surface_plan){2560,1600,20,200,70,3,4160};
    default: return (struct bdw_surface_plan){0};
    }
}

struct bdw_band { uint32_t *words; unsigned pages; };
struct bdw_damage { uint32_t bits[2][BDW_MAX_TILE_ROWS]; };

static inline unsigned bdw_band_pages(enum bdw_panel panel,unsigned i)
{
    struct bdw_surface_plan p=bdw_surface_plan(panel);
    if (i>=p.bands) return 0;
    unsigned full=p.columns*p.band_rows;
    return i+1==p.bands ? p.pages-i*full : full;
}

/* Keep damage on both slots until each one has been refreshed separately. */
static inline bool bdw_damage_add(struct bdw_damage *d,enum bdw_panel panel,
                                  unsigned x,unsigned y,unsigned w,unsigned h)
{
    struct bdw_surface_plan p=bdw_surface_plan(panel);
    if (!d || !w || !h || x>=p.width || y>=p.height) return false;
    if (w>p.width-x) w=p.width-x;
    if (h>p.height-y) h=p.height-y;
    unsigned first=x/128,last=(x+w-1)/128;
    uint32_t bits=((2u<<last)-1)&~((1u<<first)-1);
    for (unsigned row=y/8;row<=(y+h-1)/8;row++) {
        d->bits[0][row]|=bits;
        d->bits[1][row]|=bits;
    }
    return true;
}

/* Ordinary, non-overlapping RAM. Padding was initialized by the owner.
 * Copy only visible pixels. On failure the inactive image is partial and
 * must not be presented. The caller retains both surfaces on loss of proof. */
static inline bool bdw_surface_update(enum bdw_panel panel,struct bdw_damage *d,
    unsigned back,const struct bdw_band *bands,unsigned count,
    const uint32_t *pixels,uint64_t bytes,bool (*held)(void),void (*flush)(uint32_t *),
    uint64_t *tiles)
{
    struct bdw_surface_plan p=bdw_surface_plan(panel);
    if (!p.width || !d || back>1 || !bands || count!=p.bands || !pixels ||
        bytes!=(uint64_t)p.width*p.height*4 || (uintptr_t)pixels>UINTPTR_MAX-bytes ||
        !held || !flush || !tiles) return false;
    struct bdw_band target[BDW_MAX_BANDS];
    for (unsigned i=0;i<count;i++) {
        target[i]=bands[i];
        uintptr_t base=(uintptr_t)target[i].words,src=(uintptr_t)pixels;
        if (!base || (base&3) || target[i].pages!=bdw_band_pages(panel,i)) return false;
        uintptr_t size=target[i].pages*4096u;
        if (base>UINTPTR_MAX-size || (src<base+size && base<src+bytes)) return false;
        for (unsigned j=0;j<i;j++) {
            uintptr_t other=(uintptr_t)target[j].words;
            if (base<other+target[j].pages*4096u && other<base+size) return false;
        }
    }
    for (unsigned row=0;row<p.rows;row++) {
        uint32_t bits=d->bits[back][row];
        if (!bits) continue;
        if ((bits>>p.columns) || !held()) return false;
        uint32_t *line=target[row/p.band_rows].words+1024*(row%p.band_rows)*p.columns;
        for (unsigned col=0;col<p.columns;col++) if (bits&(1u<<col)) {
            uint32_t *tile=line+1024*col;
            unsigned width=col+1==p.columns ? p.width-col*128 : 128;
            for (unsigned y=0;y<8 && row*8+y<p.height;y++)
                ram_copy(tile+y*128,pixels+(row*8+y)*p.width+col*128,width*4);
            flush(tile);
            ++*tiles;
        }
        d->bits[back][row]=0;
    }
    return true;
}
#endif
