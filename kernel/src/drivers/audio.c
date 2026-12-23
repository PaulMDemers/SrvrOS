#include <srvros/audio.h>
#include <srvros/audio_abi.h>
#include <srvros/audio_stream_abi.h>
#include <srvros/hda_codec.h>
#include <srvros/laptop_probe.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>
#include <srvros/scheduler.h>
#include <srvros/timer.h>
#include <stddef.h>

#define AUDIO_MMIO 0xffffc001f5000000ull
#define PCM_BYTES (192000u*4u)
#define PCM_PAGES ((PCM_BYTES+4095)/4096)
#define TONE_FRAMES 24000u
#define PRO81_TONE_LEAD_FRAMES 28800u
#define PRO81_TONE_STEP_FRAMES 48000u
#define PRO81_TONE_FRAMES (PRO81_TONE_LEAD_FRAMES+PRO81_TONE_STEP_FRAMES*2+TONE_FRAMES)
struct bdl_entry { uint64_t address; uint32_t length, flags; };
static struct hda_core controller;
static struct hda_codec codec;
static struct srv_audio_status status={.version=SRV_AUDIO_VERSION,.volume=25};
static struct scheduler_wait_queue wake;
static bool initialized, worker_started;
static uint64_t pcm_phys, bdl_phys, started_us, next_jack_tick;
static bool air72_resume, air72_parked, air72_servicing;
static const struct pci_device *air72_device;
static bool air62_trial, air62_speakers, air71_home, air72_home, pro112_home;
static bool speakers_only(void) { return air62_speakers || pro112_home; }
static bool home_closing,home_stopped;
static struct audio_trial_stats trial;
static bool jack_known, jack_present;
static bool jack_candidate, jack_confirming;
static int16_t *pcm;
static unsigned pending_op, pending_value,active_op;
static uint64_t lock(void) {
#ifdef SRVROS_AUDIO_HOST_TEST
    return 0;
#else
    uint64_t f;__asm__ volatile("pushfq; popq %0; cli":"=r"(f)::"memory");return f;
#endif
}
static void unlock(uint64_t f) {
#ifdef SRVROS_AUDIO_HOST_TEST
    (void)f;
#else
    if(f&(1ull<<9)) __asm__ volatile("sti":::"memory");
#endif
}
static uint32_t read_reg(void *ctx,unsigned offset,unsigned bytes) {
    (void)ctx;volatile void *p=(volatile void *)(AUDIO_MMIO+offset);
    if(bytes==1) return *(volatile uint8_t *)p;
    if(bytes==2) return *(volatile uint16_t *)p;
    return *(volatile uint32_t *)p;
}
static void write_reg(void *ctx,unsigned offset,unsigned bytes,uint32_t v) {
    (void)ctx;volatile void *p=(volatile void *)(AUDIO_MMIO+offset);
    if(bytes==1) *(volatile uint8_t *)p=v;
    else if(bytes==2) *(volatile uint16_t *)p=v;
    else *(volatile uint32_t *)p=v;
}
static uint64_t now(void *ctx) { (void)ctx;return timer_monotonic_us(); }
static void relax(void *ctx) {
    (void)ctx;static unsigned polls;
    if((++polls&1023)==0) scheduler_yield();
    else __asm__ volatile("pause":::"memory");
}
static bool automatic_route(void) {
    bool air72=air72_home && (codec.subsystem==0x106b7e00 ||
        (air72_resume && codec.available && codec.subsystem==HDA_AIR72_RESET_SSID));
    return !speakers_only() && codec.apple && (air72 || codec.subsystem==0x106b5e00 ||
        codec.subsystem==0x106b7b00 || (air62_trial && codec.subsystem==0x106b7200));
}
static bool speakers_blocked(void) {
    return speakers_only() && (!jack_known || jack_present);
}
static void publish(void) {
    uint64_t f=lock();
    status.codec_vendor=codec.vendor;status.codec_subsystem=codec.subsystem;
    status.error=controller.error;status.commands=controller.commands;
    status.last_position=controller.last_position;status.output=codec.output;
    status.capabilities=(codec.apple && !speakers_only()?SRV_AUDIO_CAP_HEADPHONES:0)|(jack_known?SRV_AUDIO_CAP_JACK_SENSE:0)|
        (codec.available && automatic_route()?SRV_AUDIO_CAP_AUTO_ROUTE:0);
    status.headphone_present=jack_present;
    status.pending=pending_op?pending_op:active_op;
    if(controller.error==HDA_UNSUPPORTED_CODEC) status.state=SRV_AUDIO_UNAVAILABLE;
    else if(!controller.ready || !codec.available) status.state=SRV_AUDIO_FAULT;
    else if(speakers_blocked()) status.state=SRV_AUDIO_UNAVAILABLE;
    else status.state=controller.playing?SRV_AUDIO_PLAYING:SRV_AUDIO_READY;
    unlock(f);
}
static void silence(void) { for(unsigned i=0;i<PCM_BYTES/2;i++) pcm[i]=0; __asm__ volatile("mfence":::"memory"); }
static bool stop(void) {
    /* Never release DMA memory, including after an uncertain stop. Silence the
     * retained buffer so a failed controller cannot loop the audible test. */
    silence();bool stopped=hda_core_stop(&controller);
    bool muted=!controller.ready || hda_codec_mute(&codec,true);
    return stopped && muted;
}
#include "audio_stream.inc"
static void tone_pulse(unsigned first,unsigned channels,unsigned period,unsigned volume) {
    /* Half-second triangle with 10 ms attack and release. */
    for(unsigned frame=0;frame<TONE_FRAMES;frame++) {
        unsigned phase=(frame%period)*96/period;
        int sample=phase<48?(int)phase-24:72-(int)phase;
        int envelope=frame<480?(int)frame:(frame>TONE_FRAMES-480?(int)(TONE_FRAMES-frame):480);
        int16_t value=(int16_t)(sample*200*(int)volume/100*envelope/480);
        pcm[(first+frame)*2]=(channels&1)?value:0;
        pcm[(first+frame)*2+1]=(channels&2)?value:0;
    }
}
static bool test_tone(void) {
    if(!stop() || !controller.ready) return false;
    if(codec.pro81) {
        /* Give the external amplifier time to settle before the left cue. */
        tone_pulse(PRO81_TONE_LEAD_FRAMES,1,80,status.volume); /* 600 Hz */
        tone_pulse(PRO81_TONE_LEAD_FRAMES+PRO81_TONE_STEP_FRAMES,2,60,status.volume); /* 800 Hz */
        tone_pulse(PRO81_TONE_LEAD_FRAMES+PRO81_TONE_STEP_FRAMES*2,3,48,status.volume); /* 1000 Hz */
    } else tone_pulse(0,3,96,status.volume);
    __asm__ volatile("mfence":::"memory");
    if(!hda_codec_mute(&codec,false) || !hda_core_start(&controller,bdl_phys,PCM_BYTES,2)) { silence();return false; }
    started_us=timer_monotonic_us();status.tests_started++;return true;
}
static bool jack_due(void) { return !home_closing && codec.apple && codec.available && timer_ticks()>=next_jack_tick; }
static void log_auto_jack(bool present,bool stopped,bool ok) {
    console_printf("audio-jack: present=%u output=%u playback_stopped=%u ok=%u\n",
        (uint64_t)present,(uint64_t)codec.output,(uint64_t)stopped,(uint64_t)ok);
}
static bool sample_jack(void) {
    bool present;
    if(!hda_codec_headphones(&codec,&present))return false;
    bool changed=!jack_known || present!=jack_present;
    if(automatic_route() && changed && (!jack_confirming || jack_candidate!=present)) {
        jack_candidate=present;jack_confirming=true;
        next_jack_tick=timer_ticks()+10;
        return true;
    }
    jack_confirming=false;next_jack_tick=timer_ticks()+50;
    if(air62_trial && changed && jack_known) {
        uint64_t flags=lock();
        if(present) trial.inserted++; else trial.removed++;
        unlock(flags);
    }
    jack_known=true;jack_present=present;
    enum hda_output target=present?HDA_HEADPHONES:HDA_SPEAKERS;
    /* Speaker-only sessions only drive the confirmed speaker path.
     * Insertion retires playback without enabling the headphone DAC.
     * Removal allows a fresh request, never automatic resume. */
    if(speakers_only()) {
        if(!changed || !present) return true;
        uint64_t flags=lock();
        if(pending_op==SRV_AUDIO_TEST) pending_op=0;
        bool revoke=stream_owner!=0;
        if(revoke) stream_close=true;
        unlock(flags);
        if(revoke) { stream_cancel(false);return codec.available; }
        return stop();
    }
    if(!changed || !automatic_route())return true;
    if(codec.output==target) { log_auto_jack(present,false,true);return true; }

    /* This codec switches only with DMA stopped. Block new leases and silence
     * an active stream before changing routes, including on jack removal. */
    uint64_t f=lock();
    active_op=SRV_AUDIO_OUTPUT;
    bool revoke=stream_owner!=0;
    bool playing=controller.playing;
    if(revoke)stream_close=true;
    unlock(f);
    bool stopped;
    if(revoke) { stream_cancel(false);stopped=codec.available; }
    else stopped=stop();
    bool ok=stopped && hda_codec_route(&codec,target);
    log_auto_jack(present,stopped && playing,ok);
    return ok;
}
static bool eligible(void *arg) { (void)arg;return !air72_parked && (pending_op || stream_ready() || (controller.playing && codec.available) || jack_due()); }
static bool requested(void *arg) { (void)arg;return pending_op!=0; }
static void service(void) {
    uint64_t f=lock();
    /* A jack sample can yield during a verb even when active_op is zero. */
    if (air72_parked) { unlock(f); return; }
    if (air72_home) air72_servicing=true;
    unsigned op=pending_op,value=pending_value;pending_op=0;active_op=op;unlock(f);
    bool ok=true;
    if(op==SRV_AUDIO_STOP) {
        if(stream_owner) {
            /* Revoke the lease immediately after silence/stop. The old owner
             * may be blocked in unrelated file I/O and cannot acknowledge yet.
             * Its generation handle never authorizes a replacement stream. */
            f=lock();stream_close=true;unlock(f);stream_cancel(false);
            ok=codec.available;
        } else ok=stop();
    }
    else if(op==SRV_AUDIO_TEST) ok=test_tone();
    else if(op==SRV_AUDIO_VOLUME) {
        /* Volume changes take effect immediately by stopping a current
         * tone. PCM gain is fixed while its exclusive lease is held. */
        if(controller.playing) ok=stop();
        f=lock();
        if(air62_trial && ok && status.volume!=value) {
            trial.volume_changes++;
            if(!value) trial.mutes++;
        }
        status.volume=value;
        unlock(f);
    } else if(op==SRV_AUDIO_OUTPUT) {
        ok=stop() && hda_codec_route(&codec,(enum hda_output)value);
    }
    if(ok && stream_owner) { stream_service();ok=codec.available; }
    else if(ok && controller.playing) {
        uint32_t position;ok=hda_core_position(&controller,&position);
        uint64_t elapsed=timer_monotonic_us()-started_us;
        if(ok && elapsed>=(codec.pro81?3350000u:750000u)) {
            bool progressed=position>=(codec.pro81?PRO81_TONE_FRAMES:TONE_FRAMES)*4 && position<PCM_BYTES;
            ok=stop() && progressed;
            if(ok) {
                f=lock();
                status.tests_completed++;
                if(air62_trial) {
                    if(!status.volume) trial.muted_tests++;
                    else if(codec.output==HDA_HEADPHONES) trial.headphone_tests++;
                    else trial.speaker_tests++;
                }
                unlock(f);
            }
            else if(controller.error==HDA_OK) controller.error=HDA_STREAM_TIMEOUT;
        }
    }
    if(ok && jack_due())ok=sample_jack();
    if(!ok) { (void)stop();codec.available=false;jack_known=false; }
    f=lock();active_op=0;air72_servicing=false;publish();
    if(home_closing && op==SRV_AUDIO_STOP && !pending_op)home_stopped=true;
    unlock(f);
}
static void worker(void *arg) {
    (void)arg;
    for(;;) {
        if(!eligible(NULL)) {
            if(!air72_parked && codec.apple && codec.available) scheduler_wait_timeout(&wake,eligible,NULL,next_jack_tick);
            else scheduler_wait(&wake,eligible,NULL);
            continue;
        }
        service();
        if(home_stopped)return;
        if(controller.playing && codec.available) scheduler_wait_timeout(&wake,requested,NULL,timer_ticks()+1);
        else scheduler_yield();
    }
}
static const struct pci_device *pro81_device;
static uint16_t pro81_command;
static bool pro81_parked, pro81_isolated;

