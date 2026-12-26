/* D11 queue accesses observed in the private hosted STA startup. The
 * public caller supplies its own coherent bases in RX0, TX0..3 order.
 * Index and idle status are device replies, never STA initialization
 * writes. Keep the request order independent of the register model. */
#ifndef PRO112_START_QUEUE_H
#define PRO112_START_QUEUE_H
#include "pro112_query.h"

enum { RESET_OPS=18, START_OPS=47 };
static struct query_op startup_queue_op(unsigned i,const unsigned long bases[5]) {
    if(i<RESET_OPS) {
        unsigned q=i<16?0x200+64*(i/4):0x220;
        if(i&1)return (struct query_op){q+16,false,0};
        return (struct query_op){q,true,i<16 && !(i&2)?2u:0u};
    }
    i-=RESET_OPS;
    if(i<24) {
        unsigned tx=i/6,q=0x200+64*tx;
        /* TX0 programs its base before enabling, TX1..3 afterwards. */
        static const unsigned first[]={0,1,4,5,2,3};
        switch(tx?i%6:first[i%6]) {
        case 0:return (struct query_op){q,false,0};
        case 1:return (struct query_op){q,true,0x03780040};
        case 2:return (struct query_op){q,false,0x03780040};
        case 3:return (struct query_op){q,true,0x03780841};
        case 4:return (struct query_op){q+8,true,bases[tx+1]};
        default:return (struct query_op){q+12,true,0x80000000};
        }
    }
    switch(i) {
    case 24:return (struct query_op){0x228,true,bases[0]};
    case 25:return (struct query_op){0x22c,true,0x80000000};
    case 26:return (struct query_op){0x220,false,0};
    case 27:return (struct query_op){0x220,true,0x036c0851};
    default:return (struct query_op){0x224,true,bases[0]+4096};
    }
}
#endif
