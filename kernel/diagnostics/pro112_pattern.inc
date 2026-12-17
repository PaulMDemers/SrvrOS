/* Only private reserved RAM. No scanout aperture access.
 * The boot caller serializes initialization and joins the periodic reader
 * before exit. Scan with the caller's IRQ state, outside the PMM guard. */
#include <srvros/vmm.h>
enum { PATTERN_WORDS=DISPLAY_FRAMES*(PMM_FRAME_SIZE/8) };
_Static_assert(PATTERN_WORDS*8==FRAME112_COUNT*11776*1800,"full pitched Retina span");
static bool pattern_written, shadow_mode;

#ifdef SRVROS_PRO112_MOTION
#include "pro112_motion.h"
_Static_assert(PATTERN_WORDS==2*M112_WORDS,"two packed X-tiled surfaces");
static unsigned motion_draws112;
#ifdef SRVROS_PRO112_PRESENT
#include "pro112_queue.h"
_Static_assert((unsigned)Q112_OUT==M112_N && B112_WORDS==2*M112_WORDS,"broker layout");
#endif
#ifdef SRVROS_PRO112_COMPOSITE
#include "pro112_composite.h"
_Static_assert((unsigned)C112_FRAMES==M112_N,"scene length");
#endif
static uint64_t pattern_word(unsigned i) {
#ifdef SRVROS_PRO112_LIVE
    (void)i;
    return 0;
#else
    unsigned slot=i/M112_WORDS;
    i%=M112_WORDS;
#ifdef SRVROS_PRO112_PRESENT
    unsigned n=motion_draws112<=slot ? slot : motion_draws112-1-((motion_draws112-1-slot)&1);
    unsigned ref=queue112->id[q112_source(n)][i/512];
    return ref && ref<=Q112_LIMIT ? queue112->tile[ref-1][i%512] : 0;
#else
    unsigned tile=i/512,x=(tile%23)*128+(i%64)*2,y=(tile/23)*8+(i/64)%8;
#ifdef SRVROS_PRO112_COMPOSITE
    return x<2880 ? c112_pixels[slot][y/2][x/2]*0x100000001ull : 0;
#else
    unsigned n=motion_draws112<=slot ? M112_N : motion_draws112-1-((motion_draws112-1-slot)&1);
    return m112_pixel(x,y,n)*0x100000001ull;
#endif
#endif
#endif
}
#elif defined(SRVROS_PRO112_FLIP)
#include "pro112_card.h"
#define pattern_word card_word112
#else
static uint64_t pattern_word(unsigned index) {
    /* An odd multiplier gives distinct 64-bit words at distinct offsets. */
    return 0xd1b54a32d192ed03ull ^ (0x9e3779b97f4a7c15ull*(index+1));
}

#endif
static bool pattern_mapping(uint64_t base) {
    uint64_t flags=irq_save();
    bool ok=desktop_ticket.base==base && display_intact() && hhdm &&
        hhdm<=UINT64_MAX-base-PATTERN_WORDS*8;
    uint64_t root=vmm_kernel_address_space();
    for (unsigned i=0;ok && i<DISPLAY_FRAMES;i+=4096) {
        uint64_t pa=base+(uint64_t)i*PMM_FRAME_SIZE;
        unsigned count=DISPLAY_FRAMES-i>4096 ? 4096 : DISPLAY_FRAMES-i;
        struct vmm_alias_observation obs={0};
        /* This Pro's CPUID reports 39 physical bits. Require matching
         * writable supervisor RAM translations, PAT index zero throughout. */
        ok=vmm_kernel_dma_alias(root,hhdm+pa,pa,count,39,&obs) && !obs.pat_index;
    }
    irq_restore(flags);
    return ok;
}
static unsigned pattern_compare(const volatile uint64_t *data,bool zero) {
    unsigned i=0;
    for (;i<PATTERN_WORDS;i++) if (data[i]!=(zero ? 0 : pattern_word(i))) break;
    return i;
}
static void pattern_start(uint64_t base) {
    shadow_mode=false;
#ifdef SRVROS_PRO112_MOTION
    motion_draws112=0;
#endif
    pattern_written=pattern_mapping(base);
#ifdef SRVROS_PRO112_COMPOSITE
    pattern_written=pattern_written && c112_init();
#endif
    unsigned checked=0;
    if (pattern_written) {
        volatile uint64_t *data=pmm_phys_to_virt(base);
        for (unsigned i=0;i<PATTERN_WORDS;i++) data[i]=pattern_word(i);
        checked=pattern_compare(data,false);
    }
    if (checked!=PATTERN_WORDS) failed_sample=true;
    console_printf("pro112-pattern: phase=fill base=%x mapped=%u checked=%u gpu_writes=0\n",
        base,(uint64_t)pattern_written,(uint64_t)checked);
}
/* Transfer only the visible columns to the private CPU presenter. */
void *pro112_shadow_memory(void) {
    uint64_t base=desktop_ticket.base;
    if (FRAME112_COUNT!=1 || !pattern_written || failed_sample || !base || !pattern_mapping(base)) return NULL;
    shadow_mode=true;
    return pmm_phys_to_virt(base);
}
static unsigned check_padding(const volatile uint64_t *data) {
    unsigned checked=0;
    for (unsigned y=0;y<1800;y++) {
        for (unsigned x=1440;x<1472;x++) {
            unsigned i=y*1472+x;
            if (data[i]!=pattern_word(i)) return checked;
            checked++;
        }
    }
    return checked;
}
static bool pattern_check(uint64_t base,const char *phase,uint64_t sample) {
    bool mapped=pattern_written && pattern_mapping(base);
    if (shadow_mode) {
        unsigned padding=mapped ? check_padding(pmm_phys_to_virt(base)) : 0;
        console_printf("pro112-padding: phase=%s sample=%u checked=%u\n",phase,sample,(uint64_t)padding);
        return padding==1800*32;
    }
    unsigned checked=mapped ? pattern_compare(pmm_phys_to_virt(base),false) : 0;
    console_printf("pro112-pattern: phase=%s base=%x sample=%u mapped=%u checked=%u\n",
        phase,base,sample,(uint64_t)mapped,(uint64_t)checked);
    return checked==PATTERN_WORDS;
}
static bool pattern_finish(uint64_t base) {
    if (!pattern_written) return true; /* No bytes touched if admission failed. */
    if (!pattern_check(base,"exit",samples)) failed_sample=true;
    if (!pattern_mapping(base)) return false;
    volatile uint64_t *data=pmm_phys_to_virt(base);
    for (unsigned i=0;i<PATTERN_WORDS;i++) data[i]=0;
    unsigned checked=pattern_compare(data,true);
    console_printf("pro112-pattern: phase=clear base=%x checked=%u\n",base,(uint64_t)checked);
    if (checked!=PATTERN_WORDS) return false;
    pattern_written=false;
    return true;
}
