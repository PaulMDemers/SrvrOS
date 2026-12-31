/* Air7,2 storage pilot only. Recover one integrated controller. Do not
 * enable downstream traffic or grant a peer DMA during resource repair. */
#include "air72_wake.h"
#include <srvros/intel_ggtt_window.h>
enum { AIR_USB_INDEX=3, AIR_USB_BAR=0xc1600004u, AIR_ROOT_COUNT=16 };

static bool air_usb_d0(const struct pci_device *p) {
    if (!(pci_read_config16(p,6)&0x10)) return false;
    uint64_t seen=0;
    for (unsigned off=pci_read_config8(p,0x34); off; ) {
        if (off<0x40 || (off&3) || (seen&(1ull<<(off/4)))) return false;
        seen|=1ull<<(off/4);
        uint32_t cap=pci_read_config32(p,off);
        if ((cap&255)==1) {
            unsigned version=(cap>>16)&7;
            return off<=0xf8 && version && version<=3 && !(pci_read_config16(p,off+4)&3);
        }
        off=(cap>>8)&255;
    }
    return false;
}

static bool air_usb_identity(const struct pci_device *p) {
    if (!p || p->bus || p->device!=20 || p->function || p->vendor_id!=0x8086 ||
        p->device_id!=0x9cb1 || p->bar[0]!=AIR_USB_BAR || p->bar[1] ||
        pci_read_config32(p,0)!=0x9cb18086 || pci_read_config32(p,8)!=0x0c033003 ||
        pci_read_config8(p,0xe) || pci_read_config32(p,0x2c)!=0x72708086 || !air_usb_d0(p))
        return false;
    for (unsigned i=2; i<6; ++i)
        if (p->bar[i] || pci_read_config32(p,0x10+4*i)) return false;
    return true;
}

/* The reference Air's root resource inventory. These are lengths,
 * never addresses to program. No live BAR sizing or downstream writes.
 * USB has a separate identity and command gate. */
struct air_root_resource {
    uint8_t devfn;
    uint16_t id;
    uint32_t class_rev;
    uint32_t bytes;
    uint8_t flags;
};
static const struct air_root_resource air_root[AIR_ROOT_COUNT]={
    {0x00,0x1604,0x06000009,0,0},
    {0x10,0x1626,0x03000009,0x1000000,4}, /* also aperture and I/O */
    {0x18,0x160c,0x04030009,0x4000,4},
    {0xa0,0x9cb1,0x0c033003,0x10000,4},
    {0xa8,0x9ce0,0x08010203,0x1000,0},
    {0xac,0x9ce6,0x0c800003,0x1000,0},
    {0xb0,0x9cba,0x07800003,0x20,4},
    {0xd8,0x9ca0,0x04030003,0x4000,4},
    {0xe0,0x9c90,0x060400e3,0,0},
    {0xe1,0x9c92,0x060400e3,0,0},
    {0xe2,0x9c94,0x060400e3,0,0},
    {0xe4,0x9c98,0x060400e3,0,0},
    {0xe5,0x9c9a,0x060400e3,0,0},
    {0xf8,0x9cc3,0x06010003,0,0},
    {0xfb,0x9ca2,0x0c050003,0x100,4}, /* also I/O */
    {0xfe,0x9ca4,0x11800003,0x1000,4}
};

static bool air_usb_overlap(uint64_t base, uint64_t limit) {
    uint64_t usb=AIR_USB_BAR & ~0xfull;
    return base<=limit && base<usb+0x10000 && limit>=usb;
}

static unsigned air_endpoint_range(uint32_t lo,uint32_t hi,uint32_t bytes,unsigned flags) {
    if (!bytes) return (lo || hi) ? AIR_ROOT_IDENTITY : 0;
    if ((lo&(bytes-1))!=flags || hi>=128 || (hi && !(flags&4))) return AIR_ROOT_IDENTITY;
    uint64_t base=((uint64_t)hi<<32)|(lo&~15u);
    return air_usb_overlap(base,base+bytes-1) ? AIR_ROOT_ENDPOINT : 0;
}

