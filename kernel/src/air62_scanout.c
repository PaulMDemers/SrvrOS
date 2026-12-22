/* Air6,2 only. Survey the inherited pipe before Home starts. The Air6,1
 * observer supplies register definitions, never addresses of usable slots. */
#include "air62_scanout.h"
#ifdef SRVROS_AIR62_WIFI
#include "air62_wifi.h"
#endif
#include <limine.h>
#include <srvros/console.h>
#include <srvros/display_access.h>
#include <srvros/display_profile.h>
#include <srvros/filesystem.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include <srvros/vfs.h>
#include <srvros/vmm.h>
#include <srvros/workspace.h>

extern volatile struct limine_framebuffer_request framebuffer_request;
extern volatile struct limine_memmap_request memmap_request;
#define WINDOW 0xffffc001f3120000ull
#define MMIO 0xb0000000ull
#define APERTURE 0xa0000000ull
#define N(a) (sizeof(a)/sizeof((a)[0]))
/* Display well, eDP transcoder, DDI and timings, pipe source, primary A.
 * Deliberately exclude interrupt, AUX, GGTT, GT and forcewake pages. */
static const unsigned pages[]={0x45000,0x7f000,0x6f000,0x60000,0x70000};
struct sample {
    uint64_t us;
    uint32_t wells[4], conf, ddi, htotal, vtotal, vblank, source;
    uint32_t control, stride, linear, surface, offset, live, frame;
};
struct survey {
    uint64_t root,pa,width,height,pitch,bytes,pages,kind;
    unsigned mapped,reads,count;
    struct display_access_token token;
    struct sample row[3];
    const struct pci_device *gpu;
};

static bool identity(const struct pci_device *p) {
    return p && !p->bus && p->device==2 && !p->function &&
        pci_read_config32(p,0)==0x0a268086 && pci_read_config32(p,8)==0x03000009 &&
        pci_read_config32(p,0x2c)==0x011b106b && (pci_read_config16(p,4)&2) &&
        pci_read_config32(p,0x10)==(MMIO|4) && !pci_read_config32(p,0x14) &&
        pci_read_config32(p,0x18)==(APERTURE|12) && !pci_read_config32(p,0x1c) &&
        pci_read_config8(p,0xd0)==1 && !(pci_read_config16(p,0xd4)&3);
}

static bool descriptor(struct survey *s) {
    const struct limine_framebuffer_response *r=framebuffer_request.response;
    const struct limine_memmap_response *m=memmap_request.response;
    if(!r || r->framebuffer_count!=1 || !r->framebuffers || !r->framebuffers[0] ||
       !m || !m->entries || !m->entry_count || m->entry_count>4096)return false;
    const struct limine_framebuffer *f=r->framebuffers[0];
    s->width=f->width;s->height=f->height;s->pitch=f->pitch;
    uint64_t va=(uint64_t)f->address;
    if(va<0xffff800000000000ull || (va&4095) || f->width!=1440 || f->height!=900 ||
       f->pitch<5760 || f->pitch>8192 || (f->pitch&63) || f->bpp!=32 ||
       f->memory_model!=LIMINE_FRAMEBUFFER_RGB ||
       f->red_mask_size!=8 || f->green_mask_size!=8 || f->blue_mask_size!=8 ||
       f->red_mask_shift!=16 || f->green_mask_shift!=8 || f->blue_mask_shift)return false;
    s->bytes=f->pitch*f->height;
    s->pages=(s->bytes+4095)/4096;
    if(va>UINT64_MAX-s->pages*4096 || !vmm_virt_to_phys_in_space(s->root,va,&s->pa) ||
       (s->pa&4095) || s->pa<APERTURE || s->pa>MMIO-s->pages*4096)return false;
    for(unsigned i=0;i<s->pages;i++) {
        uint64_t pa;
        if(!vmm_virt_to_phys_in_space(s->root,va+4096*i,&pa) || pa!=s->pa+4096*i)return false;
    }
    unsigned covered=0;
    for(unsigned i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if(!e || !e->length || e->base>UINT64_MAX-e->length)return false;
        uint64_t end=e->base+e->length;
        if(e->base<MMIO+0x400000 && end>MMIO && e->type!=LIMINE_MEMMAP_RESERVED &&
           e->type!=LIMINE_MEMMAP_RESERVED_MAPPED)return false;
        if(e->base<s->pa+s->bytes && end>s->pa) {
            if(e->base>s->pa || end<s->pa+s->bytes ||
               (e->type!=LIMINE_MEMMAP_FRAMEBUFFER && e->type!=LIMINE_MEMMAP_RESERVED))return false;
            s->kind=e->type;covered++;
        }
    }
    return covered==1;
}

