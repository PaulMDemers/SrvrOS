/* Standalone stop-before-store diagnostic. No boot registration. The PCI
 * owner observes an already fenced Pro. It never establishes or releases
 * that fence, maps a BAR or hands a hardware pointer to STA. */
#include <limine.h>
#include <srvros/display_profile.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include <srvros/sha256.h>
#include <srvros/vmm.h>
#include "pro112_admission.h"
#include "pro112_owner.h"
#include "../src/drivers/intel_alias_ram.inc"

extern bool pro112_fence_held(void);
extern uint32_t pro112_wlan_rp03_device(void);

static const struct vmm_physical_span bars[]={{0xa0600000,8},{0xa0400000,512}};
static struct intel_alias_ram_catalog catalog;
static struct pro112_stop_receipt receipt;
static struct sta_result result;
static bool claimed,armed;
enum boundary { STOP_FIRST, STOP_EROM, STOP_RETURN, STOP_RESELECT, STOP_AFTER_PI, STOP_AFTER_SROM,
                STOP_CHIPCONTROL, STOP_AFTER_CHIPCONTROL, STOP_R11, STOP_AFTER_SYNTHETIC_WORD,
                STOP_AFTER_SYNTHETIC_PAIR, STOP_AFTER_SHADOW_PRODUCT, STOP_AFTER_SHADOW_VENDOR,
                STOP_AFTER_SYNTHETIC_WORD4, STOP_AFTER_SYNTHETIC_WORD5, STOP_AFTER_SYNTHETIC_WORD6,
                STOP_AFTER_SYNTHETIC_WORD7, STOP_AFTER_SYNTHETIC_WORD8, STOP_AFTER_SYNTHETIC_WORD9,
                STOP_AFTER_SYNTHETIC_WORD10, STOP_AFTER_SYNTHETIC_WORD11, STOP_AFTER_SYNTHETIC_WORD12,
                STOP_AFTER_SYNTHETIC_WORD13, STOP_AFTER_SYNTHETIC_WORD14, STOP_AFTER_SYNTHETIC_WORD15,
                STOP_AFTER_SYNTHETIC_WORD16, STOP_AFTER_SYNTHETIC_WORD17, STOP_AFTER_SYNTHETIC_WORD18,
                STOP_AFTER_SYNTHETIC_WORD19, STOP_AFTER_SYNTHETIC_WORD20, STOP_AFTER_SYNTHETIC_WORD21,
                STOP_AFTER_SYNTHETIC_WORD22, STOP_AFTER_SYNTHETIC_WORD23, STOP_AFTER_SYNTHETIC_WORD24,
                STOP_BEFORE_R11_SIGNATURE, STOP_BEFORE_R11_MAC,
                STOP_R11_SYNTHETIC_MAC, STOP_R11_EMPTY_MAC,
                STOP_AFTER_SYNTHETIC_FOOTER, STOP_AFTER_EMPTY_FOOTER,
                STOP_SYNTHETIC_CHIP_WRITE, STOP_EMPTY_CHIP_WRITE };
static enum boundary stop_at;
static uint64_t root;
static uint32_t config[64];
enum { COMMON_PAGE=0x18000000, CHIP_ID=0x15034360, EROM_PAGE=0x1810a000 };
enum { COMMON_WRAPPER=0x18100000, LEGACY_WRAP=0xac, GEN2_WRAP=0x70 };
enum { D11_PAGE=0x18001000, D11_WRAPPER=0x18101000 };
/* Plain R11 has synthetic zeros at words 4..63, 66..71 and 75..232.
 * Only fallback fixtures put footers at 63 and 219. The IDs, signature
 * and revision come from the R11 identity capture, independently of PCI. */
enum { PRODUCT_INDEX=2, VENDOR_INDEX=3, R11_PRODUCT=0x0112, R11_VENDOR=0x106b };
enum { R11_SIGNATURE=0x0634, R11_REVISION=0x2420 };
static const uint16_t shadow_fixture[R11_WORDS]={
    0x0001,0x0000,R11_PRODUCT,R11_VENDOR,
    [PRO112_R11_SIGNATURE_INDEX]=R11_SIGNATURE, [PRO112_R11_REVISION_INDEX]=R11_REVISION,
    [PRO112_R11_MAC_INDEX]=0x0200, [PRO112_R11_MAC_INDEX+2]=0x0001,
    [PRO112_R11_FOOTER_INDEX]=0x430b
};
_Static_assert(R11_BASE+2*PRO112_R11_SIGNATURE_INDEX==0x3880,"R11 signature offset");
_Static_assert(R11_BASE+2*PRO112_R11_REVISION_INDEX==0x3882,"R11 revision offset");
_Static_assert(R11_BASE+2*PRO112_R11_MAC_INDEX==0x3890,"R11 station address offset");
_Static_assert(R11_BASE+2*PRO112_R11_FOOTER_INDEX==0x39d2,"R11 footer offset");
_Static_assert(PRO112_R11_FOOTER_INDEX+1==R11_WORDS,"R11 length");
_Static_assert(sizeof shadow_fixture==sizeof receipt.shadow_words,"shadow receipt size");

static bool before_chip_write(void) {
    return stop_at==STOP_SYNTHETIC_CHIP_WRITE || stop_at==STOP_EMPTY_CHIP_WRITE;
}

static bool complete_shadow(void) {
    return stop_at==STOP_AFTER_SYNTHETIC_FOOTER || stop_at==STOP_AFTER_EMPTY_FOOTER || before_chip_write();
}

static uint16_t shadow_expected(unsigned index) {
    if(stop_at==STOP_R11_EMPTY_MAC || stop_at==STOP_AFTER_EMPTY_FOOTER || stop_at==STOP_EMPTY_CHIP_WRITE) {
        if(index>=PRO112_R11_MAC_INDEX && index<PRO112_R11_MAC_INDEX+3)return 0;
        if(index==PRO112_R11_FOOTER_INDEX)return 0xd50b;
    }
    return shadow_fixture[index];
}