static bool coherent_dma(const struct pci_device *device) {
    uint8_t traffic=pci_read_config8(device,0x44);
    uint16_t control=pci_read_config16(device,0x78);
    if (traffic == UINT8_MAX || control == UINT16_MAX) return false;
    if(traffic&7) pci_write_config8(device,0x44,traffic&~7u);
    if(control&0x800) pci_write_config16(device,0x78,control&~0x800u);
    return !(pci_read_config8(device,0x44)&7) && !(pci_read_config16(device,0x78)&0x800);
}

static void audio_init_profile(enum hda_profile requested) {
    bool pro81=requested==HDA_PRO8_1,pro121=requested==HDA_PRO12_1,air71=requested==HDA_AIR7_1;
    if(initialized) return;
    initialized=true;status.state=SRV_AUDIO_UNAVAILABLE;
    if(pro121 && !laptop_pro121_identity()) {
        console_write("pro121-audio: provider=unavailable firmware mismatch\n");
        audio_print_status();return;
    }
    const struct pci_device *device=NULL;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        if(d->class_code!=4 || d->subclass!=3 || d->vendor_id!=0x8086) continue;
        if(air62_speakers || (air62_trial && d->device_id!=0x293e)) {
            if(d->device_id!=0x9c20 || d->bus || d->device!=0x1b || d->function ||
               d->revision!=4 || pci_read_config16(d,0x2c)!=0x8086 ||
               pci_read_config16(d,0x2e)!=0x7270) continue;
        }
        if(pro112_home) {
            if(d->device_id==0x8c20 && !d->bus && d->device==0x1b && !d->function && d->revision==5 &&
               pci_read_config32(d,0x2c)==0x72708086) { device=d;break; }
            continue;
        }
        if(pro121 || air71 || air72_home) {
            if(d->device_id==0x9ca0 && !d->bus && d->device==0x1b && !d->function && d->revision==3 &&
               pci_read_config16(d,0x2c)==0x8086 && pci_read_config16(d,0x2e)==0x7270) { device=d;break; }
            continue;
        }
        if(pro81 ? (d->device_id==0x1c20 && !d->bus && d->device==0x1b && !d->function && d->revision==5 &&
                     pci_read_config16(d,0x2c)==0x8086 && pci_read_config16(d,0x2e)==0x7270) :
           (d->device_id==0x9c20||d->device_id==0x8c20||d->device_id==0x9ca0||d->device_id==0x2668||d->device_id==0x293e)) {
            device=d;break;
        }
    }
    if(pro121 && !device) console_write("pro121-audio: provider=unavailable controller identity mismatch\n");
    if(pro81 && !device) console_write("pro81-audio: provider=unavailable controller identity mismatch\n");
    if(!device || !timer_reference_ready()) { audio_print_status();return; }
    if(!pci_power_d0(device)) { status.error=HDA_POWER;audio_print_status();return; }
    uint32_t bar=device->bar[0];
    if((bar&1) || (bar&6)==2 || (bar&6)==6) { status.error=HDA_BAD_BAR;audio_print_status();return; }
    uint64_t physical=bar&~15u;
    if((bar&6)==4) physical|=(uint64_t)device->bar[1]<<32;
    if(!physical || (physical&4095) || physical>0x000fffffffffc000ull) { status.error=HDA_BAD_BAR;audio_print_status();return; }
    for(unsigned i=0;i<4;i++) if(!vmm_map_page(AUDIO_MMIO+i*4096,physical+i*4096,
        VMM_PAGE_WRITABLE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE)) {
            status.error=HDA_MAPPING;audio_print_status();return;
        }
    if (pro81) pro81_device = device;
    if (air72_home) air72_device = device;
    uint16_t command=pci_read_config16(device,4);
    if (command == UINT16_MAX) { status.error=HDA_POWER;audio_print_status();return; }
    pci_write_config16(device,4,command|6|0x400); /* DMA, MMIO; polling, no INTx. */
    if(pro81 || device->device_id==0x9c20 || device->device_id==0x9ca0 || device->device_id==0x8c20) {
        /* Intel PCH: class zero DMA and coherent (snooped) sample accesses.
         * Touch only the documented fields, with native-width PCI writes. */
        if (!coherent_dma(device)) { status.error=HDA_BAD_ARGUMENT;audio_print_status();return; }
    }
    console_printf("audio: controller=%x bar=%x\n",(uint64_t)device->device_id,physical);
    enum hda_profile profile=(pro81||pro121||air71||air72_home)?requested:device->device_id==0x9c20?((air62_trial || air62_speakers)?HDA_AIR6_2:HDA_AIR6_1):
        device->device_id==0x8c20?HDA_PRO11_2:device->device_id==0x9ca0?HDA_AIR7:HDA_GENERIC;
    bool ok=hda_core_reset(&controller,(struct hda_io){NULL,read_reg,write_reg,now,relax}) &&
        hda_codec_discover(&codec,&controller,profile);
    if(!ok) { if(controller.error==HDA_OK) controller.error=HDA_UNSUPPORTED_CODEC;publish();audio_print_status();return; }
    bdl_phys=pmm_alloc_frame_tagged(PMM_FRAME_DMA);
    pcm_phys=pmm_alloc_frames_tagged(PCM_PAGES,PMM_FRAME_DMA);
    if(!bdl_phys||!pcm_phys||(!controller.dma64 && (bdl_phys>0xfffff000ull||pcm_phys+PCM_PAGES*4096ull>0x100000000ull))) {
        if(bdl_phys) pmm_free_frame(bdl_phys);
        if(pcm_phys) pmm_free_frame_range(pcm_phys,PCM_PAGES);
        controller.error=HDA_DMA_MEMORY;codec.available=false;publish();audio_print_status();return;
    }
    pcm=pmm_phys_to_virt(pcm_phys);silence();
    struct bdl_entry *bdl=pmm_phys_to_virt(bdl_phys);
    bdl[0]=(struct bdl_entry){pcm_phys,PCM_BYTES/2,0};
    bdl[1]=(struct bdl_entry){pcm_phys+PCM_BYTES/2,PCM_BYTES/2,0};
    worker_started=scheduler_spawn_io_service("audio",worker,NULL,eligible);
    if(!worker_started) { controller.error=HDA_WORKER;codec.available=false; }
    publish();audio_print_status();
}
void audio_init_air62(bool listening_trial) {
    if(initialized) return;
    air62_trial=listening_trial;
    air62_speakers=!listening_trial;
    status.volume=10;
    audio_init_profile(HDA_AIR6_2);
}
struct audio_trial_stats audio_trial_snapshot(struct srv_audio_status *out) {
    uint64_t f=lock();
    struct audio_trial_stats result=trial;
    audio_status(out);
    unlock(f);
    return result;
}
void audio_init(void) { audio_init_profile(HDA_GENERIC); }
void audio_init_pro112_home(void) {
    if(initialized)return;
    pro112_home=true;
    status.volume=10;
    audio_init_profile(HDA_PRO11_2);
}
void audio_init_air71(void) {
    if(initialized)return;
    status.volume=10;
    air71_home=true;
    audio_init_profile(HDA_AIR7_1);
}
void audio_init_air72(void) {
    if(initialized)return;
    air72_home=true;
    status.volume=10;
    audio_init_profile(HDA_AIR7_2);
}

