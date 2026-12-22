#define main old_platform_fixture
#include "test_platform_sample.c"
#undef main
static struct pci_device test_gpu={.vendor_id=0x8086,.device_id=0x0a26,.device=2,.class_code=3};
static struct pci_device test_lpc={.vendor_id=0x8086,.device_id=0x9c43,.device=31,.class_code=6,.subclass=1};
static struct pci_device test_host={.vendor_id=0x8086,.device_id=0x0a04,.class_code=6};
static struct limine_framebuffer fb={.address=(void *)0xffff8000a0000000ull,.width=1366,.height=768,.pitch=5632,.bpp=32,.memory_model=1,.red_mask_size=8,.red_mask_shift=16,.green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
static struct limine_framebuffer *fbs[]={&fb};
static struct limine_framebuffer_response frames={.framebuffer_count=1,.framebuffers=fbs};
static struct limine_memmap_entry framebuffer={.base=0xa0000000,.length=4325376,.type=LIMINE_MEMMAP_FRAMEBUFFER};
static struct limine_memmap_entry stolen={.base=0x8d800000,.length=0x2200000,.type=LIMINE_MEMMAP_RESERVED};
static struct limine_memmap_entry ram={.base=0x100000,.length=0x7ff00000,.type=LIMINE_MEMMAP_USABLE};
static struct limine_memmap_entry nvs={.base=0x8cd14000,.length=0x3f000,.type=LIMINE_MEMMAP_ACPI_NVS};
static struct limine_memmap_entry *entries[]={&framebuffer,&stolen,&ram,&nvs,&nvs};
static struct limine_memmap_response memory={.entry_count=3,.entries=entries};
#ifdef SRVROS_AIR61_DESKTOP
uint64_t service_window_test_irq_save(void) {return 0;}
void service_window_test_irq_restore(uint64_t flags) {assert(!flags);}
static bool desk_servicing;
#ifdef SRVROS_AIR61_HOME_IDLE
static bool watching_peer;
bool scheduler_peer_begin(void) {assert(!watching_peer);watching_peer=true;return true;}
bool scheduler_peer_end(struct scheduler_peer_turn *out) {
 assert(watching_peer);watching_peer=false;
 if(desk_checkpoints==12)*out=(struct scheduler_peer_turn){17,phase_now.prepared+1,25000};
 return true;
}
bool mouse_primary_held(void) {return flip_latches>=4 && flip_latches<=7;}
#endif
bool air61_sustained,air61_home,air61_session;
bool scheduler_io_begin(void) {return true;}
void scheduler_io_end(void) {assert(hsw_test_space==0x4000);}
void scheduler_io_checkpoint(void) {
 assert(hsw_test_space==0x4000 && flip_arms==flip_latches);
 if(!desk_servicing)return; /* Clearing the staging image. */
 assert(!display_present_owned_staging(7));
#ifdef SRVROS_AIR61_HOME_IDLE
 /* Inject a long pre-arm service turn on submission six only. */
 if(air61_adaptive_home && desk_checkpoints==10)test_ticks+=25000;
#endif
 if(flip_fault==12 && !flip_arms)rh_mock[RH_STEP+1040]^=4096;
 if(flip_fault==13 && flip_arms==1)sim_live=0;
}
void vmm_switch_address_space(uint64_t space) {hsw_test_space=space;}
#include "test_root_scope.inc"
void console_set_graphics_framebuffer(struct limine_framebuffer *f) {(void)f;assert(false);}
struct limine_framebuffer *air61_desktop_fb(void) {return &fb;}
bool air61_desktop_client(void) {
 if(flip_fault==11)return false; /* Startup failure before acquiring a lease. */
 hsw_test_space=0x4000;
 assert(display_present_begin(7) && !display_present_begin(8));
 desk_servicing=true;
 for(unsigned i=1;i<=(flip_fault==10?3u:air61_session?2003u:air61_home?127u:motion_target());i++) {
  struct limine_framebuffer *s=display_present_owned_staging(7);
  assert(s && s->address==desk_pixels && s->pitch==5464 && hsw_test_space==0x4000);
  desk_pixels[0]=i;
  display_present_damage(0,0,1,1);
  if(!display_present_frame(7)){hsw_test_space=0x1000;return false;}
#ifdef SRVROS_AIR61_HOME_IDLE
  if(air61_adaptive_home) {
   if(i==1 || (i>=4 && i<=7))assert(!home_idle.pending && (wake_stores&1));
   else assert(home_idle.pending && !(wake_stores&1));
   if(i==350) {
    assert(home_idle.completed>256);
    test_ticks+=900000000;
    sim_frame+=54000;
    if(idle_case==10)rh_mock[RH_STEP+50]^=4096;
   }
  } else if(air61_adaptive_trial) {
   if(i<=2) {
    assert(wake_stores==1 && !home_idle.pending);
    if(i==2)test_ticks+=220000000;
   } else if(i==3 || i==8) {
    assert(home_idle.pending && wake_stores==(i==3?2u:4u));
    test_ticks+=i==3?160000000:170000000;
   } else {
    assert(!home_idle.pending && wake_stores==(i<8?3u:5u));
   }
  } else if(i==2) {
   assert(home_idle.pending && wake_stores==2 && hsw_test_space==0x4000);
   if(idle_case==5)rh_mock[RH_STEP+50]^=4096;
   if(idle_case==6)sim_live=0;
   if(idle_case==7)break;
   test_ticks+=idle_case==8?121000000:200000;
   if(idle_case==9)test_ticks=1;
  }
#endif
 }
 desk_servicing=false;
 if(air61_session){test_ticks+=3600000000ull;sim_frame+=216000;}
 else if(air61_home){test_ticks+=12500000;sim_frame+=750;} /* Quiet desktop before return. */
 bool ok=display_present_end(7);
 hsw_test_space=0x1000;
 return ok && !desk_allocated;
}
#endif
static void setup_adapter(void) {
 memset(pci_config,0,sizeof(pci_config));memset(pch_config,0,sizeof(pch_config));memset(hsw_host_config,0,sizeof(hsw_host_config));
 gpu=&test_gpu;pch_device=&test_lpc;hsw_host=&test_host;gpu_base=0xb0000000;
 pci_config[0]=0x0a268086;pci_config[1]=0x00100007;pci_config[2]=0x03000009;pci_config[4]=0xb0000004;pci_config[6]=0xa000000c;pci_config[0x2c/4]=0x011a106b;
 pci_config[0x34/4]=0x40;pci_config[0x40/4]=0x00010001;pci_config[0x50/4]=0x209;pci_config[0x5c/4]=0x8da00001;
 pch_config[0]=0x9c438086;pch_config[2]=0x06010000;
 hsw_host_config[0]=0x0a048086;hsw_host_config[0x50/4]=0x209;hsw_host_config[0xb0/4]=0x8da00001;hsw_host_config[0xb4/4]=0x8d800001;hsw_host_config[0xbc/4]=0x8fa00001;
 framebuffer_request.response=&frames;memmap_request.response=&memory;frames.framebuffer_count=1;
 hsw_linux_fences=hsw_cpu_control=false;hsw_tile_reads=hsw_tile_change=hsw_upper_change=hsw_upper_ones=0;hsw_tile_value=8;
 hsw_firmware=true;mapped=true;resource_mapped=true;backing_mode=1;mapping_hole=mapping_disjoint=backing_change=backing_bad=0;
 const uint32_t v[]={0x98004400,5632,0,0,0,(1365u<<16)|767,0,0x98004400,0};memcpy(backing_values,v,sizeof(v));
 hsw_window_live=hsw_window_poison=hsw_vmm_live=false;hsw_vmm_maps=hsw_vmm_unmaps=hsw_vmm_map_fail=hsw_vmm_unmap_fail=0;hsw_test_space=0x1000;
 well_value=0x40000000;well_reads=well_drop_at=0;ram.base=0x100000;ram.length=0x7ff00000;stolen.type=LIMINE_MEMMAP_RESERVED;
}
static void test_table(void) {
 for(table_fault=0;table_fault<=7;table_fault++) {
  setup_adapter();hsw_cpu_control=hsw_linux_fences=true;hsw_tile_value=0;
  slot_fixture=1;slot_reads=0;
  assert(hsw_capture_bound() && hsw_slot_survey());
  slot_fixture=2;table_reads=0;
  if(table_fault==7)hsw_vmm_unmap_fail=1;
  assert(hsw_table_survey()==(table_fault==0));
  if(!table_fault)assert(table_reads==2*HSW_ENTRIES && hsw_vmm_maps==1042 && hsw_vmm_unmaps==1042);
  assert(!hsw_slot_page && !hsw_slot_words);
  assert(hsw_window_poison==(table_fault==7) && hsw_window_live==(table_fault==7));
 }
 slot_fixture=table_fault=0;
}
static void test_slots(void) {
 slot_fixture=1;
 for(slot_fault=0;slot_fault<=6;slot_fault++) {
  setup_adapter();hsw_cpu_control=hsw_linux_fences=true;hsw_tile_value=0;
  assert(hsw_capture_bound());slot_reads=0;
  assert(!hsw_map(NULL,HSW_SLOT0));
  if(slot_fault==5)hsw_vmm_unmap_fail=1;
  if(slot_fault==6)hsw_result.sample[0].pte[1055]^=4096;
  assert(hsw_slot_survey()==(slot_fault==0));
  assert(!hsw_slot_page && !hsw_slot_words);
  if(!slot_fault)assert(slot_reads==4736 && hsw_vmm_maps==18 && hsw_vmm_unmaps==18);
  if(slot_fault==5)assert(hsw_window_poison && hsw_window_live);
  else assert(!hsw_window_poison && !hsw_window_live);
  if(slot_fault==6)assert(!slot_reads);
 }
 slot_fixture=slot_fault=0;
}
int main(int argc,char **argv) {
 bool fragmented=argc==2 && !strcmp(argv[1],"fragmented");
 bool op=argc>=2 && !strcmp(argv[1],"opregion");
 bool gt=op || (argc>=2 && !strcmp(argv[1],"gt"));
 bool flush=gt || (argc>=2 && !strcmp(argv[1],"flush"));
 bool retry=argc>=2 && !strcmp(argv[1],"retry");
 bool copy=flush || retry || (argc>=2 && !strcmp(argv[1],"copy"));
 if(retry){copy_pages=1025;copy_external=0x801b1000;}
 if(op && argc==3)fw_fault=argv[2][0]-'0';
 else if(gt && argc==3)gt_fault=argv[2][0]-'0';
 else if(flush && argc==3)flush_fault=argv[2][0]-'0';
 else if(copy && argc==3)copy_fault=argv[2][0]-'0';
 if(copy_fault==7)copy_pages=4097;
 if(copy_fault==8)copy_pages=4096;
 bool inspect=copy || (argc==2 && !strcmp(argv[1],"ram"));
 bool physical=inspect || fragmented || (argc==2 && !strcmp(argv[1],"physical"));
 if(copy || (argc==2 && (physical || !strcmp(argv[1],"table") || !strcmp(argv[1],"route")))) {
  route_fixture=copy?6:inspect?5:fragmented?4:(physical || !strcmp(argv[1],"route"));
  setup_adapter();
#ifdef SRVROS_AIR61_WAKE_ONCE
  assert(op);
  wake_fault=fw_fault;
#ifdef SRVROS_AIR61_PARK_ONCE
  if(argc==3 && !strcmp(argv[2],"10"))wake_fault=10;
#endif
#ifdef SRVROS_AIR61_REHEARSE
  rh_fault=wake_fault;
  wake_fault=0;
#ifdef SRVROS_AIR61_FLIP_ONCE
  flip_fault=rh_fault;
#ifdef SRVROS_AIR61_STATIONARY
  if(argc==4) {
   air61_stationary_three=true;
   assert(argv[3][0]>='1' && argv[3][0]<='3');
   fault_store=2*(argv[3][0]-'0');
   flip_fault=argv[2][0]-'0';
  }
  cycle_fault=flip_fault;
  flip_fault=0;
#endif
#ifdef SRVROS_AIR61_DESKTOP
  if(argc==3 && !strcmp(argv[2],"11"))flip_fault=11;
  if(argc==3 && !strcmp(argv[2],"12"))flip_fault=12;
  if(argc==3 && !strcmp(argv[2],"13"))flip_fault=13;
  air61_session=argc==4 && !strcmp(argv[3],"session");
#ifdef SRVROS_AIR61_HOME_IDLE
  assert(air61_session);
  air61_adaptive_trial=!strcmp(argv[2],"adaptive");
  air61_adaptive_home=!strcmp(argv[2],"normal") || !strcmp(argv[2],"late-fault");
  idle_case=air61_adaptive_home?(!strcmp(argv[2],"late-fault")?10u:0u):
            air61_adaptive_trial?0u:(unsigned)(argv[2][0]-'0');
#endif
  air61_home=air61_session || (argc==4 && !strcmp(argv[3],"home"));
  if(air61_session){sim_frame=UINT32_MAX-500;sim_count=UINT32_MAX-900;}
  air61_sustained=air61_home || (argc==4 && !strcmp(argv[3],"sustained"));
#endif
  rh_fault=0;
#endif
#endif
  fw_fault=0;
#endif
  if(op) {
   pci_config[0xfc/4]=HSW_ASLS;pci_config[0xe8/4]=0x8000;
   memory.entry_count=fw_fault==5?5:4;
   if(fw_fault==1)nvs.type=LIMINE_MEMMAP_USABLE;
  }
  slot_fixture=hsw_emit=1;hsw_cpu_control=hsw_linux_fences=true;hsw_tile_value=0;
  assert(hsw_capture_bound() && hsw_slot_survey());
  slot_fixture=2;assert(route_fixture?hsw_route_survey():hsw_table_survey());
  if(physical)hsw_physical_report();
  if(inspect) {
   uint64_t runs[2];
   if(copy_fault>=5 && copy_fault<=7) {
    assert(!hsw_ram_report(runs) && !allocated_mask);
    return 0;
   }
   assert(hsw_ram_report(runs));
   if(copy) {
    if(gt) {
     assert(!hsw_gt_map(NULL,0x2000));
     assert(hsw_gt_trial(runs,op)==((!gt_fault || gt_fault==5) && (!fw_fault || fw_fault==6)));
#ifdef SRVROS_AIR61_REHEARSE
     assert(allocated_mask==((1u<<RH_RETAINED)-1) && !hsw_window_poison);
#else
     assert(!allocated_mask && hsw_window_poison==(gt_fault==4 || fw_fault==4));
#endif
     if(gt_fault && gt_fault!=5)return 0;
     if(fw_fault && fw_fault!=6) {
      if(fw_fault==1 || fw_fault==2 || fw_fault==5)assert(!fw_reads);
      return 0;
     }
     if(op)assert(fw_checks==3 && fw_reads==(fw_fault==6?14u:26u));
     assert(gt_reads==8 && !hsw_gt_reg);
    } else assert(hsw_copy_trial(runs,flush)==(!flush_fault && (!copy_fault || copy_fault==8)));
    if(flush_fault){assert(allocated_mask==7);return 0;}
#ifdef SRVROS_AIR61_REHEARSE
    assert(flush_calls==(RH_SLOTS==2?12u:13u) && cache_checks==3 && allocated_mask==((1u<<RH_RETAINED)-1));
#else
    if(flush)assert(flush_calls==12 && cache_checks==2);
    assert(allocated_mask==(copy_fault==1?1u:(copy_fault==2 || copy_fault==3)?7u:0u));
#endif
    if(copy_fault && copy_fault!=8)return 0;
    assert(table_reads==4*HSW_ENTRIES && hsw_vmm_maps==hsw_vmm_unmaps);
   }
#ifdef SRVROS_AIR61_WAKE_ONCE
#ifdef SRVROS_AIR61_PARK_ONCE
   uint32_t probe[HSW_WORDS]={[14]=0x1ef0000,[15]=0xf001,[17]=0x200};
   const unsigned offsets[]={0x658,0x868,0xfff8,0,0x869,0x10000,0x200868};
   for(unsigned i=0;i<sizeof offsets/sizeof offsets[0];i++) {
    probe[12]=probe[13]=probe[18]=offsets[i];
    assert(hsw_park_expected(probe)==(i<3));
    probe[18]^=8;
    assert(!hsw_park_expected(probe));
   }
   assert(hsw_park_pages());
   uint32_t old=hsw_snapshot[0];
   hsw_snapshot[0]=hsw_snapshot[0x1ef0];
   assert(!hsw_park_pages());
   hsw_snapshot[0]=old;
#ifdef SRVROS_AIR61_REHEARSE
   for(unsigned i=0;i<RH_STEP*RH_SLOTS;i++)rh_mock[i]=hsw_snapshot[RH_FIRST+i];
   if(rh_fault==7)hsw_slots[0][0]^=4096;
#ifdef SRVROS_AIR61_FLIP_ONCE
#ifdef SRVROS_AIR61_MOTION
#ifdef SRVROS_AIR61_HOME_IDLE
   if(idle_case==10) {
    assert(!air61_wake_once() && !air61_wake_once() && home_idle.failed);
    assert(home_idle.completed>256 && flip_latches==350 && flip_arms==350);
    assert(wake_mapped==65535 && !rh_restored && rh_flushes==1);
    return 0;
   }
   bool fault=(idle_case>=1 && idle_case<=6) || idle_case==9;
   assert(air61_wake_once()==!fault && !air61_wake_once());
   if(fault) {
    assert(home_idle.failed && !home_idle.completed && flip_arms==2 && flip_latches==2);
    assert(wake_stores==((idle_case<=2 || idle_case==9)?2u:3u));
    assert(wake_mapped==65535 && !rh_restored && rh_flushes==1);
    return 0;
   }
   assert(!home_idle.failed && !home_idle.pending && desk_clean && desk_exited && !sim_live);
   if(air61_adaptive_home) {
    assert(home_idle.completed==1998 && home_idle.held==4 && home_idle.latch==2003);
    assert(home_idle.off_at-home_idle.begin>=900000000);
    assert(!home_gaps[0].start && !home_gaps[HOME_MAX_GAPS-1].end);
   } else if(air61_adaptive_trial) {
    assert(home_idle.completed==2 && home_idle.held==4);
    assert(!air61_released_at(home_gaps[0].start));
    assert(air61_released_at(home_gaps[0].start+1234)==1234);
    assert(air61_released_at(home_gaps[1].start)==home_gaps[0].end-home_gaps[0].start);
    assert(air61_released_at(home_gaps[1].end)==home_idle.total);
   } else assert(home_idle.completed==(idle_case?1u:HOME_MAX_GAPS));
   assert(wake_stores==2+2*home_idle.completed && !wake_mapped && rh_restored==2112 && rh_done);
   assert(flip_latches==(idle_case==7?3u:2004u));
   puts("laptop-capture: completed=yes");
   return 0;
#else
   assert(air61_wake_once()==!flip_fault && !air61_wake_once());
#endif
#ifdef SRVROS_AIR61_DESKTOP
   assert(!desk_service && !desk_service_arg);
   if(!flip_fault)assert(desk_checkpoints==2*(air61_session?2003u:air61_home?127u:motion_target()));
   if(flip_fault==12)assert(flip_arms==0 && desk_checkpoints==1);
   if(flip_fault==13)assert(flip_arms==1 && desk_checkpoints==2);
   if(flip_fault==10 || flip_fault==11) {
    assert(desk_clean && !desk_allocated && display_access_allowed() && !sim_live &&
           flip_latches==(flip_fault==10?4u:0u) && rh_restored==2112 && wake_stores==2 && !wake_mapped);
    return 0;
   }
#endif
   if(flip_fault) {
    assert(rh_bound==2112 && !rh_restored && rh_flushes==1 && allocated_mask==7);
    assert(wake_stores==1 && wake_mapped==65535);
    if(flip_fault==8)assert(flip_arms==4 && motion_copies==4);
    return 0;
   }
   unsigned expected=180;
#ifdef SRVROS_AIR61_DESKTOP
   expected=air61_session?2003u:air61_home?127u:motion_target();
#endif
   assert(sim_surf==0 && sim_live==0 && flip_latches==expected+1 && sim_count==(FLIP_SESSION?UINT32_MAX-900:7u)+expected+1);
   assert(motion_copies==expected && flush_calls==expected+12 && motion_guards());
#else
   assert(copy_ram[0][0]==0xffffff && copy_ram[0][32*AIR_STRIDE+8*128]==0x008888);
   assert(copy_ram[0][384*AIR_STRIDE+5*1024+43]==0xff8018);
#ifdef SRVROS_AIR61_STATIONARY
   assert(air61_wake_once()==!cycle_fault && !air61_wake_once());
   if(cycle_fault) {
    assert(flip_arms==1 && flip_latches==1 && wake_mapped==16383);
    assert(rh_bound==1056 && !rh_restored && rh_flushes==1 && allocated_mask==1);
    assert(stationary_count==fault_store/2-1);
    assert(wake_stores==fault_store+((cycle_fault==3 || cycle_fault==4 || cycle_fault==7 || cycle_fault==8)?1u:0u));
    return 0;
   }
#else
   assert(air61_wake_once()==!flip_fault && !air61_wake_once());
   if(flip_fault) {
    assert(rh_bound==1056 && !rh_restored && rh_flushes==1 && allocated_mask==1);
    assert(wake_stores==1 && wake_mapped==16383);
    assert(flip_arms==((flip_fault==1 || flip_fault==9)?0u:flip_fault==4?2u:1u));
    return 0;
   }
#endif
   assert(sim_surf==0 && sim_live==0 && flip_latches==2 && sim_count==9);
#endif
#else
   assert(air61_wake_once()==!rh_fault);
   assert(!air61_wake_once() && allocated_mask==1);
   if(rh_fault==7) {assert(!wake_stores && !rh_calls);return 0;}
   if(rh_fault) {
    const unsigned counts[]={0,0,1025,RH_PAGES,RH_PAGES+1,2*RH_PAGES,RH_PAGES};
    assert(rh_calls==counts[rh_fault] && wake_stores==1 && wake_mapped==2047);
    return 0;
   }
#endif
   assert(rh_done && rh_calls==2*RH_TOTAL && rh_flushes==2 && !wake_mapped && wake_stores==EXPECTED_WAKE_STORES);
#else
   assert(air61_wake_once()==!wake_fault);
   assert(!air61_wake_once());
   assert(mock_disables==(!wake_fault || wake_fault==5 || wake_fault==9));
   if(wake_fault==5 || wake_fault==9)assert(wake_stores==1 && wake_mapped==255);
   else assert(wake_stores==((wake_fault==1 || wake_fault==4)?0u:2u) && !wake_mapped);
   if(wake_fault)return 0;
   assert(park_verified==2 && !wake_mapped && fw_reads==52);
#endif
#else
   assert(air61_wake_once()==(!wake_fault || wake_fault==6));
   assert(!air61_wake_once());
   assert(wake_stores==((!wake_fault || wake_fault>=5)?2u:0u));
   if(wake_fault && wake_fault!=6)return 0;
   assert(!wake_mapped && fw_reads==52);
#endif
#endif
   hsw_snapshot[HSW_ENTRIES-1]^=4096;
   assert(!hsw_ram_report((uint64_t[2]){0}));
   ram.length=0x10341000;
   assert(hsw_memory_kind(0x10440000,1026)==9);
  } else if(physical)assert(!hsw_ram_report((uint64_t[2]){0}));
  puts("laptop-capture: completed=yes");
  return 0;
 }
 for(route_fixture=1;route_fixture<=3;route_fixture++) {
  setup_adapter();slot_fixture=1;hsw_cpu_control=hsw_linux_fences=true;hsw_tile_value=0;
  resource_seen=resource_reads=route_frames=fault=slot_reads=table_reads=0;
  assert(hsw_capture_bound() && hsw_slot_survey());
  slot_fixture=2;
  assert(hsw_route_survey()==(route_fixture==1));
  assert(resource_reads==(route_fixture==2?26:52));
  assert(route_frames==(route_fixture==2?0:2));
 }
 route_fixture=0;
 test_table();
 test_slots();

 setup_adapter();unsigned oldmaps=map_calls;assert(hsw_capture_bound());assert(hsw_result.status==1 && hsw_result.count==1056 && hsw_result.sample[0].stolen==1056);
 assert(map_calls==oldmaps && hsw_vmm_maps==8 && hsw_vmm_unmaps==8 && !hsw_window_live && !hsw_vmm_live);
 for(unsigned c=0;c<10;c++) {
  setup_adapter();
  if(c==0)hsw_firmware=false;
  if(c==1)pci_config[0]^=1;
  if(c==2)pci_config[1]&=~2u;
  if(c==3)mapping_hole=3;
  if(c==4)ram.base=0xb0000000;
  if(c==5)hsw_test_space=0x2000;
  if(c==6)hsw_vmm_map_fail=1;
  if(c==7)hsw_vmm_unmap_fail=1;
  if(c==8)frames.framebuffer_count=2;
  if(c==9)backing_bad=5;
  assert(!hsw_capture_bound());
  if(c<5 || c>=8)assert(!hsw_vmm_maps);
  if(c==6 || c==7)assert(hsw_result.retained && hsw_window_poison && hsw_result.status==6);
 }
 setup_adapter();stolen.type=LIMINE_MEMMAP_USABLE;assert(hsw_capture_bound());assert(!hsw_result.sample[0].endpoint.v[HW_STOLEN_RESERVED]);
 setup_adapter();fb.width=384;fb.height=4096;fb.pitch=1536;framebuffer.length=1536*4096;
 backing_values[1]=1536;backing_values[5]=(383u<<16)|4095;
 assert(hsw_capture_bound() && hsw_result.count==1536 && hsw_result.sample[1].count==1536);
 fb.width=1366;fb.height=768;fb.pitch=5632;framebuffer.length=4325376;
 setup_adapter();assert(hsw_capture_bound());assert(!hsw_map(NULL,0x101000));
 setup_adapter();hsw_cpu_control=true;assert(hsw_capture_bound());
 assert(hsw_result.version==2 && hsw_vmm_maps==10 && hsw_vmm_unmaps==10 && hsw_tile_reads==2 && !hsw_window_live);
 assert(hsw_result.sample[0].tilectl==8 && hsw_result.sample[1].tilectl==8 && hsw_result.sample[1].reads==1153);
 setup_adapter();hsw_cpu_control=true;hsw_tile_change=1;assert(!hsw_capture_bound() && hsw_result.status==3 && !hsw_window_live);
 setup_adapter();hsw_cpu_control=true;hsw_tile_value=UINT32_MAX;assert(!hsw_capture_bound() && hsw_result.status==4 && !hsw_window_live);
 setup_adapter();hsw_cpu_control=true;hsw_result.count=1056;hsw_result.offset=0;
 assert(!hsw_map(NULL,0x4000) && !hsw_map(NULL,0x100080));
 assert(hsw_map(NULL,0x101000));uint32_t word;assert(!hsw_read(NULL,0x101004,&word));assert(hsw_read(NULL,0x101000,&word) && word==8);assert(hsw_unmap(NULL));
 setup_adapter();hsw_cpu_control=true;fb.address=(void *)0xffff8000a03ff000ull;framebuffer.base=0xa03ff000;
 backing_values[3]=backing_values[6]=backing_values[8]=0x3ff000;
 assert(!hsw_capture_bound() && hsw_result.status==2 && !hsw_vmm_maps && !hsw_tile_reads);
 fb.address=(void *)0xffff8000a0000000ull;framebuffer.base=0xa0000000;
 setup_adapter();hsw_cpu_control=hsw_linux_fences=true;assert(hsw_capture_bound());
 assert(hsw_result.version==3 && hsw_result.fences==32 && hsw_result.sample[0].reads==1249 && hsw_vmm_maps==10 && hsw_vmm_unmaps==10);
 setup_adapter();hsw_cpu_control=hsw_linux_fences=true;hsw_upper_change=1;assert(!hsw_capture_bound() && hsw_result.status==3 && !hsw_window_live);
 setup_adapter();hsw_cpu_control=hsw_linux_fences=true;hsw_upper_ones=1;assert(!hsw_capture_bound() && hsw_result.status==4 && !hsw_window_live);
 setup_adapter();hsw_result.count=1056;hsw_result.offset=0;assert(hsw_map(NULL,0x100000));uint32_t extra;
 assert(!hsw_read(NULL,0x100080,&extra));hsw_linux_fences=true;assert(hsw_read(NULL,0x100080,&extra));assert(!hsw_read(NULL,0x100100,&extra));assert(hsw_unmap(NULL));
 setup_adapter();hsw_cpu_control=argc>1;hsw_linux_fences=argc>1 && !strcmp(argv[1],"fences32");
 if(argc>2){fb.width=384;fb.height=4096;fb.pitch=1536;framebuffer.length=1536*4096;backing_values[1]=1536;backing_values[5]=(383u<<16)|4095;}
 assert(hsw_capture_bound());hsw_emit=1;hsw_report();puts("laptop-capture: completed=yes");
 fprintf(stderr,"hsw-adapter: PASS exact metadata, kernel-only RO/NX non-global maps, RAM/descriptor/profile refusal and retained failures\n");
}