static unsigned shadow_limit(void) {
    if(complete_shadow())return R11_WORDS;
    if(stop_at==STOP_R11_SYNTHETIC_MAC || stop_at==STOP_R11_EMPTY_MAC)return PRO112_R11_FOOTER_INDEX;
    if(stop_at==STOP_BEFORE_R11_MAC)return PRO112_R11_MAC_INDEX;
    if(stop_at==STOP_BEFORE_R11_SIGNATURE)return PRO112_R11_SIGNATURE_INDEX;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD24)return 25;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD23)return 24;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD22)return 23;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD21)return 22;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD20)return 21;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD19)return 20;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD18)return 19;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD17)return 18;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD16)return 17;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD15)return 16;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD14)return 15;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD13)return 14;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD12)return 13;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD11)return 12;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD10)return 11;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD9)return 10;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD8)return 9;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD7)return 8;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD6)return 7;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD5)return 6;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD4)return 5;
    if(stop_at==STOP_AFTER_SHADOW_VENDOR)return 4;
    if(stop_at==STOP_AFTER_SHADOW_PRODUCT)return 3;
    if(stop_at==STOP_AFTER_SYNTHETIC_PAIR)return 2;
    if(stop_at==STOP_AFTER_SYNTHETIC_WORD)return 1;
    return 0;
}

enum { PI_PAGE=0x18003000, PI_WRAPPER=0x18103000, PI_OFFSET=0x800, PI_WORD=0x3801 };
enum { SROM_OFFSET=0x190, SROM_CONTROL=0x23, CHIPCONTROL_OFFSET=0x28, CHIPCONTROL_WORD=0 };
/* STA requests 5..30. The first visit to Gen2 uses the legacy selector.
 * The second uses +70 directly. Never derive addresses from ROM data. */
static const struct pro112_field core_order[]={
    {0x80,COMMON_PAGE},{LEGACY_WRAP,COMMON_WRAPPER},
    {0x80,D11_PAGE},{LEGACY_WRAP,D11_WRAPPER},
    {0x80,0x18002000},{LEGACY_WRAP,0x18102000},
    {0x80,PI_PAGE},{LEGACY_WRAP,PI_WRAPPER},
    {0x80,0x18004000},{LEGACY_WRAP,0x18104000},
    {0x80,PI_PAGE},{GEN2_WRAP,PI_WRAPPER},
    /* After the halfword read, STA uses +70 for all remaining wrappers. */
    {0x80,0x18004000},{GEN2_WRAP,0x18104000},
    {0x80,D11_PAGE},{GEN2_WRAP,D11_WRAPPER},
    {0x80,COMMON_PAGE},{GEN2_WRAP,COMMON_WRAPPER},
    /* After the serial ROM control read, visit D11 then ChipCommon. */
    {0x80,D11_PAGE},{GEN2_WRAP,D11_WRAPPER},
    {0x80,COMMON_PAGE},{GEN2_WRAP,COMMON_WRAPPER},
    /* After the measured ChipControl reply, select D11. */
    {0x80,D11_PAGE},{GEN2_WRAP,D11_WRAPPER},
    /* Return to ChipCommon only after the complete R11 image. */
    {0x80,COMMON_PAGE},{GEN2_WRAP,COMMON_WRAPPER}
};
enum { PI_STEPS=12, SROM_STEPS=PI_STEPS+6, CHIP_STEPS=SROM_STEPS+4,
       D11_STEPS=CHIP_STEPS+2, CORE_STEPS=sizeof core_order/sizeof *core_order };
_Static_assert(CORE_STEPS==D11_STEPS+2,"ChipCommon return selector count");
/* Fixed-slice measurements reordered for STA. The third register lives
 * in the ChipCommon window, independent of the PCI capability at +ac. */
static const struct pro112_field cc_order[PRO112_CC_READS]={
    {0x2c,0xa4d},{4,0x58680001},{0xac,3},{0x604,0x10a22b11}
};
/* The control run leaves both saved words zero. */
static uint32_t saved_chip,saved_erom;
static const struct pci_device *card,*port;

/* A pointer into either aperture resolves only to private RAM. No actual
 * physical addresses for pool allocations are computed. */
static _Alignas(4096) struct pro112_scratch {
    union { uint32_t regs[32768/4]; uint16_t halves[32768/2]; };
    union { uint8_t ram[2097152]; uint64_t ram_words[2097152/8]; };
    uint8_t pool[65536];
    uint32_t rom[PRO112_ROM_WORDS],cc[PRO112_CC_READS],pci[64];
    uint32_t srom,chipcontrol;
    uint16_t pi,product,vendor,signature,revision;
} scratch;

static uint16_t shadow_prefix(unsigned index) {
    if(index==PRODUCT_INDEX)return scratch.product;
    if(index==VENDOR_INDEX)return scratch.vendor;
    if(index==PRO112_R11_SIGNATURE_INDEX)return scratch.signature;
    if(index==PRO112_R11_REVISION_INDEX)return scratch.revision;
    if(stop_at==STOP_R11_SYNTHETIC_MAC || stop_at==STOP_AFTER_SYNTHETIC_FOOTER || stop_at==STOP_SYNTHETIC_CHIP_WRITE) {
        /* Same private fixture bytes as synthetic_shadow: 145=2, 148=1. */
        if(index==PRO112_R11_MAC_INDEX)return 2u<<8;
        if(index==PRO112_R11_MAC_INDEX+2)return 1;
    }
    return index==0?0x0001:0x0000;
}

/* Feed the little-endian prefix and format byte, low bit first, into
 * the normal (left-shifting) polynomial. r11_image independently checks
 * the reflected residue over all 468 bytes, including the stored CRC. */
static uint16_t shadow_reply(unsigned index) {
    if(index!=PRO112_R11_FOOTER_INDEX)return shadow_prefix(index);
    uint8_t crc=0xff;
    for(unsigned i=0;i<R11_WORDS;i++) {
        bool last=i==PRO112_R11_FOOTER_INDEX;
        uint16_t word=last?11:shadow_prefix(i);
        for(unsigned bit=0;bit<(last?8u:16u);bit++) {
            unsigned feedback=(crc>>7)^((word>>bit)&1u);
            crc=(uint8_t)((crc<<1)^(feedback?0xd5:0));
        }
    }
    uint8_t stored=0;
    for(unsigned bit=0;bit<8;bit++)
        stored=(uint8_t)((stored<<1)|(((crc>>bit)&1u)^1u));
    return ((uint16_t)stored<<8)|11u;
}

static bool blank(size_t length) {
    /* Every isolated fault scans all 2 MiB repeatedly. Check private RAM
     * in aligned words. Keep byte checks for the aperture and metadata. */
    const size_t start=offsetof(struct pro112_scratch,ram);
    if(length<start+sizeof scratch.ram || length>sizeof scratch)return false;
    const volatile uint8_t *p=(const volatile uint8_t *)&scratch;
    for(size_t i=0;i<start;i++)if(p[i])return false;
    const volatile uint64_t *words=scratch.ram_words;
    for(size_t i=0;i<sizeof scratch.ram_words/sizeof *words;i++)if(words[i])return false;
    for(size_t i=start+sizeof scratch.ram;i<length;i++)if(p[i])return false;
    return true;
}

