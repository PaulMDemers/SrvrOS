#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_AUDIO_HOST_TEST
#include "../kernel/src/drivers/audio.c"
static uint64_t clock_us;
static uint32_t dma_position;
static bool stop_ok=true,start_ok=true,position_ok=true,jack_ok=true,jack_mock_present=true;
static unsigned starts,stops,wakes;
static char jack_receipt[128];
void console_printf(const char *format,...) {
    if(!strncmp(format,"pro81-audio: ",13)) return;
    assert(!strncmp(format,"audio-jack: ",12));
    va_list args;va_start(args,format);
    unsigned present=va_arg(args,uint64_t),output=va_arg(args,uint64_t);
    unsigned stopped=va_arg(args,uint64_t),ok=va_arg(args,uint64_t);
    va_end(args);
    snprintf(jack_receipt,sizeof(jack_receipt),format,present,output,stopped,ok);
}
uint64_t timer_monotonic_us(void) { return clock_us; }
uint64_t timer_ticks(void) { return clock_us/10000; }
void scheduler_wake_all(struct scheduler_wait_queue *q) { assert(q==&wake);wakes++; }
bool hda_core_stop(struct hda_core *h) { stops++;if(stop_ok)h->playing=false;else {h->ready=false;h->error=HDA_STREAM_TIMEOUT;}return stop_ok; }
bool hda_core_start(struct hda_core *h,uint64_t bdl,uint32_t bytes,unsigned entries) {
    assert(bdl==4096 && bytes==PCM_BYTES && entries==2);starts++;
    if(start_ok)h->playing=true;else {h->ready=false;h->error=HDA_STREAM_TIMEOUT;}return start_ok;
}
bool hda_core_position(struct hda_core *h,uint32_t *value) { *value=dma_position;h->last_position=*value;if(!position_ok){h->ready=false;h->error=HDA_STREAM_ERROR;}return position_ok; }
bool hda_codec_mute(struct hda_codec *c,bool mute) { c->muted=mute;return true; }
bool hda_codec_route(struct hda_codec *c,enum hda_output out) { assert(!controller.playing);c->output=out;return true; }
bool hda_codec_headphones(struct hda_codec *c,bool *present) { assert(c->apple);*present=jack_mock_present;return jack_ok; }
static struct pci_device hda = {.device=0x1b,.bar={0xa0900004}};
static uint16_t command;
static uint32_t bar,high,subsystem;
static unsigned bar_writes,command_writes,resets,delay_ms,analog_after;
static bool bar_stuck,reset_stuck,codec_missing,dma_changed,unmuted,powered;
uint32_t pci_read_config32(const struct pci_device *d,uint8_t reg) {
    assert(d==&hda);
    if(reg==0) return air72_home?0x9ca08086:0x1c208086;
    if(reg==8) return air72_home?0x04030003:0x04030005;
    if(reg==0x2c) return subsystem;
    if(reg==0x10) return bar;
    assert(reg==0x14);return high;
}
uint16_t pci_read_config16(const struct pci_device *d,uint8_t reg) {
    assert(d==&hda);return reg==4?command:0;
}
uint8_t pci_read_config8(const struct pci_device *d,uint8_t reg) {
    assert(d==&hda && reg==0x44);return 0;
}
void pci_write_config8(const struct pci_device *d,uint8_t reg,uint8_t v) {
    (void)d;(void)reg;(void)v;assert(0);
}
void pci_write_config32(const struct pci_device *d,uint8_t reg,uint32_t v) {
    assert(d==&hda && reg==0x10 && bar==4 && !high && v==hda.bar[0]);
    assert(command==0x400 && powered);bar_writes++;
    if(!bar_stuck) bar=v;
}
void pci_write_config16(const struct pci_device *d,uint8_t reg,uint16_t v) {
    assert(d==&hda && reg==4 && subsystem==0x72708086);
    if(v&2) assert(powered && bar==hda.bar[0] && !high);
    if(v&4) assert(controller.ready && codec.muted && !unmuted && !codec_missing && !dma_changed);
    command=v;command_writes++;
}
bool pci_power_d0(const struct pci_device *d) {
    assert(d==&hda && command==(air72_home?0x402:0x400));
    powered=true;return true;
}
static uint32_t read_presence(void *ctx,unsigned off,unsigned width) {
    (void)ctx;assert(off==0xe && width==2 && command==0x402);
    return delay_ms>=analog_after ? 9 : 8;
}
static unsigned identity_reads, identity_after, defaults_read, discoveries;
static bool identity_timeout;
static uint32_t live_subsystem;
bool hda_core_verb(struct hda_core *h,unsigned address,unsigned node,unsigned op,unsigned value,uint32_t *out) {
    assert(h==&controller && command==0x402 && !address && powered);
    if(identity_timeout) { h->error=HDA_COMMAND_TIMEOUT;return false; }
    if(!node && op==0xf00 && !value) { identity_reads++;*out=0x10134206; }
    else if(!node && op==0xf00 && value==4) *out=0x10001;
    else if(!node && op==0xf00 && value==2) *out=0x100302;
    else if(node==1 && op==0xf00 && value==5) *out=1;
    else if(node==1 && op==0xf20 && !value) *out=identity_reads>identity_after?live_subsystem:0;
    else if(op==0xf1c && !value && node>=9 && node<=11) { *out=0;defaults_read++; }
    else assert(0);
    return true;
}
bool hda_core_delay(struct hda_core *h,unsigned us) {
    assert(h==&controller && command==0x402 && (us==1000 || us==5000));delay_ms+=us/1000;return true;
}
bool hda_core_reset(struct hda_core *h,struct hda_io io) {
    (void)io;assert(h==&controller && command==0x402 && powered && bar==hda.bar[0]);
    resets++;delay_ms=0;
    h->io.read=read_presence;h->codecs=read_presence(NULL,0xe,2);
    if(dma_changed) h->dma64=!h->dma64;
    if(reset_stuck) {h->ready=false;h->error=HDA_RESET_TIMEOUT;}
    return !reset_stuck;
}
bool hda_codec_resume_pro81(struct hda_codec *c,uint32_t observed) {
    assert(c==&codec && !c->available && c->muted && command==0x402 && (controller.codecs&1));
    assert(observed==live_subsystem);c->subsystem=observed;
    discoveries++;c->available=!codec_missing;c->muted=!unmuted;return c->available;
}
bool hda_codec_pro81_quiet(struct hda_codec *c) {
    assert(powered && bar==hda.bar[0] && (command&2));
    return c->pro81 && c->muted && c->available;
}
static void setup(void) {
    controller=(struct hda_core){.ready=true};codec=(struct hda_codec){.controller=&controller,.available=true,.muted=true};
    status=(struct srv_audio_status){.version=1,.state=SRV_AUDIO_READY,.volume=25};
    pending_op=active_op=0;pending_value=0;worker_started=true;bdl_phys=4096;
    stop_ok=start_ok=position_ok=jack_ok=true;clock_us=1000000;dma_position=0;
    next_jack_tick=0;jack_known=jack_present=jack_confirming=jack_candidate=false;jack_mock_present=true;
    stream_owner=0;stream_close=false;
    starts=stops=wakes=0;jack_receipt[0]=0;silence();
}
static void silent(void) { for(unsigned i=0;i<PCM_BYTES/2;i++)assert(!pcm[i]); }
static void setup_pro81(void) {
    setup();codec.pro81=true;pro81_device=&hda;
    codec.vendor=0x10134206;codec.subsystem=live_subsystem=0x106b1c00;
    codec.routes=3;codec.pin[0]=11;codec.pin[1]=9;codec.pin[2]=10;
    identity_reads=identity_after=defaults_read=discoveries=0;identity_timeout=false;
    pro81_parked=pro81_isolated=bar_stuck=reset_stuck=codec_missing=dma_changed=unmuted=false;
    command=0x406;bar=hda.bar[0];high=0;subsystem=0x72708086;powered=true;
    bar_writes=command_writes=resets=analog_after=delay_ms=0;
}
static void test_pro81_resume(void) {
    setup_pro81();
    stream_owner=7;assert(!audio_pro81_park() && command==0x406);stream_owner=0;
    pending_op=SRV_AUDIO_TEST;assert(!audio_pro81_park());pending_op=0;
    for(unsigned i=0;i<2;i++) {
        assert(audio_pro81_park() && command==0x402 && !codec.available);
        assert(audio_request(SRV_AUDIO_TEST,0)==-1 && audio_stream_request(1,SRV_PCM_OPEN,0,NULL,0)<0);
        assert(audio_pro81_restore(i!=0) && codec.available && command==0x406);
    }
    assert(resets==1 && !bar_writes);
    setup_pro81();
    live_subsystem=0x10134206;
    for(unsigned i=1;i<=2;i++) {
        assert(audio_pro81_park());bar=4;command=0;powered=false;analog_after=3*i;
        assert(audio_pro81_restore(true) && bar_writes==i && delay_ms==analog_after);
        assert(codec.available && command==0x406 && status.state==SRV_AUDIO_READY);
        assert(status.codec_subsystem==0x10134206 && discoveries==i);
        assert(!audio_request(SRV_AUDIO_TEST,0));service();assert(controller.playing);
        assert(!audio_pro81_park());
        clock_us+=3350000;dma_position=PRO81_TONE_FRAMES*4+4096;service();
        assert(status.tests_completed==i && !controller.playing && codec.muted);
    }
    setup_pro81();assert(audio_pro81_park());live_subsystem=0x106b5b00;
    assert(!audio_pro81_restore(true) && !discoveries && command==0x400);
    setup_pro81();assert(audio_pro81_park());identity_after=4;
    assert(audio_pro81_restore(true) && identity_reads==5 && delay_ms==20 && discoveries==1);
    assert(!defaults_read && codec.available && command==0x406);
    setup_pro81();assert(audio_pro81_park());identity_after=5;
    assert(!audio_pro81_restore(true) && identity_reads==5 && delay_ms==20 && !discoveries);
    assert(defaults_read==3 && command==0x400 && status.error==HDA_UNSUPPORTED_CODEC);
    setup_pro81();assert(audio_pro81_park());identity_timeout=true;
    assert(!audio_pro81_restore(true) && !delay_ms && !discoveries && !defaults_read);
    assert(status.error==HDA_COMMAND_TIMEOUT && command==0x400);
    puts("pro81-audio: PASS delayed analog identity, persistent mismatch, read-only pin capture and transport failure");
    for(unsigned fault=0;fault<8;fault++) {
        setup_pro81();assert(audio_pro81_park());command=0;powered=false;
        switch(fault) {
        case 0: bar=0xa0800004;break;
        case 1: high=1;break;
        case 2: bar=4;bar_stuck=true;break;
        case 3: reset_stuck=true;break;
        case 4: dma_changed=true;break;
        case 5: analog_after=21;break;
        case 6: codec_missing=true;break;
        case 7: unmuted=true;break;
        }
        assert(!audio_pro81_restore(true) && command==0x400 && !codec.available);
        assert(status.state==(fault==6 ? SRV_AUDIO_UNAVAILABLE : SRV_AUDIO_FAULT) && audio_request(SRV_AUDIO_TEST,0)<0);
        assert(bar_writes==(fault==2) && resets==(fault>=3));
        if(fault==3) assert(status.error==HDA_RESET_TIMEOUT);
        if(fault==5) assert(delay_ms==20);
        assert(audio_pro81_park() && !audio_pro81_restore(true) && !codec.available);
        assert(audio_pro81_park() && command==0x400);
    }
    setup_pro81();assert(audio_pro81_park());subsystem=0xffffffff;
    unsigned writes=command_writes;
    assert(!audio_pro81_restore(true) && !audio_pro81_park());
    assert(command_writes==writes && !bar_writes && !resets);
    puts("pro81-audio: PASS two cleared BAR wakes, delayed codec, playback, busy refusal, identity, isolation and retirement");
}
static struct bdl_entry audit_bdl[2];
static bool home_held;
bool scheduler_home_held(void) { return home_held; }
bool hda_codec_discover(struct hda_codec *c,struct hda_core *h,enum hda_profile profile) {
    assert(c==&codec && h==&controller && profile==HDA_AIR7_2_RESUME);
    assert(air72_parked && !eligible(NULL) && command==0x402 && !c->available);
    discoveries++;
    c->available=!codec_missing;
    c->subsystem=live_subsystem;
    c->muted=!unmuted;
    return c->available;
}
static void setup_air72(void) {
    setup_pro81();
    hda.bar[0]=bar=0xc1614004;
    air72_device=&hda;
    codec.pro81=false;codec.apple=true;
    codec.vendor=0x10134208;codec.subsystem=0x106b7e00;
    live_subsystem=HDA_AIR72_RESET_SSID;
    air72_home=home_held=jack_known=true;
    air72_parked=air72_fenced=air72_resume=air72_servicing=false;
    pcm_phys=8192;
    audit_bdl[0]=(struct bdl_entry){pcm_phys,PCM_BYTES/2,0};
    audit_bdl[1]=(struct bdl_entry){pcm_phys+PCM_BYTES/2,PCM_BYTES/2,0};
}
static void test_air72_resume(void) {
    setup_air72();
    assert(!audio_air72_restore());
    jack_known=false;assert(!audio_air72_park());jack_known=true;
    stream_owner=4;assert(!audio_air72_park());stream_owner=0;
    pending_op=SRV_AUDIO_TEST;assert(!audio_air72_park());pending_op=0;
    air72_servicing=true;assert(!audio_air72_park());air72_servicing=false;
    home_held=false;assert(!audio_air72_park());home_held=true;
    codec.subsystem=HDA_AIR72_RESET_SSID;assert(!audio_air72_park());
    codec.subsystem=0x106b7e00;assert(!command_writes);
    for(unsigned i=1;i<=2;i++) {
        if (i==2) {service();clock_us+=200000;service();assert(jack_known);}
        assert(!audio_request(SRV_AUDIO_TEST,0));service();assert(controller.playing);
        assert(!audio_air72_park());
        clock_us+=800000;dma_position=TONE_FRAMES*4+128;service();
        assert(status.tests_completed==i && !controller.playing);
        assert(audio_air72_park() && !audio_air72_park() && !codec.available && command==0x402);
        assert(!eligible(NULL) && audio_request(SRV_AUDIO_TEST,0)<0 &&
               audio_stream_request(1,SRV_PCM_OPEN,0,NULL,0)<0);
        service();silent();
        assert(audio_air72_restore() && !audio_air72_restore());
        assert(command==0x406 && discoveries==i && !jack_known && eligible(NULL));
        assert(status.state==SRV_AUDIO_READY && status.volume==25 && automatic_route());
        assert(codec.muted && !controller.playing && pcm_phys==8192 && bdl_phys==4096);
        live_subsystem=0x106b7e00;
    }
    setup_air72();stop_ok=false;
    assert(!audio_air72_park() && command==0x402 && !audio_air72_restore());
    for(unsigned i=0;i<10;i++) {
        setup_air72();assert(audio_air72_park());
        if(i==0)bar=4;
        if(i==1)subsystem^=1;
        if(i==2)reset_stuck=true;
        if(i==3)dma_changed=true;
        if(i==4)codec_missing=true;
        if(i==5)unmuted=true;
        if(i==6)live_subsystem=0x106b7d00;
        if(i==7)command=0x400;
        if(i==8)audit_bdl[0].address^=4096;
        if(i==9)audit_bdl[1].length++;
        assert(!audio_air72_restore() && !audio_air72_restore());
        assert(!(command&4) && !codec.available && !eligible(NULL) && !bar_writes);
        assert(audio_request(SRV_AUDIO_TEST,0)<0);
    }
    air72_parked=air72_home=air72_resume=false;
    puts("air72-audio: PASS idle gate, two retained wakes, fresh playback, DMA and identity refusals");
}
void *pmm_phys_to_virt(uint64_t pa) {
    assert(pa==4096 || pa==8192);
    return pa==4096 ? (void *)audit_bdl : (void *)pcm;
}
static bool count_audio_pages(uint64_t pa,uint64_t n) {
    return (pa==4096 && n==1) || (pa==8192 && n==188);
}
static void test_pro121_audio_pages(void) {
    pcm_phys=8192;
    audit_bdl[0]=(struct bdl_entry){pcm_phys,PCM_BYTES/2,0};
    audit_bdl[1]=(struct bdl_entry){pcm_phys+PCM_BYTES/2,PCM_BYTES/2,0};
    assert(pro121_hda_pages(count_audio_pages));
    audit_bdl[1].length++;
    assert(!pro121_hda_pages(count_audio_pages));
    pcm_phys=0;
}
void scheduler_yield(void) {
    clock_us+=10000;
    if(home_closing && !home_stopped)service();
}
int main(void) {
    pcm=malloc(PCM_BYTES);assert(pcm);setup();
    test_pro121_audio_pages();
    assert(!audio_request(SRV_AUDIO_TEST,0) && pending_op==SRV_AUDIO_TEST && !starts);
    assert(audio_request(SRV_AUDIO_VOLUME,50)==-1); /* Queued work is not overwritten. */
    assert(!audio_request(SRV_AUDIO_STOP,0));service();assert(!starts && !controller.playing);silent();
    assert(audio_request(99,0)==-1 && audio_request(SRV_AUDIO_VOLUME,101)==-1);
    assert(audio_request(SRV_AUDIO_TEST,1)==-1 && audio_request(SRV_AUDIO_OUTPUT,1)==-1);
    assert(!audio_request(SRV_AUDIO_TEST,0));service();assert(starts==1 && controller.playing && !codec.muted);
    int peak=0;for(unsigned i=0;i<TONE_FRAMES;i++) { assert(pcm[i*2]==pcm[i*2+1]);int v=abs(pcm[i*2]);if(v>peak)peak=v; }
    assert(peak==1200);for(unsigned i=TONE_FRAMES*2;i<PCM_BYTES/2;i++)assert(!pcm[i]);
    clock_us+=750000;dma_position=TONE_FRAMES*4+4096;service();
    assert(status.tests_started==1 && status.tests_completed==1 && status.state==SRV_AUDIO_READY);silent();
    setup();codec.pro81=true;
    assert(!audio_request(SRV_AUDIO_TEST,0));service();
    for(unsigned i=0;i<PRO81_TONE_LEAD_FRAMES*2;i++) assert(!pcm[i]);
    for(unsigned pulse=0;pulse<3;pulse++) {
        unsigned start=PRO81_TONE_LEAD_FRAMES+pulse*PRO81_TONE_STEP_FRAMES;
        unsigned sample=(start+480)*2;
        assert(pcm[sample]==(pulse==1?0:-1200));
        assert(pcm[sample+1]==(pulse==0?0:-1200));
        unsigned gap=(start+TONE_FRAMES)*2;
        assert(!pcm[gap] && !pcm[gap+1]);
    }
    clock_us+=3350000;dma_position=PRO81_TONE_FRAMES*4+4096;service();
    assert(status.tests_started==1 && status.tests_completed==1 && status.state==SRV_AUDIO_READY);silent();
    assert(!audio_request(SRV_AUDIO_TEST,0));service();
    assert(!audio_request(SRV_AUDIO_VOLUME,0));service();assert(!controller.playing && status.volume==0);silent();
    assert(!audio_request(SRV_AUDIO_TEST,0));service();assert(controller.playing);silent();
    assert(!audio_request(SRV_AUDIO_STOP,0));service();assert(codec.muted);silent();
    setup();assert(!audio_request(SRV_AUDIO_TEST,0));service();clock_us+=750000;dma_position=0;service();
    assert(status.state==SRV_AUDIO_FAULT && status.error==HDA_STREAM_TIMEOUT && !status.tests_completed);silent();
    assert(audio_request(SRV_AUDIO_TEST,0)==-1);
    setup();start_ok=false;assert(!audio_request(SRV_AUDIO_TEST,0));service();assert(status.state==SRV_AUDIO_FAULT);silent();
    setup();assert(!audio_request(SRV_AUDIO_TEST,0));service();stop_ok=false;
    assert(!audio_request(SRV_AUDIO_STOP,0));service();assert(status.state==SRV_AUDIO_FAULT);silent();
    setup();codec.apple=true;assert(!audio_request(SRV_AUDIO_OUTPUT,1));service();
    assert(status.output==1 && status.headphone_present && (status.capabilities&SRV_AUDIO_CAP_JACK_SENSE));
    jack_ok=false;clock_us+=500000;service();assert(status.state==SRV_AUDIO_FAULT && !(status.capabilities&SRV_AUDIO_CAP_JACK_SENSE));silent();
    for(unsigned board=0;board<2;board++) {
        setup();codec.apple=true;codec.subsystem=board?0x106b7b00:0x106b5e00;
        service();assert(!jack_known && codec.output==HDA_SPEAKERS);
        jack_mock_present=false;clock_us+=100000;service();assert(!jack_known && codec.output==HDA_SPEAKERS);
        clock_us+=100000;service();assert(jack_known && !jack_present && codec.output==HDA_SPEAKERS);
        jack_mock_present=true;clock_us+=500000;service();assert(!jack_present);
        clock_us+=100000;service();assert(jack_present && codec.output==HDA_HEADPHONES);
        assert(!strcmp(jack_receipt,"audio-jack: present=1 output=1 playback_stopped=0 ok=1\n"));
        assert(status.capabilities&SRV_AUDIO_CAP_AUTO_ROUTE);
        assert(!audio_request(SRV_AUDIO_OUTPUT,HDA_SPEAKERS));
        clock_us+=500000;service();assert(jack_present && codec.output==HDA_SPEAKERS);
        assert(!audio_request(SRV_AUDIO_OUTPUT,HDA_HEADPHONES));service();
        int64_t handle=audio_stream_request(42,SRV_PCM_OPEN,0,NULL,0);assert(handle>0);
        jack_mock_present=false;clock_us+=500000;service();assert(jack_present && stream_owner==42);
        controller.playing=true;stream.state=SRV_PCM_PLAYING;stream_end=PCM_PREFILL;
        stream_last_position=0;stream_poll_us=stream_progress_us=clock_us;
        clock_us+=100000;dma_position=19200;service();
        assert(!jack_present && codec.output==HDA_SPEAKERS && !controller.playing && codec.muted);
        assert(!stream_owner && stream.state==SRV_PCM_CANCELED);
        assert(!strcmp(jack_receipt,"audio-jack: present=0 output=0 playback_stopped=1 ok=1\n"));
        assert(audio_stream_request(42,SRV_PCM_FINISH,handle,NULL,0)==-1);silent();
        jack_mock_present=true;clock_us+=500000;service();clock_us+=100000;service();
        assert(codec.output==HDA_HEADPHONES && !controller.playing);
        handle=audio_stream_request(42,SRV_PCM_OPEN,0,NULL,0);assert(handle>0);
        jack_mock_present=false;clock_us+=500000;service();clock_us+=100000;service();
        assert(!stream_owner && stream.state==SRV_PCM_CANCELED && codec.output==HDA_SPEAKERS);
        assert(!strcmp(jack_receipt,"audio-jack: present=0 output=0 playback_stopped=0 ok=1\n"));
    }
    for(unsigned i=0;i<1000;i++) { setup();assert(!audio_request(SRV_AUDIO_TEST,0));service();assert(!audio_request(SRV_AUDIO_STOP,0));service();silent(); }
    setup();air62_trial=true;codec.apple=true;codec.subsystem=0x106b7200;
    jack_mock_present=false;service();clock_us+=100000;service();
    assert(jack_known && !jack_present && !trial.inserted && !trial.removed);
    assert(audio_request(SRV_AUDIO_VOLUME,26)==-1);
    assert(!audio_request(SRV_AUDIO_VOLUME,0));service();
    assert(!audio_request(SRV_AUDIO_VOLUME,10));service();
    assert(trial.mutes==1 && trial.volume_changes==2);
    for(unsigned i=0;i<2;i++) {
        if(i) {
            jack_mock_present=true;clock_us+=500000;service();
            assert(!trial.inserted && codec.output==HDA_SPEAKERS);
            clock_us+=100000;service();
            assert(trial.inserted==1 && codec.output==HDA_HEADPHONES);
        }
        assert(!audio_request(SRV_AUDIO_TEST,0));service();
        clock_us+=750000;dma_position=TONE_FRAMES*4+4096;service();
        assert(!controller.playing && codec.muted);
    }
    assert(trial.speaker_tests==1 && trial.headphone_tests==1);
    jack_mock_present=false;clock_us+=500000;service();clock_us+=100000;service();
    assert(audio_trial_snapshot(NULL).removed==1 && codec.output==HDA_SPEAKERS);
    /* Both speaker-only profiles cancel on insertion without switching routes. */
    for(unsigned pro=0;pro<2;pro++) {
        setup();air62_trial=false;air62_speakers=!pro;pro112_home=pro;
        codec.apple=true;codec.subsystem=pro?0x106b5e00:0x106b7200;
        assert(audio_request(SRV_AUDIO_TEST,0)<0 && audio_stream_request(42,SRV_PCM_OPEN,0,NULL,0)<0);
        service();assert(status.state==SRV_AUDIO_UNAVAILABLE && jack_present && starts==0);
        assert(!(status.capabilities&(SRV_AUDIO_CAP_HEADPHONES|SRV_AUDIO_CAP_AUTO_ROUTE)));
        jack_mock_present=false;clock_us+=500000;service();
        assert(status.state==SRV_AUDIO_READY && !controller.playing && codec.muted);
        assert(audio_request(SRV_AUDIO_OUTPUT,HDA_HEADPHONES)<0);
        assert(!audio_request(SRV_AUDIO_VOLUME,90));service();assert(status.volume==25);
        assert(!audio_request(SRV_AUDIO_TEST,0));service();assert(controller.playing);
        jack_mock_present=true;clock_us+=500000;service();
        assert(!controller.playing && codec.muted && codec.output==HDA_SPEAKERS);silent();
        assert(audio_request(SRV_AUDIO_TEST,0)<0 && audio_stream_request(42,SRV_PCM_OPEN,0,NULL,0)<0);
        jack_mock_present=false;clock_us+=500000;service();
        assert(!controller.playing && starts==1);
        assert(audio_stream_request(42,SRV_PCM_OPEN,0,NULL,0)>0);
        jack_mock_present=true;clock_us+=500000;service();
        assert(!stream_owner && stream.state==SRV_PCM_CANCELED && codec.muted);
        assert(codec.output==HDA_SPEAKERS && status.state==SRV_AUDIO_UNAVAILABLE);
        if(pro) {
            assert(audio_home_finish() && !controller.playing && codec.muted);
            assert(audio_request(SRV_AUDIO_TEST,0)<0);
            home_stopped=home_closing=pro112_home=false;
        }
    }
    air62_trial=air62_speakers=false;
    test_pro81_resume();
    test_air72_resume();
    setup();air72_home=true;codec.apple=true;codec.subsystem=HDA_AIR72_RESET_SSID;
    assert(!automatic_route());
    air72_resume=true;
    assert(automatic_route());
    codec.available=false;
    assert(!automatic_route());
    codec.available=true;air72_resume=false;codec.subsystem=0x106b7e00;
    assert(automatic_route());
    assert(audio_stream_request(42,SRV_PCM_OPEN,0,NULL,0)>0);
    assert(audio_home_finish() && !stream_owner && codec.muted && !controller.playing);
    assert(audio_request(SRV_AUDIO_TEST,0)<0 && audio_stream_request(42,SRV_PCM_OPEN,0,NULL,0)<0);
    assert(audio_home_finish());
    free(pcm);puts("audio-service: PASS queued ownership, Stop priority, ramped stereo/tail, zero gain, DMA progress deadline, failed start/stop/jack and 1000 reuse cycles");
    return 0;
}
