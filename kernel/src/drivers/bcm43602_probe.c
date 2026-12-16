#include "bcm43602_probe.h"
#include <srvros/console.h>
#include <srvros/laptop_probe.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>

/* MacBookPro12,1 03:00.0. BAR0 is a window onto the internal bus.
 * No addresses from the enumeration ROM are used as host addresses. */
enum { COMMAND=4, MEMORY=2, MASTER=4, WINDOW=0x80, CHIPCOMMON=0x18000000,
       BAR0=0xc1400000u, BAR2=0xc1000000u, MAX_WORDS=512 };
#ifndef BCM43602_HOST_TEST
static const uint64_t aperture=0xffffc001fa000000ull;
static uint32_t read_word(unsigned index) {
    return ((volatile const uint32_t *)(uintptr_t)aperture)[index];
}
static void wrapper_write(unsigned index,uint32_t value) {
    ((volatile uint32_t *)(uintptr_t)aperture)[index]=value;
}
static void bank_select(uint32_t index) {
    *(volatile uint32_t *)(uintptr_t)(aperture+0x40)=index;
}
#else
static void wrapper_write(unsigned index,uint32_t value);
static void bank_select(uint32_t index);
static uint64_t aperture;
static uint32_t read_word(unsigned index);
#endif

static const struct pci_device *endpoint(void) {
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        if(d->bus==3 && !d->device && !d->function && d->vendor_id==0x14e4 &&
           d->device_id==0x43ba && d->revision==1 && d->class_code==2 &&
           d->subclass==0x80 && !d->prog_if && !d->header_type) return d;
    }
    return NULL;
}

static bool matches(const struct pci_device *d) {
    if(pci_read_config32(d,0)!=0x43ba14e4 || pci_read_config32(d,8)!=0x02800001 ||
       pci_read_config32(d,0x2c)!=0x0133106b || pci_read_config8(d,0xe)!=0 ||
       pci_read_config8(d,0x34)!=0x48 || pci_read_config8(d,0x48)!=1 ||
       pci_read_config8(d,0xac)!=0x10 || (pci_read_config16(d,0x4c)&3)) return false;
    const uint32_t bars[]={BAR0|4,0,BAR2|4,0};
    for(unsigned i=0;i<4;i++)
        if(d->bar[i]!=bars[i] || pci_read_config32(d,0x10+4*i)!=bars[i]) return false;
    return true;
}

static bool drained(const struct pci_device *d) {
    for(unsigned i=0;i<1000;i++) {
        uint16_t status=pci_read_config16(d,0xb6);
        if(status==UINT16_MAX) return false;
        if(!(status&0x20)) return true;
        if(!timer_delay_us(10)) break;
    }
    return false;
}

static bool select_page(const struct pci_device *d,uint32_t address) {
    pci_write_config32(d,WINDOW,address);
    return pci_read_config32(d,WINDOW)==address;
}

/* The two explicit size descriptors in the captured CR4 port 1 map
 * bound the candidate memory, independently of the 4 MiB PCI BAR. */
static bool layout_matches(uint32_t chip,uint32_t erom,const uint32_t *words,unsigned count) {
    static const uint32_t cr4[]={
        0x4bf83e01,0x07084411,0x203,0x18002005,0x18006015,0x135,0xa0000,
        0x180135,0x80000,0x200135,0x70000,0x181020c5,0x18106185
    };
    if(chip!=0x1601aa52 || erom!=0x1810b000 || count!=81 ||
       words[0]!=0x4bf80001 || words[1]!=0x30004211 || words[3]!=0x18000005) return false;
    for(unsigned i=0;i<sizeof cr4/sizeof cr4[0];i++)
        if(words[10+i]!=cr4[i]) return false;
    return true;
}

static bool read_layout(const struct pci_device *d,bool startup) {
    if(!select_page(d,CHIPCOMMON)) return false;
    uint32_t cap=read_word(1),srom=read_word(0x190/4);
    console_printf("bcm43602-layout: cc=%x srom=%x\n",(uint64_t)cap,(uint64_t)srom);
    if(startup && (cap!=0x58680009 || srom!=0x25)) return false;
    if(cap==UINT32_MAX || srom==UINT32_MAX || !select_page(d,0x18002000)) return false;
    return true;
}

