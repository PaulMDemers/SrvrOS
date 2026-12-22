/* Linux host only. Link the actual freestanding owner and STA adapter
 * against RAM services. No PCI writer, device mapping or DMA provider. */
#ifdef NDEBUG
#error Assertions are required
#endif
#include <assert.h>
#include <limine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../kernel/diagnostics/pro112_owner.h"
#include "../kernel/diagnostics/pro112_admission.h"
#define SRVROS_AIR61_REGISTER_SAMPLE
#define SRVROS_PRO112_BARMAP
#define SRVROS_PRO112_D11CLOCK
#include "../kernel/diagnostics/pro112_fence.c"

enum fault {
    WARM,COLD,BOARD,TIMER,ROOT,ALIAS,OVERLAP,NO_ECAM,NO_PORT_ECAM,NO_FENCE,DUPLICATE,
    EXTRA_DEVICE,WRONG_BAR,MASTER,PENDING_STATUS,PRIMARY,WRAPPER,PAIR88,PAIRD4,AER,PORT,
    EXIT_MASTER,EXIT_PRIMARY,EXIT_WRAPPER,EXIT_AER,EXIT_PORT,EXIT_ALIAS,EXIT_ROOT,EXIT_ROUTE,
    EXIT_ECAM,EXIT_PAIR,
#ifndef PRO112_PRIVATE
    COMMAND,LEGACY,SECONDARY,BAD_TARGET,SHORT_CFG,UNKNOWN_CFG,REG_READ,REG_WRITE,
    RAM_WRITE,DMA_ALLOC,PACKET_MAP,DRIVER_RETURN,DEADLINE,RAW_STORE,EARLY_WRITE,WRONG_READ,
#endif
    CASES
};
static enum fault fault;
static unsigned walks,reads,ecam;
static bool after;
static struct pci_device devices[]={
    {.device=28,.function=2},
    {.bus=2,.vendor_id=0x14e4,.device_id=0x43a0,.revision=3,.class_code=2,
     .subclass=0x80,.bar={0xa0600004,0,0xa0400004,0}},
    {.bus=2}
};
static uint32_t rp[64]={
    [0]=0x8c148086,[1]=0x100007,[2]=0x060400d5,[6]=0x20200,[8]=0xa060a040,
    [16]=0x1428010,[18]=0x11000e,[20]=0x70110043
};
static uint32_t ep[64],ext[]={0x13c10001,0x8000,0,0x62030,0x2000,0x2000,0xaf};

static bool drift(enum fault entry,enum fault exit_case) {
    return fault==entry || (after && fault==exit_case);
}

uint64_t pci_device_count(void) {
    return fault==DUPLICATE || fault==EXTRA_DEVICE || (after && fault==EXIT_ROUTE)?3:2;
}
const struct pci_device *pci_device_at(uint64_t i) { assert(i<3);return devices+i; }
bool pci_read_extended_config32(const struct pci_device *d,uint16_t off,uint32_t *out) {
    assert(d==card || d==port);
    if(d==port) {
        assert(off==0x100);
        if(fault==NO_PORT_ECAM)return false;
        ecam|=1;
        *out=0;
        return true;
    }
    if(drift(NO_ECAM,EXIT_ECAM))return false;
    assert(off>=0x100 && off<=0x118 && !(off&3));
    ecam|=2;
    *out=ext[(off-0x100)/4];
    if(off==0x104 && drift(AER,EXIT_AER))*out^=1;
    return true;
}
uint32_t pci_read_config32(const struct pci_device *d,uint8_t off) {
    assert(ecam==3 && !(off&3));
    reads++;
    if(d==port)return rp[off/4]^((off==0x48 && drift(PORT,EXIT_PORT))?0x10000:0);
    assert(d==card);
    if(off==4 && drift(MASTER,EXIT_MASTER))return ep[1]|4;
    if(off==0xb4 && fault==PENDING_STATUS)return ep[off/4]|0x200000;
    if(off==0x80 && drift(PRIMARY,EXIT_PRIMARY))return 0x18000000;
    if(off==0x70 && drift(WRAPPER,EXIT_WRAPPER))return 0x18100000;
    if(off==0x88 && fault==PAIR88)return 1;
    if(off==0xd4 && drift(PAIRD4,EXIT_PAIR))return 0;
    return ep[off/4];
}

