/* CPU0 serializes the transfer. The alternate policy trusts cooperating
 * clients after checkout. PMM_FRAME_DMA tags track allocations, they do
 * not prevent a foreign DMA access or constitute a broker pin. */
static struct {
    enum handback_case fault;
    struct early_pair bound;
    struct display_access_token old, token;
    struct kernel_start start;
    struct p121_snapshot queue;
    uint64_t groups[4], tickets[2];
    unsigned runs, grants[2];
    bool active;
} home;
static bool bound_runs(void) {
    const struct early_pair *p=&boot.pair;
    if(memcmp(p->physical,home.bound.physical,sizeof p->physical) ||
       memcmp(p->cpu,home.bound.cpu,sizeof p->cpu) ||
       memcmp(p->bytes,home.bound.bytes,sizeof p->bytes))return false;
    for(unsigned i=0;i<home.runs;i++) {
        uint64_t a=p->physical[i/3][i%3];
        if(!pmm_frames_have_tag(a,pages[i],PMM_FRAME_DMA) ||
           p->cpu[i]!=pmm_phys_to_virt(a) || p->bytes[i]!=pages[i]*4096ull)return false;
    }
    return true;
}
static bool take_image(unsigned b) {
    if(home.runs!=b*3 || (b?!home_held(&boot.pair):!trusted(false)))return false;
    for(unsigned n=0;n<3;n++) {
        if(b && n==1 && home.fault==HB_SECOND_FAILED)return false;
        unsigned i=home.runs;
        uint64_t a=pmm_alloc_frames_tagged(pages[i],PMM_FRAME_DMA),bytes=pages[i]*4096ull;
        if(!a || a%4096 || a<1ull<<32 || a>(1ull<<39)-bytes)return false;
        if(b ? a<boot.post.held.end[0] :
           (a<boot.post.held.start[0] || a+bytes>boot.post.held.end[0]))return false;
        for(unsigned j=0;j<i;j++) {
            uint64_t other=home.bound.physical[j/3][j%3];
            if(a<other+home.bound.bytes[j] && other<a+bytes)return false;
        }
        home.bound.physical[b][n]=boot.pair.physical[b][n]=a;
        home.bound.bytes[i]=boot.pair.bytes[i]=bytes;
        home.bound.cpu[i]=boot.pair.cpu[i]=pmm_phys_to_virt(a);
        ++home.runs;
    }
    return bound_runs();
}
bool boot_image_held(const struct early_pair *p) {
    return p==&boot.pair && boot.post.single && !boot.post.revoked && !home.active &&
        home.runs==3 && trusted(false) && bound_runs();
}

