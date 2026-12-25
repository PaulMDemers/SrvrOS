/* Included only by the disposable Q35 kernel. One CPU, no hotplug, no
 * assigned devices and a cooperative predecessor. Nothing here transfers
 * firmware authority on a physical machine. */
#include "pro112_drain.h"

static struct pci_claim passive;
static struct pci_claim *disk_claim(unsigned n);
static struct pro112_drain request;
static bool sealed;

static void program_msi(unsigned n) {
    const struct pci_device *d=edu[n];
    pci_write_config32(d,0x44,0xfee00010+32*n);
    pci_write_config32(d,0x48,0);
    pci_write_config16(d,0x4c,0);
}

static struct pci_claim *key(unsigned i) {
    return i<2 ? &dev[i].claim : disk_claim(i-2);
}

static bool claims_held(void) {
    if (!sealed || pci_device_count()!=9 || pci_claim_state(&passive)!=PCI_QUARANTINED)
        return false;
    for (unsigned i=0;i<4;i++) {
        struct pci_claim *k=key(i);
        enum pci_claim_state s=pci_claim_state(k);
        if (!i && s==PCI_QUARANTINED) {
            if (!active || (!retired && dev[0].ticket.state!=VTD_RETAINED)) return false;
            continue;
        }
        uint16_t id;
        if ((s!=PCI_ATTACHED && (active || s!=PCI_CLAIMED)) ||
            !pci_claim_requester(k,&id) || id!=targets[i].source) return false;
    }
    return true;
}

static void reserve_sources(void) {
    const struct pci_device *others[5];
    unsigned count=0;
    CHECK(!sealed && sources_off() && pci_device_count()==9);
    for (unsigned i=0;i<2;i++) program_msi(i);
    for (unsigned i=0;i<9;i++) {
        const struct pci_device *d=pci_device_at(i);
        if (d==edu[0] || d==edu[1] || d==controller[0] || d==controller[1]) continue;
        CHECK(count<5);
        others[count++]=d;
    }
    CHECK(count==5 && pci_claim_open(&passive,others,count) && pci_claim_quarantine(&passive));
    for (unsigned i=0;i<4;i++) {
        const struct pci_device *d=i<2 ? edu[i] : controller[i-2];
        CHECK(pci_claim_open(key(i),&d,1));
    }
    sealed=true;
    CHECK(claims_held() && sources_off());
}

/* A competing kernel client tries an alias of each BDF and the public
 * 8/16/32-bit PCI paths. Keep the requester disabled even after the
 * retiring domain and interrupt handler have been removed. */
static void competing_client(void) {
    CHECK(claims_held());
    for (unsigned i=0;i<9;i++) {
        struct pci_device alias=*pci_device_at(i);
        const struct pci_device *d=&alias;
        struct pci_claim duplicate={0};
        CHECK(!pci_claim_open(&duplicate,&d,1) && !duplicate.generation);
    }
    struct pci_device alias=*edu[0];
    CHECK(pci_read_config16(&alias,4)==0x402 && pci_read_config32(&alias,0x40)==0x800005);
    pci_write_config16(&alias,4,0x406);
    CHECK(pci_read_config16(&alias,4)==0x402);
    pci_write_config8(&alias,5,0);
    CHECK(pci_read_config16(&alias,4)==0x402);
    pci_write_config32(&alias,0x40,0x810005);
    CHECK(pci_read_config32(&alias,0x40)==0x800005 && claims_held());
}

/* No status read, serial output or interrupt service after the store.
 * The outside observer must determine the outcome without a reply. */
static _Noreturn void stall(unsigned reg,uint32_t word,const char *message) {
    console_write(message);
    __asm__ volatile("mfence":::"memory");
    unit[reg/4]=word;
    for (;;) __asm__ volatile("cli; hlt":::"memory");
}

