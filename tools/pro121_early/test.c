#include <sys/wait.h>
#include <unistd.h>
#include "dma_fixture.h"
#include "owner.h"
#include "../pro121_pipeline_fixture.h"

/* Synthetic, reserved AHCI pages follow the existing SSD host fixture.
 * Never dereference them or inspect command/FIS contents. */
enum { COMMAND_LIST=0x3100000, RECEIVED_FIS=0x3102000 };
static struct platform {
    unsigned gsts, ahci[7], buses[26], command[26];
    uint64_t list, fis;
} current, initial;
static unsigned late[26];

static void setup(void) {
    memory_setup();
    enum {LOW=1<<20,N=LOW+12288};
    static uint8_t mem[(N-LOW)*4096] __attribute__((aligned(4096))), used[N/8],tags[N];
    hhdm=(uintptr_t)mem-0x100000000ull;
    bitmap=used;frame_tags=tags;frame_count=N;free_count=0;
    memset(tag_counts,0,sizeof tag_counts);
    memset(used,255,sizeof used);memset(tags,PMM_FRAME_RESERVED,sizeof tags);
    tag_counts[PMM_FRAME_RESERVED]=N;
    for(unsigned n=0;n<6;n++) for(unsigned i=0;i<pages[n];i++) {
        unsigned j=LOW+2048*n+i;
        bitmap_set(j,false);set_frame_tag(j,PMM_FRAME_FREE);
    }
    assert(pmm_free_frames()==8320);
    char line[256];
    assert(fgets(line,sizeof line,stdin));
    unsigned *a=current.ahci;
    assert(sscanf(line,"%x %u %u %u %u %u %u %u",&current.gsts,a,a+1,a+2,a+3,a+4,a+5,a+6)==8);
    current.list=COMMAND_LIST;
    current.fis=RECEIVED_FIS;
    device_count=0;
    while(fgets(line,sizeof line,stdin)) {
        unsigned b,d,f,id,rev,h;
        assert(device_count<26 && sscanf(line,"%x:%x.%x %x %x %x %x %x %x",
            &b,&d,&f,&id,&rev,&h,current.buses+device_count,
            current.command+device_count,late+device_count)==9);
        struct pci_device *dev=&devices[device_count];
        *dev=(struct pci_device){.bus=b,.device=d,.function=f,.device_id=id>>16,.vendor_id=id&65535,.header_type=h};
        dev->class_code=rev>>24;dev->subclass=rev>>16;dev->prog_if=rev>>8;dev->revision=rev;
        ++device_count;
    }
    assert(device_count==26 && devices[1].device_id==0x162b && requester_id(devices+18)==0x400);
    assert(current.command[7]==6 && late[7]==0x406);
    initial=current;
    memcpy(expected,devices,sizeof expected);
}
static bool enabled;
static unsigned omit;
static struct simulation sim;
static enum fault pipeline_fault;
static unsigned engine;
#include "ssd_source.h"
#include "post_fixture.h"


/* PCI claims would suppress an attempted late Wi-Fi fence. The active
 * SSD and disabled translation must also predate the claims. */
