/* Execute the actual native read-only adapter against a modeled PCI/VMM bus.
 * No assertion below represents native device acceptance. */
#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static bool intel_stolen_test_alias(uint64_t,uint64_t,uint64_t);
static bool intel_stolen_test_read(uint32_t,uint32_t *);
static uint64_t fixture_flags;
#include <srvros/intel_bdw_private_vm.h>
static _Alignas(4096) struct {
 uint32_t global[7*1024];
 struct bdw_private_vm_image vm;
} dma_image;
#define command_ram dma_image.global
static bool dma_live;
static void intel_stolen_test_flush(volatile unsigned char *address,unsigned line)
{
 assert(dma_live && line<sizeof(dma_image)/64 && address==(unsigned char *)&dma_image+line*64);
}
static uint64_t intel_stolen_test_irq_save(void) {
 uint64_t saved=fixture_flags;
 fixture_flags&=~(1ull<<9);
 return saved;
}
static void intel_stolen_test_irq_restore(uint64_t flags) {fixture_flags=flags;}
#define SRVROS_INTEL_STOLEN_CAPTURE
#define SRVROS_INTEL_STOLEN_HOST_TEST
#ifndef SRVROS_STOLEN_ADAPTER_FILE
#define SRVROS_STOLEN_ADAPTER_FILE "../kernel/src/drivers/intel_stolen_probe.c"
#endif
#include SRVROS_STOLEN_ADAPTER_FILE

enum fault {PROFILE=1,SNAPSHOT,REVALIDATE,CLEAN,SYNC,ACQUIRE,HELD,ROOT,CLAIM,PCI,CACHE,ALIAS,MAP,UNMAP,READ,CLOCK,RELEASE,PROGRESS,SOLE_ROOT,PHYSICAL_UNMAPPED,PIN,GUARD_BEGIN,GUARD_CHECK,GUARD_CLOSE,UNPIN,FAULT_COUNT};
static struct {
 unsigned calls[FAULT_COUNT],which,at,cases,reads,maps,unmaps;
 uint64_t physical,clock;
 unsigned pinned;
 bool mapped,held,report,guard_live;
 unsigned mode,deferred,tag_queries;
} model;
static struct pci_device devices[2]={{.device=0},{.device=2}};
static struct limine_memmap_entry entry;
static struct limine_memmap_entry table_ram,target_reserved;
static struct limine_memmap_entry *entries[]={&entry,&table_ram,&target_reserved,NULL};
static struct limine_memmap_response memory;
volatile struct limine_memmap_request memmap_request;
static const char *command="srvros.storage=ram srvros.workspace-volume=37d8c5d0 srvros.desktop-release=0123456789abcdef srvros.capture=intel-display srvros.intel-backing=read-only srvros.intel-cache=read-only srvros.intel-window=read-only srvros.intel-stolen=read-only srvros.capture-failure=reboot";
static bool fault(unsigned which) {return ++model.calls[which]==model.at && model.which==which;}
static void reset(void) {
 fixture_flags=1ull<<9;
 unsigned cases=model.cases;memset(&model,0,sizeof(model));model.cases=cases;model.clock=1000;
 memset(&stolen,0,sizeof(stolen));
 entry=(struct limine_memmap_entry){.base=0xc0000000,.length=0x1000000,.type=LIMINE_MEMMAP_RESERVED};
 table_ram=(struct limine_memmap_entry){.base=0x1000,.length=0x8b7ff000,.type=LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE};
 target_reserved=(struct limine_memmap_entry){.base=0x8b800000,.length=0x4800000,.type=LIMINE_MEMMAP_RESERVED};
 memory=(struct limine_memmap_response){.entry_count=3,.entries=entries};memmap_request.response=&memory;
}
bool timer_reference_ready(void) {return true;}
uint64_t timer_monotonic_us(void) {
 if((model.mode==41 && stolen.guard.acquired && !stolen.guard.checked) ||
    (model.mode==42 && stolen.guard.checked && !stolen.guard.closed))return model.clock+=STOLEN_CENSUS_US+1;
 if(fault(CLOCK)) {
 if(model.mode==1)return 0;
 if(model.mode==2)return 1000;
 model.clock+=STOLEN_CENSUS_US+1;return model.clock;
 }return ++model.clock;}
