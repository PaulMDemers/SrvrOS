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
#if defined(PRO112_ROM_FAULTS) || defined(PRO112_AFTER_ECHO)
#include <sys/mman.h>
#endif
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
    CONTROL_CASES,
    CHIP_MISMATCH=CONTROL_CASES,EROM_MISMATCH,
#ifndef PRO112_PRIVATE
    EARLY_CAP,EARLY_ID,WRONG_CAP,LAST_CAP=WRONG_CAP+10,
    SHORT_ID,UNALIGNED,ADDRESS_ALIAS,READ_RAM,SKIP_ID,REPEAT_ID,REPEAT_POINTER,
    CORRUPT_ID,CORRUPT_POINTER,CORRUPT_FINAL,WRITE_ID,WRITE_POINTER,
    FIRST_ONLY,SECOND_EARLY,SECOND_TARGET,SECOND_OFFSET,SECOND_SHORT,SECOND_MASTER,
    EXTRA_CFG,AFTER_MAP,AFTER_ALLOC,AFTER_DELAY,
#endif
    CASES,EXIT_HEADER
};
static enum fault fault;
static bool common,enumerating,returning,gen2,srom,chipstop,chipreply,d11pair;
static unsigned shadow_words;
static bool empty_mac,chipwrite;
#ifndef PRO112_PRIVATE
static unsigned dirty_ram;
#endif
static uint16_t pi_sample,product_sample,vendor_sample,signature_sample,revision_sample;
static uint32_t cc_sample[PRO112_CC_WITH_CHIPCONTROL];
static uint32_t words[PRO112_ROM_WORDS];
static uint32_t chip_sample,erom_sample;

/* Only words 2, 3, 64 and 65 are captured. Check the count independently because
 * an untouched receipt slot and a synthetic zero have the same value. */
enum { FIRST_BATCH_WORD=25, SIGNATURE_WORD=64, REVISION_WORD=65, MAC_WORD=72,
       FOOTER_WORD=233, SHADOW_COUNT=234 };

static uint16_t expected_shadow(unsigned i) {
    static const uint16_t prefix[MAC_WORD]={0x0001,0,0x0112,0x106b,[64]=0x0634,[65]=0x2420};
    static const uint16_t station[]={0x0200,0x0000,0x0001};
    if(i<MAC_WORD)return prefix[i];
    if(i==FOOTER_WORD)return empty_mac?0xd50b:0x430b;
    return !empty_mac && i<MAC_WORD+3?station[i-MAC_WORD]:0;
}

/* Search all CRC bytes with the independent reflected R11 validator.
 * Use the returned prefix, never the owner's generator. */
static void check_footer(const struct pro112_stop_receipt *r) {
    uint16_t image[SHADOW_COUNT];
    memcpy(image,r->shadow_words,sizeof image);
    assert(r11_image(image,SHADOW_COUNT)==R11_VALID);
    unsigned matches=0;
    for(unsigned byte=0;byte<256;byte++) {
        image[FOOTER_WORD]=(byte<<8)|11;
        if(r11_image(image,SHADOW_COUNT)==R11_VALID) {
            assert(image[FOOTER_WORD]==r->shadow_words[FOOTER_WORD]);
            matches++;
        }
    }
    assert(matches==1);
    image[FOOTER_WORD]=empty_mac?0x430b:0xd50b;
    assert(r11_image(image,SHADOW_COUNT)==R11_CHECKSUM);
    for(unsigned bit=0;bit<16;bit++) {
        image[FOOTER_WORD]=r->shadow_words[FOOTER_WORD]^(1u<<bit);
        assert(r11_image(image,SHADOW_COUNT)==(bit<8?R11_FORMAT:R11_CHECKSUM));
    }
}

static void check_shadow_receipt(const struct pro112_stop_receipt *r,unsigned returned) {
    _Static_assert(SHADOW_COUNT==sizeof r->shadow_words/sizeof *r->shadow_words,"shadow fixture size");
    assert(returned<=SHADOW_COUNT && r->shadow_reads==returned);
    for(unsigned i=0;i<SHADOW_COUNT;i++)
        assert(r->shadow_words[i]==(i<returned?expected_shadow(i):0));
}