static bool unmapped(void) {
    struct vmm_alias_inventory inv;
    struct vmm_unmapped_detail why;
    if(!root || !vmm_diagnostic_sole_kernel_root(root))return false;
    for(unsigned i=0;i<catalog.count;i++) {
        const struct vmm_alias_ram *r=&catalog.ranges[i];
        for(unsigned j=0;j<2;j++)
            if(bars[j].physical<r->base+r->length &&
               r->base<bars[j].physical+4096ull*bars[j].pages)return false;
    }
    return vmm_diagnostic_kernel_physical_unmapped(root,bars,2,39,
             catalog.ranges,catalog.count,&inv,&why);
}

static bool route(void) {
    const struct pci_device *rp=NULL,*ep=NULL;
    uint64_t count=pci_device_count();
    if(count<2 || count>=PCI_MAX_DEVICES)return false;
    for(uint64_t i=0;i<count;i++) {
        const struct pci_device *d=pci_device_at(i);
        if(!d)return false;
        if(!d->bus && d->device==28 && d->function==2) {
            if(rp)return false;
            rp=d;
        }
        if(d->bus==2) {
            if(ep || d->device || d->function)return false;
            ep=d;
        }
    }
    if(!rp || !ep || (card && (ep!=card || rp!=port)) ||
       ep->vendor_id!=0x14e4 || ep->device_id!=0x43a0 || ep->revision!=3 ||
       ep->class_code!=2 || ep->subclass!=0x80 || ep->prog_if || ep->header_type ||
       ep->bar[0]!=0xa0600004 || ep->bar[1] || ep->bar[2]!=0xa0400004 || ep->bar[3])
        return false;
    card=ep;port=rp;
    return true;
}

static bool snapshot(void) {
    /* Require unique segment-zero ECAM coverage of BOTH buses before
     * conventional config reads, which would otherwise allow CF8 fallback. */
    uint32_t header;
    if(!display_profile_is_pro112_board() || !vmm_diagnostic_sole_kernel_root(root) ||
       !route() || !pci_read_extended_config32(port,0x100,&header) || header ||
       !pci_read_extended_config32(card,0x100,&header) || header!=0x13c10001 ||
       !pro112_fence_held() || pci_read_config32(port,0x48)!=receipt.port_status)return false;
    for(unsigned i=0;i<sizeof pro112_endpoint/sizeof *pro112_endpoint;i++) {
        unsigned off=pro112_endpoint[i].offset;
        uint32_t value=pci_read_config32(card,off);
        if(value!=pro112_endpoint[i].expected)return false;
        if(!receipt.entered)config[off/4]=value;
    }
    uint32_t value=pci_read_config32(card,0x88);
    if(!receipt.entered)config[0x88/4]=value;
    return !value && pci_read_config32(card,0xd4)==0x400 &&
           pci_read_config32(card,0xd4)==0x400 && pci_read_config32(card,0x88)==0 &&
           pci_read_config32(card,0)==0x43a014e4 && pro112_fence_held();
}

/* The adapter samples WIN before entering STA. STA reads +88 and WIN.
 * Only after the modeled selection may it walk the saved PCI capabilities.
 * Repeated offsets are intentional. No callback performs a PCI read. */
static const unsigned order[]={
    0x80,0x88,0x80, 8,12,4,0x34,0x48,0x48,0x58,0x58,0x68,0x68,0xac,
    /* A second capability walk between selector requests 14 and 15. */
    12,4,0x34,0x48,0x48,0x58,0x58,0x68,0x68,0xac
};
enum { BEFORE_SELECT=3, THROUGH_CAPS=14, THROUGH_GEN2=sizeof order/sizeof *order };
_Static_assert(sizeof order==sizeof receipt.offsets,"PCI receipt size");
static bool wrapper_selected(void);
static unsigned read_snapshot(unsigned off) {
    unsigned i=receipt.cfg_reads++;
    if(i>=THROUGH_GEN2)return UINT32_MAX;
    receipt.offsets[i]=off;
    if(off!=order[i] || (i>=BEFORE_SELECT && !receipt.simulated_window))return UINT32_MAX;
    if(i>=THROUGH_CAPS && (stop_at<STOP_AFTER_PI || receipt.requests!=14 ||
       receipt.core_steps!=10 || !wrapper_selected() || scratch.pci[off/4]!=config[off/4]))
        return UINT32_MAX;
    return scratch.pci[off/4];
}

/* Pinned little-endian capture. Keep the raw words outside the repository.
 * STA sees a separate copy. Verify the reference on admission and retirement. */
static bool rom_matches(void) {
    static const uint8_t expected[32]={
        0xcd,0x32,0xab,0x0d,0x55,0x16,0x09,0xfc,0xe9,0xe9,0xaf,0xe0,0xf9,0x2c,0xee,0x7e,
        0x90,0x67,0xc9,0x64,0x3e,0x2d,0x4e,0x54,0xad,0xc7,0xd9,0x9e,0xc8,0x24,0x34,0xc2
    };
    uint8_t digest[32];
    sha256_digest((const uint8_t *)scratch.rom,sizeof scratch.rom,digest);
    for(unsigned i=0;i<sizeof digest;i++)if(digest[i]!=expected[i])return false;
    return true;
}

static void scrub(void) {
    volatile uint8_t *p=(volatile uint8_t *)&scratch;
    for(size_t i=0;i<sizeof scratch;i++)p[i]=0;
    receipt.scrubbed=blank(sizeof scratch);
}