static bool audio_buffer_matches(void) {
    const struct bdl_entry *bdl=pmm_phys_to_virt(bdl_phys);
    return bdl && pcm==pmm_phys_to_virt(pcm_phys) &&
        bdl[0].address==pcm_phys && bdl[1].address==pcm_phys+PCM_BYTES/2 &&
        bdl[0].length==PCM_BYTES/2 && bdl[1].length==PCM_BYTES/2 &&
        !bdl[0].flags && !bdl[1].flags;
}

#include "audio_air72_sleep.inc"

/* The worker retains DMA allocations through reboot. Let it finish the
 * current command and perform a final synchronous mute and stream stop. */
bool audio_home_finish(void) {
    uint64_t f=lock();
    if((!air71_home && !air72_home && !pro112_home && !air62_speakers) || !worker_started) {unlock(f);return !controller.playing;}
    if(!home_closing) {
        home_closing=true;
        pending_op=SRV_AUDIO_STOP;
        pending_value=0;
        scheduler_wake_all(&wake);
    }
    unlock(f);
    uint64_t start=timer_monotonic_us();
    while(timer_monotonic_us()-start<2000000) {
        f=lock();
        bool done=home_stopped;
        bool quiet=!stream_owner && !controller.playing && codec.muted && !pending_op && !active_op;
        unlock(f);
        if(done)return quiet;
        scheduler_yield();
    }
    return false;
}
void audio_init_pro81(void) { audio_init_profile(HDA_PRO8_1); }
void audio_init_pro121(void) { audio_init_profile(HDA_PRO12_1); }
bool audio_pro81_quiet(void) { return hda_codec_pro81_quiet(&codec); }
static bool pro81_identity(const struct pci_device *d) {
    return pci_read_config32(d, 0) == 0x1c208086 && pci_read_config32(d, 8) == 0x04030005 &&
        pci_read_config32(d, 0x2c) == 0x72708086;
}

