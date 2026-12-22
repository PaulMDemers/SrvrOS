#include <srvros/intel_gt_boot.h>
static bool equal(const char *p,unsigned n,const char *s) {
 unsigned i=0;for(;i<n && s[i];i++)if(p[i]!=s[i])return false;return i==n && !s[i];
}
static bool suffix_hex(const char *p,unsigned n,const char *prefix,unsigned hex) {
 unsigned k=0;while(prefix[k]){if(k>=n || p[k]!=prefix[k])return false;k++;}
 if(n!=k+hex)return false;
 for(;k<n;k++)if(!((p[k]>='0' && p[k]<='9') || (p[k]>='a' && p[k]<='f')))return false;
 return true;
}
static bool recipe(const char *p,unsigned mode) {
 if(!p)return false;
 bool bootstrap=mode==36;if(bootstrap)mode=24;
 bool drain=mode==35;if(drain)mode=34;
 static const char *const names[]={"srvros.storage=ram","srvros.capture=intel-display","srvros.intel-backing=read-only","srvros.intel-cache=read-only","srvros.intel-window=read-only","srvros.intel-handoff=qualify","srvros.intel-gt-preflight=read-only","srvros.intel-firmware=read-only","srvros.intel-wake=trial","srvros.capture-failure=reboot"};
 unsigned seen=0,total=0;
 while(*p) {
  if(++total>2048)return false;
  if(*p==' '){p++;continue;}
  const char *start=p;unsigned n=0,bit=23;
  while(*p && *p!=' '){p++;if(++n>80 || ++total>2048)return false;}
  for(unsigned i=0;i<10;i++)if(equal(start,n,i==8 && (mode==5 || mode==6)?"srvros.intel-hda=lease-trial":i==8 && mode==4?"srvros.intel-hda=owner-trial":mode==3 && i==8?"srvros.intel-hda=read-only":names[i]))bit=i;
#if defined(SRVROS_INTEL_GT_HANDOFF_ONLY) && !defined(SRVROS_INTEL_GT_WAKE_ONLY)
  if(bootstrap && bit==8)return false;
  if(bootstrap && equal(start,n,"srvros.intel-wake=disabled"))bit=8;
#endif
  if(suffix_hex(start,n,"srvros.workspace-volume=",8))bit=10;
  if(suffix_hex(start,n,"srvros.desktop-release=",16))bit=11;
  if((mode==34 || mode==33 || mode==32 || mode==31 || mode==30 || mode==29 || mode==28 || mode==27 || mode==24 || mode==23 || mode==1 || mode==2 || mode==7 || mode==8 || mode==9 || mode==10 || mode==11 || mode==12 || mode==13 || mode==14 || mode==15 || (mode==16 || mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26))) && equal(start,n,"srvros.intel-engines=read-only"))bit=12;
  if((mode==4 || mode==5 || mode==6) && equal(start,n,"srvros.intel-hda-policy=cooperative-efi-v1"))bit=12;
  if((mode==34 || mode==33 || mode==32 || mode==31 || mode==30 || mode==29 || mode==28 || mode==27 || mode==24 || mode==23 || mode==7 || mode==8 || mode==9 || mode==11 || mode==12 || mode==13 || mode==14 || mode==15 || (mode==16 || mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26))) && equal(start,n,"srvros.intel-completion=read-only"))bit=13;
  if(mode==6 && equal(start,n,"srvros.intel-readers=read-only"))bit=13;
  if((mode==2 || mode==10 || mode==21) && equal(start,n,"srvros.intel-blitter=retire"))bit=13;
  if((mode==10 || mode==21) && equal(start,n,"srvros.intel-shutdown=qualify"))bit=14;
  if((mode==9 || mode==11) && equal(start,n,"srvros.intel-bcs-reset=blitter-only"))bit=14;
  if(mode==8 && equal(start,n,"srvros.intel-reset-ready=request-cancel"))bit=14;
  if(mode==11 && equal(start,n,"srvros.intel-shutdown=observe-disabled"))bit=15;
  if((mode==12 || mode==13 || mode==14 || mode==15 || (mode==16 || mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26))) && equal(start,n,"srvros.intel-takeover=preflight"))bit=14;
  if((mode==13 || mode==15 || (mode==16 || mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26))) && equal(start,n,"srvros.intel-engines-prepare=request-cancel"))bit=15;
  if(mode==14 && equal(start,n,"srvros.intel-requester=read-only"))bit=15;
  if((mode==15 || (mode==16 || mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26))) && equal(start,n,"srvros.intel-held-requester=read-only"))bit=16;
  if((mode==16 || mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26)) && equal(start,n,"srvros.intel-bcs-reset=held-blitter-only"))bit=17;
  if((mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26)) && equal(start,n,"srvros.intel-interval=read-only"))bit=18;
  if((mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26)) && equal(start,n,"srvros.intel-rehold=request-cancel"))bit=19;
  if((mode==19 || mode==20 || mode==22 || (mode==25 || mode==26)) && equal(start,n,"srvros.intel-joint=hda-claim"))bit=20;
  if(mode==20 && equal(start,n,"srvros.intel-gpu-requester=hold"))bit=21;
  if(mode==26 && equal(start,n,"srvros.intel-gpu-requester=hold"))bit=22;
  if(mode==22 && equal(start,n,"srvros.intel-admission=disabled-bcs-v1"))bit=21;
  if((mode==25 || mode==26) && equal(start,n,"srvros.intel-ring=reset-v1"))bit=21;
  if(mode==23 && equal(start,n,"srvros.intel-ring=handoff-v1"))bit=14;
