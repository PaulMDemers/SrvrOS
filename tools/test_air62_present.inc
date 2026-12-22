/* Link the real display broker and simulate a foreground process root. */
bool vmm_diagnostic_sole_kernel_root(uint64_t root){return irq_off&&root==1&&!client_root&&root_now==1;}
bool vmm_kernel_root_current(uint64_t root){return irq_off&&root==1&&root_now==1;}
void vmm_switch_address_space(uint64_t root){assert(irq_off);root_now=root;}
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa){assert(va==FB);*pa=APERTURE;return true;}
bool scheduler_io_begin(void){assert(!held);held=true;return true;}
void scheduler_io_end(void){assert(held);held=false;}
void scheduler_io_checkpoint(void){
    assert(held&&root_now==2&&!broker_callback&&flip_arms==flip_latches);
    assert(!display_present_owned_staging(7));
}
uint64_t service_window_test_irq_save(void){assert(!irq_off);irq_off=true;return 512;}
void service_window_test_irq_restore(uint64_t f){assert(irq_off&&f==512);irq_off=false;}
void console_set_graphics_framebuffer(struct limine_framebuffer *fb){(void)fb;abort();}
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag tag){
    assert(tag==PMM_FRAME_GENERAL && n==(1440*900+1023)/1024);
    return scenario("no-staging")?0:0x30000000;
}
void pmm_free_frame_range(uint64_t pa,uint64_t n){assert(pa==0x30000000&&n&&!freed);freed=true;}
static uint64_t mount_owner;
uint64_t workspace_mount_hold_acquire(void){assert(!mount_owner);return mount_owner=1;}
bool workspace_mount_hold_valid(uint64_t h){return h && h==mount_owner;}
bool workspace_mount_hold_release(uint64_t h){assert(h==1 && mount_owner==h);mount_owner=0;return true;}
bool workspace_sync(void){return true;}

#include <srvros/mouse.h>
struct scheduler_wait_queue;
void scheduler_wake_all(struct scheduler_wait_queue *q){(void)q;}
void process_file_poll_wake(void){}