static bool pro81_bar_matches(const struct pci_device *d) {
    return pci_read_config32(d, 0x10) == d->bar[0] &&
        ((d->bar[0] & 6) != 4 || pci_read_config32(d, 0x14) == d->bar[1]);
}

static bool pro81_command_checked(uint16_t command) {
    pci_write_config16(pro81_device, 4, command);
    return pci_read_config16(pro81_device, 4) == command;
}

/* Do not use the retained mapping until decode is back at the boot address.
 * Clear I/O, memory and bus mastering together, leaving INTx masked. */
static bool pro81_fence(void) {
    return pro81_identity(pro81_device) && pci_read_config16(pro81_device, 4) != UINT16_MAX &&
        pro81_command_checked(pro81_command & ~7u);
}

bool audio_pro81_park(void) {
    if (!pro81_device) return true;
    if (pro81_parked || !worker_started || stream_owner || pending_op || active_op || controller.playing)
        return false;
    /* A failed wake has no usable codec. Recheck containment without
     * issuing another codec verb or claiming that audio recovered. */
    if (pro81_isolated) {
        pro81_parked = pro81_fence();
        return pro81_parked;
    }
    if (!controller.ready || !codec.available || !pro81_identity(pro81_device) ||
        !pro81_bar_matches(pro81_device)) return false;
    pro81_command = pci_read_config16(pro81_device, 4);
    if (pro81_command == UINT16_MAX || (pro81_command & 7) != 6 ||
        !audio_pro81_quiet() || !hda_core_stop(&controller)) return false;
    /* Prevent new requests even while the network and USB workers drain. */
    codec.available = false;
    pro81_parked = pro81_command_checked(pro81_command & ~4u);
    if (!pro81_parked) { controller.error = HDA_POWER; publish(); }
    return pro81_parked;
}