#ifdef SRVROS_INTEL_DUAL_DRAIN
  if(mode==34 && equal(start,n,drain?"srvros.intel-ring=dual-drain-v1":"srvros.intel-ring=source-audit-v1"))bit=14;
#else
  if(mode==34 && equal(start,n,drain?"srvros.intel-ring=vtd-drain-v1":"srvros.intel-ring=source-audit-v1"))bit=14;
#endif
  if(mode==33 && equal(start,n,"srvros.intel-ring=source-engines-v1"))bit=14;
  if(mode==32 && equal(start,n,"srvros.intel-ring=source-requester-v1"))bit=14;
  if(mode==31 && equal(start,n,"srvros.intel-ring=startup-transfer-v1"))bit=14;
  if(mode==30 && equal(start,n,"srvros.intel-ring=startup-buffers-v1"))bit=14;
  if(mode==29 && equal(start,n,"srvros.intel-ring=startup-source-v1"))bit=14;
  if(mode==28 && equal(start,n,"srvros.intel-ring=nonzero-source-v1"))bit=14;
  if(mode==27 && equal(start,n,"srvros.intel-ring=nonzero-reset-v1"))bit=14;
  if(mode==24 && equal(start,n,bootstrap?
#if defined(SRVROS_INTEL_GT_RING_CHECK)
 "srvros.intel-ring=gt-bootstrap-ring-check-v1":
#elif defined(SRVROS_INTEL_GT_ENTRY_CHECK)
 "srvros.intel-ring=gt-bootstrap-entry-check-v1":
#elif defined(SRVROS_AIR71_WPULSE)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-wpulse-v1":
#elif defined(SRVROS_AIR71_HRESET)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hreset-v1":
#elif defined(SRVROS_AIR71_HWAKE)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hwake-v1":
#elif defined(SRVROS_AIR71_WIDGET)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-widget-v1":
#elif defined(SRVROS_AIR71_VENDOR)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-vendor-v1":
#elif defined(SRVROS_AIR71_TRANSFER)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-transfer-v1":
#elif defined(SRVROS_AIR71_D3IDLE)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3idle-v1":
#elif defined(SRVROS_AIR71_D3HOT)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3hot-v1":
#elif defined(SRVROS_AIR71_PREACK)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-preack-v1":
#elif defined(SRVROS_AIR71_CRST)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-crst-v1":
#elif defined(SRVROS_AIR71_RESTART)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-restart-v1":
#elif defined(SRVROS_AIR71_ROUTES)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-routes-v1":
#elif defined(SRVROS_AIR71_CODEC)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-codec-v1":
#elif defined(SRVROS_AIR71_BCS_IDLE)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-bcs-v1":
#elif defined(SRVROS_AIR71_PCH)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-pch-v1":
#elif defined(SRVROS_AIR71_C7S)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c7s-v1":
#elif defined(SRVROS_AIR71_DEPTH)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-depth-v1":
#elif defined(SRVROS_AIR71_VCS1_RTC)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-rtc-v1":
#elif defined(SRVROS_AIR71_RC6_IDLE)
 "srvros.intel-ring=gt-bootstrap-wake-check-rc6-idle-v1":
#elif defined(SRVROS_AIR71_JOINT_IDLE)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c3-v1":
#elif defined(SRVROS_AIR71_VCS1)
 "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-v1":
#elif defined(SRVROS_INTEL_GT_WAKE_ONLY)
 "srvros.intel-ring=gt-bootstrap-wake-check-v1":
#elif defined(SRVROS_INTEL_GT_HANDOFF_ONLY)
 "srvros.intel-ring=gt-bootstrap-handoff-v1":
#elif defined(SRVROS_INTEL_GT_DESKTOP)
 "srvros.intel-ring=gt-desktop-v3":
#elif defined(SRVROS_INTEL_GT_SCANOUT)
 "srvros.intel-ring=gt-bootstrap-scanout-v3":
#elif defined(SRVROS_INTEL_GT_EARLY)
 "srvros.intel-ring=gt-bootstrap-early-v1":
#elif defined(SRVROS_INTEL_GT_SEED_DMA)
 "srvros.intel-ring=gt-bootstrap-seed-v1":
#elif defined(SRVROS_INTEL_GT_PAGE)
 "srvros.intel-ring=gt-bootstrap-page-v1":
#elif defined(SRVROS_INTEL_GT_FLUSH)
 "srvros.intel-ring=gt-bootstrap-flush-v1":
#elif defined(SRVROS_INTEL_GT_AUX)
 "srvros.intel-ring=gt-bootstrap-aux-v1":
#elif defined(SRVROS_INTEL_GT_PRIMARY)
 "srvros.intel-ring=gt-bootstrap-primary-v1":
#elif defined(SRVROS_INTEL_GT_RANGE)
 "srvros.intel-ring=gt-bootstrap-range-v1":
#elif defined(SRVROS_INTEL_BCS_CONTEXT)
 "srvros.intel-ring=gt-bootstrap-context-v1":
#elif defined(SRVROS_INTEL_GT_ARENA)
 "srvros.intel-ring=gt-bootstrap-arena-v1":
#elif defined(SRVROS_INTEL_GT_MEMORY_PREPARE)
 "srvros.intel-ring=gt-bootstrap-memory-v1":
#elif defined(SRVROS_INTEL_GT_PRACTICAL)
 "srvros.intel-ring=gt-bootstrap-practical-v1":
#elif defined(SRVROS_INTEL_GT_SECONDS)
 "srvros.intel-ring=gt-bootstrap-seconds-v1":
#else
 "srvros.intel-ring=gt-bootstrap-v1":
#endif
 "srvros.intel-ring=entry-v1"))bit=14;
  if(mode==21 && equal(start,n,"srvros.intel-engines=read-only"))bit=12;
  if(mode==21 && equal(start,n,"srvros.intel-hda-bcs=joint-owner-v1"))bit=15;