static bool valid(const struct survey *s) {
    return display_access_held(&s->token) && vmm_current_address_space()==s->root && identity(s->gpu);
}
static uint32_t reg(struct survey *s,unsigned page,unsigned offset) {
    s->reads++;
#ifdef AIR62_SCANOUT_TEST
    return mock_read(pages[page]+offset);
#else
    return *(volatile const uint32_t *)(WINDOW+4096*page+offset);
#endif
}

static bool sample(struct survey *s,struct sample *r) {
    if(!valid(s))return false;
    for(unsigned i=0;i<4;i++) {
        r->wells[i]=reg(s,0,0x400+i*4);
        if(r->wells[i]==UINT32_MAX || !(r->wells[i]&(1u<<30)))return false;
    }
    r->conf=reg(s,1,8);
    if((r->conf>>30)!=3 || r->conf==UINT32_MAX)return false;
    r->ddi=reg(s,2,0x400);
    if(!(r->ddi>>31) || (r->ddi&0x3000u))return false;
    r->htotal=reg(s,2,0);r->vtotal=reg(s,2,12);r->vblank=reg(s,2,16);
    r->source=reg(s,3,0x1c);
    r->control=reg(s,4,0x180);
    if(!(r->control>>31) || r->control==UINT32_MAX)return false;
    r->stride=reg(s,4,0x188);r->linear=reg(s,4,0x184);
    r->surface=reg(s,4,0x19c);r->offset=reg(s,4,0x1a4);r->live=reg(s,4,0x1ac);
    r->us=timer_monotonic_us();r->frame=reg(s,4,0x40);
    if(!r->us || !valid(s) || reg(s,4,0x180)!=r->control || reg(s,4,0x19c)!=r->surface ||
       reg(s,2,0x400)!=r->ddi || reg(s,1,8)!=r->conf)return false;
    for(unsigned i=0;i<4;i++)if(reg(s,0,0x400+i*4)!=r->wells[i])return false;
    return valid(s);
}

#include "air62_backing.inc"
#ifdef SRVROS_AIR62_REHEARSE
#include "air62_rehearse.inc"
#endif

static const char *capture(struct survey *s,bool panel,bool *safe,struct backing *b,uint32_t *snapshot) {
    *safe=true;
    if(!panel || !display_profile_is_air62_board())return "board";
    s->gpu=pci_find_by_class(3,0);
    if(!identity(s->gpu))return "pci";
    s->root=vmm_kernel_address_space();
    if(!s->root || vmm_current_address_space()!=s->root || !descriptor(s))return "framebuffer";
    if(!display_access_acquire(0x4169723632ull,&s->token))return "busy";
    const char *reason="mapping";
    uint64_t pa;
#ifdef SRVROS_AIR62_PRESENT
    if(s->token.epoch<=sessions.epoch)goto retire;
#endif
    for(unsigned i=0;i<N(pages);i++) {
        uint64_t va=WINDOW+4096*i;
        if(!valid(s) || vmm_virt_to_phys_in_space(s->root,va,&pa))goto retire;
        if(!vmm_map_page_in_space(s->root,va,MMIO+pages[i],VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE)) {
            *safe=false;
            goto retire;
        }
        s->mapped++;
        if(!vmm_virt_to_phys_in_space(s->root,va,&pa) || pa!=MMIO+pages[i])goto retire;
    }
    reason="route";
    for(unsigned i=0;i<N(s->row);i++) {
        if(i && !timer_delay_us(100000)){reason="timer";goto retire;}
        if(!sample(s,&s->row[i]))goto retire;
        s->count++;
    }
    reason="sampled";
    if(b) {
        unsigned before=s->reads;
        b->result=survey_backing(s,b,safe,snapshot);
        b->extra=s->reads-before;
#ifdef SRVROS_AIR62_REHEARSE
        if(*safe && b->passes==2) {
            struct survey live=*s;
            struct backing baseline=*b;
            rehearse(&live,&baseline,snapshot,safe);
            if(!*safe)return "unsafe";
        }
#endif
    }
retire:
    while(s->mapped) {
        unsigned i=--s->mapped;
        uint64_t va=WINDOW+4096*i;
        if(vmm_current_address_space()!=s->root ||
           !vmm_unmap_page_in_space(s->root,va,&pa) || pa!=MMIO+pages[i] ||
           vmm_virt_to_phys_in_space(s->root,va,&pa))*safe=false;
    }
    if(!display_access_release(&s->token,*safe))*safe=false;
    return reason;
}

