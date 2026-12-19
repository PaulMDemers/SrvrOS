/* Execute the native read-only panel gate against two synthetic pages. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
static uint32_t pipe_page[1024],mock_page[1024];
#define CAPTURE_VA ((uintptr_t)mock_page)
#define WAKE_VA ((uintptr_t)pipe_page-40960)
#define BOOT_SMI_START 0
#define INTEL_BOOT_OBSERVER 1
static unsigned mode,maps,reports;
#ifdef SRVROS_AIR71_HRESET
static unsigned marker_calls,fault;
#ifdef SRVROS_AIR71_WPULSE
static unsigned wp_stores,route_reads;
static bool dark;
#endif
#endif
static bool mapped;
static uint64_t time_us;
struct pci_device {unsigned bus,device,function;} gpu={0,2,0};
struct wake_adapter {bool mapped[15];} wake;
struct adapter {uint64_t cr3,physical[1];bool owned[1];const struct pci_device *gpu;};
struct x86_cache_snapshot {struct {unsigned physical_bits;} cpu;};
struct package_pci_snapshot {unsigned state,id,class_code,flags,pm,command;};
static struct pci_device audio={0,3,0};
static struct {struct wake_adapter *wake;struct {struct pci_device *device;} h;} joint={&wake,{&audio}};
static struct {unsigned plane,seed_smi;} air_boot={0x98000400,0};
static struct {bool complete,uncertain,owed,mapped;} pch={true,false,false,false};
static struct {struct {unsigned well_after[4];} sample[2];uint64_t mmio_base;} result;
static unsigned wake_pages[15]={[10]=0x70000};
static bool pch_exclusive(void){return mode!=1;}
static bool wake_mappings_bound(struct wake_adapter *a){return a==&wake && mode!=2;}
bool intel_early_clients_ready(void){return mode!=3;}
static bool hda_irq_off(void){return true;}
static bool vmm_diagnostic_sole_kernel_root(uint64_t root){return root==1;}
static bool display_access_allowed(void){return true;}
static bool display_present_handoff_idle(void){return true;}
static bool intel_vcs1_rolled_back(void){return mode!=4;}
static bool intel_vcs1_rtc_complete(void){return true;}
static bool joint_terminal(void){return mode==5;}
static bool air71_wake_recipe(void){return true;}
static bool intel_boot_check(unsigned n,const struct pci_device *d){return n==1 && d==&gpu;}
static unsigned bootstrap_smi_count(unsigned n){return n+(mode==6 && maps==2);}
#define config_read 0
static void package_pci_read(struct package_pci_snapshot *s,int c,void *p){
    assert(!c && p==&gpu);*s=(struct package_pci_snapshot){1,0x16268086,0x030000,1,mode==7?3:0,7};
}
#ifdef SRVROS_AIR71_TRANSFER
#include <srvros/intel_display_hda.h>
static unsigned hda_pci=6;
#endif
static uint32_t pci_read_config32(const struct pci_device *p,unsigned off){
#ifdef SRVROS_AIR71_HRESET
    if(p==&audio){
        assert(off==4 || off==16 || off==20);
        static unsigned boundaries;
        if(off==4)boundaries++;
        if(fault==105 && boundaries==1 && off==16)return 0;
        if(fault==106 && boundaries==2 && off==20)return 1;
        return off==4?hda_pci:off==16?(INTEL_HDA_BASE|4):0;
    }
#endif
    assert(p==&gpu);return off==16?0xc0000004:off==20?0:0x011a106b;
}
static bool package_graphics_bar(unsigned lo,unsigned hi,unsigned cmd,uint64_t *base){
    *base=lo&~15u;return !hi && cmd==7;
}
static bool backing_range_reserved(uint64_t pa,unsigned size){return pa>=0xc0000000 && size==4096;}
static bool intel_cache_probe_edp_uc_page(uint64_t pa,unsigned off,uint64_t base){
#ifdef SRVROS_AIR71_WPULSE
    if(off==0x70000 || off==0x71000 || off==0x72000 || off==0x60000 ||
       off==0x6f000 || off==0x7f000)return pa==base+off;
#endif
    return mode!=8 && pa==base+off && (off==0x45000 || off==0x64000 || off==0x44000 || off==0x41000 || off==0x65000);
}
static bool intel_cache_probe_context(struct x86_cache_snapshot *s){s->cpu.physical_bits=39;return true;}
static bool vmm_virt_to_phys(uint64_t va,uint64_t *p){assert(va==CAPTURE_VA && p);return mapped;}
static bool map_page(struct adapter *a,unsigned i,uint64_t pa){
    assert(a->gpu==&gpu && !i && !mapped);mapped=true;maps++;
    memset(mock_page,0,sizeof mock_page);
#ifdef SRVROS_AIR71_WPULSE
    assert(!dark);
    if(pa>=0xc0060000 && pa!=0xc0064000 && pa!=0xc0065000){
        maps--;
        route_reads++;
        if(pa==0xc0070000){
            mock_page[2]=0x40000000;
            mock_page[0x180/4]=0x98000400;
            mock_page[0x188/4]=0x1600;
            mock_page[16]=route_reads==1 || fault==108?800:802;
        }else if(pa==0xc0071000 || pa==0xc0072000){
            mock_page[2]=fault==107?0xc0000000:0x40000000;
        }else if(pa==0xc0060000){
            mock_page[256]=0x30000;
            mock_page[7]=0x055502ff;
        }else if(pa==0xc006f000){
            mock_page[256]=(fault==109 && wp_stores)?0:0x82200000;
            mock_page[0]=0x05db0555;
            mock_page[3]=0x031f02ff;
        }else{
            assert(pa==0xc007f000);
            mock_page[2]=fault==110?0:0xc0000000;
        }
        return true;
    }
#endif
    if(mode==9)return false;
    if(maps%6==2){
        mock_page[0]=1u<<31;
        assert(pa==0xc0064000);
        mock_page[0x800/4]=mode==10?UINT32_MAX:0;
        mock_page[0x840/4]=0x20000000;
    }else if(maps%6==3){
        assert(pa==0xc0041000);mock_page[0]=mode==18?UINT32_MAX:1u<<31;
    }else if(maps%6==4){
        assert(pa==0xc0065000);mock_page[0xc0/4]=mode==19?UINT32_MAX:0;
    }else if(maps%6==5){
        assert(pa==0xc0044000);
        mock_page[0x414/4]=mock_page[0x424/4]=UINT32_MAX;
        if(mode==20)mock_page[0x428/4]=UINT32_MAX;
    }else{
        assert(pa==0xc0045000);
        for(unsigned n=0;n<4;n++)mock_page[256+n]=result.sample[1].well_after[n];
        mock_page[0x100/4]=0x00120304;
        mock_page[0x104/4]=mode==16?UINT32_MAX:0;
        mock_page[0x200/4]=0x20000;
        mock_page[0x120/4]=12;
        mock_page[0x124/4]=13;
        mock_page[0x128/4]=14;
        mock_page[0x260/4]=mode==17 && maps==6?0:1;
        if(mode==11)mock_page[256]=0;
        mock_page[0x108/4]=mode==12 && maps==6?0:0x80000000;
    }
#ifdef SRVROS_AIR71_TRANSFER
    if(pa==0xc0045000){
        for(unsigned i=0x100;i<=0x128;i+=4)mock_page[i/4]=0;
        mock_page[0x260/4]=0;
        mock_page[0x100/4]=mock_page[0x104/4]=mock_page[0x200/4]=7895096;
    }else if(pa==0xc0064000){
        mock_page[0]=2147483665u;mock_page[0x400/4]=128;mock_page[0x840/4]=0;
    }else if(pa==0xc0041000)mock_page[0]=2147494144u;
#ifdef SRVROS_AIR71_HRESET
    /* At the six H04 read entries, independently inject a rejected read
     * or one unexpected value, including the eDP register at offset 0. */
    if(marker_calls>=8 && marker_calls<=18 && !(marker_calls&1)){
        unsigned n=(marker_calls-8)/2;
        static const unsigned off[]={0x100,0,0,0xc0,0x410,0x104};
        if(fault==67+n)mock_page[off[n]/4]^=1;
        if(fault==73+n)mock_page[off[n]/4]=UINT32_MAX;
    }
