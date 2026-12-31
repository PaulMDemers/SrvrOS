#include <assert.h>
#include <srvros/block.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_WORKSPACE_LOG_HOST_TEST
#include "../kernel/src/workspace_log.c"
static struct item { char path[160];struct vfs_node node;unsigned char bytes[BOOTLOG_CAL5_CAPTURE_CAPACITY]; } files[64];
static unsigned count,depth,writes,flushes,device_reads;
static bool capacity_ok=true,extend_ok=true;
static uint64_t snapshot_bytes=8;
static bool lost_prefix;
bool bootlog_extend_capture(void) { return extend_ok; }
bool bootlog_extend_capture_to(uint64_t capacity) { assert(capacity==BOOTLOG_CAPTURE_CAPACITY || capacity==BOOTLOG_LARGE_CAPTURE_CAPACITY || capacity==BOOTLOG_FULL_CAPTURE_CAPACITY || capacity==BOOTLOG_EXTENDED_CAPTURE_CAPACITY || capacity==BOOTLOG_RADIO_CAPTURE_CAPACITY || capacity==BOOTLOG_CAL5_CAPTURE_CAPACITY);return extend_ok; }
static unsigned expected_capacity=32;
static bool mounted=true,io_ok=true,sync_ok=true,corrupt,open_file;
static const char *snapshot_fixture;
static uint64_t ticks=10,total=100,clock_us,save_tick_delay;
static bool tracing,reference=true,power_enabled=true;
static unsigned cost_reports;
static bool *finish_on_wait;

static struct sync_timing_snapshot sync_fixture;
void process_directory_admission_snapshot(struct process_directory_admission *out) { *out=(struct process_directory_admission){.handled=3,.entries=17}; }
static unsigned sync_headers,sync_records,sync_worst,sync_usb,sync_command,sidecar_reports;
static unsigned global_syncs,durable_reports;
static struct srv_pcm_status pcm_fixture={.version=SRV_PCM_VERSION};
static uint64_t pcm_owner;
static bool foreign_io, receipt_test;
bool scheduler_s3_parked(void) {return receipt_test;}
bool workspace_sleep_inspect(struct block_device *p,bool (*check)(void)) {
    assert(p && receipt_test);return check();
}
static bool damage_after_flush;
uint64_t workspace_sleep_commit(struct block_device *p,bool (*write)(void),bool (*verify)(void)) {
    assert(p && receipt_test);
    if(!write())return 0;
    corrupt=damage_after_flush;
    bool ok=verify();corrupt=false;
    return ok?2:0;
}
bool scheduler_io_active(void) {return depth || foreign_io;}
static struct exfat_sidecar_trace sidecar_fixture;
static struct {uint64_t at;struct exfat_sidecar_trace trace;} emitted_sidecars[8];
static unsigned emitted_sidecar_count;
void exfat_sidecar_snapshot(struct exfat_sidecar_trace *out) {*out=sidecar_fixture;}
void exfat_print_sidecar_trace(uint64_t at,const struct exfat_sidecar_trace *s) {
    assert(!depth);sidecar_reports++;
    emitted_sidecars[emitted_sidecar_count%8].at=at;
    emitted_sidecars[emitted_sidecar_count++%8].trace=*s;
}
void exfat_print_append_contiguity(void) {assert(!depth);}

static uint64_t test_policy=20000;
bool xhci_storage_wait_policy(uint64_t policy,uint64_t *old) { assert(depth && (policy==0||policy==4000||policy==20000));*old=test_policy;test_policy=policy;return true; }
bool timer_reference_ready(void) { return reference; }
bool usb_storage_timing_begin(void) { assert(!tracing);tracing=true;return true; }
void usb_storage_timing_end(struct usb_storage_timing *out) { assert(tracing);tracing=false;*out=(struct usb_storage_timing){.valid=true,.calls={1,2,1},.us={10,20,10}}; }
static struct item *find(const char *p) { for(unsigned i=0;i<count;i++) if(!strcmp(p,files[i].path)) return &files[i];return NULL; }
static struct item *add(const char *p) { assert(count<64 && strlen(p)<160);struct item *f=&files[count++];strcpy(f->path,p);return f; }
const struct vfs_node *vfs_lookup(const char *p) { assert(depth || receipt_test);struct item *f=find(p);return f?&f->node:NULL; }
bool fs_creation_capacity(const char *p,uint64_t f,uint64_t d) {
    assert(depth && !strcmp(p,"/work/srvros-work/Logs") && f==expected_capacity && d==8);return capacity_ok;
}
bool fs_create_directory(const char *p) { assert(depth);if(find(p) || !io_ok) return false;add(p)->node.type=VFS_NODE_DIRECTORY;return true; }
bool fs_write_file(const char *p,const uint8_t *data,uint64_t n) {
    assert((depth || receipt_test) && n<=snapshot_limit);writes++;ticks+=save_tick_delay;clock_us+=100+save_tick_delay*10000;if(!io_ok) return false;
    struct item *f=find(p);if(!f) f=add(p);f->node.type=VFS_NODE_FILE;f->node.size=n;memcpy(f->bytes,data,n);return true;
}
bool vfs_read_all(const struct vfs_node *n,const uint8_t **data,uint64_t *size) {
    assert(depth || receipt_test);clock_us+=30;for(unsigned i=0;i<count;i++) if(n==&files[i].node) { *data=files[i].bytes;*size=n->size;if(corrupt) files[i].bytes[0]^=1;return true; }return false;
}
void vfs_release_data(const struct vfs_node *n,const uint8_t *data) { (void)n;(void)data;assert(depth || receipt_test); }
bool workspace_active(void) { return mounted; }
bool workspace_flush_committed(void) { assert(!depth);flushes++;clock_us+=50;return sync_ok; }
bool workspace_sync(void) { global_syncs++;return workspace_flush_committed(); }
bool process_has_open_vfs_prefix(const char *p) { (void)p;return open_file; }
bool scheduler_io_begin(void) { assert(!depth);depth=1;return true; }
void scheduler_io_end(void) { assert(depth==1);depth=0; }
bool scheduler_spawn(const char *name,scheduler_thread_fn fn,void *arg) { (void)name;(void)fn;(void)arg;return true; }
bool scheduler_wait(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,void *arg) { (void)q;if(finish_on_wait){*finish_on_wait=false;finish_on_wait=NULL;}return fn(arg); }
bool scheduler_wait_timeout(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,void *arg,uint64_t end) { bool ready=scheduler_wait(q,fn,arg);if(!ready)ticks=end;return ready; }
void scheduler_wake_all(struct scheduler_wait_queue *q) { (void)q; }
bool scheduler_io_observe_reset(void) { assert(!depth);return true; }
void exfat_print_costs(void) { assert(!depth); }
void exfat_print_sidecar_equality(void) { assert(!depth);sidecar_reports++; }
static unsigned launch_trace_prints;
void scheduler_print_io_owners(void) { assert(!depth); }
void scheduler_print_activity(void) { assert(!depth); }
void scheduler_snapshot(struct scheduler_stats *out) { assert(!depth);*out=(struct scheduler_stats){100,90,200,50}; }
uint64_t timer_ticks(void) { return ticks; }
uint64_t timer_monotonic_us(void) { return clock_us; }
int64_t timer_realtime_us(void) { return 123456789; }
uint64_t bootlog_total(void) { return total; }
uint64_t bootlog_snapshot_lines(char *out,uint64_t capacity,uint64_t *seq) {
    if (!snapshot_fixture) return bootlog_snapshot(out,capacity,seq);
    size_t n=strlen(snapshot_fixture);assert(n<=capacity);memcpy(out,snapshot_fixture,n);*seq=total;return n;
}
uint64_t bootlog_snapshot(char *out,uint64_t capacity,uint64_t *seq) {
    assert(capacity==snapshot_limit || (allow_extended_wrap && defer_snapshot &&
        snapshot_limit==BOOTLOG_FULL_CAPTURE_CAPACITY && capacity==BOOTLOG_LARGE_CAPTURE_CAPACITY));
    uint64_t n=snapshot_bytes<capacity?snapshot_bytes:capacity,skip=snapshot_bytes-n;
    if(snapshot_bytes==8)memcpy(out,"test log",8);
    else for(uint64_t i=0;i<n;i++)out[i]=(char)((skip+i)%251);
    *seq=capacity>SRVROS_BOOTLOG_CAPACITY?snapshot_bytes+(lost_prefix?1:0):total;return n; }
