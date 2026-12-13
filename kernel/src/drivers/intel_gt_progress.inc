/* Air scanout only. The display owner paints the *existing* CPU mapping.
 * No console entry, page allocation, mapping change or recovery-time access.
 * Stop before the first CRC sample so the original image stays reproducible.
 * A visible number identifies the phase entered, never its completion. */
#include <srvros/font5x7.h>
enum { PROGRESS_PITCH=1536, PROGRESS_ROWS=32, PROGRESS_COLS=40,
       PROGRESS_WIDTH=24*PROGRESS_COLS, PROGRESS_PAGES=48 };
_Static_assert(PROGRESS_ROWS*PROGRESS_PITCH*4==4096*PROGRESS_PAGES &&
               PROGRESS_WIDTH<=1440,"progress stays inside the inherited image");
static unsigned present_step, present_updates, traffic_part, bank_part;
static char progress_line[PROGRESS_COLS];
static bool page_progress_time(unsigned *tenths);
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
static uint32_t progress_model[PROGRESS_ROWS*PROGRESS_PITCH];
#endif

static bool progress_paint(volatile uint32_t *fb,unsigned step,const char *label,unsigned part)
{
    char line[PROGRESS_COLS]="SrvrOS   00   ";
    unsigned n=14;
    if (!fb || !step || step>99 || !label || !*label) return false;
    for (;*label;label++) {
        unsigned c=(unsigned char)*label;
        if (n==PROGRESS_COLS || c<SRV_FONT_FIRST || c>=SRV_FONT_FIRST+SRV_FONT_COUNT) return false;
        line[n++]=*label;
    }
    line[9]='0'+step/10;
    line[10]='0'+step%10;
    if (part) line[11]='A'+part-1;
    /* Only the changed cells enter the timed bank interval. Always
     * repaint the complete line outside it, including the CRC baseline. */
    bool delta=step==93 || step==94;
    if (delta) {
        /* Timestamp the entry to this step, never paint on a failure path. */
        unsigned t;
        if (n>33 || !page_progress_time(&t)) return false;
        while (n<34) line[n++]=' ';
        line[n++]=t==100 ? '1' : ' ';
        line[n++]='0'+t/10%10;
        line[n++]='.';
        line[n++]='0'+t%10;
        line[n++]='m';
        line[n++]='s';
    }
    unsigned last=0;
    for (unsigned y=0;y<PROGRESS_ROWS;y++) {
        for (unsigned i=0;i<PROGRESS_COLS;i++) {
            if (delta && progress_line[i]==line[i]) continue;
            last=i;
            unsigned glyph=(i<n ? line[i] : ' ')-SRV_FONT_FIRST;
            unsigned mask=y>=2 && y<30 ? srv_font5x7[glyph][(y-2)/4] : 0;
            for (unsigned x=0;x<24;x++) {
                bool ink=(mask & (32u>>(x/4)))!=0;
                fb[y*PROGRESS_PITCH+i*24+x]=ink ? 0xffffff : (i>=8 && i<12 ? 0x00665c : 0x15325a);
            }
        }
    }
    __asm__ volatile("mfence":::"memory");
    if (fb[(PROGRESS_ROWS-1)*PROGRESS_PITCH+24*last+23] !=
        (last>=8 && last<12 ? 0x00665cu : 0x15325au)) return false;
    for (unsigned i=0;i<PROGRESS_COLS;i++) progress_line[i]=line[i];
    return true;
}