#endif
    if(mode==22 && maps==11)mock_page[0x418/4]=1;
    if(mode==23 && maps==17)mock_page[0x41c/4]=1;
    if((mode==24 && maps==29) || (mode==30 && maps==47))mock_page[0x424/4]=0;
#endif
    return true;
}
#ifdef SRVROS_AIR71_TRANSFER
#define VMM_PAGE_NO_EXECUTE 1
#define VMM_PAGE_CACHE_DISABLE 2
#define VMM_PAGE_WRITABLE 4
struct display_access_token {unsigned epoch;};
static bool held,writable;
static unsigned grants;
static bool display_access_acquire(uint64_t owner,struct display_access_token *t){
    assert(owner && !held);if(mode==25)return false;t->epoch=1;return held=true;
}
static bool display_access_held(struct display_access_token *t){return held && t->epoch;}
static bool display_access_release(struct display_access_token *t,bool clean){
    assert(clean && held && t->epoch && !mapped);held=false;return true;
}
#ifdef TEST_AIR71_VENDOR
#include <stdlib.h>
static bool vendor_map(uint64_t root,uint64_t va,uint64_t pa,unsigned flags);
#endif
static bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,unsigned flags){
#ifdef TEST_AIR71_VENDOR
    if(va!=CAPTURE_VA)return vendor_map(root,va,pa,flags);
#endif
#ifdef SRVROS_AIR71_WPULSE
    if(grants==2 && route_reads==6){
        assert(held && !mapped && flags==7 && root==1 && pa==0xc0045000 && va==CAPTURE_VA);
        if(fault==111)return false;
        mock_page[256]=0xc0000000;
        mock_page[257]=mock_page[258]=mock_page[259]=0x40000000;
        writable=mapped=true;
        return true;
    }
#endif
    assert(root==1 && va==CAPTURE_VA && pa==0xc0045000 && flags==7 && held && !mapped && maps==18+18*grants);
    grants++;
    if(mode==26)return false;
    writable=mapped=true;
    return true;
}
static bool early_returned=true, muted;
static unsigned painted,clears;
struct console_stats {unsigned long cells_painted,scrolls;};
static struct response {void *framebuffers[1];} fb;
static struct {struct response *response;} framebuffer_request={&fb};
static bool intel_observation_clean(void){return true;}
static bool intel_gt_wake_retained(void){return false;}
static bool intel_display_hda_owner_retained(void){return false;}
static void console_init_scaled(void *screen,unsigned scale){
    assert(!screen && scale==2 && !held && !clears);clears++;
}
static void console_get_size(uint64_t *cols,uint64_t *rows){*cols=85;*rows=24;}
static void console_get_stats(struct console_stats *v){v->cells_painted=painted;v->scrolls=0;}
static void console_set_framebuffer_muted(bool value){assert(!held);muted=value;}
static void console_flush(void){assert(!held && !muted);}
static void console_write(const char *s){
    assert(s && !held && !mapped);
    if(!muted && mode!=28 && !(mode==29 && grants==1))painted++;
}
#endif
#ifdef SRVROS_AIR71_TRANSFER
#include <srvros/intel_hda_owner.h>
static uint32_t hda_page[1024];
static volatile uintptr_t hda_address=(uintptr_t)hda_page;
#define HDA_VA hda_address
static bool trial_mapping_fault,hda_live;
static unsigned captures;
static bool hda_write;
#ifdef TEST_AIR71_VENDOR
#ifndef SRVROS_AIR71_HRESET
static unsigned fault;
#endif
static unsigned pci_stores,acks,gets;
static bool vendor_map(uint64_t root,uint64_t va,uint64_t pa,unsigned flags){
    assert(held && !mapped && !hda_live && hda_pci==2 && root==1 &&
           pa==INTEL_HDA_BASE && va==HDA_VA && flags==7 && captures==6);
#ifdef SRVROS_AIR71_HRESET
    if(marker_calls==22 && fault==79)return false;
    if(marker_calls==22 && fault==80)hda_page[26]=0;
#endif
    if(fault==3)return false;
    if(fault==4)hda_page[3]=0;
    return hda_write=hda_live=true;
}
static void pci_write_config16(const struct pci_device *dev,unsigned off,unsigned command){
    assert(held && !mapped && !hda_live && dev==&audio && off==4 && pci_stores<2);
    assert(command==(pci_stores?6u:2u));
    pci_stores++;
    if(fault!=2)hda_pci=command;
}
#ifdef SRVROS_AIR71_HWAKE
static unsigned tag,sdin_writes,polls;
#ifdef SRVROS_AIR71_HRESET
static unsigned edge_count;
static uint32_t strip[32*1408];
static unsigned pair_calls;
static void mock_pair_gap(void){
    assert(hda_pci==2 && hda_page[26]==2 && held && !mapped && hda_live && hda_write);
    pair_calls++;
    /* First shared reply, second pair. No acknowledgement on drift. */
    if(pair_calls==4){
        if(fault==95)hda_page[25]^=1;
        if(fault==96)hda_page[24]^=1;
        if(fault==97)hda_page[26]=1;
        if(fault==98)hda_page[3]=0;
        if(fault==99)trial_mapping_fault=true;
        if(fault==100)time_us+=75000;
        if(fault==101)air_boot.seed_smi++;
        if(fault==102)hda_pci=6;
    }
    if(pair_calls==3 && fault==103)hda_pci=6;
    if(pair_calls==55 && fault==104)hda_pci=6; /* last reply, standalone close */
    if(pair_calls!=2)return; /* first GET carried forward, before ACK */
    if(fault==86)hda_page[25]^=1;
    if(fault==87)hda_page[24]^=1;
    if(fault==88)hda_page[26]=1;
    if(fault==89)hda_page[3]=0;
    if(fault==90)trial_mapping_fault=true;
    if(fault==91)time_us+=100000;
    if(fault==92)time_us+=22000;
    if(fault==93)air_boot.seed_smi++;
    if(fault==94)hda_pci=6;
}
static volatile uint32_t *mock_hdmi_pixels(void){
    assert(held && muted && !mapped && edge_count!=1);
    marker_calls++;
    if((fault==43 && marker_calls==1) || (fault==44 && marker_calls==26) ||
       (fault==45 && marker_calls==27) ||
       (fault>=46 && fault<=66 && marker_calls==fault-41))return NULL;
    if(fault==81 && marker_calls==23)time_us+=45000;
    if(fault==82 && marker_calls==25)time_us+=45000;
    if(fault==83 && marker_calls==5)hda_page[26]=0;
    return strip;
}
#ifdef SRVROS_AIR71_WPULSE
static void mock_wp_write(void *ctx,unsigned i,uint32_t value){
    static const unsigned reg[]={1,0,1,1,0,1};
    static const unsigned req[]={1,0,0,1,1,0};
    assert(ctx && held && writable && mapped && !hda_live && hda_pci==2 &&
           edge_count==1 && !hda_page[2] && !hda_page[3] && !hda_page[26]);
    assert(wp_stores<6 && i==reg[wp_stores] && (value>>31)==req[wp_stores]);
    wp_stores++;
    mock_page[256+i]=value&0x80000000;
    if(fault==118 && wp_stores==4){
        mock_page[257]=0;
        return;
    }
    dark=wp_stores==3 && fault!=112;
    for(unsigned n=256;n<260;n++)
        mock_page[n]=(mock_page[n]&0x80000000)|(dark?0:0x40000000);
    if(fault==113 && dark)mock_page[259]=0x40000000;
    if(fault==114 && wp_stores==4)mock_page[259]=0;
}
static uint64_t mock_wp_counter(unsigned index){
    assert(dark && !hda_live && wp_stores==3);
    static unsigned reads;
    reads++;
    if(index==0x10)return time_us*1600;
    assert(index==0x60d || index==0x3f8);
    if(index==0x3f8 && reads==4)return fault==115?9999999:123;
    return 0;
}
#endif
static void mock_hdmi_edge(unsigned up){
    assert(up==edge_count && up<=1 && held && hda_write && hda_live && !mapped &&
           hda_pci==2 && hda_page[2]==1-up && !hda_page[3] && sdin_writes==1 &&
           !tag && gets==61 && acks==61);
    edge_count++;
    if((fault==25 && !up) || (fault==26 && up))return;
    hda_page[2]=up;
    hda_page[24]=fault==27?0x8f8100:0;
    hda_page[26]=0;
    if(!up){
        if(fault==28)hda_page[3]=0x10000;
        return;
    }
    hda_page[3]=fault==29?0:fault==30?0x20000:0x10000;
    if(fault==31)hda_page[26]=2;
    if(fault==32)hda_page[0x4c/4]|=2;
    if(fault==33)hda_page[3]|=1;
    if(fault==34)hda_page[25]=1;
    if(fault==35)hda_page[24]=0x878100;
}
#endif
static void mock_sdin_ack(void){
    assert(held && !mapped && hda_live && hda_write && hda_pci==2 && hda_page[3]==0x10000);
    assert(!sdin_writes && !tag && gets==61 && acks==61 && hda_page[26]==2 &&
           hda_page[24]==0x8f8100 && !hda_page[25]);
    sdin_writes++;
    if(fault==22)hda_page[3]=0x20000;
    else if(fault!=19 && fault!=20)hda_page[3]=0;
}
static unsigned widget_reply(unsigned cmd){
    /* Independent fixture from release 9b70ddb8eee5c51b. */
    static const unsigned baseline[][2]={
        {0xf0000,0x80862808},
        {0xf0002,0x100000},
        {0xf0004,0x10001},
        {0x1f0005,0x1},
        {0x1f0004,0x20002},
        {0x2f0009,0x6611},
        {0x3f0009,0x40778d},
        {0x1f2000,0x80860101},
        {0x1f000f,0xc0000009},
        {0x1f0500,0x233},
        {0x2f000f,0x80000009},
        {0x2f0500,0x33},
        {0x2f0600,0x0},
        {0x2a0000,0x31},
        {0x2f0d00,0x800001},
        {0x3f000f,0x80000009},
        {0x3f0500,0x33},
        {0x3f0800,0x0},
        {0x3f000c,0x9000094},
        {0x3f1c00,0x18560010},
        {0x3f0700,0x40},
        {0x3f0900,0x0},
        {0x3ba000,0x0},
        {0x3b8000,0x80},
        {0x3f000e,0x1},
        {0x3f0200,0x2},
        {0x3f0100,0x0},
    };
#ifdef SRVROS_AIR71_HRESET
    if(gets>=62){
        assert(edge_count==2 && gets<=117 && (cmd&0x80000));
        if(gets==62 || gets==117){
            assert(cmd==0x8f8100);
            return (fault==36 && gets==62) || (fault==37 && gets==117);
        }
        unsigned i=(gets-63)%27;
        assert(cmd==baseline[i][0]);
        if((fault==38 && gets==83) || (fault==39 && gets==110))return 0;
        if(fault==40 && gets==64)hda_page[3]=0;
        return baseline[i][1];
    }
#endif
    if(cmd==0x8f8100)return 0;
    if(gets==30 || gets==32){
        assert(cmd==(gets==30?0x37083eu:0x370800u) && !sdin_writes);
        if(fault!=13)tag=cmd&63;
        return 0;
    }
    if(gets>=29 && gets<=33){
        assert(cmd==0x3f0800);
        if((fault==14 && gets==31) || (fault==15 && gets==33))return 1;
        return tag;
    }
    unsigned i=gets<29?gets-2:gets-34;
    assert(i<27 && cmd==baseline[i][0]);
    if(cmd==0x3f0700 && (fault==12 || (fault==23 && gets>33)))return 0;
    return baseline[i][1];
}
#elif defined(SRVROS_AIR71_WIDGET)
static unsigned widget_reply(unsigned cmd){
    unsigned node=cmd>>20, op=cmd&0xfffff;
    assert((node<=3 || node==8) && (op&0x80000));
    if(node==0){
        if(op==0xf0000)return fault==12?0x10134208:0x80862808;
        if(op==0xf0002)return 0x100000;
        assert(op==0xf0004);return 0x10001;
    }
    if(node==8){assert(op==0xf8100);return fault==13?1:0;}
    if(op==0xf0005)return 1;
    if(op==0xf0004)return fault==19?0x20007:0x20002;
    unsigned pin=fault==14?2:3;
    if(op==0xf0009){
        assert(node==2 || node==3);
        if(fault==20)return 0x6611;
        if(fault==21 && node==3)return 0x40758d;
        if(fault==22 && node==3 && gets>30)return 0x40770d;
        if(fault==23)return node==pin?0x400200:0x200;
        if(fault==24 && node==3)return 0xf00000;
        return node==pin?0x40778d:0x6611;
    }
    if(node>1){
        if(op==0xf0600 || op==0xa0000 || op==0xf0d00)assert(node!=pin);
        else if(op!=0xf0500 && op!=0xf000f)assert(node==pin);
        if(fault==23)assert(op==0xf0600 || op==0xa0000 || op==0xf0d00 ||
                            op==0xf000c || op==0xf1c00 || op==0xf0700);
    }
    switch(op){
    case 0xf2000:return 0x80860101;
    case 0xf000f:return 9;
    case 0xf0500:return fault==15 && gets>28?0x33:0;
    case 0xf000c:return fault==23?0x10:0xb000094;
    case 0xf1c00:return 0x18560010;
    case 0xf0800:return node==pin?0x83:0;
    case 0xf000e:return 1;
    case 0xf0200:return 5-pin;
    case 0xf0100:case 0xf0700:case 0xf0900:case 0xf0600:case 0xf0d00:
    case 0xa0000:case 0xba000:case 0xb8000:return 0;
    default:assert(false);return 0;
    }
}
#endif
static void mock_vendor_status(uint16_t value){
    assert(held && hda_live && hda_write && hda_pci==2 && hda_page[3]==0x10000);
#ifdef SRVROS_AIR71_WIDGET
    if(value==2){
        assert(acks+(gets>=62)==gets && hda_page[26]==2);
        if(!gets)assert(hda_page[24]==0x878100 && !hda_page[25]);
        acks++;
        if(fault!=5)hda_page[26]=0;
        if(fault==6)hda_page[0x4c/4]|=2;
    }else{
        assert(value==1 && acks+(gets>=61)==gets+1 && !hda_page[26]);
        gets++;
        hda_page[26]=fault==7 || (fault==16 && gets==20)?1:fault==8?3:2;
        hda_page[25]=fault==9?UINT32_MAX:widget_reply(hda_page[24]);
        if(fault==17 && gets==10)hda_page[3]=0;
    }
#else
    if(value==2){
        assert(!acks && !gets && hda_page[24]==0x878100 && !hda_page[25] && hda_page[26]==2);
        acks++;
        if(fault!=5)hda_page[26]=0;
        if(fault==6)hda_page[0x4c/4]|=2;
    }else{
        assert(value==1 && acks==1 && !gets && hda_page[24]==0x8f8100 && !hda_page[26]);
        gets++;
        hda_page[26]=fault==7?1:fault==8?3:2;
        hda_page[25]=fault==9?UINT32_MAX:0x83;
    }
#endif
}
#endif
struct hda_adapter {
    struct {struct {struct adapter common;} a;struct display_access_token token;} gt;
    const struct pci_device *device;
    struct intel_hda_endpoint initial;
    bool mapped,uncertain;
};
static bool hda_endpoint(void *ctx,struct intel_hda_endpoint *e){
    struct hda_adapter *h=ctx;
    assert(h->device==&audio && h->gt.a.common.gpu==&gpu && held && !mapped);
    *e=(struct intel_hda_endpoint){0x160c8086,0x04030009,0x011a106b,mode==31?2:hda_pci,1,0,1,INTEL_HDA_BASE|4,0,true};
    return true;
}
static bool hda_guard(void *ctx){return ctx && held && (!mapped
#ifdef SRVROS_AIR71_WPULSE
    || (writable && !hda_live && edge_count==1 && hda_pci==2)
#endif
    ) && mode!=32 &&
    ((struct hda_adapter *)ctx)->initial.command==hda_pci;}
