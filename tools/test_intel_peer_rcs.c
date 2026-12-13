#include <assert.h>
#include <stdio.h>
#include <string.h>
#define PEER_UPPER_FIRST 1047040u
#include "../kernel/src/drivers/intel_peer_rcs.inc"

static _Alignas(4096) uint32_t ram[7*1024];
static unsigned calls, fail, flushes, damage;
static bool held(void *ctx)
{
    assert(ctx == ram);
    return ++calls != fail;
}
static bool flush(void *base, uint32_t size)
{
    assert(base == ram + 4096 && size == 2*4096 && flushes < 2);
    uint32_t *batch = ram + 4096;
    if (!flushes) {
        assert(batch[6] == 0xb118 && batch[7] == 0x40600000);
        assert(batch[8] == 0x7a000004 && batch[9] == 0x00100020);
        assert(batch[3] == 0xffa05100 && batch[16] == batch[3]);
    }
    if (damage / 2048 == flushes) batch[damage%2048] ^= 1;
    ++flushes;
    return ++calls != fail;
}
static void reset(void)
{
    memset(ram,0xa5,sizeof ram);
    memset(&peer_rcs,0,sizeof peer_rcs);
    peer_rcs.selected = peer_rcs.drained = true;
    calls = fail = flushes = 0;
    damage = 4096;
}
int main(void)
{
    reset();
    peer_rcs.drained = false;
    assert(!peer_rcs_stage(ram,ram,held,flush) && !calls);
    peer_rcs.drained = true;
    assert(!peer_rcs_stage(ram,ram+1,held,flush) && !calls);
    assert(peer_rcs_stage(ram,ram,held,flush));
    assert(flushes == 2 && peer_rcs.verified && peer_rcs.scrubbed);
    assert(!peer_rcs_stage(ram,ram,held,flush));
    for (unsigned i=0; i<7*1024; ++i)
        assert(ram[i] == (i>=4096 && i<6144 ? 0 : 0xa5a5a5a5u));
    unsigned count = calls;
    for (unsigned i=1; i<=count; ++i) {
        reset();
        fail = i;
        assert(!peer_rcs_stage(ram,ram,held,flush) && !peer_rcs.scrubbed && calls == i);
    }
    for (unsigned i=0; i<4096; ++i) {
        reset();
        damage = i;
        assert(!peer_rcs_stage(ram,ram,held,flush) && !peer_rcs.scrubbed);
        assert(!peer_rcs_stage(ram,ram,held,flush));
    }
    printf("PASS protected render batch, %u interrupted steps and 4096 readback faults\n",count);
}
