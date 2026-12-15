/* Existing isolated Air6,1 diagnostic only. Never maps pixels/stolen RAM.
 * New window is supervisor/RO/NX/cache-disabled, kernel-space only, outside
 * the global mapping registry. Uncertain retirement is retained until reset. */
#include <srvros/haswell_backing.h>
#include <srvros/display_profile.h>
#define HWB_VA 0xffffc001f3240000ull
static const struct pci_device *hsw_host;
static struct hwb_result hsw_result;
static uint64_t hsw_window_pa;
static bool hsw_window_live,hsw_window_poison,hsw_firmware,hsw_cpu_control,hsw_linux_fences;
static bool hsw_safe_range(uint64_t base,uint64_t size,bool reserved) {
 const struct limine_memmap_response *m=memmap_request.response;
 if(!m || !m->entries || !m->entry_count || m->entry_count>4096 || !size || base>UINT64_MAX-size)return false;
 unsigned overlaps=0;bool covered=false;
 for(unsigned i=0;i<m->entry_count;i++) {
  const struct limine_memmap_entry *e=m->entries[i];
  if(!e || !e->length || e->base>UINT64_MAX-e->length)return false;
  uint64_t end=e->base+e->length;
  if(e->base<base+size && base<end) {
   overlaps++;
   if(e->type!=LIMINE_MEMMAP_RESERVED && e->type!=LIMINE_MEMMAP_RESERVED_MAPPED)return false;
   if(e->type==LIMINE_MEMMAP_RESERVED && e->base<=base && base+size<=end)covered=true;
  }
 }
 return !reserved || (overlaps==1 && covered);
}
static bool hsw_config_valid(void) {
 uint32_t pch;
 return gpu && hsw_host && !hsw_host->bus && !hsw_host->device && !hsw_host->function &&
  hsw_host->class_code==6 && !hsw_host->subclass &&
  pci_read_config32(hsw_host,0)==0x0a048086 &&
  pci_read_config32(gpu,0)==0x0a268086 && pci_read_config32(gpu,8)==0x03000009 &&
  pci_read_config32(gpu,0x2c)==0x011a106b && !pci_read_config32(gpu,0x14) &&
  (pci_read_config32(gpu,0x10)&0x3fffff)==4 && !pci_read_config32(gpu,0x1c) &&
  (pci_read_config32(gpu,0x18)&0xfffffff)==12 &&
  (pci_read_config32(gpu,0x18)&0xf0000000) && dependency_pch_valid(&pch) && graphics_access_valid();
}
static bool hsw_endpoint(void *ctx,struct hwb_endpoint *e) {
 (void)ctx;
#ifdef SRVROS_PLATFORM_HOST_TEST
 extern void platform_test_hsw_endpoint_start(void);platform_test_hsw_endpoint_start();
#endif
 if(!hsw_host || !hsw_firmware || !mapped || !resource_mapped || !hsw_config_valid())return false;
 *e=(struct hwb_endpoint){0};uint64_t *v=e->v;
 v[HW_GPU]=pci_read_config32(gpu,0);v[HW_REV]=pci_read_config32(gpu,8);v[HW_SUB]=pci_read_config32(gpu,0x2c);
 v[HW_MMIO_LO]=pci_read_config32(gpu,0x10);v[HW_MMIO_HI]=pci_read_config32(gpu,0x14);
 v[HW_AP_LO]=pci_read_config32(gpu,0x18);v[HW_AP_HI]=pci_read_config32(gpu,0x1c);
 struct package_pci_snapshot pm;package_pci_read(&pm,conventional_read,(void *)gpu);
 if(pm.state!=1 || !(pm.flags&1))return false;
 v[HW_CMD]=pm.command;v[HW_PM]=pm.pm;
 v[HW_HOST]=pci_read_config32(hsw_host,0);v[HW_GGC]=pci_read_config32(hsw_host,0x50);
 v[HW_BDSM]=pci_read_config32(hsw_host,0xb0);v[HW_BGSM]=pci_read_config32(hsw_host,0xb4);v[HW_TOLUD]=pci_read_config32(hsw_host,0xbc);
 v[HW_GPU_GGC]=pci_read_config32(gpu,0x50);v[HW_GPU_BDSM]=pci_read_config32(gpu,0x5c);
 uint32_t pchid;if(!dependency_pch_valid(&pchid))return false;v[HW_PCH]=pchid;
 if(!hsw_safe_range(gpu_base,0x400000,false))return false;
 v[HW_MMIO_SAFE]=1;v[HW_FIRMWARE]=1;
 for(unsigned i=0;i<4;i++){v[HW_WELL0+i]=well_read(0x400+4*i);if(v[HW_WELL0+i]==UINT32_MAX || !(v[HW_WELL0+i]&(1u<<30)))return false;}
 v[HW_DISPARB]=well_read(0);if(v[HW_DISPARB]==UINT32_MAX)return false;
 struct backing_capture f={0};if(!backing_descriptor(&f))return false;
 for(unsigned i=0;i<9;i++){v[HW_CONTROL+i]=resource_read(backing_offsets[i]);if(v[HW_CONTROL+i]==UINT32_MAX)return false;}
 for(unsigned i=0;i<7;i++)v[HW_FB_COUNT+i]=f.fb[i];
 for(unsigned i=0;i<3;i++)v[HW_MEM_BASE+i]=f.entry[i];
 v[HW_PAGES]=f.pages;v[HW_ENTRIES]=f.entries;v[HW_BPP]=f.bpp;
 for(unsigned i=0;i<7;i++)v[HW_COLOR]|=(uint64_t)f.color[i]<<(8*i);
 v[HW_CLASS]=f.classification;v[HW_CONTIG]=f.contiguous;
 uint64_t stolen=v[HW_BDSM]&0xfff00000,bytes=((v[HW_GGC]>>3)&31)<<25;
 v[HW_STOLEN_RESERVED]=hsw_safe_range(stolen,bytes,true);
 for(unsigned i=0;i<4;i++)if(v[HW_WELL0+i]!=well_read(0x400+4*i))return false;
 return hsw_config_valid();
}
/* v4 slots and v5 table only. Each Haswell GGTT entry is four bytes. The page window
 * covers just the current batch. Never read padding in its last page. */
