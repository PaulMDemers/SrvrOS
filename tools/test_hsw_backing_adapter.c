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
static struct limine_memmap_entry *entries[]={&framebuffer,&stolen,&ram};
static struct limine_memmap_response memory={.entry_count=3,.entries=entries};
static void setup_adapter(void) {
 memset(pci_config,0,sizeof(pci_config));memset(pch_config,0,sizeof(pch_config));memset(hsw_host_config,0,sizeof(hsw_host_config));
 gpu=&test_gpu;pch_device=&test_lpc;hsw_host=&test_host;gpu_base=0xb0000000;
 pci_config[0]=0x0a268086;pci_config[1]=0x00100007;pci_config[2]=0x03000009;pci_config[4]=0xb0000004;pci_config[6]=0xa000000c;pci_config[0x2c/4]=0x011a106b;
 pci_config[0x34/4]=0x40;pci_config[0x40/4]=0x00010001;pci_config[0x50/4]=0x209;pci_config[0x5c/4]=0x8da00001;
 pch_config[0]=0x9c438086;pch_config[2]=0x06010000;
 hsw_host_config[0]=0x0a048086;hsw_host_config[0x50/4]=0x209;hsw_host_config[0xb0/4]=0x8da00001;hsw_host_config[0xb4/4]=0x8d800001;hsw_host_config[0xbc/4]=0x8fa00001;
 framebuffer_request.response=&frames;memmap_request.response=&memory;frames.framebuffer_count=1;
 memory.entries=entries;memory.entry_count=sizeof entries / sizeof entries[0];
 hsw_linux_fences=hsw_cpu_control=false;hsw_tile_reads=hsw_tile_change=hsw_upper_change=hsw_upper_ones=0;hsw_tile_value=8;
 hsw_firmware=true;mapped=true;resource_mapped=true;backing_mode=1;mapping_hole=mapping_disjoint=backing_change=backing_bad=0;
 const uint32_t v[]={0x98004400,5632,0,0,0,(1365u<<16)|767,0,0x98004400,0};memcpy(backing_values,v,sizeof(v));
 hsw_window_live=hsw_window_poison=hsw_vmm_live=false;hsw_vmm_maps=hsw_vmm_unmaps=hsw_vmm_map_fail=hsw_vmm_unmap_fail=0;hsw_test_space=0x1000;
 well_value=0x40000000;well_reads=well_drop_at=0;ram.base=0x100000;ram.length=0x7ff00000;stolen.type=LIMINE_MEMMAP_RESERVED;
}
void console_write(const char *text) {(void)text;}

static const struct pci_device test_display_hda={.vendor_id=0x8086,.device_id=0x0a0c,
 .device=3,.class_code=4,.subclass=3};

static void candidate_setup(void) {
 test_candidate=false;
 setup_adapter();
 hsw_cpu_control=hsw_linux_fences=true;
 test_fence_high=0x00fff02b;hsw_tile_value=0;
 /* PM + PCIe v1 RC endpoint, with Transactions Pending set on IGD. */
 pci_config[0x40/4]=0x00016001;
 pci_config[0x60/4]=0x00910010;
 pci_config[0x68/4]=0x00200000;
 hda_device=&test_display_hda;
 memset(hda_config,0,sizeof(hda_config));
 hda_config[0]=0x0a0c8086;hda_config[1]=0x00100003;hda_config[2]=0x04030000;
 hda_config[0x2c/4]=0x011a106b;hda_config[0x34/4]=0x40;hda_config[0x40/4]=0x00010001;
 assert(hsw_capture_bound());
 test_candidate=true;candidate_frames=candidate_ptes=0;
 candidate_frozen=candidate_drift=candidate_late=candidate_bad_route=false;
 memset(&hsw_candidate_result,0,sizeof(hsw_candidate_result));
}

static void access_setup(void) {
 candidate_setup();
 memset(&hsw_access_result,0,sizeof(hsw_access_result));
 access_fbc_controls=access_entries=0;
 access_fbc_drift=access_entry_drift=access_fbc_ones=false;
}

static void access_tests(void) {
 access_setup();
 assert(hsw_candidate_observe_access(true,false) && hsw_vmm_maps==13 && hsw_vmm_unmaps==13);
 assert(hsw_access_result.fbc_rows==2 && hsw_access_result.entries==2 &&
        access_fbc_controls==4 && access_entries==34);
 assert(!hsw_map(NULL,HSW_FBC_PAGE));
 hsw_candidate_window=HSW_CANDIDATE_MMIO;hsw_access_window=true;
 uint32_t word;
 assert(hsw_map(NULL,HSW_FBC_PAGE) && !hsw_read(NULL,HSW_FBC_BASE+4,&word) && hsw_unmap(NULL));
 assert(hsw_map(NULL,HSW_CANDIDATE_MMIO) && !hsw_read(NULL,HSW_CANDIDATE_MMIO+64,&word) && hsw_unmap(NULL));
 hsw_candidate_window=hsw_access_window=false;
 access_setup();access_fbc_drift=true;
 assert(!hsw_candidate_observe_access(true,false) && hsw_candidate_result.status==3 && !hsw_window_live);
 access_setup();access_entry_drift=true;
 assert(!hsw_candidate_observe_access(true,false) && hsw_candidate_result.status==3 && !hsw_window_live);
 access_setup();access_fbc_ones=true;
 assert(!hsw_candidate_observe_access(true,false) && !access_entries && hsw_access_result.fbc_retired==1);
 access_setup();hsw_vmm_unmap_fail=1;
 assert(!hsw_candidate_observe_access(true,false) && hsw_window_poison && !access_entries &&
        hsw_candidate_result.status==5 && !hsw_access_result.fbc_retired);
 access_setup();candidate_late=true;
 assert(!hsw_candidate_observe_access(true,false) && hsw_candidate_result.status==4 &&
        hsw_access_result.fbc_retired==1 && hsw_access_result.entries==1 && !hsw_window_live);
}
static void live_setup(void) {
 access_setup();
 memset(&hsw_live,0,sizeof(hsw_live));
 pci_config[0x60/4]=0x00918810;
 pci_config[0x88/4]=0x01060013;
 pci_config[0x8c/4]=0x100;
 test_smi_count=UINT32_MAX;test_smi_unavailable=false;
}

