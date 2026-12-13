/* Guard the actual VMM mutators and whole-root walker, not a parallel model. */
static void vmm_reserved_lookup_hook(void);
static void vmm_reserved_switch_hook(void);
static void vmm_unmapped_efer_hook(void);
#define SRVROS_VMM_RESERVED_TEST
#define SRVROS_VMM_UNMAPPED_CONTEXT_TEST
#define SRVROS_VMM_ALIAS_FIXTURE_MAIN guard_alias_regression
#include "test_vmm_alias_inventory.c"
static struct vmm_reserved_guard guard,other;
static struct vmm_physical_span pair[2];
static struct vmm_unmapped_detail why;
static unsigned checks,tags,bad_tag,hook,efer_fault,efer_target;
static bool recursive;
static uint64_t guard_cr0=1ull<<16;
uint64_t vmm_test_guard_cr0(void) { return guard_cr0; }
void console_printf(const char *fmt,...) {(void)fmt;assert(0 && "blocked init reached console");}
static void vmm_unmapped_efer_hook(void) {
 if(efer_target && efer_calls==efer_target) {
  if(efer_fault==1)test_rflags|=512;
  if(efer_fault==2)test_cr3^=4096;
 }
}
static bool begin(struct vmm_reserved_guard *g) {
 return vmm_reserved_guard_begin(g,root,pair,2,52,&ram[1],1,&result,&why);
}
static void vmm_reserved_lookup_hook(void) {
 if(hook!=1 || recursive)return;
 recursive=true;struct vmm_unmapped_detail d;struct vmm_alias_inventory inv;
 assert(!vmm_reserved_guard_begin(&other,root,pair,2,52,&ram[1],1,&inv,&d));
 assert(d.walk.reason==VMM_ALIAS_BUSY && !other.object && reserved_mutations);
 recursive=false;++checks;
}
static void vmm_reserved_switch_hook(void) {
 if(hook!=3)return;
 struct vmm_unmapped_detail d;struct vmm_alias_inventory inv;
 assert(!vmm_reserved_guard_begin(&other,root,pair,2,52,&ram[1],1,&inv,&d));
 assert(d.walk.reason==VMM_ALIAS_BUSY && !other.object && reserved_mutations);++checks;
}
bool pmm_frame_has_tag(uint64_t physical,enum pmm_frame_tag tag) {
 if(physical>=0x8ad03000 && physical<0x8ad06000) { assert(tag==PMM_FRAME_RESERVED); return true; }
 if(physical==0x8b811000) {
  assert(tag==PMM_FRAME_RESERVED);
  return bad_tag!=UINT32_MAX;
 }
 assert(tag==PMM_FRAME_RESERVED && physical==pa+(tags%3072)*4096ull);++tags;
 if(hook==2 && !recursive) {
  recursive=true;struct vmm_unmapped_detail d;struct vmm_alias_inventory inv;
  assert(reserved_guard.owner==&guard);
  assert(!vmm_reserved_guard_begin(&other,root,pair,2,52,&ram[1],1,&inv,&d) && d.walk.reason==VMM_ALIAS_BUSY);
  assert(!vmm_reserved_guard_check(&guard,&inv,&d) && d.walk.reason==VMM_ALIAS_BUSY);
  assert(!vmm_reserved_guard_close(&guard,&inv,&d) && d.walk.reason==VMM_ALIAS_BUSY);
  assert(!vmm_map_page(va,pa,3));
  uint64_t new_root=123;assert(!vmm_create_address_space(&new_root) && !new_root);
  recursive=false;++checks;
 }
 return !bad_tag || tags%3072!=bad_tag%3072;
}
static void setup(void) {
 assert(!reserved_guard.owner && !reserved_mutations);
 layout();memset(&guard,0,sizeof(guard));memset(&other,0,sizeof(other));
 for(unsigned n=0;n<6;n++)memset(t[3+n],0,4096);
 pair[0]=(struct vmm_physical_span){pa,1536};pair[1]=(struct vmm_physical_span){pa+1536*4096ull,1536};
 tags=bad_tag=hook=efer_fault=efer_target=efer_calls=0;recursive=false;
}
static void reset_fault(void) {
 assert(reserved_guard.owner==&guard && reserved_guard.state==VMM_GUARD_FAULT);
 /* Simulate a new machine reset; no production force-release API exists. */
 memset(&reserved_guard,0,sizeof(reserved_guard));reserved_mutations=0;
}
static void refused_map(unsigned route,uint64_t physical,uint64_t flags) {
 uint64_t saved[9][512];for(unsigned i=0;i<9;i++)memcpy(saved[i],t[i],4096);
 unsigned read=table_reads;uint64_t catalog=kernel_mapping_count;
 bool ok=route==0?vmm_map_page(va,physical,flags):route==1?vmm_map_page_in_space(root,va,physical,flags):vmm_ensure_page_in_space(root,va,physical,flags);
 assert(!ok && read==table_reads && catalog==kernel_mapping_count && !reserved_mutations);
 for(unsigned i=0;i<9;i++)assert(!memcmp(saved[i],t[i],4096));
 ++checks;
}
static void dual_aperture(void) {
 const struct vmm_physical_span a={0xb3040000,1536}, b={0xb1080000,1484};
 const uint64_t end=b.physical+4096ull*b.pages;
 uint64_t ports[]={0xc0002000,0xc0065000,0xc006e000,0xc0003000,0xc0004000,0xc0005000,
                   0xc0006000,0xc0007000,0xc1610000,0xc1611000,0xc1612000,0xc1613000};
 struct vmm_physical_span spans[]={{pa,1024},{pa+1024*4096ull,1024},{pa+2048*4096ull,1024},{0x8ad03000,3}};
 setup();
#define DUAL(x,y) vmm_reserved_guard_begin_dual_aperture_ports(&guard,root,spans,4,52,&ram[1],1,x,y,ports,12,&result,&why)
 t[3][7]=0x8ad05003;
 assert(!DUAL(a,b) && why.physical==0x8ad05000);
 setup();
 ports[11]=ports[8];
 assert(!DUAL(a,b));
 ports[11]=0xc1613000;
 t[3][7]=ports[11]|3;
 assert(!DUAL(a,b) && why.physical==ports[11]);
 setup();
 struct vmm_physical_span overlap={end-4096,2};
 assert(!DUAL(overlap,b) && !DUAL(b,overlap) && !DUAL(b,b));
 ports[1]=end-4096;
 assert(!DUAL(a,b));
 ports[1]=0xc0065000;
 t[3][7]=(end-4096)|3;
 assert(!DUAL(a,b) && why.walk.reason==VMM_ALIAS_PRESENT && why.physical==end-4096);
 setup();
 assert(DUAL(a,b));
 assert(vmm_reserved_guard_aperture_held(&guard,root,a) && vmm_reserved_guard_aperture_held(&guard,root,b));
 assert(!vmm_reserved_guard_aperture_held(&guard,root,overlap));
 for(unsigned route=0;route<3;route++) {
  for(unsigned i=0;i<3;i++)refused_map(route,0x8ad03000+4096*i,3);
  refused_map(route,a.physical,3);
  refused_map(route,b.physical,3);
  refused_map(route,end-4096,3);
  refused_map(route,ports[1],3);
  for(unsigned i=8;i<12;i++) {
   assert(vmm_reserved_guard_excludes_io_page(&guard,root,ports[i]));
   refused_map(route,ports[i],3);
  }
  refused_map(route,pa+3071*4096ull,3);
 }
 assert(vmm_reserved_guard_check(&guard,&result,&why));
 assert(vmm_reserved_guard_close(&guard,&result,&why));
 setup();
 assert(DUAL(a,b));
 t[3][7]=(end-4096)|3;
 assert(!vmm_reserved_guard_close(&guard,&result,&why) && why.physical==end-4096);
 reset_fault();
#undef DUAL
}
static void submission_window(void) {
 const uint64_t aperture=0xb2200000,backing=0x8b811000,reg=0xc0811000;
 uint64_t original[]={0xc0002000,0xc0012000,0xc001c000,0xc001a000,0xc0022000,0xc0014000,0xc006e000,0xc0065000,0xb2201000,0xb2202000,0xb2203000,0xb2204000};
 uint64_t ports[12];
 uint64_t too_many[VMM_GUARD_IO_LIMIT+1]={0};
 memcpy(too_many,original,sizeof(original));
 for(unsigned i=12;i<=VMM_GUARD_IO_LIMIT;i++)too_many[i]=0xc0880000+i*4096;
 setup();
 assert(!vmm_reserved_guard_begin_submission_window(&guard,root,pair,2,52,&ram[1],1,
         aperture,backing,reg,too_many,VMM_GUARD_IO_LIMIT+1,&result,&why) && !reserved_guard.owner);
 memcpy(ports,original,sizeof(ports));
 for(unsigned n=0;n<12;n++){
  setup();
  t[3][7]=ports[n]|3;
  assert(!vmm_reserved_guard_begin_submission_window(&guard,root,pair,2,52,&ram[1],1,
         aperture,backing,reg,ports,12,&result,&why));
  assert(why.walk.reason==VMM_ALIAS_PRESENT && !reserved_guard.owner);
 }
 setup();
 assert(vmm_reserved_guard_begin_submission_window(&guard,root,pair,2,52,&ram[1],1,
        aperture,backing,reg,ports,12,&result,&why));
 memset(ports,0,sizeof(ports)); /* The caller can discard its list. */
 int child;
 for(unsigned i=0;i<12;i++)assert(vmm_reserved_guard_excludes_io_page(&guard,root,original[i]));
 assert(vmm_reserved_guard_excludes_io_page(&guard,root,aperture));
 assert(!vmm_reserved_guard_excludes_io_page(&guard,root,aperture+5*4096));
 assert(!vmm_reserved_guard_excludes_io_page(&guard,root+4096,aperture));
 assert(vmm_reserved_guard_pin_io_page(&guard,root,aperture,&child));
 assert(vmm_reserved_guard_io_range_pinned(&guard,root,aperture,5,&child));
 for(unsigned i=0;i<8;i++)assert(vmm_reserved_guard_io_range_pinned(&guard,root,original[i],1,&child));
 assert(!vmm_reserved_guard_io_range_pinned(&guard,root,aperture,6,&child));
 assert(vmm_reserved_guard_unpin_io_page(&guard,root,aperture,&child));
 for(unsigned n=0;n<12;n++)for(unsigned route=0;route<3;route++)refused_map(route,original[n],3);
 assert(vmm_reserved_guard_check(&guard,&result,&why));
 assert(vmm_map_page_in_space(root,va+4096,original[0]+4096,3));
 assert(vmm_unmap_page_in_space(root,va+4096,NULL));
 assert(vmm_reserved_guard_close(&guard,&result,&why));
 assert(vmm_map_page_in_space(root,va,original[7],3));
 assert(vmm_unmap_page_in_space(root,va,NULL));
 setup();
 assert(vmm_reserved_guard_begin_submission_window(&guard,root,pair,2,52,&ram[1],1,
        aperture,backing,reg,original,12,&result,&why));
 t[3][7]=original[7]|3; /* Simulate a bypass outside the guarded mutators. */
 assert(!vmm_reserved_guard_close(&guard,&result,&why));
 assert(why.walk.reason==VMM_ALIAS_PRESENT);
 reset_fault();
}
static void command_aperture(void) {
 const uint64_t first=0xb2201000, ports[]={first+8192,first+4096,first+12288};
 int borrower;
 setup();
 assert(vmm_reserved_guard_begin_submission_window(&guard,root,pair,2,52,&ram[1],1,
         first,0x8b811000,0xc0811000,ports,3,&result,&why));
 const uint64_t pipe=0xc0071000;
 assert(!vmm_reserved_guard_exclude_io_range(&guard,root+4096,pipe,2));
 assert(!vmm_reserved_guard_exclude_io_range(&guard,root,pipe,VMM_GUARD_IO_LIMIT-2));
 assert(!vmm_reserved_guard_exclude_io_range(&guard,root,first,2));
 t[3][7]=(pipe+4096)|3;
 assert(!vmm_reserved_guard_exclude_io_range(&guard,root,pipe,2));
 assert(!vmm_reserved_guard_excludes_io_page(&guard,root,pipe));
 assert(!vmm_reserved_guard_excludes_io_page(&guard,root,pipe+4096));
 t[3][7]=0;
 assert(vmm_reserved_guard_exclude_io_range(&guard,root,pipe,2));
 for(unsigned route=0;route<3;route++)for(unsigned i=0;i<2;i++)refused_map(route,pipe+4096*i,3);
 assert(!vmm_reserved_guard_io_range_pinned(&guard,root,first,4,&borrower));
 assert(vmm_reserved_guard_pin_io_page(&guard,root,first,&borrower));
 assert(!vmm_reserved_guard_exclude_io_range(&guard,root,pipe+8192,1));
 assert(vmm_reserved_guard_io_range_pinned(&guard,root,pipe,2,&borrower));
 assert(vmm_reserved_guard_io_range_pinned(&guard,root,first,4,&borrower));
 assert(vmm_reserved_guard_io_range_pinned(&guard,root,first+4096,3,&borrower));
 assert(!vmm_reserved_guard_io_range_pinned(&guard,root,first,5,&borrower));
 assert(!vmm_reserved_guard_io_range_pinned(&guard,root,first,0,&borrower));
 assert(!vmm_reserved_guard_io_range_pinned(&guard,root,first,4,&other));
 assert(vmm_reserved_guard_unpin_io_page(&guard,root,first,&borrower));
 assert(!vmm_reserved_guard_io_range_pinned(&guard,root,first,4,&borrower));
 assert(vmm_reserved_guard_close(&guard,&result,&why));
 assert(vmm_map_page_in_space(root,va,pipe,3));
 assert(vmm_unmap_page_in_space(root,va,NULL));
}
static void second_scanout_aperture(void) {
 const uint64_t page=0xb3003000,first=0xb3040000,last=first+1535*4096ull;
 const struct vmm_physical_span aperture={first,1536};
 for(unsigned fault=0;fault<5;fault++) {
  setup();
  const struct vmm_physical_span spans[]={{pa,1},{pa+4096,1535},
    {pa+1536*4096ull,1532},{pa+3068*4096ull,4}};
  const struct vmm_physical_span alternate=fault==1?(struct vmm_physical_span){page,1536}:aperture;
  if(fault==2)t[3][7]=last|3;
  if(fault==3)bad_tag=3072;
  bool ok=vmm_reserved_guard_begin_io_page_and_aperture(&guard,root,spans,4,52,&ram[1],1,page,alternate,&result,&why);
  if(fault>=1 && fault<=3) {
   assert(!ok && !reserved_guard.owner);
   assert(why.walk.reason==(fault==1?VMM_ALIAS_INPUT:fault==2?VMM_ALIAS_PRESENT:VMM_ALIAS_PMM_RESERVED));
   continue;
  }
  assert(ok && vmm_reserved_guard_io_page_held(&guard,root,page));
  assert(vmm_reserved_guard_aperture_held(&guard,root,aperture));
  assert(!vmm_reserved_guard_aperture_held(&guard,root,(struct vmm_physical_span){first,1535}));
  assert(!vmm_reserved_guard_aperture_held(&guard,root+4096,aperture));
  for(unsigned route=0;route<3;route++) {
   refused_map(route,first,3);
   refused_map(route,last,3);
   refused_map(route,spans[3].physical+3*4096,3);
  }
  unsigned child;
  assert(vmm_reserved_guard_pin_io_page(&guard,root,page,&child));
  assert(!vmm_reserved_guard_close(&guard,&result,&why));
  assert(vmm_reserved_guard_unpin_io_page(&guard,root,page,&child));
  assert(vmm_reserved_guard_check(&guard,&result,&why));
  if(fault==4)t[3][7]=last|3;
  assert(vmm_reserved_guard_close(&guard,&result,&why)==!fault);
  assert(!vmm_reserved_guard_aperture_held(&guard,root,aperture));
  if(fault==4) {
   assert(why.walk.reason==VMM_ALIAS_PRESENT);
   reset_fault();
  } else {
   assert(vmm_map_page_in_space(root,va,last,3));
  }
 }
}
static void scanout_aperture(void) {
 const struct vmm_physical_span aperture={0xb3040000,3072};
 const uint64_t last=aperture.physical+4096ull*(aperture.pages-1);
 int borrower;
 setup();
 t[3][7]=last|3;
 assert(!vmm_reserved_guard_begin_aperture(&guard,root,pair,2,52,&ram[1],1,aperture,&result,&why));
 assert(why.walk.reason==VMM_ALIAS_PRESENT && why.physical==last && !reserved_guard.owner);
 setup();
 assert(!vmm_reserved_guard_begin_aperture(&guard,root,pair,2,52,&ram[1],1,
        (struct vmm_physical_span){pa-4096,2},&result,&why));
 assert(why.walk.reason==VMM_ALIAS_INPUT);
 assert(!vmm_reserved_guard_begin_aperture(&guard,root,pair,2,52,&ram[1],1,
        (struct vmm_physical_span){(1ull<<52)-4096,2},&result,&why));
 assert(why.walk.reason==VMM_ALIAS_INPUT);
 assert(vmm_reserved_guard_begin_aperture(&guard,root,pair,2,52,&ram[1],1,aperture,&result,&why));
 assert(!vmm_reserved_guard_pin_io_page(&guard,root,aperture.physical,&borrower));
 for(unsigned route=0;route<3;route++) {
  refused_map(route,aperture.physical,3);
  refused_map(route,aperture.physical+4096ull*1536,3);
  refused_map(route,last,3);
 }
 assert(vmm_map_page_in_space(root,va,last+4096,3));
 assert(vmm_unmap_page_in_space(root,va,NULL));
 assert(vmm_reserved_guard_check(&guard,&result,&why));
 assert(vmm_reserved_guard_close(&guard,&result,&why));
 assert(vmm_map_page_in_space(root,va,last,3));
 assert(vmm_unmap_page_in_space(root,va,NULL));

 const uint64_t ports[]={0xc0002000,0xc0065000};
 const uint64_t overlap[]={last};
 setup();
 assert(!vmm_reserved_guard_begin_aperture_ports(&guard,root,pair,2,52,&ram[1],1,
        aperture,overlap,1,&result,&why) && why.walk.reason==VMM_ALIAS_INPUT);
 t[3][7]=ports[1]|3;
 assert(!vmm_reserved_guard_begin_aperture_ports(&guard,root,pair,2,52,&ram[1],1,
        aperture,ports,2,&result,&why) && why.walk.reason==VMM_ALIAS_PRESENT && why.physical==ports[1]);
 setup();
 assert(vmm_reserved_guard_begin_aperture_ports(&guard,root,pair,2,52,&ram[1],1,
        aperture,ports,2,&result,&why));
 assert(vmm_reserved_guard_excludes_io_page(&guard,root,last));
 assert(vmm_reserved_guard_excludes_io_page(&guard,root,ports[1]));
 assert(!vmm_reserved_guard_excludes_io_page(&guard,root,ports[1]+1));
 assert(!vmm_reserved_guard_excludes_io_page(&guard,root+4096,ports[1]));
 assert(!vmm_reserved_guard_pin_io_page(&guard,root,aperture.physical,&borrower));
 for(unsigned route=0;route<3;route++)refused_map(route,ports[1],3);
 const uint64_t unit=0xfed90000, flags=VMM_PAGE_PRESENT|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE;
 assert(!vmm_reserved_guard_pin_writer(&guard,root,ports[1],va,&borrower));
 assert(vmm_map_page_in_space(root,va,unit,flags));
 assert(vmm_reserved_guard_pin_writer(&guard,root,unit,va,&borrower));
 assert(vmm_reserved_guard_writer_held(&guard,root,unit,va,&borrower));
 assert(!vmm_unmap_page_in_space(root,va,NULL) && !vmm_reserved_guard_close(&guard,&result,&why));
 assert(vmm_reserved_guard_unpin_writer(&guard,root,unit,va,&borrower));
 assert(vmm_unmap_page_in_space(root,va,NULL));
 assert(vmm_reserved_guard_check(&guard,&result,&why));
 t[3][7]=ports[1]|3;
 assert(!vmm_reserved_guard_close(&guard,&result,&why) && why.walk.reason==VMM_ALIAS_PRESENT && why.physical==ports[1]);
 reset_fault();

 setup();
 assert(vmm_reserved_guard_begin_aperture(&guard,root,pair,2,52,&ram[1],1,aperture,&result,&why));
 t[3][7]=last|3; /* A bypass must still be caught at retirement. */
 assert(!vmm_reserved_guard_close(&guard,&result,&why));
 assert(why.walk.reason==VMM_ALIAS_PRESENT && why.physical==last);
 reset_fault();
}
static void register_window(void) {
 const uint64_t aperture=0xb2200000, backing=0x8b811000, reg=0xc0811000;
 const uint64_t flags=VMM_PAGE_PRESENT|VMM_PAGE_WRITABLE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE;
 int writer,other_writer;
 setup();
 bad_tag=UINT32_MAX;
 assert(!vmm_reserved_guard_begin_register_window(&guard,root,pair,2,52,&ram[1],1,
                                                  aperture,backing,reg,&result,&why));
 assert(why.walk.reason==VMM_ALIAS_PMM_RESERVED);
 setup();
 t[3][7]=backing|3;
 assert(!vmm_reserved_guard_begin_register_window(&guard,root,pair,2,52,&ram[1],1,
                                                  aperture,backing,reg,&result,&why));
 assert(why.walk.reason==VMM_ALIAS_PRESENT);
 setup();
 assert(vmm_reserved_guard_begin_register_window(&guard,root,pair,2,52,&ram[1],1,
                                                 aperture,backing,reg,&result,&why));
 assert(!vmm_reserved_guard_pin_register(&guard,root,aperture,reg,va,&writer));
 assert(vmm_reserved_guard_register_window_held(&guard,root,aperture,backing,reg));
 assert(!vmm_reserved_guard_register_window_held(&guard,root,aperture,backing+4096,reg));
 assert(!vmm_reserved_guard_register_window_held(&guard,root,aperture,backing,reg+4096));
 t[3][0]=reg|flags;
 t[3][8]=reg|flags; /* Even an otherwise identical second leaf is foreign. */
 assert(!vmm_reserved_guard_pin_register(&guard,root,aperture,reg,va,&writer));
 t[3][8]=0;
 const uint64_t bad_flags[]={VMM_PAGE_USER,VMM_PAGE_NO_EXECUTE,VMM_PAGE_WRITABLE,
                             VMM_PAGE_CACHE_DISABLE,VMM_PAGE_WRITE_THROUGH,0x80};
 for(unsigned i=0;i<sizeof(bad_flags)/sizeof(bad_flags[0]);i++) {
  t[3][0]^=bad_flags[i];
  assert(!vmm_reserved_guard_pin_register(&guard,root,aperture,reg,va,&writer));
  t[3][0]^=bad_flags[i];
 }
 assert(!vmm_reserved_guard_pin_register(&guard,root,aperture,reg+4096,va,&writer));
 assert(vmm_reserved_guard_pin_register(&guard,root,aperture,reg,va,&writer));
 assert(!vmm_reserved_guard_pin_register(&guard,root,aperture,reg,va,&other_writer));
 assert(!vmm_reserved_guard_register_pinned(&guard,root,aperture,reg,va,&other_writer));
 assert(!vmm_reserved_guard_close(&guard,&result,&why));
 for(unsigned route=0;route<3;route++)refused_map(route,reg+4096,3);
 assert(!vmm_map_page(va+4096,reg,flags));
 assert(!vmm_map_page_in_space(root,va+4096,backing,flags));
 assert(!vmm_ensure_page_in_space(root,va+4096,aperture,flags));
 assert(!vmm_unmap_page(va,NULL) && !vmm_protect_page_in_space(root,va,3));
 assert(vmm_map_page_in_space(root,va+4096,reg+4096,flags));
 assert(vmm_unmap_page_in_space(root,va+4096,NULL));
 assert(t[3][0]==(reg|flags));
 assert(vmm_reserved_guard_register_pinned(&guard,root,aperture,reg,va,&writer));
 assert(vmm_reserved_guard_unpin_io_page(&guard,root,aperture,&writer));
 assert(vmm_unmap_page(va,NULL));
 assert(vmm_reserved_guard_close(&guard,&result,&why));
}
/* Both pinned CPU register pages coexist with the immutable peer. Only the
 * original writer can return its alias after the closing whole-root walk. */