static bool retire_aperture(void) {
    if(receipt.core_steps) {
        if(receipt.core_steps==D11_STEPS) {
            for(unsigned i=0;i<shadow_limit();i++) {
                if(scratch.halves[R11_BASE/2+i]!=shadow_expected(i))return false;
                scratch.halves[R11_BASE/2+i]=0;
            }
        } else if(receipt.core_steps==SROM_STEPS) {
            if(scratch.regs[SROM_OFFSET/4]!=SROM_CONTROL)return false;
            scratch.regs[SROM_OFFSET/4]=0;
        } else if(receipt.core_steps==PI_STEPS) {
            if(scratch.halves[PI_OFFSET/2]!=PI_WORD)return false;
            scratch.halves[PI_OFFSET/2]=0;
        }
    } else if(receipt.simulated_window==COMMON_PAGE && receipt.rom_reads) {
        for(unsigned i=0;i<PRO112_CC_READS;i++) {
            unsigned index=cc_order[i].offset/4;
            if(scratch.regs[index]!=cc_order[i].expected)return false;
            scratch.regs[index]=0;
        }
    } else if(receipt.simulated_window==COMMON_PAGE) {
        if(scratch.regs[0]!=CHIP_ID || scratch.regs[0xfc/4]!=EROM_PAGE)return false;
        scratch.regs[0]=scratch.regs[0xfc/4]=0;
    } else if(receipt.simulated_window==EROM_PAGE) {
        for(unsigned i=0;i<PRO112_ROM_WORDS;i++)
            if(scratch.regs[i]!=scratch.rom[i])return false;
        for(unsigned i=0;i<PRO112_ROM_WORDS;i++)scratch.regs[i]=0;
    }
    return blank(offsetof(struct pro112_scratch,pool));
}

static bool cc_matches(void) {
    for(unsigned i=0;i<PRO112_CC_READS;i++)
        if(scratch.cc[i]!=cc_order[i].expected)return false;
    return true;
}

static bool wrapper_selected(void) {
    /* At an odd step the primary has advanced and the previous wrapper
     * is still selected. No register read is allowed between the pair. */
    unsigned done=receipt.core_steps;
    if(done>CORE_STEPS)return false;
    unsigned pairs=done/2;
    unsigned primary=done?core_order[(done-1)&~1u].expected:COMMON_PAGE;
    unsigned secondary=pairs?core_order[2*pairs-1].expected:COMMON_WRAPPER;
    unsigned request=pairs?core_order[2*pairs-1].offset:LEGACY_WRAP;
    return receipt.wrapper_request==request && receipt.wrapper_offset==GEN2_WRAP &&
           receipt.simulated_wrapper==secondary && receipt.simulated_window==primary &&
           scratch.pci[GEN2_WRAP/4]==secondary && scratch.pci[0x80/4]==primary &&
           receipt.pci_header==0x20010 && scratch.pci[LEGACY_WRAP/4]==receipt.pci_header &&
           config[LEGACY_WRAP/4]==receipt.pci_header && config[GEN2_WRAP/4]==0x18101000 &&
           config[0x80/4]==0x18001000;
}

static bool select_core(unsigned off,unsigned value) {
    unsigned i=receipt.core_steps;
    unsigned limit=stop_at==STOP_AFTER_PI?PI_STEPS:stop_at==STOP_AFTER_SROM?SROM_STEPS:
                   before_chip_write()?CORE_STEPS:stop_at>=STOP_R11?D11_STEPS:CHIP_STEPS;
    if(i>=limit || receipt.requests!=5+i || receipt.cc_reads!=PRO112_CC_READS ||
       receipt.cfg_reads!=(i<10?THROUGH_CAPS:THROUGH_GEN2) ||
       receipt.pi_reads!=(i>=PI_STEPS) || receipt.srom_reads!=(i>=SROM_STEPS) ||
       receipt.chipcontrol_reads!=(i>=CHIP_STEPS) ||
       result.reads!=2+PRO112_ROM_READS+PRO112_CC_READS+receipt.pi_reads+
                     receipt.srom_reads+receipt.chipcontrol_reads+receipt.shadow_reads ||
       !wrapper_selected() ||
       off!=core_order[i].offset || value!=core_order[i].expected)return false;
    /* Check both address descriptors in the pinned Pro EROM. The
     * selector table remains the only source of accepted targets. */
    if(i>=CHIP_STEPS && (scratch.rom[11]!=(D11_PAGE|0x05u) ||
                         scratch.rom[12]!=(D11_WRAPPER|0xc5u)))return false;
    if(i>=D11_STEPS) {
        /* The second ChipCommon wrapper (EROM[7]) is not the requested one. */
        if(receipt.shadow_reads!=R11_WORDS || receipt.shadow_request_width ||
           result.last_reg!=R11_BASE+2*PRO112_R11_FOOTER_INDEX ||
           scratch.rom[3]!=(COMMON_PAGE|0x05u) || scratch.rom[6]!=(COMMON_WRAPPER|0xc5u) ||
           r11_image(receipt.shadow_words,receipt.shadow_reads)!=R11_VALID)return false;
        if(i==D11_STEPS+1 && !blank(offsetof(struct pro112_scratch,pool)))return false;
    }
    if((!i || i==PI_STEPS || i==SROM_STEPS || i==CHIP_STEPS || i==D11_STEPS) &&
       !retire_aperture())return false;
    if(off==0x80) {
        scratch.pci[0x80/4]=value;
        receipt.simulated_window=value;
    } else {
        scratch.pci[GEN2_WRAP/4]=value;
        receipt.wrapper_request=off;
        receipt.simulated_wrapper=value;
    }
    receipt.core_steps++;
    if(!wrapper_selected())return false;
    if(receipt.core_steps==PI_STEPS) {
        if(scratch.pi!=PI_WORD || !blank(offsetof(struct pro112_scratch,pool)))return false;
        scratch.halves[PI_OFFSET/2]=scratch.pi;
    } else if(receipt.core_steps==SROM_STEPS) {
        if(scratch.srom!=SROM_CONTROL || !blank(offsetof(struct pro112_scratch,pool)))return false;
        scratch.regs[SROM_OFFSET/4]=scratch.srom;
    } else if(receipt.core_steps==CHIP_STEPS && stop_at>=STOP_AFTER_CHIPCONTROL) {
        if(scratch.chipcontrol!=CHIPCONTROL_WORD || !blank(offsetof(struct pro112_scratch,pool)))return false;
        scratch.regs[CHIPCONTROL_OFFSET/4]=scratch.chipcontrol;
    } else if(receipt.core_steps==D11_STEPS && shadow_limit()) {
        if(!blank(offsetof(struct pro112_scratch,pool)))return false;
        for(unsigned i=0;i<shadow_limit();i++) {
            uint16_t value=shadow_reply(i);
            if(value!=shadow_expected(i))return false;
            scratch.halves[R11_BASE/2+i]=value;
        }
        if(complete_shadow() && r11_image(&scratch.halves[R11_BASE/2],R11_WORDS)!=R11_VALID)return false;
    }
    return true;
}