/* STATESTS reports presence, not that the analog identity is ready.
 * Only repeat read-only queries, using the codec verified before sleep.
 * Never retry a failed transport or a partially programmed route. */
static bool pro81_analog_ready(uint32_t *observed) {
    if (!codec.pro81 || codec.address || codec.vendor != 0x10134206 || !codec.muted || codec.available)
        return false;
    for (unsigned attempt = 1; attempt <= 5; attempt++) {
        uint32_t vendor, groups, type = 0, subsystem = 0, revision = 0;
        if (!hda_core_verb(&controller, 0, 0, 0xf00, 0, &vendor) ||
            !hda_core_verb(&controller, 0, 0, 0xf00, 4, &groups)) return false;
        if (vendor == codec.vendor && groups == 0x10001) {
            if (!hda_core_verb(&controller, 0, 0, 0xf00, 2, &revision) ||
                !hda_core_verb(&controller, 0, 1, 0xf00, 5, &type)) return false;
            if ((type & 255) == 1 && !hda_core_verb(&controller, 0, 1, 0xf20, 0, &subsystem)) return false;
        }
        bool match = revision == 0x100302 && (subsystem == HDA_PRO81_APPLE_SSID ||
            (type == 1 && subsystem == HDA_PRO81_RESET_SSID));
        if (attempt == 1 || match || attempt == 5)
            console_printf("pro81-audio: analog_attempt=%u vendor=%x groups=%x revision=%x type=%x subsystem=%x match=%u\n",
                (uint64_t)attempt, (uint64_t)vendor, (uint64_t)groups, (uint64_t)revision,
                (uint64_t)type, (uint64_t)subsystem, (uint64_t)match);
        if (match) { *observed = subsystem; return true; }
        if (attempt == 5) {
            /* Capture the reset pin defaults for this CS4206 without
             * changing an unrecognized subsystem or enabling its amp. */
            if (revision == 0x100302 && (type & 255) == 1) {
                for (unsigned i = 0; i < codec.routes; i++) {
                    uint32_t config;
                    if (!hda_core_verb(&controller, 0, codec.pin[i], 0xf1c, 0, &config)) return false;
                    console_printf("pro81-audio: analog_pin=%x default=%x\n",
                        (uint64_t)codec.pin[i], (uint64_t)config);
                }
            }
            break;
        }
        if (!hda_core_delay(&controller, 5000)) return false;
    }
    controller.error = HDA_UNSUPPORTED_CODEC;
    return false;
}