#if defined(SRVROS_INTEL_GT_FLUSH) && !defined(SRVROS_INTEL_GT_EARLY)
  if(bootstrap && (equal(start,n,"srvros.intel-park=rc6-ggtt-v1") ||
                   equal(start,n,"srvros.intel-park=rc6-drain-v1")))bit=15;
#endif
#ifdef SRVROS_INTEL_GT_DESKTOP
  if(bootstrap && equal(start,n,"srvros.trackpad=gestures"))bit=16;
#endif
  if(bit==23 || (seen&(1u<<bit)))return false;
  seen|=1u<<bit;
 }
#ifdef SRVROS_INTEL_GT_DESKTOP
 /* Keep the desktop input requirement out of the diagnostic profiles. */
 if(bootstrap)return seen==(0x7fffu | (1u<<16));
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
 if(bootstrap)seen&=~(1u<<15);
#endif
 return seen==(mode==26?0x7fffffu:(mode==34 || mode==33 || mode==32 || mode==31 || mode==30 || mode==29 || mode==28 || mode==27 || mode==23 || mode==24)?0x7fffu:(mode==22 || (mode==25 || mode==26))?0x3fffffu:mode==21?0xffffu:mode==20?0x3fffffu:mode==19?0x1fffffu:mode==18?0xfffffu:mode==17?0x7ffffu:(mode==16 || mode==17 || mode==18 || mode==19 || mode==20)?0x3ffffu:mode==15?0x1ffffu:(mode==11 || mode==13 || mode==14 || mode==15 || (mode==16 || mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26)))?0xffffu:(mode==8 || mode==9 || mode==10 || mode==11 || mode==12 || mode==13 || mode==14 || mode==15 || (mode==16 || mode==17 || mode==18 || mode==19 || mode==20 || mode==22 || (mode==25 || mode==26)))?0x7fffu:(mode==2 || mode==6 || mode==7)?0x3fffu:(mode==1 || mode==4 || mode==5)?0x1fffu:0xfffu);
}
uint32_t intel_gt_boot_grants(const struct intel_gt_boot_facts *f) {
 if(!f || !f->compiled || !f->recipe || !f->loader || !f->efi64 || !f->profile || !f->serialized || !f->excluded || !f->prerequisites || !f->firmware_quiet || !f->requesters_quiet)return 0;
 return GT_ACCESS_REQUIRED;
}