static uint64_t exclusive_guard(void *ctx) {
    if (ctx!=&request || owner.state!=TAKEN || !claims_held() ||
        !inactive_tables(owner.base+PAGE,owner.base+7)) return 0;
    return timer_monotonic_us();
}

static bool exclusive_read(void *ctx,unsigned reg,uint32_t *word) {
    if (ctx!=&request || reg>0xfc || reg&3) return false;
    *word=rd(reg);
    return true;
}

static bool exclusive_write(void *ctx,unsigned reg,uint32_t word) {
    if (ctx!=&request || request.attempts!=1 || reg!=0xfc || word!=0x90030000 ||
        !exclusive_guard(ctx) || rd(0xfc)!=0x12000003) return false;
    if (scenario("srvros.vtd-test=storage-halt-drain"))
        stall(reg,word,"vtd-guest: submitting drain, old tables retained, no storage writes\n");
    wr(reg,word);
    return !scenario("srvros.vtd-test=storage-drain-lost");
}

static bool drain_confirmed(void) {
    return request.self==&request && request.complete && request.attempts==1 && request.polls &&
        request.io.predecessor==owner.base && claims_held() &&
        rd(0x2c)==0x28000000 && !rd(0x28) && rd(0xfc)==0x12030000 && !rd(0xf8);
}

static void exclusive_handoff(void) {
    reserve_sources();
    seed_tables(false);
    console_printf("vtd-guest: predecessor=%x\n",owner.base);
    /* Create the observed command fields using the fixture's own unit. */
    CHECK(owner.state==PRIVATE && inactive_tables(owner.base+PAGE,owner.base+7));
    wr(0x2c,0xa0000000);
    bool stale=scenario("srvros.vtd-test=storage-stale");
    wr(0xfc,stale ? 0x90030000 : 0x90000003);
    CHECK(rd(0x2c)==0x28000000 && rd(0xfc)==(stale ? 0x12030000 : 0x12000003));
    competing_client();
    CHECK(inactive_tables(owner.base+PAGE,owner.base+7) && claims_held());
    console_write("vtd-guest: nine PCI functions reserved, competing writes blocked before release\n");
    bool withheld=scenario("srvros.vtd-test=storage-unreleased");
    if (!withheld) owner.state=RELEASED;
    bool taken=take_tables();
    CHECK(taken==!withheld && !take_tables());
    bool loss=scenario("srvros.vtd-test=storage-claim-loss");
    if (loss) CHECK(pci_claim_quarantine(key(1)) && !claims_held());
    const struct pro112_drain_io io={&request,exclusive_guard,exclusive_read,exclusive_write,
                                       true,true,(uint32_t)owner.base};
    bool ok=taken && pro112_drain_exercise(&request,io);
    if (!ok) {
        bool lost=scenario("srvros.vtd-test=storage-drain-lost");
        CHECK((stale || withheld || loss || lost) && request.attempts==(unsigned)lost &&
              !request.complete && !root && !active && old_pages() && sources_off());
        if (stale) CHECK(request.observed && request.view[0].iotlb==0x1203000000000000ull);
        if (lost) CHECK(request.observed && rd(0xfc)==0x12030000);
        if (loss || withheld) CHECK(!request.reads);
        owner.state=LOST;
        for (unsigned i=0;i<4;i++) CHECK(pci_claim_quarantine(key(i)) && !pci_claim_release(key(i)));
        CHECK(!take_tables() && !replace_tables() && !preparation_valid() &&
              inactive_tables(owner.base+PAGE,owner.base+7));
        console_write(stale ? "vtd-guest: stale drain refused before submission\n" :
                      withheld ? "vtd-guest: missing release refused before submission\n" :
                      loss ? "vtd-guest: lost claim refused before submission\n" :
                             "vtd-guest: lost drain reply quarantined without retry\n");
        finish(true);
    }
    CHECK(drain_confirmed() && !pro112_drain_exercise(&request,io) && preparation_valid());
    console_write("vtd-guest: fresh global read and write drain confirmed with all sources off\n");
}