bool intel_scanout_trial_profile(struct scanout_profile *p) {
 if(fault(PROFILE))return false;
 *p=(struct scanout_profile){.width=1440,.height=900,.pitch=6144};if(model.mode==10)p->width++;return true;
}
bool intel_window_handoff_snapshot(struct scanout_handoff_snapshot *s) {
 if(fault(SNAPSHOT))return false;
 *s=(struct scanout_handoff_snapshot){.mmio=0xc0000000,.aperture=0xb0000000,.aperture_bytes=0x10000000,.fence_end=0x2200000,.first=8704,.pages=16};
 for(unsigned i=0;i<16;i++)s->original[i]=0x8e201001ull+4096ull*i;
 if(model.mode==11)s->original[5]^=4096;
 if(model.mode==12)s->assurances=31;
 if(model.mode==13)s->pages=15;
 if(model.mode==14)s->fence_end-=4096;
 if(model.mode==15)s->aperture_bytes/=2;
 if(model.mode==16)s->mmio+=4096;
 return true;
}
bool intel_window_handoff_revalidate(const struct scanout_handoff_snapshot *s) {assert(s==&stolen.source && model.held && !model.mapped);return !fault(REVALIDATE);}
bool intel_window_handoff_clean(void) {return !fault(CLEAN);}
bool workspace_log_stolen_progress(const char *data,uint64_t length) {
 assert(!model.mapped && !stolen.uncertain && length && length<4096);
 assert(!strncmp(data,"laptop-capture: boot options=",27));
 assert(strstr(data,"intel-stolen: progress v=1 seq="));
 assert(model.held==(stolen.acquired && !stolen.released));
 if(stolen.trace[(stolen.sequence-1)%16].step==15)assert(stolen.cache_checks==1 && !model.maps && !model.reads);
 if(stolen.trace[(stolen.sequence-1)%16].step==18)assert(stolen.preflight && model.maps==1 && model.unmaps==1 && !model.reads);
 if(model.mode==31 && stolen.phase==1)model.clock+=STOLEN_CENSUS_US+1;
 return !fault(PROGRESS);
}
bool console_sync(void) {return !fault(SYNC);}
bool display_access_acquire(uint64_t owner,struct display_access_token *t) {
 assert(!model.held && owner);if(fault(ACQUIRE))return false;
 *t=(struct display_access_token){1,owner};model.held=true;return true;
}
bool display_access_held(const struct display_access_token *t) {return t && model.held && t->owner==stolen.exclusion.owner && t->epoch==stolen.exclusion.epoch && !fault(HELD);}
bool display_access_pinned(const struct display_access_token *t) {return display_access_held(t) && model.pinned;}
bool display_access_release(const struct display_access_token *t,bool clean) {assert(t==&stolen.exclusion && clean && !model.mapped && !model.pinned && !model.guard_live);if(fault(RELEASE))return false;model.held=false;return true;}
bool display_access_pin(const struct display_access_token *t) {
 assert(t && t->epoch==stolen.exclusion.epoch && t->owner==stolen.exclusion.owner && model.held);
 if(fault(PIN))return false;
 ++model.pinned;return true;
}
bool display_access_unpin(const struct display_access_token *t) {
 assert(t && t->epoch==stolen.exclusion.epoch && t->owner==stolen.exclusion.owner && model.held && model.pinned && (!model.guard_live || (t!=&stolen.exclusion && model.pinned>1)));
 if(fault(UNPIN))return false;
 --model.pinned;return true;
}
bool vmm_reserved_guard_begin(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *pair,unsigned count,unsigned bits,const struct vmm_alias_ram *ram,
 unsigned ranges,struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 assert(g==&stolen.guard.owner && !g->object && model.pinned && !model.guard_live && root==stolen.root && bits==39);
 assert(count==2 && pair[0].physical==stolen.cpu.span[0].physical && pair[1].physical==stolen.cpu.span[1].physical);
 assert(pair[0].pages==1536 && pair[1].pages==1536 && ram==stolen.cpu.ram && ranges==stolen.cpu.ram_count);
 assert(out==&stolen.guard.inventory[0] && d==&stolen.guard.detail);
 g->object=g;g->epoch=1;
 if(fault(GUARD_BEGIN)){d->walk.reason=VMM_ALIAS_MODE;return false;}
 model.guard_live=true;*out=(struct vmm_alias_inventory){.tables=9,.entries=4608};return true;
}
bool vmm_reserved_guard_begin_register_window(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *pair,unsigned count,unsigned bits,const struct vmm_alias_ram *ram,
 unsigned ranges,uint64_t page,uint64_t backing,uint64_t reg,struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 assert(stolen.range.selected && page==0xb2200000 && backing==0x8b811000 && reg==stolen.source.mmio+0x811000);
 if(model.mode==55) {
  d->walk.reason=VMM_ALIAS_PRESENT;d->physical=page;d->bytes=0x200000;
  return false;
 }
 return vmm_reserved_guard_begin(g,root,pair,count,bits,ram,ranges,out,d);
}
bool vmm_reserved_guard_begin_submission_window(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *pair,unsigned count,unsigned bits,const struct vmm_alias_ram *ram,
 unsigned ranges,uint64_t page,uint64_t backing,uint64_t reg,const uint64_t *ports,unsigned n,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(stolen.import.selected && !stolen.import.submission) {
  const uint64_t expected[]={0xc0002000,0xc0012000,0xc001c000,0xc001a000,0xc0022000,
       0xc0014000,0xc006e000,0xc0065000,0xb2200000,0x8b811000};
  assert(n==10 && !memcmp(ports,expected,sizeof(expected)) && page==0xb3003000 &&
         backing==0x8b818000 && reg==0xc0818000);
  return vmm_reserved_guard_begin(g,root,pair,count,bits,ram,ranges,out,d);
 }
 const uint64_t expected[]={0xc0002000,0xc0012000,0xc001c000,0xc001a000,0xc0022000,0xc0014000,0xc006e000,0xc0065000,0xb2201000,0xb2202000,0xb2203000,0xb2204000};
 assert(n==12 && !memcmp(ports,expected,sizeof(expected)));
 return vmm_reserved_guard_begin_register_window(g,root,pair,count,bits,ram,ranges,page,backing,reg,out,d);
}
bool vmm_reserved_guard_io_page_held(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page) {
 return model.mode!=62 && !(fixture_flags&(1ull<<9)) && model.guard_live && g==&stolen.guard.owner && root==stolen.root &&
        page==(stolen.import.selected && !stolen.import.submission ? 0xb3003000 : 0xb2200000);
}
bool vmm_reserved_guard_register_window_held(const struct vmm_reserved_guard *g,uint64_t root,
                                             uint64_t aperture,uint64_t backing,uint64_t reg) {
 return backing==0x8b818000 && reg==0xc0818000 && vmm_reserved_guard_io_page_held(g,root,aperture);
}
bool vmm_reserved_guard_exclude_io_range(const struct vmm_reserved_guard *g,uint64_t root,uint64_t first,unsigned pages) {
 assert(stolen.import.imported && model.pinned && !model.mapped && stolen.owned_page.reader_words==26 &&
        first==0xc0071000 && pages==2 && vmm_reserved_guard_io_page_held(g,root,0xb3003000));
 return model.mode!=87;
}
bool vmm_reserved_guard_excludes_io_page(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page) {
 assert(stolen.import.selected && !stolen.import.submission);
 if(!vmm_reserved_guard_io_page_held(g,root,0xb3003000))return false;
 if(stolen.owned_page.reader_pages==2 && (page==0xc0071000 || page==0xc0072000))return true;
 if(model.mode==85 && stolen.owned_page.conflicts==2 && page==0xc006e000)return false;
 const uint64_t expected[]={0xc0002000,0xc0012000,0xc001c000,0xc001a000,0xc0022000,
       0xc0014000,0xc006e000,0xc0065000,0xb2200000,0x8b811000};
 for(unsigned i=0;i<10;i++)if(expected[i]==page)return true;
 return false;
}
bool vmm_reserved_guard_check(struct vmm_reserved_guard *g,struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 assert(g==&stolen.guard.owner && g->object==g && model.guard_live && model.pinned && out==&stolen.guard.inventory[1] && d==&stolen.guard.detail);
 if(fault(GUARD_CHECK)){d->walk.reason=VMM_ALIAS_MODE;return false;}
 *out=(struct vmm_alias_inventory){.tables=9,.entries=4608};return true;
}
bool vmm_reserved_guard_close(struct vmm_reserved_guard *g,struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 assert(g==&stolen.guard.owner && model.guard_live && model.pinned && out==&stolen.guard.inventory[2] && d==&stolen.guard.detail);
 if(fault(GUARD_CLOSE)){d->walk.reason=VMM_ALIAS_MODE;return false;}
 model.guard_live=false;*out=(struct vmm_alias_inventory){.tables=9,.entries=4608};return true;
}
#define FIXTURE_COMMAND_PA 0x2800000ull
uint64_t pmm_alloc_frames_tagged(uint64_t count,enum pmm_frame_tag tag) {
 assert(count==TAIL_DMA_PAGES && tag==PMM_FRAME_DMA && !dma_live && model.guard_live);
 if(model.mode==73)return 0;
 dma_live=true;
 memset(&dma_image,0x55,sizeof(dma_image));
 return FIXTURE_COMMAND_PA;
}
void *pmm_phys_to_virt(uint64_t physical) {
 assert(dma_live);
 if(physical==FIXTURE_COMMAND_PA+sizeof(command_ram))return &dma_image.vm;
 assert(physical==FIXTURE_COMMAND_PA);
 return &dma_image;
}
/* Replay the hardware walk from the recorded physical directory. Decode the
 * five batch addresses independently of the production image constructor. */