enum { HSW_SLOT_PAGES = 1056 + 128, HSW_SLOT0 = 0x250000, HSW_SLOT1 = 0x252000 };
static unsigned hsw_slot_page, hsw_slot_words, hsw_gt_reg;
static bool hsw_map(void *ctx,uint32_t off) {
 (void)ctx;uint64_t existing,kernel=vmm_kernel_address_space();
 if(!hsw_result.count || hsw_result.count>HWB_PTES)return false;
 uint64_t first=(0x200000+(hsw_result.offset/4096)*4)&~4095ull;
 uint64_t last=(0x200000+(hsw_result.offset/4096+hsw_result.count)*4-1)&~4095ull;
 if(hsw_window_live || hsw_window_poison || !kernel || vmm_current_address_space()!=kernel ||
    (off&4095) || (hsw_gt_reg ? off!=(hsw_gt_reg&~4095u) : hsw_slot_page ? off!=hsw_slot_page : (off!=0x100000 && !(hsw_cpu_control && off==0x101000) && (off<first || off>last || off>=0x400000))) ||
    !hsw_config_valid() || !hsw_safe_range(gpu_base,0x400000,false) ||
    vmm_virt_to_phys_in_space(kernel,HWB_VA,&existing))return false;
 hsw_window_pa=gpu_base+off;
 if(!vmm_map_page_in_space(kernel,HWB_VA,hsw_window_pa,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE)) {
  /* A failed mapper may have published a partial entry. Never retry/reuse it. */
  hsw_window_poison=true;return false;
 }
 hsw_window_live=true;return true;
}
static bool hsw_unmap(void *ctx) {
 (void)ctx;uint64_t pa=0,existing,kernel=vmm_kernel_address_space();
 if(!hsw_window_live || hsw_window_poison || vmm_current_address_space()!=kernel ||
    !vmm_unmap_page_in_space(kernel,HWB_VA,&pa) || pa!=hsw_window_pa ||
    vmm_virt_to_phys_in_space(kernel,HWB_VA,&existing)) {hsw_window_poison=true;return false;}
 hsw_window_live=false;return true;
}
static bool hsw_read(void *ctx,uint32_t off,uint32_t *v) {
 (void)ctx;
 if(!hsw_window_live || hsw_window_poison || vmm_current_address_space()!=vmm_kernel_address_space() ||
    (hsw_gt_reg && off!=hsw_gt_reg) ||
    (hsw_slot_page && off-hsw_slot_page>=4*hsw_slot_words) ||
    gpu_base+(off&~4095u)!=hsw_window_pa || (off&3) ||
    (hsw_window_pa==gpu_base+0x101000 && (!hsw_cpu_control || off!=0x101000)) ||
    (off>=0x100080 && off<0x101000 && (!hsw_linux_fences || off>=0x100100)))return false;
#ifdef SRVROS_PLATFORM_HOST_TEST
 extern uint32_t platform_test_hsw_read(unsigned);*v=platform_test_hsw_read(off);
#else
 *v=*(volatile const uint32_t *)(HWB_VA+(off&4095));
#endif
 return true;
}
static uint64_t hsw_now(void *ctx) {(void)ctx;return timer_monotonic_us();}
static void hsw_progress(void *ctx,unsigned phase) {(void)ctx;console_printf("hsw-backing-progress: pass=%u/2 full-vector%s%s; no input required\n",(uint64_t)phase+1,hsw_cpu_control?" + raw CPU TILECTL":"",hsw_linux_fences?" + Linux-model32 fences":"");}
static void hsw_b64(const uint8_t *bytes,unsigned n,char *data) {
 static const char abc[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";unsigned j=0;
 for(unsigned i=0;i<n;i+=3) {
  unsigned left=n-i;uint32_t v=(uint32_t)bytes[i]<<16;
  if(left>1)v|=(uint32_t)bytes[i+1]<<8;
  if(left>2)v|=bytes[i+2];
  data[j++]=abc[v>>18];data[j++]=abc[(v>>12)&63];data[j++]=left>1?abc[(v>>6)&63]:'=';data[j++]=left>2?abc[v&63]:'=';
 }
 data[j]=0;
}
static void hsw_report(void) {
 const struct hwb_result *r=&hsw_result;
 console_printf("hsw-backing: v=%u status=%u count=%u cap=1536 fences=%u upper=%s swizzle=partial maps=%u retained=%u offset=%u bytes=%u table=%u stolen=%u,%u limit_us=100000 writes=0 ownership=0\n",
 (uint64_t)r->version,(uint64_t)r->status,(uint64_t)r->count,(uint64_t)r->fences,r->version==3?"linux-model-32":"unknown",(uint64_t)r->maps,(uint64_t)r->retained,r->offset,r->bytes,r->table_bytes,r->stolen_base,r->stolen_end);
 static uint8_t bytes[HWB_PTES*4];static char data[HWB_PTES*4/3*4+5];
 for(unsigned phase=0;phase<2;phase++) {
  const struct hwb_sample *s=&r->sample[phase];unsigned n=0;
  for(unsigned i=0;i<HWB_WORDS;i++)hda_put(bytes,&n,s->endpoint.v[i],8);
  for(unsigned i=0;i<r->fences;i++)hda_put(bytes,&n,s->fence[i],8);
  hda_put(bytes,&n,s->begin,8);hda_put(bytes,&n,s->end,8);hda_put(bytes,&n,s->hash,8);
  hda_put(bytes,&n,s->reads,4);hda_put(bytes,&n,s->count,4);hda_put(bytes,&n,s->present,4);hda_put(bytes,&n,s->stolen,4);
  if(r->version>=2)hda_put(bytes,&n,s->tilectl,4);
  hsw_b64(bytes,n,data);console_printf("hsw-backing-meta: v=%u phase=%u data=%s\n",(uint64_t)r->version,(uint64_t)phase,data);
  n=0;for(unsigned i=0;i<s->count;i++)hda_put(bytes,&n,s->pte[i],4);
  hsw_b64(bytes,n,data);console_printf("hsw-backing-ptes: v=%u phase=%u data=%s\n",(uint64_t)r->version,(uint64_t)phase,data);
 }
}
static bool hsw_capture_bound(void) {
 struct hwb_io io={.linux_fences=hsw_linux_fences,.cpu_control=hsw_cpu_control,.endpoint=hsw_endpoint,.map=hsw_map,.unmap=hsw_unmap,.read=hsw_read,.now=hsw_now,.progress=hsw_progress};
 bool ok=hwb_capture(&hsw_result,&io);
 if(hsw_window_poison){hsw_result.retained=1;hsw_result.status=6;ok=false;}
 hsw_report();return ok;
}
/* Compare raw words while the display and PCI endpoints remain stable.
 * No PTE is followed. A nonzero invalid entry is still occupied. */
static uint32_t hsw_slots[2][HSW_SLOT_PAGES];
static bool hsw_slot_survey(void) {
 const struct hwb_sample *s=&hsw_result.sample[0];
 const uint64_t *v=s->endpoint.v;
 if(hsw_result.status!=1 || hsw_result.version!=3 || hsw_result.retained ||
    hsw_result.table_bytes!=0x200000 || hsw_result.offset || hsw_result.count!=1056 ||
    v[HW_WIDTH]!=1366 || v[HW_HEIGHT]!=768 || v[HW_PITCH]!=5632 ||
    v[HW_CONTROL]!=0x98004400 || v[HW_LINOFF] || v[HW_AP_LO]!=0xa000000c ||
    v[HW_MMIO_LO]!=0xb0000004 || !v[HW_STOLEN_RESERVED] || s->stolen!=1056 ||
    s->tilectl || (v[HW_DISPARB] & (3u<<13)) || s->fence[0]!=0x00fff02b00000001ull)return false;
 for(unsigned i=1;i<32;i++)if(s->fence[i]&1)return false;
 for(unsigned i=0;i<1056;i++)if(s->pte[i]!=0x8da00001u+i*4096u)return false;
 unsigned occupied[2]={0},present[2]={0},maps=0;
 uint64_t begin=hsw_now(NULL);
 for(unsigned pass=0;pass<2;pass++) {
  console_printf("hsw-slots-progress: read-only pass=%u/2 no input required\n",(uint64_t)pass+1);
  for(unsigned slot=0;slot<2;slot++) {
   struct hwb_endpoint e;
   if(!hsw_endpoint(NULL,&e))return false;
   for(unsigned i=0;i<HWB_WORDS;i++)if(e.v[i]!=v[i])return false;
   for(unsigned start=0;start<HSW_SLOT_PAGES;start+=1024) {
    hsw_slot_page=(slot?HSW_SLOT1:HSW_SLOT0)+start*4;
    hsw_slot_words=HSW_SLOT_PAGES-start;
    if(hsw_slot_words>1024)hsw_slot_words=1024;
    bool ok=hsw_map(NULL,hsw_slot_page);
    if(ok) {
     maps++;
     for(unsigned i=0;i<hsw_slot_words;i++) {
      uint32_t word;
      if(!hsw_read(NULL,hsw_slot_page+4*i,&word) || word==UINT32_MAX ||
         (pass && hsw_slots[slot][start+i]!=word)){ok=false;break;}
      if(!pass) {
       hsw_slots[slot][start+i]=word;
       occupied[slot]+=word!=0;
       present[slot]+=word&1;
      }
     }
     if(!hsw_unmap(NULL))ok=false;
    }
    hsw_slot_page=hsw_slot_words=0;
    uint64_t now=hsw_now(NULL);
    if(!ok || now<begin || now-begin>HWB_LIMIT_US)return false;
   }
  }
 }
 struct hwb_endpoint end;
 if(!hsw_endpoint(NULL,&end))return false;
 for(unsigned i=0;i<HWB_WORDS;i++)if(end.v[i]!=v[i])return false;
 uint64_t elapsed=hsw_now(NULL)-begin;
 if(!elapsed || elapsed>HWB_LIMIT_US || maps!=8 || hsw_window_live || hsw_window_poison)return false;
 console_printf("hsw-slots: v=1 pages=1184 passes=2 reads=4736 maps=8 retained=0 elapsed_us=%u occupied0=%u present0=%u occupied1=%u present1=%u writes=0 ownership=0\n",
    elapsed,(uint64_t)occupied[0],(uint64_t)present[0],(uint64_t)occupied[1],(uint64_t)present[1]);
 return true;
}
/* Survey only. Gen7.5 uses four-byte entries, but the shared interval
 * registry deliberately caps its managed address range at table_bytes/8.
 * Keep the full snapshot off the boot stack and compare words, not hashes. */
enum { HSW_ENTRIES=524288, HSW_BAR_PAGES=65536, HSW_REGISTRY_END=262144 };
static uint32_t hsw_snapshot[HSW_ENTRIES];

static bool hsw_table_page(unsigned pass,unsigned start) {
 hsw_slot_page=0x200000+4*start;
 hsw_slot_words=1024;
 bool ok=hsw_map(NULL,hsw_slot_page);
 if(ok) {
  for(unsigned i=0;i<1024;i++) {
   uint32_t word;
   unsigned index=start+i;
   unsigned a=index-(HSW_SLOT0-0x200000)/4,b=index-(HSW_SLOT1-0x200000)/4;
   if(!hsw_read(NULL,hsw_slot_page+4*i,&word) || word==UINT32_MAX ||
      (index<1056 && word!=hsw_result.sample[0].pte[index]) ||
      (a<HSW_SLOT_PAGES && word!=hsw_slots[0][a]) ||
      (b<HSW_SLOT_PAGES && word!=hsw_slots[1][b]) ||
      (pass && word!=hsw_snapshot[index])){ok=false;break;}
   if(!pass)hsw_snapshot[index]=word;
  }
  if(!hsw_unmap(NULL))ok=false;
 }
 hsw_slot_page=hsw_slot_words=0;
 return ok;
}

static void hsw_describe_range(unsigned start,unsigned end) {
 unsigned zero=0,invalid=0,same=0,run=0,longest=0,next=start,fit[2]={0},found=0;
 for(unsigned i=start;i<end;i++) {
  uint32_t word=hsw_snapshot[i];
  if(word) {
   invalid+=!(word&1);
   same+=word==hsw_snapshot[0];
   run=0;
   next=(i+64)&~63u;
  } else {
   zero++;
   if(++run>longest)longest=run;
   if(found<2 && i+1==next+HSW_SLOT_PAGES) {
    fit[found++]=next;
    next=(i+64)&~63u;
   }
  }
 }
 console_printf("hsw-range: start=%u end=%u zero=%u invalid=%u page0=%u longest=%u fit0=%u fit1=%u\n",
   (uint64_t)start,(uint64_t)end,(uint64_t)zero,(uint64_t)invalid,(uint64_t)same,
   (uint64_t)longest,(uint64_t)fit[0],(uint64_t)fit[1]);
}

static bool hsw_table_survey(void) {
 if(hsw_result.table_bytes!=sizeof hsw_snapshot || hsw_window_live || hsw_window_poison)return false;
 uint64_t elapsed[2];
 for(unsigned pass=0;pass<2;pass++) {
  console_printf("hsw-table-progress: pass=%u/2 read-only GGTT; no input required\n",(uint64_t)pass+1);
  uint64_t begin=hsw_now(NULL);
  for(unsigned start=0;start<=HSW_ENTRIES;start+=1024) {
   if(!(start%32768)) {
    struct hwb_endpoint e;
    if(!hsw_endpoint(NULL,&e))return false;
    for(unsigned i=0;i<HWB_WORDS;i++)if(e.v[i]!=hsw_result.sample[0].endpoint.v[i])return false;
   }
   if(start<HSW_ENTRIES && !hsw_table_page(pass,start))return false;
   elapsed[pass]=hsw_now(NULL)-begin;
   if(elapsed[pass]>2000000)return false;
  }
  if(!elapsed[pass] || hsw_window_live || hsw_window_poison)return false;
 }
 unsigned suffix=HSW_ENTRIES-1;
 while(suffix && hsw_snapshot[suffix-1]==hsw_snapshot[HSW_ENTRIES-1])suffix--;
 hsw_describe_range(HSW_BAR_PAGES,HSW_REGISTRY_END);
 hsw_describe_range(HSW_REGISTRY_END,HSW_ENTRIES);
 for(unsigned i=0;i<2;i++) {
  unsigned start=((i?HSW_SLOT1:HSW_SLOT0)-0x200000)/4;
  hsw_describe_range(start,start+HSW_SLOT_PAGES);
 }
 console_printf("hsw-table: v=1 entries=524288 passes=2 maps=1024 retained=0 us0=%u us1=%u suffix=%u last=%u writes=0 ownership=0\n",
                elapsed[0],elapsed[1],(uint64_t)suffix,(uint64_t)hsw_snapshot[HSW_ENTRIES-1]);
 return true;
}

/* Same PIPE_FRMCOUNT page used by the Pro81 driver.
 * Sample only with the inherited eDP path active. Never poll or ack. */
static bool hsw_route_sample(unsigned phase,uint32_t *frame,uint64_t *time) {
 resource_snapshot(phase);
 const struct display_resource_snapshot *r=&resources[phase];
 if(fault || r->state!=1 || (r->raw[3]>>30)!=3 || !(r->raw[7]>>31) ||
    (r->raw[7]&0x3000u) /* A_ON or A_ONOFF */ || !(r->raw[20]>>31) ||
    r->raw[8]!=hsw_result.sample[0].endpoint.v[HW_CONTROL])return false;
 for(unsigned i=0;i<4;i++)
  if(r->after[i]!=hsw_result.sample[0].endpoint.v[HW_WELL0+i])return false;
 *time=hsw_now(NULL);
 *frame=resource_read(0x70040);
 if(!graphics_access_valid())return false;
 for(unsigned i=0;i<4;i++)if(well_read(0x400+4*i)!=r->after[i])return false;
 return true;
}
static bool hsw_route_survey(void) {
 uint32_t frame[2];uint64_t time[2];
 if(!hsw_route_sample(0,frame,time) || !hsw_table_survey() ||
    !hsw_route_sample(1,frame+1,time+1) || time[1]<=time[0])return false;
 for(unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i++) {
  if(resources[0].raw[i]!=resources[1].raw[i])return false;
 }
 for(unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i+=2)
  console_printf("hsw-route-pair: i=%u a=%u b=%u\n",(uint64_t)i,
   (uint64_t)resources[0].raw[i],(uint64_t)resources[0].raw[i+1]);
 console_printf("hsw-route: v=1 matched=26 frame0=%u frame1=%u us=%u writes=0 ownership=0\n",
  (uint64_t)frame[0],(uint64_t)frame[1],time[1]-time[0]);
 return true;
}
/* Describe the already compared snapshot. No address is dereferenced.
 * Haswell CC[3] occupies bit 11, leaving only bits 10:4 for PA[38:32]. */
static void hsw_physical_report(void) {
 unsigned runs=0,absent=0,outside=0,first=HSW_ENTRIES,linear=0;
 for(unsigned i=0;i<HSW_ENTRIES;) {
  uint32_t base=hsw_snapshot[i];
  unsigned start=i;
  unsigned step=i+1<HSW_ENTRIES && (uint64_t)base+4096==hsw_snapshot[i+1]?4096:0;
  do {
   uint32_t word=hsw_snapshot[i];
   uint64_t pa=(word&0xfffff000u)|((uint64_t)(word&0x7f0)<<28);
   if(!(word&1))absent++;
   else if(pa<hsw_result.stolen_base || pa>=hsw_result.stolen_end) {
    if(!outside)first=i;
    outside++;
   }
   if(i==linear && (word&1) && pa==hsw_result.stolen_base+4096ull*i)linear++;
   i++;
  } while(i<HSW_ENTRIES && hsw_snapshot[i]==base+(uint64_t)(i-start)*step);
  if(runs++<48)
   console_printf("hsw-span: start=%u end=%u raw=%u step=%u\n",
                  (uint64_t)start,(uint64_t)i,(uint64_t)base,(uint64_t)step);
 }
 console_printf("hsw-physical: v=1 runs=%u absent=%u outside=%u first=%u linear=%u writes=0 ownership=0\n",
                (uint64_t)runs,(uint64_t)absent,(uint64_t)outside,(uint64_t)first,(uint64_t)linear);
}
#include <srvros/pmm.h>

/* A single covering descriptor is required. Report split/ambiguous as 9. */
static unsigned hsw_memory_kind(uint64_t pa,unsigned count) {
 const struct limine_memmap_response *m=memmap_request.response;
 uint64_t end=pa+4096ull*count;
 unsigned kind=9;
 if(!m || !m->entries || !m->entry_count || m->entry_count>4096)return 9;
 for(unsigned i=0;i<m->entry_count;i++) {
  const struct limine_memmap_entry *e=m->entries[i];
  if(!e || !e->length || e->base>UINT64_MAX-e->length)return 9;
  if(e->base>=end || e->base+e->length<=pa)continue;
  if(kind!=9 || e->base>pa || e->base+e->length<end || e->type>8)return 9;
  kind=e->type;
 }
 return kind;
}

enum { HSW_EXTERNAL_FIRST=8193, HSW_EXTERNAL_LIMIT=4096 };
/* Locate the first repeated page after the external run. The PMM tag
 * query accepts at most 4096 pages. Validate the entire suffix below. */
static unsigned hsw_external_pages(void) {
 for(unsigned n=0;n<=HSW_EXTERNAL_LIMIT;n++)
  if(hsw_snapshot[HSW_EXTERNAL_FIRST+n]==hsw_snapshot[0])return n;
 return 0;
}

static bool hsw_ram_report(uint64_t candidate[2]) {
 const unsigned first=HSW_EXTERNAL_FIRST,count=hsw_external_pages();
 if(count<2)return false; /* Require a demonstrable 4 KiB stride. */
 uint64_t lo=hsw_result.stolen_base,hi=hsw_result.stolen_end;
 uint32_t raw=hsw_snapshot[first];
 uint64_t external=(raw&0xfffff000u)|((uint64_t)(raw&0x7f0)<<28);
 uint64_t end=external+4096ull*count;
 if(hi-lo!=8192ull*4096 || lo<0x80000000ull || !external ||
    (external<hi && lo<end) || (raw&0x80f)!=1)return false;
 for(unsigned i=0;i<HSW_ENTRIES;i++) {
  uint64_t expected=lo+1;
  if(i<8192)expected+=4096ull*i;
  else if(i>=first && i<first+count)expected=raw+4096ull*(i-first);
  if(hsw_snapshot[i]!=expected)return false;
 }
 unsigned tags[PMM_FRAME_DMA+2]={0};
 for(unsigned i=0;i<count;i++) {
  unsigned tag=0;
  while(tag<=PMM_FRAME_DMA && !pmm_frame_has_tag(external+4096ull*i,(enum pmm_frame_tag)tag))tag++;
  tags[tag]++;
 }
 /* 8 MiB spacing exceeds the padded surface plus 128 guard pages.
  * The only references below 2 GiB can belong to the external interval. */
 candidate[0]=candidate[1]=0;
 unsigned found=0;
 for(uint64_t pa=0x10000000;pa<0x80000000 && found<2;pa+=0x800000) {
  if(pa<end && external<pa+4096ull*HSW_SLOT_PAGES)continue;
  if(hsw_memory_kind(pa,HSW_SLOT_PAGES)==LIMINE_MEMMAP_USABLE &&
     pmm_frames_have_tag(pa,HSW_SLOT_PAGES,PMM_FRAME_FREE))candidate[found++]=pa;
 }
 console_printf("hsw-ram: v=1 external=%u pages=%u kind=%u free=%u reserved=%u general=%u heap=%u pt=%u user=%u stack=%u dma=%u unknown=%u\n",
  external,(uint64_t)count,(uint64_t)hsw_memory_kind(external,count),(uint64_t)tags[0],(uint64_t)tags[1],
  (uint64_t)tags[2],(uint64_t)tags[3],(uint64_t)tags[4],(uint64_t)tags[5],
  (uint64_t)tags[6],(uint64_t)tags[7],(uint64_t)tags[8]);
 console_printf("hsw-free: pages=1184 a=%u b=%u allocated=0 writes=0 ownership=0\n",candidate[0],candidate[1]);
 return true;
}
#include "haswell_copy.inc"
#include "haswell_gt.inc"
bool platform_haswell_backing_run(bool cpu_control,bool linux_fences,bool slots,bool table,bool route,bool physical,bool ram,bool copy,bool flush,bool gt,bool opregion) {
 hsw_cpu_control=cpu_control;hsw_linux_fences=linux_fences;
 hsw_result=(struct hwb_result){.status=2,.version=linux_fences?3:cpu_control?2:1,.fences=linux_fences?32:HWB_FENCES};
 console_write("hsw-backing-progress: exact Air6,1 read-only identity/config preflight\n");
 if(opregion && !gt)return false;
 if(gt && !flush)return false;
 if(flush && !copy)return false;
 if(copy && !ram)return false;
 if(ram && !physical)return false;
 if(physical && !route)return false;
 if(route && !(table && slots && linux_fences && cpu_control))return false;
 if(!display_profile_is_air61_board()) {
  console_write("hsw-backing-progress: system/board mismatch; skipping display probe\n");
  hsw_report();return false;
 }
 const struct pci_device *candidate=NULL;
 for(uint64_t i=0;i<pci_device_count();i++) {
  const struct pci_device *p=pci_device_at(i);
  if(!p->bus && !p->device && !p->function && p->vendor_id==0x8086 && p->device_id==0x0a04)hsw_host=p;
  if(!p->bus && p->device==31 && !p->function && p->vendor_id==0x8086 && p->device_id==0x9c43)pch_device=p;
  if(!p->bus && p->device==2 && !p->function && p->vendor_id==0x8086 && p->device_id==0x0a26)candidate=p;
 }
 uint64_t base;
 if(!candidate || !hsw_host || !timer_reference_ready() ||
    !package_graphics_bar(pci_read_config32(candidate,0x10),pci_read_config32(candidate,0x14),pci_read_config16(candidate,4),&base) ||
    !hsw_safe_range(base,0x400000,false)) {hsw_report();return false;}
 gpu=candidate;gpu_base=base;
 if(!hsw_config_valid()){hsw_report();return false;}
 mapped=graphics_bind();hsw_firmware=mapped;
 if(!mapped){hsw_report();return false;}
 if(!hsw_capture_bound())return false;
 if(!slots)return !table;
 if(hsw_slot_survey()) {
  if(!table || (route ? hsw_route_survey() : hsw_table_survey())) {
   if(physical)hsw_physical_report();
   uint64_t runs[2];
   if(ram && !hsw_ram_report(runs)) {
    console_printf("hsw-ram: REFUSED layout first=%u pages=%u allocated=0 writes=0 ownership=0\n",
                   (uint64_t)HSW_EXTERNAL_FIRST,(uint64_t)hsw_external_pages());
    return false;
   }
   if(gt)return hsw_gt_trial(runs,opregion);
   if(copy)return hsw_copy_trial(runs,flush);
   return true;
  }
  console_printf("hsw-table: REFUSED retained=%u writes=0 ownership=0\n",(uint64_t)(hsw_window_poison || hsw_window_live));
  return false;
 }
 console_printf("hsw-slots: REFUSED retained=%u writes=0 ownership=0\n",(uint64_t)(hsw_window_poison || hsw_window_live));
 return false;
}