/* Fixed schema, no console text, pixels, process data or kernel addresses. */
static struct { char text[12288]; unsigned used; } report;
static void put(const char *text) {
    while(*text && report.used<sizeof(report.text))report.text[report.used++]=*text++;
}
static void field(const char *key,uint64_t value) {
    char hex[17]={0};
    for(unsigned i=0;i<16;i++)hex[15-i]="0123456789abcdef"[(value>>(4*i))&15];
    put(" ");put(key);put("=");put(hex);
}
#include "air62_ggtt.inc"

#ifdef SRVROS_AIR62_PRESENT
#include <srvros/battery_service.h>
#include <srvros/smc.h>
#include <srvros/thermal.h>
#include <srvros/audio.h>
#include <srvros/audio_abi.h>

/* Snapshot only cached provider state after display handback. Missing
 * readings are explicit and never synthesized from installation data. */
static void report_services(void) {
    struct battery_service_status battery={0};
    struct srv_thermal_status cpu={0};
    struct srv_smc_status fan={0};
    struct srv_audio_status audio={0};
    smc_battery_status(&battery);
    smc_status(&fan);
    thermal_status(&cpu);
    audio_status(&audio);
    unsigned mask=BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH|BATTERY_CACHE_STALE;
    bool fresh=battery.state==BATTERY_SERVICE_ACTIVE &&
        (battery.flags&mask)==(BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH);
    field("boot",sessions.boot);
    field("battery",fresh);
    field("ac",fresh && (battery.flags&BATTERY_CACHE_AC_PRESENT));
    field("fan",fan.state==SRV_SMC_ACTIVE && (fan.flags&SRV_SMC_FAN_VALID));
    field("cpu",cpu.state==SRV_THERMAL_ACTIVE && (cpu.flags&SRV_THERMAL_CORE_VALID));
    field("audio",audio.state==SRV_AUDIO_READY || audio.state==SRV_AUDIO_PLAYING);
    field("keyboard",smc_air62_slider(-1)!=-1);
    field("panel",sessions.panel && backlight_percent(0)>=5);
}

static char *append_number(char *p,unsigned n) {
    for(unsigned i=4;i;i--,n/=10)p[i-1]='0'+n%10;
    return p+4;
}
/* Never replace a previous boot's evidence. Keep one suffix for this
 * boot and still reject collisions on any subsequent session. */
static bool report_name(char *path,char *base) {
    if(!sessions.boot)sessions.boot=1;
    for(;sessions.boot<=9999;sessions.boot++) {
        char *p=base;
        if(sessions.boot>1) {
            *p++='-';*p++='b';
            p=append_number(p,sessions.boot);
        }
        if(sessions.number>1) {
            *p++='-';
            p=append_number(p,sessions.number);
        }
        for(unsigned i=0;i<5;i++)p[i]=".log"[i];
        if(sessions.number>1 || !vfs_lookup(path))return true;
    }
    return false;
}