static void command_writer(void) {
 const uint64_t aperture=0xb2200000,backing=0x8b811000,ggtt=0xc0811000,bcs=0xc0022000,tlb=0xc0004000;
 const uint64_t ro=VMM_PAGE_PRESENT|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE,rw=ro|VMM_PAGE_WRITABLE;
 int publication,request;
 for(unsigned paired=0;paired<2;++paired) for(unsigned drift=0;drift<2;++drift) {
  setup();
  assert(vmm_reserved_guard_begin_register_window(&guard,root,pair,2,52,&ram[1],1,aperture,backing,ggtt,&result,&why));
  t[3][0]=ggtt|rw;t[3][1]=bcs|ro;t[3][2]=0xc0002000|ro;
  struct vmm_alias_span peer={va+8192,0xc0002000,1};
  assert(vmm_reserved_guard_hold_readonly_registers(&guard,root,&peer,1));
  assert(vmm_reserved_guard_pin_register(&guard,root,aperture,ggtt,va,&publication));
  uint64_t alias=va+4096;
  assert(!vmm_reserved_guard_pin_writer(&guard,root,bcs,alias,&request));
  t[3][1]=t[3][3]=bcs|rw;
  assert(!vmm_reserved_guard_pin_writer(&guard,root,bcs,alias,&request));
  t[3][3]=0;
  assert(!vmm_reserved_guard_pin_writer(&guard,root,bcs,va,&request));
  assert(!vmm_reserved_guard_pin_writer(&guard,root,ggtt,va,&request));
  if(paired) {
   const uint64_t second=va+4*4096;
   t[3][4]=tlb|ro;
   assert(!vmm_reserved_guard_pin_writer_pair(&guard,root,bcs,alias,tlb,second,&request));
   assert(!vmm_reserved_guard_writer_held(&guard,root,bcs,alias,&request));
   t[3][4]=tlb|rw;
   assert(!vmm_reserved_guard_pin_writer_pair(&guard,root,bcs,alias,bcs,second,&request));
   assert(!vmm_reserved_guard_pin_writer_pair(&guard,root,bcs,alias,tlb,alias,&request));
   /* Pipe A, invalidation register and three adjacent PTE pages. */
   const uint64_t window=0xc0881000,third=va+5*4096;
   for(unsigned j=0;j<3;j++)t[3][5+j]=(window+j*4096)|rw;
   struct vmm_alias_span group[]={{alias,bcs,1},{second,tlb,1},{third,window,3}};
   assert(!vmm_reserved_guard_pin_writers(&guard,root,group,VMM_WRITER_SPANS+1,&request));
   group[2]=group[0];
   assert(!vmm_reserved_guard_pin_writers(&guard,root,group,3,&request));
   group[2]=(struct vmm_alias_span){third,window,3};
   t[3][7]&=~VMM_PAGE_WRITABLE;
   assert(!vmm_reserved_guard_pin_writers(&guard,root,group,3,&request));
   t[3][7]|=VMM_PAGE_WRITABLE;
   assert(vmm_reserved_guard_pin_writers(&guard,root,group,3,&request));
   for(unsigned j=0;j<3;j++) {
    assert(vmm_reserved_guard_writer_held(&guard,root,window+j*4096,third+j*4096,&request));
    assert(!vmm_unmap_page(third+j*4096,NULL));
    assert(!vmm_map_page_in_space(root,va+12288,window+j*4096,rw));
   }
   assert(vmm_reserved_guard_unpin_writer(&guard,root,bcs,alias,&request));
   for(unsigned j=0;j<3;j++)t[3][5+j]=0;
   assert(vmm_reserved_guard_pin_writer_pair(&guard,root,bcs,alias,tlb,second,&request));
   assert(vmm_reserved_guard_writer_held(&guard,root,tlb,second,&request));
   assert(!vmm_reserved_guard_unpin_writer(&guard,root,tlb,second,&request));
   assert(!vmm_map_page_in_space(root,va+12288,tlb,rw) && !vmm_unmap_page(second,NULL));
   assert(!vmm_protect_page_in_space(root,second,ro));
  } else assert(vmm_reserved_guard_pin_writer(&guard,root,bcs,alias,&request));
  assert(!vmm_reserved_guard_pin_writer(&guard,root,bcs,alias,&publication));
  assert(!vmm_reserved_guard_writer_held(&guard,root,bcs,alias,&publication));
  assert(!vmm_reserved_guard_unpin_writer(&guard,root,bcs,alias,&publication));
  assert(!vmm_map_page_in_space(root,va+12288,bcs,rw) && !vmm_unmap_page(alias,NULL));
  assert(!vmm_protect_page_in_space(root,alias,ro) && !vmm_map_page_in_space(root,alias,ggtt,rw));
  assert(vmm_reserved_guard_readonly_registers_held(&guard,root,&peer.physical,1));
  assert(vmm_reserved_guard_check(&guard,&result,&why));
  assert(vmm_reserved_guard_unpin_io_page(&guard,root,aperture,&publication));
  assert(!vmm_reserved_guard_close(&guard,&result,&why));
  if(drift)t[3][3]=(paired?tlb:bcs)|rw;
  assert(vmm_reserved_guard_unpin_writer(&guard,root,bcs,alias,&request)==!drift);
  if(drift) {
   assert(reserved_guard.writer==&request && !vmm_reserved_guard_close(&guard,&result,&why));
   reset_fault();
  } else {
   assert(!vmm_reserved_guard_writer_held(&guard,root,bcs,alias,&request));
   assert(!vmm_reserved_guard_writer_held(&guard,root,tlb,va+4*4096,&request));
   assert(vmm_reserved_guard_close(&guard,&result,&why));
  }
 }
}
static void scanout_writer_window(void) {
 const uint64_t aperture=0xb2200000,ggtt=0xc0880000;
 const uint64_t flags=VMM_PAGE_PRESENT|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE;
 int surface;
 for(unsigned drift=0;drift<2;++drift) {
  setup();
  assert(vmm_reserved_guard_begin_io_page(&guard,root,pair,2,52,&ram[1],1,aperture,&result,&why));
  for(unsigned i=0;i<4;++i)t[3][i]=(ggtt+i*4096u)|flags;
  t[3][3]&=~VMM_PAGE_WRITABLE;
  assert(!vmm_reserved_guard_pin_writer_window(&guard,root,ggtt,va,4,&surface));
  assert(!vmm_reserved_guard_writer_held(&guard,root,ggtt,va,&surface));
  t[3][3]|=VMM_PAGE_WRITABLE;
  assert(!vmm_reserved_guard_pin_writer_window(&guard,root,ggtt,va,0,&surface));
  assert(!vmm_reserved_guard_pin_writer_window(&guard,root,ggtt,va,5,&surface));
  assert(vmm_reserved_guard_pin_writer_window(&guard,root,ggtt,va,4,&surface));
  for(unsigned i=0;i<4;++i) {
   uint64_t page=ggtt+i*4096u,alias=va+i*4096u;
   assert(vmm_reserved_guard_writer_held(&guard,root,page,alias,&surface));
   assert(!vmm_reserved_guard_writer_held(&guard,root,page,alias+4096,&surface));
   assert(!vmm_unmap_page(alias,NULL));
   assert(!vmm_map_page_in_space(root,va+4*4096,page,flags));
   assert(!vmm_protect_page_in_space(root,alias,flags&~VMM_PAGE_WRITABLE));
  }
  assert(vmm_reserved_guard_check(&guard,&result,&why));
  assert(!vmm_reserved_guard_unpin_writer(&guard,root,ggtt+4096,va+4096,&surface));
  assert(!vmm_reserved_guard_close(&guard,&result,&why));
  if(drift)t[3][4]=t[3][3];
  assert(vmm_reserved_guard_unpin_writer(&guard,root,ggtt,va,&surface)==!drift);
  if(drift) {
   assert(reserved_guard.writer==&surface && !vmm_reserved_guard_close(&guard,&result,&why));
   reset_fault();
  } else {
   assert(vmm_unmap_page(va+3*4096,NULL));
   assert(vmm_reserved_guard_close(&guard,&result,&why));
  }
 }
}
static void readonly_registers(void) {
 const uint64_t reg=0xc0002000, aperture=0xb2200000;
 const uint64_t other_reg=reg+4096;
 const uint64_t flags=VMM_PAGE_PRESENT|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE;
 struct vmm_alias_span page={va,reg,1};
 for(unsigned mode=0;mode<4;mode++) {
  bool drift=mode&1;
  setup();
  if(mode<2) {
   assert(vmm_reserved_guard_begin_io_page(&guard,root,pair,2,52,&ram[1],1,aperture,&result,&why));
  } else {
   const uint64_t port=0xc0012000;
   const struct vmm_physical_span window={aperture,2};
   assert(vmm_reserved_guard_begin_aperture_ports(&guard,root,pair,2,52,&ram[1],1,window,&port,1,&result,&why));
   assert(!vmm_reserved_guard_io_page_held(&guard,root,aperture));
   assert(vmm_reserved_guard_excludes_io_page(&guard,root,aperture+4096));
  }
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root,&reg,1));
  t[3][0]=reg|flags|VMM_PAGE_WRITABLE;
  assert(!vmm_reserved_guard_hold_readonly_registers(&guard,root,&page,1));
  t[3][0]=t[3][1]=reg|flags;
  assert(!vmm_reserved_guard_hold_readonly_registers(&guard,root,&page,1));
  t[3][1]=0;
  assert(vmm_reserved_guard_hold_readonly_registers(&guard,root,&page,1));
  assert(!vmm_reserved_guard_hold_readonly_registers(&guard,root,&page,1));
  assert(vmm_reserved_guard_readonly_registers_held(&guard,root,&reg,1));
  assert(vmm_reserved_guard_readonly_alias_held(&guard,root,reg,va));
  assert(!vmm_reserved_guard_readonly_alias_held(&guard,root,reg,va+4096));
  assert(!vmm_reserved_guard_readonly_alias_held(&guard,root+4096,reg,va));
  assert(!vmm_reserved_guard_readonly_alias_held(&other,root,reg,va));
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root,&other_reg,1));
  assert(!vmm_reserved_guard_readonly_registers_held(&other,root,&reg,1));
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root+4096,&reg,1));
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root,NULL,1));
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root,&reg,0));
  const uint64_t bank[]={reg,other_reg}, unknown[]={reg,other_reg+4096};
  struct vmm_alias_span second={va+8192,other_reg,1};
  t[3][2]=other_reg|flags;
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root,bank,2));
  assert(vmm_reserved_guard_hold_readonly_registers(&guard,root,&second,1));
  assert(vmm_reserved_guard_readonly_registers_held(&guard,root,bank,2));
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root,unknown,2));
  /* Register leaves plus aperture and render GGTT witnesses. */
  for(unsigned i=2;i<=VMM_GUARD_IO_LIMIT+2;i++) {
   struct vmm_alias_span extra={va+(i+1)*4096,0xc0800000+i*4096,1};
   t[3][i+1]=extra.physical|flags;
   assert(vmm_reserved_guard_hold_readonly_registers(&guard,root,&extra,1)==(i<VMM_GUARD_IO_LIMIT+2));
   assert(vmm_reserved_guard_readonly_alias_held(&guard,root,extra.physical,extra.virtual_base)==(i<VMM_GUARD_IO_LIMIT+2));
  }
  guard_cr0=0;
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root,&reg,1));
  assert(!vmm_reserved_guard_readonly_alias_held(&guard,root,reg,va));
  guard_cr0=1ull<<16;
  assert(!vmm_map_page(va+4096,reg,flags));
  assert(!vmm_protect_page_in_space(root,va,flags|VMM_PAGE_WRITABLE));
  assert(!vmm_unmap_page(va,NULL) && !vmm_ensure_page_in_space(root,va,reg+4096,flags));
  if(drift)t[3][1]=reg|flags;
  assert(vmm_reserved_guard_close(&guard,&result,&why)==!drift);
  assert(!vmm_reserved_guard_readonly_registers_held(&guard,root,&reg,1));
  assert(!vmm_reserved_guard_readonly_alias_held(&guard,root,reg,va));
  if(drift){assert(reserved_guard.state==VMM_GUARD_FAULT);reset_fault();}
  else assert(vmm_protect_page_in_space(root,va,flags|VMM_PAGE_WRITABLE));
 }
}