/* Compare the ring itself. Never import the old exclusion proof. */
static bool queue_unchanged(void) {
    struct p121_snapshot q;
    const struct p121_snapshot *old=&home.queue;
    return snapshot(&sim,&q) && q.protected && q.serial==old->serial &&
        q.first==old->first && q.pages==old->pages && q.backing_first==old->backing_first &&
        q.backing_pages==old->backing_pages && !memcmp(q.words,old->words,sizeof q.words);
}
static bool home_held(const struct early_pair *p) {
    const struct evidence *s=&provider.current;
    return p==&boot.pair && home.active && boot.state==ACQUIRING && !boot.lost &&
        boot.post.single && boot.post.revoked && !provider.post.sequence &&
        !s->grants[0] && !s->grants[1] && home.grants[0]==HANDOFF_ALL && home.grants[1]==HANDOFF_ALL &&
        entry.exited && entry.boot_id==home.start.boot_id && entry.kernel_entry==home.start.kernel_entry &&
        home.token.epoch!=home.old.epoch && display_access_pinned(&home.token) &&
        display_access_pinned(&p->token) && !display_access_held(&home.old) &&
        boot.count==4 && !memcmp(boot.groups,home.groups,sizeof home.groups) &&
        groups_held(false) && inventory_matches() && prerequisites() && intel_bdw_bcs_port_sealed() &&
        s->sole_cpu && s->audio_idle && s->irqs_owned && s->unchanged_remappers &&
        s->wifi_fenced && s->ssd_reserved && s->ahci_running && s->usb_unchanged && s->psr_unchanged &&
        queue_unchanged();
}
static bool home_checkpoint(const struct early_pair *p,enum boundary point,unsigned index) {
    if(home.runs!=6 || !home_held(p) || !bound_runs())return false;
    if((home.fault==HB_LOST_LEASE && point==PRESENT && index==1) ||
       (home.fault==HB_RESTORE_LOSS && point==RESTORE && !index))
        assert(notify_loss(p->token.epoch));
    return home_held(p);
}
static bool home_publish(const struct early_pair *p,unsigned frame) {
    if(!home_held(p) || frame>=6 || frame!=boot.presented)return false;
    unsigned next=frame%2;
    if(home.fault==HB_REUSE && frame==2)home.tickets[next]=1;
    if(home.tickets[next] || home.tickets[1-next]!=frame)return false;
    home.tickets[next]=frame+1;
    return true;
}
static bool home_retired(const struct early_pair *p,unsigned frame,unsigned retired) {
    if(!home_held(p) || frame>6 || frame!=boot.presented || retired!=frame+1 ||
       home.tickets[frame%2]!=(frame==6?0:retired) || home.tickets[1-frame%2]!=frame)return false;
    home.tickets[1-frame%2]=0;
    ++boot.presented;
    return true;
}
static bool transfer_owner(void) {
    if(!boot_image_held(&boot.pair) || !checkout_storage(BEFORE_REVOKE))return false;
    storage.closed=true;
    home.old=boot.pair.token;
    home.queue=provider.current.snapshot;
    home.queue.exclusion=(struct p121_exclusion){0};
    home.start=entry;
    boot.post.revoked=true;
    provider.post=(struct post_provider){0};
    provider.current.grants[0]=0;
    /* No callbacks or concurrent workers across this serialized transition. */
    if(!release_display() || !display_access_acquire(0x122,&boot.pair.token) ||
       !display_access_pin(&boot.pair.token))return false;
    home.token=boot.pair.token;
    while(boot.count) {
        if(!pci_claim_release(boot.claims+boot.count-1))return false;
        --boot.count;
    }
    if(!open_groups(&provider,false))return false;
    for(unsigned i=0;i<4;i++) {
        if(boot.groups[i]==boot.post.held.id.claims[i])return false;
        home.groups[i]=boot.groups[i];
    }
    home.grants[0]=home.grants[1]=HANDOFF_ALL; /* Independent cooperative assumption. */
    home.active=true;
    assert(!trusted(false) && !boot_image_held(&boot.pair) && !notify_loss(home.old.epoch));
    switch(home.fault) {
    case HB_STALE_BOOT:++entry.boot_id;break;
    case HB_STALE_TOKEN:home.token=home.old;break;
    case HB_STALE_GROUP:home.groups[3]=boot.post.held.id.claims[3];break;
    case HB_QUEUE_DRIFT:sim.enabled=!sim.enabled;break;
    case HB_MISSING_OWNER:home.grants[1]=0;break;
    default:break;
    }
    return home_held(&boot.pair) && bound_runs() && boot_return_intact(&boot.pair,home.fault);
}
static enum result handback_once(enum handback_case f) {
    home.fault=f;
    switch(f) {
    case HB_NO_PROVIDER:problem=OBSERVATION;break;
    case HB_NO_SSD_ROUTE:problem=NO_ROUTE;missing=PRIVATE_A;route=18;break;
    case HB_NO_DRAIN:problem=NO_DRAIN;break;
    case HB_MISSING_ACK:problem=NO_GLOBAL;break;
    default:break;
    }
    enum result status=start_owner(entry,&provider,true);
    if(status!=ACQUIRING)return status;
    if(!take_image(0) || !boot_round_trip(&boot.pair,f))return retain();
    if(f==HB_EXPIRED)assert(notify_loss(boot.pair.token.epoch));
    if(!transfer_owner() || !take_image(1) || !home_checkpoint(&boot.pair,START,1) ||
       !run_desktop(&boot.pair,MOVE) || boot.presented!=7 || home.tickets[0] || home.tickets[1])
        return retain();
    if(f==HB_FINAL_LOSS)assert(notify_loss(boot.pair.token.epoch));
    if(!home_checkpoint(&boot.pair,RELEASE,0) || !close_desktop(&boot.pair) ||
       !home_held(&boot.pair) || !bound_runs() || !release_display())return retain();
    home.active=false;
    return boot.state=RESTORED;
}
static void check_handback(enum handback_case f) {
    enum result result=handback_once(f);
    check_seed_stop(f);
    assert(!legacy_stores && prerequisites() && !boot.domain.generation && !boot.maps);
    unsigned runs=f==HB_CLEAN || f>=HB_LOST_LEASE?6:f==HB_SECOND_FAILED?4:
        f>=HB_PARTIAL?3:0;
    unsigned frames=f==HB_CLEAN || f==HB_FINAL_LOSS?7:f==HB_RESTORE_LOSS?6:
        f==HB_REUSE?2:f==HB_LOST_LEASE?1:0;
    if(home.runs!=runs || boot.presented!=frames)fprintf(stderr,"state=%u runs=%u presented=%u active=%u revoked=%u\n",result,home.runs,boot.presented,home.active,boot.post.revoked);
    assert(home.runs==runs && boot.presented==frames && bound_runs());
    assert(pmm_free_frames()==(runs==6?0:runs==4?2760:runs==3?4160:8320));
    assert(!early_held(&boot.pair) && !boot_image_held(&boot.pair));
    if(f==HB_CLEAN) {
        assert(result==RESTORED && display_access_allowed() && groups_held(false));
        assert(storage.closed && storage.received==CHECKOUT_PHASES && !storage.lost);
    } else if(f==HB_NO_PROVIDER || f==HB_NO_SSD_ROUTE) {
        assert(result==DECLINED && !boot.count && !sim.writes && display_access_allowed());
    } else {
        assert(result==QUARANTINE && boot.count==4 && display_access_pinned(&boot.pair.token));
        for(unsigned i=0;i<4;i++)assert(pci_claim_state(boot.claims+i)==PCI_QUARANTINED);
    }
    if(f==HB_NO_DRAIN)assert(!boot.post.drain && !sim.writes);
    if(f==HB_MISSING_ACK)assert(boot.post.drain && !boot.post.completion && sim.writes==6);
    if(f==HB_EXPIRED || f==HB_LOST_LEASE || f==HB_RESTORE_LOSS || f==HB_FINAL_LOSS)
        assert(boot.lost);
    if(f==HB_REUSE)assert(home.tickets[0]==1 && home.tickets[1]==2);
    if(f==HB_CLEAN || f>=HB_STALE_BOOT)assert(boot.post.revoked && !provider.post.sequence);
}
#include "ssd_test.h"

static int handback_suite(void) {
    for(unsigned q=0;q<2;q++) {
        enabled=q;
        source_suite();
        for(unsigned f=0;f<HB_COUNT;f++) {
            pid_t child=fork();
            assert(child>=0);
            if(!child) {check_handback(f);_exit(0);}
            int status;
            assert(waitpid(child,&status,0)==child);
            if(!WIFEXITED(status) || WEXITSTATUS(status)) {
                fprintf(stderr,"handback queue %u case %u failed\n",q,f);
                abort();
            }
        }
        printf("PASS BCS %s, protected A and return, new owner, A/B six flips and return, %u faults refused or retained\n",
               enabled?"enabled-empty":"disabled",HB_COUNT-1);
        fflush(stdout);
    }
    return 0;
}