static bool prerequisites(void) {
    static const unsigned running[]={1,1,1,1,1,1,0};
    return !legacy_stores && !memcmp(&initial,&current,sizeof current) &&
           current.command[1]==7 && current.command[2]==6 && current.command[3]==6 &&
           requester_id(devices+17)==0x300 && current.command[17]==2 &&
           requester_id(devices+18)==0x400 && current.command[18]==6 &&
           current.gsts==0x41000000 && !memcmp(current.ahci,running,sizeof running) &&
           pmm_frames_have_tag(current.list,1,PMM_FRAME_RESERVED) &&
           pmm_frames_have_tag(current.fis,1,PMM_FRAME_RESERVED);
}
static bool continuous(void *ctx,uint64_t epoch,uint64_t ticket) {
    return reserved(false) && held(ctx,epoch,ticket);
}
static void sample(struct source *src,const struct display_access_token *token,const uint64_t *groups) {
    sim=(struct simulation){.epoch=token->epoch,.plane=true,.enabled=enabled,
        .selector=0x01000012,.fault=pipeline_fault,.index=engine};
    src->traffic=(struct p121_model_io){&sim,clock_us,continuous,read_word,select_bank,
        block,peer,snapshot,progress,issue,release,pause_step};
    struct evidence *s=&src->current;
    provide_post(&src->post,token->epoch,groups);
    *s=(struct evidence){.epoch=token->epoch,
        .grants={HANDOFF_ALL,HANDOFF_ALL},.sole_cpu=true,.audio_idle=true,.irqs_owned=true,
        .unchanged_remappers=true,.wifi_fenced=true,.ssd_reserved=true,.ahci_running=true,
        .usb_unchanged=true,.psr_unchanged=true
    };
    if(boot.post.single)s->grants[1]=0;
    assert(snapshot(&sim,&s->snapshot));
    memcpy(s->groups,groups,sizeof s->groups);
    struct p121_snapshot *q=&s->snapshot;
    switch(omit) {
    case 0:break;
    case 1: /* Observation alone, including valid ring and full inventory. */
        q->exclusion=(struct p121_exclusion){0};
        s->grants[0]=s->grants[1]=0;
        break;
    case 2:q->exclusion.firmware=0;break;
    case 3:q->exclusion.proxy=0;break;
    case 4:q->exclusion.peer=0;break;
    case 5:q->exclusion.submission=0;break;
    case 6:q->exclusion.engines^=16;break;
    case 7:q->words[4][0]=8;break;
    case 8:q->words[4][2]=0x03ef0000;break; /* Haswell */
    case 9:q->words[0][3]=1;break;
    case 10:q->pages--;break;
    case 11:q->backing_first++;break;
    case 12:q->protected=false;break;
    case 13:q->exclusion.root+=4096;break;
    case 14:s->wifi_fenced=false;break;
    case 15:s->ssd_reserved=false;break;
    case 16:s->ahci_running=false;break;
    case 17:s->audio_idle=false;break;
    case 18:s->usb_unchanged=false;break;
    case 19:s->psr_unchanged=false;break;
    case 20:s->unchanged_remappers=false;break;
    case 21:s->sole_cpu=false;break;
    case 22:s->irqs_owned=false;break;
    case 23:s->epoch--;break;
    case 24:q->exclusion.epoch--;break;
    default:
        if(omit<29)s->groups[omit-25]--;
        else s->grants[(omit-29)/5]^=1u<<((omit-29)%5);
    }
}

enum change { NONE, TRANSIENT, CHANGE_QUEUE, CLAIM_LOSS, INVENTORY, LATE_AUDIO, SSD_CHANGED, REPLACE_HOLD,
              WAKE_PULSE, ROUTE_LOSS, DUPLICATE_TICKET, EARLY_REUSE, MISSING_RETIRE };
