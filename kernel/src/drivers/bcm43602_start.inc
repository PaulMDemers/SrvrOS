/* Private, single-shot startup check. BAR2 offsets are device addresses.
 * Only the reset vector page and the verified 960 KiB of TCM are mapped.
 * No host buffers, doorbells, interrupt handlers or ring writes. */
#include <srvros/initramfs.h>
#include <srvros/sha256.h>
enum { RAM_BASE=0x180000, RAM_END=0x270000, LAST=RAM_END-4, FW_BYTES=635449,
       MEM_WRAP=0x18104000, D11_WRAP=0x18101000, BANK_PDA=0x4c/4 };

static const uint8_t *station_image(void) {
    static const uint8_t expected[32]={
        0xbf,0x4c,0xfc,0x23,0xee,0x95,0x2a,0x3d,0x82,0xef,0x33,0xa0,0xf5,0xf8,0x78,0x53,
        0x20,0x1c,0x98,0xf1,0xbe,0xd0,0x34,0x87,0x6a,0x91,0x0f,0x35,0x4f,0x37,0x86,0x2d
    };
    const struct initramfs_file *f=initramfs_find("/firmware/brcmfmac43602-pcie.bin");
    if(!f || !f->data || f->size!=FW_BYTES || f->size>LAST-RAM_BASE) return NULL;
    uint8_t hash[32];
    sha256_digest(f->data,f->size,hash);
    for(unsigned i=0;i<32;i++) if(hash[i]!=expected[i]) return NULL;
    return f->data;
}

#ifndef BCM43602_HOST_TEST
static const uint64_t tcm=0xffffc001fb000000ull;
static uint32_t tcm_read(uint32_t offset) {
    return *(volatile const uint32_t *)(uintptr_t)(tcm+offset);
}
static void tcm_write(uint32_t offset,uint32_t value) {
    *(volatile uint32_t *)(uintptr_t)(tcm+offset)=value;
}
#else
static const uint64_t tcm=0x1000000;
static uint32_t tcm_read(uint32_t offset);
static void tcm_write(uint32_t offset,uint32_t value);
#endif

static uint32_t page_offset(unsigned index) {
    return index?RAM_BASE+(index-1)*4096:0;
}

static bool ram_address(uint32_t addr,unsigned size) {
    return !(addr&3) && addr>=RAM_BASE && addr<=LAST-size;
}

#include "bcm43602_rings.inc"

static bool startup_reply(struct bcm_v5_header *header) {
    uint32_t ptr=0,flags=0,rings=0,htod=0,dtoh=0;
    unsigned polls=0;
    while(polls<100 && !ptr) {
        if(!timer_delay_us(50000)) break;
        polls++;
        ptr=tcm_read(LAST);
    }
    bool stable=false;
    if(ram_address(ptr,76)) {
        flags=tcm_read(ptr);
        htod=tcm_read(ptr+40);
        dtoh=tcm_read(ptr+44);
        rings=tcm_read(ptr+48);
        stable=timer_delay_us(1000) && tcm_read(LAST)==ptr && tcm_read(ptr)==flags &&
            tcm_read(ptr+40)==htod && tcm_read(ptr+44)==dtoh && tcm_read(ptr+48)==rings;
    }
    console_printf("bcm43602-fw: polls=%u shared=%x flags=%x htod=%x dtoh=%x rings=%x stable=%u\n",
        (uint64_t)polls,(uint64_t)ptr,(uint64_t)flags,(uint64_t)htod,(uint64_t)dtoh,
        (uint64_t)rings,(uint64_t)stable);
    *header=(struct bcm_v5_header){ptr,flags,htod,dtoh,rings};
    return stable && (flags&255)>=5 && (flags&255)<=7 && ram_address(rings,52) &&
        ram_address(htod,4) && ram_address(dtoh,4) && htod!=dtoh && rings!=ptr;
}