static bool pro81_recover(const char **stage) {
    const struct pci_device *d = pro81_device;
    console_printf("pro81-audio: wake_id=%x revision=%x subsystem=%x command=%x bar=%x high=%x saved=%x\n",
        (uint64_t)pci_read_config32(d, 0), (uint64_t)pci_read_config32(d, 8),
        (uint64_t)pci_read_config32(d, 0x2c), (uint64_t)pci_read_config16(d, 4),
        (uint64_t)pci_read_config32(d, 0x10), (uint64_t)pci_read_config32(d, 0x14), (uint64_t)d->bar[0]);
    *stage = "fence";
    if (!pro81_fence()) return false;
    *stage = "power";
    if (!pci_power_d0(d) || !pro81_fence()) return false;

    *stage = "bar";
    if (!pro81_bar_matches(d)) {
        /* A reset 64-bit memory BAR retains only the type bits. Only
         * restore the exact 16 KiB window captured on this board. Never
         * replace another assigned address or probe size on resume. */
        if (d->bar[0] != 0xa0900004 || d->bar[1] || pci_read_config32(d, 0x10) != 4 ||
            pci_read_config32(d, 0x14)) return false;
        pci_write_config32(d, 0x10, d->bar[0]);
        if (!pro81_bar_matches(d)) return false;
        console_printf("pro81-audio: restored_bar=%x\n", (uint64_t)d->bar[0]);
    }
    *stage = "coherency";
    if (!coherent_dma(d)) return false;
    *stage = "decode";
    if (!pro81_identity(d) || !pro81_bar_matches(d) ||
        !pro81_command_checked(pro81_command & ~4u)) return false;

    /* Rediscover the muted speaker route using immediate verbs only.
     * The retained BDL is usable only with the same DMA capabilities. */
    bool dma64 = controller.dma64;
    uint16_t stream = controller.stream;
    *stage = "reset";
    if (!hda_core_reset(&controller, controller.io) || controller.dma64 != dma64 ||
        controller.stream != stream) return false;
    *stage = "codec-presence";
    /* A cold link may report the HDMI codec before the analog codec. */
    for (unsigned i = 0; !(controller.codecs & 1) && i < 20; ++i) {
        if (!hda_core_delay(&controller, 1000)) return false;
        uint32_t state = controller.io.read(controller.io.context, 0x0e, 2);
        if (state == UINT16_MAX) return false;
        controller.codecs = state & 0x7fff;
    }
    if (!(controller.codecs & 1)) return false;
    *stage = "analog-identity";
    uint32_t observed;
    if (!pro81_analog_ready(&observed)) return false;
    *stage = "codec";
    if (!hda_codec_resume_pro81(&codec, observed)) {
        if (controller.error == HDA_OK) controller.error = HDA_UNSUPPORTED_CODEC;
        return false;
    }
    *stage = "mute";
    return audio_pro81_quiet();
}