static bool next_session(const char release[16],bool temporary) {
    if(!sessions.ready || !sessions.number || sessions.number>=9999)return false;
    for(unsigned i=0;i<16;i++)if(sessions.release[i]!=release[i])return false;
    sessions.ready=false;
    uint64_t flags=disable_irqs();
    bool idle=!broker_open && !broker_callback && !desk.active && !desk.servicing &&
        desk.ended && desk.clean && desk.exited && !desk.failed && !desk.service && !desk.arg &&
        !expected_surface && confirmed_count==sessions.count && flip_arms==flip_latches && rh_done && rh_flushes==2 &&
        rh_bound==RH_TOTAL && rh_restored==rh_bound && trial.maps==trial.retired &&
        trial.wake.released && park_attempts==1 && park_verified==2 &&
        display_access_allowed() && display_present_handoff_idle() &&
        vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space());
    restore_irqs(flags);
    if(!idle)return false;
    /* Preserve the previous confirmed counter through the next preflight.
     * Arrays are written before use. Clear the zero-frame sentinel too. */
    trial=(__typeof__(trial)){.stage="skipped"};
    desk=(__typeof__(desk)){0};
    motion_time[0]=motion_time[1]=(struct pointer_timing){0};
    input_counts=(struct air62_counts){0};
    unmatched=motion_draws=pixel_checks=0;
    slowest_draw=flip_arms=flip_latches=desk_arm_us=desk_latch_us=0;
    flip_counts[0]=flip_first[0]=flip_latch[0]=flip_last[0]=confirmed_live[0]=0;
    rh_bound=rh_restored=rh_flushes=0;
    rh_done=false;
    park_verified=park_control=park_debug=park_fifo=0;
    sessions.number++;
    sessions.temporary=temporary;
    return true;
}
#endif

