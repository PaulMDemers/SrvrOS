/* Actual CPU-side guard only. This file never grants a hardware rights mask. */
static uint64_t reserved_epoch;
static bool reserved_guard_fail(struct vmm_unmapped_detail *d,unsigned reason) {
 if(d){*d=(struct vmm_unmapped_detail){0};d->walk.reason=reason;}return false;
}
static uint64_t reserved_guard_flags(void) {
#ifdef SRVROS_VMM_HOST_TEST
 return vmm_test_rflags();
#else
 uint64_t flags;__asm__ volatile("pushfq; popq %0" : "=r"(flags) : : "memory");return flags;
#endif
}
static bool reserved_guard_identity(const struct vmm_reserved_guard *g) {
 return g && reserved_guard.owner==g && g->object==g && g->epoch==reserved_guard.epoch;
}
static bool reserved_writers_observe(uint64_t root,const struct vmm_alias_span *spans,unsigned count) {
 struct vmm_alias_inventory inventory;
 /* All batches run under the same mutation barrier. */
 for(unsigned i=0;i<count;i+=VMM_ALIAS_SPANS) {
  unsigned batch=count-i;
  if(batch>VMM_ALIAS_SPANS)batch=VMM_ALIAS_SPANS;
  if(!alias_inventory_walk(root,spans+i,batch,reserved_guard.bits,reserved_guard.ram,
                           reserved_guard.ram_count,&inventory,NULL,ALIAS_REGISTER,NULL))return false;
 }
 for(unsigned i=0;i<count;i++) {
  struct vmm_alias_observation a;
  if(!vmm_diagnostic_kernel_alias(root,spans[i].virtual_base,spans[i].physical,spans[i].pages,
      reserved_guard.bits,&a,NULL) || !a.writable || a.user || !a.no_execute || a.leaf_sizes!=1 || a.pat_index!=2)
   return false;
 }
 return true;
}
static bool reserved_register_observe(uint64_t root,uint64_t reg,uint64_t alias) {
 const struct vmm_alias_span query={alias,reg,1};
 return reserved_writers_observe(root,&query,1);
}
static bool reserved_guard_observe(struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 struct vmm_alias_inventory result;
 if(reserved_guard_flags()&512)return reserved_guard_fail(d,VMM_ALIAS_ROOT);
 if(alias_inventory_cr4()!=reserved_guard.cr4 || alias_inventory_efer()!=reserved_guard.efer)
  return reserved_guard_fail(d,VMM_ALIAS_MODE);
 for(unsigned i=0;i<reserved_guard.count;i++)
  for(unsigned page=0;page<reserved_guard.spans[i].pages;page++)
   if(!pmm_frame_has_tag(reserved_guard.spans[i].physical+(uint64_t)page*4096,PMM_FRAME_RESERVED))
    return reserved_guard_fail(d,VMM_ALIAS_PMM_RESERVED);
 for(unsigned first=0;first<reserved_guard.count;first+=VMM_ALIAS_SPANS) {
  unsigned count=reserved_guard.count-first;
  if(count>VMM_ALIAS_SPANS)count=VMM_ALIAS_SPANS;
  struct vmm_alias_inventory extra;
  if(!vmm_diagnostic_kernel_physical_unmapped(reserved_guard.root,&reserved_guard.spans[first],
      count,reserved_guard.bits,reserved_guard.ram,reserved_guard.ram_count,first?&extra:&result,d))return false;
 }
 if(reserved_guard.io_page) {
  struct vmm_physical_span pages[]={{reserved_guard.io_page,reserved_guard.io_pages},
   reserved_guard.extra_aperture.pages?reserved_guard.extra_aperture:
   (struct vmm_physical_span){reserved_guard.register_backing,reserved_guard.register_backing?1u:0u}};
  if(reserved_guard.register_backing &&
     !pmm_frame_has_tag(reserved_guard.register_backing,PMM_FRAME_RESERVED))
   return reserved_guard_fail(d,VMM_ALIAS_PMM_RESERVED);
  struct vmm_alias_inventory io_walk;
  if(!vmm_diagnostic_kernel_physical_unmapped(reserved_guard.root,pages,pages[1].pages?2:1,reserved_guard.bits,
      reserved_guard.ram,reserved_guard.ram_count,&io_walk,d))return false;
#ifdef SRVROS_PRO121_WINDOW_VM
  if(!reserved_guard.count)result=io_walk;
#endif
 }
 for(unsigned first=0;first<reserved_guard.port_count;first+=VMM_ALIAS_SPANS) {
  struct vmm_physical_span ports[VMM_ALIAS_SPANS];
  unsigned n=reserved_guard.port_count-first;
  if(n>VMM_ALIAS_SPANS)n=VMM_ALIAS_SPANS;
  for(unsigned i=0;i<n;i++)ports[i]=(struct vmm_physical_span){reserved_guard.ports[first+i],1};
  struct vmm_alias_inventory port_walk;
  if(!vmm_diagnostic_kernel_physical_unmapped(reserved_guard.root,ports,n,reserved_guard.bits,
      reserved_guard.ram,reserved_guard.ram_count,&port_walk,d))return false;
 }
 for(unsigned i=0;i<reserved_guard.readonly_count;i+=VMM_ALIAS_SPANS) {
  unsigned count=reserved_guard.readonly_count-i;
  if(count>VMM_ALIAS_SPANS)count=VMM_ALIAS_SPANS;
  if(!vmm_diagnostic_readonly_register_aliases(reserved_guard.root,&reserved_guard.readonly[i],count,
        reserved_guard.bits,reserved_guard.ram,reserved_guard.ram_count))
   return reserved_guard_fail(d,VMM_ALIAS_FOREIGN);
 }
 if(reserved_guard.writer && !reserved_writers_observe(reserved_guard.root,
      reserved_guard.writer_spans,reserved_guard.writer_count))return reserved_guard_fail(d,VMM_ALIAS_FOREIGN);
 if(reserved_guard.register_alias && !reserved_register_observe(reserved_guard.root,
      reserved_guard.register_page,reserved_guard.register_alias))return reserved_guard_fail(d,VMM_ALIAS_FOREIGN);
 if(!reserved_guard_identity(reserved_guard.owner))return reserved_guard_fail(d,VMM_ALIAS_GUARD);
 if(alias_inventory_cr4()!=reserved_guard.cr4 || alias_inventory_efer()!=reserved_guard.efer)
  return reserved_guard_fail(d,VMM_ALIAS_MODE);
 /* Mode reads are callback boundaries in fixtures; the final flags/root check
  * must follow them, not precede them. No table pointer survives this call. */
 if((reserved_guard_flags()&512) || read_cr3()!=reserved_guard.root)
  return reserved_guard_fail(d,VMM_ALIAS_ROOT);
 *out=result;return true;
}
static bool reserved_guard_begin(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,
 const struct vmm_alias_ram *ram,unsigned ram_count,struct vmm_physical_span aperture,uint64_t backing,uint64_t reg,
 const uint64_t *ports,unsigned port_count,const struct vmm_physical_span *extra,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(d)*d=(struct vmm_unmapped_detail){0};
#ifdef SRVROS_PRO121_WINDOW_VM
 /* The isolated VM has an ivshmem aperture and no stolen RAM. */
 bool missing=(!spans || !count) && (spans || count || !aperture.physical ||
               aperture.pages!=2048 || backing || reg || port_count || extra);
 if(!g || g->object || g->epoch || !out || missing || count>(extra?VMM_GUARD_RAM_SPANS:VMM_ALIAS_SPANS) ||
#else
 if(!g || g->object || g->epoch || !out || !spans || !count || count>(extra?VMM_GUARD_RAM_SPANS:VMM_ALIAS_SPANS) ||
#endif
    !ram || !ram_count || ram_count>VMM_ALIAS_RAM_LIMIT || bits<36 || bits>52)
  return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 if(reserved_guard.owner || __atomic_load_n(&reserved_mutations,__ATOMIC_SEQ_CST))return reserved_guard_fail(d,VMM_ALIAS_BUSY);
 if(reserved_guard_flags()&512)return reserved_guard_fail(d,VMM_ALIAS_ROOT);
 uint64_t limit=1ull<<bits;
 uint64_t io_page=aperture.physical,io_bytes=4096ull*aperture.pages;
 if((reg&4095) || (backing&4095) || reg>=limit || backing>=limit ||
    (!!reg != !!backing) || (reg && (aperture.pages!=1 || reg==io_page || backing==io_page || reg==backing)))
  return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 if((io_page&4095) || io_page>=limit || (!!io_page != !!aperture.pages) ||
    aperture.pages>4096 || io_bytes>limit-io_page || (port_count && !aperture.pages))
  return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 if(extra && (!io_page || backing || reg ||
    !extra->physical || (extra->physical&4095) || !extra->pages ||
    extra->pages>4096 || extra->physical>=limit || 4096ull*extra->pages>limit-extra->physical ||
    (io_page<extra->physical+4096ull*extra->pages && extra->physical<io_page+io_bytes)))
  return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 if(port_count>VMM_GUARD_IO_LIMIT || (port_count && !ports))return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 for(unsigned i=0;i<port_count;i++) {
  uint64_t page=ports[i];
  if(!page || (page&4095) || page>=limit || (page>=io_page && page-io_page<io_bytes) ||
     (extra && page>=extra->physical && page-extra->physical<4096ull*extra->pages) ||
     page==reg || page==backing)
   return reserved_guard_fail(d,VMM_ALIAS_INPUT);
  for(unsigned j=0;j<i;j++)if(page==ports[j])return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 }
 for(unsigned i=0;i<count;i++) {
  if(!spans[i].pages || spans[i].pages>4096 || (spans[i].physical&4095) ||
     spans[i].physical>=limit || (uint64_t)spans[i].pages*4096>limit-spans[i].physical)
   return reserved_guard_fail(d,VMM_ALIAS_INPUT);
  for(unsigned j=0;j<port_count;j++)
   if(ports[j]>=spans[i].physical && ports[j]-spans[i].physical<(uint64_t)spans[i].pages*4096)
    return reserved_guard_fail(d,VMM_ALIAS_INPUT);
  if(io_page && io_page<spans[i].physical+4096ull*spans[i].pages && spans[i].physical<io_page+io_bytes)
   return reserved_guard_fail(d,VMM_ALIAS_INPUT);
  if(extra && extra->physical<spans[i].physical+4096ull*spans[i].pages &&
     spans[i].physical<extra->physical+4096ull*extra->pages)
   return reserved_guard_fail(d,VMM_ALIAS_INPUT);
  if(reg && ((reg>=spans[i].physical && reg-spans[i].physical<(uint64_t)spans[i].pages*4096) ||
             (backing>=spans[i].physical && backing-spans[i].physical<(uint64_t)spans[i].pages*4096)))
   return reserved_guard_fail(d,VMM_ALIAS_INPUT);
  for(unsigned j=0;j<i;j++)if(spans[i].physical<spans[j].physical+(uint64_t)spans[j].pages*4096 &&
      spans[j].physical<spans[i].physical+(uint64_t)spans[i].pages*4096)return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 }
 if(reserved_epoch==UINT64_MAX)return reserved_guard_fail(d,VMM_ALIAS_GUARD);
 /* Publish PREPARING before PMM, mode or table callbacks. No mutation, second
  * admission or recursive check may pass through a partially validated owner. */
 reserved_guard.owner=g;reserved_guard.state=VMM_GUARD_PREPARING;
 reserved_guard.epoch=++reserved_epoch;g->object=g;g->epoch=reserved_guard.epoch;
 reserved_guard.io_page=io_page;
 reserved_guard.io_pages=aperture.pages;
 reserved_guard.extra_aperture=extra?*extra:(struct vmm_physical_span){0};
 reserved_guard.readonly_count=0;
 reserved_guard.port_count=port_count;
 for(unsigned i=0;i<port_count;i++)reserved_guard.ports[i]=ports[i];
 reserved_guard.register_page=reg;reserved_guard.register_backing=backing;reserved_guard.register_alias=0;
 reserved_guard.root=root;reserved_guard.count=count;reserved_guard.bits=bits;reserved_guard.ram_count=ram_count;
 for(unsigned i=0;i<count;i++)reserved_guard.spans[i]=spans[i];
 for(unsigned i=0;i<ram_count;i++)reserved_guard.ram[i]=ram[i];
 reserved_guard.cr4=alias_inventory_cr4();reserved_guard.efer=alias_inventory_efer();
 if(!reserved_guard_observe(out,d)) {
  /* No rights or aliases were issued; a failed admission may drop this empty
   * CPU deny scope. The original handle remains consumed. */
  reserved_guard.owner=NULL;reserved_guard.state=VMM_GUARD_EMPTY;return false;
 }
 reserved_guard.state=VMM_GUARD_ACTIVE;return true;
}
bool vmm_reserved_guard_begin(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,
 const struct vmm_alias_ram *ram,unsigned ram_count,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 return reserved_guard_begin(g,root,spans,count,bits,ram,ram_count,(struct vmm_physical_span){0},0,0,NULL,0,NULL,out,d);
}
bool vmm_reserved_guard_begin_io_page(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,
 const struct vmm_alias_ram *ram,unsigned ram_count,uint64_t io_page,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(!io_page)return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 return reserved_guard_begin(g,root,spans,count,bits,ram,ram_count,(struct vmm_physical_span){io_page,1},0,0,NULL,0,NULL,out,d);
}
bool vmm_reserved_guard_begin_io_page_and_aperture(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,
 const struct vmm_alias_ram *ram,unsigned ram_count,uint64_t io_page,struct vmm_physical_span aperture,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(!io_page)return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 return reserved_guard_begin(g,root,spans,count,bits,ram,ram_count,(struct vmm_physical_span){io_page,1},0,0,NULL,0,&aperture,out,d);
}
bool vmm_reserved_guard_begin_aperture(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,
 const struct vmm_alias_ram *ram,unsigned ram_count,struct vmm_physical_span aperture,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(!aperture.physical || aperture.pages<2)return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 return reserved_guard_begin(g,root,spans,count,bits,ram,ram_count,aperture,0,0,NULL,0,NULL,out,d);
}
bool vmm_reserved_guard_begin_aperture_ports(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,const struct vmm_alias_ram *ram,unsigned ram_count,
 struct vmm_physical_span aperture,const uint64_t *ports,unsigned port_count,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(!aperture.physical || aperture.pages<2 || !port_count)return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 return reserved_guard_begin(g,root,spans,count,bits,ram,ram_count,aperture,0,0,ports,port_count,NULL,out,d);
}
bool vmm_reserved_guard_begin_dual_aperture_ports(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,const struct vmm_alias_ram *ram,unsigned ram_count,
 struct vmm_physical_span aperture,struct vmm_physical_span extra,const uint64_t *ports,unsigned port_count,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(aperture.pages<2 || extra.pages<2 || !port_count)return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 return reserved_guard_begin(g,root,spans,count,bits,ram,ram_count,aperture,0,0,ports,port_count,&extra,out,d);
}
bool vmm_reserved_guard_begin_register_window(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,const struct vmm_alias_ram *ram,unsigned ram_count,
 uint64_t aperture,uint64_t backing,uint64_t reg,struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(!reg || !backing)return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 return reserved_guard_begin(g,root,spans,count,bits,ram,ram_count,(struct vmm_physical_span){aperture,1},backing,reg,NULL,0,NULL,out,d);
}
bool vmm_reserved_guard_begin_submission_window(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,const struct vmm_alias_ram *ram,unsigned ram_count,
 uint64_t aperture,uint64_t backing,uint64_t reg,const uint64_t *ports,unsigned port_count,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(!reg || !backing || !port_count)return reserved_guard_fail(d,VMM_ALIAS_INPUT);
 return reserved_guard_begin(g,root,spans,count,bits,ram,ram_count,(struct vmm_physical_span){aperture,1},backing,reg,ports,port_count,NULL,out,d);
}
static bool reserved_guard_aperture_held(const struct vmm_reserved_guard *g,uint64_t root) {
 return reserved_guard_identity(g) && reserved_guard.state==VMM_GUARD_ACTIVE &&
        reserved_guard.io_pages && reserved_guard.root==root &&
        !(reserved_guard_flags()&512) && read_cr3()==root;
}
bool vmm_reserved_guard_aperture_held(const struct vmm_reserved_guard *g,uint64_t root,
                                     struct vmm_physical_span aperture) {
 const struct vmm_physical_span extra=reserved_guard.extra_aperture;
 return aperture.pages && reserved_guard_aperture_held(g,root) &&
   ((aperture.physical==reserved_guard.io_page && aperture.pages==reserved_guard.io_pages) ||
    (aperture.physical==extra.physical && aperture.pages==extra.pages));
}
bool vmm_reserved_guard_io_page_held(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page) {
 return page && reserved_guard.io_pages==1 && reserved_guard.io_page==page && reserved_guard_aperture_held(g,root);
}
bool vmm_reserved_guard_register_window_held(const struct vmm_reserved_guard *g,uint64_t root,
                                             uint64_t aperture,uint64_t backing,uint64_t reg) {
 return reg && backing && reg==reserved_guard.register_page && backing==reserved_guard.register_backing &&
        vmm_reserved_guard_io_page_held(g,root,aperture);
}
bool vmm_reserved_guard_excludes_io_page(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page) {
 if((page&4095) || !reserved_guard_aperture_held(g,root))return false;
 if(reserved_aperture_contains(page))return true;
 for(unsigned i=0;i<reserved_guard.port_count;i++)if(reserved_guard.ports[i]==page)return true;
 return false;
}
/* Extend this owner monotonically after its reader census has retired its
 * temporary mappings. No borrower may witness a partial exclusion. */
bool vmm_reserved_guard_exclude_io_range(const struct vmm_reserved_guard *g,uint64_t root,
                                         uint64_t first,unsigned pages) {
 if(!vmm_reserved_guard_io_page_held(g,root,reserved_guard.io_page) || reserved_guard.io_borrower ||
    __atomic_load_n(&reserved_mutations,__ATOMIC_SEQ_CST) || !first || (first&4095) || !pages ||
    pages>VMM_GUARD_IO_LIMIT-reserved_guard.port_count)return false;
 uint64_t bytes=4096ull*pages, limit=1ull<<reserved_guard.bits;
 if(first>=limit || bytes>limit-first)return false;
 for(unsigned i=0;i<pages;i++) {
  uint64_t page=first+4096ull*i;
  if(page==reserved_guard.register_page || page==reserved_guard.register_backing ||
     vmm_reserved_guard_excludes_io_page(g,root,page))return false;
 }
 for(unsigned i=0;i<reserved_guard.count;i++) {
  struct vmm_physical_span span=reserved_guard.spans[i];
  if(first<span.physical+4096ull*span.pages && span.physical<first+bytes)return false;
 }
 reserved_guard.state=VMM_GUARD_CHECKING;
 struct vmm_alias_inventory inventory;
 struct vmm_physical_span span={first,pages};
 bool clear=vmm_diagnostic_kernel_physical_unmapped(root,&span,1,reserved_guard.bits,
                 reserved_guard.ram,reserved_guard.ram_count,&inventory,NULL);
 if(!reserved_guard_identity(g) || reserved_guard.state!=VMM_GUARD_CHECKING ||
    alias_inventory_cr4()!=reserved_guard.cr4 || alias_inventory_efer()!=reserved_guard.efer ||
    (reserved_guard_flags()&512) || read_cr3()!=root) {
  reserved_guard.state=VMM_GUARD_FAULT;return false;
 }
 if(clear)for(unsigned i=0;i<pages;i++)reserved_guard.ports[reserved_guard.port_count++]=first+4096ull*i;
 reserved_guard.state=VMM_GUARD_ACTIVE;
 return clear;
}
bool vmm_reserved_guard_hold_readonly_registers(const struct vmm_reserved_guard *g,uint64_t root,
                                                const struct vmm_alias_span *spans,unsigned count) {
 if(!spans || !count || count>VMM_ALIAS_SPANS || count>sizeof reserved_guard.readonly / sizeof reserved_guard.readonly[0]-reserved_guard.readonly_count ||
    !reserved_guard_aperture_held(g,root) || reserved_guard.io_borrower ||
    __atomic_load_n(&reserved_mutations,__ATOMIC_SEQ_CST))return false;
 struct vmm_alias_span batch[VMM_ALIAS_SPANS];
 for(unsigned i=0;i<count;i++) {
  batch[i]=spans[i];
  if(batch[i].pages!=1 || batch[i].physical==reserved_guard.register_page)return false;
  for(unsigned j=0;j<reserved_guard.readonly_count;j++)
   if(batch[i].physical==reserved_guard.readonly[j].physical ||
      batch[i].virtual_base==reserved_guard.readonly[j].virtual_base)return false;
 }
 reserved_guard.state=VMM_GUARD_CHECKING;
 bool unique=vmm_diagnostic_readonly_register_aliases(root,batch,count,reserved_guard.bits,
                  reserved_guard.ram,reserved_guard.ram_count);
 if(!reserved_guard_identity(g) || reserved_guard.state!=VMM_GUARD_CHECKING ||
    alias_inventory_cr4()!=reserved_guard.cr4 || alias_inventory_efer()!=reserved_guard.efer ||
    (reserved_guard_flags()&512) || read_cr3()!=root) {
  reserved_guard.state=VMM_GUARD_FAULT;return false;
 }
 if(unique)for(unsigned i=0;i<count;i++)reserved_guard.readonly[reserved_guard.readonly_count++]=batch[i];
 reserved_guard.state=VMM_GUARD_ACTIVE;
 return unique;
}
static bool readonly_guard_held(const struct vmm_reserved_guard *g,uint64_t root) {
 if(!reserved_guard_aperture_held(g,root))return false;
 uint64_t cr0;
#ifdef SRVROS_VMM_HOST_TEST
 extern uint64_t vmm_test_guard_cr0(void);
 cr0=vmm_test_guard_cr0();
#else
 __asm__ volatile("mov %%cr0,%0" : "=r"(cr0) : : "memory");
#endif
 return cr0&(1ull<<16);
}
static const struct vmm_alias_span *readonly_alias(uint64_t page) {
 /* Admission inventoried the whole root. All VMM mutators reject writes
  * to the registered leaf and new aliases of this physical page. */
 for(unsigned i=0;i<reserved_guard.readonly_count;i++)
  if(reserved_guard.readonly[i].physical==page)return &reserved_guard.readonly[i];
 return NULL;
}
bool vmm_reserved_guard_readonly_registers_held(const struct vmm_reserved_guard *g,uint64_t root,
                                                const uint64_t *pages,unsigned count) {
 if(!pages || !count || count>reserved_guard.readonly_count || !readonly_guard_held(g,root))return false;
 for(unsigned i=0;i<count;i++)if(!readonly_alias(pages[i]))return false;
 return true;
}
bool vmm_reserved_guard_readonly_alias_held(const struct vmm_reserved_guard *g,uint64_t root,
                                            uint64_t page,uint64_t alias) {
 if(!alias || !readonly_guard_held(g,root))return false;
 const struct vmm_alias_span *span=readonly_alias(page);
 return span && span->virtual_base==alias;
}
/* Protect an existing unique MMIO writer alongside the aperture/GGTT loan.
 * The initial and closing walks run under the mutator barrier. An uncertain
 * return keeps both the borrower and the guard alive. */
bool vmm_reserved_guard_writer_held(const struct vmm_reserved_guard *g,uint64_t root,
                                    uint64_t page,uint64_t alias,const void *owner) {
 if(!owner || !page || !alias || ((page|alias)&4095) || reserved_guard.writer!=owner ||
    !reserved_guard_aperture_held(g,root))return false;
 for(unsigned i=0;i<reserved_guard.writer_count;i++) {
  const struct vmm_alias_span *span=&reserved_guard.writer_spans[i];
  if(page>=span->physical && page-span->physical<(uint64_t)span->pages*4096 &&
     alias>=span->virtual_base && alias-span->virtual_base==page-span->physical)return true;
 }
 return false;
}
static bool audit_writers(const struct vmm_reserved_guard *g,uint64_t root,
                          const struct vmm_alias_span *spans,unsigned count) {
 reserved_guard.state=VMM_GUARD_CHECKING;
 bool ok=reserved_writers_observe(root,spans,count);
 if(!reserved_guard_identity(g) || reserved_guard.state!=VMM_GUARD_CHECKING ||
    alias_inventory_cr4()!=reserved_guard.cr4 || alias_inventory_efer()!=reserved_guard.efer ||
    (reserved_guard_flags()&512) || read_cr3()!=root || (!ok && reserved_guard.writer)) {
  reserved_guard.state=VMM_GUARD_FAULT;
  return false;
 }
 reserved_guard.state=VMM_GUARD_ACTIVE;
 return ok;
}
static bool writer_admissible(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,uint64_t alias) {
 return page && alias && !((page|alias)&4095) && reserved_guard.register_page!=page &&
        alias!=reserved_guard.register_alias && !vmm_reserved_guard_excludes_io_page(g,root,page);
}
bool vmm_reserved_guard_pin_writers(const struct vmm_reserved_guard *g,uint64_t root,
    const struct vmm_alias_span *input,unsigned count,const void *owner) {
 if(!owner || reserved_guard.writer || !count || count>VMM_WRITER_SPANS || !input ||
    __atomic_load_n(&reserved_mutations,__ATOMIC_SEQ_CST) ||
    !reserved_guard_aperture_held(g,root))return false;
 struct vmm_alias_span spans[VMM_WRITER_SPANS];
 for(unsigned i=0;i<count;i++) {
  spans[i]=input[i];
  if(!spans[i].pages || spans[i].pages>4)return false;
  uint64_t last=(uint64_t)(spans[i].pages-1)*4096;
  if(spans[i].physical>UINT64_MAX-last || spans[i].virtual_base>UINT64_MAX-last)return false;
  for(unsigned j=0;j<i;j++) {
   uint64_t prior=(uint64_t)(spans[j].pages-1)*4096;
   if((spans[i].physical<=spans[j].physical+prior && spans[j].physical<=spans[i].physical+last) ||
      (spans[i].virtual_base<=spans[j].virtual_base+prior && spans[j].virtual_base<=spans[i].virtual_base+last))
    return false;
  }
  for(uint64_t off=0;off<=last;off+=4096)
   if(!writer_admissible(g,root,spans[i].physical+off,spans[i].virtual_base+off))return false;
 }
 if(!audit_writers(g,root,spans,count))return false;
 for(unsigned i=0;i<count;i++)reserved_guard.writer_spans[i]=spans[i];
 reserved_guard.writer_count=count;reserved_guard.writer=owner;
 return true;
}
static bool pin_writers(const struct vmm_reserved_guard *g,uint64_t root,struct vmm_alias_span first,
                        struct vmm_alias_span second,const void *owner) {
 const struct vmm_alias_span spans[]={first,second};
 return vmm_reserved_guard_pin_writers(g,root,spans,second.pages?2:1,owner);
}
bool vmm_reserved_guard_pin_writer(const struct vmm_reserved_guard *g,uint64_t root,
                                   uint64_t page,uint64_t alias,const void *owner) {
 return pin_writers(g,root,(struct vmm_alias_span){alias,page,1},(struct vmm_alias_span){0},owner);
}
bool vmm_reserved_guard_pin_writer_pair(const struct vmm_reserved_guard *g,uint64_t root,
    uint64_t page,uint64_t alias,uint64_t second_page,uint64_t second_alias,const void *owner) {
 return pin_writers(g,root,(struct vmm_alias_span){alias,page,1},
                    (struct vmm_alias_span){second_alias,second_page,1},owner);
}
bool vmm_reserved_guard_pin_writer_window(const struct vmm_reserved_guard *g,uint64_t root,
    uint64_t page,uint64_t alias,unsigned pages,const void *owner) {
 return pages<=4 && pin_writers(g,root,(struct vmm_alias_span){alias,page,pages},
                               (struct vmm_alias_span){0},owner);
}
bool vmm_reserved_guard_check_writer(const struct vmm_reserved_guard *g,uint64_t root,
                                     uint64_t page,uint64_t alias,const void *owner) {
 return vmm_reserved_guard_writer_held(g,root,page,alias,owner) &&
        !__atomic_load_n(&reserved_mutations,__ATOMIC_SEQ_CST) &&
        audit_writers(g,root,reserved_guard.writer_spans,reserved_guard.writer_count);
}
bool vmm_reserved_guard_unpin_writer(const struct vmm_reserved_guard *g,uint64_t root,
                                     uint64_t page,uint64_t alias,const void *owner) {
 const struct vmm_alias_span *first=&reserved_guard.writer_spans[0];
 if(page!=first->physical || alias!=first->virtual_base ||
    !vmm_reserved_guard_check_writer(g,root,page,alias,owner))return false;
 reserved_guard.writer=NULL;reserved_guard.writer_count=0;
 return true;
}
bool vmm_reserved_guard_pin_io_page(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,const void *child) {
 if(!child || reserved_guard.io_borrower || !vmm_reserved_guard_io_page_held(g,root,page))return false;
 reserved_guard.io_borrower=child;
 return true;
}
bool vmm_reserved_guard_io_page_pinned(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,const void *child) {
 return child && reserved_guard.io_borrower==child && vmm_reserved_guard_io_page_held(g,root,page);
}
/* Every aperture alias must be excluded by the original live borrow. */
bool vmm_reserved_guard_io_range_pinned(const struct vmm_reserved_guard *g,uint64_t root,
                                        uint64_t first,unsigned pages,const void *child) {
 if(!pages || pages>1+VMM_GUARD_IO_LIMIT || first>UINT64_MAX-4096ull*(pages-1) ||
    (!first || (first&4095)) || !vmm_reserved_guard_io_page_pinned(g,root,reserved_guard.io_page,child))return false;
 for(unsigned i=0;i<pages;i++){
  if(first+4096ull*i==reserved_guard.io_page)continue;
  unsigned j=0;
  while(j<reserved_guard.port_count && reserved_guard.ports[j]!=first+4096ull*i)++j;
  if(j==reserved_guard.port_count)return false;
 }
 return true;
}
bool vmm_reserved_guard_unpin_io_page(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,const void *child) {
 if(!vmm_reserved_guard_io_page_pinned(g,root,page,child))return false;
 if(reserved_guard.register_alias) {
  reserved_guard.state=VMM_GUARD_CHECKING;
  if(!reserved_register_observe(root,reserved_guard.register_page,reserved_guard.register_alias) ||
     !reserved_guard_identity(g) || reserved_guard.state!=VMM_GUARD_CHECKING ||
     alias_inventory_cr4()!=reserved_guard.cr4 || alias_inventory_efer()!=reserved_guard.efer ||
     (reserved_guard_flags()&512) || read_cr3()!=root) {
   reserved_guard.state=VMM_GUARD_FAULT;return false;
  }
  reserved_guard.state=VMM_GUARD_ACTIVE;
  reserved_guard.register_alias=0;
 }
 reserved_guard.io_borrower=NULL;
 return true;
}
bool vmm_reserved_guard_pin_register(const struct vmm_reserved_guard *g,uint64_t root,uint64_t aperture,
 uint64_t reg,uint64_t alias,const void *child) {
 if(!child || !reg || !alias || reserved_guard.register_page!=reg || reserved_guard.io_borrower ||
    __atomic_load_n(&reserved_mutations,__ATOMIC_SEQ_CST) ||
    !vmm_reserved_guard_io_page_held(g,root,aperture))return false;
 /* Exclude recursive mutation or close during the full reverse walk. */
 reserved_guard.state=VMM_GUARD_CHECKING;
 bool ok=reserved_register_observe(root,reg,alias);
 if(!reserved_guard_identity(g) || reserved_guard.state!=VMM_GUARD_CHECKING ||
    alias_inventory_cr4()!=reserved_guard.cr4 || alias_inventory_efer()!=reserved_guard.efer ||
    (reserved_guard_flags()&512) || read_cr3()!=root) {
  reserved_guard.state=VMM_GUARD_FAULT;return false;
 }
 reserved_guard.state=VMM_GUARD_ACTIVE;
 if(!ok)return false;
 reserved_guard.register_alias=alias;
 reserved_guard.io_borrower=child;
 return true;
}
bool vmm_reserved_guard_register_pinned(const struct vmm_reserved_guard *g,uint64_t root,uint64_t aperture,
 uint64_t reg,uint64_t alias,const void *child) {
 return alias && alias==reserved_guard.register_alias && reg==reserved_guard.register_page &&
        vmm_reserved_guard_io_page_pinned(g,root,aperture,child);
}
static bool reserved_guard_validate(struct vmm_reserved_guard *g,bool close,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 if(d)*d=(struct vmm_unmapped_detail){0};
#ifdef SRVROS_PRO121_SCHEDULE_VM
 if(!window_owner())return reserved_guard_fail(d,VMM_ALIAS_BUSY);
#endif
 if(!out || !reserved_guard_identity(g)) {
  if(g && reserved_guard.owner==g)reserved_guard.state=VMM_GUARD_FAULT;
  return reserved_guard_fail(d,VMM_ALIAS_GUARD);
 }
 if(reserved_guard.state!=VMM_GUARD_ACTIVE || (close && (reserved_guard.io_borrower || reserved_guard.writer)) || __atomic_load_n(&reserved_mutations,__ATOMIC_SEQ_CST))
  return reserved_guard_fail(d,VMM_ALIAS_BUSY);
 reserved_guard.state=VMM_GUARD_CHECKING;
 if(!reserved_guard_observe(out,d)) {reserved_guard.state=VMM_GUARD_FAULT;return false;}
 if(close){reserved_guard.owner=NULL;reserved_guard.state=VMM_GUARD_EMPTY;}
 else reserved_guard.state=VMM_GUARD_ACTIVE;
 return true;
}
bool vmm_reserved_guard_check(struct vmm_reserved_guard *g,struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 return reserved_guard_validate(g,false,out,d);
}
bool vmm_reserved_guard_close(struct vmm_reserved_guard *g,struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
 return reserved_guard_validate(g,true,out,d);
}