static unsigned air_endpoint_window(const struct air_root_resource *r,const uint32_t *bar,uint8_t msac) {
    unsigned result=air_endpoint_range(bar[0],bar[1],r->bytes,r->flags);
    if (result) return result;
    bool graphics=r->id==0x1626;
    /* I/O space is disjoint, but do not accept a new memory BAR here. */
    if (graphics || r->id==0x9ca2) {
        if ((bar[4]&(graphics ? 63u : 31u))!=1 || bar[4]>>16) return AIR_ROOT_IDENTITY;
    } else if (bar[4]) return AIR_ROOT_IDENTITY;
    if (bar[5]) return AIR_ROOT_IDENTITY;
    if (!graphics) return (bar[2] || bar[3]) ? AIR_ROOT_IDENTITY : 0;
    uint64_t base,bytes;
    if (!intel_ggtt_aperture(msac,((uint64_t)bar[3]<<32)|bar[2],&base,&bytes))
        return AIR_ROOT_IDENTITY;
    return air_usb_overlap(base,base+bytes-1) ? AIR_ROOT_ENDPOINT : 0;
}

/* A disabled 64-bit prefetch window can have a base of
 * 0xfffffffffff00000 and a limit of 0x00000000000fffff. All ones
 * are only data at 0x28 in this complete, closed encoding. */
static bool air_prefetch_words(uint32_t low,uint32_t base_hi,uint32_t limit_hi) {
    if (low==UINT32_MAX || limit_hi==UINT32_MAX) return false;
    return base_hi!=UINT32_MAX || (low==0x0001fff1 && !limit_hi);
}

/* Type 1 memory limits include the last MiB. Base above limit means
 * the window is disabled. Decode both halves of 64-bit prefetch ranges. */
static bool air_bridge_clear(uint32_t memory,uint32_t pref,uint32_t high_base,uint32_t high_limit) {
    if ((memory&0x000f000f) || !air_prefetch_words(pref,high_base,high_limit)) return false;
    uint64_t base=(uint64_t)(memory&0xfff0)<<16;
    uint64_t limit=(memory&0xfff00000u)|0xfffffu;
    if (air_usb_overlap(base,limit)) return false;
    unsigned type=pref&0x000f000f;
    if (type!=0x00010001 && (type || high_base || high_limit)) return false;
    base=((uint64_t)high_base<<32)|((uint64_t)(pref&0xfff0)<<16);
    limit=((uint64_t)high_limit<<32)|(pref&0xfff00000u)|0xfffffu;
    return !air_usb_overlap(base,limit);
}

static unsigned air_root_window(const struct pci_device *p,const struct air_root_resource *r) {
    bool bridge=(r->class_rev>>16)==0x0604;
    if (!p || p->bus || p->device!=r->devfn>>3 || p->function!=(r->devfn&7) ||
        p->vendor_id!=0x8086 || p->device_id!=r->id || (p->header_type&127)!=(unsigned)bridge ||
        pci_read_config32(p,0)!=((uint32_t)r->id<<16|0x8086) ||
        pci_read_config32(p,8)!=r->class_rev || pci_read_config8(p,0xe)!=p->header_type)
        return AIR_ROOT_IDENTITY;
    uint16_t command=pci_read_config16(p,4);
    if (command==UINT16_MAX) return AIR_ROOT_IDENTITY;
    if (!(command&2)) return pci_read_config16(p,4)==command ? 0 : AIR_ROOT_IDENTITY;

    /* Reject enabled expansion ROMs and any torn resource snapshot.
     * The bridge bus and I/O registers can include volatile status. */
    unsigned rom=bridge ? 0x38 : 0x30;
    if (pci_read_config32(p,rom)&1) return AIR_ROOT_IDENTITY;
    uint8_t msac=r->id==0x1626 ? pci_read_config8(p,0x62) : 0;
    if (msac==UINT8_MAX) return AIR_ROOT_IDENTITY;
    uint32_t word[6];
    for (unsigned i=0;i<6;i++) {
        unsigned offset=0x10+4*i+(bridge && i>=2 ? 8 : 0);
        word[i]=pci_read_config32(p,offset);
    }
    for (unsigned i=0;i<6;i++) {
        unsigned offset=0x10+4*i+(bridge && i>=2 ? 8 : 0);
        if (word[i]!=pci_read_config32(p,offset)) return AIR_ROOT_IDENTITY;
    }
    if (pci_read_config16(p,4)!=command || (pci_read_config32(p,rom)&1)) return AIR_ROOT_IDENTITY;
    if (r->id==0x1626 && pci_read_config8(p,0x62)!=msac) return AIR_ROOT_IDENTITY;
    if (!bridge) return air_endpoint_window(r,word,msac);
    if (word[0] || word[1]) return AIR_ROOT_IDENTITY;
    return air_bridge_clear(word[2],word[3],word[4],word[5]) ? 0 : AIR_ROOT_BRIDGE;
}