static volatile uint32_t *progress_pixels(uint64_t root)
{
    const struct limine_framebuffer *f=&trial_framebuffer;
    if (!root || root!=vmm_current_address_space() || !wake_irq_off() || !context_wp() ||
        trial_mapping_fault || !display_present_handoff_idle() || backing.retained ||
        backing.status!=1 || result.status!=INTEL_CAPTURE_OBSERVED ||
        f->width!=1440 || f->height!=900 || f->pitch!=6144 || f->bpp!=32 ||
        result.fb.physical!=0xb0000000 || backing.offset || !backing.tiled ||
        backing.pte[0]!=0x8c001001 || backing.sample[1].fence[0]!=0x021ff02f00000001ull)
        return NULL;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return progress_model;
#else
    const uint64_t va=(uintptr_t)f->address;
    struct vmm_alias_observation alias;
    if (va<0xffff800000000000ull || (va&4095) ||
        !vmm_diagnostic_kernel_alias(root,va,result.fb.physical,PROGRESS_PAGES,39,&alias,NULL) ||
        alias.pages!=PROGRESS_PAGES || !alias.writable || alias.user) return NULL;
    return f->address;
#endif
}

/* The wake client already holds the boot CPU exclusion and has just
 * revalidated the entire inherited image, including its active fence. */
static bool progress_start(struct wake_adapter *a)
{
    if (present_step || !display_access_held(&a->fw.gt.token) ||
        !progress_paint(progress_pixels(a->fw.gt.a.common.cr3),1,"Checking GPU handoff",0)) return false;
    present_step=1;
    present_updates=1;
    return true;
}

/* No writes during a reset pulse, an uncertain lease or after the CRC
 * baseline. Recheck the live plane and CPU translation at each boundary. */
static bool present_update(unsigned step,const char *label,unsigned part)
{
    if (step==93) {
        if (part!=traffic_part+1 || part>4 || present_step!=(part==1 ? 92u : 93u)) return false;
    } else if (step==94) {
        if (traffic_part!=4 || part!=bank_part+1 || part>3 || present_step!=(part==1 ? 93u : 94u)) return false;
    } else if (part || step<=present_step || (step>94 && bank_part!=3)) return false;
    const uint64_t root=gt_bootstrap_native.root;
    const unsigned commands=gt_bootstrap_native.command_writes;
    if (!present_step || step>99 || !gt_bootstrap_native.full_before ||
        !bootstrap_parent() || !wake_irq_off() || !context_wp() || trial_mapping_fault ||
        vmm_current_address_space()!=root || !display_access_pinned(&gt_bootstrap_native.g->exclusion) ||
        !display_present_handoff_idle() || !gt_bootstrap_native.display_samples ||
        (gt_bootstrap_native.reset.object && (!gt_bootstrap_native.full_after ||
         !gt_bootstrap_native.reset.complete || gt_bootstrap_native.reset.retained ||
         gt_bootstrap_native.reset.registered || !gt_bootstrap_native.post_bound)) ||
        commands>2 || (step>=90 && commands!=(step==99 ? 2u : 1u)) ||
        gt_bootstrap_native.pci_samples!=(commands==0 ? 1u : commands==2 ? 4u : step>=90 ? 3u : 2u) ||
        !bootstrap_guard() || !bootstrap_smi_check(BOOT_SMI_PIPE)) return false;
    volatile uint32_t *pixels=progress_pixels(root);
    if (!pixels) return false;
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!completion_mapping(gt_bootstrap_native.a,PIPE_WRITER_SLOT)) return false;
    volatile const uint32_t *pipe=(volatile const uint32_t *)(WAKE_VA+4096*PIPE_WRITER_SLOT);
    if (pipe[0x180/4]!=0xd8000400 || pipe[0x188/4]!=6144 ||
        (pipe[0x19c/4]&~8u) || pipe[0x1ac/4]) return false;
#endif
    if (!bootstrap_tick() || !bootstrap_smi_check(BOOT_SMI_PIPE) ||
        !progress_paint(pixels,step,label,part) || !bootstrap_smi_check(BOOT_SMI_PIPE) ||
        !bootstrap_tick()) return false;
    if (step==93) traffic_part=part;
    if (step==94) bank_part=part;
    present_step=step;
    ++present_updates;
    return true;
}

static bool present_progress(unsigned step,const char *label)
{
    return present_update(step,label,0);
}