static uint64_t fixture_walk(unsigned va,bool write) {
 const uint64_t base=FIXTURE_COMMAND_PA+sizeof(command_ram);
 assert(stolen.command_tail.pdp0==base+8*4096);
 unsigned directory=va>>21, leaf=(va>>12)&511;
 uint64_t pd=dma_image.vm.tables[1][directory];
 if(!pd)return 0;
 assert(pd==(base+7*4096+0x1b));
 uint64_t pte=dma_image.vm.tables[0][leaf];
 if(!(pte&1) || (write && !(pte&2)))return 0;
 assert((pte&0x18)==0x18);
 return (pte&~4095ull)+(va&4095);
}
static void fixture_private_commands(void) {
 uint64_t base=FIXTURE_COMMAND_PA+sizeof(command_ram);
 assert((stolen.command_tail.descriptor&4095)==0x10d && command_ram[0]==0x18800101 &&
        command_ram[1]==0x1700 && !command_ram[2] && !command_ram[3] && !command_ram[4] && !command_ram[5] && command_ram[2048+7]==24);
 const uint64_t nonce=(stolen.command_tail.token.epoch<<8)|2;
 uint32_t *first=&dma_image.vm.commands[0x700/4];
 const uint32_t expected[]={0x10200003,0x3000,0,(uint32_t)~nonce,(uint32_t)(~nonce>>32),
                            0x13004003,0x3040,0,(uint32_t)nonce,(uint32_t)(nonce>>32),0,0x05000000};
 assert(fixture_walk(command_ram[1],false)==base+0x700 && !memcmp(first,expected,sizeof(expected)));
 assert(fixture_walk(first[1],true)==base+8192 && fixture_walk(first[6],true)==base+8192+64);
 first[11]=0;
 assert(!intel_bdw_marker_vm_verify(&dma_image.vm,base,stolen.command_tail.token.epoch));
 first[11]=expected[11];
 for(unsigned pd=0;pd<4;pd++) {
  assert(command_ram[2048+51-pd*4]==stolen.command_tail.pdp0+pd*4096 && !command_ram[2048+49-pd*4]);
  if(pd)for(unsigned i=0;i<512;i++)assert(!dma_image.vm.tables[pd+1][i]);
 }
 assert(!fixture_walk(0,false) && !fixture_walk(0x8000,false) &&
        !fixture_walk(0x200000,false) && !fixture_walk(0x1000,true));
 for(unsigned i=0;i<512;i++) {
  if(i!=1 && i!=3)assert(!dma_image.vm.tables[0][i]);
 }
 dma_image.vm.tables[0][7]=((base+6*4096)|0x19);
 assert(!intel_bdw_marker_vm_verify(&dma_image.vm,base,stolen.command_tail.token.epoch));
 dma_image.vm.tables[0][7]=0;
 assert(intel_bdw_marker_vm_verify(&dma_image.vm,base,stolen.command_tail.token.epoch));
 /* The caller is returning the CPU frames. Now exercise the separate five-engine image. */
 assert(intel_bdw_private_vm_build(&dma_image.vm,base,stolen.command_tail.token.epoch));
 for(unsigned e=0;e<5;e++) {
  assert(fixture_walk(0x1000+256*e,false)==base+256*e);
  uint32_t *batch=&dma_image.vm.commands[64*e];
  uint64_t marker=(stolen.command_tail.token.epoch<<8)|(e+1);
  if(e==0)assert(batch[0]==0x7a000004);
  else assert(batch[0]==0x13004003);
  unsigned dst=e?batch[1]:batch[2];
  assert(fixture_walk(dst,true)==base+(1+e)*4096+64);
  assert((e?batch[3]:batch[4])==(uint32_t)marker);
  unsigned wait=e?6:16;
  assert(fixture_walk(batch[wait+2],false)==base+6*4096);
  assert(!fixture_walk(batch[wait+2],true));
  assert(batch[wait+10]==0x05000000);
 }
 /* Decode the alternate RCS entry independently. All eight copies must use
  * private addresses, after RENDER_START and before the final PIPE_CONTROL. */
 const uint32_t *gather=&dma_image.vm.commands[0x500/4];
 assert(fixture_walk(0x1500,false)==base+0x500);
 assert(!memcmp(gather,dma_image.vm.commands,10*sizeof(*gather)));
 unsigned index=10;
 for(unsigned peer=1;peer<5;peer++) {
  for(unsigned half=0;half<8;half+=4) {
   const uint32_t *copy=gather+index;
   assert(copy[0]==0x17000003 && !copy[2] && !copy[4]);
   assert(fixture_walk(copy[1],true)==base+4096+256+8*(peer-1)+half);
   assert(fixture_walk(copy[3],false)==base+(1+peer)*4096+64+half);
   index+=5;
  }
 }
 assert(!memcmp(gather+index,dma_image.vm.commands+10,17*sizeof(*gather)));
 /* A peer high-half read redirected to its low half must invalidate the image. */
 uint32_t *source=&dma_image.vm.commands[0x500/4+10+5+3];
 uint32_t original=*source;
 *source=original-4;
 assert(!intel_bdw_private_vm_verify(&dma_image.vm,base,stolen.command_tail.token.epoch));
 *source=original;
 assert(intel_bdw_private_vm_verify(&dma_image.vm,base,stolen.command_tail.token.epoch));
}
void pmm_free_frame_range(uint64_t physical,uint64_t count) {
 assert(physical==FIXTURE_COMMAND_PA && count==TAIL_DMA_PAGES && dma_live && stolen.command_tail.returned);
 if(model.mode==66){
  fixture_private_commands();
  assert(stolen.command_tail.planned[6].physical==physical+6*4096);
  assert(stolen.command_tail.planned[6].gpu_address==(stolen.command_tail.manifest.first+6ull)*4096);
  for(unsigned i=0;i<1024;i++)assert(command_ram[6*1024+i]==0);
 }
 dma_live=false;
}
bool vmm_diagnostic_kernel_alias(uint64_t root,uint64_t va,uint64_t pa,uint32_t pages,unsigned bits,
                                 struct vmm_alias_observation *alias,struct vmm_range_observation *detail) {
 assert(root==0x1000 && va==(uintptr_t)command_ram && pa==FIXTURE_COMMAND_PA && pages==TAIL_DMA_PAGES && bits==39 &&
        dma_live && model.guard_live && !(fixture_flags&(1ull<<9)) && !detail);
 *alias=(struct vmm_alias_observation){.pages=TAIL_DMA_PAGES,.leaves=1,.writable=1,.leaf_sizes=2,.pat_index=model.mode==74?3u:0u};
 return true;
}
bool pmm_frame_has_tag(uint64_t physical,enum pmm_frame_tag tag) {
 if(tag==PMM_FRAME_RESERVED && physical==0x8b811000) {
  assert(stolen.import.selected && !stolen.import.submission && model.pinned);return true;
 }
 if(tag==PMM_FRAME_DMA)return dma_live && physical>=FIXTURE_COMMAND_PA && physical<FIXTURE_COMMAND_PA+sizeof(dma_image);
 assert(tag==PMM_FRAME_RESERVED && physical>=0x8e201000 && physical<0x8ee01000 && !(physical&4095));
 assert(physical==0x8e201000+4096ull*model.tag_queries);
 ++model.tag_queries;
 return !(model.mode==36 && model.tag_queries==model.at);
}
bool vmm_diagnostic_kernel_physical_unmapped(uint64_t root,const struct vmm_physical_span *spans,unsigned count,unsigned bits,
 const struct vmm_alias_ram *ram,unsigned ram_count,struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 assert(model.held && !model.mapped && root==0x1000 && count==2 && bits==39);
 assert(spans[0].physical==0x8e201000 && spans[1].physical==0x8e801000 && spans[0].pages==1536 && spans[1].pages==1536);
 assert(ram==stolen.cpu.ram && ram_count>=1 && ram[0].base==0x1000 && ram[0].length==0x8b7ff000);
 assert(out==&stolen.cpu.inventory && d==&stolen.cpu.detail && model.tag_queries==3072);
 if(fault(PHYSICAL_UNMAPPED) || model.mode==39){d->walk.reason=VMM_ALIAS_MODE;return false;}
 if(model.mode==38) {
  *d=(struct vmm_unmapped_detail){.walk={.reason=VMM_ALIAS_PRESENT,.level=4},.prefix={.tables=4,.entries=1796,.leaves=1},
   .virtual_base=0xffff800000000000ull,.physical=0x8e201000,.bytes=4096,.entry=0x8e201003};return false;
 }
 *out=(struct vmm_alias_inventory){.tables=9,.entries=4608};return true;
}
uint64_t vmm_current_address_space(void) {return fault(ROOT)?(model.mode==32?0:0x2000):0x1000;}
uint64_t vmm_kernel_address_space(void) {return 0x1000;}
bool vmm_diagnostic_sole_kernel_root_observe(uint64_t root,struct vmm_range_observation *out) {
 assert(root==0x1000 && out==&stolen.root_observation);
 bool ok=!fault(SOLE_ROOT);
 *out=(struct vmm_range_observation){.phase=ok?4:1,.reason=ok?0:VMM_RANGE_CURRENT,.detail=ok?0:24};
 return ok;
}
uint64_t pci_device_count(void) {return 2;}
const struct pci_device *pci_device_at(uint64_t i) {return i<2?&devices[i]:NULL;}
bool intel_boot_check(unsigned client,const struct pci_device *gpu) {assert(client==INTEL_BOOT_OBSERVER && gpu==&devices[1]);return !fault(CLAIM);}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t offset) {
 if(fault(PCI))return offset==4?0:UINT32_MAX;
 bool gpu=p==&devices[1];assert(gpu || p==&devices[0]);
 switch(offset) {
 case 0:return gpu?0x16268086:0x16048086;
 case 4:return (1u<<20)|7;
 case 8:return 0x03000009;
 case 0x34:return 0x90;
 case 0x90:return model.mode==43?0:0xd005;
 case 0xd0:return 0x02a401;
 case 0xa4:return 0x03060013;
 case 0xa8:return model.mode==44 && stolen.handoff.config_reads[0]==11?0x100:0;
 case 0xfc:return (model.mode==52 && stolen.range.fences==64)?0x8ad04190:0x8ad03190;
 case 0xe8:return 0x8000;
 case 0x10:return 0xc0000004;
 case 0x14:return 0;
 case 0x2c:return 0x011b106b;
 case 0x50:return 0x2c1;
 case 0x5c:case 0xb0:return 0x8c000001;
 case 0xb4:return 0x8b800001;
 case 0xbc:return 0x90000001;
 default:assert(false);return 0;
 }
}
bool intel_cache_probe_owned_pte_uc(uint64_t page) {
 assert(stolen.import.selected && !stolen.import.submission && model.guard_live);
 return page==0xc0818000;
}
bool intel_cache_probe_context(struct x86_cache_snapshot *s) {
 if(fault(CACHE))return false;
 *s=(struct x86_cache_snapshot){.cpu={.vendor={0x756e6547,0x49656e69,0x6c65746e},.features=0x11000,.physical_bits=39},.pat=0x0007040600070406ull,.cap=0x402,.count=2,.base={0xb0000001,0xc0000000},.mask={0x7ff0000800ull,0x7ff0000800ull},.def_type=0x806,.status=CACHE_OBSERVED};
 if(model.mode==35){s->cap=0x403;s->count=3;s->base[2]=0x8e400000;s->mask[2]=0x7fffe00800ull;}
 if(model.mode==40 && stolen.cpu.pmm_checks==3072)++s->cpu.signature;
 if(model.mode==3 && model.calls[CACHE]>1)++s->cpu.signature;
 if(model.mode==27)s->pat|=7ull<<24;
 if(model.mode==28)s->mask[1]=0;
 if(model.mode==29)s->pat|=4ull<<24;
 return true;
}
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t physical,uint64_t flags) {
 assert(root==0x1000 && va==STOLEN_VA && !model.mapped && model.held);
 assert(flags==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH));
 assert(physical>=0xc0000000 && physical<0xc1000000);
 bool fail=fault(MAP);
 if(fail && model.mode!=4)return false;
 model.mapped=true;model.physical=physical+(model.mode==7?4096:0);++model.maps;return !fail;
}
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *physical) {
 assert(root==0x1000 && va==STOLEN_VA);if(!model.mapped)return false;
 *physical=model.physical;return true;
}
bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *physical) {
 assert(root==0x1000 && va==STOLEN_VA && model.mapped);
 if(fault(UNMAP))return false;
 *physical=model.physical+(model.mode==8?4096:0);model.mapped=false;++model.unmaps;return true;
}
static bool intel_stolen_test_alias(uint64_t root,uint64_t va,uint64_t physical) {
 assert(root==0x1000 && va==STOLEN_VA && physical==model.physical && model.mapped);
 return !fault(ALIAS);
}
static bool intel_stolen_test_read(uint32_t offset,uint32_t *out) {
 assert(model.mapped && model.physical==0xc0000000ull+(offset&~4095u));
 assert(stolen.preflight && model.unmaps>=1);
 if(fault(READ))return false;
 ++model.reads;
 if(offset>=0x71000 && offset<0x73000)assert(!model.guard_live || !stolen.owned_page.reader_pages);
 if(model.mode==86 && stolen.guard.closed && offset==0x71080){*out=1;return true;}
 if(stolen.command_tail.samples==2 && stolen.import.returned &&
    offset==0x800000u+(stolen.command_tail.manifest.first+COMMAND_PAGES-1)*8) {
  if(model.mode==68){*out=(uint32_t)(stolen.command_tail.dma_base+6*4096)|1;return true;}
  if(model.mode==93)return false;
  if(model.mode==70)stolen.command_tail.rcs.words[7]^=1u<<21;
  if(model.mode==71)command_ram[5*1024+64]=1;
  if(model.mode==72)command_ram[4*1024+32]=1;
  if(model.mode==75)dma_image.vm.tables[1][0]^=4096;
  if(model.mode==76)dma_image.vm.tables[0][1]|=2;
  if(model.mode==78)command_ram[6*1024+1023]=1;
  if(model.mode==77)dma_image.vm.result[4][16]=1;
  if(model.mode==69)command_ram[BDW_BCS_IMAGE_WORDS-1]=1;
 }
 if(model.mode==63 && stolen.import.samples==1 && offset==0x811000){*out=0x8e202001u;return true;}
 switch(offset) {
 case 0x42014:
  assert(stolen.import.selected && model.guard_live && model.pinned);
  *out=model.mode==65 ? 0 : 0x20100042;
  return true;
 case 0x45404: case 0x65020: case 0x65800: {
  assert(stolen.import.selected && model.pinned && !model.guard_live);
  unsigned n=stolen.guard.closed?1:0;
  if(offset==0x45404) {
   *out=0xc0000000;
   if(model.mode==79 || (model.mode==83 && n && stolen.import.audio[n].codec_after))*out=0;
  } else if(offset==0x65020) {
   assert(stolen.import.audio[n].well_before & (1u<<30));
   *out=model.mode==80?0:0x80862808;
  } else {
   assert(stolen.import.audio[n].codec_before==0x80862808);
   *out=0x540;
   if(model.mode==81 || (model.mode==82 && n))*out|=1u<<30;
  }
  return true;
 }
 case 0x6e400: case 0x6e514: case 0x6e520: case 0x6e558:
  assert(stolen.import.selected && model.pinned && !model.guard_live);
  *out=offset==0x6e520?0x10u:0;
  if(model.mode==64 && offset==0x6e558 && stolen.guard.closed)*out=1;
  return true;
 case 0x70040:
  assert(stolen.range.selected && model.guard_live && model.held);
  *out=(model.mode==54 || !stolen.range.fences)?100:101+stolen.owned_page.samples;
  return true;
 case 0x1082c0:*out=0x8ff00007;return true;
 case 0x43208:*out=model.mode==45 && model.guard_live?UINT32_MAX:0;return true;
 case 0x6f800:*out=0x00100001;return true;
 case 0x6f840:*out=0;return true;
 default: {
  if(model.mode==53 && stolen.range.fences==64 && offset==0x722bc){*out=4096;return true;}
  if(offset>=0x70000 && offset<0x73000) {
   unsigned p=(offset-0x70000)/0x1000,w=0;
   const unsigned offsets[]={0x180,0x19c,0x1ac,0x1b0,0x1bc,0x080,0x084,0x0ac,0x280,0x29c,0x2ac,0x2b0,0x2bc};
   while(w<13 && offsets[w]!=(offset&4095))++w;
   assert(w<13);
   *out=p==0 && w==0?0x80000000u:0;
   if(model.mode==60 && p==1 && w==5)*out=1;
   if(model.mode==33 && stolen.reader_reads==model.at)*out=UINT32_MAX;
   if(model.mode==34 && stolen.phase==2 && p==1 && w==9)*out=0x2400000;
   return true;
  }
  if(offset>=0x100000 && offset<0x100100) {
   assert(model.guard_live && model.pinned && stolen.range.selected);
   uint64_t raw=(offset<0x100008)?0x021ff02f00000001ull:0;
   if(model.mode==50 && stolen.range.fences==63)raw=1;
   *out=(offset&4)?(uint32_t)(raw>>32):(uint32_t)raw;return true;
  }
  if(stolen.owned_page.reading) {
   unsigned slot=(offset-0x800000u)/8;
   assert(slot>=OWNED_PAGE_SLOT-1 && slot<=OWNED_PAGE_SLOT+1 && model.guard_live && model.held);
   uint64_t entry=0x8c001001ull+(slot-OWNED_PAGE_SLOT+1)*4096ull;
   if(model.mode==84 && stolen.owned_page.samples && slot==OWNED_PAGE_SLOT)entry^=4096;
   *out=offset&4 ? (uint32_t)(entry>>32) : (uint32_t)entry;
   return true;
  }
  if(stolen.import.command_page) {
   assert(model.guard_live && model.held && (offset&~4095u)==stolen.import.command_page);
   *out=0;
   if(!(offset&4) && (offset&4095)==31*8 &&
      (model.mode==66 || (model.mode>=68 && model.mode<=78) || model.mode==93 || stolen.import.command_page==0x880000 || (model.mode==67 && stolen.import.checked)))
    *out=2; /* Invalid, but already occupied. */
   return true;
  }
  if(stolen.gpu_range.reading) {
   unsigned slot=(offset-0x800000)/8;
   assert(slot>=65536 && slot<65536+1484 && model.guard_live && model.held);
   uint64_t raw=model.mode==57?0x12345001:0;
   if(model.mode==57 && slot==65536+1483)raw=2;
   if(model.mode==92 && stolen.gpu_range.claimed && slot==65536+1483)raw=1;
   *out=(offset&4)?(uint32_t)(raw>>32):(uint32_t)raw;
   return true;
  }
  if(stolen.private_range.scanning) {
   unsigned slot=(offset-0x800000)/8;
   assert(slot>=stolen.private_range.begin && slot<65536 && model.guard_live && model.held);
   uint64_t entry=(slot==stolen.private_range.begin+64 || model.mode==57 || model.mode>=90)?0x12345001:0;
   if(slot==stolen.private_range.begin+128)entry=2; /* Encoded non-present */
   if(model.mode==58 && stolen.private_range.claimed && slot==stolen.private_range.first+1483)entry=1;
   *out=(offset&4)?(uint32_t)(entry>>32):(uint32_t)entry;
   return true;
  }
  assert(offset>=0x800000 && offset<0x817000 && !(offset&3));
  uint64_t pte=0x8c001001ull+((offset-0x800000)/8)*4096ull;
  if(model.mode==51 && model.guard_live && (offset-0x800000)/8==8704+1483)pte^=4096;
  if(model.mode==5 && (offset-0x800000)/8==9000)pte^=4096;
  *out=(offset&4)?(uint32_t)(pte>>32):(uint32_t)pte;
  if(model.mode==6 && offset==0x80000c && stolen.reads[0][0]==3)*out^=1;
  return true;
 }
 }
}
void console_write(const char *s) {if(strstr(s,"init: deferred=stolen-preinit;"))model.deferred++;if(model.report)fputs(s,stdout);}
void console_printf(const char *fmt,...) {
 if(!model.report)return;
 va_list args;va_start(args,fmt);
 for(const char *p=fmt;*p;p++) {
  if(*p!='%'){putchar(*p);continue;}
  ++p;if(*p=='s'){fputs(va_arg(args,const char *),stdout);continue;}
  uint64_t value=va_arg(args,uint64_t);
  assert(*p=='u' || *p=='x');if(*p=='u')printf("%" PRIu64,value);else printf("0x%016" PRIx64,value);
 }
 va_end(args);
}
static void positive(void) {
 reset();assert(intel_stolen_probe_report(command));assert(stolen.complete && !intel_stolen_probe_retained());
 assert(!model.mapped && !model.held && model.maps==64 && model.unmaps==64);
 assert(model.reads==70784 && stolen.layout.checked==23552 && stolen.meta_reads==8 && stolen.reader_reads==78);
 for(unsigned n=0;n<2;n++)for(unsigned p=0;p<3;p++)assert(stolen.reader_count[n][p]==13);
 for(unsigned n=0;n<2;n++)for(unsigned r=0;r<2;r++)for(unsigned i=0;i<8;i++) {
  const __typeof__(stolen.policy[0][0][0]) *q=&stolen.policy[n][r][i];
  assert(q->queried && q->ok && q->physical==stolen.layout.physical[r+1] && q->pages==1536);
  const unsigned expected[]={6,4,0,0,6,4,0,0};
  assert(q->pat==((stolen.cache.pat>>(8*i))&255) && q->mtrr==6 && q->effective==expected[i]);
 }
 assert(stolen.cpu.observed && stolen.cpu.admitted && stolen.cpu.unmapped && model.tag_queries==3072);
 assert(stolen.cpu.span[0].checked==1536 && stolen.cpu.span[1].checked==1536 && stolen.cpu.pmm_checks==3072);
 assert(stolen.cpu.inventory.tables==9 && stolen.cpu.inventory.entries==4608);
 assert(stolen.cpu.begin<stolen.cpu.end && stolen.cpu.end<stolen.guard.begin && stolen.guard.end==stolen.end[1]);
 assert(stolen.handoff.config_reads[0]==11 && stolen.handoff.config_reads[1]==11 && stolen.handoff.reader_reads==42);
 assert(stolen.guard.begin<=stolen.handoff.begin && stolen.handoff.begin<stolen.handoff.end && stolen.handoff.end<=stolen.guard.end);
 assert(model.calls[REVALIDATE]==9);assert(model.calls[PROGRESS]==25);
 assert(stolen.guard.pinned && stolen.guard.acquired && stolen.guard.checked && stolen.guard.closed && stolen.guard.unpinned && !model.pinned && !model.guard_live);
 for(unsigned n=0;n<2;n++)for(unsigned r=0;r<3;r++)assert(stolen.count[n][r]==stolen.plan.range[r].pages);
 assert(!intel_stolen_probe_report(command));++model.cases;
}
int main(int argc,char **argv) {
 if(argc==2 && !strcmp(argv[1],"--progress-refusal-report")) {reset();model.mode=27;assert(!intel_stolen_probe_report(command));fputs(stolen.progress,stdout);return 0;}
 if(argc==2 && !strcmp(argv[1],"--progress-unsupported-report")) {reset();model.which=PROFILE;model.at=1;assert(!intel_stolen_probe_report(command));fputs(stolen.progress,stdout);return 0;}
 if(argc==2 && !strcmp(argv[1],"--progress-report")) {reset();assert(intel_stolen_probe_report(command));fputs(stolen.progress,stdout);return 0;}
 if(argc==2 && !strcmp(argv[1],"--unsupported-report")) {reset();model.which=PROFILE;model.at=1;model.report=true;return intel_stolen_probe_report(command)?1:0;}
 if(argc==2 && !strcmp(argv[1],"--refusal-report")) {reset();model.mode=27;model.report=true;return intel_stolen_probe_report(command)?1:0;}
 if(argc==2 && !strcmp(argv[1],"--root-refusal-report")) {reset();model.which=SOLE_ROOT;model.at=1;model.report=true;return intel_stolen_probe_report(command)?1:0;}
 if(argc==2 && !strcmp(argv[1],"--cpu-present-report")) {reset();model.mode=38;model.report=true;return intel_stolen_probe_report(command)?0:1;}
 if(argc==2 && !strcmp(argv[1],"--cpu-tag-report")) {reset();model.mode=36;model.at=1536;model.report=true;return intel_stolen_probe_report(command)?0:1;}
 if(argc==2 && !strcmp(argv[1],"--cpu-root-refusal-report")) {reset();model.mode=39;model.report=true;return intel_stolen_probe_report(command)?1:0;}
 if(argc==2 && !strcmp(argv[1],"--guard-begin-refusal-report")) {reset();model.which=GUARD_BEGIN;model.at=1;model.report=true;return intel_stolen_probe_report(command)?1:0;}
 if(argc==2 && !strcmp(argv[1],"--guard-check-refusal-report")) {reset();model.which=GUARD_CHECK;model.at=1;model.report=true;return intel_stolen_probe_report(command)?1:0;}
 if(argc==2 && !strcmp(argv[1],"--guard-close-refusal-report")) {reset();model.which=GUARD_CLOSE;model.at=1;model.report=true;return intel_stolen_probe_report(command)?1:0;}
 if(argc==2 && !strcmp(argv[1],"--guard-unpin-refusal-report")) {reset();model.which=UNPIN;model.at=1;model.report=true;return intel_stolen_probe_report(command)?1:0;}
 if(argc==2 && !strcmp(argv[1],"--report")) {reset();model.report=true;return intel_stolen_probe_report(command)?0:1;}
 char range_command[512];
 snprintf(range_command,sizeof(range_command),"%s srvros.intel-scanout=range-observation",command);
 if(argc==2 && (!strcmp(argv[1],"--range-report") || !strcmp(argv[1],"--range-tail-refusal"))) {
  reset();model.report=true;
  bool fail_tail=!strcmp(argv[1],"--range-tail-refusal");
  if(fail_tail)model.mode=51;
  return intel_stolen_probe_report(range_command)==fail_tail;
 }
 if(argc==2 && (!strncmp(argv[1],"--submission-",13) || !strcmp(argv[1],"--firmware-import") || !strcmp(argv[1],"--firmware-drift") || !strcmp(argv[1],"--owned-page-drift") || !strcmp(argv[1],"--owned-port-loss") || !strcmp(argv[1],"--owned-reader-change") || !strcmp(argv[1],"--owned-reader-alias") || !strncmp(argv[1],"--owned-wireless-",17))) {
  char import_command[512];
  snprintf(import_command,sizeof(import_command),"%s srvros.intel-scanout=%s",command,
    !strncmp(argv[1],"--submission-",13)?"submission-guard":"firmware-import");
  reset();model.report=true;
  if(!strncmp(argv[1],"--owned-wireless-",17)) {
   const char *failure=argv[1]+17;
   if(!strcmp(failure,"capture-drift"))model.mode=64;
   else if(!strcmp(failure,"video-fuse"))model.mode=65;
   else if(!strcmp(failure,"audio-on"))model.mode=81;
   else if(!strcmp(failure,"closing-power"))model.mode=83;
   else return 2;
   assert(!intel_stolen_probe_report(import_command) && !model.guard_live && !model.mapped && !model.held);
   assert(stolen.owned_page.returned==(model.mode==64 || model.mode==83));
   return 0;
  }
  if(!strncmp(argv[1],"--owned-reader-",15)) {
   model.mode=!strcmp(argv[1],"--owned-reader-change")?86:87;
   assert(!intel_stolen_probe_report(import_command) && stolen.guard.closed &&
          !model.held && !model.guard_live && !model.mapped);
   assert(stolen.owned_page.reader_pages==(model.mode==86?2u:0u));
   return 0;
  }
  if(!strcmp(argv[1],"--owned-port-loss")) {
   model.mode=85;
   assert(!intel_stolen_probe_report(import_command) && stolen.owned_page.guard_checks==1 &&
          stolen.fail==34 && stolen.owned_page.returned && !model.held && !model.guard_live);
   return 0;
  }
  if(!strcmp(argv[1],"--owned-page-drift")) {
   model.mode=84;
   assert(!intel_stolen_probe_report(import_command) && stolen.fail==34 && stolen.owned_page.samples==2 &&
          stolen.owned_page.conflicts==1 && stolen.owned_page.returned && stolen.import.returned &&
          !model.held && !model.mapped && !model.guard_live);
   return 0;
  }
  bool drift=!strcmp(argv[1],"--firmware-drift");
  const char *wireless[]={"audio-unpowered","audio-codec","audio-enabled","audio-close-enabled","audio-close-power"};
  for(unsigned n=0;n<5;n++)if(!strncmp(argv[1],"--submission-",13) && !strcmp(argv[1]+13,wireless[n])) {
   model.mode=79+n;
   assert(!intel_stolen_probe_report(import_command) && stolen.fail==31);
   assert(stolen.import.audio_samples==(n>=3) && stolen.guard.closed==(n>=3));
   assert(!model.held && !model.mapped && !model.guard_live);
   return 0;
  }
  if(!strcmp(argv[1],"--submission-drift")){
   model.mode=64;
   assert(!intel_stolen_probe_report(import_command) && stolen.fail==31 && stolen.guard.closed &&
          stolen.import.wd_samples==2 && stolen.import.returned && !model.held && !model.mapped);
   return 0;
  }
  if(!strcmp(argv[1],"--submission-unfused") || !strcmp(argv[1],"--submission-command-drift")) {
   model.mode=!strcmp(argv[1],"--submission-unfused")?65:67;
   assert(!intel_stolen_probe_report(import_command) && stolen.fail==34 && stolen.import.command_returned);
   return 0;
  }
  if(!strcmp(argv[1],"--submission-alloc-fail") || !strcmp(argv[1],"--submission-wb-fail")) {
   model.mode=!strcmp(argv[1],"--submission-alloc-fail")?73:74;
   assert(!intel_stolen_probe_report(import_command) && stolen.fail==34 && !dma_live && !model.held);
   assert(stolen.command_tail.returned && !stolen.command_tail.samples && !stolen.command_tail.flush_lines);
   return 0;
  }
  if(!strcmp(argv[1],"--submission-tail-drift") || !strcmp(argv[1],"--submission-tail-unreadable")) {
   model.mode=!strcmp(argv[1],"--submission-tail-drift")?68:93;
   assert(!intel_stolen_probe_report(import_command) && intel_stolen_probe_retained());
   assert(stolen.import.returned && stolen.command_tail.samples==2 && !stolen.command_tail.returned);
   assert(dma_live && !stolen.command_tail.dma_freed && model.held && model.guard_live && !model.mapped);
   return 0;
  }
  if(!strcmp(argv[1],"--submission-image-drift") ||
     !strcmp(argv[1],"--submission-render-drift") || !strcmp(argv[1],"--submission-scratch-drift") ||
     !strcmp(argv[1],"--submission-padding-drift") || !strncmp(argv[1],"--submission-vm-",16)) {
   model.mode=!strcmp(argv[1],"--submission-render-drift")?70:69;
   if(!strcmp(argv[1],"--submission-vm-root"))model.mode=75;
   if(!strcmp(argv[1],"--submission-vm-writable"))model.mode=76;
   if(!strcmp(argv[1],"--submission-vm-hwsp"))model.mode=78;
   if(!strcmp(argv[1],"--submission-vm-stale"))model.mode=77;
   if(!strcmp(argv[1],"--submission-scratch-drift"))model.mode=71;
   if(!strcmp(argv[1],"--submission-padding-drift"))model.mode=72;
   assert(!intel_stolen_probe_report(import_command) && stolen.fail==34 && stolen.import.returned && !dma_live);
   assert(stolen.command_tail.samples==2 && stolen.command_tail.returned && !model.held && !model.mapped);
   return 0;
  }
  if(!strcmp(argv[1],"--submission-command-full"))model.mode=66;
  if(drift)model.mode=63;
  assert(intel_stolen_probe_report(import_command)==!drift);
  assert(stolen.fail==(drift?34u:0u) && stolen.import.imported &&
         stolen.import.blocked==(drift?2u:3u) && stolen.import.returned);
  assert(stolen.import.samples==2);
  struct scanout_interval outsider={0};
  assert(!scanout_interval_claim(&outsider,stolen.source.mmio,stolen.source.aperture,
     stolen.source.aperture_bytes,stolen.source.fence_end,(struct scanout_space_range){8704,1}));
  assert(!model.held && !model.mapped && !model.guard_live);
  return 0;
 }
 char private_command[512];
 snprintf(private_command,sizeof(private_command),"%s srvros.intel-scanout=private-range",command);
 if(argc==2 && !strncmp(argv[1],"--private-",10)) {
  reset();model.report=true;
  struct scanout_interval competing={0};
  if(!strcmp(argv[1],"--private-collision")){
   model.mode=61;
   assert(scanout_interval_claim(&competing,0xc0000000,0xb0000000,0x10000000,0x2200000,
                                 (struct scanout_space_range){11776+192,64}));
  }
  else if(!strcmp(argv[1],"--private-high-free"))model.mode=90;
  else if(!strcmp(argv[1],"--private-high-conflict")){
   model.mode=91;
   assert(scanout_interval_protect_boot_framebuffer(0xc0000000,0xb0000000,0x10000000,0x2200000));
   assert(scanout_interval_claim_gpu_only(&competing,0xc0000000,0xb0000000,0x10000000,0x2200000,
                                         0x800000,(struct scanout_space_range){65536+1483,1}));
  }
  else if(!strcmp(argv[1],"--private-high-change"))model.mode=92;
  else if(!strcmp(argv[1],"--private-full"))model.mode=57;
  else if(!strcmp(argv[1],"--private-change"))model.mode=58;
  else if(!strcmp(argv[1],"--private-guard"))model.mode=62;
  else if(!strcmp(argv[1],"--private-reader"))model.mode=60;
  else assert(!strcmp(argv[1],"--private-report"));
  bool ok=intel_stolen_probe_report(private_command);
  assert(ok==(model.mode!=58 && model.mode!=62 && model.mode!=92) && !model.mapped && !model.held && !model.guard_live);
  assert(fixture_flags==(1ull<<9));
  if(model.mode==62)assert(stolen.fail==33 && !stolen.private_range.scanned && stolen.guard.closed);
  if(model.mode==61){
   assert(stolen.private_range.first==11776+256 && stolen.private_range.returned &&
          scanout_interval_held(&competing,0xc0000000,0xb0000000,0x10000000,0x2200000,
                                (struct scanout_space_range){11776+192,64}));
   scanout_interval_release(&competing);
  }
  if(model.mode==90)assert(stolen.gpu_range.claimed && stolen.gpu_range.returned && stolen.gpu_range.matched==1484);
  if(model.mode==91){
   assert(stolen.gpu_range.conflict && !stolen.gpu_range.claimed && stolen.gpu_range.matched==1484);
   assert(scanout_interval_held(&competing,0xc0000000,0xb0000000,0x10000000,0x2200000,
                               (struct scanout_space_range){65536+1483,1}));
   scanout_interval_release(&competing);
  }
  if(model.mode==92)assert(stolen.gpu_range.matched==1483 && stolen.gpu_range.returned && !ok);
  if(model.mode==57)assert(stolen.gpu_range.present==1483 && stolen.gpu_range.occupied==1484 &&
                          stolen.gpu_range.matched==1484 && !stolen.gpu_range.claimed);
  if(model.mode==57)assert(stolen.private_range.exhausted && !stolen.private_range.claimed);
  if(model.mode==58)assert(stolen.private_range.verified==1483 && stolen.private_range.returned);
  if(model.mode==60)assert(stolen.private_range.reader_conflict && !stolen.private_range.scanned);
  if(!model.mode)assert(stolen.private_range.first==stolen.private_range.begin+192 &&
                       stolen.private_range.returned && stolen.private_range.verified==1484);
  return 0;
 }
 for(unsigned enabled=0;enabled<=1;enabled++) {
  reset();
  uint64_t flags=((uint64_t)enabled<<9)|2;
  fixture_flags=flags;
  model.guard_live=true;stolen.root=4096;stolen.source.aperture=0xb0000000;stolen.source.fence_end=0x2200000;
  assert(vmm_reserved_guard_io_page_held(&stolen.guard.owner,stolen.root,0xb2200000)==!enabled);
  assert(aperture_guard_held() && fixture_flags==flags);
  model.guard_live=false;
  assert(!aperture_guard_held() && fixture_flags==flags);
 }
 for(unsigned mode=49;mode<=53;mode++) {
  reset();model.mode=mode;bool matched=mode==49;
  assert(intel_stolen_probe_report(range_command)==matched);
  assert(stolen.range.protected_pages==8704);
  struct scanout_interval conflict;
  assert(!scanout_interval_claim(&conflict,0xc0000000,0xb0000000,0x10000000,0x21ff000,
                                 (struct scanout_space_range){8703,1}));
  assert(stolen.range.verified==matched && stolen.range.pages==1484 && stolen.range.first==8704);
  assert(stolen.range.checked==(mode==51?1483u:1484u));
  assert(stolen.range.fences==(mode==50?63u:mode==51?32u:64u));
  assert(stolen.range.token.epoch && stolen.range.transfer.state==TRANSFER_CLOSED && !model.pinned);
  assert(stolen.range.closing_readers==(mode==53?41u:mode==49 || mode==52?42u:0u));
  assert(stolen.fail==(matched?0u:32u) && !model.mapped && !model.held && !model.guard_live);++model.cases;
 }
 reset();model.mode=55;
 assert(!intel_stolen_probe_report(range_command) && stolen.fail==30 && stolen.range.aperture_alias);
 assert(!stolen.range.epoch && !model.guard_live && !model.held);
 reset();model.mode=54;
 assert(!intel_stolen_probe_report(range_command) && stolen.fail==32 && !stolen.range.verified);
 assert(stolen.range.frame_reads==4097 && stolen.range.transfer.state==TRANSFER_CLOSED);
 assert(!model.held && !model.guard_live);
 positive();
 for(unsigned i=0;i<78;i++) {
  reset();model.mode=33;model.at=i;
  assert(!intel_stolen_probe_report(command) && stolen.fail==28);
  assert(!model.held && !model.mapped && !intel_stolen_probe_retained());++model.cases;
 }
 reset();model.mode=34;assert(intel_stolen_probe_report(command));
 assert(stolen.reader[0][1][9]!=stolen.reader[1][1][9]);++model.cases;
 reset();model.mode=35;assert(intel_stolen_probe_report(command));
 for(unsigned n=0;n<2;n++)for(unsigned i=0;i<8;i++)assert(!stolen.policy[n][0][i].ok && stolen.policy[n][0][i].queried && stolen.policy[n][0][i].mtrr==255 && !stolen.policy[n][0][i].checks);
 ++model.cases;
 positive();
 for(unsigned at=1;at<=3072;at+=(at==1?1534:1)) {
  reset();model.mode=36;model.at=at;assert(intel_stolen_probe_report(command));
  assert(stolen.cpu.observed && !stolen.cpu.admitted && stolen.cpu.unmapped && model.tag_queries==3072);
  assert(stolen.cpu.span[0].tagged+stolen.cpu.span[1].tagged==3071);++model.cases;
  if(at==1537)at=3071;
 }
 reset();target_reserved.type=LIMINE_MEMMAP_USABLE;assert(intel_stolen_probe_report(command));
 assert(stolen.cpu.observed && !stolen.cpu.admitted && stolen.cpu.span[0].other==1536);++model.cases;
 reset();target_reserved.type=(1ull<<32)|LIMINE_MEMMAP_RESERVED;assert(intel_stolen_probe_report(command));
 assert(stolen.cpu.observed && !stolen.cpu.admitted && stolen.cpu.span[0].other==1536);++model.cases;
 reset();entries[3]=&target_reserved;memory.entry_count=4;assert(!intel_stolen_probe_report(command));
 assert(stolen.fail==29 && !stolen.cpu.observed && !model.held);++model.cases;
 reset();table_ram.type=LIMINE_MEMMAP_RESERVED;assert(!intel_stolen_probe_report(command));
 assert(stolen.fail==29 && !model.tag_queries && !model.calls[PHYSICAL_UNMAPPED]);++model.cases;
 reset();model.mode=38;assert(intel_stolen_probe_report(command));
 assert(stolen.cpu.observed && !stolen.cpu.admitted && !stolen.cpu.unmapped && stolen.cpu.detail.walk.reason==VMM_ALIAS_PRESENT);++model.cases;
 reset();model.mode=40;assert(!intel_stolen_probe_report(command));
 assert(stolen.fail==29 && !stolen.cpu.observed && !model.held && !model.mapped);++model.cases;
 reset();model.mode=39;assert(!intel_stolen_probe_report(command));
 assert(stolen.fail==29 && !stolen.cpu.observed && !model.held && !model.mapped);++model.cases;
 for(unsigned mode=41;mode<=42;mode++) {
  reset();model.mode=mode;assert(!intel_stolen_probe_report(command));
  assert(stolen.fail==18 && stolen.guard.acquired && !stolen.guard.closed && !stolen.guard.unpinned);
  assert(model.guard_live && model.pinned && model.held && intel_stolen_probe_retained());++model.cases;
 }
 reset();model.mode=43;assert(!intel_stolen_probe_report(command));
 assert(stolen.fail==31 && stolen.handoff.config_reads[0]==6 && !stolen.handoff.reader_reads && !model.held);++model.cases;
 reset();model.mode=44;assert(intel_stolen_probe_report(command));
 assert(stolen.handoff.config[0][8]==0 && stolen.handoff.config[1][8]==0x100);++model.cases;
 reset();model.mode=45;assert(!intel_stolen_probe_report(command));
 assert(stolen.fail==31 && !stolen.handoff.reader_reads && stolen.guard.closed && !model.held);++model.cases;
 positive();
 unsigned counts[FAULT_COUNT];memcpy(counts,model.calls,sizeof(counts));
 for(unsigned which=1;which<FAULT_COUNT;which++) {
  assert(counts[which]);unsigned stops[]={1,2,3,counts[which]/2,counts[which]};
  for(unsigned k=0;k<5;k++) {
   if(!stops[k] || stops[k]>counts[which] || (which==CLOCK && stops[k]==1))continue;
   reset();model.which=which;model.at=stops[k];
   bool ok=intel_stolen_probe_report(command);assert(stolen.fail);if(ok)fprintf(stderr,"undetected which=%u at=%u calls=%u\n",which,stops[k],model.calls[which]);assert(!ok);if(stolen.complete)assert(intel_stolen_probe_retained());
   if(model.mapped || model.held)assert(intel_stolen_probe_retained());
   else assert(!intel_stolen_probe_retained());
   if(which==SOLE_ROOT)assert(stolen.fail==5 && stolen.root_observation.phase==1 && stolen.root_observation.reason==VMM_RANGE_CURRENT && stolen.root_observation.detail==24);
   assert(model.unmaps<=model.maps);++model.cases;
  }
 }
 for(unsigned mode=1;mode<=2;mode++)for(unsigned at=1;at<375;at+=7) {
  reset();model.mode=mode;model.which=CLOCK;model.at=at;
  if(intel_stolen_probe_report(command))assert(model.calls[CLOCK]<at || (mode==2 && at==1));
  else assert(!stolen.complete);
  ++model.cases;
 }
 for(unsigned mode=3;mode<=5;mode++) {
  reset();model.mode=mode;if(mode==4){model.which=MAP;model.at=2;}
  assert(!intel_stolen_probe_report(command));
  if(mode==4)assert(model.mapped && intel_stolen_probe_retained() && !stolen.released);
  else assert(!model.mapped && !model.held);
  ++model.cases;
 }
 for(unsigned mode=6;mode<=16;mode++) {
  if(mode==9)continue;
  reset();model.mode=mode;assert(!intel_stolen_probe_report(command));
  if(mode==7 || mode==8){assert(intel_stolen_probe_retained() && model.held);assert(stolen.fail==(mode==7?16:22));}
  else assert(!model.held && !model.mapped && !intel_stolen_probe_retained());
  if(mode>=12)assert(!model.maps);
  ++model.cases;
 }
 for(unsigned mode=0;mode<4;mode++) {
  reset();if(mode==0)entry.type=LIMINE_MEMMAP_USABLE;
  if(mode==1)entry.length=0;
  if(mode==2)memmap_request.response=NULL;
  if(mode==3){entry.base=UINT64_MAX-1;entry.length=4096;}
  assert(!intel_stolen_probe_report(command));assert(!model.maps && !model.held);++model.cases;
 }
 /* Captured PAT2=UC-minus is not silently accepted as PAT UC0. These
  * failures are after original-source admission and before any new alias. */
 for(unsigned mode=27;mode<=29;mode++) {
  reset();model.mode=mode;assert(!intel_stolen_probe_report(command));
  assert(stolen.fail==14 && stolen.fail_offset==0x1082c0);
  assert(!model.maps && !model.held && !intel_stolen_probe_retained());
  assert((mode==27 && stolen.pat==7) || (mode==28 && stolen.mtrr==6) || (mode==29 && stolen.pat==4));
  ++model.cases;
 }
 reset();model.mode=31;assert(!intel_stolen_probe_report(command));
 assert(stolen.fail==18 && !model.held && !model.mapped);++model.cases;
 for(unsigned mode=0;mode<3;mode++) {
  reset();stolen.command=command;stolen.root=0x1000;model.held=stolen.acquired=true;
  if(mode==0)model.mapped=stolen.mapped=true;
  if(mode==1)stolen.uncertain=true;
  if(mode==2){model.which=ROOT;model.at=1;stolen.root=0x1000;}
  assert(!checkpoint(9) && stolen.fail==27 && !model.calls[PROGRESS]);++model.cases;
 }
 for(unsigned mode=0;mode<2;mode++) {
  reset();model.which=ROOT;model.at=1;model.mode=mode?32:0;
  assert(!intel_stolen_probe_report(command) && stolen.fail==5);
  assert(stolen.root_observation.phase==1 && stolen.root_observation.reason==(mode?VMM_RANGE_ROOT:VMM_RANGE_KERNEL) && !stolen.root_observation.detail);
  assert(!model.held && !model.maps && !model.calls[SOLE_ROOT]);++model.cases;
 }
 const char *bad[]={"",NULL,"srvros.intel-stolen=read-only", "srvros.storage=ram srvros.storage=ram"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);i++) {reset();assert(!intel_stolen_probe_report(bad[i]) && !model.maps && !model.held);++model.cases;}
 char changed[512];assert(strlen(command)+80<sizeof(changed));
 const char *extra[]={" extra=1"," srvros.intel-stolen=read-only"," srvros.intel-wake=trial"};
 for(unsigned i=0;i<3;i++){reset();snprintf(changed,sizeof(changed),"%s%s",command,extra[i]);assert(!intel_stolen_probe_report(changed) && !model.maps);++model.cases;}
 printf("stolen-adapter PASS cases=%u actual-adapter=1 hardware=0 writes=0 ownership=0\n",model.cases);return 0;
}
