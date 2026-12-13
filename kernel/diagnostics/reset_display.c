/* Linked only into the Q35 cold-entry image. The board and driver execute
 * in one ROM, on the BSP, without calling a boot manager or an option ROM.
 * No RAM record, signature or EFI protocol can enter this path. */
#include <srvros/display_access.h>

enum { GPU=0x10, FRAME=0xe0000000u, REG=0xe1000000u };
static void report(unsigned char value)
{
    __asm__ volatile("outb %0,$0xe9"::"a"(value):"memory");
}

static uint32_t config(unsigned fn,unsigned offset)
{
    uint32_t v;
    __asm__ volatile("outl %%eax,%%dx"::"a"(0x80000000u|(fn<<8)|offset),"d"(0xcf8):"memory");
    __asm__ volatile("inl %%dx,%%eax":"=a"(v):"d"(0xcfc):"memory");
    return v;
}

static bool serial(void)
{
    uint64_t flags,root;
    __asm__ volatile("pushfq; popq %0; mov %%cr3,%1":"=r"(flags),"=r"(root)::"memory");
    return !(flags&512) && root==0x1000;
}

/* Only the test machine's five functions are allowed. No bridge, inbound
 * master, second display, inherited BAR assignment or optional ROM decode. */
static bool inventory(uint32_t host,uint32_t gpu,unsigned count)
{
    if (!serial() || host!=0x29c08086 || gpu!=0x11111234 || count!=5) return false;
    for (unsigned i=0;i<256;i++) {
        uint32_t expected;
        switch(i) {
        case 0: expected=host; break;
        case GPU: expected=gpu; break;
        case 0xf8: expected=0x29188086; break;
        case 0xfa: expected=0x29228086; break;
        case 0xfb: expected=0x29308086; break;
        default: expected=UINT32_MAX;
        }
        if (config(i,0)!=expected || (expected!=UINT32_MAX &&
            ((config(i,4)&7) || (config(i,12)&0x7f0000)))) return false;
    }
    return config(GPU,16)==8 && !config(GPU,20) && !config(GPU,24) &&
        !config(GPU,28) && !config(GPU,32) && !config(GPU,36) && !config(GPU,48);
}

static bool held(const struct display_access_token *owner)
{
    return serial() && display_access_pinned(owner) && !display_access_allowed() &&
        config(GPU,0)==0x11111234 && !(config(GPU,48)&1);
}

static bool bar(const struct display_access_token *owner,unsigned off,uint32_t base)
{
    if (!held(owner) || (config(GPU,4)&7) || (config(GPU,off)&~15u)) return false;
    __asm__ volatile("outl %%eax,%%dx"::"a"(0x80001000u|off),"d"(0xcf8):"memory");
    __asm__ volatile("outl %%eax,%%dx"::"a"(base),"d"(0xcfc):"memory");
    return config(GPU,off)==(base|(off==16?8:0));
}

/* Driver consumes the existing pin without opening a client-entry window.
 * Program only memory decode. Never enable bus mastering on this path. */
static bool first_frame(const struct display_access_token *owner)
{
    if (!held(owner) || config(GPU,16)!=(FRAME|8) || config(GPU,24)!=REG ||
        (config(GPU,4)&7) || display_access_enter()) return false;
    __asm__ volatile("outl %%eax,%%dx"::"a"(0x80001004u),"d"(0xcf8):"memory");
    __asm__ volatile("outw %%ax,%%dx"::"a"(2),"d"(0xcfc):"memory");
    if (!held(owner) || (config(GPU,4)&7)!=2) return false;
    volatile uint16_t *vbe=(volatile uint16_t *)(uintptr_t)(REG+0x500);
    volatile uint32_t *fb=(volatile uint32_t *)(uintptr_t)FRAME;
    if ((vbe[0]&0xfff0)!=0xb0c0 || vbe[4]&1) return false;
    vbe[1]=640;
    vbe[2]=480;
    vbe[3]=32;
    vbe[4]=0x41;
    if (vbe[1]!=640 || vbe[2]!=480 || vbe[3]!=32 || !(vbe[4]&1)) return false;
    for (unsigned y=0;y<480;y++)
        for (unsigned x=0;x<640;x++)
            fb[640*y+x]=(x<320?0x135698:0xd48125)^(y<240?0:0xffffff);
    __asm__ volatile("mfence":::"memory");
    /* Cold VGA starts blank. Select color registers, reset the attribute
     * index flip-flop and enable scanout only after filling the frame. */
    volatile uint8_t *vga=(volatile uint8_t *)(uintptr_t)(REG+0x400);
    vga[2]=1;
    (void)vga[0x1a];
    vga[0]=0x20;
    return fb[0]==0x135698 && fb[640*480-1]==(0xd48125^0xffffff) &&
        held(owner) && (config(GPU,4)&7)==2;
}

void srvr_reset_display(uint32_t host,uint32_t gpu,unsigned count)
{
    struct display_access_token lease;
    if (!inventory(host,gpu,count)) {report('I');return;}
    if (!display_access_acquire(0x5245534554ull,&lease) || !display_access_pin(&lease) ||
        !inventory(host,gpu,count)) {report('L');return;}
    report('K');
    if (!bar(&lease,16,FRAME) || !bar(&lease,24,REG)) {report('B');return;}
    report('A');
    if (!first_frame(&lease)) {report('F');return;}
    report('V');
}