bool audio_pro81_restore(bool woke) {
    if (!pro81_parked) return true;
    pro81_parked = false;
    const char *stage = "isolated";
    bool ok = !pro81_isolated && (!woke || pro81_recover(&stage));
    if (ok) {
        stage = "enable";
        ok = pro81_identity(pro81_device) && pro81_bar_matches(pro81_device) &&
            pci_read_config16(pro81_device, 4) == (pro81_command & ~4u) &&
            pro81_command_checked(pro81_command);
    }
    codec.available = ok;
    if (!ok) {
        pro81_isolated = true;
        bool fenced = pro81_fence();
        if (controller.error == HDA_OK) controller.error = HDA_POWER;
        console_printf("pro81-audio: failure=%s fenced=%u error=%u codecs=%x vendor=%x subsystem=%x verb=%x response=%x\n",
            stage, (uint64_t)fenced, (uint64_t)controller.error, (uint64_t)controller.codecs,
            (uint64_t)codec.vendor, (uint64_t)codec.subsystem,
            (uint64_t)controller.last_command, (uint64_t)controller.last_response);
    } else if (woke) {
        console_printf("pro81-audio: ready=1 muted=1 dma=1 codec=%x subsystem=%x\n",
            (uint64_t)codec.vendor, (uint64_t)codec.subsystem);
    }
    publish();
    console_printf("pro81-audio: resumed=%u woke=%u\n", (uint64_t)ok, (uint64_t)woke);
    return ok;
}

