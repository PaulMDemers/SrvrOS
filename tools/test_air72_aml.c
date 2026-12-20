/* Linux host replay with the actual kernel AML adapter, captured DSDT and
 * SSDTs, synthetic ACPI root, no hardware access and no global _INI. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limine.h>
#include <srvros/acpi.h>
#include <srvros/pci.h>
#include <uacpi/acpi.h>
#include "../kernel/src/arch/x86_64/air72_policy.c"

static struct acpi_table_info tables[11];
static unsigned count;
static uint64_t clock_us;
static bool skip_delay;
static unsigned allocations;
bool timer_delay_us(uint64_t us) { if (!skip_delay) clock_us += us; return !skip_delay; }
uint64_t timer_monotonic_us(void) { return ++clock_us; }
bool timer_reference_ready(void) { return true; }
void scheduler_yield(void) {}
void *kmalloc(size_t n) { void *p=malloc(n); if (p) ++allocations; return p; }
void kfree(void *p) { if (p) --allocations; free(p); }
void console_write(const char *s) { fputs(s, stderr); }
void console_printf(const char *fmt, ...) {
    va_list args;
    va_start(args,fmt);
    for (; *fmt; ++fmt) {
        if (*fmt != '%') fputc(*fmt,stderr);
        else if (*++fmt == 's') fputs(va_arg(args, const char *),stderr);
        else fprintf(stderr, *fmt=='x'?"%#llx":"%llu", (unsigned long long)va_arg(args,uint64_t));
    }
    va_end(args);
}
uint64_t pmm_hhdm_offset(void) { return 0; }
void *pmm_phys_to_virt(uint64_t a) { return (void *)(uintptr_t)a; }
uint64_t pci_device_count(void) { abort(); }
const struct pci_device *pci_device_at(uint64_t i) { (void)i; abort(); }
uint32_t pci_read_config32(const struct pci_device *d,uint8_t off) { (void)d;(void)off;abort(); }
uint64_t acpi_table_count(void) { return count; }
const struct acpi_table_info *acpi_table_at(uint64_t i) { assert(i<count);return tables+i; }
bool air72_event_tables(void) { return count == 11; }
uacpi_cpu_flags __wrap_uacpi_kernel_lock_spinlock(uacpi_handle h) { (void)h;return 0; }
void __wrap_uacpi_kernel_unlock_spinlock(uacpi_handle h,uacpi_cpu_flags f) { (void)h;(void)f; }
uacpi_interrupt_state __wrap_uacpi_kernel_disable_interrupts(void) { return 0; }
void __wrap_uacpi_kernel_restore_interrupts(uacpi_interrupt_state flags) { (void)flags; }

static void checksum(void *data, size_t size, unsigned at) {
    uint8_t *p=data, sum=0;
    p[at]=0;
    for (size_t i=0; i<size; ++i) sum+=p[i];
    p[at]=-sum;
}
static uintptr_t record(void *data, unsigned length) {
    struct acpi_table_info *t=tables+count++;
    memcpy(t->signature,data,4);
    t->physical_address=(uintptr_t)data;
    t->length=length;
    return t->physical_address;
}
static uintptr_t load(const char *dir, const char *name) {
    char path[1024];
    assert(snprintf(path,sizeof path,"%s/%s",dir,name)<(int)sizeof path);
    FILE *fp=fopen(path,"rb");
    assert(fp && !fseek(fp,0,SEEK_END));
    long length=ftell(fp);
    assert(length>=36 && length<65536);
    rewind(fp);
    void *data=malloc(length);
    assert(data && fread(data,1,length,fp)==(size_t)length);
    fclose(fp);
    return record(data,length);
}
int main(int argc, char **argv) {
    assert(argc==3);
    unsigned fault=atoi(argv[2]);
    struct acpi_fadt fadt={.hdr={.signature={'F','A','C','P'},.length=sizeof fadt,.revision=6}};
    fadt.x_dsdt=load(argv[1],"DSDT");
    checksum(&fadt,sizeof fadt,9);
    struct __attribute__((packed)) { struct acpi_sdt_hdr hdr; uint64_t entry[9]; } xsdt={
        .hdr={.signature={'X','S','D','T'},.length=sizeof xsdt,.revision=1}};
    xsdt.entry[0]=record(&fadt,sizeof fadt);
    for (int i=1;i<=8;i++) {
        char name[]="SSDT1";
        name[4]='0'+i;
        xsdt.entry[i]=load(argv[1],name);
    }
    checksum(&xsdt,sizeof xsdt,9);
    struct acpi_rsdp rsdp={.signature={'R','S','D',' ','P','T','R',' '}, .revision=2, .length=sizeof rsdp,
        .xsdt_addr=record(&xsdt,sizeof xsdt)};
    checksum(&rsdp,20,8);
    checksum(&rsdp,sizeof rsdp,32);
    struct limine_memmap_response map={0};
    uint8_t gnvs[0x282]={[0x29]=4}, pnvs[83]={[76]=0x30,[77]=1,[79]=1,[80]=0x30,[81]=1}, clid[4]={0};
    uint32_t address=fault==1 ? IGDM+0x10000 : IGDM;
    memcpy(gnvs+0x130,&address,4);
    skip_delay=fault==2;
    struct air72_aml_seed seed={gnvs,pnvs,clid,0xefa1,0xa5,0x81};
    bool ok=air72_snapshot_policy(&rsdp,&map,&seed);
    assert(!allocations && !gnvs[0] && !gnvs[1] && !gnvs[11] && !gnvs[15] && !gnvs[16] && !clid[0]);
    assert(ok==(fault==0));
    if (!fault) assert(image.pad28==0xa1 && image.pad46==0x85 && image.stores==28);
    if (fault==1) assert(!image.io_ops && image.ec_ops==3);
    if (fault==2) assert(image.ec_ops==13 && clock_us<100000);
    assert(!private_map(GNVS,UINT64_MAX) && !private_map(GNVS,0));
    assert(!private_map(GNVS+sizeof image.gnvs-1,2) && !private_map(UINT64_MAX,1));
    uacpi_u64 value=3;
    assert(!private_memory(gnvs,1,true,&value) && !private_memory(image.pnvs,1,true,&value));
    assert(!private_io_map(0x1804,2) && !private_io(0x1804,2,true,&value));
    for (unsigned i=0;i<9;i++) free((void *)(uintptr_t)tables[i ? i+1 : 0].physical_address);
    puts("air72-aml-host: PASS");
}