/* Both host harnesses select the same one-shot owner by reply count. */
static const struct pro112_stop_receipt *shadow_case(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,unsigned count,uint16_t product,uint16_t vendor) {
    const size_t n=PRO112_ROM_WORDS,cc=PRO112_CC_WITH_CHIPCONTROL;
    switch(count) {
    case 0:return pro112_d11_pair_once(map,chip,erom,words,n,cc_sample,cc,pi_sample);
    case 1:return pro112_synthetic_shadow_once(map,chip,erom,words,n,cc_sample,cc,pi_sample);
    case 2:return pro112_synthetic_shadow_pair_once(map,chip,erom,words,n,cc_sample,cc,pi_sample);
    case 3:return pro112_shadow_product_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product);
    case 4:return pro112_shadow_vendor_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 5:return pro112_synthetic_word4_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 6:return pro112_synthetic_word5_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 7:return pro112_synthetic_word6_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 8:return pro112_synthetic_word7_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 9:return pro112_synthetic_word8_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 10:return pro112_synthetic_word9_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 11:return pro112_synthetic_word10_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 12:return pro112_synthetic_word11_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 13:return pro112_synthetic_word12_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 14:return pro112_synthetic_word13_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 15:return pro112_synthetic_word14_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 16:return pro112_synthetic_word15_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 17:return pro112_synthetic_word16_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 18:return pro112_synthetic_word17_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 19:return pro112_synthetic_word18_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 20:return pro112_synthetic_word19_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 21:return pro112_synthetic_word20_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 22:return pro112_synthetic_word21_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 23:return pro112_synthetic_word22_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 24:return pro112_synthetic_word23_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case 25:return pro112_synthetic_word24_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case SIGNATURE_WORD:return pro112_before_r11_signature_once(map,chip,erom,words,n,cc_sample,cc,pi_sample,product,vendor);
    case MAC_WORD:return pro112_before_r11_mac_once(map,chip,erom,words,n,cc_sample,cc,
                                                  pi_sample,product,vendor,signature_sample,revision_sample);
    case FOOTER_WORD:return pro112_before_r11_footer_once(map,chip,erom,words,n,cc_sample,cc,
                         pi_sample,product,vendor,signature_sample,revision_sample,empty_mac);
    case SHADOW_COUNT:
        if(chipwrite)return pro112_before_chipcontrol_write_once(map,chip,erom,words,n,cc_sample,cc,
                         pi_sample,product,vendor,signature_sample,revision_sample,empty_mac);
        return pro112_before_selector29_once(map,chip,erom,words,n,cc_sample,cc,
                         pi_sample,product,vendor,signature_sample,revision_sample,empty_mac);
    default:abort();
    }
}

static void check_shadow_retries(const struct limine_memmap_response *map,uint32_t chip,uint32_t erom) {
    for(unsigned n=0;n<=FIRST_BATCH_WORD;n++)
        assert(!shadow_case(map,chip,erom,n,product_sample,vendor_sample));
    assert(!shadow_case(map,chip,erom,SIGNATURE_WORD,product_sample,vendor_sample));
    assert(!shadow_case(map,chip,erom,MAC_WORD,product_sample,vendor_sample));
    assert(!shadow_case(map,chip,erom,FOOTER_WORD,product_sample,vendor_sample));
    assert(!pro112_before_r11_footer_once(map,chip,erom,words,PRO112_ROM_WORDS,cc_sample,
           PRO112_CC_WITH_CHIPCONTROL,pi_sample,product_sample,vendor_sample,signature_sample,revision_sample,!empty_mac));
    for(unsigned empty=0;empty<2;empty++) {
        assert(!pro112_before_selector29_once(map,chip,erom,words,PRO112_ROM_WORDS,cc_sample,
               PRO112_CC_WITH_CHIPCONTROL,pi_sample,product_sample,vendor_sample,signature_sample,revision_sample,empty));
        assert(!pro112_before_chipcontrol_write_once(map,chip,erom,words,PRO112_ROM_WORDS,cc_sample,
               PRO112_CC_WITH_CHIPCONTROL,pi_sample,product_sample,vendor_sample,signature_sample,revision_sample,empty));
    }
}

static void check_chip_write(const struct pro112_stop_receipt *r) {
    assert(r->requests==30 && r->core_steps==26 && r->completed_reads==330);
    assert(words[3]==0x18000005 && words[6]==0x181000c5 && words[7]==0x18105185);
    assert(r->simulated_window==(words[3]&0xfffff000u));
    assert(r->simulated_wrapper==(words[6]&0xfffff000u));
    assert(r->offset==0x70 && r->value==0x18100000 && r->wrapper_offset==0x70);
    assert(r->refused==2 && r->detail==0x28 && r->denied_write_width==4);
    assert(!r->denied_write_value && r->denied_write_value==cc_sample[5]);
    assert(r->chipcontrol_reads==1 && r->chipcontrol==r->denied_write_value);
}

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
    if(off==0xac && after && fault==EXIT_HEADER)return 0x18100000;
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
extern uint16_t osl_readw(volatile uint16_t *);
extern uint32_t osl_readl(volatile uint32_t *);
extern void osl_writel(uint32_t,volatile uint32_t *);
extern void osl_delay(unsigned);
/* The first request can return only in the private ChipCommon model.
 * Verify both the returned words and the absence of a physical switch. */