static bool selector(unsigned off,unsigned value) {
    receipt.requests++;
    receipt.offset=off;
    receipt.value=value;
    if(result.step!=2 || result.refused)return false;
    /* The footer controls still refuse request 29. */
    if(complete_shadow() && !before_chip_write() && receipt.requests==29)return false;
    if(stop_at>=STOP_AFTER_PI && receipt.requests>=5)return select_core(off,value);
    if(stop_at>=STOP_RESELECT && receipt.requests==4) {
        if(off!=LEGACY_WRAP || value!=COMMON_WRAPPER || receipt.simulated_window!=COMMON_PAGE ||
           receipt.rom_reads!=PRO112_ROM_READS || receipt.cc_reads ||
           scratch.pci[LEGACY_WRAP/4]!=0x20010 || scratch.pci[GEN2_WRAP/4]!=0x18101000)return false;
        /* Translate this one request into a private Gen2 wrapper selection.
         * Keep the original PCI configuration snapshot intact. */
        receipt.wrapper_request=off;
        receipt.wrapper_offset=GEN2_WRAP;
        scratch.pci[GEN2_WRAP/4]=value;
        receipt.simulated_wrapper=scratch.pci[GEN2_WRAP/4];
        receipt.pci_header=scratch.pci[LEGACY_WRAP/4];
        return wrapper_selected();
    }
    if(off!=0x80)return false;
    if(receipt.requests==1 && stop_at!=STOP_FIRST && value==COMMON_PAGE &&
       receipt.cfg_reads==BEFORE_SELECT && retire_aperture()) {
        scratch.regs[0]=saved_chip;
        scratch.regs[0xfc/4]=saved_erom;
    } else if(receipt.requests==2 && stop_at>=STOP_RETURN && value==EROM_PAGE &&
              receipt.simulated_window==COMMON_PAGE && receipt.cfg_reads==THROUGH_CAPS &&
              receipt.replies==2 && result.reads==2 && rom_matches() && retire_aperture()) {
        for(unsigned i=0;i<PRO112_ROM_WORDS;i++)scratch.regs[i]=scratch.rom[i];
    } else if(receipt.requests==3 && stop_at>=STOP_RESELECT && value==COMMON_PAGE &&
              receipt.simulated_window==EROM_PAGE && receipt.rom_reads==PRO112_ROM_READS &&
              receipt.rom_words==PRO112_ROM_WORDS && result.reads==2+PRO112_ROM_READS &&
              rom_matches() && cc_matches() && retire_aperture()) {
        for(unsigned i=0;i<PRO112_CC_READS;i++)scratch.regs[cc_order[i].offset/4]=scratch.cc[i];
    } else return false;
    scratch.pci[off/4]=value;
    receipt.simulated_window=scratch.pci[0x80/4];
    return true;
}

/* Dword indices in the complete hosted STA trace, including lookahead.
 * The last word is the end marker. Never use descriptor data as an address. */
static const uint8_t rom_order[]={
    0,1,2,3,4,4,5,6,6,7,8,9,10,11,12,12,13,14,15,16,17,18,18,19,20,21,22,22,
    23,24,25,26,27,28,28,29,30,31,32,33,34,34,35,36,37,38,39,40,40,41,42,43,
    43,44,45,45,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,
    65,66,67,68,69,70,71,72,73,74,75
};
_Static_assert(sizeof rom_order==PRO112_ROM_READS,"STA enumeration order");

static unsigned register_reads(void) {
    return receipt.replies+receipt.rom_reads+receipt.cc_reads+receipt.pi_reads+receipt.srom_reads+
           receipt.chipcontrol_reads+receipt.shadow_reads;
}

/* Check the width and the entire pointer before allowing
 * the OSL load, even if an unrelated address has the same low dword. */
bool pro112_owner_read(uintptr_t address,unsigned window,unsigned width) {
    if(receipt.simulated_window!=window ||
       receipt.cfg_reads!=(receipt.core_steps>=PI_STEPS?THROUGH_GEN2:THROUGH_CAPS) ||
       result.step!=2 || result.refused || register_reads()!=result.reads)
        return false;
    if(window==D11_PAGE) {
        unsigned done=receipt.shadow_reads,limit=shadow_limit();
        if(stop_at<STOP_R11 || receipt.requests!=28 || receipt.core_steps!=D11_STEPS ||
           !wrapper_selected() || receipt.chipcontrol_reads!=1 || done>limit ||
           result.reads!=96+done || width!=2 ||
           address!=(uintptr_t)&scratch.halves[R11_BASE/2+done])return false;
        if(done<limit) {
            uint16_t value=scratch.halves[R11_BASE/2+done];
            if(value!=shadow_expected(done) || value!=shadow_reply(done))return false;
            receipt.shadow_words[done]=value;
            receipt.shadow_reads++;
            return true;
        }
        if(complete_shadow())return false; /* Only a selector may follow word 233. */
        /* Match the next pointer without loading the refused halfword. */
        receipt.shadow_request_width=width;
        return false;
    }
    if(window==PI_PAGE) {
        if(stop_at<STOP_AFTER_PI || receipt.requests!=16 || receipt.core_steps!=PI_STEPS ||
           !wrapper_selected() || receipt.pi_reads || width!=2 ||
           address!=(uintptr_t)&scratch.halves[PI_OFFSET/2] ||
           scratch.pi!=PI_WORD || scratch.halves[PI_OFFSET/2]!=scratch.pi)return false;
        receipt.pi_word=scratch.halves[PI_OFFSET/2];
        receipt.pi_reads++;
        return true;
    }
    if(width!=4)return false;
    if(window==EROM_PAGE) {
        if(stop_at<STOP_RETURN || receipt.requests!=2 || receipt.replies!=2 ||
           receipt.rom_reads>=PRO112_ROM_READS)return false;
        unsigned i=rom_order[receipt.rom_reads];
        if(i>=PRO112_ROM_WORDS || address!=(uintptr_t)&scratch.regs[i] ||
           scratch.regs[i]!=scratch.rom[i])return false;
        if(i==receipt.rom_words)receipt.rom_words++;
        receipt.rom_reads++;
        return true;
    }
    if(window!=COMMON_PAGE)return false;
    if(receipt.core_steps==CHIP_STEPS) {
        if(receipt.requests!=26 || !wrapper_selected() || receipt.srom_reads!=1 ||
           result.reads!=95 || receipt.chipcontrol_reads ||
           address!=(uintptr_t)&scratch.regs[CHIPCONTROL_OFFSET/4])return false;
        receipt.chipcontrol_width=width;
        /* The no-reply control still interrupts before the OSL load.
         * Only the explicitly supplied sixth word can authorize it. */
        if(stop_at<STOP_AFTER_CHIPCONTROL || scratch.chipcontrol!=CHIPCONTROL_WORD ||
           scratch.regs[CHIPCONTROL_OFFSET/4]!=scratch.chipcontrol)return false;
        receipt.chipcontrol=scratch.regs[CHIPCONTROL_OFFSET/4];
        receipt.chipcontrol_reads++;
        return true;
    }
    if(receipt.core_steps==SROM_STEPS) {
        if(stop_at<STOP_AFTER_SROM || receipt.requests!=22 || !wrapper_selected() ||
           receipt.pi_reads!=1 || receipt.srom_reads || address!=(uintptr_t)&scratch.regs[SROM_OFFSET/4] ||
           scratch.srom!=SROM_CONTROL || scratch.regs[SROM_OFFSET/4]!=scratch.srom)return false;
        receipt.srom_control=scratch.regs[SROM_OFFSET/4];
        receipt.srom_reads++;
        return true;
    }
    if(receipt.requests==4 && stop_at>=STOP_RESELECT) {
        unsigned i=receipt.cc_reads;
        if(!wrapper_selected() || i>=PRO112_CC_READS)return false;
        unsigned index=cc_order[i].offset/4;
        if(address!=(uintptr_t)&scratch.regs[index] || scratch.regs[index]!=cc_order[i].expected ||
           scratch.regs[index]!=scratch.cc[i])return false;
        receipt.cc_values[i]=scratch.regs[index];
        receipt.cc_reads++;
        return true;
    }
    if(receipt.requests!=1 || receipt.replies>=2)return false;
    unsigned index=receipt.replies?0xfc/4:0;
    if(address!=(uintptr_t)&scratch.regs[index] ||
       scratch.regs[index]!=(index?EROM_PAGE:CHIP_ID))return false;
    if(index)receipt.erom=scratch.regs[index];
    else receipt.chip=scratch.regs[index];
    receipt.replies++;
    return true;
}