/* Reproduce the fourth Air traffic sample with the real VMM mutator.
 * The temporary UC mapping is legal only before the engine pages are held. */
static void pinned_video_ports(void) {
 setup();
 const uint64_t flags=VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE;
 const uint64_t scratch=va+8*4096;
 const struct vmm_alias_span video[]={{va+4*4096,0xc0012000,1},{va+6*4096,0xc001c000,1}};
 assert(vmm_reserved_guard_begin_io_page(&guard,root,pair,2,52,&ram[1],1,0xb3003000,&result,&why));
 for(unsigned i=0;i<2;i++) {
  assert(vmm_map_page_in_space(root,video[i].virtual_base,video[i].physical,flags));
  assert(vmm_map_page_in_space(root,scratch,video[i].physical,flags|VMM_PAGE_WRITE_THROUGH));
  assert(vmm_unmap_page_in_space(root,scratch,NULL));
 }
 assert(vmm_reserved_guard_hold_readonly_registers(&guard,root,video,2));
 for(unsigned i=0;i<2;i++) {
  assert(!vmm_map_page_in_space(root,scratch,video[i].physical,flags|VMM_PAGE_WRITE_THROUGH));
  assert(vmm_reserved_guard_readonly_alias_held(&guard,root,video[i].physical,video[i].virtual_base));
  assert(!vmm_reserved_guard_readonly_alias_held(&guard,root,video[i].physical,scratch));
 }
 assert(vmm_reserved_guard_close(&guard,&result,&why));
}

