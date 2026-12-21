/* Isolated BSP only, before PCI enumeration. Standard config space via
 * mechanism 1. Never address extended offsets or write the data port. */
#ifndef PRO112_HANDOFF_TEST
#include "../src/arch/x86_64/io.h"
static bool hf_quiet(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    return !(flags & 512);
}
#endif

static bool hf_read(uint32_t address, uint32_t *value) {
    if (!hf_quiet()) return false;
    uint32_t old=inl(0xcf8);
    outl(0xcf8,address);
    bool selected=inl(0xcf8)==address;
    uint32_t data=selected ? inl(0xcfc) : UINT32_MAX;
    outl(0xcf8,old);
    if (inl(0xcf8)!=old || data==UINT32_MAX) return false;
    *value=data;
    return true;
}

struct hf_snapshot {
    uint32_t upstream, link, command, device, endpoint_link, final;
};
static bool hf_sample(struct hf_snapshot *s) {
    const uint32_t port=0x8000e200, card=0x80020000;
    uint32_t v;
    /* Check RP03 and the bus route before addressing the endpoint. Read
     * Command/Status immediately after VID/DID. Preserve unexpected flags. */
    return hf_read(port,&v) && v==0x8c148086 &&
           hf_read(port+8,&v) && v==0x060400d5 &&
           hf_read(port+0x18,&v) && v==0x20200 &&
           hf_read(port+0x40,&v) && v==0x01428010 &&
           hf_read(port+0x48,&s->upstream) && hf_read(port+0x50,&s->link) &&
           s->link==0x70110043 &&
           hf_read(card,&v) && v==0x43a014e4 &&
           hf_read(card+4,&s->command) &&
           hf_read(card+8,&v) && v==0x02800003 &&
           hf_read(card+0x2c,&v) && v==0x0134106b &&
           hf_read(card+0xac,&v) && v==0x20010 &&
           hf_read(card+0xb4,&s->device) && hf_read(card+0xbc,&s->endpoint_link) &&
           hf_read(port+0x48,&s->final);
}

static unsigned hf_next;
#ifdef SRVROS_PRO112_AERLOG
static struct hf_snapshot early[2];
static bool early_matches(uint32_t rp) {
    if (hf_next!=2) return false;
    for (unsigned i=0;i<2;i++) {
        const struct hf_snapshot *s=&early[i];
        if (s->upstream!=rp || s->final!=rp || s->link!=0x70110043 ||
            s->command!=0x08100006 || s->device!=0x123c10 ||
            s->endpoint_link!=0x10110143) return false;
    }
    return true;
}
#endif
void pro112_handoff(unsigned phase,const char *args) {
    if (phase!=hf_next || phase>1 || !recipe(args))return;
    struct hf_snapshot s={0};
    bool ok=hf_sample(&s);
#ifdef SRVROS_PRO112_AERLOG
    if (ok) early[phase]=s;
#endif
    hf_next=ok ? phase+1 : 3;
    console_printf("pro112-handoff: phase=%u ok=%u rp=%x link=%x command=%x device=%x ep_link=%x final=%x cfg_writes=0 attach=0\n",
        (uint64_t)phase,(uint64_t)ok,(uint64_t)s.upstream,(uint64_t)s.link,
        (uint64_t)s.command,(uint64_t)s.device,(uint64_t)s.endpoint_link,(uint64_t)s.final);
}