void smc_status(struct srv_smc_status *out) { assert(!depth);*out=(struct srv_smc_status){.version=SRV_SMC_VERSION}; }
static unsigned capture_starts,capture_stops;
static bool capture_allowed;
static uint32_t idle_mask;
bool power_capture_start(void) { assert(!depth);capture_starts++;return capture_allowed; }
void power_capture_stop(void) { assert(!depth && !busy && !enabled);capture_stops++; }
void power_status(struct power_snapshot *out) { assert(!depth);*out=(struct power_snapshot){.state=power_enabled?POWER_ACTIVE:POWER_DISABLED,.flags=3,.package_mw=10000,.active_mhz=2200,.idle.supported=idle_mask}; }
void audio_stream_snapshot(struct srv_pcm_status *out,uint64_t *owner) { assert(!depth);*out=pcm_fixture;*owner=pcm_owner; }
void audio_status(struct srv_audio_status *out) { assert(!depth);device_reads++;*out=(struct srv_audio_status){.version=SRV_AUDIO_VERSION,.state=SRV_AUDIO_READY,.tests_started=2,.tests_completed=2}; }
void thermal_status(struct srv_thermal_status *out) { assert(!depth);device_reads++;*out=(struct srv_thermal_status){.version=SRV_THERMAL_VERSION,.state=SRV_THERMAL_UNAVAILABLE}; }
void console_printf(const char *fmt,...) {
    if(!strncmp(fmt,"sync-snapshot:",14))sync_headers++;
    if(!strncmp(fmt,"sync-record:",12))sync_records++;
    if(!strncmp(fmt,"sync-worst:",11))sync_worst++;
    if(!strncmp(fmt,"sync-usb-timing:",16))sync_usb++;
    if(!strncmp(fmt,"sync-usb-command:",17))sync_command++;
    if(!strncmp(fmt,"workspace-cost:",15)) { assert(previous_save.pending && !tracing && !depth);cost_reports++; }
    if(!strncmp(fmt,"workspace-log: durable",22)) {assert(!tracing && !depth);durable_reports++;}
    total++;
}
void console_write(const char *text) { (void)text;total++; }
static void test_wifi_replug_continuation(void) {
    const uint64_t prefix=2147990;
    for(unsigned scenario=0;scenario<5;scenario++){
        count=0;snapshot_bytes=8;
        assert(workspace_log_start_cal5_capture());
        assert(workspace_log_quiesce(5000));
        snapshot_bytes=prefix;
        if(scenario==4)sync_ok=false;
        assert(workspace_log_wifi_replug_checkpoint()==(scenario!=4));
        sync_ok=true;
        assert(wifi_replug_saved_prefix==(scenario==4?0:prefix));
        struct item *initial=find(path);
        assert(initial && strstr(path,"/session-a.log") && initial->node.size==prefix);
        if(scenario!=4)assert(!workspace_log_wifi_replug_checkpoint());
        snapshot_bytes=scenario==0?prefix+400:scenario==1?4262934:
            scenario==2?prefix+BOOTLOG_CAL5_CAPTURE_CAPACITY:
            scenario==3?prefix+BOOTLOG_CAL5_CAPTURE_CAPACITY+1:4262934;
        unsigned expected_writes=writes+(scenario<3);
        assert(workspace_log_stop()==(scenario<3));
        assert(writes==expected_writes && !wifi_replug_saved_prefix);
        if(scenario<3){
            struct item *tail=find(path);
            assert(tail && strstr(path,"/exit.log") && tail->node.size==snapshot_bytes-prefix);
            for(uint64_t i=0;i<tail->node.size;i++)assert(tail->bytes[i]==(prefix+i)%251);
        }
        for(uint64_t i=0;i<initial->node.size;i++)assert(initial->bytes[i]==i%251);
    }
    count=0;snapshot_bytes=8;
    puts("workspace-log: PASS replug segments across the observed wrap, exact boundary, and no save across a gap or uncommitted prefix");
}