void audio_status(struct srv_audio_status *out) { if(out) { uint64_t f=lock();*out=status;if(stream_owner)out->capabilities|=SRV_AUDIO_CAP_PCM_BUSY;out->pending=pending_op?pending_op:active_op;unlock(f); } }
int audio_request(unsigned op,unsigned value) {
    if(op<SRV_AUDIO_TEST||op>SRV_AUDIO_OUTPUT||
       (op==SRV_AUDIO_VOLUME&&value>(air62_trial?25u:100u))||(op==SRV_AUDIO_OUTPUT&&value>1)||
       ((op==SRV_AUDIO_TEST||op==SRV_AUDIO_STOP)&&value)) return -1;
    uint64_t f=lock();
    if(speakers_only() && op==SRV_AUDIO_VOLUME && value>25) value=25;
    if(home_closing || air72_parked || (speakers_only() && op==SRV_AUDIO_OUTPUT && value==HDA_HEADPHONES) ||
       (op==SRV_AUDIO_TEST && speakers_blocked()) ||
       (stream_owner && op!=SRV_AUDIO_STOP) || !worker_started || !codec.available || !controller.ready ||
       (op==SRV_AUDIO_OUTPUT && value==1&&!codec.apple) || (pending_op&&op!=SRV_AUDIO_STOP)) { unlock(f);return -1; }
    pending_op=op;pending_value=value;scheduler_wake_all(&wake);unlock(f);return 0;
}
void audio_print_status(void) {
    struct srv_audio_status s;audio_status(&s);
    console_printf("audio: state=%u codec=%x subsystem=%x output=%s volume=%u pending=%u error=%s\n",
        (uint64_t)s.state,(uint64_t)s.codec_vendor,(uint64_t)s.codec_subsystem,
        s.output?"headphones":"speakers",(uint64_t)s.volume,(uint64_t)s.pending,hda_error_name(s.error));
    console_printf("audio: codec_mask=%x inputs=%u outputs=%u stream=%u dma64=%u command=%x response=%x\n",
        (uint64_t)controller.codecs,(uint64_t)controller.inputs,(uint64_t)controller.outputs,(uint64_t)controller.stream,
        (uint64_t)controller.dma64,(uint64_t)controller.last_command,(uint64_t)controller.last_response);
    if(s.capabilities&SRV_AUDIO_CAP_JACK_SENSE) console_printf("audio: headphones=%s (%s output selection)\n",
        s.headphone_present?"connected":"disconnected",s.capabilities&SRV_AUDIO_CAP_AUTO_ROUTE?"automatic":"manual");
    if(stream.handle) console_printf("audio-pcm: state=%u owner=%u handle=%u submitted=%u position=%u queued=%u underruns=%u\n",
        (uint64_t)stream.state,stream_owner,stream.handle,stream.submitted_bytes,stream.position_bytes,stream.queued_bytes,stream.underruns);
    console_printf("audio: commands=%u tests_started=%u tests_completed=%u position=%u; physical sound NOT_TESTED\n",
        s.commands,s.tests_started,s.tests_completed,(uint64_t)s.last_position);
}

#include "pro121_dma_audit.h"
bool pro121_hda_pages(pro121_dma_visit visit) {
    if(!visit || !controller.ready || !pcm || !worker_started ||
       !visit(bdl_phys,1) || !visit(pcm_phys,PCM_PAGES)) return false;
    return audio_buffer_matches();
}