static bool read_banks(bool startup) {
    uint32_t banks=read_word(1),saved=read_word(0x40/4);
    unsigned n=(banks&15)+((banks>>4)&15);
    console_printf("bcm43602-layout: cap=%x saved=%x banks=%u\n",
                   (uint64_t)banks,(uint64_t)saved,(uint64_t)n);
    if(startup && (banks!=0x2544 || saved!=0)) return false;
    if(banks==UINT32_MAX || n<8 || n>30 || saved>=n) return false;

    /* BANKIDX only. Flush every write by reading the same register.
     * Never change bank power, clocks, reset, RAM or SROM control. */
    uint32_t info[30],total=0;
    unsigned done=0;
    for(unsigned pass=0;pass<2;pass++) {
        for(unsigned i=0;i<n;i++) {
            bank_select(i);
            if(read_word(0x40/4)!=i) goto cleanup;
            uint32_t value=read_word(0x44/4);
            if(startup && value!=((i==5 || i==7)?0x108c0bu:0x108c0fu)) goto cleanup;
            if(value==UINT32_MAX) goto cleanup;
            if(!pass) {
                info[i]=value;
                total+=((value&0x7f)+1)*((value&0x200)?1024u:8192u);
            } else if(info[i]!=value) goto cleanup;
            done++;
        }
    }
cleanup:
    bank_select(saved);
    bool restored=read_word(0x40/4)==saved;
    for(unsigned i=0;i<n && i<done;i++)
        console_printf("bcm43602-bank: index=%u info=%x\n",(uint64_t)i,(uint64_t)info[i]);
    console_printf("bcm43602-layout: reads=%u bytes=%u bank_restored=%u\n",
                   (uint64_t)done,(uint64_t)total,(uint64_t)restored);
    return restored && done==2*n && total==0xf0000;
}

enum { CR4_WRAP=0x18102000, IOCTL_WORD=0x408/4, RESET_WORD=0x800/4,
       STATUS_WORD=0x804/4, HALT=0x20, CLOCK=1, FORCE_CLOCK=2 };

static bool control(uint32_t value) {
    wrapper_write(IOCTL_WORD,value);
    return read_word(IOCTL_WORD)==value;
}

#include "bcm43602_start.inc"

/* The inventory path keeps CPUHALT set. Only the explicit startup path
 * may launch the pinned image after successful bank measurement. */
static bool halted_banks(const struct pci_device *d,const uint8_t *image,enum bcm43602_mode mode) {
    if(!select_page(d,CR4_WRAP)) return false;
    uint32_t original=read_word(IOCTL_WORD),reset=read_word(RESET_WORD),status=read_word(STATUS_WORD);
    console_printf("bcm43602-cr4: control=%x reset=%x status=%x\n",
                   (uint64_t)original,(uint64_t)reset,(uint64_t)status);
    if(image && original) return false;
    if(reset!=1 || status || (original&~(HALT|CLOCK|FORCE_CLOCK))) return false;
    bool measured=false,released=false,restored=false;
    const uint32_t forced=HALT|CLOCK|FORCE_CLOCK;
    if(control(forced) && read_word(RESET_WORD)==1 && !read_word(STATUS_WORD)) {
        wrapper_write(RESET_WORD,0);
        released=true;
        if(timer_delay_us(50) && read_word(RESET_WORD)==0 && !read_word(STATUS_WORD) &&
           control(HALT|CLOCK) && select_page(d,0x18002000))
            measured=read_banks(image!=NULL);
        if(measured && image) measured=transfer_once(d,image,mode);
    }
    if(select_page(d,CR4_WRAP)) {
        if(released) {
            control(forced);
            wrapper_write(RESET_WORD,1);
            timer_delay_us(20);
        }
        for(unsigned i=0;i<30;i++) {
            if(read_word(RESET_WORD)==1 && !read_word(STATUS_WORD)) {
                restored=control(original) && read_word(RESET_WORD)==1;
                break;
            }
            if(!timer_delay_us(10)) break;
        }
    }
    console_printf("bcm43602-cr4: released=%u restored=%u\n",(uint64_t)released,(uint64_t)restored);
    return measured && restored;
}

#include "bcm43602_isolation.inc"