static void live_audit_tests(void) {
 live_setup();
 assert(hsw_live_snapshot(gpu));
 assert(!hsw_live_match());
 pci_config[1]^=4;
 assert(!hsw_live_snapshot(gpu));
 live_setup();pci_config[0x2c/4]^=1;
 assert(!hsw_live_snapshot(gpu) && !hsw_live.requester_rows);
 live_setup();
 assert(hsw_live_snapshot(gpu) && hsw_live_snapshot(gpu) && !hsw_live_snapshot(gpu));
 hsw_live.slot_probe=true;
 assert(hsw_candidate_observe_access(true,false) && hsw_live_match());
 assert(hsw_live.af[0][0].offset==0x88 && hsw_live.af[1][0].control_status==0x100);
 assert(!hsw_live.af[0][1].offset && hsw_live.smi_begin==UINT32_MAX && hsw_live.smi_end==0);
 hsw_candidate_result.sample[1][HC_IGD_CMD]^=4;
 assert(!hsw_live_match());
 live_setup();hsw_live.slot_probe=true;test_smi_unavailable=true;
 assert(!hsw_candidate_observe_access(true,false) && !hsw_candidate_result.mapped && !hsw_window_live);
}
static void candidate_tests(void) {
 candidate_setup();assert(hsw_candidate_observe_access(false,false) && candidate_ptes==2 && candidate_frames==2 &&
                         hsw_vmm_maps==11 && hsw_vmm_unmaps==11 && !hsw_window_live);
 assert(hsw_candidate_result.sample[0][HC_IGD_DEVSTA]==0x20 &&
        hsw_candidate_result.sample[0][HC_HDA_DEVSTA]==UINT32_MAX);
 assert(!hsw_map(NULL,HSW_CANDIDATE_MMIO));
 candidate_setup();candidate_bad_route=true;assert(!hsw_candidate_observe_access(false,false) && !candidate_ptes && !hsw_window_live);
 candidate_setup();candidate_frozen=true;assert(!hsw_candidate_observe_access(false,false) && hsw_candidate_result.status==3);
 candidate_setup();candidate_drift=true;assert(!hsw_candidate_observe_access(false,false) && hsw_candidate_result.status==3);
 candidate_setup();candidate_late=true;assert(!hsw_candidate_observe_access(false,false) && hsw_candidate_result.status==4 &&
                                              candidate_ptes==1 && !hsw_window_live);
 candidate_setup();hda_config[0x2c/4]^=1;assert(!hsw_candidate_observe_access(false,false) && !candidate_ptes && !hsw_window_live);
 candidate_setup();hsw_vmm_map_fail=1;assert(!hsw_candidate_observe_access(false,false) && hsw_candidate_result.status==5 && !candidate_ptes);
 candidate_setup();hsw_vmm_unmap_fail=1;assert(!hsw_candidate_observe_access(false,false) && hsw_candidate_result.status==5 &&
                                              hsw_window_live && hsw_window_poison);
 candidate_setup();hsw_result.sample[1].fence[31]=1;assert(!hsw_candidate_observe_access(false,false) && hsw_vmm_maps==10);
}
static void boot_slot_tests(void) {
 candidate_setup();
 hsw_candidate_window=HSW_BOOT_SLOT_MMIO;
 uint32_t word;
 assert(!hsw_map(NULL,HSW_CANDIDATE_MMIO));
 assert(hsw_map(NULL,HSW_BOOT_SLOT_MMIO&~4095u));
 assert(!hsw_read(NULL,HSW_BOOT_SLOT_MMIO-4,&word) && !hsw_read(NULL,HSW_BOOT_SLOT_MMIO+4,&word));
 assert(hsw_unmap(NULL));
 hsw_candidate_window=0;
 candidate_setup();assert(!hsw_candidate_observe_access(true,true) && !candidate_ptes);
 candidate_setup();candidate_drift=true;
 assert(!hsw_candidate_observe_access(false,true) && hsw_candidate_result.status==3 && !hsw_window_live);
 candidate_setup();hsw_vmm_unmap_fail=1;
 assert(!hsw_candidate_observe_access(false,true) && hsw_window_poison && hsw_window_live);
}
static void survey_setup(void) {
 candidate_setup();
 memset(&hsw_survey,0,sizeof(hsw_survey));
 survey_reads=survey_route_drop_at=0;
 survey_drift=survey_ones=false;
}
static void survey_tests(void) {
 survey_setup();
 hsw_survey_window=0x208000;hsw_survey_window_end=0x209000;
 uint32_t word;
 assert(!hsw_map(NULL,0x204000) && !hsw_map(NULL,0x210000));
 assert(hsw_map(NULL,0x208000));
 assert(!hsw_read(NULL,0x207ffc,&word) && !hsw_read(NULL,0x209000,&word) && hsw_unmap(NULL));
 hsw_survey_window=0;
 survey_setup();survey_drift=true;
 assert(!hsw_survey_run() && hsw_survey.status==HSW_SURVEY_CHANGED && survey_reads==4097);
 assert(hsw_survey.pass[1].retired==1 && !hsw_window_live);
 survey_setup();survey_ones=true;
 assert(!hsw_survey_run() && hsw_survey.status==HSW_SURVEY_ACCESS && survey_reads==1 && !hsw_window_live);
 survey_setup();candidate_late=true;
 assert(!hsw_survey_run() && hsw_survey.status==HSW_SURVEY_DEADLINE && survey_reads==4096);
 survey_setup();survey_route_drop_at=1024;
 assert(!hsw_survey_run() && hsw_survey.status==HSW_SURVEY_ACCESS && survey_reads==1024);
 assert(hsw_survey.pass[0].retired==1 && !hsw_window_live);
 survey_setup();candidate_frozen=true;
 assert(!hsw_survey_run() && hsw_survey.status==HSW_SURVEY_CHANGED && survey_reads==8192 && !hsw_window_live);
 survey_setup();hsw_vmm_unmap_fail=1;
 assert(!hsw_survey_run() && hsw_survey.status==HSW_SURVEY_RETAINED && survey_reads==1024);
 assert(hsw_window_poison && hsw_window_live && !hsw_survey.pass[0].retired);
}
static void sweep_setup(void) {
 survey_setup();
 memset(&hsw_sweep,0,sizeof(hsw_sweep));
 memset(sweep_visits,0,sizeof(sweep_visits));
 sweep_reads=sweep_stop_at=0;
 test_sweep=true;
 sweep_max_zeros=false;
}
static void sweep_tests(void) {
 sweep_setup();
 uint32_t word;
 hsw_survey_window=0x204000;hsw_survey_window_end=0x205000;
 assert(hsw_map(NULL,0x204000) && !hsw_read(NULL,0x204000,&word) && hsw_unmap(NULL));
 hsw_survey_window=0x210000;hsw_survey_window_end=0x211000;
 assert(hsw_map(NULL,0x210000) && !hsw_read(NULL,0x210004,&word) && hsw_unmap(NULL));
 hsw_survey_window=0;
 assert(!sweep_reads);
 sweep_setup();sweep_stop_at=8191;
 assert(!hsw_sweep_run() && hsw_sweep.status==HSW_SURVEY_ACCESS);
 assert(hsw_sweep.complete==1 && hsw_sweep.attempted==2 && sweep_reads==8191 && !hsw_window_live);
 assert(hsw_sweep.row[1].batch.pass[0].retired==1 && !hsw_sweep.row[1].shortlisted);
}
static void ownership_setup(void) {
 memset(&hsw_requester_hold,0,sizeof(hsw_requester_hold));
 survey_setup();
 test_ownership=true;
 ownership_empty=false;
 hsw_ownership_image_aliases=0;
}
static void ownership_tests(void) {
 ownership_setup();
 uint32_t word;
 hsw_survey_window=0x218000;hsw_survey_window_end=0x218040;
 assert(!hsw_map(NULL,0x204000) && !hsw_map(NULL,0x210000) && !hsw_map(NULL,0x200000));
 assert(hsw_map(NULL,0x218000) && !hsw_read(NULL,0x218040,&word) && hsw_unmap(NULL));
 hsw_survey_window=hsw_survey_window_end=0;
 assert(!survey_reads);
 ownership_setup();survey_drift=true;
 assert(!hsw_ownership_run() && hsw_survey.status==HSW_SURVEY_CHANGED && survey_reads==17);
 assert(hsw_survey.pass[1].retired==1 && !hsw_window_live);
 ownership_setup();ownership_empty=true;
 assert(!hsw_ownership_run() && hsw_survey.status==HSW_SURVEY_NOT_POPULATED && survey_reads==32 && !hsw_window_live);
 ownership_setup();survey_ones=true;
 assert(!hsw_ownership_run() && hsw_survey.status==HSW_SURVEY_ACCESS && survey_reads==1 && !hsw_window_live);
 ownership_setup();candidate_late=true;
 assert(!hsw_ownership_run() && hsw_survey.status==HSW_SURVEY_DEADLINE && survey_reads==16);
 ownership_setup();survey_route_drop_at=16;
 assert(!hsw_ownership_run() && hsw_survey.status==HSW_SURVEY_ACCESS && survey_reads==16 && !hsw_window_live);
 ownership_setup();candidate_frozen=true;
 assert(!hsw_ownership_run() && hsw_survey.status==HSW_SURVEY_CHANGED && survey_reads==32 && !hsw_window_live);
 ownership_setup();hsw_vmm_unmap_fail=1;
 assert(!hsw_ownership_run() && hsw_survey.status==HSW_SURVEY_RETAINED && survey_reads==16);
 assert(hsw_window_poison && hsw_window_live && !hsw_survey.pass[0].retired);
}
static void requester_hold_tests(void) {
 ownership_setup();hda_config[0]^=1;
 assert(!hsw_requester_hold_run() && hsw_requester_hold.state==HSW_HOLD_OFF && !survey_reads);
 ownership_setup();candidate_bad_route=true;
 assert(!hsw_requester_hold_run() && hsw_requester_hold.state==HSW_HOLD_RETIRED);
 assert(!hsw_requester_hold.refusals && !survey_reads && hsw_vmm_maps==10);
 ownership_setup();candidate_late=true;
 assert(!hsw_requester_hold_run() && hsw_survey.status==HSW_SURVEY_DEADLINE);
 assert(hsw_requester_hold.state==HSW_HOLD_RETIRED && hsw_requester_hold.refusals==1 && !hsw_window_live);
 ownership_setup();hsw_vmm_unmap_fail=1;
 assert(!hsw_requester_hold_run() && hsw_survey.status==HSW_SURVEY_RETAINED);
 assert(hsw_requester_hold.state==HSW_HOLD_RETAINED && hsw_requester_hold.refusals==1 && hsw_window_live);
 assert(!hsw_requester_hold_run() && !hsw_map(NULL,0x218000) && survey_reads==16);

 ownership_setup();
 hsw_requester_hold.state=HSW_HOLD_ACTIVE;
 hsw_requester_hold.first=0x218000;hsw_requester_hold.end=0x218040;
 hsw_survey_window=0x200000;hsw_survey_window_end=0x200040;
 assert(!hsw_map(NULL,0x200000));
 hsw_survey_window=0x218000;hsw_survey_window_end=0x218040;
 uint32_t word;
 assert(hsw_map(NULL,0x218000) && !hsw_read(NULL,0x218040,&word) && hsw_unmap(NULL));
 hsw_survey_window=hsw_survey_window_end=0;
 assert(!survey_reads);
}
static void engine_prereqs_setup(void) {
 live_setup();
 memset(&hsw_survey,0,sizeof(hsw_survey));
 memset(&hsw_engine_prereqs,0,sizeof(hsw_engine_prereqs));
 test_engine_prereqs=true;
 invalid_wake_ack=false;
 wake_ack_reads=thread_status_reads=0;
 pci_config[0x8c/4]=0;
}
static void engine_prereqs_tests(void) {
 engine_prereqs_setup();
 hsw_wake_ack_window=true;
 uint32_t word;
 assert(!hsw_map(NULL,HSW_CANDIDATE_MMIO) && !hsw_map(NULL,HSW_BOOT_SLOT_MMIO&~4095u));
 assert(hsw_map(NULL,HSW_WAKE_ACK_PAGE) && !hsw_read(NULL,HSW_WAKE_ACK-4,&word) &&
        !hsw_read(NULL,HSW_WAKE_ACK+4,&word) && hsw_unmap(NULL) && !wake_ack_reads);
 hsw_wake_ack_window=false;
 engine_prereqs_setup();candidate_frozen=true;
 assert(!hsw_engine_prereqs_run() && hsw_survey.status==HSW_SURVEY_CHANGED && wake_ack_reads==2);
 engine_prereqs_setup();candidate_late=true;
 assert(!hsw_engine_prereqs_run() && hsw_survey.status==HSW_SURVEY_DEADLINE && wake_ack_reads==1);
 engine_prereqs_setup();invalid_wake_ack=true;
 assert(!hsw_engine_prereqs_run() && hsw_survey.status==HSW_SURVEY_ACCESS && wake_ack_reads==1);
 assert(hsw_engine_prereqs.retired==1 && !hsw_window_live && !thread_status_reads);
 engine_prereqs_setup();hsw_vmm_unmap_fail=1;
 assert(!hsw_engine_prereqs_run() && hsw_survey.status==HSW_SURVEY_RETAINED && !hsw_engine_prereqs.retired);
 assert(hsw_window_poison && hsw_window_live && wake_ack_reads==1 && !thread_status_reads);
}