static unsigned air_usb_window(const struct air_routes *s) {
    if (!s->captured || s->command[AIR_USB_INDEX]!=2 || pci_device_count()!=AIR_FUNCTIONS)
        return AIR_ROOT_IDENTITY;
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        if (i==AIR_USB_INDEX) continue;
        unsigned result=air_root_window(pci_device_at(i),air_root+i);
        if (result) return result;
    }
    return 0;
}

static uint64_t air_usb_bar(const struct pci_device *p) {
    uint32_t low=pci_read_config32(p,0x10);
    return ((uint64_t)pci_read_config32(p,0x14)<<32)|low;
}

static bool air_usb_selected(const struct pci_device *p, uint16_t command, uint64_t bar) {
    return air_usb_identity(p) && pci_read_config16(p,4)==command && air_usb_bar(p)==bar;
}

/* The saved low word and the zero upper word are the only targets.
 * Never read MMIO through an inherited mapping. The 64-bit BAR cannot
 * be updated atomically. Check both halves and the fence after each
 * write, leaving the controller disabled on a partial assignment. */
static bool air_usb_assign(const struct pci_device *p, uint16_t command, uint64_t bar) {
    if ((command&7) || !air_usb_selected(p,command,bar)) return false;
    if (bar>>32) {
        pci_write_config32(p,0x14,0);
        bar=(uint32_t)bar;
        if (!air_usb_selected(p,command,bar)) return false;
    }
    if (bar!=AIR_USB_BAR) {
        pci_write_config32(p,0x10,AIR_USB_BAR);
        if (!air_usb_selected(p,command,AIR_USB_BAR)) return false;
    }
    return true;
}

/* Capture a stable, root-only image. Type 1 offsets 0x18..0x30 are
 * the seven route words in air_routes. Never sample secondary status
 * as a resource, or replay the W1C high half of 0x1c. */
enum { AIR_FIRST_BRIDGE=8, AIR_ROOT_BRIDGES=5, AIR_ENDPOINT=1, AIR_BRIDGE=2 };
struct air_root_image {
    uint32_t word[9];
    uint16_t command;
};

static bool air_root_bridge(unsigned i) {
    return i>=AIR_FIRST_BRIDGE && i<AIR_FIRST_BRIDGE+AIR_ROOT_BRIDGES;
}

/* Retain the first firmware image before the two fence passes mutate it.
 * It is diagnostic only. Never derive permissions or writes from it. */
static struct {
    struct air_root_image image[AIR_ROOT_COUNT];
    uint16_t parked[AIR_ROOT_COUNT];
    bool ready;
} air_first_root;

static bool air_root_target_index(unsigned i) {
    return i<AIR_ROOT_COUNT && i!=AIR_USB_INDEX && (air_root[i].bytes || air_root_bridge(i));
}

/* Only two firmware assignments from the reference Air are eligible
 * for a repeat withdrawal. The mask is published after the first
 * complete repair, independently of the diagnostic image. */
enum { AIR_MEI=6, AIR_SMBUS=14 };
static uint32_t air_verified_withdrawals,air_repeated_withdrawals;

static bool air_withdrawal_image(const struct air_routes *s,unsigned i,
                                 const struct air_root_image *live) {
    if (i!=AIR_MEI && i!=AIR_SMBUS) return false;
    const struct pci_device *p=pci_device_at(i);
    bool mei=i==AIR_MEI;
    /* air_root_image_check has already verified BDF, vendor, device,
     * class, revision and live header twice. Check the cached BARs too. */
    if (!p || p->header_type!=(mei?0x80:0) ||
        s->command[i]!=(s->retained?0:(mei?6:3)) ||
        live->command!=(mei?6:1) ||
        p->bar[0]!=(mei?0xc161b104u:0xc161b004u) ||
        live->word[0]!=(mei?0xfed1b004u:4u)) return false;
    for (unsigned k=1;k<6;k++) {
        uint32_t expected=(!mei && k==4)?0xefa1:0;
        if (p->bar[k]!=expected || live->word[k]!=expected) return false;
    }
    return true;
}