/* The Air borrows five spans (seven pages) under the same guard as
 * the read-only slot witness, render vector and five engine ports. */
static void air_display_writer(void) {
 setup();
 const uint64_t ro=VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE,rw=ro|VMM_PAGE_WRITABLE;
 const struct vmm_physical_span aperture={0xb3040000,1536};
 const struct vmm_physical_span spans[]={{pa,1},{pa+4096,1535},
   {pa+1536*4096ull,1532},{pa+3068*4096ull,4}};
 const uint64_t ports[]={0xc0014000,0xc006e000,0xc0065000,0x8b820000,0x8b880000};
 const uint64_t held[]={0xb4001000,0xc0880000,0xc0002000,0xc0012000,0xc001a000,
   0xc001c000,0xc0022000,0xb2de0000,0xb2de1000,0xb2de2000,0xb2de3000,
   0xb2de4000,0xb2de5000,0xb2de6000};
 const struct vmm_alias_span writers[]={{va+16*4096,0xc0070000,1},{va+32*4096,0xc0881000,3},
   {va+35*4096,0xc0101000,1},{va+36*4096,0xc0060000,1},{va+37*4096,0xc0044000,1}};
 int owner;
 assert(vmm_reserved_guard_begin_io_page_and_aperture(&guard,root,spans,4,52,&ram[1],1,
     0xb3003000,aperture,&result,&why));
 for(unsigned i=0;i<sizeof ports/sizeof ports[0];i++)
  assert(vmm_reserved_guard_exclude_io_range(&guard,root,ports[i],1));
 assert(vmm_reserved_guard_exclude_io_range(&guard,root,0x8ede1000,7));
 for(unsigned i=0;i<sizeof held/sizeof held[0];i++) {
  struct vmm_alias_span leaf={va+i*4096,held[i],1};
  assert(vmm_map_page_in_space(root,leaf.virtual_base,held[i],ro));
  assert(vmm_reserved_guard_hold_readonly_registers(&guard,root,&leaf,1));
 }
 assert(vmm_map_page_in_space(root,writers[0].virtual_base,writers[0].physical,ro));
 /* The selector stays pinned while the adjacent scratch page reads
  * traffic. The peer DMA controller needs the same VA after the sweeps. */
 const uint64_t selector=va+18*4096,scratch=selector+8192;
 const uint64_t packets[]={0xc0004000,0xc0008000,0xc0004000};
 int bank;
 assert(vmm_map_page_in_space(root,selector,0xc0000000,rw));
 assert(vmm_map_page_in_space(root,selector+4096,0xc000b000,ro));
 assert(vmm_reserved_guard_pin_writer(&guard,root,0xc0000000,selector,&bank));
 for(unsigned n=0;n<2;n++) for(unsigned j=0;j<3;j++) {
  assert(!vmm_map_page_in_space(root,scratch,0xc0000000,ro));
  assert(!vmm_unmap_page_in_space(root,selector,NULL));
  assert(vmm_map_page_in_space(root,scratch,packets[j],ro|VMM_PAGE_WRITE_THROUGH));
  assert(vmm_reserved_guard_writer_held(&guard,root,0xc0000000,selector,&bank));
  assert(vmm_unmap_page_in_space(root,scratch,NULL));
 }
 assert(vmm_reserved_guard_unpin_writer(&guard,root,0xc0000000,selector,&bank));
 assert(vmm_unmap_page_in_space(root,selector+4096,NULL));
 assert(vmm_unmap_page_in_space(root,selector,NULL));
 assert(vmm_map_page_in_space(root,selector,0xfed91000,rw));
 assert(vmm_reserved_guard_pin_writer(&guard,root,0xfed91000,selector,&owner));
 assert(vmm_reserved_guard_unpin_writer(&guard,root,0xfed91000,selector,&owner));
 assert(vmm_unmap_page_in_space(root,selector,NULL));
 assert(vmm_protect_page_in_space(root,writers[0].virtual_base,rw));
 assert(vmm_reserved_guard_exclude_io_range(&guard,root,0x8b881000,3));
 for(unsigned i=0;i<3;i++)
  assert(!vmm_map_page_in_space(root,va+40*4096,0x8b881000+i*4096,rw));
 for(unsigned i=1;i<5;i++) for(unsigned j=0;j<writers[i].pages;j++)
  assert(vmm_map_page_in_space(root,writers[i].virtual_base+j*4096,writers[i].physical+j*4096,rw));
 assert(vmm_reserved_guard_pin_writers(&guard,root,writers,5,&owner));
 for(unsigned i=0;i<5;i++) for(unsigned j=0;j<writers[i].pages;j++) {
  uint64_t addr=writers[i].virtual_base+j*4096,phys=writers[i].physical+j*4096;
  assert(vmm_reserved_guard_writer_held(&guard,root,phys,addr,&owner));
  assert(!vmm_map_page_in_space(root,va+40*4096,phys,rw));
  assert(!vmm_protect_page_in_space(root,addr,ro) && !vmm_unmap_page_in_space(root,addr,NULL));
 }
 assert(vmm_reserved_guard_check(&guard,&result,&why));
 assert(vmm_reserved_guard_unpin_writer(&guard,root,writers[0].physical,writers[0].virtual_base,&owner));
 assert(vmm_protect_page_in_space(root,writers[0].virtual_base,ro));
 assert(vmm_reserved_guard_close(&guard,&result,&why));
}