void console_printf(const char *fmt,...) { abort(); }
uint32_t pro112_wlan_rp03_device(void) { return port_device; }
bool display_profile_is_pro112_board(void) { return fault!=BOARD; }
bool timer_reference_ready(void) { return fault!=TIMER; }
uint64_t timer_monotonic_us(void) { return 100; }
bool timer_delay_us(uint64_t us) { assert(us<=3000000);return true; }
uint64_t vmm_kernel_address_space(void) { return 0x100000; }
bool vmm_diagnostic_sole_kernel_root(uint64_t r) {
    return r==0x100000 && !drift(ROOT,EXIT_ROOT);
}
bool vmm_diagnostic_kernel_physical_unmapped(uint64_t r,const struct vmm_physical_span *sp,
        unsigned n,unsigned bits,const struct vmm_alias_ram *ram,unsigned count,
        struct vmm_alias_inventory *inv,struct vmm_unmapped_detail *why) {
    assert(r==0x100000 && n==2 && bits==39 && count==1 && ram->base==0x100000);
    assert(sp[0].physical==0xa0600000 && sp[0].pages==8);
    assert(sp[1].physical==0xa0400000 && sp[1].pages==512);
    assert(++walks<=2 && inv && why);
    after=walks==2;
    ecam=0;
    return !drift(ALIAS,EXIT_ALIAS);
}

#ifndef PRO112_PRIVATE
extern void *osl_malloc(void *,unsigned);
extern unsigned osl_pci_bus(void *);
extern void osl_pci_write_config(void *,unsigned,unsigned,unsigned);
extern unsigned osl_pci_read_config(void *,unsigned,unsigned);
extern void *osl_dma_alloc_consistent(void *,unsigned,uint16_t,unsigned *,unsigned long *);
extern unsigned osl_dma_map(void *,void *,unsigned,int,void *,void *);
extern uint32_t osl_readl(volatile uint32_t *);
extern void osl_writel(uint32_t,volatile uint32_t *);
extern void osl_delay(unsigned);
bool wlc_chipmatch(uint16_t v,uint16_t d) { return v==0x14e4 && d==0x43a0; }
void *wlc_attach(void *wl,uint16_t v,uint16_t d,unsigned unit,bool pio,void *os,
                 void *base,unsigned type,void *arg,unsigned *err) {
    struct sta_bus *ops=arg;
    assert(wlc_chipmatch(v,d) && osl_pci_bus(os)==2 && !ops->master && !ops->watch);
    assert(type==1 && !pio && !unit && base==ops->regs && !ops->scan);
    assert(!pro112_owner_once(NULL) && !pro112_stop_attach(ops,NULL));
    unsigned total=0;
    unsigned long pa=0;
    void *mem=osl_malloc(os,48);
    assert(mem);
    *(uint8_t *)mem=0xca;
    if(fault==EARLY_WRITE)osl_pci_write_config(os,0x80,4,0x18000000);
    if(fault==WRONG_READ)(void)osl_pci_read_config(os,0xd4,4);
    assert(!osl_pci_read_config(os,0x88,4));
    assert(osl_pci_read_config(os,0x80,4)==0x18001000);
    if(fault==RAW_STORE)ops->regs[0x228]=1;
    switch(fault) {
    case COMMAND:osl_pci_write_config(os,4,4,0x406);break;
    case LEGACY:osl_pci_write_config(os,0xac,4,0x18100000);break;
    case SECONDARY:osl_pci_write_config(os,0x70,4,0x18101000);break;
    case BAD_TARGET:osl_pci_write_config(os,0x80,4,0x18002000);break;
    case SHORT_CFG:osl_pci_write_config(os,0x80,2,0);break;
    case UNKNOWN_CFG:(void)osl_pci_read_config(os,0xc0,4);break;
    case REG_READ:(void)osl_readl(base);break;
    case REG_WRITE:osl_writel(1,(volatile uint32_t *)(ops->regs+0x228));break;
    case RAM_WRITE:osl_writel(1,(volatile uint32_t *)ops->ram);break;
    case DMA_ALLOC:(void)osl_dma_alloc_consistent(os,4096,12,&total,&pa);break;
    case PACKET_MAP:(void)osl_dma_map(os,mem,48,1,NULL,NULL);break;
    case DRIVER_RETURN:return mem;
    case DEADLINE:osl_delay(3000001);break;
    default:osl_pci_write_config(os,0x80,4,0x18000000);break;
    }
    abort(); /* No callback after a stop, even for an equal write. */
}
#endif

