/* Firmware copies only. No GPU/VT-d register, control or mapping operation. */
#include <srvros/haswell_firmware.h>
#include "haswell_observer_profile.h"
#include <srvros/acpi.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>
#include <srvros/timer.h>
#include <srvros/console.h>
extern volatile struct limine_memmap_request memmap_request;
static const uint8_t pin[32]=HFW_DMAR_SHA256;
static bool identity(void *ctx,uint32_t out[5]) {
 (void)ctx;const struct pci_device *g=NULL,*h=NULL,*p=NULL;
 for(uint64_t i=0;i<pci_device_count();i++) {
  const struct pci_device *d=pci_device_at(i);if(!d || d->bus || d->function)continue;
  if(d->device==2){if(g)return false;g=d;}
  if(d->device==0){if(h)return false;h=d;}
  if(d->device==31){if(p)return false;p=d;}
 }
 if(!g || !h || !p)return false;
 out[0]=pci_read_config32(g,0);out[1]=pci_read_config32(g,8);out[2]=pci_read_config32(g,0x2c);
 out[3]=pci_read_config32(h,0);out[4]=pci_read_config32(p,0);return true;
}
static bool catalog(void *ctx,struct hfw_entry *out,unsigned *count) {
 (void)ctx;const struct limine_memmap_response *m=memmap_request.response;
 if(!m || !m->entries || !m->entry_count || m->entry_count>HFW_MAP_CAP)return false;
 *count=(unsigned)m->entry_count;
 for(unsigned i=0;i<*count;i++){const struct limine_memmap_entry *e=m->entries[i];if(!e)return false;out[i]=(struct hfw_entry){e->base,e->length,e->type};}
 return true;
}
static bool table(void *ctx,const struct hfw_entry *entries,unsigned count,uint8_t *out,uint64_t *pa) {
 (void)ctx;const struct acpi_table_info *found=NULL;
 if(acpi_table_count()>128)return false;
 for(uint64_t i=0;i<acpi_table_count();i++) {
  const struct acpi_table_info *t=acpi_table_at(i);if(!t)return false;
  if(t->signature[0]=='D' && t->signature[1]=='M' && t->signature[2]=='A' && t->signature[3]=='R') {if(found)return false;found=t;}
 }
 if(!found || found->length!=HFW_DMAR_BYTES || found->revision!=1 || !hfw_table_covered(entries,count,found->physical_address))return false;
 uint64_t kernel=vmm_kernel_address_space();
 if(!kernel || vmm_current_address_space()!=kernel)return false;
 const volatile uint8_t *data=pmm_phys_to_virt(found->physical_address);if(!data)return false;
 for(unsigned i=0;i<HFW_DMAR_BYTES;i++) {
  uint64_t physical;
  if(!vmm_virt_to_phys_in_space(kernel,(uint64_t)(uintptr_t)(data+i),&physical) || physical!=found->physical_address+i)return false;
  out[i]=data[i];
 }
 *pa=found->physical_address;return true;
}
static uint64_t now(void *ctx){(void)ctx;return timer_monotonic_us();}
static void progress(void *ctx,unsigned phase){(void)ctx;console_printf("hsw-firmware-progress: pass=%u/2 full DMAR/catalog; no input required\n",(uint64_t)phase+1);}
static void b64(const uint8_t *bytes,unsigned n,char *out) {
 static const char abc[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";unsigned j=0;
 for(unsigned i=0;i<n;i+=3){unsigned left=n-i;uint32_t v=(uint32_t)bytes[i]<<16;if(left>1)v|=(uint32_t)bytes[i+1]<<8;if(left>2)v|=bytes[i+2];out[j++]=abc[v>>18];out[j++]=abc[(v>>12)&63];out[j++]=left>1?abc[(v>>6)&63]:'=';out[j++]=left>2?abc[v&63]:'=';}
 out[j]=0;
}
static void put(uint8_t *out,unsigned *n,uint64_t v,unsigned bytes){for(unsigned i=0;i<bytes;i++)out[(*n)++]=(uint8_t)(v>>(8*i));}
void hfw_report_named(const struct hfw_result *r,const char *prefix) {
 console_printf("%s: v=1 status=%u count=%u cap=128 dmar_bytes=136 limit_us=100000 mmio=0 writes=0 ownership=0\n",prefix,(uint64_t)r->status,(uint64_t)(r->status==1?r->sample[0].count:0));
 if(r->status!=1)return;
 static uint8_t bytes[HFW_MAP_CAP*24];static char data[HFW_MAP_CAP*32+1];
 for(unsigned phase=0;phase<2;phase++) {
  const struct hfw_sample *s=&r->sample[phase];unsigned n=0;
  for(unsigned i=0;i<5;i++)put(bytes,&n,s->identity[i],4);
  put(bytes,&n,s->count,4);put(bytes,&n,s->table_pa,8);put(bytes,&n,s->begin,8);put(bytes,&n,s->end,8);
  b64(bytes,n,data);console_printf("%s-meta: v=1 phase=%u data=%s\n",prefix,(uint64_t)phase,data);
  b64(s->dmar,HFW_DMAR_BYTES,data);console_printf("%s-dmar: v=1 phase=%u data=%s\n",prefix,(uint64_t)phase,data);
  n=0;for(unsigned i=0;i<s->count;i++){put(bytes,&n,s->entries[i].base,8);put(bytes,&n,s->entries[i].length,8);put(bytes,&n,s->entries[i].type,8);}
  b64(bytes,n,data);console_printf("%s-map: v=1 phase=%u data=%s\n",prefix,(uint64_t)phase,data);
 }
}
void hfw_report(const struct hfw_result *r){hfw_report_named(r,HFW_PREFIX);}
bool haswell_firmware_run(void) {
 static struct hfw_result result;
#ifdef SRVROS_PRO112_DISPLAY
 console_write("pro112-firmware-progress: firmware only, no VT-d registers\n");
#else
 console_write("hsw-firmware-progress: exact Air6,1 firmware-only preflight; no VT-d register access\n");
#endif
 const struct hfw_io io={.identity=identity,.catalog=catalog,.table=table,.now=now,.progress=progress};
 bool ok=timer_reference_ready() && hfw_capture(&result,&io,pin);
 if(!timer_reference_ready())result=(struct hfw_result){.status=6};
 hfw_report(&result);return ok;
}

#if !defined(SRVROS_PRO112_DISPLAY) || defined(SRVROS_PRO112_CACHE)
#include "haswell_cache_context.inc"
#endif

#if defined(SRVROS_PRO112_OPREGION) && defined(SRVROS_PRO112_CACHE)
/* Compare the live write-back policy with the admitted post-PCI sample. */
bool pro112_opregion_wb(uint64_t root) {
 const struct x86_cache_io io={NULL,hcc_read_cpu,hcc_read_msr,now};
 struct x86_cache_snapshot current;
 unsigned m,p,e;
 return root==hcc_cr3[1] && hcc_root()==root && hcc_control()==hcc_cr4[1] &&
        pmm_hhdm_offset()==hcc_hhdm[1] && x86_cache_snapshot(&current,&io) &&
        x86_cache_equal(&current,&hcc_cpu[1]) && current.cpu.signature==HFW_SIGNATURE &&
        current.cpu.physical_bits==39 && x86_cache_page(&current,0x7ad18000,0,&m,&p,&e) &&
        m==6 && p==6 && e==6;
}
#endif

#ifdef SRVROS_PRO112_WAKE
/* The complete sole-root census precedes the observer's temporary mappings.
 * Exclude every present leaf overlapping BAR0, including large aliases. */
bool pro112_wake_cache(uint64_t root,const unsigned *offsets,unsigned count) {
 if(root!=hac_root_pa || hac_result.status!=1 || !hac_result.pages ||
    hac_result.pages>HAC_TABLE_CAP || !pro112_opregion_wb(root))return false;
 for(unsigned n=0;n<hac_result.pages;n++) {
  const struct hac_page *p=&hac_result.table[n];
  if(p->level>3)return false;
  for(unsigned i=0;i<512;i++) {
   uint64_t w=p->word[i];
   if(!(w&1) || (p->level!=3 && !(w&128)))continue;
   uint64_t bytes=1ull<<(39-p->level*9);
   uint64_t base=w&((1ull<<39)-1)&~(bytes-1);
   if(base<0xa0400000ull && base+bytes>0xa0000000ull)return false;
  }
 }
 for(unsigned i=0;i<count;i++) {
  unsigned m,p,e;
  if(offsets[i]>=0x400000 || (offsets[i]&4095) ||
     !x86_cache_page(&hcc_cpu[1],0xa0000000ull+offsets[i],2,&m,&p,&e) || e)return false;
 }
 return true;
}
#endif

#ifdef SRVROS_PRO112_REHEARSE
#include "pro112_layout.h"
/* Require WB RAM, UC GGTT and the same live cache policy as the census. */
bool pro112_publication_cache(uint64_t root,uint64_t base) {
    unsigned m,p,e,n,a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    if (a!=HFW_SIGNATURE || !(d&(1u<<19)) || ((b>>8)&255)!=8 ||
        !pro112_opregion_wb(root) ||
        !x86_cache_range(&hcc_cpu[1],0xa0200000,512,2,&m,&p,&e,&n) || e) return false;
    for (unsigned i=0;i<RAM112_PAGES;i+=4096) {
        unsigned left=RAM112_PAGES-i;
        if (!x86_cache_range(&hcc_cpu[1],base+4096ull*i,left>4096 ? 4096 : left,0,&m,&p,&e,&n) ||
            m!=6 || p!=6 || e!=6) return false;
    }
    return true;
}
#endif