static bool hda_basic(void *ctx){return hda_guard(ctx) && hda_live;}
static bool hda_map(void *ctx){
    assert(!hda_live && hda_guard(ctx));captures++;
#ifdef TEST_AIR71_VENDOR
    if(captures>1){
        if(fault==10 && captures==7)hda_page[25]^=1;
        if(fault==11 && captures==8)hda_page[3]^=0x10000;
        return ((struct hda_adapter *)ctx)->mapped=hda_live=true;
    }
#endif
    memset(hda_page,0,sizeof hda_page);
    hda_page[0]=0x3001;
    hda_page[2]=1;
    hda_page[0x60/4]=0xf0002;
    hda_page[0x64/4]=mode==39?UINT32_MAX:0x100000;
    hda_page[0x68/4]=mode==37?3:mode==38?0:2;
    if(mode==40)hda_page[0x4c/4]=2;
    if(mode==41)hda_page[0x5c/4]=2;
    if(mode==42)hda_page[0x70/4]=1;
    for(unsigned i=0;i<3;i++)hda_page[32+i*8]=0x40000;
    if(mode==43)hda_page[48]|=2;
    if(mode==44 && captures==3)hda_page[0x60/4]=0xf0000;
    hda_page[3]=(mode==33 && captures==3)?1:0x10000;
    hda_page[9]=mode==34?UINT32_MAX:0;
#ifdef TEST_AIR71_VENDOR
    hda_page[24]=fault==1?0x878101:0x878100;
    hda_page[25]=0;
    hda_page[0x4c/4]=hda_page[0x5c/4]=66u<<16;
#endif
    return ((struct hda_adapter *)ctx)->mapped=hda_live=true;
}
static bool hda_unmap(void *ctx){
#ifdef SRVROS_AIR71_HRESET
    if(fault==84 && marker_calls==6)return false;
#endif
    assert(hda_basic(ctx));if(mode==35)return false;
    hda_write=false;
    ((struct hda_adapter *)ctx)->mapped=hda_live=false;return true;
}
static bool hda_read(void *ctx,unsigned off,unsigned width,uint32_t *out){
    assert(hda_basic(ctx) && intel_hda_read_allowed(off,width));
    if(mode==45 && off==8)hda_page[0x64/4]^=1;
    if(mode==46 && off==0xdc)hda_page[0x68/4]=0;
    if(mode==36 && off==8)hda_page[3]^=1;
    *out=!off?0x3001:off==8?1:off>=0x80 && off%32==2?4:0;
    return true;
}
static bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *old){
    assert(root==1 && va==HDA_VA && old);
#ifdef SRVROS_AIR71_HRESET
    if(fault==85 && marker_calls==7)return true;
#endif
    return hda_live;
}
static uint64_t now(void *ctx){assert(ctx);return ++time_us;}
#endif
static bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool write){
#ifdef SRVROS_AIR71_TRANSFER
    if(va==HDA_VA){assert(root==1 && pa==INTEL_HDA_BASE && bits==39 && write==hda_write && hda_live);return true;}
    if(write){assert(writable && held && mapped && pa==0xc0045000);return mode!=27;}
#endif
    assert(root==1 && va==CAPTURE_VA && pa && bits==39 && !write);return mode!=13;
}
static bool unmap_page(struct adapter *a,unsigned i){
    assert(a && !i && mapped);if(mode==14 || (mode==21 && maps==11))return false;
#ifdef SRVROS_AIR71_TRANSFER
    if(writable){
#ifdef SRVROS_AIR71_WPULSE
        if(fault!=114 || !wp_stores)
#endif
        assert(mock_page[256]==0xc0000000 && mock_page[257]==0x40000000);
        writable=false;
    }
#endif
    mapped=false;return true;
}
static unsigned pci_device_count(void){return 26;}
static const struct pci_device *pci_device_at(unsigned i){return i==2?&gpu:NULL;}
static uint64_t vmm_current_address_space(void){return 1;}
static uint64_t timer_monotonic_us(void){
#ifdef SRVROS_AIR71_WIDGET
    static unsigned ticks;
    if(fault==18 && gets==10 && ++ticks==2)time_us+=76000;
#endif
    return ++time_us;
}
static bool timer_delay_us(unsigned us){
#ifdef SRVROS_AIR71_HWAKE
#ifdef SRVROS_AIR71_HRESET
#ifdef SRVROS_AIR71_WPULSE
    if(us==500 && fault==116)return false;
    if(us==500 && fault==117)time_us+=1000;
#endif
    if((fault==41 && us==1100) || (fault==42 && us==2000 && edge_count==2))time_us+=10000;
#endif
    if(sdin_writes && us==25 && ++polls==4){
        if(fault==20)hda_page[3]=0;
        if(fault==21)hda_page[3]=0x10000;
        if(fault==24)time_us+=10000;
    }
#endif
    time_us+=us;return mode!=15;
}
static void console_printf(const char *fmt,...){
    reports++;if(mode)return;
    va_list args;va_start(args,fmt);
    for(;*fmt;fmt++){if(*fmt=='%'){fmt++;assert(*fmt=='u');printf("%lu",va_arg(args,uint64_t));}else putchar(*fmt);}
    va_end(args);
}
#ifdef SRVROS_AIR71_TRANSFER
#include "../kernel/src/drivers/air71_marker.inc"
#endif
#include "../kernel/src/drivers/air71_display_power.inc"
#ifdef TEST_AIR71_VENDOR
int main(int argc,char **argv){
    assert(argc==2);fault=atoi(argv[1]);
#else
int main(void){
#endif
    wake.mapped[10]=true;pipe_page[0x180/4]=air_boot.plane;
    result.mmio_base=0xc0000000;
    for(unsigned i=0;i<4;i++)result.sample[1].well_after[i]=i?0x40000000:0xc0000000;
#ifdef TEST_AIR71_VENDOR
    bool pass=true;
    bool safe=air71_display_power(&pass);
#ifdef SRVROS_AIR71_HWAKE
#ifdef SRVROS_AIR71_HRESET
    /* Last fully painted entry survives terminal containment. */
    if(hm_step){
        assert(hm_previous[0]=='H' && hm_previous[1]=='0'+(int)hm_step/10 &&
               hm_previous[2]=='0'+(int)hm_step%10);
        for(unsigned y=0;y<HM_ROWS;y++)for(unsigned x=0;x<HM_STRIDE;x++){
            unsigned color=0;
            if(x<18*HM_COLS && y<24){
                unsigned glyph=hm_previous[x/18]-SRV_FONT_FIRST;
                bool ink=y<21 && (srv_font5x7[glyph][y/3] & (32u>>(x%18/3)));
                color=ink?0xffffff:0x15325a;
            }
            assert(strip[y*HM_STRIDE+x]==color);
        }
    }
    assert(hr_budget(44999,30000) && !hr_budget(45000,8000) && !hr_budget(44999,30001));
#ifdef SRVROS_AIR71_WPULSE
    if(fault>=107){
        assert(!pass && !safe && held && hda_pci==2 && pci_stores==1);
        if(fault==107 || fault==110)assert(!edge_count && !wp_stores);
        else if(fault==111)assert(edge_count==1 && !wp_stores);
        else if(fault==108 || fault==109)assert(edge_count==2 && wp_stores==6);
        else if(fault==118)assert(edge_count==1 && wp_stores==5 && wp.restored && !dark);
        else if(fault==114)assert(edge_count==1 && wp_stores==4);
        else assert(edge_count==1 && wp_stores==6 && wp.restored && !dark);
        return 0;
    }
    if(pass)assert(wp_stores==6 && wp.off && wp.on && wp.restored && !dark &&
                   wp.routes==2 && route_reads==12 && wp.c3==123);
#endif
    if(fault>=95){
        assert(!safe && !pass && held && !edge_count && !sdin_writes && pci_stores==1);
        assert(gets==(fault==104?28u:2u) && acks==gets && !tag);
        return 0;
    }
    if(fault>=86){
        assert(!pass && !edge_count);
        if(fault==92){
            assert(safe && !held && pci_stores==2 && hda_pci==6 && !hda_live &&
                   !tag && sdin_writes==1 && gets==61 && acks==61 && !hp.admit);
            assert(h04.gate<45000 && h04.gate+hp.estimate>=75000);
        }else{
            assert(!safe && held && !sdin_writes && gets==1 && acks==1 && pci_stores==1);
        }
        return 0;
    }
    if(fault>=46){
        static const unsigned stop[]={18,19,20,21,1,2,3};
        unsigned n=fault<=66?fault-46:fault<=72?5+2*(fault-67):
                   fault<=78?4+2*(fault-73):stop[fault-79];
        assert(!pass && !safe && held && !edge_count && pci_stores==1 &&
               hda_pci==2 && sdin_writes==1 && hm_step==4 && h04.count==n);
        if(n){
            assert(hm_previous[3]=='A'+(int)n-1 && !memcmp(hm_previous+26,"us",2));
            assert(strtoul(hm_previous+21,NULL,10)==h04.at[n-1]);
        }
        if(fault==68)assert(!memcmp(hm_previous+29,"000 80000010",12));
        if(fault==81)assert(h04.at[19]>=45000);
        if(fault==82)assert(h04.gate>=45000);
        return 0;
    }
    if(fault>=43){
        assert(!pass && hm_step==(fault==43?0u:fault==44?4u:5u));
        assert(pci_stores==(fault==43?0u:1u) && edge_count==(fault==45?2u:0u));
        assert(safe==(fault==43) && held==!safe);
        return 0;
    }
    assert(pass==(!fault || fault==20 || fault==27));
    if(pass){
        assert(hp.points==5 && hp.paired==226 && hp.joined==104 && pair_calls==226 && hp.guards>0);
        assert(hp.admit>=h04.gate && hp.admit+hp.estimate<75000 &&
               hp.recovered<75000 && hp.returned<100000);
        for(unsigned n=0;n<5;n++){
            assert(hm_previous[41+7*n]=="PATBW"[n]);
            assert(strtoul(hm_previous+42+7*n,NULL,10)==hp.cut[n]-(n?hp.cut[n-1]:0));
        }
    }
    if(pass)assert(hm_step==13 && marker_calls==34 && h04.count==21 && h04.gate<45000);
    if(fault==25 || fault==26 || fault==28 || fault==30 || fault==33 || fault==41)
        assert(hm_step==5);
    if(fault==29 || fault==31 || fault==42)assert(hm_step==6);
    if(fault==32 || fault==34 || fault==35)assert(hm_step==7);
    if(fault==36 || fault==40)assert(hm_step==8);
    if(fault==38 || fault==39){
        assert(hm_step==(fault==38?9u:10u));
        assert(!memcmp(hm_previous+22,fault==38?"0000004E":"00000069",8));
        assert(!memcmp(hm_previous+32,"00000000",8));
    }
    if(fault==37)assert(hm_step==11);
    if(fault==11)assert(hm_step==12);
    assert(safe==(pass || fault==1 || fault==12 || fault==13 ||
                  fault==18 || fault==19 || fault==21) && held==!safe);
    assert(sdin_writes==(!fault || fault==10 || fault==11 ||
           (fault>=19 && fault<=22) || fault>=24));
    if(fault==25 || fault==28 || fault==41)assert(edge_count==1);
    else if(fault>=26 || pass || fault==10 || fault==11)assert(edge_count==2);
    else assert(!edge_count);
    if(pass)assert(hda_page[3]==0x10000 && gets==117 && acks==116 &&
                   captures==8 && hda_page[26]==2 && air71_marker(6));
#else
    assert(pass==(!fault || fault==20));
    assert(safe==(!fault || fault==1 || fault==12 || fault==13 ||
                  (fault>=18 && fault<=21)) && held==!safe);
    assert(sdin_writes==(!fault || fault==10 || fault==11 ||
           (fault>=19 && fault<=22) || fault==24));
#endif
    assert(pci_stores==(fault==1?0u:((safe || fault==11)?2u:1u)));
    if(safe)assert(!tag && !hda_live && !mapped && hda_pci==6);
    if(fault==12)assert(gets==29);
    if(fault==13)assert(gets==32);
    if(fault==19 || fault==21)assert(hda_page[3]==0x10000);
#ifndef SRVROS_AIR71_HRESET
    if(pass){
        assert(!hda_page[3] && captures==8 && hda_page[26]==2);
        assert(air71_marker(6));
    }
#endif
#elif defined(SRVROS_AIR71_WIDGET)
    assert(pass==(!fault || fault==14 || fault==15 || fault==23));
    assert(safe==(fault<=1 || fault>=18 || (fault>=12 && fault<=15)) && held==!safe);
    assert(pci_stores==(fault==1?0u:((safe || fault==11)?2u:1u)));
    if(fault==19)assert(gets==7);
    if(fault==20 || fault==21 || fault==24)assert(gets==9);
    if(fault==22)assert(gets==36);
    if(fault==18)assert(gets==11 && hda_pci==6);
    if(fault==16)assert(gets==20);
    if(fault==17)assert(gets==10);
    if(fault==12)assert(gets==3);
    if(fault==13)assert(gets==1);
    if(pass){
        assert(acks==gets && hda_page[24]==0x8f8100 && !hda_page[25]);
        assert(!hda_live && !mapped && hda_pci==6 && captures==8 && hda_page[26]==2);
        assert(air71_marker(6));
    }
#else
    assert(pass==!fault && safe==(fault<=1) && held==!safe);
    assert(pci_stores==(fault==1?0u:(!fault || fault==11)?2u:1u));
    assert(acks==(!fault || fault>=5) && gets==(!fault || fault>=7));
    if(!fault){
        assert(!hda_live && !mapped && hda_pci==6 && captures==8 && hda_page[26]==2);
        assert(air71_marker(6));
    }
#endif
#elif defined(SRVROS_AIR71_TRANSFER)
    for(mode=0;mode<=46;mode=mode?mode+1:22){
        bool pass=true;captures=maps=reports=grants=clears=marker_next=painted=0;
        bool safe=air71_display_power(&pass);
        if(mode==35){
            assert(!safe && held && hda_live && !grants);
            held=hda_live=false;
            well_token.epoch=0;
            continue;
        }
        assert(safe && !mapped && !held && !hda_live);
        assert(pass==(mode==0));
        assert(grants==((!mode || mode==30)?2u:(mode==24 || mode==26 || mode==27 || mode==29 || mode==33 || mode==44)?1u:0u));
        if(pass){
            assert(maps==48 && reports==24 && captures==4 && clears==1 && marker_next==6 && painted==6);
            assert(air71_marker(6) && !air71_marker(6));
        }
    }
    uint32_t f,p;
    assert(air71_pipe_sample(&f,&p));
#else
    for(mode=0;mode<=21;mode++){
        bool pass=true;mapped=false;maps=reports=0;
        uint32_t f,p;
        assert(air71_pipe_sample(&f,&p)==(mode!=1 && mode!=2));
        bool safe=air71_display_power(&pass);
        assert(safe==(mode!=9 && mode!=14 && mode!=21) && safe==!mapped);
        assert(pass==(mode<3));
        if(pass)assert(maps==12 && reports==8);
        if(mode>=3 && mode<=8 && mode!=6)assert(!maps);
    }
#endif
}