static void forcewake_setup(void) {
 hsw_wake_ack_window=false;
 test_forcewake=false;
 test_engine_drain=false;
 hsw_exclusion_audit=false;
 hsw_handoff_audit=false;
 hsw_reset_free_audit=false;
 hsw_blitter_provider=blitter_unmap_fail=false;
 instpm_inaccessible=instpm_slow=false;
 engine_prereqs_setup();
 memset(&hsw_forcewake,0,sizeof(hsw_forcewake));
 test_forcewake=true;
 forcewake_mapped=forcewake_inactive_model=forcewake_acquire_timeout=forcewake_c0_timeout=false;
 forcewake_release_timeout=forcewake_held_drop=forcewake_unmap_fail=forcewake_clock_fault=false;
 forcewake_route_drop=false;
 forcewake_ack=forcewake_stores=0;
 memset(&hsw_engine_drain,0,sizeof(hsw_engine_drain));
}

static void forcewake_cleanup_checked(const char *reason) {
 assert(!hsw_forcewake_run(false));
 assert(!strcmp(hsw_forcewake.failure,reason));
 assert(hsw_forcewake.stores==2 && forcewake_stores==2 && hsw_forcewake.released);
 assert(hsw_forcewake.retired==2 && !forcewake_mapped && !hsw_window_live && !candidate_ptes);
}

