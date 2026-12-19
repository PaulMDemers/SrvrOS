#include "../kernel/diagnostics/pro112_queue.h"
#include <assert.h>
static struct q112 q;
static uint64_t data[2][B112_WORDS/2];
static uint32_t dirty[B112_ROWS];
int main(void) {
    assert(!q112_append(&q,1,data[0],dirty));
    assert(!q112_append(&q,0,data[0],dirty));
    assert(!q112_draw(&q,0,data[0],false));
    for (unsigned n=0;n<Q112_COUNT;n++) {
        for (unsigned i=0;i<B112_ROWS;i++) dirty[i]=n<2 ? ~0u : !i;
        data[n&1][0]=n+1;
        assert(q112_append(&q,n,data[n&1],dirty));
    }
    assert(q.used==181);
    for (unsigned n=0;n<Q112_OUT;n++) {
        assert(q112_draw(&q,n,data[n&1],false));
        assert(data[n&1][0]==1+(n<180 ? n : 358-n));
        assert(!data[n&1][512]);
    }
    assert(!q112_draw(&q,Q112_OUT,data[0],false));
    q.id[0][0]=0;
    assert(!q112_draw(&q,0,data[0],false));
    q.used=Q112_LIMIT;
    data[0][1]=1;
    assert(!q112_intern(&q,data[0]));
}