int main(int argc,char **argv) {
 (void)argv;
 assert(!guard_alias_regression());
 for(unsigned i=0;i<260;i++){t[i]=aligned_alloc(4096,4096);assert(t[i]);}
 command_writer();
 scanout_writer_window();
 readonly_registers();
 pinned_video_ports();
 air_display_writer();
 second_scanout_aperture();
 setup();assert(begin(&guard) && tags==3072 && result.tables==9 && result.entries==4608);
 if(argc>1){vmm_switch_address_space(root+4096);return 0;}
 for(unsigned page=0;page<3072;page++)for(unsigned route=0;route<3;route++)refused_map(route,pa+page*4096ull,3);
 for(unsigned route=0;route<3;route++) {
  refused_map(route,pa-4096,4096|3); /* flags cannot smuggle physical bits */
  refused_map(route,pa+(1ull<<52),3);
 }
 unsigned reads=table_reads;uint64_t new_root=123,old_switches=switches;
 assert(!vmm_create_address_space(&new_root) && !new_root);
 vmm_init();
 assert(!vmm_prepare_user_kernel_mappings(root+4096));
 vmm_refresh_kernel_mappings(root+4096);vmm_destroy_address_space(root+4096);
 vmm_switch_address_space(0);vmm_switch_address_space(root);
 assert(reads==table_reads && old_switches==switches && !retire_count && !reserved_mutations);
 struct vmm_reserved_guard copy=guard;
 assert(!begin(&other) && !other.object);
 assert(!vmm_reserved_guard_close(&copy,&result,&why) && reserved_guard.owner==&guard);
 assert(!vmm_reserved_guard_check(&copy,&result,&why) && reserved_guard.owner==&guard);
 copy.object=&copy;
 assert(!vmm_reserved_guard_close(&copy,&result,&why) && reserved_guard.owner==&guard);
 /* The native metadata windows can still map/protect/remove outside the pair. */
 assert(vmm_map_page_in_space(root,va,pa-4096,3));
 reads=table_reads;assert(!vmm_protect_page_in_space(root,va,4096|3) && reads==table_reads);
 assert(vmm_protect_page_in_space(root,va,VMM_PAGE_NO_EXECUTE));
 assert((t[3][0]&PAGE_MASK)==pa-4096);
 uint64_t removed=0;assert(vmm_unmap_page_in_space(root,va,&removed) && removed==pa-4096);
 pair[0].physical=0;ram[1].length=1; /* copied immutable inputs */
 assert(vmm_reserved_guard_check(&guard,&result,&why) && tags==6144);
 assert(vmm_reserved_guard_close(&guard,&result,&why) && tags==9216 && !reserved_guard.owner);
 assert(!vmm_reserved_guard_check(&guard,&result,&why));
 assert(!begin(&guard));
 setup();hook=1;assert(vmm_map_page_in_space(root,va,pa-4096,3));assert(checks>9222 && !other.object);hook=0;
 assert(begin(&guard));assert(vmm_reserved_guard_close(&guard,&result,&why));
 setup();hook=3;vmm_switch_address_space(root+4096);hook=0;vmm_switch_address_space(root);
 assert(!other.object && !reserved_guard.owner && !reserved_mutations);
 /* BAR2 provides a second CPU route to the GGTT slot, disjoint from the
  * old stolen pages. Exercise an existing alias, live mutations and close. */
 const uint64_t aperture=0xb2200000;
 setup();t[3][0]=aperture|3;
 assert(!vmm_reserved_guard_begin_io_page(&guard,root,pair,2,52,&ram[1],1,aperture,&result,&why));
 assert(why.walk.reason==VMM_ALIAS_PRESENT && !reserved_guard.owner);
 for(unsigned corrupt=0;corrupt<2;corrupt++) {
  setup();
  assert(vmm_reserved_guard_begin_io_page(&guard,root,pair,2,52,&ram[1],1,aperture,&result,&why));
  assert(vmm_reserved_guard_io_page_held(&guard,root,aperture));
  assert(!vmm_reserved_guard_io_page_held(&other,root,aperture));
  assert(!vmm_reserved_guard_io_page_held(&guard,root+4096,aperture));
  assert(!vmm_reserved_guard_io_page_held(&guard,root,aperture+4096));
  int writer,other_writer;
  assert(vmm_reserved_guard_pin_io_page(&guard,root,aperture,&writer));
  assert(!vmm_reserved_guard_pin_io_page(&guard,root,aperture,&other_writer));
  assert(!vmm_reserved_guard_close(&guard,&result,&why) && why.walk.reason==VMM_ALIAS_BUSY);
  assert(vmm_reserved_guard_io_page_pinned(&guard,root,aperture,&writer));
  assert(!vmm_reserved_guard_unpin_io_page(&guard,root,aperture+4096,&writer));
  assert(!vmm_reserved_guard_unpin_io_page(&guard,root,aperture,&other_writer));
  refused_map(0,aperture,3);
  assert(vmm_reserved_guard_check(&guard,&result,&why));
  assert(vmm_reserved_guard_unpin_io_page(&guard,root,aperture,&writer));
  assert(!vmm_reserved_guard_io_page_pinned(&guard,root,aperture,&writer));
  for(unsigned route=0;route<3;route++)refused_map(route,aperture,3);
  assert(vmm_map_page_in_space(root,va,aperture-4096,3));
  assert(vmm_reserved_guard_check(&guard,&result,&why));
  if(corrupt)t[3][0]=aperture|3;
  assert(vmm_reserved_guard_close(&guard,&result,&why)==!corrupt);
  assert(!vmm_reserved_guard_io_page_held(&guard,root,aperture));
  if(corrupt){assert(why.walk.reason==VMM_ALIAS_PRESENT);reset_fault();}
  else assert(vmm_map_page_in_space(root,va+4096,aperture,3));
 }
 dual_aperture();
 submission_window();
 command_aperture();
 scanout_aperture();
 register_window();
 /* Every reserved page is actually queried on admission. */
 for(unsigned page=1;page<=3072;page++) {
  setup();bad_tag=page;memset(&result,0xa5,sizeof(result));struct vmm_alias_inventory saved=result;
  assert(!begin(&guard) && why.walk.reason==VMM_ALIAS_PMM_RESERVED && tags==page);
  assert(!reserved_guard.owner && !memcmp(&saved,&result,sizeof(result)) && guard.object==&guard);++checks;
 }
 for(unsigned phase=0;phase<2;phase++)for(unsigned failure=0;failure<10;failure++) {
  setup();assert(begin(&guard));tags=0;
  if(failure==0)bad_tag=1536;
  if(failure==1)t[3][511]=(pa+3071*4096ull)|3;
  if(failure==2)test_rflags|=512;
  if(failure==3)test_cr4|=1ull<<17;
  if(failure==4)test_efer^=1ull<<11;
  if(failure==5)test_cr3^=4096;
  if(failure==6)address_space_occupancy=1;
  if(failure==7)address_space_count=1;
  if(failure==8)guard.epoch++;
  if(failure==9)guard.object=&other;
  memset(&result,0xa5,sizeof(result));struct vmm_alias_inventory saved=result;
  assert(!(phase?vmm_reserved_guard_close(&guard,&result,&why):vmm_reserved_guard_check(&guard,&result,&why)));
  assert(!memcmp(&saved,&result,sizeof(result)) && reserved_guard.state==VMM_GUARD_FAULT && reserved_guard.owner==&guard);
  refused_map(0,pa-4096,3);assert(!vmm_reserved_guard_close(&guard,&result,&why));
  reset_fault();++checks;
 }
 /* Original mode's final reads are followed by final IF/CR3 guards. */
 for(unsigned which=1;which<=2;which++) {
  setup();assert(begin(&guard));unsigned start=efer_calls;
  assert(vmm_reserved_guard_check(&guard,&result,&why));unsigned reads_efer=efer_calls-start;
  efer_fault=which;efer_target=efer_calls+reads_efer;
  assert(!vmm_reserved_guard_close(&guard,&result,&why) && why.walk.reason==VMM_ALIAS_ROOT);
  reset_fault();++checks;
 }
 setup();hook=2;assert(begin(&guard));assert(vmm_reserved_guard_check(&guard,&result,&why));
 assert(vmm_reserved_guard_close(&guard,&result,&why));hook=0;
 setup();reserved_mutations=UINT32_MAX;assert(!vmm_map_page(va,pa,3) && reserved_mutations==UINT32_MAX);
 assert(!begin(&guard) && !guard.object);reserved_mutations=0;
 setup();test_rflags|=512;assert(!begin(&guard) && !guard.object && !reserved_guard.owner);
 setup();pair[1]=pair[0];assert(!begin(&guard) && !guard.object);
 setup();t[3][0]=pa|3;assert(!begin(&guard) && why.walk.reason==VMM_ALIAS_PRESENT && !reserved_guard.owner);
 for(unsigned bad=0;bad<4;bad++) {
  setup();
  if(bad==0)pair[0].pages=4097;
  if(bad==1)pair[0].physical++;
  if(bad==2)pair[0].physical=UINT64_MAX-4095;
  if(bad==3)ram[1].length=0;
  assert(!begin(&guard) && !reserved_guard.owner);
 }
 setup();uint64_t epoch=reserved_epoch;reserved_epoch=UINT64_MAX;
 assert(!begin(&guard) && !guard.object && !reserved_guard.owner);reserved_epoch=epoch;
 setup();assert(begin(&guard));assert(vmm_reserved_guard_close(&guard,&result,&why));
 /* Without a guard, normal mappings and existing unique-alias contracts remain. */
 assert(vmm_map_page_in_space(root,va,pa,3) && (t[3][0]&PAGE_MASK)==pa);
 for(unsigned i=0;i<260;i++)free(t[i]);
 printf("vmm-reserved-guard: PASS cases=%u actual-mutators=1 in-flight=1 tags=1 retained=1 target-loads=0 hardware-rights=0\n",checks);return 0;
}