static void forcewake_tests(void) {
 forcewake_setup();
 hsw_forcewake_backing=true;
 uint32_t word;
 hsw_candidate_window=HSW_CANDIDATE_MMIO;
 assert(hsw_map(NULL,HSW_CANDIDATE_MMIO) &&
        !hsw_read(NULL,HSW_CANDIDATE_MMIO,&word) && hsw_unmap(NULL));
 hsw_candidate_window=HSW_BOOT_SLOT_MMIO;
 assert(hsw_map(NULL,HSW_BOOT_SLOT_MMIO&~4095u) &&
        !hsw_read(NULL,HSW_BOOT_SLOT_MMIO,&word) && hsw_unmap(NULL));
 assert(!candidate_ptes);
 hsw_candidate_window=0;
 hsw_forcewake_backing=false;
 forcewake_setup();forcewake_inactive_model=true;
 assert(!hsw_forcewake_run(false) && !hsw_forcewake.maps && !forcewake_stores && !wake_ack_reads);
 forcewake_setup();pci_config[0x44/4]=3;
 assert(!hsw_forcewake_run(false) && !forcewake_stores && !wake_ack_reads && !hsw_forcewake.maps);
 forcewake_setup();forcewake_ack=1;
 assert(!hsw_forcewake_run(false) && !forcewake_stores && wake_ack_reads==1 && hsw_forcewake.retired==2);
 forcewake_setup();forcewake_ack=2;
 assert(!hsw_forcewake_run(false) && !forcewake_stores && hsw_forcewake.retired==2);
 forcewake_setup();forcewake_acquire_timeout=true;
 forcewake_cleanup_checked("acquire-ack");
 assert(!thread_status_reads && wake_ack_reads<=HSW_WAKE_ACK_US+3);
 forcewake_setup();forcewake_c0_timeout=true;
 forcewake_cleanup_checked("thread-c0");
 assert(thread_status_reads==HSW_WAKE_C0_US+1);
 forcewake_setup();forcewake_held_drop=true;
 forcewake_cleanup_checked("held-ack");
 forcewake_setup();forcewake_route_drop=true;
 forcewake_cleanup_checked("held-display");
 forcewake_setup();candidate_frozen=true;
 forcewake_cleanup_checked("display");
 assert(hsw_survey.status==HSW_SURVEY_CHANGED);
 forcewake_setup();candidate_late=true;
 forcewake_cleanup_checked("display");
 assert(hsw_survey.status==HSW_SURVEY_DEADLINE);
 forcewake_setup();forcewake_release_timeout=true;
 assert(!hsw_forcewake_run(false) && hsw_survey.status==HSW_SURVEY_RETAINED &&
        forcewake_stores==2 && !hsw_forcewake.retired && !hsw_forcewake.released &&
        forcewake_mapped && hsw_window_live);
 forcewake_setup();forcewake_clock_fault=true;
 assert(!hsw_forcewake_run(false) && hsw_survey.status==HSW_SURVEY_RETAINED &&
        forcewake_stores==2 && !forcewake_ack && !hsw_forcewake.released && !hsw_forcewake.retired);
 forcewake_setup();forcewake_unmap_fail=true;
 assert(!hsw_forcewake_run(false) && hsw_survey.status==HSW_SURVEY_RETAINED &&
        forcewake_stores==2 && hsw_forcewake.released && hsw_forcewake.retired==1 &&
        forcewake_mapped && !hsw_window_live);
}

static void drain_setup(void) {
 forcewake_setup();
 test_engine_drain=true;
 pci_config[0x68/4]=0;
 drain_late=drain_drop_ack=drain_unmap_fail=false;
 drain_reads=drain_map_fail=drain_mapped=0;
 drain_irq_enabled=true;
 drain_irq_pending=drain_gap_stall=false;
 drain_irq_saves=drain_irq_restores=0;
 drain_irq_ticks=63;
 drain_preemptions=31;
}

static void drain_tests(void) {
 drain_setup();forcewake_inactive_model=true;
 assert(!hsw_forcewake_run(true) && !forcewake_stores && !drain_mapped && !drain_reads);
 drain_setup();drain_map_fail=3;
 assert(!hsw_forcewake_run(true) && !forcewake_stores && !drain_reads && !drain_mapped);
 assert(hsw_engine_drain.maps==2 && hsw_engine_drain.retired==2 && hsw_survey.status==HSW_SURVEY_RETAINED);
 drain_setup();forcewake_c0_timeout=true;
 assert(!hsw_forcewake_run(true) && forcewake_stores==2 && !drain_reads && !drain_mapped);
 drain_setup();drain_late=true;
 assert(!hsw_forcewake_run(true) && forcewake_stores==2 && drain_reads==1 && !drain_mapped);
 assert(hsw_forcewake.released && hsw_engine_drain.retired==4 && !hsw_engine_drain.samples);
 drain_setup();drain_drop_ack=true;
 assert(!hsw_forcewake_run(true) && forcewake_stores==2 && drain_reads==20 && !drain_mapped);
 assert(hsw_forcewake.released && hsw_engine_drain.retired==4 && !hsw_engine_drain.samples);
 drain_setup();forcewake_release_timeout=true;
 assert(!hsw_forcewake_run(true) && forcewake_stores==2 && drain_reads==40 && drain_mapped==15);
 assert(hsw_survey.status==HSW_SURVEY_RETAINED && !hsw_forcewake.released && !hsw_engine_drain.retired);
 drain_setup();drain_unmap_fail=true;
 assert(!hsw_forcewake_run(true) && forcewake_stores==2 && drain_reads==40 && drain_mapped==2);
 assert(hsw_survey.status==HSW_SURVEY_RETAINED && hsw_forcewake.released && hsw_engine_drain.retired==3);
 drain_setup();drain_irq_pending=true;
 assert(hsw_forcewake_run(true) && drain_reads==40 && !drain_irq_pending && drain_irq_enabled);
 assert(drain_irq_saves==1 && drain_irq_restores==1 && drain_irq_ticks==64 && drain_preemptions==32);
 assert(hsw_engine_drain.timing.ticks[0]==63 && hsw_engine_drain.timing.ticks[1]==63);
 assert(hsw_engine_drain.timing.preemptions[0]==31 && hsw_engine_drain.timing.preemptions[1]==31);
 drain_setup();drain_irq_enabled=false;
 assert(hsw_forcewake_run(true) && drain_reads==40 && !drain_irq_enabled && drain_irq_restores==1);
 drain_setup();drain_gap_stall=true;
 assert(!hsw_forcewake_run(true) && drain_reads==20 && drain_irq_enabled && drain_irq_restores==1);
 assert(hsw_forcewake.released && hsw_engine_drain.retired==4 && hsw_engine_drain.samples==1);
 assert(!strcmp(hsw_engine_drain.timing.stop,"sample-deadline") &&
        !strcmp(hsw_engine_drain.timing.gap_stage,"gap") && hsw_engine_drain.timing.max_gap==10688);
}

static void exclusion_setup(void) {
 drain_setup();
 hsw_exclusion_audit=true;
 pch_config[0x40/4]=0x1801; pch_config[0x44/4]=0x80; pch_config[0xa0/4]=0x10;
 exclusion_timer_port=0x1808;
 exclusion_reads=0;
 exclusion_route_drift=exclusion_invalid_read=false;
}

static void exclusion_tests(void) {
 exclusion_setup();pch_config[0x40/4]=0x2001;
 assert(hsw_forcewake_run(true) && !exclusion_reads && !hsw_engine_drain.sample[0].smi_route.valid);
 exclusion_setup();pch_config[0x44/4]=0;
 assert(hsw_forcewake_run(true) && !exclusion_reads && !hsw_engine_drain.sample[0].smi_route.valid);
 exclusion_setup();exclusion_timer_port=0x2008;
 assert(hsw_forcewake_run(true) && !exclusion_reads && !hsw_engine_drain.sample[0].smi_route.valid);
 exclusion_setup();exclusion_route_drift=true;
 assert(hsw_forcewake_run(true) && exclusion_reads==4 && !hsw_engine_drain.sample[0].smi_route.valid);
 assert(hsw_engine_drain.sample[1].smi_route.valid);
 exclusion_setup();exclusion_invalid_read=true;
 assert(hsw_forcewake_run(true) && exclusion_reads==4 && !hsw_engine_drain.sample[0].smi_route.valid);
 exclusion_setup();drain_late=true;
 assert(!hsw_forcewake_run(true) && exclusion_reads==2 && hsw_forcewake.released && hsw_engine_drain.retired==4);
}