static bool hold_core(const struct pci_device *d,uint32_t wrap,uint32_t bits) {
    if(!select_page(d,wrap)) return false;
    uint32_t reset=read_word(RESET_WORD);
    if(reset>1 || read_word(STATUS_WORD)) return false;
    if(!reset) {
        if(!control(bits|CLOCK|FORCE_CLOCK)) return false;
        wrapper_write(RESET_WORD,1);
        if(!timer_delay_us(20)) return false;
    }
    return read_word(RESET_WORD)==1 && !read_word(STATUS_WORD) &&
           control(bits|CLOCK|FORCE_CLOCK);
}

static bool release_core(uint32_t bits) {
    if(read_word(RESET_WORD)!=1 || read_word(STATUS_WORD) || !control(bits|CLOCK|FORCE_CLOCK))
        return false;
    wrapper_write(RESET_WORD,0);
    return timer_delay_us(50) && read_word(RESET_WORD)==0 && !read_word(STATUS_WORD) &&
           control(bits|CLOCK);
}

static bool prepare_banks(const struct pci_device *d) {
    if(!select_page(d,0x18002000) || read_word(0x40/4)!=0) return false;
    bool ok=true;
    for(unsigned i=5;i<=7;i+=2) {
        bank_select(i);
        if(read_word(0x40/4)!=i || read_word(0x44/4)!=0x108c0b) { ok=false; break; }
        wrapper_write(BANK_PDA,0);
        if(read_word(BANK_PDA)!=0) { ok=false; break; }
    }
    bank_select(0);
    return read_word(0x40/4)==0 && ok;
}

static uint32_t image_word(const uint8_t *data,unsigned pos) {
    uint32_t value=0;
    for(unsigned i=0;i<4 && pos+i<FW_BYTES;i++) value|=(uint32_t)data[pos+i]<<(8*i);
    return value;
}

/* The desktop logger starts later. Make the last attempted operation
 * visible on the panel even during a quiet boot. */
static void firmware_marker(bool pause,const char *message) {
#ifndef BCM43602_HOST_TEST
    bool muted=console_framebuffer_muted();
    console_set_framebuffer_muted(false);
    console_write(message);
    console_sync();
    console_set_framebuffer_muted(muted);
    if(pause) for(unsigned i=0;i<15;i++) if(!timer_delay_us(50000)) break;
#else
    (void)pause;(void)message;
#endif
}

static bool upload(const uint8_t *data) {
    firmware_marker(true,"WIFI 06  Writing station image to halted card\n");
    for(unsigned pos=0;pos<FW_BYTES;pos+=4)
        tcm_write(RAM_BASE+pos,image_word(data,pos));
    firmware_marker(true,"WIFI 07  Clearing final word and reading image back\n");
    tcm_write(LAST,0);
    for(unsigned pos=0;pos<FW_BYTES;pos+=4)
        if(tcm_read(RAM_BASE+pos)!=image_word(data,pos)) return false;
    return tcm_read(LAST)==0;
}

/* The caller has measured the halted CPU. Keep it halted through the
 * download, then reset and release it with the image's initial vector.
 * Always attempt containment on partial starts. Device RAM is volatile. */