/* Mirror alloc_process_lifetime: one kernel-launched root per token. */
static unsigned issued,live_tokens,roots,revoked;
uint64_t process_lifetime_create(void){
    assert(!irq_off && issued<16);
    unsigned token=1u<<issued++;
    live_tokens|=token;
    return token;
}
static bool reserve_root(uint64_t token){
    assert(!irq_off && (live_tokens&token) && !(revoked&token));
    if(roots&token)return false;
    roots|=token;
    return true;
}
int64_t process_lifetime_spawn(uint64_t token,const char *path,const char *args){
    assert(!strcmp(path,"/init") && !strcmp(args,"--system"));
    return reserve_root(token)?42:-1;
}
bool process_set_reaper(uint64_t pid){return pid==42;}
bool process_wait_startup(uint64_t pid,uint64_t timeout){
    return pid==42 && timeout && (sessions.number==1 || !scenario("again-init"));
}
bool process_lifetime_revoke(uint64_t token){
    assert(!irq_off && (live_tokens&token) && !(revoked&token));
    revoked|=token;
    return true;
}
bool process_lifetime_drain(uint64_t token){
    assert(revoked&token);
    return !scenario("again-drain") || sessions.number==1;
}
bool process_lifetime_status(uint64_t token,struct process_lifetime_status *state){
    *state=(struct process_lifetime_status){.revoked=true};
    return (revoked&token)!=0;
}
bool process_lifetime_release(uint64_t token){
    assert(revoked&token);
    live_tokens&=~token;
    return true;
}
void scheduler_yield(void){assert(false);}
static bool desk_client(void){
    assert(irq_off && root_now==1 && display_present_available() && !live_tokens);
    irq_off=false;
    bool ok=desk_launch();
    assert(!live_tokens || desk.failed);
    irq_off=true;
    return ok;
}
bool process_lifetime_run(uint64_t token,const char *path,const char *args,unsigned *status){
    assert(!strcmp(path,"/fat/bin/deskd"));
    assert(!strcmp(args,sessions.temporary?"--air62-reopen-ram":
        sessions.number>1?"--air62-reopen":"--air62-present"));
    if(!reserve_root(token))return false;
    client_root=true;root_now=2;
    if(scenario("overdue"))ticks+=55000001;
    else ticks+=15000000; /* Longer than the hardware setup budget. */
    bool ok=display_present_begin(7);
    if(ok){
        assert(!display_present_can_write(8) && !display_present_frame(8));
        assert(display_present_owned_staging(7)->address==staging);
        if(scenario("ok")) {
            assert(display_present_brightness(8,40)==-1);
            assert(display_present_brightness(7,0)==50);
            assert(display_present_brightness(7,45)==45);
        }
        unsigned frames=scenario("sustain")?4102:6;
        for(unsigned n=0;n<frames && ok;n++){
            if(n && n%1000==0)ticks+=40000000;
            if(n==3 && scenario("stalled"))ticks+=55000001;
            if(n==3 && scenario("renew"))ticks+=30000000;
            if(n==4 && scenario("renew"))ticks+=35000000;
            unsigned x=n==0?0:n==1?127:n==2?1439:(n%10)*128;
            unsigned y=n==0?0:n==1?7:n==2?899:(n%100)*8;
            unsigned w=n==0?1440:n==1?512:1,h=n==0?900:n==1?280:1;
            for(unsigned j=y;j<y+h;j++)for(unsigned i=x;i<x+w;i++)staging[j*1440+i]=n+1;
            struct mouse_event e;
            if(n==0 && !scenario("wheel")) {
                mouse_inject_trackpad_scroll(1,0,0,0,0);
                ticks+=10;
            }
            mouse_inject_trackpad_scroll(1,0,0,scenario("wheel")?1:0,n&1);
            ticks+=20;
            assert(mouse_scan(&e));
            ticks+=scenario("stale")?250001:50;
            display_present_damage(x,y,w,h);
            if(n==3 && scenario("guard"))dma[TILE_PAGES*1024]^=1;
            ok=display_present_frame(7);
        }
        if(ok)ok=display_present_end(7);
    }
    assert(root_now==2&&!irq_off);
    root_now=1;client_root=scenario("leak");
    *status=0;
    return ok&&!scenario("client-error");
}

static bool running_input;
static struct air62_counts counts;
void air62_input_begin(void) {
    assert(!running_input);
    counts=(struct air62_counts){0};
    running_input=true;
}
void air62_input_poll(enum air62_site site) {
    assert(site==AIR62_WAIT && running_input && held && root_now==1 && irq_off &&
           broker_callback && flip_arms==flip_latches+1 && surface);
    counts.waits++;
}
struct air62_counts air62_input_end(void) {
    assert(running_input);
    running_input=false;
    counts.scans=counts.uploads=motion_draws;
    counts.during_wait=counts.served=counts.rearmed=motion_draws;
    return counts;
}

int backlight_air62_percent(const struct display_access_token *owner,unsigned value){
    assert(irq_off && broker_callback && root_now==1 && display_access_pinned(owner));
    return value?(int)value:50;
}
int backlight_percent(unsigned value){assert(!value && display_access_allowed());return 50;}
int smc_air62_slider(int level){assert(level==-1);return -2;}
void smc_battery_status(struct battery_service_status *b){
    b->state=BATTERY_SERVICE_ACTIVE;
    b->flags=BATTERY_CACHE_VALID|BATTERY_CACHE_AC_PRESENT|
        (scenario("stale-power")?BATTERY_CACHE_STALE:BATTERY_CACHE_FRESH);
}
void smc_status(struct srv_smc_status *s){s->state=SRV_SMC_ACTIVE;s->flags=SRV_SMC_FAN_VALID;}
void thermal_status(struct srv_thermal_status *s){s->state=SRV_THERMAL_ACTIVE;s->flags=SRV_THERMAL_CORE_VALID;}
void audio_status(struct srv_audio_status *s){s->state=SRV_AUDIO_READY;}