/* Observation only. The adapter unconditionally interrupts every write,
 * including an equal-value echo. An offset alone cannot identify it. */
void pro112_owner_write_attempt(uintptr_t address,unsigned window,unsigned width,unsigned value) {
    if(!before_chip_write() || result.step!=2 || result.refused || result.writes ||
       receipt.core_steps!=CORE_STEPS || receipt.requests!=30 || receipt.cfg_reads!=THROUGH_GEN2 ||
       window!=COMMON_PAGE || !wrapper_selected() || receipt.shadow_reads!=R11_WORDS ||
       register_reads()!=result.reads || result.reads!=330 || receipt.denied_write_width ||
       address!=(uintptr_t)&scratch.regs[CHIPCONTROL_OFFSET/4])return;
    receipt.denied_write_width=width;
    receipt.denied_write_value=value;
}

static const struct sta_bus ops={
    .regs=(volatile uint8_t *)scratch.regs,.ram=scratch.ram,.pool=scratch.pool,
    .base=0xa0600000,.ram_base=0xa0400000,
    .physical=0x1000000,.capacity=sizeof scratch.pool,
    .read=read_snapshot,.write=selector,.now=timer_monotonic_us,.delay=timer_delay_us
};

bool pro112_owner_take(const struct sta_bus *candidate,struct sta_result *out) {
    if(!armed || candidate!=&ops || out!=&result)return false;
    armed=false;
    receipt.entered=true;
    return true;
}

static bool expected_sequence(void) {
    if(stop_at>=STOP_R11) {
        unsigned supplied=shadow_limit();
        unsigned offset=R11_BASE+2*supplied;
        for(unsigned i=0;i<supplied;i++)
            if(receipt.shadow_words[i]!=shadow_expected(i))return false;
        if(receipt.shadow_reads!=supplied)return false;
        if(complete_shadow()) {
            if(receipt.shadow_request_width || r11_image(receipt.shadow_words,supplied)!=R11_VALID)return false;
            if(before_chip_write()) {
                if(receipt.refused!=2 || receipt.detail!=CHIPCONTROL_OFFSET || result.last_reg!=CHIPCONTROL_OFFSET ||
                   receipt.offset!=GEN2_WRAP || receipt.value!=COMMON_WRAPPER ||
                   receipt.denied_write_width!=4 || receipt.denied_write_value!=receipt.chipcontrol)return false;
            } else if(receipt.refused!=1 || receipt.detail!=0x80 || receipt.offset!=0x80 ||
                      receipt.value!=COMMON_PAGE || result.last_reg!=offset-2)return false;
        } else if(receipt.shadow_request_width!=2 || receipt.detail!=offset || result.last_reg!=offset ||
           receipt.offset!=GEN2_WRAP || receipt.value!=D11_WRAPPER)return false;
    } else if(stop_at==STOP_CHIPCONTROL) {
        if(receipt.chipcontrol_width!=4 || receipt.chipcontrol_reads || receipt.detail!=CHIPCONTROL_OFFSET ||
           result.last_reg!=CHIPCONTROL_OFFSET || receipt.completed_reads!=95 ||
           receipt.offset!=GEN2_WRAP || receipt.value!=COMMON_WRAPPER)return false;
    } else if(receipt.detail!=0x80 || receipt.offset!=0x80)return false;
    if(stop_at==STOP_FIRST)
        return !receipt.simulated_window && receipt.cfg_reads==BEFORE_SELECT &&
            !receipt.replies && receipt.requests==1 && receipt.value==COMMON_PAGE &&
            receipt.callbacks==3;
    if(receipt.cfg_reads!=(stop_at>=STOP_AFTER_PI?THROUGH_GEN2:THROUGH_CAPS) || receipt.replies!=2 ||
       receipt.chip!=CHIP_ID || receipt.erom!=EROM_PAGE)return false;
    if(stop_at==STOP_EROM)
        return receipt.simulated_window==COMMON_PAGE && receipt.requests==2 &&
            receipt.value==EROM_PAGE && receipt.callbacks==17 && !receipt.rom_reads;
    if(receipt.rom_reads!=PRO112_ROM_READS || receipt.rom_words!=PRO112_ROM_WORDS)return false;
    if(stop_at>=STOP_AFTER_PI) {
        if(receipt.cc_reads!=PRO112_CC_READS || receipt.wrapper_request!=GEN2_WRAP ||
           receipt.pi_reads!=1 || receipt.pi_word!=PI_WORD)return false;
        if(stop_at==STOP_AFTER_PI)
            return receipt.core_steps==PI_STEPS && receipt.requests==17 && receipt.value==0x18004000 &&
                receipt.simulated_window==PI_PAGE && receipt.simulated_wrapper==PI_WRAPPER &&
                !receipt.srom_reads && receipt.callbacks==134;
        if(receipt.srom_reads!=1 || receipt.srom_control!=SROM_CONTROL)return false;
        if(stop_at>=STOP_AFTER_CHIPCONTROL && (receipt.chipcontrol_width!=4 ||
           receipt.chipcontrol_reads!=1 || receipt.chipcontrol!=CHIPCONTROL_WORD ||
           receipt.completed_reads!=96+receipt.shadow_reads))return false;
        if(before_chip_write())
            return receipt.core_steps==CORE_STEPS && receipt.requests==30 && receipt.callbacks==383 &&
                receipt.simulated_window==COMMON_PAGE && receipt.simulated_wrapper==COMMON_WRAPPER;
        if(stop_at>=STOP_R11)
            return receipt.core_steps==D11_STEPS && receipt.requests==28u+complete_shadow() &&
                receipt.callbacks==147+receipt.shadow_reads+complete_shadow() &&
                receipt.simulated_window==D11_PAGE && receipt.simulated_wrapper==D11_WRAPPER;
        if(receipt.simulated_window!=COMMON_PAGE || receipt.simulated_wrapper!=COMMON_WRAPPER)return false;
        if(stop_at==STOP_AFTER_SROM)
            return receipt.core_steps==SROM_STEPS && receipt.requests==23 &&
                receipt.value==0x18001000 && receipt.callbacks==141;
        if(receipt.core_steps!=CHIP_STEPS)return false;
        if(stop_at==STOP_CHIPCONTROL)return receipt.requests==26 && receipt.callbacks==144;
        return stop_at==STOP_AFTER_CHIPCONTROL && result.last_reg==CHIPCONTROL_OFFSET &&
            receipt.requests==27 && receipt.value==D11_PAGE && receipt.callbacks==146;
    }
    if(receipt.value!=COMMON_PAGE)return false;
    if(stop_at==STOP_RETURN)
        return receipt.simulated_window==EROM_PAGE && receipt.requests==3 &&
            receipt.callbacks==18+PRO112_ROM_READS;
    return receipt.simulated_window==COMMON_PAGE && receipt.requests==5 && receipt.wrapper_offset==GEN2_WRAP &&
        receipt.cc_reads==PRO112_CC_READS && receipt.callbacks==20+PRO112_ROM_READS+PRO112_CC_READS;
}