static bool transfer_once(const struct pci_device *d,const uint8_t *data,enum bcm43602_mode mode) {
    struct control_trial control={0};
    bool copy=mode==BCM43602_COPY;
    bool exchange=true;
    struct bcm_v5_header header={0};
    const unsigned pages=1+(RAM_END-RAM_BASE)/4096;
    uint64_t root=vmm_kernel_address_space(),phys=0;
    /* Copy diagnostics cannot access the reset-vector page. */
    const unsigned first=copy?1:0;
    unsigned mapped=first,phase=0;
    firmware_marker(true,copy?"WIFI 03  Mapping card RAM only\n":"WIFI 03  Mapping card RAM and vector page\n");
    bool ready=false,clean=true,stopped=true,radio=true;
    for(;mapped<pages;mapped++) {
        uint32_t offset=page_offset(mapped);
        if(vmm_virt_to_phys_in_space(root,tcm+offset,&phys) ||
           !vmm_map_page_in_space(root,tcm+offset,BAR2+offset,
                 VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITABLE)) goto out;
    }
    phase=1;
    if(!select_page(d,CR4_WRAP) || read_word(IOCTL_WORD)!=(HALT|CLOCK) ||
       read_word(RESET_WORD)!=0 || read_word(STATUS_WORD) ||
       pci_read_config16(d,COMMAND)!=(MEMORY|0x400)) goto out;
    phase=2;
    firmware_marker(true,"WIFI 04  Holding wireless MAC in reset\n");
    if(!hold_core(d,D11_WRAP,0xc)) goto out;
    firmware_marker(true,"WIFI 05  Preparing banks 5 and 7\n");
    if(!prepare_banks(d)) goto out;
    phase=3;
    if(!upload(data)) goto out;
    if(copy) { ready=true; goto out; }
    firmware_marker(true,"WIFI 08  Image verified, resetting internal memory\n");
    phase=4;
    if(!hold_core(d,MEM_WRAP,0) || !release_core(0)) goto out;
    firmware_marker(true,"WIFI 09  Installing wireless reset vector\n");
    phase=5;
    tcm_write(0,image_word(data,0));
    if(tcm_read(LAST)!=0 || !hold_core(d,CR4_WRAP,HALT) ||
       pci_read_config16(d,COMMAND)!=(MEMORY|0x400)) goto out;
    firmware_marker(true,"WIFI 10  Releasing wireless CPU\n");
    phase=6;
    if(!release_core(0)) goto out;
    firmware_marker(false,"WIFI 11  Waiting for shared header\n");
    phase=7;
    ready=startup_reply(&header);
    if(ready && (mode==BCM43602_RINGS || mode==BCM43602_CONTROL)) {
        firmware_marker(false,"WIFI 11A  Inspecting v5 queues and shutdown mailbox\n");
        if(mode==BCM43602_CONTROL) firmware_marker(false,"WIFI 11B  Testing fenced control descriptors\n");
        exchange=v5_exchange(d,header,mode==BCM43602_CONTROL?&control:NULL);
    }
out:
    if(copy) firmware_marker(true,ready?"WIFI 08  Image verified, resetting card cores\n":
                           "WIFI 08  Transfer incomplete, cleaning up\n");
    else if(!exchange) firmware_marker(false,"WIFI 12  Messaging incomplete, stopping cores\n");
    else firmware_marker(false,ready?"WIFI 12  Header verified, stopping cores\n":
                                     "WIFI 12  Startup incomplete, cleaning up\n");
    if(phase>=2) {
        stopped=hold_core(d,CR4_WRAP,HALT);
        radio=hold_core(d,D11_WRAP,0xc);
        if(phase>=4 && !hold_core(d,MEM_WRAP,0)) clean=false;
        /* No BAR2 accesses after asserting reset. The volatile image
         * and vector are replaced before any subsequent launch. */
    }
    while(mapped>first) {
        uint32_t offset=page_offset(--mapped);
        if(!vmm_unmap_page_in_space(root,tcm+offset,&phys) || phys!=BAR2+offset) clean=false;
    }
    if(mode==BCM43602_CONTROL) clean=control_release(d,&control,ready && exchange && stopped && radio && clean);
    console_printf(copy?"bcm43602-copy: phase=%u verified=%u stopped=%u radio_reset=%u clean=%u\n":
                   "bcm43602-fw: phase=%u ready=%u stopped=%u radio_reset=%u clean=%u\n",
        (uint64_t)phase,(uint64_t)ready,(uint64_t)stopped,(uint64_t)radio,(uint64_t)clean);
    return ready && exchange && stopped && radio && clean;
}