static bool observe_session(const char release[16],bool panel_bound,bool backing,bool ggtt,uint64_t borrowed) {
#ifndef SRVROS_AIR62_PRESENT
    (void)borrowed;
#endif
#ifdef SRVROS_AIR62_REHEARSE
    if(!ggtt || !backing)return false;
#endif
    if(ggtt && !backing)return false;
    char path[64]="/work/srvros-work/air62-scanout-0000000000000000.log";
    char id[17]={0};
    unsigned base=sizeof("/work/srvros-work/air62-scanout-")-1;
    for(unsigned i=0;i<16;i++)path[base+i]=id[i]=release[i];
#ifdef SRVROS_AIR62_PRESENT
    _Static_assert(sizeof(path)>=sizeof("/work/srvros-work/air62-scanout-0000000000000000-b9999-9999.log"),"receipt path");
    if(!workspace_active() || !report_name(path,path+base+16))return true;
#endif
    struct fs_info space;
    if(!workspace_active() || !fs_is_writable("/work") || vfs_lookup(path) ||
       !fs_statfs("/work",&space) || !space.block_size ||
       space.blocks_available<=(ggtt?sizeof(report.text):4096)/space.block_size+1) {
        console_write("Air6,2 display observation skipped: check report space and name.\n");
        return true;
    }
    struct survey s={0};
    bool safe;
    struct backing b={.result="skipped"};
#ifdef SRVROS_AIR62_REHEARSE
#ifdef SRVROS_AIR62_FLIP
    console_write(
#ifdef SRVROS_AIR62_PRESENT
                  "Air6,2 USB Home. Keep USB attached. Use the top menu to return to Console.\n"
#elif defined(SRVROS_AIR62_MOTION)
                  "Air6,2 motion: watch the orange bar for tearing or pauses, then the original image.\n"
#else
                  "Air6,2 identical frame and return. Watch for flashes or distortion.\n"
#endif
                  "In Home check settings and Documents/M3.txt, then run reboot in Console.\n"
                  "If halted for 60 seconds, photograph and power off fully. Leave USB attached.\n");
#else
    console_write("Air6,2 off-screen mapping rehearsal. No page flips. Please wait.\n"
                  "If halted here for 60 seconds, photograph and power off fully. Leave USB attached.\n");
#endif
    console_sync();
#else
    if(backing)console_write("Air6,2 checking display backing and free memory read-only. Please wait.\n");
#endif
    uint32_t *snapshot=backing?kmalloc(TABLE_WORDS*sizeof(uint32_t)):NULL;
#ifdef SRVROS_AIR62_PRESENT
    /* The monitor retains the exclusive hold across console and SSD
     * sessions. Only the pre-init pass owns a short-lived hold. */
    uint64_t hold=borrowed?borrowed:workspace_mount_hold_acquire();
    if(!hold || !workspace_mount_hold_valid(hold)) {
        if(snapshot)kfree(snapshot);
        return !hold;
    }
#endif
    const char *why=capture(&s,panel_bound,&safe,backing?&b:NULL,snapshot);
    if(!safe)return false; /* Halt with journal and private pages retained. */
#ifdef SRVROS_AIR62_PRESENT
    if(!workspace_mount_hold_valid(hold) || !workspace_sync() || (!borrowed && !workspace_mount_hold_release(hold)))return false;
#endif
    report.used=0;
#ifdef SRVROS_AIR62_REHEARSE
#ifdef SRVROS_AIR62_PRESENT
#ifdef SRVROS_AIR62_SAVED
    put("air62-present-v8 release=");
#elif defined(SRVROS_AIR62_WIFI)
    put("air62-present-v7 release=");
#else
    put("air62-present-v6 release=");
#endif
#elif defined(SRVROS_AIR62_MOTION)
    put("air62-motion-v1 release=");
#elif defined(SRVROS_AIR62_FLIP)
    put("air62-flip-v1 release=");
#else
    put("air62-map-v2 release=");
#endif
    put(id);put(" stage=");put(trial.stage);
    field("ext_end",trial.external_end);field("reservations",trial.reservations);
    field("ext",trial.external);field("count",trial.ext_count);field("mismatch",trial.mismatch);
    field("asls",trial.asls);field("swsci",trial.swsci);field("nvs",trial.fw_base);field("size",trial.fw_size);
    field("fw",trial.fw_checks);field("pin",rh_pa);field("route",trial.route_index);field("value",trial.route_value);
    field("maps",trial.maps);field("retired",trial.retired);field("compares",trial.compares);
    field("wake",trial.wake.writes);field("samples",trial.wake.samples);field("release_ok",trial.wake.released);
    field("acquire_polls",trial.wake.polls[0]);field("release_polls",trial.wake.polls[1]);
#ifdef SRVROS_AIR62_PRESENT
    field("park",sessions.number>1?0:park_attempts);
#else
    field("park",park_attempts);
#endif
    field("verified",park_verified);field("control",park_control);
    field("fifo",park_fifo);field("debug",park_debug);field("bound",rh_bound);
    field("restored",rh_restored);field("invalidate",rh_flushes);field("done",rh_done);
#ifdef SRVROS_AIR62_FLIP
    field("plane_writes",flip_arms);field("flips",flip_latches);field("copies",pixel_checks);
#ifdef SRVROS_AIR62_PRESENT
    field("draws",motion_draws);field("slowest_us",slowest_draw);
    field("initial",desk.initial);field("final",flip_counts[flip_arms%(FLIP_N+1)]);
    field("started",desk.started);field("ended",desk.ended);field("exited",desk.exited);
    field("clean",desk.clean);field("elapsed",desk.elapsed);field("tiles",desk.tiles);
    field("partial",desk.partial);field("damage",desk.damage);field("checks",desk.checkpoints);
    field("late",desk.late);field("worst",desk.worst);field("gap",desk.gap);
    field("first",desk.first);field("last",desk.last);
    field("return_latch",flip_latch[motion_draws%FLIP_N]);field("return_last",flip_last[motion_draws%FLIP_N]);
    field("surface",confirmed_live[motion_draws%LIVE_N]);
    field("session",sessions.number);field("epoch",s.token.epoch);
    field("ram_home",sessions.temporary);field("park_reuse",sessions.number>1 && park_verified==2);
    field("max_progress_us",desk.max_progress_us);
    report_services();
#ifdef SRVROS_AIR62_WIFI
    struct air62_wifi_status wifi=sessions.number==1?air62_wifi_status():(struct air62_wifi_status){0};
    field("wifi_attach",wifi.attached);field("wifi_start",wifi.started);
    field("wifi_publish",wifi.published);field("wifi_rows",wifi.rows);
    field("wifi_connected",wifi.connected);field("wifi_dhcp",wifi.configured);
    field("wifi_removed",wifi.removed);field("wifi_retired",wifi.retired);
    field("wifi_closed",wifi.closed);field("wifi_tx",wifi.tx);field("wifi_rx",wifi.rx);
#ifdef SRVROS_AIR62_SAVED
    field("wifi_total_tx",wifi.total_tx);
    field("wifi_total_rx",wifi.total_rx);
    field("wifi_leases",wifi.leases);
    field("wifi_auto_connected",wifi.auto_connected);
    field("wifi_auto_attempts",wifi.auto_attempts);
    field("wifi_saves",wifi.saves);
    field("wifi_saved",wifi.saved);
    field("wifi_forgets",wifi.forgets);
    field("wifi_profile_error",wifi.profile_error);
    struct air62_ping_status ping=sessions.number==1?air62_pings:(struct air62_ping_status){0};
    field("wifi_gateway_tries",ping.gateway_tries);
    field("wifi_gateway_ok",ping.gateway_ok);
    field("wifi_manual_tries",ping.manual_tries);
    field("wifi_manual_ok",ping.manual_ok);
#endif
#endif
    field("usb_wait",input_counts.waits);field("usb_scan",input_counts.scans);
    field("usb_upload",input_counts.uploads);field("usb_blocked",input_counts.blocked);
    field("usb_served",input_counts.served);field("usb_pairs",input_counts.pairs);
    field("usb_during_wait",input_counts.during_wait);
    field("usb_rearmed",input_counts.rearmed);field("usb_max",input_counts.longest);
    field("unmatched",unmatched);
    for(unsigned i=0;i<2;i++) {
        const struct pointer_timing *t=&motion_time[i];
        field(i?"drag_count":"free_count",t->count);
        field(i?"drag_queue":"free_queue",t->queue);
        field(i?"drag_compose":"free_compose",t->compose);
        field(i?"drag_pack":"free_pack",t->pack);
        field(i?"drag_checks":"free_checks",t->checks);
        field(i?"drag_latch":"free_latch",t->latch);
        field(i?"drag_oldest":"free_oldest",t->oldest);
        field(i?"drag_peak":"free_peak",t->peak);
        field(i?"drag_over33":"free_over33",t->over33);
    }
    put("\n");
#elif defined(SRVROS_AIR62_MOTION)
    field("draws",motion_draws);field("slowest_us",slowest_draw);
    field("initial",flip_counts[0]);field("final",flip_counts[FLIP_N]);
    field("return_last",flip_last[MOTION_N]);put("\ntrace ");
    /* Fixed 22 hex digits per latch: frame, counter, delay, live GGTT page. */
    for(unsigned i=0;i<flip_latches;i++) {
        char hex[23]={0};
        uint32_t words[]={flip_first[i],flip_counts[i+1],
            ((flip_latch[i]-flip_first[i])<<20)|(confirmed_live[i]>>12)};
        for(unsigned j=0;j<22;j++)
            hex[j]="0123456789abcdef"[(words[j/8]>>((j<16?7-j%8:21-j)*4))&15];
        put(hex);
    }
    put("\n");
#else
    field("initial",flip_counts[0]);field("private",flip_counts[1]);field("final",flip_counts[2]);
    field("first",flip_first[0]);field("latch",flip_latch[0]);field("last",flip_last[0]);
    field("return_first",flip_first[1]);field("return_latch",flip_latch[1]);field("return_last",flip_last[1]);
    field("private_live",confirmed_live[0]);field("surface",confirmed_live[1]);put("\n");
#endif
#else
    put(" plane_writes=0 flips=0\n");
#endif
    for(unsigned i=0;i<trial.wake.samples;i++){
        put("engine");
        for(unsigned j=0;j<HSW_WORDS;j++)field("w",trial.wake.words[i][j]);
        put("\n");
    }
#endif
    put(ggtt?"air62-scanout-v3 release=":backing?"air62-scanout-v2 release=":"air62-scanout-v1 release=");put(id);put(" result=");put(why);
    field("width",s.width);field("height",s.height);field("pitch",s.pitch);
    field("physical",s.pa);field("bytes",s.bytes);field("pages",s.pages);field("kind",s.kind);
    field("reads",s.reads-b.extra);field("samples",s.count);put(" writes=0 retained=0\n");
    for(unsigned i=0;i<s.count;i++) {
        struct sample *r=s.row+i;
        put("pipe-a");
        field("us",r->us);field("frame",r->frame);
        field("bios",r->wells[0]);field("driver",r->wells[1]);field("kvm",r->wells[2]);field("debug",r->wells[3]);
        field("conf",r->conf);field("ddi",r->ddi);field("htotal",r->htotal);
        field("vtotal",r->vtotal);field("vblank",r->vblank);field("source",r->source);
        field("control",r->control);field("stride",r->stride);field("linear",r->linear);
        field("surface",r->surface);field("offset",r->offset);field("live",r->live);put("\n");
    }
    if(backing) {
        put("backing result=");put(b.result);
        field("gc",b.gc);field("base",b.base);field("end",b.end);field("table",b.table);field("top",b.top);
        field("tile",b.tile);field("arb",b.arb);field("fence",b.fence[0]);field("enabled",b.enabled);
        field("passes",b.passes);field("maps",b.maps);field("words",b.words);
        field("checks",b.checks);field("extra",b.extra);
        field("us0",b.elapsed[0]);field("us1",b.elapsed[1]);
        field("first",b.first);field("present",b.present);field("stolen",b.stolen);
        field("contiguous",b.contiguous);field("occupied0",b.occupied[0]);field("occupied1",b.occupied[1]);
        field("free",b.free);field("ram",b.ram);put(" ownership=0\n");
    }
    if(ggtt)ggtt_summary(snapshot,&b);
    if(snapshot)kfree(snapshot);
    put("end\n");
    if(report.used>=sizeof(report.text) || vfs_lookup(path) ||
       !fs_write_file(path,(const uint8_t *)report.text,report.used) || !workspace_sync())return false;
#ifdef SRVROS_AIR62_REHEARSE
#ifdef SRVROS_AIR62_PRESENT
    sessions.ready=rh_done && desk.clean && desk.exited && desk.ended && !desk.failed &&
        trial.wake.acknowledged && trial.wake.stable && trial.wake.writes==2 &&
        trial.wake.released && trial.compares==2 && trial.reservations==4 &&
        trial.retired==N(hsw_wake_pages) && s.token.epoch>sessions.epoch &&
        pixel_checks==3 && motion_draws && !expected_surface && confirmed_count==flip_counts[flip_arms%(FLIP_N+1)];
    if(sessions.ready) {
        sessions.epoch=s.token.epoch;
        sessions.position=trial.wake.words[0][12];
        sessions.count=confirmed_count;
        sessions.base=rh_pa;sessions.asls=trial.asls;
        sessions.external=trial.external;sessions.end=trial.external_end;
    }
    trial.s=NULL;trial.b=NULL;hsw_snapshot=NULL;
    console_printf("Air6,2 session %u: %s, frames=%u served=%u rearmed=%u reopen=%u\n",
        (uint64_t)sessions.number,trial.stage,(uint64_t)motion_draws,input_counts.served,
        input_counts.rearmed,(uint64_t)sessions.ready);
#else
    console_printf("Air6,2 rehearsal: %s. Report saved. Return to Console and run reboot.\n",trial.stage);
#endif
#else
    if(backing)console_printf("Air6,2 backing: %s. No pages claimed. Return to Console and run reboot.\n",b.result);
    console_printf("Air6,2 scanout: %s, report %s. No display register writes.\n",why,path);
#endif
    return true;
}

bool air62_scanout_observe(const char release[16],bool panel_bound,bool backing,bool ggtt) {
#ifdef SRVROS_AIR62_PRESENT
    if(sessions.number)return false;
    sessions.number=1;sessions.panel=panel_bound;
    for(unsigned i=0;i<16;i++)sessions.release[i]=release[i];
#endif
    return observe_session(release,panel_bound,backing,ggtt,0);
}

#ifdef SRVROS_AIR62_PRESENT
bool air62_scanout_can_reopen(void) {return sessions.ready;}
bool air62_scanout_reopen(const char release[16],uint64_t hold,bool temporary,bool *closed) {
    *closed=false;
    if(!hold || !workspace_mount_hold_valid(hold) || !next_session(release,temporary))return true;
    if(!observe_session(release,sessions.panel,true,true,hold) || !workspace_mount_hold_valid(hold))return false;
    *closed=sessions.ready;
    return true;
}
#endif
