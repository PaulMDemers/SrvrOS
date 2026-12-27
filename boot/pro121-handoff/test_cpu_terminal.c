// Host-only RAM model of the terminal observer's real table admission and
// slot checks. No CR3 or MSR access, EFI functions or physical addresses.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#define HOST_MODEL
struct context;
static bool sample(struct context *);
static const volatile uint64_t *identity(uint64_t);
static bool msr(void *ctx, uint32_t n, uint64_t *value)
{
    (void)ctx; (void)n; (void)value;
    assert(false);
    return false;
}
#include "cpu_terminal.c"

static uint64_t ram[8][512];
static struct descriptor region = {4,0,0x100000,0,8,8};
static struct context model;
static unsigned samples;
static bool interrupt;

static const volatile uint64_t *identity(uint64_t p)
{
    assert(p >= region.base && p < region.base+sizeof(ram) && p % PAGE == 0);
    assert(p != 0x107000); // Never allow the newly introduced table.
    return ram[(p-region.base)/PAGE];
}
static bool sample(struct context *c)
{
    *c=model;
    if (interrupt && ++samples == 2) ram[4][502] &= ~2ull;
    return true;
}
static void setup(void)
{
    model=(struct context){.root=region.base,.cr4=32,.efer=0xc00,.large=true,
        .cache={.cpu={{0x756e6547,0x49656e69,0x6c65746e},0x306d4,0x11000,39,0x80010000},
        .status=CACHE_OBSERVED,.pat=0x0607040600070406ull,.def_type=0x806,
        .count=1,.cap=1,.base={TARGET},.mask={((1ull<<39)-4096)|0x800}}};
    memory=&region; descriptors=1; step=sizeof(region);
    memset(ram,0,sizeof(ram));
    memset(pre,0,sizeof(pre));
    memset(post,0,sizeof(post));
    used=0; interrupt=false; samples=0;
    ram[0][0]=0x101003; ram[1][3]=0x102003;
    ram[0][256]=0x103003; ram[3][3]=0x104003;
    ram[2][502]=ram[4][502]=0xfec00083;
    ram[1][0]=0x83; ram[1][2]=0x80000083;
    assert(measure(pre)==0);
    for (unsigned i=0; i<used; i++) assert(path(pages[i],NULL,false));
    assert(path(0xb0000000,NULL,true));
}
int main(void)
{
    setup(); assert(measure(post)==0 && equal(&pre->w,&post->w));
    setup(); ram[1][0] |= NX; assert(measure(post)==0 && !equal(&pre->w,&post->w));
    setup(); ram[1][2] &= ~2ull; assert(!path(0xb0000000,NULL,true));
    setup(); ram[1][2] = 0xc0000083; assert(!path(0xb0000000,NULL,true));
    setup(); ram[3][3]=0x107003; assert(measure(post)==2);
    setup(); ram[3][3]=TARGET|3; assert(measure(post)==2);
    setup(); ram[3][3]=ram[1][3]; assert(measure(post)==3);
    setup(); ram[0][257]=ram[0][256]; assert(measure(post)==2);
    setup(); interrupt=true; assert(measure(post)==2);
    setup(); model.root=0x107000; assert(measure(post)==1);
    setup(); model.cache.cpu.cr0 ^= 0x10000; assert(measure(post)==1);
    for (unsigned i=2; i<=4; i+=2) {
        setup(); ram[i][502] |= 0x60; assert(measure(post)==0);
        setup(); ram[i][502] = 0; assert(measure(post)==3);
        setup(); ram[i][502] |= NX; assert(measure(post)==3);
        setup(); ram[i][502] &= ~2ull; assert(measure(post)==3);
        setup(); ram[i][502] |= 24; assert(measure(post)==3);
        setup(); ram[i][502] |= PAGE; assert(measure(post)==3);
    }
    puts("PASS paired terminal paths, selectors, permissions, counts, allowlist, CPU drift, output and A/D");
}