static void run_case(enum fault f,bool archived) {
    fault=f;
    /* Seed only the pre-existing fence. Use its real readback predicate.
     * There is no writer definition in this executable. */
    card=devices+1;port=devices;
    passed=f!=NO_FENCE;writes=1;
    if(f==WRONG_BAR)devices[1].bar[2]^=0x100000;
    if(f==EXTRA_DEVICE)devices[2].function=1;
    if(archived) {
        assert(fread(rp,sizeof rp,1,stdin)==1 && fread(ep,sizeof ep,1,stdin)==1);
        assert(fread(ext,sizeof ext,1,stdin)==1 && getchar()==EOF && !ferror(stdin));
    } else {
        if(f==COLD)rp[18]=0x10000e;
        for(unsigned i=0;i<sizeof pro112_endpoint/sizeof *pro112_endpoint;i++)
            ep[pro112_endpoint[i].offset/4]=pro112_endpoint[i].expected;
        ep[0xd4/4]=0x400;
    }
    port_device=rp[18];
    struct limine_memmap_entry area={.base=0x100000,.length=f==OVERLAP?0xb0000000:0x1000000,
                                     .type=LIMINE_MEMMAP_USABLE};
    struct limine_memmap_entry *entries[]={&area};
    struct limine_memmap_response map={.entry_count=1,.entries=entries};
    assert(!pro112_stop_attach(NULL,NULL));
    const struct pro112_stop_receipt *r=pro112_owner_once(&map);
    unsigned prior=reads;
    assert(r && !pro112_owner_once(&map) && reads==prior && writes==1);
    assert(!pro112_stop_attach(NULL,NULL));
    if(f>=BOARD && f<=PORT) {
        assert(!r->entered && !r->expected_stop && !r->requests && !r->callbacks);
        return;
    }
    if(f==WARM || f==COLD)
        printf("RP03=%x stop=%u cfg_reads=%u (%x,%x,%x) requests=%u +%x=%x refused=%u detail=%x peak=%u retained=%u timers=%u callbacks=%u\n",
               r->port_status,r->expected_stop,r->cfg_reads,r->offsets[0],r->offsets[1],r->offsets[2],r->requests,r->offset,r->value,
               r->refused,r->detail,r->peak,r->allocated,r->timers,r->callbacks);
    assert(r->entered && r->scrubbed && r->allocated && r->peak>=r->allocated && walks==2);
    assert(r->expected_stop==(f==WARM || f==COLD));
    if(f<=EXIT_PAIR) {
        assert(r->cfg_reads==3 && r->offsets[0]==0x80 && r->offsets[1]==0x88 && r->offsets[2]==0x80);
#ifdef PRO112_PRIVATE
        assert(r->allocated==2008 && r->peak==2024 && !r->timers && r->callbacks==3);
#endif
        assert(r->requests==1 && r->offset==0x80 && r->value==0x18000000);
        assert(r->interrupted && !r->unexpected && !r->timed_out);
        assert(r->exit_unmapped==(f!=EXIT_ALIAS));
        assert(r->exit_stable==(f<=COLD || f==EXIT_ALIAS));
    }
#ifndef PRO112_PRIVATE
    else {
        assert(r->exit_unmapped && r->exit_stable && r->allocated==48);
        assert(r->unexpected==(f==DRIVER_RETURN || f==RAW_STORE) && r->timed_out==(f==DEADLINE));
        assert(r->interrupted==(f!=DEADLINE));
        assert(r->requests==(f<=BAD_TARGET || f==RAW_STORE || f==EARLY_WRITE));
    }
#endif
}

int main(int argc,char **argv) {
    setbuf(stdout,NULL);
    if(argc==2 && !strcmp(argv[1],"--archive")) {
        run_case(WARM,true);
        puts("PASS archived Pro owner stop with separate Ubuntu PCI pair");
        return 0;
    }
    assert(argc==1);
    for(unsigned f=0;f<CASES;f++) {
        /* A fresh process per independent lifetime. Never reset the owner. */
        pid_t pid=fork();
        assert(pid>=0);
        if(!pid) { run_case(f,false);_exit(0); }
        int status;
        assert(waitpid(pid,&status,0)==pid);
        if(!WIFEXITED(status) || WEXITSTATUS(status)) {
            fprintf(stderr,"owner case %u failed\n",f);return 1;
        }
    }
    printf("PASS %u Pro owner cases, first selector withheld, no retry\n",CASES);
}
