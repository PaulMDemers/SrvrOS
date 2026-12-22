/* Early boot only. Mirror the Zig observer's byte order and validation.
 * This RAM scratch never contains framebuffer contents or a GPU mapping. */
#include "pro121_efi_snapshot.h"
#include <srvros/sha256.h>

static uint32_t chunk[1024];
static uint32_t entries[2*1048576];
#ifdef PRO121_FIRST
bool pro121_table_equal(const uint64_t *table,unsigned count) {
    if (!table || count!=1048576) return false;
    for (unsigned i=0;i<count;i++)
        if (table[i]!=((uint64_t)entries[2*i+1]<<32 | entries[2*i])) return false;
    return true;
}
#endif
static bool cpu_matches(const struct pro121_reader *r,const struct pro121_efi_expected *x) {
    uint32_t id,smi;
    return r->cpu(&id,&smi) && id==x->cpu && smi==x->smi;
}

static bool guards(const struct pro121_reader *r,uint32_t base,uint32_t *out) {
    static const uint32_t config[][2]={
        {0,0x162b8086},{8,0x03000009},{0x2c,0x013f106b},{0x10,0xc0000004},
        {0x14,0},{0x18,0xb000000c},{0x1c,0}
    };
    static const uint32_t plane[][2]={
        {0x6001c,0x09ff063f},{0x70180,0x98000400},{0x70188,10240},{0x7019c,0},
        {0x701a4,0},{0x701ac,0},{0x71180,0},{0x72180,0}
    };
    for (unsigned i=0;i<7;i++) {
        uint32_t value=r->config(config[i][0]);
        if (value!=config[i][1]) return false;
        *out++=config[i][0];
        *out++=value;
    }
    if ((r->config(4)&65535)!=7 || (r->config(0x50)&65535)!=0x2c1 ||
        (r->config(0x5c)&0xfff00000)!=base) return false;
    for (unsigned i=0;i<8;i++) {
        *out++=plane[i][0];
        if (!r->words(plane[i][0],1,out) || *out++!=plane[i][1]) return false;
    }
    if (!r->words(0x100000,64,out) || out[0]!=1 || out[1]!=0x021ff04f) return false;
    for (unsigned i=2;i<64;i++)
        if (out[i]==UINT32_MAX || (!(i&1) && (out[i]&1))) return false;
    return true;
}

static bool translation(unsigned i,uint32_t low,uint32_t high,uint32_t base,
                        uint64_t page,uint64_t *first,unsigned *aliases) {
    if (!(low&1)) return i>=4128 && (i<8704 || i>=16127) && i<16383;
    uint64_t pa=((uint64_t)high<<32)|(low&0xfffff000);
    if (high>127 || pa==page || pa==page+4096) return false;
    if (!i) *first=pa;
    if (i<4128 && (pa<base || pa>=base+0x4000000)) return false;
    if (i>=8704 && i<16127) {
        if (pa!=base+4096*(i+1)) return false;
    } else if (pa>=base+8705*4096 && pa<base+16128*4096) return false;
    if ((pa==*first)!=(i==0 || i>=16383)) return false;
    if (pa==*first) (*aliases)++;
    return true;
}