static struct limine_memmap_entry opregion, opregion_overlap;
static struct limine_memmap_entry *handoff_entries[]={&framebuffer,&stolen,&ram,&opregion,&opregion_overlap};

static void handoff_setup(void) {
 exclusion_setup();
 hsw_handoff_audit=true;
 handoff_asls_reads=0;
 handoff_config_drift=false;
 pci_config[0xfc/4]=0x8cd18190;
 pci_config[0xe8/4]=0x8000;
 opregion=(struct limine_memmap_entry){.base=0x8cd18000,.length=0x3000,.type=LIMINE_MEMMAP_ACPI_NVS};
 opregion_overlap=(struct limine_memmap_entry){.base=0x8cd19000,.length=0x1000,.type=LIMINE_MEMMAP_RESERVED};
 memory.entries=handoff_entries;memory.entry_count=4;
}

static void handoff_tests(void) {
 handoff_setup();memory.entry_count=5;
 assert(hsw_forcewake_run(true) && hsw_engine_drain.sample[0].handoff.carrier==HSW_OPREGION_AMBIGUOUS);
 handoff_setup();opregion.length=0x2000;
 assert(hsw_forcewake_run(true) && hsw_engine_drain.sample[0].handoff.carrier==HSW_OPREGION_AMBIGUOUS);
 handoff_setup();opregion.type=LIMINE_MEMMAP_RESERVED;
 assert(hsw_forcewake_run(true) && hsw_engine_drain.sample[0].handoff.carrier==HSW_OPREGION_RESERVED);
 handoff_setup();opregion.type=LIMINE_MEMMAP_USABLE;
 assert(hsw_forcewake_run(true) && hsw_engine_drain.sample[0].handoff.carrier==HSW_OPREGION_OTHER);
 handoff_setup();memory.entry_count=3;
 assert(hsw_forcewake_run(true) && hsw_engine_drain.sample[0].handoff.carrier==HSW_OPREGION_UNDESCRIBED);
 handoff_setup();pci_config[0xfc/4]=0xfffffffc;
 assert(hsw_forcewake_run(true) && hsw_engine_drain.sample[0].handoff.carrier==HSW_OPREGION_UNOBSERVED);
 handoff_setup();pci_config[0xfc/4]=UINT32_MAX;
 assert(hsw_forcewake_run(true) && !hsw_engine_drain.sample[0].handoff.stable);
 handoff_setup();pci_config[0xfc/4]=0;
 assert(hsw_forcewake_run(true) && hsw_engine_drain.sample[0].handoff.stable &&
        hsw_engine_drain.sample[0].handoff.carrier==HSW_OPREGION_UNOBSERVED);
 handoff_setup();handoff_config_drift=true;
 assert(hsw_forcewake_run(true) && !hsw_engine_drain.sample[0].handoff.stable &&
        hsw_engine_drain.sample[0].handoff.carrier==HSW_OPREGION_UNOBSERVED);
 assert(hsw_engine_drain.sample[1].handoff.stable && hsw_forcewake.released);
}

static void reset_free_tests(void) {
 handoff_setup();hsw_reset_free_audit=true;instpm_inaccessible=true;
 assert(hsw_forcewake_run(true) && hsw_engine_drain.instpm_reads==8 && forcewake_stores==2);
 assert(hsw_engine_drain.sample[1].instpm[3]==UINT32_MAX && hsw_engine_drain.retired==4);
 handoff_setup();hsw_reset_free_audit=true;instpm_slow=true;
 assert(!hsw_forcewake_run(true) && hsw_engine_drain.instpm_reads==1 && drain_reads==5);
 assert(!strcmp(hsw_engine_drain.timing.stop,"sample-deadline") && !hsw_engine_drain.samples);
 assert(hsw_forcewake.released && hsw_engine_drain.retired==4 && hsw_forcewake.retired==2);
}

static unsigned copy_rows, copy_late_at, copy_lose_at, copy_height, copy_delay_at;
static unsigned copy_waits, copy_wakes, copy_irq_samples, copy_store_delay, copy_row_cost;
static unsigned copy_frame_before, copy_line_before, copy_rows_before, copy_gap_us;
static bool copy_irqs, copy_skip_load, copy_late_load, copy_series, copy_fast;
static const uint16_t *present_spans;
static unsigned present_span_count;
uint64_t timer_monotonic_us_irq_disabled(void) {
 assert(!copy_irqs);
 copy_irq_samples++;
 return timer_monotonic_us();
}
uint64_t platform_test_hsw_copy_irq_save(void) {
 assert(copy_irqs);
 copy_irqs=false;
 copy_frame_before=test_vblank_frame_reads;
 copy_line_before=test_vblank_line_reads;
 copy_rows_before=copy_rows;
 return 1u << 9;
}
void platform_test_hsw_copy_irq_restore(uint64_t flags) {
 assert(flags == (1u << 9) && !copy_irqs);
 if (copy_rows > copy_rows_before) {
  assert(copy_rows == copy_rows_before+1);
  assert(test_vblank_frame_reads == copy_frame_before+4 && test_vblank_line_reads == copy_line_before+2);
 }
 copy_irqs=true;
 if (copy_delay_at && copy_rows == copy_delay_at) {
  test_ticks += copy_gap_us;
  copy_delay_at = 0;
 }
}
bool console_framebuffer_muted_by(uint64_t pid) {
 return pid == 7 && (!copy_lose_at || copy_rows < copy_lose_at);
}
bool scheduler_wait_timeout(struct scheduler_wait_queue *queue, scheduler_wait_condition_fn condition,
                            void *arg, uint64_t deadline_ticks) {
 assert(copy_irqs && queue == &hsw_copy_load.wait && deadline_ticks == 4);
 assert(copy_rows % (copy_height * HSW_COPY_REPEATS) == (copy_series ? 0 : HSW_COPY_STEP_ROWS) && !condition(arg));
 copy_waits++;
 test_ticks += copy_late_load ? 100000 : 5100;
 platform_haswell_vblank_blit(8);
 assert(!condition(arg));
 if (!copy_skip_load) platform_haswell_vblank_blit(7);
 return true;
}
void scheduler_wake_all(struct scheduler_wait_queue *queue) {
 assert(queue == &hsw_copy_load.wait);
 copy_wakes++;
}
void platform_test_hsw_copy_row(volatile uint32_t *dest, const uint32_t *source, unsigned words, bool fast) {
 unsigned row, x = 0, expected_words = HSW_COPY_WIDTH;
 if (present_spans) {
  unsigned id = present_spans[copy_rows % present_span_count];
  row = hsw_present_y(id);x = hsw_present_x(id);
  expected_words = hsw_present_words(id);
 } else row = HSW_COPY_BOTTOM - copy_height + copy_rows % copy_height;
 assert(!copy_irqs && (uintptr_t)dest == (uintptr_t)fb.address + row * HSW_COPY_PITCH + x * 4);
 assert(test_vblank_frame_reads == copy_frame_before+2 && test_vblank_line_reads == copy_line_before+1);
 assert(source[0] != source[16] && fast == copy_fast && words == expected_words);
 copy_rows++;
 test_ticks += copy_row_cost;
 if (copy_rows == copy_late_at) test_ticks += copy_store_delay;
}
static void copy_setup(void) {
 setup_adapter();
 test_vblank=6;
 test_ticks=100;
 copy_irqs=true;
 copy_rows=copy_late_at=copy_lose_at=copy_delay_at=0;
 copy_height=HSW_COPY_STEP_ROWS;
 copy_waits=copy_wakes=copy_irq_samples=copy_row_cost=0;
 copy_store_delay=700;
 copy_gap_us=370;
 test_vblank_frame_reads=test_vblank_line_reads=0;
 copy_skip_load=copy_late_load=copy_series=copy_fast=false;
 present_spans=NULL;
 assert(hsw_vblank_mode_read(&hsw_vblank_mode) && hsw_copy_target_valid(&hsw_vblank_mode));
}

