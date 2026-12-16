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
static struct bdl_entry audit_bdl[2];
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
    /* Ordinary Air6,2 refuses playback until the first jack sample.
     * Insertion cancels both tone and PCM, with no switch or replay. */
    setup();air62_trial=false;air62_speakers=true;codec.apple=true;codec.subsystem=0x106b7200;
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
    free(pcm);puts("audio-service: PASS queued ownership, Stop priority, ramped stereo/tail, zero gain, DMA progress deadline, failed start/stop/jack and 1000 reuse cycles");
    return 0;
}