static void chipcommon(void *os,struct sta_bus *ops,void *mem) {
    assert(common && ep[0x80/4]==0x18001000);
    volatile uint32_t *id=(volatile uint32_t *)ops->regs;
    volatile uint32_t *rom=(volatile uint32_t *)(ops->regs+0xfc);
    if(fault==EARLY_ID)(void)osl_readl(id);
    if(fault==FIRST_ONLY)osl_pci_write_config(os,0x80,4,0x1810a000);
    static const unsigned offsets[]={8,12,4,0x34,0x48,0x48,0x58,0x58,0x68,0x68,0xac};
    for(unsigned i=0;i<sizeof offsets/sizeof *offsets;i++) {
        if(fault==WRONG_CAP+i)(void)osl_pci_read_config(os,0x80,4);
        assert(osl_pci_read_config(os,offsets[i],4)==ep[offsets[i]/4]);
    }
    if(fault==SHORT_ID)(void)osl_readw((volatile uint16_t *)id);
    if(fault==UNALIGNED)(void)osl_readl((volatile uint32_t *)(ops->regs+1));
    if(fault==ADDRESS_ALIAS)(void)osl_readl((volatile uint32_t *)((uintptr_t)id+(1ull<<32)));
    if(fault==READ_RAM)(void)osl_readl((volatile uint32_t *)ops->ram);
    if(fault==SKIP_ID)(void)osl_readl(rom);
    if(fault==WRITE_ID)osl_writel(0,id);
    if(fault==CORRUPT_ID)*id^=1;
    assert(osl_readl(id)==0x15034360);
    if(fault==REPEAT_ID)(void)osl_readl(id);
    if(fault==SECOND_EARLY)osl_pci_write_config(os,0x80,4,0x1810a000);
    if(fault==WRITE_POINTER)osl_writel(0,rom);
    if(fault==CORRUPT_POINTER)*rom^=4;
    assert(osl_readl(rom)==0x1810a000);
    unsigned total=0;
    unsigned long pa=0;
    switch(fault) {
    case REPEAT_POINTER:(void)osl_readl(rom);break;
    case EXTRA_CFG:(void)osl_pci_read_config(os,0x80,4);break;
    case SECOND_TARGET:osl_pci_write_config(os,0x80,4,0x18000000);break;
    case SECOND_OFFSET:osl_pci_write_config(os,0x70,4,0x1810a000);break;
    case SECOND_SHORT:osl_pci_write_config(os,0x80,2,0x1810a000);break;
    case SECOND_MASTER:osl_pci_write_config(os,4,4,0x406);break;
    case AFTER_MAP:(void)osl_dma_map(os,mem,48,1,NULL,NULL);break;
    case AFTER_ALLOC:(void)osl_dma_alloc_consistent(os,4096,12,&total,&pa);break;
    case AFTER_DELAY:osl_delay(3000001);break;
    default:
        if(fault==CORRUPT_FINAL)*id=0;
        osl_pci_write_config(os,0x80,4,0x1810a000);
    }
    abort();
}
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
    if(fault==EARLY_CAP)(void)osl_pci_read_config(os,8,4);
    if(fault==RAW_STORE) {
        if(dirty_ram)ops->ram[dirty_ram-1]=1;
        else ops->regs[0x228]=1;
    }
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
    default:
        osl_pci_write_config(os,0x80,4,0x18000000);
        chipcommon(os,ops,mem);
    }
    abort(); /* No callback after a stop, even for an equal write. */
}
#endif

#ifdef PRO112_ROM_FAULTS
#include "test_pro112_owner_erom.inc"
#elif defined(PRO112_AFTER_ECHO)
#include "test_pro112_owner_after.inc"
#endif