static const struct pro112_stop_receipt *observe_r11(const struct limine_memmap_response *map,
        enum boundary boundary,uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,
        const uint32_t *cc,size_t ncc,uint16_t pi,uint16_t product,uint16_t vendor,
        uint16_t signature,uint16_t revision) {
    if(claimed)return NULL;
    claimed=true;
    stop_at=boundary;
    if(boundary!=STOP_FIRST && (chip!=CHIP_ID || erom!=EROM_PAGE))return &receipt;
    saved_chip=chip;
    saved_erom=erom;
    if(!blank(sizeof scratch))return &receipt;
    if(boundary>=STOP_AFTER_PI && pi!=PI_WORD)return &receipt;
    if(boundary>=STOP_AFTER_SHADOW_PRODUCT && product!=R11_PRODUCT)return &receipt;
    if(boundary>=STOP_AFTER_SHADOW_VENDOR && vendor!=R11_VENDOR)return &receipt;
    if(boundary>=STOP_BEFORE_R11_MAC && (signature!=R11_SIGNATURE || revision!=R11_REVISION))return &receipt;
    size_t required=boundary>=STOP_AFTER_CHIPCONTROL?PRO112_CC_WITH_CHIPCONTROL:
                    boundary>=STOP_AFTER_SROM?PRO112_CC_WITH_SROM:PRO112_CC_READS;
    if(boundary>=STOP_RESELECT && (!cc || ncc!=required))return &receipt;
    if(boundary>=STOP_AFTER_SROM && cc[PRO112_CC_READS]!=SROM_CONTROL)return &receipt;
    if(boundary>=STOP_AFTER_CHIPCONTROL && cc[PRO112_CC_WITH_SROM]!=CHIPCONTROL_WORD)return &receipt;
    if(boundary>=STOP_RETURN) {
        if(!words || count!=PRO112_ROM_WORDS)return &receipt;
        for(unsigned i=0;i<PRO112_ROM_WORDS;i++)scratch.rom[i]=words[i];
        if(!rom_matches()) { scrub();return &receipt; }
    }
    if(boundary>=STOP_RESELECT) {
        for(unsigned i=0;i<PRO112_CC_READS;i++)scratch.cc[i]=cc[i];
        if(!cc_matches()) { scrub();return &receipt; }
    }
    if(boundary>=STOP_AFTER_SROM)scratch.srom=cc[PRO112_CC_READS];
    if(boundary>=STOP_AFTER_CHIPCONTROL)scratch.chipcontrol=cc[PRO112_CC_WITH_SROM];
    scratch.pi=pi;
    scratch.product=product;
    scratch.vendor=vendor;
    scratch.signature=signature;
    scratch.revision=revision;
    root=vmm_kernel_address_space();
    receipt.port_status=pro112_wlan_rp03_device();
    if((receipt.port_status!=0x10000e && receipt.port_status!=0x11000e) ||
       !timer_reference_ready() || !display_profile_is_pro112_board() ||
       !intel_alias_ram_prepare(&catalog,map) || !unmapped() || !snapshot()) {
        scrub();
        return &receipt;
    }

    for(unsigned i=0;i<64;i++)scratch.pci[i]=config[i];
    armed=true;
    receipt.interrupted=pro112_stop_attach(&ops,&result);
    armed=false;
    receipt.completed_reads=result.reads;
    receipt.refused=result.refused;
    receipt.detail=result.detail;
    receipt.allocated=result.allocated;
    receipt.peak=result.peak;
    receipt.timers=result.timers;
    receipt.callbacks=result.callbacks;
    receipt.timed_out=result.timed_out;
    receipt.unexpected=!retire_aperture() ||
        (stop_at>=STOP_RETURN && !rom_matches()) ||
        (stop_at>=STOP_RESELECT && !cc_matches()) ||
        (stop_at>=STOP_AFTER_PI && scratch.pi!=PI_WORD) ||
        (stop_at>=STOP_AFTER_SROM && scratch.srom!=SROM_CONTROL) ||
        (stop_at>=STOP_AFTER_CHIPCONTROL && scratch.chipcontrol!=CHIPCONTROL_WORD) ||
        (stop_at>=STOP_AFTER_SHADOW_PRODUCT && scratch.product!=R11_PRODUCT) ||
        (stop_at>=STOP_AFTER_SHADOW_VENDOR && scratch.vendor!=R11_VENDOR) ||
        (stop_at>=STOP_BEFORE_R11_MAC &&
         (scratch.signature!=R11_SIGNATURE || scratch.revision!=R11_REVISION)) ||
        result.reads!=register_reads() ||
        result.writes || result.attached || result.queried ||
        result.ring_count || result.map_count || result.active || result.packets ||
        result.attempted || result.mastered || result.published || result.activation ||
        result.up || result.powered || result.pending || result.init_calls || result.reset_calls;
    if(receipt.wrapper_offset && !wrapper_selected())receipt.unexpected=true;
    for(unsigned i=0;i<64;i++) {
        uint32_t expected=config[i];
        if(i==0x80/4 && receipt.simulated_window)expected=receipt.simulated_window;
        if(i==GEN2_WRAP/4 && receipt.wrapper_offset)expected=receipt.simulated_wrapper;
        if(scratch.pci[i]!=expected)receipt.unexpected=true;
    }
    scrub();
    receipt.exit_unmapped=unmapped();
    receipt.exit_stable=snapshot();
    /* A refusal is the observation. No PCI restore write is permitted,
     * including on drift. An interrupted core is never called again. */
    receipt.expected_stop=receipt.entered && receipt.interrupted && !receipt.timed_out &&
        !receipt.unexpected && result.step==2 && !result.error &&
        !receipt.timers && expected_sequence() &&
        receipt.scrubbed && receipt.exit_unmapped && receipt.exit_stable;
    return &receipt;
}