static void test_sidecar_retention(void) {
    /* The Wi-Fi capture profile reserves a larger backing array. Ordinary
     * logging and sidecar sampling must retain their original 64 KiB limit. */
    assert(sizeof(snapshot)==BOOTLOG_CAL5_CAPTURE_CAPACITY);
    assert(snapshot_limit==BOOTLOG_DEFAULT_CAPACITY && snapshot_limit==65536);
    sidecar_fixture=(struct exfat_sidecar_trace){.checks=10,.equal=4,.changed=6,.retained_bytes=4096};
    pcm_fixture=(struct srv_pcm_status){.version=SRV_PCM_VERSION,.state=SRV_PCM_PLAYING,.handle=11,.position_bytes=4};pcm_owner=9;
    clock_us=1000;
    foreign_io=true;sidecar_checkpoint();assert(!sidecar_pcm.first.at);foreign_io=false;
    sidecar_fixture.active=1;sidecar_checkpoint();assert(!sidecar_pcm.first.at);sidecar_fixture.active=0;
    pcm_fixture.state=SRV_PCM_BUFFERING;sidecar_checkpoint();assert(!sidecar_pcm.first.at);
    pcm_fixture.state=SRV_PCM_PLAYING;pcm_owner=0;sidecar_checkpoint();assert(!sidecar_pcm.first.at);pcm_owner=9;
    pcm_fixture.position_bytes=0;sidecar_checkpoint();assert(!sidecar_pcm.first.at);pcm_fixture.position_bytes=4;
    sidecar_checkpoint();assert(sidecar_pcm.first.at==1000 && sidecar_pcm.first.trace.equal==4 && !sidecar_pcm.last.at);
    clock_us=2000;sidecar_checkpoint();assert(!sidecar_pcm.last.at);
    sidecar_fixture.checks=11;sidecar_fixture.equal=5;sidecar_fixture.retained_bytes=5000;clock_us=3000;
    sidecar_checkpoint();assert(sidecar_pcm.last.at==3000 && sidecar_pcm.last.trace.equal==5);
    sidecar_fixture.active=1;clock_us=4000;sidecar_checkpoint();assert(sidecar_pcm.last.at==3000);sidecar_fixture.active=0;
    sidecar_fixture.checks=12;sidecar_fixture.equal=6;sidecar_fixture.retained_bytes=6000;
    uint64_t *bad[]={&sidecar_fixture.invalid,&sidecar_fixture.refused,&sidecar_fixture.flush_failed};
    for(unsigned i=0;i<3;i++){*bad[i]=1;sidecar_checkpoint();assert(sidecar_pcm.last.at==3000);*bad[i]=0;}
    sidecar_fixture.changed++;sidecar_checkpoint();assert(sidecar_pcm.last.at==3000);sidecar_fixture.changed--;
    pcm_fixture.state=SRV_PCM_DONE;clock_us=5000;sidecar_checkpoint();assert(sidecar_pcm.last.at==3000);
    unsigned before=emitted_sidecar_count;sidecar_history_print();assert(emitted_sidecar_count==before+2);
    assert(emitted_sidecars[before%8].at==1000 && emitted_sidecars[before%8].trace.equal==4);
    assert(emitted_sidecars[(before+1)%8].at==3000 && emitted_sidecars[(before+1)%8].trace.equal==5);
    pcm_fixture.state=SRV_PCM_DRAINING;pcm_fixture.handle=12;clock_us=6000;sidecar_checkpoint();
    assert(sidecar_pcm.first.at==6000 && !sidecar_pcm.last.at);
    pcm_owner=8;clock_us=7000;sidecar_checkpoint();assert(sidecar_pcm.first.at==7000 && !sidecar_pcm.last.at);
    sidecar_fixture=(struct exfat_sidecar_trace){0};pcm_fixture=(struct srv_pcm_status){.version=SRV_PCM_VERSION};pcm_owner=0;
    clock_us=0;sidecar_reports=emitted_sidecar_count=0;
    /* Leave a prior stream behind: the real start_log below must clear it. */
    assert(snapshot_limit==BOOTLOG_DEFAULT_CAPACITY && snapshot_limit==65536);
    puts("sidecar-retention: PASS original clocks and immutable copies; incomplete/post-PCM/growth refusal; handle/owner boundaries;64KiB unchanged");
}
static bool presenting;
static bool recent_frame(void) { return presenting; }