int main(int argc,char **argv) {

 if (argc == 2 && !strcmp(argv[1], "vblank-copy")) {
  uint32_t source[HSW_COPY_WIDTH], dest[HSW_COPY_WIDTH + 2] = {0x12345678};
  dest[HSW_COPY_WIDTH + 1] = 0xabcdef01;
  for (unsigned i=0; i<HSW_COPY_WIDTH; i++) source[i]=0x98760000+i;
  hsw_copy_row_string(dest+1,source,HSW_COPY_WIDTH);
  assert(dest[0]==0x12345678 && dest[HSW_COPY_WIDTH+1]==0xabcdef01);
  assert(!memcmp(dest+1,source,sizeof(source)));
  copy_setup();
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_COPY)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 48 && copy_irqs && copy_wakes == 1);
  platform_haswell_vblank_blit(7);
  assert(copy_wakes == 1);
  assert(platform_haswell_vblank_copy(2,7,HSW_VBLANK_COPY)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 96 && copy_wakes == 2 && copy_waits == 2);
  copy_setup();
  copy_skip_load=true;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_COPY)==HSW_VBLANK_COPY_FAILED && copy_rows == 16 && copy_waits == 1 && !copy_wakes);
  copy_setup();
  copy_late_load=true;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_COPY)==HSW_VBLANK_COPY_FAILED && copy_rows == 16 && copy_waits == 1 && !copy_wakes);
  copy_setup();
  copy_late_at=1;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_COPY)==HSW_VBLANK_COPY_FAILED && copy_rows == 1 && copy_irqs);
  copy_setup();
  copy_lose_at=2;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_COPY)==HSW_VBLANK_COPY_FAILED && copy_rows == 2 && copy_irqs);
  copy_setup();
  assert(platform_haswell_vblank_copy(1,8,HSW_VBLANK_COPY)==HSW_VBLANK_COPY_FAILED && !copy_rows);
  hsw_vblank_mode.fb_pa += 4096;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_COPY)==HSW_VBLANK_COPY_FAILED && !copy_rows);
  copy_setup();copy_series=true;copy_height=32;
  assert(platform_haswell_vblank_copy(3,7,HSW_VBLANK_SERIES)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 96 && copy_wakes == 1);
  copy_setup();copy_series=true;copy_height=96;copy_delay_at=1;
  assert(platform_haswell_vblank_copy(11,7,HSW_VBLANK_SERIES)==HSW_VBLANK_COPY_LIMITED && copy_rows == 1 && copy_wakes == 1);
  copy_setup();copy_series=true;copy_height=96;copy_late_at=1;
  assert(platform_haswell_vblank_copy(12,7,HSW_VBLANK_SERIES)==HSW_VBLANK_COPY_FAILED && copy_rows == 1 && copy_wakes == 1);
  copy_setup();copy_series=true;copy_skip_load=true;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_SERIES)==HSW_VBLANK_COPY_FAILED && !copy_rows && copy_waits == 1);
  assert(platform_haswell_vblank_copy(13,7,HSW_VBLANK_SERIES)==HSW_VBLANK_COPY_FAILED && !copy_rows && copy_waits == 1);
  copy_setup();copy_series=copy_fast=true;copy_height=80;test_vblank=7;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_RETRY)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 240);
  assert(platform_haswell_vblank_copy(2,7,HSW_VBLANK_RETRY)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 480);
  copy_setup();copy_series=copy_fast=true;copy_height=96;copy_delay_at=1;
  assert(platform_haswell_vblank_copy(3,7,HSW_VBLANK_RETRY)==HSW_VBLANK_COPY_LIMITED && copy_rows == 1);
  assert(platform_haswell_vblank_copy(5,7,HSW_VBLANK_RETRY)==HSW_VBLANK_COPY_FAILED && copy_rows == 1);
  copy_setup();copy_series=copy_fast=true;copy_height=96;test_vblank=7;
  assert(platform_haswell_vblank_copy(3,7,HSW_VBLANK_RETRY)==HSW_VBLANK_COPY_LIMITED && !copy_irq_samples);
  copy_setup();copy_series=copy_fast=true;copy_height=96;test_vblank=7;copy_late_at=1;copy_store_delay=31;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_ROW_TIMING)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 288);
  assert(platform_haswell_vblank_copy(2,7,HSW_VBLANK_ROW_TIMING)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 576);
  assert(copy_irq_samples == 3 * copy_rows && copy_wakes == 2 && copy_irqs);
  assert(platform_haswell_vblank_copy(3,7,HSW_VBLANK_ROW_TIMING)==HSW_VBLANK_COPY_FAILED && copy_rows == 576);
  copy_setup();copy_series=copy_fast=true;copy_height=96;test_vblank=7;copy_late_at=1;copy_store_delay=32;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_ROW_TIMING)==HSW_VBLANK_COPY_FAILED && copy_rows == 1);
  assert(copy_irq_samples == 3 && copy_irqs);
  copy_setup();copy_series=copy_fast=true;copy_height=96;test_vblank=7;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_SHARED_CLOCK)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 288);
  assert(platform_haswell_vblank_copy(2,7,HSW_VBLANK_SHARED_CLOCK)==HSW_VBLANK_COPY_COMPLETE && copy_rows == 576);
  assert(copy_irq_samples == 2 * copy_rows + 6 && copy_wakes == 2 && copy_irqs);
  copy_setup();copy_series=copy_fast=true;copy_height=96;test_vblank=7;copy_delay_at=1;copy_gap_us=32;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_SHARED_CLOCK)==HSW_VBLANK_COPY_FAILED && copy_rows == 1);
  assert(copy_irq_samples == 4 && copy_irqs);
  copy_setup();copy_series=copy_fast=true;copy_height=96;test_vblank=7;copy_late_at=1;copy_store_delay=32;
  assert(platform_haswell_vblank_copy(1,7,HSW_VBLANK_SHARED_CLOCK)==HSW_VBLANK_COPY_FAILED && copy_rows == 1);
  assert(copy_irq_samples == 3 && copy_irqs);
  for (unsigned phase = 1; phase <= 4; phase++) {
   copy_setup();copy_series=copy_fast=true;test_vblank=7;
   copy_height = phase <= 2 ? 112 : 128;
   assert(platform_haswell_vblank_copy(phase,7,HSW_VBLANK_COPY_LARGE)==HSW_VBLANK_COPY_COMPLETE);
   assert(copy_rows == copy_height * 3 && copy_irq_samples == 2 * copy_rows + 3);
   assert(copy_waits == 1 && copy_wakes == 1 && copy_irqs);
   assert(!hsw_vmm_maps && !forcewake_stores && !candidate_ptes);
  }
  copy_setup();copy_series=copy_fast=true;copy_height=128;test_vblank=7;copy_row_cost=2;
  assert(platform_haswell_vblank_copy(4,7,HSW_VBLANK_COPY_LARGE)==HSW_VBLANK_COPY_LIMITED);
  unsigned written = copy_rows;
  assert(written > 1 && written < copy_height && copy_irqs && copy_wakes == 1);
  assert(platform_haswell_vblank_copy(5,7,HSW_VBLANK_COPY_LARGE)==HSW_VBLANK_COPY_FAILED && copy_rows == written);
  assert(!hsw_vmm_maps && !forcewake_stores && !candidate_ptes);
  copy_setup();copy_fast=true;test_vblank=7;
  static uint32_t composed[HSW_PRESENT_BATCH * HSW_PRESENT_SPAN_WORDS];
  uint16_t ids[HSW_PRESENT_BATCH];
  for (unsigned i=0; i<HSW_PRESENT_BATCH; i++) {
   ids[i] = HSW_PRESENT_SPAN_COUNT - HSW_PRESENT_BATCH + i;
   composed[i * HSW_PRESENT_SPAN_WORDS + 16] = 1;
  }
  present_spans=ids;present_span_count=HSW_PRESENT_BATCH;
  assert(platform_haswell_present_claim(7)==-1);
  hsw_present.active=true; /* Mirror the provider's state after exact-mode admission. */
  assert(platform_haswell_present_claim(7)==0);
  platform_haswell_present_bind(7);
  assert(platform_haswell_present_claim(8)==-1);
  assert(platform_haswell_present_claim(7)==1 && platform_haswell_present_claim(7)==-1);
  assert(platform_haswell_present_copy(7,ids,HSW_PRESENT_BATCH+1,composed)==-1 && !copy_rows);
  uint16_t invalid=HSW_PRESENT_SPAN_COUNT;
  assert(platform_haswell_present_copy(7,&invalid,1,composed)==-1 && !copy_rows);
  assert(platform_haswell_present_copy(7,ids,HSW_PRESENT_BATCH,composed)==HSW_PRESENT_BATCH);
  assert(copy_rows==HSW_PRESENT_BATCH && hsw_present.refreshes==1 && hsw_present.frame_valid);
  uint32_t frame=hsw_present.frame;
  assert(platform_haswell_present_copy(7,ids,HSW_PRESENT_BATCH,composed)==HSW_PRESENT_BATCH);
  assert(copy_rows==2*HSW_PRESENT_BATCH && hsw_present.refreshes==2 && hsw_present.frame!=frame);
  assert(hsw_present.peak_bytes==16u*1366u*4u && hsw_present.peak_us<=HSW_COPY_DEADLINE_US);
  copy_late_at=copy_rows+1;copy_store_delay=32;
  assert(platform_haswell_present_copy(7,ids,HSW_PRESENT_BATCH,composed)==-1 && hsw_present.late==1);
  assert(copy_rows==2*HSW_PRESENT_BATCH+1 && copy_irqs);
  platform_haswell_present_release();
  assert(!platform_haswell_present_finish() && !platform_haswell_present_active());
  assert(!hsw_vmm_maps && !forcewake_stores && !candidate_ptes);
  puts("hsw-vblank-copy: PASS fresh scanout triplets, two PM reads per later row, 32 us pre/post guards, loaded 96/112/128 KiB and zero GGTT accesses");
  return 0;
 }
 if (argc == 2 && !strcmp(argv[1], "vblank")) {
  setup_adapter();
  test_ticks = 100;
  test_vblank = 1;
  assert(hsw_vblank_mode_read(&hsw_vblank_mode));
  assert(hsw_vblank_mode.total == 800 && hsw_vblank_mode.blank_start == 768 &&
         hsw_vblank_mode.blank_end == 800);
  assert(platform_haswell_vblank_measure(0));
  test_vblank = 2;
  assert(!platform_haswell_vblank_measure(1));
  test_vblank = 3;
  assert(!platform_haswell_vblank_measure(2));
  test_vblank = 4;
  test_ticks = 100;
  test_vblank_gap_at = 22000;
  test_vblank_gaps = 0;
  assert(platform_haswell_vblank_measure(1) && test_vblank_gaps >= 2);
  test_vblank = 5;
  test_ticks = 100;
  test_vblank_gap_at = 16000;
  test_vblank_gaps = 0;
  assert(!platform_haswell_vblank_measure(2) && test_vblank_gaps >= 3);
  assert(!hsw_vmm_maps && !forcewake_stores && !candidate_ptes);
  puts("hsw-vblank: PASS read allowlist, counter wrap, same-frame 3.162 ms gaps, edge-crossing gaps, frozen counter and route refusal");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"completion-page")) {
  handoff_setup();
  extern void test_hsw_completion_page(const struct hwb_result *);
  test_hsw_completion_page(&hsw_result);
  hsw_emit=1;hsw_report();
  assert(hsw_range_run(HSW_RANGE_COMPLETION_PAGE,true));
  assert(forcewake_stores==2 && !candidate_ptes && candidate_frames==2 && !drain_mapped);
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-forcewake=completion-page srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"blitter-provider")) {
  handoff_setup();drain_map_fail=5;
  assert(!hsw_range_run(HSW_RANGE_BLITTER_PROVIDER,true) && !forcewake_stores && !drain_mapped);
  assert(!hsw_engine_drain.provider_mapped && !hsw_engine_drain.provider_reads && hsw_engine_drain.retired==4);
  handoff_setup();blitter_unmap_fail=true;
  assert(!hsw_range_run(HSW_RANGE_BLITTER_PROVIDER,true) && hsw_survey.status==HSW_SURVEY_RETAINED);
  assert(hsw_forcewake.released && drain_mapped==16 && !hsw_engine_drain.provider_retired);
  handoff_setup();hsw_emit=1;hsw_report();
  assert(hsw_range_run(HSW_RANGE_BLITTER_PROVIDER,true));
  assert(forcewake_stores==2 && !candidate_ptes && candidate_frames==2 && !drain_mapped);
  assert(hsw_engine_drain.provider_reads==6 && hsw_engine_drain.provider_retired);
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-forcewake=blitter-provider srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"engine-hold")) {
  handoff_setup();hsw_emit=1;hsw_report();
  assert(hsw_range_run(HSW_RANGE_ENGINE_HOLD,true));
  assert(hsw_forcewake.released && forcewake_stores==2 && !candidate_ptes && candidate_frames==2);
  assert(hsw_engine_drain.instpm_reads==8 && hsw_engine_drain.retired==4 && hsw_forcewake.retired==2);
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-forcewake=engine-hold srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"reset-free-audit")) {
  reset_free_tests();
  handoff_setup();hsw_reset_free_audit=true;
  assert(hsw_forcewake_run(true) && hsw_engine_drain.instpm_reads==8 && drain_reads==40);
  assert(hsw_forcewake.released && hsw_forcewake.retired==2 && hsw_engine_drain.retired==4);
  assert(forcewake_stores==2 && !candidate_ptes && candidate_frames==2);
  for(unsigned pass=0;pass<2;pass++)
   for(unsigned engine=0;engine<4;engine++)assert(hsw_engine_drain.sample[pass].instpm[engine]==0x80+engine);
  hsw_emit=1;hsw_report();hsw_forcewake_report();hsw_drain_report();
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-forcewake=reset-free-audit srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"handoff-audit")) {
  handoff_tests();
  handoff_setup();
  assert(hsw_forcewake_run(true) && handoff_asls_reads==4 && exclusion_reads==4 &&
         !candidate_ptes && candidate_frames==2 && hsw_engine_drain.retired==4);
  for(unsigned i=0;i<2;i++)
   assert(hsw_engine_drain.sample[i].handoff.stable &&
          hsw_engine_drain.sample[i].handoff.carrier==HSW_OPREGION_NVS);
  hsw_emit=1;hsw_report();hsw_forcewake_report();hsw_drain_report();
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-forcewake=handoff-audit srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"exclusion-audit")) {
  exclusion_tests();
  exclusion_setup();
  assert(hsw_forcewake_run(true) && exclusion_reads==4 && !candidate_ptes && candidate_frames==2);
  assert(hsw_engine_drain.sample[0].smi_route.valid && hsw_engine_drain.sample[1].smi_route.valid);
  hsw_emit=1;hsw_report();hsw_forcewake_report();hsw_drain_report();
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-forcewake=exclusion-audit srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"engine-drain")) {
  drain_tests();
  drain_setup();
  assert(hsw_forcewake_run(true) && drain_reads==40 && hsw_engine_drain.samples==2);
  assert(forcewake_stores==2 && hsw_forcewake.released && !drain_mapped && hsw_engine_drain.retired==4);
  assert(candidate_frames==2 && !candidate_ptes);
  hsw_emit=1;hsw_report();hsw_forcewake_report();hsw_drain_report();
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-forcewake=engine-drain srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"forcewake")) {
  forcewake_tests();
  forcewake_setup();
  assert(hsw_forcewake_run(false) && forcewake_stores==2 && wake_ack_reads==4 && thread_status_reads==1);
  assert(hsw_forcewake.maps==2 && hsw_forcewake.retired==2 && hsw_forcewake.released &&
         candidate_frames==2 && !hsw_window_live && !forcewake_mapped && !candidate_ptes);
  hsw_emit=1;hsw_report();hsw_forcewake_report();
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-forcewake=acquire-release srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"engine-prereqs")) {
  engine_prereqs_tests();
  engine_prereqs_setup();assert(hsw_engine_prereqs_run() && wake_ack_reads==2 && thread_status_reads==2);
  assert(hsw_vmm_maps==12 && hsw_vmm_unmaps==12 && candidate_frames==2 && !hsw_window_live && !candidate_ptes);
  hsw_emit=1;hsw_report();hsw_engine_prereqs_report();
  puts("laptop-capture: boot options=srvros.hsw-engine-prereqs=read-only");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"ownership")) {
  ownership_tests();
  ownership_setup();assert(hsw_ownership_run() && survey_reads==32 && hsw_ownership_image_aliases==15);
  assert(hsw_vmm_maps==12 && hsw_vmm_unmaps==12 && candidate_frames==2 && !hsw_window_live);
  hsw_emit=1;hsw_report();hsw_ownership_report();
  puts("laptop-capture: boot options=srvros.hsw-ownership=read-only");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"requester-hold")) {
  requester_hold_tests();
  ownership_setup();assert(hsw_requester_hold_run() && survey_reads==32 && hsw_ownership_image_aliases==15);
  assert(hsw_requester_hold.state==HSW_HOLD_RETIRED && hsw_requester_hold.refusals==2);
  assert(hsw_vmm_maps==12 && hsw_vmm_unmaps==12 && candidate_frames==2 && !hsw_window_live);
  assert(!hsw_requester_hold_run() && !hsw_map(NULL,0x218000) && !forcewake_stores);
  hsw_emit=1;hsw_report();hsw_ownership_report();hsw_requester_hold_report();
  puts("laptop-capture: boot options=srvros.storage=ram srvros.workspace-volume=6ada85bb "
       "srvros.desktop-release=1234567890abcdef srvros.capture=haswell-backing "
       "srvros.hsw-cpu-control=read-only srvros.hsw-fences=linux-model-32 "
       "srvros.hsw-ownership=requester-hold srvros.capture-failure=reboot");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && (!strcmp(argv[1],"sweep") || !strcmp(argv[1],"sweep-max") || !strcmp(argv[1],"sweep-failed"))) {
  sweep_tests();
  sweep_setup();sweep_max_zeros=!strcmp(argv[1],"sweep-max");
  bool expect_success=strcmp(argv[1],"sweep-failed")!=0;
  if(!expect_success)sweep_stop_at=8191;
  assert(hsw_sweep_run()==expect_success);
  if(expect_success){
   assert(sweep_reads==2*57342 && hsw_sweep.attempted==14 && hsw_sweep.complete==14);
   assert(hsw_vmm_maps==122 && hsw_vmm_unmaps==122 && candidate_frames==28 && !hsw_window_live);
   for(unsigned i=0;i<65536;i++){
    unsigned page=i/1024;
    bool skipped=i<=4096 || i==16385 || page==8 || page==24 || page==40 || page==56;
    assert(sweep_visits[i]==(skipped?0:2));
   }
  }
  hsw_emit=1;hsw_report();hsw_sweep_report();
  puts("laptop-capture: boot options=srvros.hsw-sweep=read-only");
  puts(expect_success?"laptop-capture: completed=yes":"laptop-capture: completed=NO");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"survey")) {
  survey_tests();
  survey_setup();assert(hsw_survey_run() && survey_reads==8192 && candidate_frames==2);
  assert(hsw_vmm_maps==18 && hsw_vmm_unmaps==18 && !hsw_window_live);
  hsw_emit=1;hsw_report();hsw_survey_report();
  puts("laptop-capture: boot options=srvros.hsw-survey=read-only");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"boot-slot")) {
  boot_slot_tests();
  candidate_setup();assert(hsw_candidate_observe_access(false,true) && candidate_ptes==2);
  assert(hsw_vmm_maps==11 && hsw_vmm_unmaps==11 && !hsw_window_live);
  hsw_emit=1;hsw_report();hsw_candidate_report(true);
  puts("laptop-capture: boot options=srvros.hsw-candidate=read-only srvros.hsw-boot-slot=read-only");
  puts("laptop-capture: completed=yes");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"live")) {
  live_audit_tests();
  live_setup();assert(hsw_live_snapshot(gpu));
  test_ticks+=200000; /* Simulated interval reserved for the separate VT-d sampler. */
  assert(hsw_live_snapshot(gpu));
  hsw_live.slot_probe=true;
  assert(hsw_candidate_observe_access(true,false) && hsw_live_match());
  hsw_emit=1;hsw_report();hsw_candidate_report(false);hsw_access_report(true);hsw_live_report(true);
  puts("laptop-capture: completed=yes");
  fprintf(stderr,"hsw-live: PASS PCI brackets, late candidate binding and GT capture\n");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"access")) {
  access_tests();
  access_setup();assert(hsw_candidate_observe_access(true,false));
  hsw_emit=1;hsw_report();hsw_candidate_report(false);hsw_access_report(true);puts("laptop-capture: completed=yes");
  fprintf(stderr,"hsw-access: PASS bounded FBC/entry reads, drift, deadline and retirement\n");
  return 0;
 }
 if(argc==2 && !strcmp(argv[1],"candidate")) {
  candidate_tests();
  candidate_setup();assert(hsw_candidate_observe_access(false,false));
  hsw_emit=1;hsw_report();hsw_candidate_report(false);puts("laptop-capture: completed=yes");
  fprintf(stderr,"hsw-candidate: PASS exact reads, wrapped live frame progress, status, drift, and mapping faults\n");
  return 0;
 }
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