static const struct pro112_stop_receipt *observe(const struct limine_memmap_response *map,
        enum boundary boundary,uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,
        const uint32_t *cc,size_t ncc,uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe_r11(map,boundary,chip,erom,words,count,cc,ncc,pi,product,vendor,0,0);
}

const struct pro112_stop_receipt *pro112_owner_once(const struct limine_memmap_response *map) {
    return observe(map,STOP_FIRST,0,0,NULL,0,NULL,0,0,0,0);
}

const struct pro112_stop_receipt *pro112_chipcommon_once(const struct limine_memmap_response *map,
                                                        uint32_t chip,uint32_t erom) {
    return observe(map,STOP_EROM,chip,erom,NULL,0,NULL,0,0,0,0);
}

const struct pro112_stop_receipt *pro112_erom_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count) {
    return observe(map,STOP_RETURN,chip,erom,words,count,NULL,0,0,0,0);
}

const struct pro112_stop_receipt *pro112_return_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc) {
    return observe(map,STOP_RESELECT,chip,erom,words,count,cc,ncc,0,0,0);
}

const struct pro112_stop_receipt *pro112_pciepi_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi) {
    return observe(map,STOP_AFTER_PI,chip,erom,words,count,cc,ncc,pi,0,0);
}

const struct pro112_stop_receipt *pro112_srom_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi) {
    return observe(map,STOP_AFTER_SROM,chip,erom,words,count,cc,ncc,pi,0,0);
}

const struct pro112_stop_receipt *pro112_chipcontrol_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi) {
    return observe(map,STOP_CHIPCONTROL,chip,erom,words,count,cc,ncc,pi,0,0);
}

const struct pro112_stop_receipt *pro112_after_chipcontrol_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi) {
    return observe(map,STOP_AFTER_CHIPCONTROL,chip,erom,words,count,cc,ncc,pi,0,0);
}

const struct pro112_stop_receipt *pro112_d11_pair_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi) {
    return observe(map,STOP_R11,chip,erom,words,count,cc,ncc,pi,0,0);
}

const struct pro112_stop_receipt *pro112_synthetic_shadow_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD,chip,erom,words,count,cc,ncc,pi,0,0);
}

const struct pro112_stop_receipt *pro112_synthetic_shadow_pair_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi) {
    return observe(map,STOP_AFTER_SYNTHETIC_PAIR,chip,erom,words,count,cc,ncc,pi,0,0);
}

const struct pro112_stop_receipt *pro112_shadow_product_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product) {
    return observe(map,STOP_AFTER_SHADOW_PRODUCT,chip,erom,words,count,cc,ncc,pi,product,0);
}

const struct pro112_stop_receipt *pro112_shadow_vendor_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SHADOW_VENDOR,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word4_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD4,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word5_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD5,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word6_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD6,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word7_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD7,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word8_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD8,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word9_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD9,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word10_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD10,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word11_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD11,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word12_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD12,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word13_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD13,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word14_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD14,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word15_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD15,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word16_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD16,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word17_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD17,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word18_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD18,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word19_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD19,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word20_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD20,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word21_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD21,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word22_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD22,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word23_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD23,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_synthetic_word24_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_AFTER_SYNTHETIC_WORD24,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_before_r11_signature_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor) {
    return observe(map,STOP_BEFORE_R11_SIGNATURE,chip,erom,words,count,cc,ncc,pi,product,vendor);
}

const struct pro112_stop_receipt *pro112_before_r11_mac_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor,uint16_t signature,uint16_t revision) {
    return observe_r11(map,STOP_BEFORE_R11_MAC,chip,erom,words,count,cc,ncc,pi,product,vendor,
                       signature,revision);
}

const struct pro112_stop_receipt *pro112_before_r11_footer_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor,uint16_t signature,uint16_t revision,bool empty_mac) {
    return observe_r11(map,empty_mac?STOP_R11_EMPTY_MAC:STOP_R11_SYNTHETIC_MAC,
                       chip,erom,words,count,cc,ncc,pi,product,vendor,signature,revision);
}

const struct pro112_stop_receipt *pro112_before_selector29_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor,uint16_t signature,uint16_t revision,bool empty_mac) {
    return observe_r11(map,empty_mac?STOP_AFTER_EMPTY_FOOTER:STOP_AFTER_SYNTHETIC_FOOTER,
                       chip,erom,words,count,cc,ncc,pi,product,vendor,signature,revision);
}

const struct pro112_stop_receipt *pro112_before_chipcontrol_write_once(const struct limine_memmap_response *map,
        uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
        uint16_t pi,uint16_t product,uint16_t vendor,uint16_t signature,uint16_t revision,bool empty_mac) {
    return observe_r11(map,empty_mac?STOP_EMPTY_CHIP_WRITE:STOP_SYNTHETIC_CHIP_WRITE,
                       chip,erom,words,count,cc,ncc,pi,product,vendor,signature,revision);
}