struct injection { enum boundary point; unsigned index; enum change fault; };
static struct injection cut;
static unsigned fired;
static void rivals(void) {
    struct pci_claim other={0};
    for(unsigned i=0;i<26;i++) {
        struct pci_device alias=devices[i];
        const struct pci_device *one=&alias;
        assert(!pci_claim_open(&other,&one,1));
        ecam_available=false;
        pci_write_config32(one,0x10,123);
        pci_write_config16(one,4,6);
        pci_write_config8(one,0x41,1);
        assert(!legacy_stores);
        if(alias.bus<=4) {
            ecam_available=true;
            pci_write_config32(one,0x10,123);
            pci_write_config16(one,4,6);
            pci_write_config8(one,0x41,1);
            assert(!pci_read_config32(one,0x10) && !pci_read_config16(one,4) &&
                   !pci_read_config8(one,0x41));
        }
    }
    ecam_available=false;
}
static void event(enum boundary point,unsigned index) {
    uint64_t epoch=boot.pair.token.epoch;
    assert(!notify_loss(epoch-1) && !display_access_enter());
    assert(acquire(entry,boot.source,MOVE)==DECLINED && boot.state==ACQUIRING);
    assert(!intel_bdw_bcs_port_claim(&cut));
    if(point==CLAIM && index==3)rivals();
    if(point==START && index==1) {
        struct early_pair copy=boot.pair;
        assert(!early_held(&copy) && !close_desktop(&copy));
        assert(!display_access_release(&copy.token,true));
    }
    if(cut.fault==NONE || cut.point!=point || cut.index!=index)return;
    assert(++fired==1);
    struct p121_snapshot *q=&boot.source->current.snapshot;
    switch(cut.fault) {
    case WAKE_PULSE: {
        /* Firmware asserted and released forcewake between reads. */
        struct post_provider *src=&boot.source->post;
        assert(boot.post.first.request==0x10000);
        ++src->lease.generation[PLATFORM_WAKE];
        assert(!post_live(&boot.post,src));
        --src->lease.generation[PLATFORM_WAKE];
        assert(!post_live(&boot.post,src));
        break;
    }
    case ROUTE_LOSS:
        boot.source->post.lease.denied[OWNER_MEMORY]^=1u<<OTHER_PATHS;
        break;
    case DUPLICATE_TICKET: {
        assert(index==1 && pending(3));
        uint64_t stale=boot.flights[0];
        assert(dma_complete(&boot.domain,stale) && !dma_complete(&boot.domain,stale));
        break;
    }
    case EARLY_REUSE: {
        unsigned i=0;
        assert(index==1 && pending(3));
        assert(!dma_submit(&boot.domain,&boot.pools[i].backing,0,boot.pair.bytes[i],
                           DMA_TO_DEVICE,publish_run,&i) && pending(3));
        assert(notify_loss(epoch));
        break;
    }
    case MISSING_RETIRE:
        assert(index==2 && pending(3) && !early_retired(&boot.pair,2,2));
        boot.flights[3]=0;
        break;
    case TRANSIENT:
        assert(notify_loss(epoch)); /* All sampled bits remain unchanged. */
        break;
    case CHANGE_QUEUE:
        q->words[4][2]^=0x03eef000;q->words[4][3]^=0xf001;
        break;
    case CLAIM_LOSS:assert(pci_claim_quarantine(boot.claims+index%4));break;
    case INVENTORY:devices[25].device_id++;break;
    case LATE_AUDIO:current.command[7]=late[7];break;
    case SSD_CHANGED:current.fis=current.list;break;
    case REPLACE_HOLD:q->exclusion.submission++;break;
    default:abort();
    }
}
static void clean(void) {
    assert(boot.state==DECLINED && !boot.count && !boot.maps && !boot.domain.generation);
    assert(pmm_free_frames()==8320 && display_access_allowed() && intel_bdw_bcs_port_sealed());
    assert(!legacy_stores && !pci_claims);
}
static struct source provider={.prerequisites=prerequisites,.sample=sample,.event=event};
static void refusals(void) {
    unsigned *drift[]={current.command+17,current.command+18,current.ahci+5,
                       current.ahci+6,&current.gsts,current.buses+10};
    for(unsigned i=0;i<sizeof drift/sizeof *drift;i++) {
        *drift[i]^=i==0?4:1;
        assert(acquire(entry,&provider,MOVE)==DECLINED && !pci_claims && display_access_allowed());
        current=initial;
    }
    assert(display_access_enter());
    assert(acquire(entry,&provider,MOVE)==DECLINED);
    display_access_leave();
    clean();
    for(unsigned i=0;i<26;i++) {
        struct pci_claim other={0};
        const struct pci_device *d=devices+i;
        assert(pci_claim_open(&other,&d,1));
        assert(acquire(entry,&provider,MOVE)==DECLINED && pci_claim_state(&other)==PCI_CLAIMED);
        assert(pci_claim_release(&other));
        clean();
    }
    for(unsigned i=0;i<4;i++) {
        cut=(struct injection){CLAIM,i,TRANSIENT};
        fired=0;
        assert(acquire(entry,&provider,MOVE)==DECLINED && fired==1);
        clean();
    }
    cut=(struct injection){0};
    for(omit=1;omit<=38;omit++) {
        assert(acquire(entry,&provider,MOVE)==DECLINED);
        assert(!sim.blocks && !sim.writes);
        clean();
    }
    omit=0;
}
static void post_case(void) {
    entry.exited=problem!=NOT_EXITED;
    if(problem<NO_DRAIN) {
        assert(acquire(entry,&provider,MOVE)==DECLINED);
        assert(!sim.blocks && !sim.writes && !sim.release);
        clean();
        return;
    }
    pid_t child=fork();
    assert(child>=0);
    if(!child) {
        assert(acquire(entry,&provider,MOVE)==QUARANTINE);
        assert(sim.blocks==1 && !boot.maps && !boot.domain.generation && pmm_free_frames()==8320);
        assert(display_access_pinned(&boot.pair.token) && !legacy_stores);
        for(unsigned i=0;i<4;i++)assert(pci_claim_state(boot.claims+i)==PCI_QUARANTINED);
        if(problem<=SHORT_DRAIN || problem==LOST_DURING_DRAIN)
            assert(!sim.writes && !sim.samples && !sim.release);
        else if(problem>=NO_SECOND && problem<=CHANGED_RING)
            assert(sim.writes==6 && sim.release==1 && observations==2);
        else assert(sim.writes==6 && !sim.release);
        _exit(0);
    }
    int status;
    assert(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
}
static void post_matrix(void) {
    unsigned declined=0,quarantined=0;
    for(problem=OBSERVATION;problem<POST_END;problem++) {
        unsigned n=problem==OLD_GROUP?4:problem==NO_WRITER?WRITERS:
                   problem==SHORT_ARENA?2:problem==NO_BANK?8:problem==NO_ENGINE?5:1;
        bool matrix=problem==NO_ROUTE || problem==SHORT_DRAIN;
        for(missing=0;missing<(matrix?DESTINATIONS:n);missing++)
            for(route=0;route<(matrix?28u:1u);route++) {
                post_case();
                if(problem<NO_DRAIN)++declined;else ++quarantined;
            }
    }
    problem=POST_OK;
    printf("PASS post-exit %u refusals, %u quarantines, 28 routes x 7 destinations each side of block\n",
           declined,quarantined);
    fflush(stdout);
}
static void retirement_failure(enum fault cause,unsigned index) {
    pid_t child=fork();
    assert(child>=0);
    if(!child) {
        pipeline_fault=cause;
        engine=index;
        assert(acquire(entry,&provider,MOVE)==QUARANTINE);
        assert(sim.blocks==1 && boot.retirement.state==P121_RETAINED);
        assert(!boot.maps && !boot.domain.generation && pmm_free_frames()==8320);
        assert(display_access_pinned(&boot.pair.token) && !legacy_stores);
        for(unsigned i=0;i<4;i++)assert(pci_claim_state(boot.claims+i)==PCI_QUARANTINED);
        _exit(0);
    }
    int status;
    assert(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
}
static void trial(enum scenario scenario,struct injection fault) {
    /* Isolation models a fresh boot. Never reset a poisoned broker in place. */
    pid_t child=fork();
    assert(child>=0);
    if(!child) {
        cut=fault;
        fired=0;
        enum result result=acquire(entry,&provider,scenario);
        assert(fired==(fault.fault!=NONE));
        assert(!legacy_stores && pci_claims==4 && intel_bdw_bcs_port_sealed());
        unsigned retained=0;
        for(unsigned i=0;i<boot.maps;i++) {
            retained+=pages[i];
            assert(pmm_frames_have_tag(boot.pair.physical[i/3][i%3],pages[i],PMM_FRAME_DMA_PINNED));
        }
        assert(pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==retained &&
               pmm_free_frames()==8320-retained);
        if(scenario==MOVE && fault.fault==NONE) {
            assert(result==RESTORED && boot.maps==6 && retained==8320 && groups_held(true));
            assert(dma_domain_state(&boot.domain)==DMA_DRAINED && display_access_allowed());
            assert(boot.presented==7 && pending(0) && observations==2);
            assert(boot.queue.queue==(enabled?QUEUE_FIRMWARE:QUEUE_DISABLED));
        } else {
            assert(result==QUARANTINE && !display_access_allowed() &&
                   display_access_pinned(&boot.pair.token));
            assert(dma_domain_state(&boot.domain)==DMA_QUARANTINED && !dma_domain_close(&boot.domain));
            for(unsigned i=0;i<4;i++)
                assert(pci_claim_state(boot.claims+i)==PCI_QUARANTINED &&
                       !pci_claim_release(boot.claims+i));
            if(scenario>=PIXEL_LOSS) {
                unsigned active=0;
                for(unsigned i=0;i<6;i++)active+=!!boot.flights[i];
                assert(active==(scenario==EXIT_READER?3:6));
                assert(boot.presented==(scenario==EXIT_READER?6:scenario==DIRTY_READER?2:1));
            }
            assert(boot.maps==(fault.point==ATTACH?0:fault.point==MAP?fault.index+1:6));
        }
        assert(!early_held(&boot.pair) && acquire(entry,&provider,MOVE)==DECLINED && boot.state==result);
        _exit(0);
    }
    int status;
    assert(waitpid(child,&status,0)==child);
    if(!WIFEXITED(status) || WEXITSTATUS(status)) {
        fprintf(stderr,"queue %u scenario %u boundary %u index %u fault %u failed\n",
                enabled,scenario,fault.point,fault.index,fault.fault);
        abort();
    }
}
#include "handback.h"

int main(int argc,char **argv) {
    setup();
    entry=(struct kernel_start){.boot_id=8,.kernel_entry=90,.exited=true};
    if(argc==2 && !strcmp(argv[1],"--handback"))return handback_suite();
    assert(argc==1);
    for(unsigned q=0;q<2;q++) {
        enabled=q;
        refusals();
        post_matrix();
        for(unsigned e=0;e<5;e++) {
            retirement_failure(MISSING_PIPE,e);
            retirement_failure(MISSING_MEMORY,e);
        }
        retirement_failure(STALE,0);
        retirement_failure(UNCERTAIN,4);
        retirement_failure(NO_REOPEN,0);
        trial(MOVE,(struct injection){0});
        for(unsigned n=BIND_LOSS;n<=EXIT_READER;n++)trial(n,(struct injection){0});
        for(unsigned i=0;i<6;i++)trial(MOVE,(struct injection){MAP,i,TRANSIENT});
        for(unsigned i=0;i<4;i++)trial(MOVE,(struct injection){MAP,i,CLAIM_LOSS});
        const struct injection more[]={
            {ATTACH,0,TRANSIENT},{START,0,TRANSIENT},{START,1,INVENTORY},
            {PRESENT,1,CHANGE_QUEUE},{PRESENT,2,REPLACE_HOLD},{PRESENT,3,TRANSIENT},
            {RESTORE,0,TRANSIENT},{RESTORE,1,TRANSIENT},{DRAIN,0,TRANSIENT},
            {RELEASE,0,TRANSIENT},{MAP,5,LATE_AUDIO},{PRESENT,4,SSD_CHANGED},
            {PRESENT,2,WAKE_PULSE},{RESTORE,1,ROUTE_LOSS},{RELEASE,0,WAKE_PULSE},
            {PRESENT,1,DUPLICATE_TICKET},{PRESENT,1,EARLY_REUSE},{PRESENT,2,MISSING_RETIRE}
        };
        for(unsigned i=0;i<sizeof more/sizeof *more;i++)trial(MOVE,more[i]);
        printf("PASS BCS %s, pre-attach refusals, six flips and return, 8320 pins, 13 pipeline and 39 DMA/display quarantines\n",
               enabled?"enabled-empty":"disabled");
        fflush(stdout);
    }
    return 0;
}
