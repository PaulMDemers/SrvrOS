#ifndef PRO121_PAT_H
#define PRO121_PAT_H
#include <srvros/x86_cache.h>

/* BDW PRM 2c pp.1170-71. The two descriptions of 40e8h disagree.
 * No arbitrary offsets, writes, atomicity or cache-policy inference. */
enum { P121_PAT_LO=0x40e0, P121_PAT_HI=0x40e4, P121_PAT_PAGE=0xc0004000u };
struct p121_pat {
    uint64_t begin[2],end[2];
    uint32_t raw[2][4];
    unsigned reads,windows,views;
    bool refused;
};
static bool p121_pat_uc(const struct x86_cache_snapshot *s) {
    unsigned m,p,e;
    return s->cpu.signature==0x306d4 && s->cpu.physical_bits==39 &&
        (s->def_type&0x800) && (s->cpu.cr0&(1ull<<16)) && x86_cache_page(s,P121_PAT_PAGE,3,&m,&p,&e) &&
        !m && !p && !e;
}

static bool p121_pat_agrees(const struct p121_pat *p,unsigned n) {
    if(n>1)return false;
    const uint32_t *v=p->raw[n];
    return v[0]==v[3] && v[1]==v[2] && (v[0]|v[1]) &&
        !((v[0]|v[1])&0xc0c0c0c0u) &&
        (!n || (v[0]==p->raw[0][0] && v[1]==p->raw[0][1]));
}
#endif