bool intel_gt_boot_recipe(const char *p){return recipe(p,false);}
bool intel_gt_boot_engine_recipe(const char *p){return recipe(p,1);}

bool intel_gt_boot_blitter_recipe(const char *p){return recipe(p,2);}

bool intel_gt_boot_hda_recipe(const char *p){return recipe(p,3);}

bool intel_gt_boot_hda_owner_recipe(const char *p){return recipe(p,4);}

bool intel_gt_boot_hda_lease_recipe(const char *p){return recipe(p,5);}

bool intel_gt_boot_reader_recipe(const char *p){return recipe(p,6);}

bool intel_gt_boot_completion_recipe(const char *p){return recipe(p,7);}

bool intel_gt_boot_reset_ready_recipe(const char *p){return recipe(p,8);}

bool intel_gt_boot_bcs_reset_recipe(const char *p){return recipe(p,9);}

bool intel_gt_boot_shutdown_recipe(const char *p){return recipe(p,10);}

bool intel_gt_boot_bcs_shutdown_recipe(const char *p){return recipe(p,11);}

bool intel_gt_boot_takeover_recipe(const char *p){return recipe(p,12);}

bool intel_gt_boot_engine_prepare_recipe(const char *p){return recipe(p,13);}

bool intel_gt_boot_requester_recipe(const char *p){return recipe(p,14);}

bool intel_gt_boot_held_requester_recipe(const char *p){return recipe(p,15);}

bool intel_gt_boot_held_reset_recipe(const char *p){return recipe(p,16);}

bool intel_gt_boot_held_interval_recipe(const char *p){return recipe(p,17);}

bool intel_gt_boot_rehold_recipe(const char *p){return recipe(p,18);}

bool intel_gt_boot_joint_recipe(const char *p){return recipe(p,19);}

bool intel_gt_boot_gpu_hold_recipe(const char *p){return recipe(p,20);}

bool intel_gt_boot_hda_shutdown_recipe(const char *p){return recipe(p,21);}

bool intel_gt_boot_joint_admit_recipe(const char *p){return recipe(p,22);}

bool intel_gt_boot_ring_transition_recipe(const char *p){return recipe(p,23);}

bool intel_gt_boot_ring_entry_recipe(const char *p){return recipe(p,24);}

bool intel_gt_boot_ring_reset_recipe(const char *p){return recipe(p,25);}

bool intel_gt_boot_entry_requester_recipe(const char *p){return recipe(p,26);}

bool intel_gt_boot_nonzero_reset_recipe(const char *p){return recipe(p,27);}

bool intel_gt_boot_nonzero_source_recipe(const char *p){return recipe(p,28);}

bool intel_gt_boot_startup_source_recipe(const char *p){return recipe(p,29);}

bool intel_gt_boot_startup_buffers_recipe(const char *p){return recipe(p,30);}

bool intel_gt_boot_startup_transfer_recipe(const char *p){return recipe(p,31);}

