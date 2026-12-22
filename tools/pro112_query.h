/* One attach-only D11 DMA probe sequence. No BAR, allocator, device
 * addresses or pass-through result. Read replies are synthetic hypotheses.
 * Keep this independent of the private STA replay's transaction script. */
#ifndef PRO112_QUERY_H
#define PRO112_QUERY_H
#include <stdbool.h>
#include <stdint.h>

struct query_dma {
    unsigned reads,writes;
    bool stopped;
};
struct query_op { unsigned off; bool write; uint32_t value; };
enum { QUERY_OPS=59 };

static struct query_op query_expected(unsigned i) {
    /* RX0, TX0 then TX1..3. Only the first two return a mask bit.
     * TX0 also returns a pointer and alignment response. */
    static const struct query_op first[]={
        {0x228,true,UINT32_MAX},{0x228,false,16},{0x224,false,0},
        {0x220,false,0},{0x220,false,0},{0x220,false,0},
        {0x208,true,UINT32_MAX},{0x208,false,16},{0x204,false,UINT32_MAX},
        {0x200,false,0},{0x200,false,0},{0x200,false,0},{0x200,false,0},{0x200,false,0},
        {0x200,true,0x30000},{0x200,false,0},{0x200,false,0},{0x200,true,0},
        {0x208,true,0xff0},{0x208,false,0xff0}
    };
    const unsigned count=sizeof first/sizeof *first;
    if(i<count)return first[i];
    unsigned q=0x240+64*((i-count)/13);
    switch((i-count)%13) {
    case 0:return (struct query_op){q+8,true,UINT32_MAX};
    case 1:case 12:return (struct query_op){q+8,false,0};
    case 7:return (struct query_op){q,true,0x30000};
    case 10:return (struct query_op){q,true,0};
    case 11:return (struct query_op){q+8,true,0xff0};
    default:return (struct query_op){q,false,0};
    }
}

static bool query_probe(struct query_dma *d,unsigned command,unsigned core,unsigned wrapper,
                        unsigned step,unsigned off,unsigned width,bool write,uint32_t *value) {
    unsigned i=d->reads+d->writes;
    if(d->stopped || i>=QUERY_OPS || command!=0x402 || core!=0x18001000 ||
       wrapper!=0x18101000 || step!=2 || width!=4)goto stop;
    struct query_op op=query_expected(i);
    if(off!=op.off || write!=op.write || (write && *value!=op.value))goto stop;
    if(write)d->writes++;
    else { d->reads++;*value=op.value; }
    return true;
stop:
    d->stopped=true;
    return false;
}

static bool query_complete(const struct query_dma *d) {
    return !d->stopped && d->reads==42 && d->writes==17;
}
#endif
