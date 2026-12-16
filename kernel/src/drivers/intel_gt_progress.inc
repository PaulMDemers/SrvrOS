/* Air scanout only. The display owner paints the *existing* CPU mapping.
 * No console entry, page allocation, mapping change or recovery-time access.
 * Freeze the line from the first CRC sample through verified rollback.
 * A visible number identifies the phase entered, never its completion. */
#include <srvros/font5x7.h>
#if defined(AIR71_PANEL_CHECK) || defined(SRVROS_AIR71_SCANOUT)
enum { PROGRESS_PITCH=1408, PROGRESS_X=1366, PROGRESS_Y=768, PROGRESS_PAGES=44 };
#define PROGRESS_FENCE 0x021ff02b00000001ull
#define PROGRESS_PLANE 0x98000400u
#else
enum { PROGRESS_PITCH=1536, PROGRESS_X=1440, PROGRESS_Y=900, PROGRESS_PAGES=48 };
#define PROGRESS_FENCE 0x021ff02f00000001ull
#define PROGRESS_PLANE 0xd8000400u
#endif
enum { PROGRESS_ROWS=32, PROGRESS_COLS=40, PROGRESS_WIDTH=24*PROGRESS_COLS };
_Static_assert(PROGRESS_ROWS*PROGRESS_PITCH*4==4096*PROGRESS_PAGES &&
               PROGRESS_WIDTH<=(unsigned)PROGRESS_X,"progress stays inside the inherited image");
static unsigned present_step, present_updates, traffic_part, bank_part;
#ifdef SRVROS_AIR71_SCANOUT
/* Annotations within one numbered update, before the CRC baseline. */
static unsigned memory_part;
#endif
static char progress_line[PROGRESS_COLS];
#ifdef AIR71_PANEL_CHECK
/* No timed bank phase in the pre-reset test. */
static bool page_progress_time(unsigned *tenths) { (void)tenths; return false; }
#else
static bool page_progress_time(unsigned *tenths);
#endif
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
static uint32_t progress_model[PROGRESS_ROWS*PROGRESS_PITCH];
#ifdef SRVROS_AIR71_SCANOUT
static unsigned bank_paint_words, bank_cell_words, bank_paints;
#endif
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
     * repaint the complete line outside it, except for memory and return annotations. */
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
#ifdef SRVROS_AIR71_SCANOUT
    if ((step==72 && part) || (step==99 && part>=5)) delta=true;
#endif
#ifdef SRVROS_AIR71_SCANOUT
    /* Step 92 painted the entire line. The same CPU owns it through
     * both sweeps, with fixed cell backgrounds. Only ink transitions
     * need framebuffer stores inside the 10 ms interval. */
    const bool timed=step==93 || step==94;
    unsigned touched=0;
    uint32_t expected=0;
#endif
    unsigned last=0;
    for (unsigned y=0;y<PROGRESS_ROWS;y++) {
        for (unsigned i=0;i<PROGRESS_COLS;i++) {
            if (delta && progress_line[i]==line[i]) continue;
            last=i;
            unsigned glyph=(i<n ? line[i] : ' ')-SRV_FONT_FIRST;
            unsigned mask=y>=2 && y<30 ? srv_font5x7[glyph][(y-2)/4] : 0;
#ifdef SRVROS_AIR71_SCANOUT
            if (timed) {
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
                bank_cell_words+=24;
#endif
                if (y<2 || y>=30) continue;
                unsigned old=progress_line[i] ? (unsigned char)progress_line[i] : ' ';
                if (old<SRV_FONT_FIRST || old>=SRV_FONT_FIRST+SRV_FONT_COUNT) return false;
                unsigned changed=mask^srv_font5x7[old-SRV_FONT_FIRST][(y-2)/4];
                if (!changed) continue;
                for (unsigned x=4;x<24;x+=4) {
                    unsigned bit=32u>>(x/4);
                    if (!(changed&bit)) continue;
                    expected=mask&bit ? 0xffffff : (i>=8 && i<12 ? 0x00665c : 0x15325a);
                    touched=y*PROGRESS_PITCH+i*24+x+3;
                    for (unsigned j=0;j<4;j++) fb[touched-3+j]=expected;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
                    bank_paint_words+=4;
#endif
                }
                continue;
            }
#endif
            for (unsigned x=0;x<24;x++) {
                bool ink=(mask & (32u>>(x/4)))!=0;
                fb[y*PROGRESS_PITCH+i*24+x]=ink ? 0xffffff : (i>=8 && i<12 ? 0x00665c : 0x15325a);
            }
        }
    }
    __asm__ volatile("mfence":::"memory");
    if (fb[(PROGRESS_ROWS-1)*PROGRESS_PITCH+24*last+23] !=
        (last>=8 && last<12 ? 0x00665cu : 0x15325au)) return false;