static unsigned air_access_signal(unsigned i,unsigned added,const struct air_root_image *live) {
    if (!air_first_root.ready || !air_root_target_index(i) || !added || added>7)
        return AIR_ROOT_NEW_ACCESS;
    const struct air_root_image *first=&air_first_root.image[i];
    bool same=live->command==first->command;
    for (unsigned k=0;k<(air_root_bridge(i)?9u:6u);k++)
        if (live->word[k]!=first->word[k]) same=false;
    /* First group 5 or 6 cannot be a legacy pair. Three nonzero
     * base-five counts carry the index and newly gained low bits. */
    unsigned value=7*i+added-1;
    return (same?5000u:6000u)+100*(1+value/25)+10*(1+value/5%5)+1+value%5;
}

/* Check a complete sample, including the other half of a possible
 * all-ones upper base. Return the offending config offset, or zero. */
static unsigned air_window_error(const uint32_t *w) {
    for (unsigned k=0;k<7;k++) {
        if (k==4 && air_prefetch_words(w[3],w[4],w[5])) continue;
        if (w[k]==UINT32_MAX || (k==1 && w[k]==UINT16_MAX)) return 0x18+4*k;
    }
    return 0;
}

static bool air_bridge_identity(const struct pci_device *p,unsigned i) {
    return p && air_root_bridge(i) && !p->bus && p->device==28 &&
        p->function==(air_root[i].devfn&7) && p->vendor_id==0x8086 &&
        p->device_id==air_root[i].id && (p->header_type&127)==1 &&
        pci_read_config32(p,0)==((uint32_t)air_root[i].id<<16|0x8086) &&
        pci_read_config32(p,8)==air_root[i].class_rev && pci_read_config8(p,0xe)==p->header_type;
}

static uint32_t air_saved_word(const struct air_routes *s,unsigned i,unsigned k) {
    if (air_root_bridge(i) && k>=2) return s->window[i-AIR_FIRST_BRIDGE][k-2];
    return pci_device_at(i)->bar[k];
}

static bool air_root_image_check(const struct air_routes *s,struct air_root_image *image,
                                 uint16_t usb_command,bool capture) {
    if (air_usb_window(s)) return false;
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        if (i==AIR_USB_INDEX) continue;
        const struct pci_device *p=pci_device_at(i);
        if (!p || (p->header_type&127)!=(unsigned)air_root_bridge(i)) return false;
        uint16_t command=pci_read_config16(p,4);
        if (command==UINT16_MAX || (!capture && command!=image[i].command)) return false;
        if (capture) image[i].command=command;
        for (unsigned k=0;k<(air_root_bridge(i)?9u:6u);k++) {
            uint32_t value=pci_read_config32(p,0x10+4*k);
            if (air_root_bridge(i) && k==3) value&=0xffff;
            if (value==UINT32_MAX && !(air_root_bridge(i) && k==6)) return false;
            if (!capture && value!=image[i].word[k]) return false;
            if (capture) image[i].word[k]=value;
        }
        if (air_root_bridge(i) && (air_window_error(image[i].word+2) ||
            !air_bridge_identity(p,i))) return false;
        if (pci_read_config16(p,4)!=command) return false;
    }
    return air_usb_selected(pci_device_at(AIR_USB_INDEX),usb_command,AIR_USB_BAR);
}

/* Only bytes 0x18..0x1a select buses. Preserve the live secondary
 * latency timer at 0x1b on both the withdrawal and the assignment. */
enum { AIR_BUS_MASK=0x00ffffffu };
static bool air_bus_ranges(const uint32_t *routes,bool saved) {
    for (unsigned i=0;i<AIR_ROOT_BRIDGES;i++) {
        uint32_t route=routes[i]&AIR_BUS_MASK;
        if (!route) continue; /* Empty root ports need no bus number. */
        unsigned first=(route>>8)&255,last=route>>16;
        if ((route&255) || !first || first>last) return false;
        for (unsigned j=0;j<i;j++) {
            unsigned lo=(routes[j]>>8)&255,hi=(routes[j]>>16)&255;
            if (first<=hi && last>=lo) return false;
        }
    }
    if (saved) {
        /* Use the cached enumeration only. Never walk the downstream
         * configuration space while routes may have changed. */
        for (unsigned i=AIR_ROOT_COUNT;i<AIR_FUNCTIONS;i++) {
            const struct pci_device *p=pci_device_at(i);
            if (!p || !p->bus) return false;
            bool covered=false;
            for (unsigned j=0;j<AIR_ROOT_BRIDGES;j++)
                if (p->bus>=((routes[j]>>8)&255) && p->bus<=((routes[j]>>16)&255)) covered=true;
            if (!covered) return false;
        }
    }
    return true;
}