static void run_case(enum fault f,bool archived) {
    fault=f;
    uint32_t chip=f==CHIP_MISMATCH?0x15034361:0x15034360;
    uint32_t erom=f==EROM_MISMATCH?0x1810b000:0x1810a000;
    /* Seed only the pre-existing fence. Use its real readback predicate.
     * There is no writer definition in this executable. */
    card=devices+1;port=devices;
    passed=f!=NO_FENCE;writes=1;
    if(f==WRONG_BAR)devices[1].bar[2]^=0x100000;
    if(f==EXTRA_DEVICE)devices[2].function=1;
    if(archived) {
        if(common) { chip=chip_sample;erom=erom_sample; }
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
#ifdef PRO112_AFTER_ECHO
    assert(archived && chipwrite && f==WARM);
    after_echo_cases(&map);
    return;
#endif
#ifdef PRO112_ROM_FAULTS
    if(d11pair) { d11_faults(&map);return; }
    if(chipstop || chipreply) { chip_faults(&map);return; }
    if(srom) { srom_faults(&map);return; }
    if(gen2) { pi_faults(&map);return; }
    if(returning) { return_faults(&map);return; }
    if(enumerating) { rom_faults(&map);return; }
#endif
    const struct pro112_stop_receipt *r;
    if(d11pair)r=shadow_case(&map,chip,erom,shadow_words,product_sample,vendor_sample);
    else if(chipreply)r=pro112_after_chipcontrol_once(&map,chip,erom,words,76,cc_sample,PRO112_CC_WITH_CHIPCONTROL,pi_sample);
    else if(chipstop)r=pro112_chipcontrol_once(&map,chip,erom,words,76,cc_sample,PRO112_CC_WITH_SROM,pi_sample);
    else if(srom)r=pro112_srom_once(&map,chip,erom,words,76,cc_sample,PRO112_CC_WITH_SROM,pi_sample);
    else if(gen2)r=pro112_pciepi_once(&map,chip,erom,words,76,cc_sample,4,pi_sample);
    else if(returning)r=pro112_return_once(&map,chip,erom,words,PRO112_ROM_WORDS,cc_sample,PRO112_CC_READS);
    else if(enumerating)r=pro112_erom_once(&map,chip,erom,words,PRO112_ROM_WORDS);
    else if(common)r=pro112_chipcommon_once(&map,chip,erom);
    else r=pro112_owner_once(&map);
    unsigned prior=reads;
    assert(r && !pro112_owner_once(&map) && !pro112_chipcommon_once(&map,0x15034360,0x1810a000));
    assert(!pro112_erom_once(&map,chip,erom,words,PRO112_ROM_WORDS));
    assert(!pro112_return_once(&map,chip,erom,words,76,cc_sample,4));
    assert(!pro112_pciepi_once(&map,chip,erom,words,76,cc_sample,4,pi_sample));
    assert(!pro112_srom_once(&map,chip,erom,words,76,cc_sample,PRO112_CC_WITH_SROM,pi_sample));
    assert(!pro112_chipcontrol_once(&map,chip,erom,words,76,cc_sample,PRO112_CC_WITH_SROM,pi_sample));
    assert(!pro112_after_chipcontrol_once(&map,chip,erom,words,76,cc_sample,PRO112_CC_WITH_CHIPCONTROL,pi_sample));
    check_shadow_retries(&map,chip,erom);
    assert(reads==prior && writes==1);
    assert(!pro112_stop_attach(NULL,NULL));
    if(f==CHIP_MISMATCH || f==EROM_MISMATCH)assert(!walks && !reads && !ecam);
    if((f>=BOARD && f<=PORT) || f==CHIP_MISMATCH || f==EROM_MISMATCH) {
        assert(!r->entered && !r->expected_stop && !r->requests && !r->callbacks);
        return;
    }
    if(f==WARM || f==COLD)
        printf("RP03=%x stop=%u cfg_reads=%u window=%x replies=%u chip=%x erom=%x rom_reads=%u words=%u requests=%u +%x=%x refused=%u detail=%x peak=%u retained=%u timers=%u callbacks=%u\n",
               r->port_status,r->expected_stop,r->cfg_reads,r->simulated_window,r->replies,r->chip,r->erom,
               r->rom_reads,r->rom_words,r->requests,r->offset,r->value,
               r->refused,r->detail,r->peak,r->allocated,r->timers,r->callbacks);
    if(returning && f==WARM)
        printf("wrapper +%x -> +%x=%x PCI +ac=%x reads=%u +2c=%x +04=%x +ac=%x +604=%x\n",
               r->wrapper_request,r->wrapper_offset,r->simulated_wrapper,r->pci_header,r->cc_reads,
               r->cc_values[0],r->cc_values[1],r->cc_values[2],r->cc_values[3]);
    if(gen2 && f==WARM)
        printf("core_steps=%u Gen2 +800 R2=%04x reads=%u index=%u\n",
               r->core_steps,r->pi_word,r->pi_reads,r->pi_word>>12);
    if(srom && f==WARM)
        printf("ChipCommon +190 R4=%08x reads=%u\n",r->srom_control,r->srom_reads);
    if(chipreply && f==WARM)
        printf("ChipControl +28 R%u=%08x reads=%u completed_reads=%u scrubbed=%u stable=%u unmapped=%u\n",
               r->chipcontrol_width,r->chipcontrol,r->chipcontrol_reads,r->completed_reads,
               r->scrubbed,r->exit_stable,r->exit_unmapped);
    else if(chipstop && f==WARM)
        printf("ChipControl +%x R%u denied completed_reads=%u\n",r->detail,r->chipcontrol_width,r->completed_reads);
    if(f==WARM && shadow_words) {
        assert(r->shadow_reads==shadow_words);
        for(unsigned i=0;i<r->shadow_reads;i++)
            printf("%s R11 BAR0 +%x R2=%04x reads=%u\n",
                   (i==2 || i==3 || i==SIGNATURE_WORD || i==REVISION_WORD)?"Captured":"Synthetic",
                   0x3800+2*i,r->shadow_words[i],i+1);
    }
    if(shadow_words==SHADOW_COUNT && f==WARM) {
        check_footer(r);
        if(chipwrite)
            printf("ChipCommon +80=%08x +70=%08x ChipControl +%x W%u=%08x denied completed_reads=%u CRC unique\n",
                   r->simulated_window,r->simulated_wrapper,r->detail,r->denied_write_width,
                   r->denied_write_value,r->completed_reads);
        else printf("D11 +80=%08x +70=%08x selector %u +%x=%08x denied completed_reads=%u CRC unique\n",
               r->simulated_window,r->simulated_wrapper,r->requests,r->offset,r->value,r->completed_reads);
    } else if(d11pair && f==WARM)
        printf("D11 +80=%08x +70=%08x BAR0 +%x R%u denied completed_reads=%u\n",
               r->simulated_window,r->simulated_wrapper,r->detail,r->shadow_request_width,r->completed_reads);
    assert(r->entered && r->scrubbed && r->allocated && r->peak>=r->allocated && walks==2);
    assert(r->expected_stop==(f==WARM || f==COLD));
    if(f<=EXIT_PAIR || f==EXIT_HEADER) {
        assert(r->cfg_reads==(gen2?24:common?14:3) && r->offsets[0]==0x80 && r->offsets[1]==0x88 && r->offsets[2]==0x80);
#ifdef PRO112_PRIVATE
        assert(r->allocated==(srom?3088u:gen2?2320u:2008u) && !r->timers);
        assert(r->peak==(srom?7264u:gen2?2360u:2024u));
        assert(r->callbacks==(chipwrite?383u:d11pair?147u+shadow_words+(shadow_words==SHADOW_COUNT):chipreply?146u:chipstop?144u:srom?141u:gen2?134u:
                              returning?111u:enumerating?105u:common?17u:3u));
#endif
        check_shadow_receipt(r,shadow_words);
        if(shadow_words>=MAC_WORD)
            assert(r->shadow_words[SIGNATURE_WORD]==signature_sample && r->shadow_words[REVISION_WORD]==revision_sample);
        if(shadow_words>=4)assert(r->shadow_words[3]==vendor_sample && ep[0]==0x43a014e4);
        if(shadow_words>=3)assert(r->shadow_words[2]==product_sample && ep[0x2c/4]==0x0134106b);
        if(common)assert(r->replies==2 && r->chip==0x15034360 && r->erom==0x1810a000);
        if(!enumerating)assert(!r->rom_words && !r->rom_reads);
        if(enumerating) {
            assert(r->rom_reads==87 && r->rom_words==76);
            if(returning) {
                if(gen2) {
                    static const unsigned second[]={12,4,0x34,0x48,0x48,0x58,0x58,0x68,0x68,0xac};
                    assert(!memcmp(r->offsets+14,second,sizeof second));
                    if(srom) {
                        assert(r->chipcontrol_reads==(unsigned)chipreply);
                        assert(r->shadow_request_width==(d11pair && shadow_words<SHADOW_COUNT?2u:0u));
                        if(chipreply) {
                            assert(r->chipcontrol_width==4 && !r->chipcontrol && r->chipcontrol==cc_sample[5]);
                            assert(r->completed_reads==96+shadow_words);
                            if(chipwrite)check_chip_write(r);
                            else if(d11pair) {
                                assert(r->core_steps==24);
                                if(shadow_words==SHADOW_COUNT)
                                    assert(r->requests==29 && r->refused==1 && r->detail==0x80);
                                else assert(r->requests==28 && r->refused==2 && r->detail==0x3800+2*shadow_words);
                                assert(r->simulated_window==(words[11]&0xfffff000u));
                                assert(r->simulated_wrapper==(words[12]&0xfffff000u));
                            } else {
                                assert(r->requests==27 && r->core_steps==22);
                                assert(r->refused==1 && r->detail==0x80);
                            }
                        } else if(chipstop) {
                            assert(r->requests==26 && r->core_steps==22 && r->completed_reads==95);
                            assert(r->chipcontrol_width==4 && r->refused==2 && r->detail==0x28);
                        } else assert(r->requests==23 && r->core_steps==18 && !r->chipcontrol_width);
                        assert(r->simulated_window==(d11pair && !chipwrite?0x18001000u:0x18000000u));
                        assert(r->simulated_wrapper==(d11pair && !chipwrite?0x18101000u:0x18100000u) && r->srom_reads==1);
                        assert(r->srom_control==cc_sample[4] && r->srom_control==0x23);
                    } else {
                        assert(r->requests==17 && r->simulated_window==0x18003000 && r->core_steps==12);
                        assert(r->simulated_wrapper==0x18103000 && !r->srom_reads);
                    }
                    assert(r->wrapper_request==0x70);
                    assert(r->pi_reads==1 && r->pi_word==pi_sample && r->pi_word==0x3801);
                } else {
                    assert(r->requests==5 && r->simulated_window==0x18000000);
                    assert(r->wrapper_request==0xac && r->simulated_wrapper==0x18100000);
                    assert(!r->core_steps && !r->pi_reads);
                }
                assert(r->wrapper_offset==0x70);
                assert(r->pci_header==0x20010 && ep[0xac/4]==0x20010);
                assert(r->cc_reads==4 && !memcmp(r->cc_values,cc_sample,sizeof r->cc_values));
            } else assert(r->requests==3 && r->simulated_window==0x1810a000 && !r->cc_reads && !r->wrapper_offset);
            if(chipwrite)assert(r->offset==0x70 && r->value==0x18100000);
            else if(shadow_words==SHADOW_COUNT)assert(r->offset==0x80 && r->value==0x18000000);
            else if(d11pair)assert(r->offset==0x70 && r->value==0x18101000);
            else if(chipstop)assert(r->offset==0x70 && r->value==0x18100000);
            else assert(r->offset==0x80 && r->value==(srom?0x18001000u:gen2?0x18004000u:0x18000000u));
            assert(ep[0x80/4]==0x18001000 && ep[0x70/4]==0x18101000);
        } else if(common) {
            assert(r->simulated_window==0x18000000);
            assert(r->requests==2 && r->offset==0x80 && r->value==r->erom);
        } else {
            assert(!r->simulated_window && !r->replies && !r->chip && !r->erom);
            assert(r->requests==1 && r->offset==0x80 && r->value==0x18000000);
        }
        assert(r->interrupted && !r->unexpected && !r->timed_out);
        assert(r->exit_unmapped==(f!=EXIT_ALIAS));
        assert(r->exit_stable==(f<=COLD || f==EXIT_ALIAS));
    }
#ifndef PRO112_PRIVATE
    else if(f>=EARLY_CAP) {
        assert(common && r->exit_unmapped && r->exit_stable);
        assert(r->timed_out==(f==AFTER_DELAY) && r->interrupted==(f!=AFTER_DELAY));
        assert(r->unexpected==(f==CORRUPT_ID || f==CORRUPT_POINTER || f==CORRUPT_FINAL));
        assert(r->replies==(f<=SKIP_ID || f==CORRUPT_ID || f==WRITE_ID || f==FIRST_ONLY?0:
               f==CORRUPT_POINTER || f==WRITE_POINTER || f==SECOND_EARLY || f==REPEAT_ID?1:2));
    }
    else {
        assert(r->exit_unmapped && r->exit_stable && r->allocated==48);
        assert(r->unexpected==(f==DRIVER_RETURN || f==RAW_STORE) && r->timed_out==(f==DEADLINE));
        assert(r->interrupted==(f!=DEADLINE));
        assert(r->requests==(f<=BAD_TARGET || f==RAW_STORE || f==EARLY_WRITE));
    }
#endif
}

/* Each run consumes the entire owner lifetime, including failed admission. */
static void isolated_case(enum fault f,bool archived) {
    pid_t pid=fork();
    assert(pid>=0);
    if(!pid) { run_case(f,archived);_exit(0); }
    int status;
    assert(waitpid(pid,&status,0)==pid);
    if(!WIFEXITED(status) || WEXITSTATUS(status)) {
        fprintf(stderr,"owner case %u failed\n",f);
        abort();
    }
}

int main(int argc,char **argv) {
    setbuf(stdout,NULL);
#ifdef PRO112_PRIVATE
    chipstop=argc==2 && !strcmp(argv[1],"--chipcontrol-stop");
    static const char *const shadow_modes[]={
        "--synthetic-shadow","--synthetic-shadow-pair","--shadow-product","--shadow-vendor",
        "--synthetic-word4","--synthetic-word5","--synthetic-word6",
        "--synthetic-word7","--synthetic-word8","--synthetic-word9",
        "--synthetic-word10","--synthetic-word11","--synthetic-word12",
        "--synthetic-word13","--synthetic-word14","--synthetic-word15",
        "--synthetic-word16","--synthetic-word17","--synthetic-word18",
        "--synthetic-word19","--synthetic-word20","--synthetic-word21",
        "--synthetic-word22","--synthetic-word23","--synthetic-word24"
    };
    _Static_assert(sizeof shadow_modes/sizeof shadow_modes[0]==FIRST_BATCH_WORD,"single-word mode count");
#ifdef PRO112_AFTER_ECHO
    assert(argc==2);
    replay_clock=!strcmp(argv[1],"--clock-empty") || !strcmp(argv[1],"--clock-synthetic");
    replay_status=replay_clock || !strcmp(argv[1],"--status-empty") || !strcmp(argv[1],"--status-synthetic");
    replay_pmu=replay_status || !strcmp(argv[1],"--pmu-empty") || !strcmp(argv[1],"--pmu-synthetic");
    assert(replay_pmu || !strcmp(argv[1],"--after-echo-empty") || !strcmp(argv[1],"--after-echo-synthetic"));
    empty_mac=!strcmp(argv[1],"--after-echo-empty") || !strcmp(argv[1],"--pmu-empty") ||
              !strcmp(argv[1],"--status-empty") || !strcmp(argv[1],"--clock-empty");
    chipwrite=true;
#else
    empty_mac=argc==2 && (!strcmp(argv[1],"--r11-empty-mac") || !strcmp(argv[1],"--r11-empty-footer") ||
                         !strcmp(argv[1],"--chipwrite-empty"));
    chipwrite=argc==2 && (!strcmp(argv[1],"--chipwrite-empty") || !strcmp(argv[1],"--chipwrite-synthetic"));
#endif
    if(chipwrite || (argc==2 && (!strcmp(argv[1],"--r11-empty-footer") || !strcmp(argv[1],"--r11-synthetic-footer"))))
        shadow_words=SHADOW_COUNT;
    else if(empty_mac || (argc==2 && !strcmp(argv[1],"--r11-synthetic-mac")))shadow_words=FOOTER_WORD;
    else if(argc==2 && !strcmp(argv[1],"--r11-before-mac"))shadow_words=MAC_WORD;
    else if(argc==2 && !strcmp(argv[1],"--synthetic-words25-63"))shadow_words=SIGNATURE_WORD;
    else if(argc==2)for(unsigned i=0;i<FIRST_BATCH_WORD;i++)
        if(!strcmp(argv[1],shadow_modes[i]))shadow_words=i+1;
    d11pair=shadow_words || (argc==2 && !strcmp(argv[1],"--d11-pair"));
    chipreply=d11pair || (argc==2 && !strcmp(argv[1],"--chipcontrol-archive"));
    srom=chipstop || chipreply || (argc==2 && !strcmp(argv[1],"--srom-archive"));
    gen2=srom || (argc==2 && !strcmp(argv[1],"--pciepi-archive"));
    returning=gen2 || (argc==2 && !strcmp(argv[1],"--return-archive"));
    enumerating=returning || (argc==2 && !strcmp(argv[1],"--erom-archive"));
#endif
    common=enumerating || (argc==2 && !strcmp(argv[1],"--chipcommon-archive"));
    if(common || (argc==2 && !strcmp(argv[1],"--archive"))) {
        assert(fread(rp,sizeof rp,1,stdin)==1 && fread(ep,sizeof ep,1,stdin)==1);
        assert(fread(ext,sizeof ext,1,stdin)==1);
        if(common)assert(fread(&chip_sample,4,1,stdin)==1 && fread(&erom_sample,4,1,stdin)==1);
        if(enumerating)assert(fread(words,sizeof words,1,stdin)==1);
        if(returning)assert(fread(cc_sample,sizeof *cc_sample,PRO112_CC_READS,stdin)==PRO112_CC_READS);
        if(gen2)assert(fread(&pi_sample,sizeof pi_sample,1,stdin)==1);
        if(srom)assert(fread(cc_sample+PRO112_CC_READS,sizeof *cc_sample,1,stdin)==1);
        if(chipreply)assert(fread(cc_sample+PRO112_CC_WITH_SROM,sizeof *cc_sample,1,stdin)==1);
        if(shadow_words>=3)assert(fread(&product_sample,sizeof product_sample,1,stdin)==1);
        if(shadow_words>=4)assert(fread(&vendor_sample,sizeof vendor_sample,1,stdin)==1);
        if(shadow_words>=MAC_WORD) {
            assert(fread(&signature_sample,sizeof signature_sample,1,stdin)==1);
            assert(fread(&revision_sample,sizeof revision_sample,1,stdin)==1);
        }
#ifdef PRO112_AFTER_ECHO
        if(replay_pmu) {
            assert(rp[18]==0x11000e && fread(&pmu_sample,sizeof pmu_sample,1,stdin)==1);
            assert(pmu_sample==0x01770381);
        }
        if(replay_status) {
            assert(fread(&status_reply,sizeof status_reply,1,stdin)==1);
            assert(status_reply==0x2e);
        }
        if(replay_clock) {
            assert(fread(&clock_reply,sizeof clock_reply,1,stdin)==1);
            assert(clock_reply==0x01030000);
        }
#endif
        assert(getchar()==EOF && !ferror(stdin));
#ifdef PRO112_AFTER_ECHO
        assert(chipwrite);
        run_case(WARM,true);
        return 0;
#endif
#ifndef PRO112_ROM_FAULTS
        if(enumerating) {
            for(unsigned f=EXIT_MASTER;f<=EXIT_PAIR;f++)isolated_case(f,true);
            if(returning)isolated_case(EXIT_HEADER,true);
            if(chipwrite)
                printf("PASS eleven %s ChipControl write exit changes rejected after the intentional stop\n",empty_mac?"empty":"synthetic");
            else if(shadow_words==SHADOW_COUNT)
                printf("PASS eleven %s footer exit changes rejected after the intentional stop\n",empty_mac?"empty":"synthetic");
            else if(shadow_words==FOOTER_WORD)
                printf("PASS eleven %s MAC exit changes rejected after the intentional stop\n",empty_mac?"empty":"synthetic");
            else if(shadow_words==MAC_WORD)
                puts("PASS eleven R11 words 64-71 exit changes rejected after the intentional stop");
            else if(shadow_words==SIGNATURE_WORD)
                puts("PASS eleven synthetic words 25-63 exit changes rejected after the intentional stop");
            else if(shadow_words>=5)
                printf("PASS eleven synthetic word %u exit changes rejected after the intentional stop\n",shadow_words-1);
            else printf("PASS %s exit changes rejected after the intentional stop\n",
                   shadow_words==4?"eleven shadow vendor":
                   shadow_words==3?"eleven shadow product":shadow_words==2?"eleven synthetic pair":
                   shadow_words?"eleven synthetic shadow":d11pair?"eleven D11 pair":
                   chipreply?"eleven post-ChipControl":chipstop?"eleven ChipControl":
                   srom?"eleven serial ROM":gen2?"eleven Gen2":returning?"eleven ChipCommon return":"ten EROM");
        }
#endif
        run_case(WARM,true);
        if(chipwrite)
            printf("PASS Pro owner %s stop before ChipControl write at +28\n",empty_mac?"empty":"synthetic");
        else if(shadow_words==SHADOW_COUNT)
            printf("PASS Pro owner %s footer stop before selector 29\n",empty_mac?"empty":"synthetic");
        else if(shadow_words==FOOTER_WORD)
            printf("PASS Pro owner %s MAC stop before R11 footer at +39d2\n",empty_mac?"empty":"synthetic");
        else if(shadow_words==MAC_WORD)puts("PASS Pro owner stop before R11 station address at +3890");
        else if(shadow_words==SIGNATURE_WORD)puts("PASS Pro owner stop before R11 signature at +3880");
        else if(shadow_words>=5)printf("PASS Pro owner stop with synthetic R11 word %u\n",shadow_words-1);
        else puts(shadow_words==4?"PASS Pro owner stop with captured R11 product and vendor":
             shadow_words==3?"PASS Pro owner stop with captured R11 product and separate PCI product":
             shadow_words==2?"PASS Pro owner stop with synthetic R11 words 0 and 1":
             shadow_words?"PASS Pro owner stop with synthetic R11 word 0":
             "PASS archived Pro owner stop with separate Ubuntu PCI pair");
        return 0;
    }
    assert(argc==1);
    /* Invalid inputs must consume the attempt before any platform call. */
    for(unsigned i=0;i<4;i++) {
        pid_t pid=fork();
        assert(pid>=0);
        if(!pid) {
            size_t count=i==1?75:i==2?77:76;
            const struct pro112_stop_receipt *r=pro112_erom_once(NULL,0x15034360,0x1810a000,
                                                               i?words:NULL,count);
            assert(r && !r->entered && !r->expected_stop && !r->callbacks && !walks && !reads && !ecam);
            assert(!pro112_owner_once(NULL) && (i!=3 || r->scrubbed));
            _exit(0);
        }
        int status;
        assert(waitpid(pid,&status,0)==pid && WIFEXITED(status) && !WEXITSTATUS(status));
    }
    puts("PASS missing, short, oversized and empty EROM rejected");
#ifndef PRO112_PRIVATE
    /* Probe each byte lane at both ends of the private RAM scan. */
    for(unsigned i=0;i<8;i++) {
        dirty_ram=i+1;
        isolated_case(RAW_STORE,false);
        dirty_ram=2097152-i;
        isolated_case(RAW_STORE,false);
    }
    dirty_ram=0;
    puts("PASS all byte lanes of first and last private RAM words checked");
#endif
    for(unsigned mode=0;mode<=1;mode++) {
        common=mode;
        unsigned count=common?CASES:CONTROL_CASES;
        for(unsigned f=0;f<count;f++) {
            isolated_case(f,false);
        }
        printf("PASS %u Pro owner cases, %s selector withheld, no retry\n",
               count,common?"EROM":"first");
    }
}
