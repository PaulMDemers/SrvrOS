/* Exact Air6,1 ASLS from the native v11 endpoint. Only the first page
 * containing the header/status words may be mapped. Never issue a request. */
#include <srvros/intel_gt_firmware.h>
enum { HSW_ASLS=0x8cd18190u, HSW_FW_PAGE=0x8cd18000u };
struct hsw_fw_context {
 uint64_t root;
 struct x86_cache_snapshot cache;
 unsigned checks;
};
static bool hsw_fw_guard(void *context) {
 struct hsw_fw_context *f=context;
 return f->root && f->root==vmm_kernel_address_space() &&
        f->root==vmm_current_address_space() && hsw_gt_guard(NULL);
}
static bool hsw_fw_endpoint(void *context,struct intel_fw_endpoint *out) {
 const struct limine_memmap_response *m=memmap_request.response;
 struct intel_gt_endpoint gt;
 if(!hsw_fw_guard(context) || !hsw_gt_endpoint(NULL,&gt) ||
    gt.asls!=HSW_ASLS || gt.swsci!=0x8000 || !m || !m->entries ||
    !m->entry_count || m->entry_count>4096)return false;
 *out=(struct intel_fw_endpoint){.asls=gt.asls,.swsci=gt.swsci};
 for(unsigned i=0;i<m->entry_count;i++) {
  const struct limine_memmap_entry *e=m->entries[i];
  if(!e || !e->length || e->base>UINT64_MAX-e->length)return false;
  if(e->base>=HSW_ASLS+8192ull || e->base+e->length<=HSW_FW_PAGE)continue;
  if(out->length || e->type!=LIMINE_MEMMAP_ACPI_NVS ||
     e->base>HSW_FW_PAGE || e->base+e->length<HSW_ASLS+8192ull)return false;
  out->base=e->base;out->length=e->length;out->type=e->type;
 }
 return out->length!=0;
}
static bool hsw_fw_wb(struct hsw_fw_context *f) {
#ifdef SRVROS_PLATFORM_HOST_TEST
 extern bool platform_test_fw_wb(void);
 if(!platform_test_fw_wb())return false;
#else
 const struct x86_cache_io io={NULL,read_cpu,read_msr,hsw_now};
 struct x86_cache_snapshot s;
 unsigned m,p,e;
 if(!x86_cache_snapshot(&s,&io) || s.cpu.signature!=0x40651 || s.cpu.physical_bits!=39 ||
    (f->checks && !x86_cache_equal(&s,&f->cache)) ||
    !x86_cache_page(&s,HSW_FW_PAGE,0,&m,&p,&e) || m!=6 || p!=6 || e!=6)return false;
 f->cache=s;
#endif
 f->checks++;
 return true;
}
static bool hsw_fw_map(void *context,uint64_t pa) {
 struct hsw_fw_context *f=context;
 uint64_t old;
 if(pa!=HSW_FW_PAGE || !hsw_fw_guard(f) || !hsw_fw_wb(f) ||
    vmm_virt_to_phys_in_space(f->root,HWB_VA,&old))return false;
 hsw_window_pa=pa;
 if(!vmm_map_page_in_space(f->root,HWB_VA,pa,VMM_PAGE_NO_EXECUTE)) {
  hsw_window_poison=true;
  return false;
 }
 hsw_window_live=true;
 return true;
}
static bool hsw_fw_read(void *context,uint32_t off,uint32_t *out) {
 struct hsw_fw_context *f=context;
 uint64_t pa;
 unsigned i=0;
 while(i<INTEL_FW_WORDS && off!=intel_fw_offsets[i])i++;
 if(i==INTEL_FW_WORDS || !hsw_window_live || hsw_window_poison ||
    hsw_window_pa!=HSW_FW_PAGE || f->root!=vmm_current_address_space() ||
    !vmm_virt_to_phys_in_space(f->root,HWB_VA,&pa) || pa!=HSW_FW_PAGE)return false;
#ifdef SRVROS_PLATFORM_HOST_TEST
 extern uint32_t platform_test_fw_word(unsigned);
 *out=platform_test_fw_word(i);
#else
 *out=*(volatile const uint32_t *)(HWB_VA+(HSW_ASLS-HSW_FW_PAGE)+off);
#endif
 return *out!=UINT32_MAX;
}
#ifdef SRVROS_AIR61_WAKE_ONCE
static bool hsw_fw_idle,hsw_fw_repeat;
#endif
static bool hsw_opregion(const struct intel_gt_endpoint *gt) {
 struct hsw_fw_context f={.root=vmm_kernel_address_space()};
 struct intel_fw_result r={0};
 const struct intel_fw_io io={&f,hsw_fw_guard,hsw_fw_endpoint,hsw_fw_map,hsw_fw_read,hsw_unmap,hsw_now};
 if(gt->asls!=HSW_ASLS || gt->swsci!=0x8000 || !intel_fw_observe(&r,&io) ||
    !hsw_fw_guard(&f) || !hsw_fw_wb(&f)) {
  console_printf("hsw-opregion: REFUSED status=%u maps=%u retained=%u checks=%u reads=%u,%u writes=0 ownership=0\n",
   (uint64_t)r.status,(uint64_t)r.maps,(uint64_t)(hsw_window_live || hsw_window_poison),
   (uint64_t)f.checks,(uint64_t)r.sample[0].reads,(uint64_t)r.sample[1].reads);
  return false;
 }
 const uint32_t *w=r.sample[0].words;
#ifdef SRVROS_AIR61_WAKE_ONCE
 hsw_fw_idle=gt->mmio==0xb0000000 && r.endpoint.base==0x8cd14000 &&
             r.endpoint.length==0x3f000 && w[5]==0x02000000 && w[6]==31 &&
             r.sample[0].reads==13 && r.sample[1].reads==13;
 for(unsigned i=7;i<INTEL_FW_WORDS;i++)if(w[i])hsw_fw_idle=false;
 if(hsw_fw_repeat)return hsw_fw_idle;
#endif
 console_printf("hsw-opregion: v=1 base=%u length=%u version=%u boxes=%u reads=%u fields=%u,%u,%u,%u,%u,%u maps=2 checks=3 retained=0 writes=0 ownership=0\n",
  r.endpoint.base,r.endpoint.length,(uint64_t)w[5],(uint64_t)w[6],(uint64_t)r.sample[0].reads,
  (uint64_t)w[7],(uint64_t)w[8],(uint64_t)w[9],(uint64_t)w[10],(uint64_t)w[11],(uint64_t)w[12]);
 return true;
}