#ifdef SRVROS_AIR71_SCANOUT
    if (timed && (!touched || fb[touched]!=expected)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (timed) {
        /* Compare every pixel with a full redraw, including erased text. */
        for (unsigned y=0;y<PROGRESS_ROWS;y++) for (unsigned x=0;x<PROGRESS_WIDTH;x++) {
            unsigned cell=x/24;
            unsigned glyph=line[cell]-SRV_FONT_FIRST;
            unsigned row=y>=2 && y<30 ? srv_font5x7[glyph][(y-2)/4] : 0;
            unsigned bg=cell>=8 && cell<12 ? 0x00665c : 0x15325a;
            if (fb[y*PROGRESS_PITCH+x]!=((row&(32u>>(x%24/4))) ? 0xffffffu : bg)) return false;
        }
        ++bank_paints;
    }
#endif
#endif
    for (unsigned i=0;i<PROGRESS_COLS;i++) progress_line[i]=line[i];
    return true;
}

static volatile uint32_t *progress_pixels(uint64_t root)
{
    const struct limine_framebuffer *f=&trial_framebuffer;
#ifdef AIR71_PANEL_CHECK
    if (result.after.subsystem!=0x011a106b || result.air71_recipe!=AIR71_EFI_RING ||
        backing.count!=1056 || result.sample[1].pipe[0][2]!=PROGRESS_PLANE ||
        result.sample[1].pipe[0][3]!=4*PROGRESS_PITCH) return NULL;
#endif
    if (!root || root!=vmm_current_address_space() || !wake_irq_off() || !context_wp() ||
        trial_mapping_fault || !display_present_handoff_idle() || backing.retained ||
        backing.status!=1 || result.status!=INTEL_CAPTURE_OBSERVED ||
        f->width!=PROGRESS_X || f->height!=PROGRESS_Y || f->pitch!=4*PROGRESS_PITCH || f->bpp!=32 ||
        result.fb.physical!=0xb0000000 || backing.offset || !backing.tiled ||
        backing.pte[0]!=0x8c001001 || backing.sample[1].fence[0]!=PROGRESS_FENCE)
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

/* No writes during a reset pulse, an uncertain lease or between the
 * original and returned CRC measurements. Recheck the live plane and CPU translation at each boundary. */
static bool present_paint_checked(unsigned step,const char *label,unsigned part)
{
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
    if (pipe[0x180/4]!=PROGRESS_PLANE || pipe[0x188/4]!=4*PROGRESS_PITCH ||
        (pipe[0x19c/4]&~8u) || pipe[0x1ac/4]) return false;
#endif
    if (!bootstrap_tick() || !bootstrap_smi_check(BOOT_SMI_PIPE) ||
        !progress_paint(pixels,step,label,part) || !bootstrap_smi_check(BOOT_SMI_PIPE) ||
        !bootstrap_tick()) return false;
    return true;
}

static bool present_update(unsigned step,const char *label,unsigned part)
{
#ifdef SRVROS_AIR71_SCANOUT
    if (step==72 && part) {
        if (present_step!=72 || part!=memory_part+1 || part>12) return false;
    } else if (step>72 && memory_part!=12) return false;
    else
#endif
    if (step==93) {
        if (part!=traffic_part+1 || part>4 || present_step!=(part==1 ? 92u : 93u)) return false;
    } else if (step==94) {
        if (traffic_part!=4 || part!=bank_part+1 || part>3 || present_step!=(part==1 ? 93u : 94u)) return false;
    } else if (part || step<=present_step || (step>94 && bank_part!=3)) return false;
    if (!present_paint_checked(step,label,part)) return false;
#ifdef SRVROS_AIR71_SCANOUT
    if (step==72 && part) {
        memory_part=part;
        return true;
    }
#endif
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
