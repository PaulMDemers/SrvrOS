/* Exercise the Air S3 transaction with memory-backed CPU state. */
#include <assert.h>
#include <stdio.h>
#include <srvros/x86_cache.h>
#define AIR72_MTRR_HOST
struct air_cache_controls;
static bool air_cache_read(struct x86_cache_snapshot *);
static bool air_cache_exclusive(struct air_cache_controls *);
static void air_cache_disable(const struct air_cache_controls *);
static void air_cache_enable(const struct air_cache_controls *);
static bool air_cache_write(uint32_t,uint64_t);
#define console_printf(...) ((void)0)
#include "../kernel/src/arch/x86_64/air72_mtrr.inc"

static struct x86_cache_snapshot cpu,boot;
static bool held,disabled,drift;
static unsigned writes,fail,flushes;
static bool air_cache_read(struct x86_cache_snapshot *s) {
    assert(!disabled);
    *s=cpu;
    if (drift && writes) s->fixed[2]=0x0606060606060606ull;
    return x86_cache_equal(s,s);
}
static bool air_cache_exclusive(struct air_cache_controls *r) {
    r->cr0=cpu.cpu.cr0;
    return held;
}
static void air_cache_disable(const struct air_cache_controls *r) {
    assert(held && !disabled && !writes && r->cr0==cpu.cpu.cr0);
    disabled=true;
    flushes++;
}
static bool air_cache_write(uint32_t reg,uint64_t value) {
    assert(held && disabled);
    assert(writes || (reg==0x2ff && !value));
    if (++writes==fail) return false;
    if (reg==0x2ff) {
        assert(!value || (value==0xc06 && !cpu.def_type));
        cpu.def_type=value;
        if (value) assert(x86_cache_equal(&boot,&cpu));
        return true;
    }
    assert(!cpu.def_type);
    if (reg>=0x200 && reg<0x214) {
        unsigned i=(reg-0x200)/2;
        if (reg&1) cpu.mask[i]=value;
        else { assert(!cpu.mask[i]);cpu.base[i]=value; }
    } else {
        assert(reg==0x250 || reg==0x258 || reg==0x259 || (reg>=0x268 && reg<=0x26f));
        cpu.fixed[reg==0x250?0:reg<0x260?reg-0x258+1:reg-0x268+3]=value;
    }
    return true;
}
static void air_cache_enable(const struct air_cache_controls *r) {
    assert(disabled && r->cr0==cpu.cpu.cr0);
    disabled=false;
    flushes++;
}
static void start(void) {
    assert(!disabled);
    held=true;
    drift=false;
    writes=fail=flushes=0;
    cpu=boot;
    assert(air_cache_save() && !air_cache_save());
}
static void reset_map(void) {
    cpu.def_type=0xc00;
    for(unsigned i=0;i<10;i++) {
        cpu.base[i]=0;
        cpu.mask[i]=0x7ffc000800;
    }
    for(unsigned i=0;i<11;i++) cpu.fixed[i]=0x0404040404040404ull;
}
int main(void) {
    boot=(struct x86_cache_snapshot){
        .cpu={{0x756e6547,0x49656e69,0x6c65746e},0x306d4,0xbfebfbff,39,0x80010033},
        .status=CACHE_OBSERVED,.count=10,.fixed_count=11,.pat=0x10500070406,.cap=0xd0a,.def_type=0xc06,
        .base={0xc0000000,0xa0000000,0x90000000,0x8c000000,0x8b000000},
        .mask={0x7fc0000800,0x7fe0000800,0x7ff0000800,0x7ffc000800,0x7fff000800}
    };
    boot.fixed[0]=boot.fixed[1]=0x0606060606060606ull;
    for(unsigned i=3;i<=6;i++) boot.fixed[i]=0x0505050505050505ull;
    assert(!air_cache_restore());
    held=true;
    cpu=boot;cpu.mask[4]=0;
    assert(!air_cache_save());
    start();
    assert(air_cache_restore() && !air_cache_restore() && !writes && !flushes);
    start();cpu.def_type=0xc00;
    assert(air_cache_restore() && writes==2 && flushes==2);
    start();reset_map();
    assert(air_cache_restore() && writes==43 && flushes==2);
    for(unsigned i=1;i<=43;i++) {
        start();reset_map();fail=i;
        assert(!air_cache_restore() && flushes==2 && !cpu.def_type && !air_cache_restore());
    }
    for(unsigned i=0;i<8;i++) {
        start();
        if (i==0) held=false;
        if (i==1) cpu.cap^=0x400;
        if (i==2) cpu.pat^=2;
        if (i==3) cpu.def_type=0;
        if (i==4) cpu.base[0]=0;
        if (i==5) cpu.cpu.signature++;
        if (i==6) air_saved_cache.fixed[1]=0;
        if (i==7) cpu.cpu.cr0|=1u<<30;
        assert(!air_cache_restore() && !writes && !flushes);
    }
    start();reset_map();drift=true;
    assert(!air_cache_restore() && flushes==2);
    puts("air72-mtrr: PASS retained, default UC, full map reset, 43 write faults, readback drift and ownership refusal");
}