/* Preserve parity, SERR and INTx policy. No I/O or memory decoding,
 * mastering, special cycles or unknown command bits are permitted. */
static bool air_bridge_disabled(uint16_t command) {
    return !(command&~0x540u);
}

static unsigned air_bus_plan(const struct air_routes *s,const struct air_root_image *image,
                             unsigned *targets) {
    uint32_t saved[AIR_ROOT_BRIDGES],live[AIR_ROOT_BRIDGES];
    *targets=0;
    for (unsigned n=0;n<AIR_ROOT_BRIDGES;n++) {
        saved[n]=s->window[n][0]&AIR_BUS_MASK;
        live[n]=image[n+AIR_FIRST_BRIDGE].word[2]&AIR_BUS_MASK;
    }
    if (!air_bus_ranges(saved,true) || !air_bus_ranges(live,false)) return AIR_ROOT_BUS;
    for (unsigned n=0;n<AIR_ROOT_BRIDGES;n++) {
        if (saved[n]==live[n]) continue;
        unsigned i=n+AIR_FIRST_BRIDGE;
        if (!air_bridge_disabled(image[i].command)) return AIR_ROOT_COMMAND;
        if (image[i].word[0] || image[i].word[1] ||
            pci_device_at(i)->bar[0] || pci_device_at(i)->bar[1]) return AIR_ROOT_BUS;
        *targets|=1u<<i;
    }
    return 0;
}

/* Restore a previously assigned address even if firmware placed a
 * temporary address here. Validate both layouts. A cleared graphics
 * aperture still has its type bits but cannot be used as a live range. */
static bool air_endpoint_target(unsigned i,const struct air_root_image *live) {
    const struct pci_device *p=pci_device_at(i);
    const struct air_root_resource *r=air_root+i;
    if (!r->bytes || air_endpoint_window(r,p->bar,1) || p->bar[1] ||
        !(p->bar[0]&~15u)) return false;
    uint32_t bar[6];
    for (unsigned k=0;k<6;k++) bar[k]=live->word[k];
    if (r->id==0x1626) {
        if (p->bar[3] || (pci_read_config8(p,0x62)&31)!=1) return false;
        if (bar[2]==12 && !bar[3]) bar[2]=p->bar[2];
    }
    return !air_endpoint_window(r,bar,1);
}

/* Type 1 address registers at 0x1c..0x30. The two type nibbles
 * must agree. Upper halves have meaning only at the wider setting.
 * Allow an empty 32-bit reset image before replaying the saved 64-bit
 * prefetch register. Do not access upper halves as writable until the
 * low register reads back with both 64-bit type bits set. */
static bool air_io_layout(uint32_t low,uint32_t high) {
    unsigned type=low&0x0f0f;
    return low<=0xffff && (type==0x0101 || (!type && !high));
}

static unsigned air_bridge_target(const struct air_routes *s,unsigned i,const struct air_root_image *live) {
    const uint32_t *w=s->window[i-AIR_FIRST_BRIDGE],*v=live->word;
    if (v[0] || v[1] || pci_device_at(i)->bar[0] || pci_device_at(i)->bar[1]) return AIR_ROOT_BUS;
    if (!air_io_layout(w[1],w[6]) || !air_io_layout(v[3],v[8]) ||
        ((v[3]^w[1])&0x0f0f) || ((v[4]|w[2])&0x000f000f)) return AIR_BRIDGE_HELD;
    if (air_window_error(w) || !air_bridge_clear(w[2],w[3],w[4],w[5])) return AIR_PREF_HELD;
    unsigned type=v[5]&0x000f000f;
    if (type!=0x00010001 && (type || v[6] || v[7])) return AIR_PREF_HELD;
    if (type!=(w[3]&0x000f000f) && (type || (v[5] && v[5]!=0xfff0))) return AIR_PREF_HELD;
    return 0;
}

/* Only withdraw permissions. Stop after any failed readback. Never
 * reuse a DMA page or treat a cleared master bit as a posted write
 * drain. The only next owner is the full platform reset. */
static bool air_root_fence(const struct air_routes *s,struct air_root_image *image,
                           uint16_t usb_command,unsigned i,uint16_t mask) {
    uint16_t before=image[i].command;
    if (!(before&mask)) return true;
    const struct pci_device *p=pci_device_at(i);
    if (!p || i==AIR_USB_INDEX || (mask!=4 && mask!=3) || (mask==3 && (before&4)) ||
        !air_root_image_check(s,image,usb_command,false) || pci_read_config16(p,4)!=before) return false;
    image[i].command=before&~mask;
    pci_write_config16(p,4,image[i].command);
    return air_root_image_check(s,image,usb_command,false);
}