bool intel_gt_boot_source_requester_recipe(const char *p){return recipe(p,32);}

bool intel_gt_boot_source_engines_recipe(const char *p){return recipe(p,33);}

bool intel_gt_boot_source_audit_recipe(const char *p){return recipe(p,34);}

bool intel_gt_boot_vtd_drain_recipe(const char *p){return recipe(p,35);}

#ifdef SRVROS_AIR_DESKTOP
/* Only the mounted Home session can request early graphics ownership in
 * this kernel. No capture, auto-return, partial service set or duplicates. */
static bool desktop_recipe(const char *p, bool home_idle) {
    static const char *const names[]={
        "srvros.storage=ram","srvros.desktop=session","srvros.trackpad=gestures",
        "srvros.laptop-services=brightness","srvros.audio=hda","srvros.sensors=cpu",
        "srvros.smc=read-only","srvros.usb-network=ecm","srvros.battery=on"
    };
    if (!p) return false;
    unsigned seen=0,total=0;
    while (*p) {
        if (++total>2048) return false;
        if (*p==' ') {p++;continue;}
        const char *start=p;
        unsigned n=0,bit=0;
        while (*p && *p!=' ') {p++;if (++n>80 || ++total>2048) return false;}
        for (unsigned i=0;i<sizeof(names)/sizeof(*names);i++)
            if (equal(start,n,names[i])) bit=1u<<i;
        if (suffix_hex(start,n,"srvros.workspace-volume=",8)) bit=1u<<9;
        if (suffix_hex(start,n,"srvros.desktop-release=",16)) bit=1u<<10;
#ifdef SRVROS_AIR71_WIFI_HOME
        if (bit==(1u<<9) && !equal(start,n,"srvros.workspace-volume=6ada85bb"))return false;
        if (equal(start,n,"srvros.smc=air71-range")) bit=1u<<13;
#elif defined(SRVROS_AIR71_HOME)
        if (equal(start,n,"srvros.smc=air71-keys") || equal(start,n,"srvros.smc=air71-range"))
            bit=1u<<13;
#endif
#ifdef SRVROS_AIR71_WIFI_HOME
#ifdef SRVROS_AIR71_SAVEDCHECK
        if (equal(start,n,"srvros.bcm4360=savedcheck")) bit=1u<<12;
#elif defined(SRVROS_AIR71_SAVED)
        if (equal(start,n,"srvros.bcm4360=saved")) bit=1u<<12;
#elif defined(SRVROS_AIR71_DAILY)
        if (equal(start,n,"srvros.bcm4360=daily")) bit=1u<<12;
#elif defined(SRVROS_AIR71_CONNECTED)
        if (equal(start,n,"srvros.bcm4360=connected")) bit=1u<<12;
#elif defined(SRVROS_AIR71_RECONNECT)
        if (equal(start,n,"srvros.bcm4360=reconnect")) bit=1u<<12;
#else
        if (equal(start,n,"srvros.bcm4360=wifi")) bit=1u<<12;
#endif
#elif defined(SRVROS_AIR71_GATEWAY)
        if (equal(start,n,"srvros.bcm4360=gateway")) bit=1u<<12;
#elif defined(SRVROS_AIR71_ENDURANCE)
        if (equal(start,n,"srvros.bcm4360=endurance")) bit=1u<<12;
#elif defined(SRVROS_AIR71_WORKER)
        if (equal(start,n,"srvros.bcm4360=worker")) bit=1u<<12;
#elif defined(SRVROS_AIR71_HTTP)
        if (equal(start,n,"srvros.bcm4360=http")) bit=1u<<12;
#elif defined(SRVROS_AIR71_DHCP)
        if (equal(start,n,"srvros.bcm4360=dhcp")) bit=1u<<12;
#elif defined(SRVROS_AIR71_WPA)
        if (equal(start,n,"srvros.bcm4360=wpa-proof")) bit=1u<<12;
#elif defined(SRVROS_AIR71_ASSOC)
        if (equal(start,n,"srvros.bcm4360=associate")) bit=1u<<12;
#elif defined(SRVROS_AIR71_PROBE)
        if (equal(start,n,"srvros.bcm4360=probe-once")) bit=1u<<12;
#elif defined(SRVROS_AIR71_HOLD)
        if (equal(start,n,"srvros.bcm4360=tx-hold")) bit=1u<<12;
#elif defined(SRVROS_AIR71_DISCOVER)
        if (equal(start,n,"srvros.bcm4360=discover")) bit=1u<<12;
#elif defined(SRVROS_AIR71_SUSTAIN)
        if (equal(start,n,"srvros.bcm4360=sustain")) bit=1u<<12;
#elif defined(SRVROS_AIR71_RECEIVE)
        if (equal(start,n,"srvros.bcm4360=receive")) bit=1u<<12;
#elif defined(SRVROS_AIR71_PREPARE)
        if (equal(start,n,"srvros.bcm4360=prepare")) bit=1u<<12;
#elif defined(SRVROS_AIR71_ATTACH)
        if (equal(start,n,"srvros.bcm4360=attach")) bit=1u<<12;
#elif defined(SRVROS_AIR_BCM4360)
#ifdef SRVROS_AIR72_RC6
        if (equal(start,n,"srvros.bcm4360=rc6")) bit=1u<<12;
#elif defined(SRVROS_AIR72_IDLE)
        if (equal(start,n,"srvros.bcm4360=idle")) bit=1u<<12;
#elif defined(SRVROS_AIR72_PARK)
        if (equal(start,n,"srvros.bcm4360=park")) bit=1u<<12;
#else
        if (equal(start,n,"srvros.bcm4360=attach") || equal(start,n,"srvros.bcm4360=prepare") ||
            equal(start,n,"srvros.bcm4360=receive") || equal(start,n,"srvros.bcm4360=tx-hold") ||
            equal(start,n,"srvros.bcm4360=probe-once") || equal(start,n,"srvros.bcm4360=associate") ||
            equal(start,n,"srvros.bcm4360=discharge") || equal(start,n,"srvros.bcm4360=power") || equal(start,n,"srvros.bcm4360=desktop") || equal(start,n,"srvros.bcm4360=check") ||
            equal(start,n,"srvros.bcm4360=wpa-proof") || equal(start,n,"srvros.bcm4360=home")) bit=1u<<12;
#endif
#endif
        if (equal(start,n,"srvros.usb-network=edimax5") || equal(start,n,"srvros.usb-network=edimax5-auto") ||
            equal(start,n,"srvros.usb-network=edimax5-replug") || equal(start,n,"srvros.usb-network=edimax5-surprise")) bit=1u<<11;
        if (!bit || (seen&bit)) return false;
        /* Edimax and the radio experiments share the Home display object.
         * The discharge measurement uses the regular desktop GPU policy. */
        if (home_idle && (bit==(1u<<11) || (bit==(1u<<12) &&
            !equal(start,n,"srvros.bcm4360=desktop") && !equal(start,n,"srvros.bcm4360=discharge"))))
            return false;
        seen|=bit;
    }
    unsigned base=7u|(1u<<9)|(1u<<10),services=31u<<3;
#ifdef SRVROS_AIR71_CONNECTED
    return seen==(base|(services&~(3u<<6))|(1u<<8)|(1u<<12)|(1u<<13));
#elif defined(SRVROS_AIR71_WIFI_HOME)
    return seen==(base|(services&~(3u<<6))|(1u<<12)|(1u<<13));
#elif defined(SRVROS_AIR_BCM4360) || defined(SRVROS_AIR71_ATTACH)
    return seen==(base|(services&~(1u<<7))|(1u<<12));
#else
#ifdef SRVROS_AIR71_HOME
    if (seen&(1u<<13)) return seen==(base|(services&~(1u<<6))|(1u<<8)|(1u<<13));
#endif
    if (seen&(1u<<11)) return seen==(base|(services&~(1u<<7))|(1u<<11));
    seen&=~(1u<<8);
    return seen==base || seen==(base|services);
#endif
}
bool intel_gt_boot_gt_bootstrap_recipe(const char *p) {return desktop_recipe(p,false);}
bool intel_gt_boot_home_idle(const char *p) {return desktop_recipe(p,true);}
#else
bool intel_gt_boot_gt_bootstrap_recipe(const char *p){return recipe(p,36);}
#endif
