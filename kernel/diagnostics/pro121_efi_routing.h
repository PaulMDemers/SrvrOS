#ifndef PRO121_EFI_ROUTING_H
#define PRO121_EFI_ROUTING_H
#include "pro121_aux.h"
#include <srvros/console.h>
#ifndef PRO121_IRQ
#error Routing brackets require IRQ samples
#endif

/* Bus zero only. Each row starts with ID, class/revision, header and
 * command/status. No BAR sizing, index/data I/O or endpoint traversal. */
enum { ROUTE_DEVICES=7, ROUTE_WORDS=12 };
static const struct route_spec {
    uint8_t devfn,count;
    uint16_t id,cls;
    uint8_t offsets[ROUTE_WORDS];
} route_specs[ROUTE_DEVICES]={
    {0,12,0x1604,0x0600,{0,8,12,4,0x50,0x54,0x60,0x64,0xb0,0xb4,0xb8,0xbc}},
    {16,9,0x162b,0x0300,{0,8,12,4,0x10,0x14,0x18,0x1c,0x20}},
#define ROOT_PORT(n) {0xe0+n,12,0x9c90+2*n,0x0604, \
    {0,8,12,4,0x18,0x1c,0x20,0x24,0x28,0x2c,0x30,0x3c}}
    ROOT_PORT(0),ROOT_PORT(1),ROOT_PORT(2),ROOT_PORT(4),ROOT_PORT(5)
#undef ROOT_PORT
};

struct route_snapshot {
    uint64_t start,end;
    uint32_t data[ROUTE_DEVICES][ROUTE_WORDS];
    unsigned reads;
};
typedef uint32_t (*route_reader)(unsigned,unsigned);
static bool route_sample(struct route_snapshot *s,route_reader read) {
    if (s->start) return false;
    s->start=pro121_ticks();
    for (unsigned i=0;i<ROUTE_DEVICES;i++) {
        const struct route_spec *spec=&route_specs[i];
        for (unsigned j=0;j<spec->count;j++) {
            uint32_t v=read(i,spec->offsets[j]);
            s->data[i][j]=v;
            ++s->reads;
            if ((!j && v!=((uint32_t)spec->id<<16|0x8086)) ||
                (j==1 && (v>>16)!=spec->cls) ||
                (j==2 && ((v>>16)&127)!=(unsigned)(i>=2)) ||
                (j==3 && v==UINT32_MAX)) return false;
        }
    }
    s->end=pro121_ticks();
    return s->end>s->start;
}

static void route_log(const struct route_snapshot pair[2],bool complete,bool fixture) {
    for (unsigned n=0;n<2;n++) {
        const struct route_snapshot *s=&pair[n];
        console_printf("pro121-route: n=%u begin=%u end=%u reads=%u\n",
            (uint64_t)n,s->start,s->end,(uint64_t)s->reads);
        unsigned left=s->reads;
        for (unsigned i=0;i<ROUTE_DEVICES;i++) {
            const struct route_spec *spec=&route_specs[i];
            for (unsigned j=0;j<spec->count && left;j++,left--)
                console_printf("pro121-route-word: devfn=%u off=%u value=%u\n",
                    (uint64_t)spec->devfn,(uint64_t)spec->offsets[j],(uint64_t)s->data[i][j]);
        }
    }
    console_printf("pro121-route: v=1 fixture=%u complete=%u writes=0 grants=0\n",
                   (uint64_t)fixture,(uint64_t)complete);
}
#endif