/* Each transaction has an exact before and after image. Never replay
 * a command register, acknowledge adjacent status or continue on drift. */
static bool air_root_write(const struct air_routes *s,struct air_root_image *image,
                           uint16_t usb_command,unsigned i,unsigned k,uint32_t value) {
    /* Intel bridges can need the full prefetch triplet rewritten on
     * S3 even when some of its words already read back correctly. */
    bool prefetch=air_root_bridge(i) && k>=5 && k<=7;
    if (!prefetch && image[i].word[k]==value) return true;
    const struct pci_device *p=pci_device_at(i);
    if (!p || i==AIR_USB_INDEX || !air_root_image_check(s,image,usb_command,false) ||
        (air_root[i].id==0x1626 && (pci_read_config8(p,0x62)&31)!=1) ||
        pci_read_config16(p,4)!=image[i].command || (image[i].command&7)) return false;
    if (air_root_bridge(i) && k==3) pci_write_config16(p,0x1c,(uint16_t)value);
    else pci_write_config32(p,0x10+4*k,value);
    image[i].word[k]=value;
    return air_root_image_check(s,image,usb_command,false);
}

static unsigned air_restore_windows(const struct air_routes *s,struct air_root_image *image,
                                    uint16_t usb_command,unsigned i) {
    const uint32_t *w=s->window[i-AIR_FIRST_BRIDGE];
    const uint32_t *live=image[i].word;
    /* Re-establish a reset width before using the upper registers.
     * Every step still requires the exact fenced command and image. */
    /* Do not create a transient unrecognized all-ones encoding. Leave
     * the closed form by changing its high base first. Enter it only
     * after its low word and high limit are in place. */
    if (live[6]==UINT32_MAX && w[4]!=UINT32_MAX &&
        !air_root_write(s,image,usb_command,i,6,w[4])) return AIR_PREF_HELD;
    if ((((live[5]^w[3])&0x000f000f) || (w[4]==UINT32_MAX && live[5]!=w[3])) &&
        !air_root_write(s,image,usb_command,i,5,w[3])) return AIR_PREF_HELD;
    if ((w[3]&0x000f000f)==0x00010001) {
        if (!air_root_write(s,image,usb_command,i,7,w[5]) ||
            !air_root_write(s,image,usb_command,i,6,w[4])) return AIR_PREF_HELD;
    }
    if (!air_root_write(s,image,usb_command,i,5,w[3])) return AIR_PREF_HELD;
    if (!air_root_write(s,image,usb_command,i,8,w[6]) ||
        !air_root_write(s,image,usb_command,i,4,w[2]) ||
        !air_root_write(s,image,usb_command,i,3,w[1])) return AIR_ROOT_WRITE;
    return 0;
}

static bool air_root_matches_saved(const struct air_routes *s,const struct air_root_image *image) {
    /* Compare the final image to the pre-sleep assignments independently
     * of the per-write expectations, excluding only secondary latency. */
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        if (i==AIR_USB_INDEX) continue;
        for (unsigned k=0;k<(air_root_bridge(i)?9u:6u);k++) {
            uint32_t mask=air_root_bridge(i) && k==2 ? AIR_BUS_MASK : UINT32_MAX;
            if ((image[i].word[k]^air_saved_word(s,i,k))&mask) return false;
        }
    }
    return true;
}

/* A bridge can route config cycles even with decoding disabled. Remove
 * every displaced route before assigning any saved range. With both sets
 * disjoint and all retained ranges identical, no intermediate overlap is
 * possible. A partial restore remains disabled until platform reset. */
