/* v23, BSP only. The HDMI lease owner updates a dedicated strip of the
 * inherited image, never the muted console. No new mapping, renderer
 * handoff, flush callback or lease release. Do not paint in the reset
 * pulse, on a disputed command, or during fault handling. */
#include <srvros/font5x7.h>
enum { HM_Y=640, HM_ROWS=32, HM_STRIDE=1408, HM_PAGES=44, HM_COLS=75 };
_Static_assert(HM_Y*HM_STRIDE*4%4096==0 && HM_ROWS*HM_STRIDE*4==4096*HM_PAGES &&
               HM_Y+HM_ROWS<=768 && HM_COLS*18<=1366,"HDMI marker bounds");
static unsigned hm_step;
static char hm_previous[HM_COLS];

static volatile uint32_t *hm_pixels(struct vendor_lease *v) {
    if(!display_access_held(&well_token) || !display_access_held(&v->h.gt.token) ||
       !v->bits || v->bits!=39 || !vendor_owned(v,v->h.initial.command))return NULL;
#ifdef TEST_AIR71_VENDOR
    return mock_hdmi_pixels();
#else
    const struct limine_framebuffer *f=&trial_framebuffer;
    const uint64_t va=(uintptr_t)f->address,offset=HM_Y*HM_STRIDE*4;
    struct vmm_alias_observation alias;
    if(well_token.owner!=0x48444d49474554ull || !air71_observed_backing() ||
       result.air71_recipe!=AIR71_EFI_WAKE || result.after.subsystem!=0x011a106b ||
       result.fb.physical!=0xb0000000 || air_boot.framebuffer!=result.fb.physical ||
       air_boot.plane!=0x98000400 || f->width!=1366 || f->height!=768 ||
       f->pitch!=4*HM_STRIDE || f->bpp!=32 || va<0xffff800000000000ull ||
       va>UINT64_MAX-backing.bytes || (va&4095) ||
       !vmm_diagnostic_kernel_alias(v->panel->cr3,va+offset,result.fb.physical+offset,
                                    HM_PAGES,v->bits,&alias,NULL) ||
       alias.pages!=HM_PAGES || !alias.writable || alias.user)return NULL;
    return (volatile uint32_t *)(va+offset);
#endif
}

/* Keep all painting behind the same lease and alias checks. */
static bool hm_draw(struct vendor_lease *v,char *line) {
    /* Keep the phase costs on screen through any later terminal stop.
     * P setup, A first 28 GETs, T tag round trip, B second 28, W wake. */
    for(unsigned n=0;n<hp.points;n++){
        unsigned x=hp.cut[n]-(n?hp.cut[n-1]:0);
        line[41+7*n]="PATBW"[n];
        for(unsigned i=0;i<5;i++,x/=10)line[46+7*n-i]='0'+x%10;
    }
    volatile uint32_t *fb=hm_pixels(v);
    if(!fb)return false;
    /* Repaint changed glyphs only. Commit the phase digits last. */
    if(!vendor_owned(v,v->h.initial.command))return false;
    for(unsigned i=HM_COLS;i--;){
        if(line[i]==hm_previous[i] && i!=2)continue;
        const uint8_t *glyph=srv_font5x7[(unsigned char)line[i]-SRV_FONT_FIRST];
        for(unsigned y=0;y<24;y++){
            unsigned mask=y<21?glyph[y/3]:0;
            for(unsigned x=0;x<18;x++)
                fb[y*HM_STRIDE+i*18+x]=(mask&(32u>>(x/3)))?0xffffffu:0x15325au;
        }
        hm_previous[i]=line[i];
    }
    __asm__ volatile("mfence":::"memory");
    if(fb[23*HM_STRIDE+53]!=0x15325au || !vendor_owned(v,v->h.initial.command))return false;
    return true;
}

enum { H04_COUNT=21 };
static struct {
    unsigned count;
    uint64_t at[H04_COUNT],paint,gate;
} h04;

/* H04A..U show microseconds from the original vendor lease start.
 * The last word is accumulated marker cost, or the observed value
 * when a comparison identifies a different register. */
static bool h04_mark(struct vendor_lease *v,unsigned n,unsigned offset_plus_one,uint32_t value) {
    static const char *const labels[H04_COUNT]={
        "Quiet before","Unmap HDA","Absent HDA",
        "Power read","Power compare","eDP read","eDP compare",
        "VGA read","VGA compare","Audio read","Audio compare",
        "IRQ read","IRQ compare","Power2 read","Power2 compare",
        "Clean pages","Owner","Remap HDA","Quiet after","Deadline","Recovery budget"
    };
    uint64_t start=timer_monotonic_us(),age=start-v->start;
    if(hm_step!=4 || n!=h04.count+1 || n>H04_COUNT || age>=100000 ||
       (n>1 && age<h04.at[n-2]) || v->h.initial.command!=2)return false;
    char line[HM_COLS];
    for(unsigned i=0;i<HM_COLS;i++)line[i]=' ';
    line[0]='H';line[1]='0';line[2]='4';line[3]='A'+n-1;
    for(unsigned i=0;labels[n-1][i];i++){
        if(i>=15)return false;
        line[5+i]=labels[n-1][i];
    }
    for(unsigned i=0,x=age;i<5;i++,x/=10)line[25-i]='0'+x%10;
    line[26]='u';line[27]='s';
    if(offset_plus_one){
        unsigned offset=offset_plus_one-1;
        if(offset>0xfff)return false;
        for(unsigned i=0;i<3;i++)line[29+i]="0123456789ABCDEF"[offset>>(8-4*i)&15];
        for(unsigned i=0;i<8;i++)
            line[33+i]="0123456789ABCDEF"[value>>(28-4*i)&15];
    }else{
        line[30]=n==21?'R':'+';
        for(unsigned i=0,x=n==21?hp.estimate:h04.paint;i<5;i++,x/=10)line[35-i]='0'+x%10;
        line[36]='u';line[37]='s';
    }
    if(!hm_draw(v,line))return false;
    uint64_t end=timer_monotonic_us();
    if(end<start || end-v->start>=100000)return false;
    h04.at[h04.count++]=age;
    h04.paint+=end-start;
    return true;
}

bool air71_hdmi_marker(struct vendor_lease *v,unsigned step,uint32_t a,uint32_t b) {
    static const char *const labels[]={"","DMA inhibit","Codec checks","Wake clear",
#ifdef SRVROS_AIR71_WPULSE
        "Route check","Well pulse",
#else
        "Well check","Reset pulse",
#endif
        "Link status","Reply slot","Vendor GET",
        "Snapshot A","Snapshot B","Final GET","DMA restore","Verified"};
    if(!step || step!=hm_step+1 || step>=sizeof labels/sizeof labels[0] ||
       v->h.initial.command!=((step==1 || step==13)?6u:2u))return false;
    if(step==5 && (h04.count!=H04_COUNT || !h04.gate || h04.gate>=45000))return false;
    char line[HM_COLS];
    for(unsigned i=0;i<HM_COLS;i++)line[i]=' ';
    line[0]='H';line[1]='0'+step/10;line[2]='0'+step%10;
    for(unsigned i=0;labels[step][i];i++){
        if(i>=16)return false;
        line[5+i]=labels[step][i];
    }
    for(unsigned i=0;i<8;i++){
        line[22+i]="0123456789ABCDEF"[a>>(28-4*i)&15];
        line[32+i]="0123456789ABCDEF"[b>>(28-4*i)&15];
    }
    if(!hm_draw(v,line))return false;
    hm_step=step;
    return true;
}