bool pro121_collect(const struct pro121_reader *r,struct pro121_efi_expected *x) {
    if (!r || !x || !r->cpu || !r->config || !r->words || x->synthetic!=r->synthetic ||
        !x->nonce || x->exited<=x->nonce || x->page<0x100000 || (x->page&4095) ||
        !cpu_matches(r,x)) return false;
    uint32_t base=r->config(0x5c)&0xfff00000;
    if (base<0x1000000 || base>0xac000000 || x->page>=base-0x801000) return false;
    uint32_t reference[94],check[94];
    unsigned aliases=0;
    if (!guards(r,base,reference)) return false;
    for (unsigned pass=0;pass<2;pass++) {
        uint64_t first=0;
        aliases=0;
        for (unsigned block=0;block<2048;block++) {
            if (!r->words(0x800000+4096*block,1024,chunk)) return false;
            for (unsigned j=0;j<512;j++) {
                unsigned i=block*512+j;
                uint32_t lo=chunk[2*j],hi=chunk[2*j+1];
                if (!translation(i,lo,hi,base,x->page,&first,&aliases)) return false;
                if (pass && (entries[2*i]!=lo || entries[2*i+1]!=hi)) return false;
                entries[2*i]=lo;
                entries[2*i+1]=hi;
            }
        }
        if (aliases!=1032194 || !guards(r,base,check) || !cpu_matches(r,x)) return false;
        for (unsigned i=0;i<94;i++) if (reference[i]!=check[i]) return false;
    }
    struct pro121_efi_snapshot live={.device=reference[1],.subsystem=reference[5],
        .stolen=base,.aliases=aliases};
    sha256_digest((const uint8_t *)reference,sizeof(reference),live.registers);
    sha256_digest((const uint8_t *)entries,sizeof(entries),live.ggtt);
    if (!cpu_matches(r,x)) return false;
#ifdef PRO121_MAPPING_TRACE
    /* Both passes agreed. Hash raw PTEs including flags and tile padding. */
    sha256_digest((const uint8_t *)entries,4160*8,x->kernel.frame);
    sha256_digest((const uint8_t *)(entries+2*16111),16*8,x->kernel.ring);
#endif
    x->live=live;
    return true;
}

#ifdef PRO121_AUX
#include "pro121_aux.h"
#include <srvros/console.h>
static const unsigned aux_regs[]={0x41000,0x43208,0x43214,0x6f400,0x6f800,0x6f840,0x7f008};
#ifdef PRO121_IRQ
/* BDW vol 2c pp. 361-362, 953-954, 1468-1474. Loads only. Never
 * acknowledge either identity register, including on a refused sample. */
static const unsigned irq_regs[PRO121_IRQ_WORDS]={
    0x64834,0x64838,0x44460,0x44464,0x44468,0x4446c,0x44200,0x6f840,0x6f844
};
static bool irq_set(const struct pro121_reader *r,const struct pro121_efi_expected *x,
                    struct pro121_aux *a,uint64_t after) {
    if (a->irq_count>=PRO121_IRQ_SETS || !cpu_matches(r,x)) return false;
    struct pro121_irq_sample *s=&a->irq[a->irq_count];
    s->begin=pro121_ticks();
    if (s->begin<=after) return false;
    s->command=r->config(4);
    s->pin=r->config(0x3c);
    if ((s->command&0x10ffff)!=0x100007 || s->pin==UINT32_MAX ||
        (r->config(0x34)&255)!=0x90) return false;
    s->msi=r->config(0x90);
    if ((s->msi&255)!=5) return false;
    for (unsigned i=0;i<PRO121_IRQ_WORDS;i++) {
        /* An all-ones mask may be legitimate. Preserve it as ambiguous. */
        if (!r->words(irq_regs[i],1,&s->raw[i]) ||
            (s->raw[i]==UINT32_MAX && i!=0 && i!=3)) return false;
    }
    s->end=pro121_ticks();
    if (s->end<=s->begin || !cpu_matches(r,x)) return false;
    ++a->irq_count;
    return true;
}
#endif
bool pro121_aux_offset(unsigned off) {
#ifdef PRO121_IRQ
    for (unsigned i=0;i<PRO121_IRQ_WORDS;i++) if (off==irq_regs[i]) return true;
#endif
    for (unsigned i=0;i<7;i++) if (off==aux_regs[i]) return true;
    return off>=0x45400 && off<=0x4540c && !(off&3);
}

/* The handoff fingerprints are immutable. Recheck the identical plane,
 * stolen base and fence vector around both samples without forcing wake. */