static unsigned air_restore_root(const struct air_routes *s,uint16_t usb_command) {
    struct air_root_image image[AIR_ROOT_COUNT]={0};
    if (!air_root_image_check(s,image,usb_command,true) ||
        !air_root_image_check(s,image,usb_command,false)) return AIR_ROOT_POST;
    unsigned buses;
    unsigned refusal=air_bus_plan(s,image,&buses);
    if (refusal) return refusal;
    unsigned held=0,changed=buses?AIR_BRIDGE:0,targets=0,withdrawals=0;
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        if (i==AIR_USB_INDEX) continue;
        bool bridge=air_root_bridge(i);
        unsigned kind=bridge?AIR_BRIDGE:AIR_ENDPOINT;
        uint16_t command=image[i].command;
        unsigned added=command&7&~s->command[i];
        bool known=air_withdrawal_image(s,i,&image[i]);
        bool repeat=s->retained && known && (air_verified_withdrawals&(1u<<i));
        /* Even an unchanged BAR must not conceal a new grant on one
         * of these two retained functions. A match only enters the
         * existing revoke-only path, never a command replay. */
        if (s->retained && (i==AIR_MEI || i==AIR_SMBUS) && added && !repeat)
            return air_access_signal(i,added,&image[i]);
        for (unsigned k=0;k<(bridge?9u:6u);k++) {
            if (bridge && k==2) continue;
            if (image[i].word[k]==air_saved_word(s,i,k)) continue;
            unsigned problem=bridge ? air_bridge_target(s,i,&image[i]) :
                (air_endpoint_target(i,&image[i]) ? 0 : AIR_ENDPOINT_HELD);
            if (problem==AIR_ROOT_BUS) return problem;
            if (problem) {
                if (problem>held) held=problem; /* Prefer the more specific bridge result. */
            } else {
                if (command&~0x547u) return AIR_ROOT_COMMAND;
                if (added && !repeat)
                    return s->retained ? air_access_signal(i,added,&image[i]) : AIR_ROOT_NEW_ACCESS;
                if (known) withdrawals|=1u<<i;
                changed|=kind;
                targets|=1u<<i;
            }
            break;
        }
    }
    if (s->retained && withdrawals && held) return held;
    if (!s->retained) {
        for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
            air_first_root.image[i]=image[i];
            air_first_root.parked[i]=s->command[i];
        }
    }
    /* Revoke bus mastering across the entire plan before withdrawing
     * decode. Do not move any resource until both passes read back. */
    for (unsigned pass=0;pass<2;pass++) {
        for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
            if ((targets&(1u<<i)) && !air_root_fence(s,image,usb_command,i,pass?3:4))
                return AIR_ROOT_FENCE;
        }
    }
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++)
        if ((withdrawals&(1u<<i)) && image[i].command) return AIR_ROOT_FENCE;
    for (unsigned i=AIR_FIRST_BRIDGE;i<AIR_FIRST_BRIDGE+AIR_ROOT_BRIDGES;i++) {
        if (!(buses&(1u<<i))) continue;
        uint32_t empty=image[i].word[2]&~AIR_BUS_MASK;
        if (!air_root_write(s,image,usb_command,i,2,empty)) return AIR_ROOT_WRITE;
    }
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        if (!(targets&(1u<<i))) continue;
        if (air_root_bridge(i)) {
            unsigned result=air_restore_windows(s,image,usb_command,i);
            if (result) return result;
            continue;
        }
        for (unsigned k=6;k--;) {
            if (!air_root_write(s,image,usb_command,i,k,air_saved_word(s,i,k))) return AIR_ROOT_WRITE;
        }
    }
    for (unsigned i=AIR_FIRST_BRIDGE;i<AIR_FIRST_BRIDGE+AIR_ROOT_BRIDGES;i++) {
        if (!(buses&(1u<<i))) continue;
        uint32_t route=(image[i].word[2]&~AIR_BUS_MASK)|(air_saved_word(s,i,2)&AIR_BUS_MASK);
        if (!air_root_write(s,image,usb_command,i,2,route)) return AIR_ROOT_WRITE;
    }
    if (!air_root_image_check(s,image,usb_command,false)) return AIR_ROOT_POST;
    if (held) return held;
    if (!air_root_matches_saved(s,image)) return AIR_ROOT_POST;
    if (s->retained) air_repeated_withdrawals=withdrawals;
    else {
        air_verified_withdrawals=withdrawals;
        air_first_root.ready=true;
    }
    if (changed==AIR_BRIDGE) return AIR_BRIDGE_RESTORED;
    if (changed==AIR_ENDPOINT) return AIR_ENDPOINT_RESTORED;
    return changed?AIR_BOTH_RESTORED:AIR_ROOT_SAME;
}

/* Publish only a verified reset. The first receipt's pre-reset sample
 * remains available while the retained wake attempts its own reset. */
static struct xhci_air72_reset_report air_reset_report;