void bcm43602_inventory(bool layout,bool halted,enum bcm43602_mode mode) {
    if(mode==BCM43602_ISOLATION || mode==BCM43602_REQUESTERS || mode==BCM43602_ENGINES) {
        if(!layout && !halted) wifi_isolation(mode!=BCM43602_ISOLATION,mode==BCM43602_ENGINES);
        return;
    }
    if(mode!=BCM43602_NONE && mode!=BCM43602_COPY && mode!=BCM43602_START && mode!=BCM43602_RINGS && mode!=BCM43602_CONTROL) return;
    bool startup=mode!=BCM43602_NONE,copy=mode==BCM43602_COPY;
    if(startup) firmware_marker(true,copy?"WIFI 01  Checking card and station image (no launch)\n":
                                          "WIFI 01  Checking card and image for startup\n");
    if((layout && halted) || (startup && (layout || halted))) return;
    halted=halted || startup;
    layout=layout || halted;
    const struct pci_device *d=endpoint();
    if(!d || !laptop_pro121_identity()) {
        console_write("bcm43602: refused identity\n");return;
    }
    const uint8_t *image=startup?station_image():NULL;
    if(startup && !image) { console_write("bcm43602: refused station image\n");return; }
    uint16_t command=pci_read_config16(d,COMMAND),pm=pci_read_config16(d,0x4c);
    uint32_t window=pci_read_config32(d,WINDOW);
    console_printf("bcm43602: subsystem=%x bar0=%x bar2=%x command=%x pm=%x window=%x link=%x\n",
        (uint64_t)pci_read_config32(d,0x2c),(uint64_t)d->bar[0],(uint64_t)d->bar[2],
        (uint64_t)command,(uint64_t)pm,(uint64_t)window,(uint64_t)pci_read_config16(d,0xbe));
    uint64_t root=vmm_kernel_address_space(),physical=0;
    if((startup && (command&~MASTER)!=MEMORY) || !matches(d) || command==UINT16_MAX || (pm&3) || window==UINT32_MAX ||
       (window&4095) || !timer_reference_ready() || !vmm_diagnostic_sole_kernel_root(root) ||
       vmm_virt_to_phys_in_space(root,aperture,&physical)) {
        console_write("bcm43602: refused layout, power or mapping\n");return;
    }
    /* Never resume inherited DMA after a warm boot. Restore memory decode
     * and the original selector before reporting any successful capture. */
    if(startup) firmware_marker(true,"WIFI 02  Checking PCI, reset and bank layout\n");
    uint16_t fenced=command&~MASTER;
    if(fenced!=command) pci_write_config16(d,COMMAND,fenced);
    if(pci_read_config16(d,COMMAND)!=fenced || !drained(d)) {
        console_write("bcm43602: refused pending transactions or DMA\n");return;
    }
    if(!vmm_map_page_in_space(root,aperture,BAR0,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|
                              (layout?VMM_PAGE_WRITABLE:0))) {
        console_write("bcm43602: refused mapping\n");return;
    }
    uint16_t enabled=fenced|MEMORY|(startup?0x400:0);
    if(enabled!=fenced) pci_write_config16(d,COMMAND,enabled);
    uint32_t chip=0,erom=0,words[MAX_WORDS];
    unsigned count=0;
    bool switched=false,complete=false;
    if(pci_read_config16(d,COMMAND)==enabled) {
        switched=true;
        if(select_page(d,CHIPCOMMON)) {
            chip=read_word(0);
            if((chip&0xffff)==43602 && ((chip>>16)&15)==1 && (chip>>28)==1) {
                erom=read_word(0xfc/4);
                if((erom&0xfff00fff)==0x18100000 && select_page(d,erom)) {
                    while(count<MAX_WORDS) {
                        uint32_t word=read_word(count);
                        if(word==UINT32_MAX) break;
                        words[count++]=word;
                        if(word==15) { complete=count>2;break; }
                    }
                }
            }
        }
    }
    if(startup)
        complete=complete && count==81 && words[5]==0x4bf81201 && words[6]==0x31004211 &&
            words[9]==0x181010c5 && words[40]==0x4bf80e01 && words[41]==0x15084401 &&
            words[45]==0x181040c5 && words[23]==0x4bf83c01 && words[24]==0x09084411;
    if(layout)
        complete=complete && layout_matches(chip,erom,words,count) && read_layout(d,startup) &&
                 (halted?halted_banks(d,image,mode):read_banks(false));
    bool restored=!switched || select_page(d,window);
    if(enabled!=fenced) pci_write_config16(d,COMMAND,fenced);
    bool clean=pci_read_config16(d,COMMAND)==fenced && pci_read_config32(d,WINDOW)==window;
    bool unmapped=vmm_unmap_page_in_space(root,aperture,&physical) && physical==BAR0;
    if(copy) firmware_marker(true,complete && restored && clean && unmapped?
        "WIFI 09  Upload-only check passed, continuing to desktop\n":
        "WIFI 09  Check incomplete, continuing to desktop\n");
    else if(startup) firmware_marker(true,complete && restored && clean && unmapped?
        "WIFI 13  Startup and cleanup passed, continuing to desktop\n":
        "WIFI 13  Check incomplete, continuing to desktop\n");
    console_printf("bcm43602: chip=%x erom=%x words=%u\n",(uint64_t)chip,(uint64_t)erom,(uint64_t)count);
    for(unsigned i=0;i<count;i++)
        console_printf("bcm43602-rom: index=%u word=%x\n",(uint64_t)i,(uint64_t)words[i]);
    console_printf("bcm43602: captured=%u restored=%u fenced=%u unmapped=%u\n",
        (uint64_t)(complete && restored && clean && unmapped),(uint64_t)restored,(uint64_t)clean,(uint64_t)unmapped);
}