static bool aux_guard(const struct pro121_reader *r,const struct pro121_efi_expected *x,
                      struct pro121_aux *a) {
    uint32_t state[94];
    uint8_t digest[32];
    if (!cpu_matches(r,x)) return false;
    for (unsigned i=0;i<4;i++) {
        uint32_t v;
        if (!r->words(0x45400+4*i,1,&v) || v==UINT32_MAX || !(v&(1u<<30)) ||
            (a->guards && v!=a->wells[i])) return false;
        a->wells[i]=v;
    }
    if (!guards(r,x->live.stolen,state)) return false;
    sha256_digest((const uint8_t *)state,sizeof(state),digest);
    for (unsigned i=0;i<32;i++) if (digest[i]!=x->live.registers[i]) return false;
    if (!cpu_matches(r,x)) return false;
    a->guards++;
    return true;
}

bool pro121_aux_collect(const struct pro121_reader *r,const struct pro121_efi_expected *x,
                        struct pro121_aux *a) {
    *a=(struct pro121_aux){0};
    if (r->synthetic!=x->synthetic || !aux_guard(r,x,a)) return false;
    for (unsigned n=0;n<2;n++) {
        uint64_t after=n?a->end[0]:x->observed;
#ifdef PRO121_IRQ
        if (!irq_set(r,x,a,n?a->irq[1].end:x->observed)) return false;
        after=a->irq[2*n].end;
#endif
        a->begin[n]=pro121_ticks();
        if (a->begin[n]<=after) return false;
        for (unsigned i=0;i<7;i++)
            if (!r->words(aux_regs[i],1,&a->raw[n][i]) || a->raw[n][i]==UINT32_MAX) return false;
        a->end[n]=pro121_ticks();
        if (a->end[n]<=a->begin[n]) return false;
        a->samples++;
#ifdef PRO121_IRQ
        if (!irq_set(r,x,a,a->end[n])) return false;
#endif
        if (!aux_guard(r,x,a)) return false;
    }
    return true;
}

void pro121_aux_log(const struct pro121_efi_expected *x,const struct pro121_aux *a,
                     unsigned maps,unsigned unmaps,bool complete) {
#ifdef PRO121_IRQ
    complete=complete && a->irq_count==PRO121_IRQ_SETS;
    for (unsigned n=0;n<a->irq_count && n<PRO121_IRQ_SETS;n++) {
        const struct pro121_irq_sample *s=&a->irq[n];
        const uint32_t *w=s->raw;
        console_printf("pro121-irq: n=%u begin=%u end=%u imr=%u iir=%u isr=%u misc_imr=%u misc_iir=%u ier=%u master=%u status=%u perf=%u cmd=%u pin=%u msi=%u\n",
            (uint64_t)n,s->begin,s->end,(uint64_t)w[0],(uint64_t)w[1],(uint64_t)w[2],
            (uint64_t)w[3],(uint64_t)w[4],(uint64_t)w[5],(uint64_t)w[6],(uint64_t)w[7],
            (uint64_t)w[8],(uint64_t)s->command,(uint64_t)s->pin,(uint64_t)s->msi);
    }
#endif
    unsigned blockers=pro121_reader_blockers(a,x->observed,maps,unmaps,complete,x->synthetic);
    console_printf("pro121-readers: v=2 samples=%u guards=%u maps=%u unmaps=%u complete=%u blockers=%u grants=0\n",
        (uint64_t)a->samples,(uint64_t)a->guards,(uint64_t)maps,(uint64_t)unmaps,(uint64_t)complete,(uint64_t)blockers);
    for (unsigned n=0;n<a->samples && n<2;n++) {
        const uint32_t *w=a->raw[n];
        console_printf("pro121-readers: n=%u begin=%u end=%u vga=%u fbc=%u status2=%u ddi=%u psr=%u status=%u trans=%u\n",
            (uint64_t)n,a->begin[n],a->end[n],(uint64_t)w[0],(uint64_t)w[1],(uint64_t)w[2],
            (uint64_t)w[3],(uint64_t)w[4],(uint64_t)w[5],(uint64_t)w[6]);
    }
}
#endif
