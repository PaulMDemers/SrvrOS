#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_bdw_rcs_seed.h>
#include <srvros/intel_bdw_render.h>

enum fault { GOOD, LOST, PTE, BANK, EXCLUSIVE, IO, STALE, NO_POLICY, NO_SAVE, NO_MARKER, TORN,
             WRONG_EVENT, WRONG_EPOCH, WRONG_HWSP, BAD_TIME, BAD_RESTORE, LATE,
             TAMPER, DIRTY, DAMAGE, REPLAY, BAD_ROOT, LOST_SOURCE, CHANGED_DESC, REGRESS };
static struct bdw_seed_source src;
static struct bdw_seed_trial trial;
static struct bdw_seed_image original,device;
static struct scanout_interval parent,loan;
static unsigned grants,guards,ptes,banks,ops,writes,submits,at;
static uint64_t tick;
static enum fault fault;
static bool failed;

static bool step(enum fault which,unsigned n)
{
    assert(!failed);
    return !(failed=(fault==which && n==at));
}
static bool held(const struct bdw_seed_source *s)
{
    assert(s==&src && s->owner==&device && s->consumer==&trial && trial.self==&trial);
    return step(LOST,++guards);
}
static uint64_t exclusive(const struct bdw_seed_source *s,uint64_t pa)
{
    assert(s==&src && pa>=0x8f041000 && pa<0x8f05b000 && !(pa&4095));
    assert(bdw_seed_used((pa-0x8f041000)/4096));
    return ++grants==at && fault==EXCLUSIVE ? (grants%2 ? 0 : 42) : 41;
}
static uint64_t now(void *owner)
{
    assert(owner==&device && !failed);
    if (fault==REGRESS && writes) return tick-1;
    return ++tick;
}
static unsigned offset(uint32_t index)
{
    assert(index>=12352 && index<12378 && index<BDW_RENDER_FIRST);
    return index-12352;
}
static bool pte(void *owner,uint32_t index,uint64_t *value)
{
    assert(owner==&device && !failed);
    *value=0x8f041001ull+offset(index)*4096ull;
    if (++ptes==at && fault==PTE) *value^=4096;
    return true;
}
static bool bank(void *owner,unsigned n,uint32_t *value)
{
    assert(owner==&device && !failed && n==banks%8);
    if (fault==CHANGED_DESC && banks==15) trial.descriptor^=4096;
    *value=(++banks==at && fault==BANK)?0x40600000:0x40400000;
    return true;
}
static bool load(void *owner,uint32_t index,uint32_t *out)
{
    unsigned i=offset(index);
    assert(owner==&device && bdw_seed_used(i));
    if (!step(IO,++ops)) return false;
    memcpy(out,device.page[i],4096);
    if (fault==DIRTY && ops==25) out[0]^=1;
    return true;
}
static bool store(void *owner,uint32_t index,const uint32_t *in)
{
    unsigned i=offset(index);
    assert(owner==&device && bdw_seed_used(i) && trial.retained);
    assert(writes<48 && (writes<24 ? !submits : submits==1));
    unsigned j=writes<24?writes:47-writes;
    assert(i==(j<2?j:j+2));
    memcpy(device.page[i],in,4096);
    if (++writes==48 && fault==BAD_RESTORE) device.page[i][1023]^=1;
    return step(IO,++ops);
}
static bool sync_image(void *owner)
{
    assert(owner==&device && (writes==24 || writes==48));
    if (fault==DAMAGE && writes==24) device.page[7][9]^=4096;
    return step(IO,++ops);
}
static bool run(const struct bdw_seed_source *s,uint64_t desc,uint32_t hwsp,struct bdw_seed_event *event)
{
    assert(s==&src && trial.issued && trial.retained && !submits++ && writes==24);
    assert(hwsp==0x3041000 && desc==0x20304612dull);
    const uint32_t *ring=device.page[0],*batch=device.page[4],*state=device.page[7];
    assert(ring[0]==0x7a000004 && ring[1]==0x11050a1 && ring[2]==0x3045200 && !ring[3]);
    assert(((uint64_t)ring[5]<<32|ring[4])==s->config.marker);
    assert(batch[0]==0x04000000 && batch[1]==0x12400002 && batch[2]==0xb118 &&
        batch[3]==0x3045100 && batch[7]==0x40600000 && batch[8]==0x7a000004 &&
        batch[9]==0x100020 && batch[16]==0x3045140 && batch[20]==batch[3]);
    assert(state[7]==24 && state[9]==0x3040000 && state[27]==0x3044002 &&
        state[29]==0x5c0 && state[68]==0x05000000);
    for (unsigned i=0;i<4;++i) assert(state[39+4*i]==0x75012000-i*4096);
    if (!step(IO,++ops)) return false;
    uint32_t *save=device.page[5];
    assert(!save[64] && !save[80] && !save[128] && !save[129]);
    if (fault!=NO_SAVE) save[64]=0x40400000;
    if (fault!=NO_POLICY) save[80]=0x40600000;
    if (fault!=NO_MARKER) save[128]=ring[4];
    if (fault!=TORN) save[129]=ring[5];
    if (fault==STALE) save[128]--;
    if (fault==TAMPER) trial.backup.page[7][3]^=1;
    if (fault==BAD_ROOT) src.root+=4096;
    if (fault==LOST_SOURCE) src.serial++;
    if (fault==REPLAY) device.page[4][7]^=1;
    event->descriptor=desc^(fault==WRONG_EVENT);
    event->hwsp=hwsp^(fault==WRONG_HWSP);
    event->epoch=s->epoch+(fault==WRONG_EPOCH);
    event->serial=s->serial;
    event->started=++tick;
    event->completed=++tick;
    event->retired=fault==BAD_TIME?tick:++tick;
    for (unsigned i=0;i<8;++i) event->restored[i]=0x40400000;
    if (fault==LATE) tick=src.deadline;
    return true;
}
static void exercise(enum fault f,unsigned pos)
{
    memset(&trial,0,sizeof(trial));
    device=original;
    if (loan.serial) scanout_interval_release(&loan); /* independent test boot */
    assert(scanout_interval_borrow_driver(&loan,&parent,&device,(struct scanout_space_range){12352,26}));
    src=(struct bdw_seed_source){.self=&src,.owner=&device,.root=0x1000,.epoch=3,
        .loan=&loan,.parent_serial=parent.serial,.serial=loan.serial,.deadline=10000,.generation=41,
        .config={.pdp0=0x7500f000,.marker=bdw_seed_marker(3,loan.serial),.context_id=2}};
    struct bdw_seed_io io={held,exclusive,now,pte,load,store,sync_image,bank,run};
    fault=f;at=pos;grants=guards=ptes=banks=ops=writes=submits=0;tick=1;failed=false;
    assert(intel_bdw_seed_execute(&trial,&src,io)==(f==GOOD));
    assert(!intel_bdw_seed_execute(&trial,&src,io));
    assert(trial.restored==(f==GOOD) && trial.retained==(f!=GOOD && writes!=0));
    if (f==GOOD) assert(writes==48 && submits==1 && trial.event.epoch==3 &&
        !memcmp(&device,&original,sizeof(device)));
    if (f==DIRTY || (f==EXCLUSIVE && at<=24)) assert(!writes);
    if (f==EXCLUSIVE && at<=24) assert(!ops);
    if (f==DAMAGE || f==CHANGED_DESC) assert(!submits);
    if (f>=STALE && f!=BAD_RESTORE && f!=DIRTY) assert(writes<=24);
}
static void private_flush_test(void)
{
    static struct bdw_private_flush b;
    static uint64_t pages[26][512];
    const uint64_t nonce=0x9856cafa17d9213bull;
    assert(!intel_bdw_private_flush_build(NULL,nonce));
    assert(!intel_bdw_private_flush_build(&b,0));
    assert(!intel_bdw_private_flush_build(&b,UINT64_MAX));
    assert(intel_bdw_private_flush_build(&b,nonce));
    assert(!intel_bdw_private_flush_valid(&b,nonce^1));
    unsigned end=BDW_PRIVATE_FLUSH_WORDS-8;
    for (unsigned j=0;j<BDW_PRIVATE_FLUSH_WORDS;j++) {
        b.words[j]^=1;
        assert(!intel_bdw_private_flush_valid(&b,nonce));
        b.words[j]^=1;
    }
    b.words[end+1]|=1u<<24;
    assert(!intel_bdw_private_flush_valid(&b,nonce));
    b.words[end+1]^=1u<<24;
    for (unsigned n=0;n<=end;n+=6) {
        const uint32_t *p=b.words+n;
        unsigned va=p[n==end?2:1], i=va/4096-12352, j=(va&4095)/8;
        assert(i<26 && i!=2 && i!=3 && !(va&63) && !pages[i][j]);
        unsigned k=n==end?4:3;
        pages[i][j]=p[k]|(uint64_t)p[k+1]<<32;
        assert(pages[i][j]);
    }
    for (unsigned i=0;i<26;i++) {
        if (i==2 || i==3) { assert(!intel_bdw_private_flush_page(i,pages[i],nonce)); continue; }
        assert(intel_bdw_private_flush_page(i,pages[i],nonce));
        assert(!intel_bdw_private_flush_page(i,pages[i],nonce+1));
        for (unsigned j=0;j<512;j++) {
            pages[i][j]^=1ull<<41;
            assert(!intel_bdw_private_flush_page(i,pages[i],nonce));
            pages[i][j]^=1ull<<41;
        }
    }
    puts("PASS private RCS packet, 9218 command words and 12288 result words challenged");
}

int main(void)
{
    private_flush_test();
    for (unsigned i=0;i<26;++i) for (unsigned j=0;j<1024;++j)
        original.page[i][j]=0xa0000000u+i*1024+j;
    assert(scanout_interval_protect_boot_framebuffer(0xc0000000,0xb0000000,0x10000000,0x2200000));
    assert(scanout_interval_claim_driver(&parent,&device,0xc0000000,0xb0000000,0x10000000,
        0x2200000,(struct scanout_space_range){12352,1536}));
    exercise(GOOD,0);
    const unsigned counts[]={0,guards,ptes,banks,grants,ops};
    unsigned faults=0;
    for (unsigned i=1;i<=IO;++i) for (unsigned j=1;j<=counts[i];++j) {
        exercise(i,j);
        ++faults;
    }
    for (unsigned i=STALE;i<=REGRESS;++i) { exercise(i,0); ++faults; }
    printf("PASS pre-mapped RCS seed, 24 installed and restored, zero PTE stores, %u faults\n",faults);
}