static unsigned air_reset_timeout(bool retained,const struct xhci_air72_reset_report *current) {
    if (!retained) return AIR_USB_TIMEOUT;
    if (!air_reset_report.stable || !current->stable) return AIR_USB_TIMEOUT_UNSTABLE;
    /* CLK2 and AX15 occupy bits 0..1, SWAI and SAIP bits 2..4.
     * Compare only reader CCS, PED, PLS, power and speed. Ignore
     * latched change flags and never read MMIO during classification. */
    uint32_t power=air_reset_report.power^current->power;
    if (power&0x03) return AIR_USB_TIMEOUT_CLK_AX;
    if (power&0x1c) return AIR_USB_TIMEOUT_SWAI_SAIP;
    if ((air_reset_report.reader^current->reader)&0x3fe3) return AIR_USB_TIMEOUT_LINK;
    return AIR_USB_TIMEOUT;
}

static unsigned air_wake_pci(struct air_routes *s) {
    air_repeated_withdrawals=0;
    if (!s->retained) {
        air_first_root.ready=false;
        air_verified_withdrawals=0;
    }
    const struct pci_device *p=pci_device_at(AIR_USB_INDEX);
    if (!air_usb_identity(p)) return AIR_USB_IDENTITY;
    uint16_t command=pci_read_config16(p,4);
    if (command & ~0x406u) return AIR_USB_COMMAND;
    uint64_t bar=air_usb_bar(p);
    /* Reference Air: 64 KiB, 64-bit non-prefetchable memory BAR,
     * 39 physical address bits. Never size a live BAR. */
    if ((bar&0xffff)!=4 || bar>>39) return AIR_USB_ADDRESS;
    unsigned conflict=air_usb_window(s);
    if (conflict) return conflict;
    if (!air_usb_selected(p,command,bar)) return AIR_USB_FENCE;

    /* Keep INTx disable. Withdraw bus mastering and, before moving
     * either half, memory decode. No DMA during root repair.
     * Revocation does not drain writes. Buffers stay pinned to reset. */
    bool relocate=bar!=AIR_USB_BAR;
    uint16_t fenced=command & ~(relocate ? 6u : 4u);
    if (command!=fenced) {
        pci_write_config16(p,4,fenced);
        if (!air_usb_selected(p,fenced,bar)) return AIR_USB_FENCE;
    }
    if (relocate) {
        if (!air_usb_assign(p,fenced,bar)) return AIR_USB_ASSIGN;
        conflict=air_usb_window(s);
        if (conflict) return conflict;
        if (!air_usb_selected(p,fenced,AIR_USB_BAR)) return AIR_USB_FENCE;
    }

    if (!(fenced&2)) pci_write_config16(p,4,fenced|2);
    if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_DECODE;
    unsigned result=air_usb_window(s);
    if (!result) {
        if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_FENCE;
        struct xhci_air72_reset_report report={0};
        switch (xhci_air72_reset(p,s->retained,&report)) {
        case XHCI_AIR_RESET_REFUSED: result=AIR_USB_PROBE; break;
        case XHCI_AIR_LEGACY: result=AIR_USB_LEGACY; break;
        case XHCI_AIR_BIOS: result=AIR_USB_BIOS; break;
        case XHCI_AIR_SMI: result=AIR_USB_SMI; break;
        case XHCI_AIR_TIMEOUT: result=air_reset_timeout(s->retained,&report); break;
        case XHCI_AIR_POST_RESET: result=AIR_USB_POST_RESET; break;
        case XHCI_AIR_STALE: result=AIR_USB_STALE; break;
        case XHCI_AIR_QUIET_DELAY: result=AIR_USB_QUIET_DELAY; break;
        case XHCI_AIR_POLL_DELAY: result=AIR_USB_POLL_DELAY; break;
        case XHCI_AIR_CMD_ABSENT: result=AIR_USB_CMD_ABSENT; break;
        case XHCI_AIR_CMD_CHANGED: result=AIR_USB_CMD_CHANGED; break;
        case XHCI_AIR_RESET_OK:
            if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_FENCE;
            air_reset_report=report;
            result=air_restore_root(s,fenced|2);
            break;
        }
    }
    /* Withdraw temporary decode, including after a relocation. Never
     * replay a command over changed firmware state. */
    if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_FENCE;
    if (!(fenced&2)) {
        pci_write_config16(p,4,fenced);
        if (!air_usb_selected(p,fenced,AIR_USB_BAR)) return AIR_USB_DECODE;
    }
    return result;
}
