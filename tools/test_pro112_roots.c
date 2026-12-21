/* Exercise the actual native walker with HHDM, memory map and pages in RAM. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "../kernel/diagnostics/pro112_roots.c"

volatile struct limine_hhdm_request hhdm_request;
volatile struct limine_memmap_request memmap_request;
volatile struct limine_rsdp_request rsdp_request;
static struct limine_hhdm_response h;
static struct limine_memmap_entry nvs={0x7ad13000,0x40000,3}, acpi={0x7ad5f000,0x30000,2};
static struct limine_memmap_entry *entries[]={&nvs,&acpi,&acpi};
static struct limine_memmap_response map={.entries=entries,.entry_count=2};
static struct limine_rsdp_response r;
static _Alignas(4096) uint8_t ram[0x7c000];
static uint64_t missing;
static unsigned reads;
static bool emit;

void *pmm_phys_to_virt(uint64_t pa) { return (void *)(h.offset+pa); }
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa) {
    *pa=va-h.offset;
    reads++;
    return *pa!=missing;
}
void console_write(const char *s) { if (emit) fputs(s,stdout); }
void console_printf(const char *fmt,...) {
    if (!emit) return;
    va_list ap;
    va_start(ap,fmt);
    while (*fmt) {
        if (*fmt!='%') putchar(*fmt);
        else {
            fmt++;
            assert(*fmt=='x'||*fmt=='u');
            printf(*fmt=='x'?"0x%016llx":"%llu",(unsigned long long)va_arg(ap,uint64_t));
        }
        fmt++;
    }
    va_end(ap);
}
static void put(uint8_t *p,uint64_t v,unsigned n) {
    for (unsigned i=0;i<n;i++) p[i]=v>>(8*i);
}
static void fix(uint8_t *p,unsigned n,unsigned at) {
    p[at]=0;
    for (unsigned i=0;i<n;i++) if (i!=at) p[at]-=p[i];
}
static uint8_t *table(uint64_t pa,const char *sig,unsigned n) {
    uint8_t *p=pmm_phys_to_virt(pa);
    memcpy(p,sig,4);
    put(p+4,n,4);
    p[8]=5;
    fix(p,n,9);
    return p;
}
static unsigned attempt(unsigned n) {
    memset(&copies[n],0,sizeof copies[n]);
    return walk(&copies[n]);
}
int main(int argc,char **argv) {
    (void)argv;
    h.offset=(uintptr_t)ram-nvs.base;
    hhdm_request.response=&h;
    memmap_request.response=&map;
    rsdp_request.response=&r;
    r.address=pmm_phys_to_virt(0x7ad8e014);
    pro112_roots_once(false);
    assert(!reads);
    if (argc==2) {
        assert(fread(ram,1,sizeof ram,stdin)==sizeof ram);
        emit=true;
        pro112_roots_once(true);
        return 0;
    }
    uint8_t *p=r.address;
    memcpy(p,"RSD PTR ",8);
    p[15]=2;
    put(p+16,0x7ad8c000,4);
    put(p+20,36,4);
    put(p+24,0x7ad8d000,8);
    fix(p,20,8); fix(p,36,32);
    uint8_t *x=table(0x7ad8d000,"XSDT",52), *a=table(0x7ad8c000,"RSDT",44);
    put(x+36,0x7ad80000,8); put(x+44,0x7ad81000,8); fix(x,52,9);
    put(a+36,0x7ad81000,4); put(a+40,0x7ad80000,4); fix(a,44,9);
    uint8_t *f=table(0x7ad80000,"FACP",244);
    put(f+36,0x7ad1c000,4); put(f+40,0x7ad82ff0,4); fix(f,244,9);
    uint8_t *t=table(0x7ad81000,"HEST",40);
    table(0x7ad1c000,"FACS",64);
    uint8_t *d=table(0x7ad82ff0,"DSDT",400);
    assert(!attempt(0) && copies[0].count==7 && copies[0].hest==1);
    assert(!attempt(1) && equal_passes(copies,copies+1));
    d[50]++; d[51]--;
    assert(!attempt(1) && !equal_passes(copies,copies+1));
    d[51]++;
    assert(attempt(1)==INVALID);
    d[50]--;
    missing=0x7ad83000; assert(attempt(0)==BAD_MAP); missing=0;
    map.entry_count=3; assert(attempt(0)==BAD_MAP); map.entry_count=2;
    acpi.type=0; assert(attempt(0)==BAD_MAP); acpi.type=2;
    put(a+36,0x7ad80000,4); fix(a,44,9); assert(attempt(0)==BAD_ROOT);
    put(a+36,0x7ad81000,4); fix(a,44,9);
    put(f+132,1,8); fix(f,244,9); assert(attempt(0)==BAD_FADT);
    put(f+132,0,8); fix(f,244,9);
    put(t+4,0xffffffff,4); assert(attempt(0)==LIMIT);
    table(0x7ad81000,"SSDT",40);
    assert(!attempt(0) && copies[0].hest==0);
    put(x+44,0xe0200104,8); fix(x,52,9);
    put(a+36,0xe0200104,4); fix(a,44,9);
    assert(attempt(0)==BAD_MAP);
    p[8]++; fix(p,36,32); assert(attempt(0)==INVALID);
    puts("Pro11,2 roots: two passes, HEST, drift, guards and bad firmware passed");
}