static void test_s3_receipt(bool extra) {
    struct block_device disk={0}, *parent=&disk;
    for(unsigned fault=0;fault<=8;fault++) {
        receipt_test=true;
        memset(&receipt,0,sizeof receipt);
        count=0;mounted=healthy=sync_ok=io_ok=true;
        enabled=busy=lost_prefix=corrupt=foreign_io=false;
        snapshot_bytes=64;snapshot_limit=sizeof snapshot;
        strcpy(directory,"/work/srvros-work/Logs/session-0000000000000001-00");
        struct item *boot=add("/work/srvros-work/Logs/session-0000000000000001-00/boot.log");
        boot->node.type=VFS_NODE_FILE;boot->node.size=32;
        for(unsigned j=0;j<32;j++)boot->bytes[j]=j;
        if(fault==1)boot->bytes[31]^=1;
        if(fault==2)lost_prefix=true;
        unsigned before=writes;
        bool prepared=workspace_log_s3_prepare(false);
        assert(prepared==(fault!=1 && fault!=2));
        if(prepared)assert(!workspace_log_s3_prepare(false));
        if(fault==3)add(receipt.target);
        if(fault==4)boot->bytes[31]^=1;
        bool checked=workspace_log_s3_check(parent);
        assert(checked==(!fault || fault>4) && !workspace_log_s3_check(parent));
        if(fault==5)add(receipt.target);
        if(fault==6)sync_ok=false;
        if(fault==7)lost_prefix=true;
        damage_after_flush=fault==8;
        assert(workspace_log_s3_save(parent)==(fault?0:2));
        assert(!workspace_log_s3_save(parent));
        assert(writes==before+(!fault || fault==6 || fault==8));
        assert(!workspace_log_s3_checkpoint(S3_WORKSPACE_RETURN));
        receipt_test=false;
        snapshot_bytes=96;
        assert(!workspace_log_s3_checkpoint(S3_WORKSPACE_PCI));
        assert(workspace_log_s3_checkpoint(S3_WORKSPACE_RETURN)==!fault);
        if(!fault) {
            assert(!workspace_log_s3_checkpoint(S3_WORKSPACE_RETURN));
            snapshot_bytes=128;
            assert(workspace_log_s3_checkpoint(S3_WORKSPACE_PCI));
            snapshot_bytes=144;
            if(!extra) {
                find(path)->bytes[1]^=1;
                unsigned old=writes;
                assert(!workspace_log_s3_checkpoint(S3_WORKSPACE_PANEL) && writes==old);
                continue;
            }
            assert(!workspace_log_s3_checkpoint(S3_WORKSPACE_LINK));
            assert(workspace_log_s3_checkpoint(S3_WORKSPACE_PANEL));
            snapshot_bytes=160;
            assert(workspace_log_s3_checkpoint(S3_WORKSPACE_INPUT));
            snapshot_bytes=176;
            assert(workspace_log_s3_checkpoint(S3_WORKSPACE_SERVICES));
            snapshot_bytes=192;
            assert(workspace_log_s3_checkpoint(S3_WORKSPACE_LINK));
            assert(!workspace_log_s3_checkpoint(S3_WORKSPACE_LINK));
            struct item *first=find(path);
            unsigned keep=writes;
            receipt_test=true;
            assert(!workspace_log_s3_prepare(true));
            first->bytes[191]^=1;
            assert(!workspace_log_s3_prepare(false));
            first->bytes[191]^=1;
            first->node.size--;
            assert(!workspace_log_s3_prepare(false));
            first->node.size++;
            add("/work/srvros-work/Logs/session-0000000000000001-00/00000002-wake.log");
            assert(!workspace_log_s3_prepare(false) && writes==keep);
            --count;
            for(unsigned cycle=2;cycle<=3;cycle++) {
                char previous[160];
                strcpy(previous,path);
                snapshot_bytes+=16;
                assert(workspace_log_s3_prepare(false) && receipt.cycle==cycle);
                assert(!strcmp(previous,receipt.source) && !find(receipt.target));
                receipt_test=false;
                if (cycle==2) {
                    assert(workspace_log_s3_park_checkpoint());
                    assert(strstr(path,"/00000002-park.log") && find(path)->node.size==snapshot_bytes);
                    snapshot_bytes+=8;
                    assert(!workspace_log_s3_park_checkpoint() && !find(receipt.target));
                } else assert(!workspace_log_s3_park_checkpoint());
                receipt_test=true;
                assert(workspace_log_s3_check(parent) && workspace_log_s3_save(parent));
                assert(!workspace_log_s3_prepare(false));
                receipt_test=false;
                for(unsigned stage=0;stage<=S3_WORKSPACE_LINK;stage++) {
                    snapshot_bytes+=16;
                    assert(workspace_log_s3_checkpoint(stage));
                }
                assert(strstr(path,cycle==2?"/00000002-link.log":"/00000003-link.log"));
                assert(first->node.size==192 && first->bytes[191]==191);
                receipt_test=true;
            }
            assert(writes==keep+15);
            receipt_test=false;
            puts("workspace-log: PASS three chained S3 cycles, separate names and stale prefix refusal");
        }
    }
    puts("workspace-log: PASS S3 receipt, original boot binding, no overwrite, flush and fresh readback");
}
int main(void) {
    assert(sizeof(snapshot)==BOOTLOG_CAL5_CAPTURE_CAPACITY && snapshot_limit==BOOTLOG_DEFAULT_CAPACITY);
    test_sidecar_retention();
    sync_checkpoint(false);assert(!sync_headers && !sync_records && !sync_worst && !sync_usb && !sidecar_reports);
    sync_fixture.enabled=1;sync_fixture.records[0].pid=7;
    sync_checkpoint(false);assert(sync_headers==1 && sync_records==1 && !sync_worst && !sync_usb && sidecar_reports==1);
    sync_checkpoint(true);assert(sync_headers==2 && sync_records==2 && sync_worst==1 && sync_usb==6 && sync_command==2 && sidecar_reports==2);
    assert(!writes && !flushes && !tracing && !depth);
    sync_fixture=(struct sync_timing_snapshot){0};total=100;

    mounted=false;assert(!workspace_log_start() && !writes);mounted=true;
    capacity_ok=false;assert(!workspace_log_start() && !writes && !count && !directory[0]);capacity_ok=true;
    assert(workspace_log_start() && enabled && healthy && writes==1 && flushes==1);
    assert(!sidecar_pcm.first.at && !sidecar_pcm.last.at && !sidecar_pcm.owner && !sidecar_pcm.handle);
    assert(!global_syncs && durable_reports==1);
    assert(device_reads==2);
    assert(previous_save.pending && previous_save.ok && previous_save.valid);
    assert(previous_save.write==100 && previous_save.verify==30 && previous_save.sync==50);
    assert(previous_save.end-previous_save.start==180 && !cost_reports && !tracing);
    char first[128];strcpy(first,directory);assert(!workspace_log_start());
    assert(!ready(NULL) && activated(NULL));ticks=due;assert(ready(NULL));
    assert(save("session-a.log") && cost_reports==1);assert(find(path) && find(path)->node.size==8);
    assert(workspace_log_pause() && !enabled && writes==3 && flushes==3);
    assert(!ready(NULL) && !activated(NULL));
    char checkpoint_path[160];strcpy(checkpoint_path,directory);strcat(checkpoint_path,"/exit.log");
    assert(!find(checkpoint_path)); /* A pause must never fabricate completion. */
    mounted=false;assert(!workspace_log_stop());mounted=true;
    assert(workspace_log_stop() && !enabled && writes==4 && flushes==4 && launch_trace_prints==1);
    assert(workspace_log_start() && strcmp(first,directory)); /* Same RTC still gets a fresh folder. */
    unsigned before=writes;open_file=true;assert(!save("session-a.log") && writes==before);open_file=false;
    unsigned durable_before=durable_reports;
    corrupt=true;before=flushes;assert(!save("session-a.log") && flushes==before);assert(!previous_save.ok && previous_save.sync==0 && !tracing && durable_reports==durable_before);corrupt=false;
    sync_ok=false;assert(!save("session-b.log"));assert(!previous_save.ok && previous_save.sync==50 && !tracing && durable_reports==durable_before);sync_ok=true;
    power_enabled=false;assert(save("session-a.log") && previous_save.pending && previous_save.valid && !tracing);
    assert(previous_save.write==100 && previous_save.verify==30 && previous_save.sync==50);
    assert(previous_save.end-previous_save.start==180);power_enabled=true;
    reference=false;assert(save("session-b.log") && !previous_save.pending && !tracing);reference=true;
    assert(workspace_log_stop());mounted=false;assert(!workspace_log_stop());
    assert(!global_syncs); /* Every log save used only the committed-data barrier. */
    busy=true;enabled=true;unsigned saved=writes;
    assert(workspace_log_active() && !workspace_log_quiesce(0));
    assert(!enabled && busy && writes==saved);
    assert(!workspace_log_quiesce(11) && busy && writes==saved);
    busy=false;assert(workspace_log_quiesce(0) && !workspace_log_active());
    mounted=true;assert(workspace_log_start());
    unsigned old_writes=writes;assert(workspace_storage_wait_capture());
    assert(writes==old_writes+19 && !enabled && !tracing && test_policy==20000);
    assert(!workspace_storage_wait_capture() && writes==old_writes+19); /* collision */
    assert(workspace_log_start());corrupt=true;old_writes=writes;
    assert(!workspace_storage_wait_capture() && writes==old_writes+1 && test_policy==20000 && !tracing);corrupt=false;
    assert(workspace_log_start());sync_ok=false;old_writes=writes;
    assert(!workspace_storage_wait_capture() && writes==old_writes+1 && test_policy==20000 && !tracing);sync_ok=true;
    assert(workspace_log_start());io_ok=false;old_writes=writes;
    assert(!workspace_storage_wait_capture() && writes==old_writes+1 && test_policy==20000 && !tracing);io_ok=true;
    assert(workspace_log_stop());
    extend_ok=false;old_writes=writes;assert(!workspace_log_start_capture() && writes==old_writes);
    extend_ok=true;snapshot_bytes=BOOTLOG_CAPTURE_CAPACITY;
    assert(workspace_log_start_capture() && snapshot_limit==BOOTLOG_CAPTURE_CAPACITY && !retain_checkpoints);
    struct item *large=find(path);assert(large && large->node.size==snapshot_bytes);
    for(uint64_t i=0;i<snapshot_bytes;i++)assert(large->bytes[i]==i%251);
    assert(!workspace_log_start() && snapshot_limit==BOOTLOG_CAPTURE_CAPACITY);
    old_writes=writes;lost_prefix=true;assert(!save("session-a.log") && writes==old_writes);
    lost_prefix=false;corrupt=true;assert(!save("session-a.log"));corrupt=false;
    assert(workspace_log_stop());snapshot_bytes=8;
    assert(workspace_log_start() && snapshot_limit==SRVROS_BOOTLOG_CAPACITY);
    char initial_log[160];strcpy(initial_log,path);
    snapshot_bytes=BOOTLOG_CAPTURE_CAPACITY+123;total=snapshot_bytes;
    ticks=due;periodic_attempt();
    assert(enabled && healthy && find(path)->node.size==SRVROS_BOOTLOG_CAPACITY);
    assert(workspace_log_stop());
    assert(find(initial_log)->node.size==8 && !memcmp(find(initial_log)->bytes,"test log",8));
    struct item *tail=find(path);
    assert(tail && tail->node.size==SRVROS_BOOTLOG_CAPACITY);
    for(uint64_t i=0;i<tail->node.size;i++)assert(tail->bytes[i]==(snapshot_bytes-tail->node.size+i)%251);
    puts("workspace-log: PASS periodic and exit snapshots after wrap, boot snapshot retained");
    total=100;
    snapshot_bytes=BOOTLOG_LARGE_CAPTURE_CAPACITY;extend_ok=false;old_writes=writes;
    assert(!workspace_log_start_large_capture() && writes==old_writes);
    extend_ok=true;assert(workspace_log_start_large_capture() && snapshot_limit==BOOTLOG_LARGE_CAPTURE_CAPACITY);
    large=find(path);assert(large && large->node.size==snapshot_bytes);
    for(uint64_t i=0;i<snapshot_bytes;i++)assert(large->bytes[i]==i%251);
    old_writes=writes;lost_prefix=true;assert(!save("session-a.log") && writes==old_writes);lost_prefix=false;
    assert(workspace_log_stop());snapshot_bytes=8;assert(workspace_log_start() && snapshot_limit==SRVROS_BOOTLOG_CAPACITY);assert(workspace_log_stop());
    snapshot_bytes=BOOTLOG_FULL_CAPTURE_CAPACITY;extend_ok=false;old_writes=writes;
    assert(!workspace_log_start_full_capture() && writes==old_writes);extend_ok=true;
    assert(workspace_log_start_full_capture() && snapshot_limit==BOOTLOG_FULL_CAPTURE_CAPACITY);
    old_writes=writes;lost_prefix=true;assert(!save("session-a.log") && writes==old_writes);lost_prefix=false;
    assert(workspace_log_stop());
    snapshot_bytes=8;
    assert(workspace_log_start_sound_trial() && snapshot_limit==BOOTLOG_FULL_CAPTURE_CAPACITY);
    strcpy(initial_log,path);
    snapshot_bytes=BOOTLOG_FULL_CAPTURE_CAPACITY+123;total=snapshot_bytes;
    ticks=due;periodic_attempt();
    assert(enabled && healthy && find(path)->node.size==BOOTLOG_FULL_CAPTURE_CAPACITY);
    assert(workspace_log_stop());
    assert(find(initial_log)->node.size==8 && !memcmp(find(initial_log)->bytes,"test log",8));
    tail=find(path);
    assert(tail && tail->node.size==BOOTLOG_FULL_CAPTURE_CAPACITY);
    for(uint64_t i=0;i<tail->node.size;i++)assert(tail->bytes[i]==(snapshot_bytes-tail->node.size+i)%251);
    puts("workspace-log: PASS Sound rolling periodic and exit snapshots past 512 KiB, strict capture still protected");
    snapshot_bytes=BOOTLOG_EXTENDED_CAPTURE_CAPACITY;extend_ok=false;old_writes=writes;
    assert(!workspace_log_start_extended_capture() && writes==old_writes);extend_ok=true;
    assert(workspace_log_start_extended_capture() && snapshot_limit==BOOTLOG_EXTENDED_CAPTURE_CAPACITY);

    large=find(path);assert(large && large->node.size==snapshot_bytes);for(uint64_t i=0;i<snapshot_bytes;i++)assert(large->bytes[i]==i%251);
    old_writes=writes;lost_prefix=true;assert(!save("session-a.log") && writes==old_writes);lost_prefix=false;
    assert(workspace_log_stop());snapshot_bytes=8;assert(workspace_log_start() && snapshot_limit==SRVROS_BOOTLOG_CAPACITY);assert(workspace_log_stop());
    count=0;enabled=false;busy=false;expected_capacity=64;
    capacity_ok=false;assert(!workspace_log_start_checkpoints());capacity_ok=true;
    assert(workspace_log_start_checkpoints() && snapshot_limit==SRVROS_BOOTLOG_CAPACITY && retain_checkpoints && checkpoint==0);
    for(unsigned i=0;i<32;i++) {
        assert(periodic_save());
        char expected[160];snprintf(expected,sizeof(expected),"%s/checkpoint-%02x.log",directory,i);
        assert(find(expected));
    }
    old_writes=writes;assert(!periodic_save() && writes==old_writes && checkpoint==32);
    assert(workspace_log_stop());
    expected_capacity=32;assert(workspace_log_start() && !retain_checkpoints && checkpoint==0);
    assert(periodic_save() && strstr(path,"session-a.log"));
    assert(periodic_save() && strstr(path,"session-b.log"));
    assert(workspace_log_stop());
    count=0;snapshot_bytes=BOOTLOG_EXTENDED_CAPTURE_CAPACITY;
    assert(workspace_log_start_extended_capture());
    assert(workspace_log_begin_wifi_desktop() && enabled && snapshot_limit==BOOTLOG_DEFAULT_CAPACITY);
    char proof_path[160];snprintf(proof_path,sizeof proof_path,"%s/wifi-scan.log",directory);
    struct item *proof=find(proof_path);assert(proof && proof->node.size==BOOTLOG_EXTENDED_CAPTURE_CAPACITY);
    assert(strstr(path,"wifi-ui-begin.log") && find(path)->node.size==BOOTLOG_DEFAULT_CAPACITY);
    for(unsigned i=0;i<BOOTLOG_DEFAULT_CAPACITY;i++)assert(find(path)->bytes[i]==(BOOTLOG_EXTENDED_CAPTURE_CAPACITY-BOOTLOG_DEFAULT_CAPACITY+i)%251);
    old_writes=writes;assert(!workspace_log_begin_wifi_desktop() && writes==old_writes);
    lost_prefix=true;assert(periodic_save() && periodic_save() && workspace_log_stop());lost_prefix=false;
    for(uint64_t i=0;i<proof->node.size;i++)assert(proof->bytes[i]==i%251);
    snapshot_bytes=8;assert(workspace_log_start());old_writes=writes;
    assert(!workspace_log_begin_wifi_desktop() && writes==old_writes && enabled);assert(workspace_log_stop());
    for(unsigned fault=0;fault<4;fault++){
        count=0;assert(workspace_log_start_extended_capture());old_writes=writes;
        if(fault==0)lost_prefix=true;
        if(fault==1)corrupt=true;
        if(fault==2)sync_ok=false;
        if(fault==3)busy=true;
        assert(!workspace_log_begin_wifi_desktop() && !enabled && snapshot_limit==BOOTLOG_EXTENDED_CAPTURE_CAPACITY);
        if(fault==0 || fault==3)assert(writes==old_writes);
        if(fault==3)assert(busy);
        lost_prefix=corrupt=busy=false;sync_ok=true;healthy=true;assert(workspace_log_stop());
    }
    count=0;snapshot_bytes=BOOTLOG_EXTENDED_CAPTURE_CAPACITY;
    assert(workspace_log_start_extended_capture());
    busy=true;finish_on_wait=&busy;
    assert(workspace_log_begin_wifi_capture() && wifi_capture_parked && !enabled && !busy && !finish_on_wait);
    assert(strstr(path,"session-a.log"));old_writes=writes;ticks+=10000;
    assert(!ready(NULL) && !workspace_log_active() && writes==old_writes);
    assert(!workspace_log_start() && !workspace_log_begin_wifi_capture() && writes==old_writes);
    assert(workspace_log_begin_wifi_desktop() && enabled && !wifi_capture_parked);
    assert(snapshot_limit==BOOTLOG_DEFAULT_CAPACITY && ready(NULL)==false);
    assert(periodic_save() && workspace_log_stop());
    count=0;assert(workspace_log_start_extended_capture());
    assert(workspace_log_begin_wifi_capture() && workspace_log_stop() && !wifi_capture_parked);
    for(unsigned fault=0;fault<3;fault++){
        count=0;assert(workspace_log_start_extended_capture());assert(workspace_log_begin_wifi_capture());
        if(fault==0)lost_prefix=true;
        if(fault==1)corrupt=true;
        if(fault==2)sync_ok=false;
        assert(!workspace_log_begin_wifi_desktop() && !enabled && wifi_capture_parked);
        old_writes=writes;assert(!workspace_log_begin_wifi_desktop() && writes==old_writes);
        lost_prefix=corrupt=false;sync_ok=healthy=true;assert(workspace_log_stop() && !wifi_capture_parked);
    }
    /* A generic pause does not grant the Wi-Fi handoff ownership. */
    count=0;assert(workspace_log_start_extended_capture());assert(workspace_log_quiesce(0));
    old_writes=writes;assert(!workspace_log_begin_wifi_desktop() && writes==old_writes);assert(workspace_log_stop());
    for(unsigned fault=0;fault<4;fault++){
        count=0;assert(workspace_log_start_extended_capture());old_writes=writes;
        if(fault==0)lost_prefix=true;
        if(fault==1)corrupt=true;
        if(fault==2)sync_ok=false;
        if(fault==3)busy=true;
        assert(!workspace_log_begin_wifi_capture() && !enabled && !wifi_capture_parked);
        if(fault==0 || fault==3)assert(writes==old_writes);
        if(fault==3)assert(busy);
        lost_prefix=corrupt=busy=false;sync_ok=true;healthy=true;assert(workspace_log_stop());
    }
    snapshot_bytes=8;count=0;assert(workspace_log_start());old_writes=writes;
    assert(!workspace_log_begin_wifi_capture() && enabled && writes==old_writes);assert(workspace_log_stop());
    count=0;snapshot_bytes=BOOTLOG_CAL5_CAPTURE_CAPACITY;extend_ok=true;
    assert(workspace_log_start_cal5_capture() && snapshot_limit==BOOTLOG_CAL5_CAPTURE_CAPACITY);
    large=find(path);assert(large && large->node.size==snapshot_bytes);
    for(uint64_t i=0;i<snapshot_bytes;i++)assert(large->bytes[i]==i%251);
    assert(workspace_log_stop());
    snapshot_bytes=BOOTLOG_RADIO_CAPTURE_CAPACITY;count=0;extend_ok=false;old_writes=writes;
    assert(!workspace_log_start_radio_capture() && writes==old_writes);extend_ok=true;
    assert(workspace_log_start_radio_capture() && snapshot_limit==BOOTLOG_RADIO_CAPTURE_CAPACITY);
    large=find(path);assert(large && large->node.size==snapshot_bytes);
    for(uint64_t i=0;i<snapshot_bytes;i++)assert(large->bytes[i]==i%251);
    lost_prefix=true;old_writes=writes;assert(!save("session-a.log") && writes==old_writes);lost_prefix=false;
    assert(workspace_log_stop());snapshot_bytes=8;count=0;assert(workspace_log_start() && snapshot_limit==SRVROS_BOOTLOG_CAPACITY);assert(workspace_log_stop());
    puts("workspace-log: PASS gated writes/readback, collision-safe sessions, periodic readiness, open-file refusal, corruption/sync failure, stop before unmount;immutable full RF proof,rolling desktop tail and phase-boundary fault containment");
count=0;snapshot_bytes=8;
    assert(workspace_log_start());
    assert(!workspace_log_ecam_snapshot()); /* Periodic writer must be quiesced. */
    assert(workspace_log_quiesce(5000));
    busy=true;assert(!workspace_log_ecam_snapshot());busy=false;
    assert(workspace_log_ecam_snapshot() && ecam_saved && strstr(path,"/ecam.log"));
    assert(workspace_log_window_snapshot() && window_saved && strstr(path,"/window.log"));
    static const char park_rows[]=
        "laptop-capture: boot options=fixture\n"
        "intel-park-rc6-clock: v=1 n=0\nintel-park-forcewake: v=2\nintel-park-rewake: v=1\n"
        "intel-park-guard: v=1\nintel-park-vcs1: v=1\nintel-park-edge: v=1\nintel-park: v=9\n"
        "laptop-capture: completed=NO\n";
    snapshot_fixture="irrelevant line\nlaptop-capture: boot options=fixture\n"
        "intel-park-rc6-clock: v=1 n=0\nintel-park-forcewake: v=2\nintel-park-rewake: v=1\n"
        "intel-park-guard: v=1\nintel-park-vcs1: v=1\nintel-park-edge: v=1\nintel-park: v=9\n"
        "intel-park-frame: n=1\nlaptop-capture: completed=NO\n";
    unsigned before_park_syncs=global_syncs;
    assert(workspace_log_park_timing_snapshot());
    struct item *timing=find(path);
    assert(strstr(path,"/park-timing.log") && timing && timing->node.size==sizeof(park_rows)-1 &&
           !memcmp(timing->bytes,park_rows,sizeof(park_rows)-1));
    assert(global_syncs==before_park_syncs);
    snapshot_fixture=NULL;
    assert(!workspace_log_park_timing_snapshot());
    old_writes=writes;assert(!workspace_log_window_snapshot() && writes==old_writes);
    old_writes=writes;assert(!workspace_log_ecam_snapshot() && writes==old_writes);
    old_writes=writes;
    assert(!workspace_log_stolen_progress(NULL,1) && !workspace_log_stolen_progress("x",0) && !workspace_log_stolen_progress("x",4097));
    assert(writes==old_writes);
    enabled=true;assert(!workspace_log_stolen_progress("progress",8));enabled=false;
    busy=true;assert(!workspace_log_stolen_progress("progress",8));busy=false;
    for(unsigned i=0;i<32;i++)assert(workspace_log_stolen_progress("progress",8) && strstr(path,"/stolen-progress.log"));
    old_writes=writes;assert(!workspace_log_stolen_progress("progress",8) && writes==old_writes);
    assert(workspace_log_stop());
    assert(workspace_log_start() && !stolen_progress_saves && !ecam_saved && workspace_log_quiesce(5000));
    corrupt=true;old_writes=flushes;assert(!workspace_log_stolen_progress("progress",8) && !healthy && flushes==old_writes);corrupt=false;
    assert(workspace_log_start() && workspace_log_quiesce(5000));
    sync_ok=false;assert(!workspace_log_stolen_progress("progress",8) && !healthy);sync_ok=true;
    assert(workspace_log_start() && workspace_log_quiesce(5000));
    corrupt=true;assert(!workspace_log_ecam_snapshot() && !ecam_saved && !healthy);corrupt=false;
    old_writes=writes;assert(!workspace_log_ecam_snapshot() && writes==old_writes);
    /* A seven-second write must not turn a ten-second capture cadence into
     * seventeen seconds and overwrite startup records in the 64KiB tail. */
    count=0;enabled=busy=false;mounted=io_ok=sync_ok=true;expected_capacity=32;save_tick_delay=0;
    assert(workspace_log_start());ticks=due;uint64_t capture_start=ticks;
    save_tick_delay=700;periodic_attempt();
    assert(healthy && enabled && !busy && ticks==capture_start+700 && due==capture_start+1000 && !ready(NULL));
    ticks=due;save_tick_delay=0;periodic_attempt();assert(due==ticks+1000 && enabled);
    capture_start=ticks=due;save_tick_delay=1500;periodic_attempt();
    assert(ticks==capture_start+1500 && due==ticks+1000 && !ready(NULL));
    save_tick_delay=0;io_ok=false;ticks=due;periodic_attempt();assert(!healthy && !enabled && !busy);io_ok=true;
    assert(periodic_deadline(UINT64_MAX-100,UINT64_MAX-1)==UINT64_MAX);
    count=0;
    presenting=true;
    assert(workspace_log_start_home(recent_frame));
    old_writes=writes;
    for (int i=0;i<120;i++) {
        ticks=due;
        periodic_attempt();
        assert(due==ticks+10 && !busy && enabled && healthy && !checkpoint);
    }
    assert(deferred_checks==120 && writes==old_writes);
    presenting=false;ticks=due;periodic_attempt();
    assert(writes==old_writes+1 && checkpoint==1 && due==ticks+1000);
    presenting=true;ticks=due;periodic_attempt();
    assert(workspace_log_stop() && writes==old_writes+2 && strstr(path,"exit.log"));
    count=0;
    assert(!workspace_log_start_present_capture(NULL));
    assert(workspace_log_start_present_capture(recent_frame));
    old_writes=writes;
    for(unsigned i=0;i<40;i++) {
        ticks=due;periodic_attempt();
        assert(defer_retries==i+1 && due==ticks+10 && !busy && !checkpoint && writes==old_writes);
    }
    ticks=due;periodic_attempt();
    assert(!defer_retries && writes==old_writes+1 && checkpoint==1 && due==ticks+1000);
    ticks=due;periodic_attempt();
    assert(defer_retries==1 && writes==old_writes+1);
    presenting=false;ticks=due;periodic_attempt();
    assert(!defer_retries && writes==old_writes+2 && checkpoint==2 && due==ticks+1000);
    assert(workspace_log_stop() && writes==old_writes+3);
    count=0;
    assert(!workspace_log_start_present_home(NULL));
    assert(workspace_log_start_present_home(recent_frame));
    old_writes=writes;
    presenting=true;
    for(unsigned i=0;i<600;i++) {
        ticks=due;periodic_attempt();
        assert(due==ticks+10 && enabled && healthy && !busy && writes==old_writes && !checkpoint);
    }
    assert(deferred_checks==600 && !defer_retries);
    presenting=false;
    snapshot_bytes=BOOTLOG_LARGE_CAPTURE_CAPACITY+123;total=snapshot_bytes;
    ticks=due;periodic_attempt();
    assert(checkpoint==1 && writes==old_writes+1 && due==ticks+1000 && strstr(path,"session-a.log"));
    assert(find(path)->node.size==BOOTLOG_LARGE_CAPTURE_CAPACITY);
    ticks=due;periodic_attempt();
    assert(checkpoint==2 && writes==old_writes+2 && strstr(path,"session-b.log"));
    presenting=true;ticks=due;periodic_attempt();
    assert(writes==old_writes+2 && workspace_log_stop() && writes==old_writes+3 && strstr(path,"exit.log"));
    assert(find(path)->node.size==snapshot_bytes);
    count=0;
    snapshot_bytes=8;total=8;
    assert(workspace_log_start_present_home(recent_frame));
    snapshot_bytes=BOOTLOG_FULL_CAPTURE_CAPACITY+123;total=snapshot_bytes;
    assert(workspace_log_stop() && find(path)->node.size==BOOTLOG_FULL_CAPTURE_CAPACITY);
    snapshot_bytes=8;total=100;
    puts("workspace-log: PASS sustained presentation defers until idle, rolling saves and pending exit");
    count=0;
    assert(workspace_log_start() && !defer_snapshot && !deferred_checks);
    ticks=due;periodic_attempt();
    assert(checkpoint==1 && workspace_log_stop());
    snapshot_bytes=SRVROS_BOOTLOG_CAPACITY;assert(save("wide.log"));assert(find(path)->node.size==SRVROS_BOOTLOG_CAPACITY);
    snapshot_bytes=8;
    count=0;
    idle_mask=POWER_IDLE_MASK;
    assert(workspace_log_start_pro121_events() && workspace_log_stop() && !capture_starts);
    idle_mask=POWER_IDLE_BROADWELL_MASK;
    power_enabled=false;
    assert(workspace_log_start_pro121_events() && workspace_log_stop() && !capture_starts);
    power_enabled=true;
    assert(workspace_log_start_pro121_events() && workspace_log_stop());
    assert(capture_starts==1 && !capture_stops);
    capture_allowed=true;
    assert(workspace_log_start_pro121_events() && pro121_capture_owned);
    assert(!workspace_log_start_pro121_events() && pro121_capture_owned);
    mounted=false;assert(!workspace_log_stop() && !pro121_capture_owned);mounted=true;
    assert(workspace_log_start_pro121_events() && workspace_log_stop());
    assert(workspace_log_start() && workspace_log_stop());
    assert(capture_starts==3 && capture_stops==2);
    idle_mask=0;
    test_wifi_replug_continuation();
    count=0;started=false;
    unsigned prior=writes;
    assert(workspace_log_start_pro112_home() && !started && !workspace_log_active());
    assert(writes==prior+1 && snapshot_limit==BOOTLOG_EXTENDED_CAPTURE_CAPACITY);
    strcpy(first,directory);
    ticks+=1500;
    assert(!ready(NULL) && !activated(NULL) && workspace_log_quiesce(10000));
    assert(workspace_log_stop() && !strcmp(first,directory) && writes==prior+2);
    puts("PASS Pro11,2 boot and exit in one session without a live USB writer");
    test_s3_receipt(false);
    test_s3_receipt(true);
    puts("workspace-log-cadence: PASS original1000ticks/64KiB/two-slot bounds, delayed-write drift prevented, overrun skips catch-up, failure stops");
    puts("workspace-log: PASS gated writes/readback, collision-safe sessions, periodic readiness, open-file refusal, corruption/sync failure, stop before unmount");
}

void process_capture_write_snapshot(struct capture_write_snapshot *out) {*out=(struct capture_write_snapshot){0};}

void sync_timing_snapshot(struct sync_timing_snapshot *out){*out=sync_fixture;}
void sync_commit_wait_snapshot(struct commit_wait_snapshot *out){*out=(struct commit_wait_snapshot){0};}

void scheduler_print_launch_trace(void){assert(!depth);launch_trace_prints++;}
