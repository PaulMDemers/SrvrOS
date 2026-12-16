#include <srvros/display_profile.h>
#include <srvros/laptop_probe.h>
#include <srvros/backlight.h>
#include <srvros/acpi.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>
static const uint8_t *find(const char *sig,size_t *size) {
    for(uint64_t i=0;i<acpi_table_count();i++) {
        const struct acpi_table_info *t=acpi_table_at(i);
        if(t->signature[0]==sig[0] && t->signature[1]==sig[1] && t->signature[2]==sig[2] && t->signature[3]==sig[3]) {
            *size=t->length;return pmm_phys_to_virt(t->physical_address);
        }
    }
    *size=0;return NULL;
}
#ifdef SRVROS_LAPTOP_PROBE_HOST_TEST
static uint8_t read8(uint16_t port);
static uint16_t read16(uint16_t port);
#else
static uint8_t read8(uint16_t port) { uint8_t n;__asm__ volatile("inb %1,%0":"=a"(n):"Nd"(port));return n; }
static uint16_t read16(uint16_t port) { uint16_t n;__asm__ volatile("inw %1,%0":"=a"(n):"Nd"(port));return n; }
#endif
static uint32_t pwm_read(void *context,unsigned reg) {
    uintptr_t va=(uintptr_t)context;
    return *(volatile uint32_t *)(va+(reg==0?0x250:4096+(reg==1?0x250:0x254)));
}
static void pwm_write(void *context,uint32_t value) {
    *(volatile uint32_t *)((uintptr_t)context+4096+0x254)=value;
}
static uint32_t panel_pwm_read(void *context,unsigned reg) {
    if(reg==3) return *(volatile uint32_t *)((uintptr_t)context+0x254);
    return pwm_read(context,reg);
}
static void pro81_pwm_write(void *context,uint32_t value) {
    *(volatile uint32_t *)((uintptr_t)context+0x254)=value;
}
bool laptop_pro121_identity(void) {
    uint16_t gpu=0,pch=0;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(p->bus || p->function || p->vendor_id!=0x8086) continue;
        if(p->device==2 && p->class_code==3 && !p->subclass) gpu=p->device_id;
        if(p->device==31 && p->class_code==6 && p->subclass==1) pch=p->device_id;
    }
    size_t n;
    const uint8_t *d=find("DSDT",&n);
    return laptop_pro121_firmware_match(gpu,pch,d,n);
}

static uint64_t panel_pwm_base(bool pro121) {
    const char *model=pro121?"pro121":"pro81";
    const struct pci_device *gpu=NULL,*pch=NULL;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(p->bus || p->vendor_id!=0x8086) continue;
        if(p->device==2 && !p->function && p->class_code==3 && !p->subclass) gpu=p;
        if(p->device==31 && !p->function && p->class_code==6 && p->subclass==1) pch=p;
    }
    size_t n;
    const uint8_t *d=find("DSDT",&n);
    if(!gpu || !pch || !(pro121?laptop_pro121_firmware_match:laptop_pro81_firmware_match)(gpu->device_id,pch->device_id,d,n) ||
       gpu->revision!=9 || pci_read_config16(gpu,0x2c)!=0x106b || pci_read_config16(gpu,0x2e)!=(pro121?0x013f:0x00db)) {
        console_printf("%s-backlight: provider=unavailable identity mismatch\n",model);
        return 0;
    }
    uint64_t bar=gpu->bar[0] | ((uint64_t)gpu->bar[1]<<32),base=bar&~15ull;
    if((bar&15)!=4 || !base || base>0x000ffffffff00000ull || !(pci_read_config16(gpu,4)&2)) {
        console_printf("%s-backlight: provider=unavailable MMIO unavailable\n",model);
        return 0;
    }
    return base;
}
uint64_t laptop_pro81_pwm_base(void) { return panel_pwm_base(false); }

static void panel_brightness_init(bool pro121) {
    const char *model=pro121?"pro121":"pro81";
    uint64_t base=panel_pwm_base(pro121);
    if (!base) return;
    const uint64_t va=0xffffc001f3100000ull;
    const uint64_t flags=VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE;
    if(!vmm_map_page(va,base+0x48000,flags|(pro121?0:VMM_PAGE_WRITABLE))) {
        console_printf("%s-backlight: provider=unavailable CPU register mapping failed\n",model);
        return;
    }
    if(!vmm_map_page(va+4096,base+0xc8000,flags|(pro121?VMM_PAGE_WRITABLE:0))) {
        vmm_unmap_page(va,NULL);
        console_printf("%s-backlight: provider=unavailable PCH register mapping failed\n",model);
        return;
    }
    void *ctx=(void *)(uintptr_t)va;
    console_printf("%s-backlight: cpu_ctl=%x cpu_duty=%x pch_ctl=%x pch_period_duty=%x\n",model,
        (uint64_t)panel_pwm_read(ctx,0),(uint64_t)panel_pwm_read(ctx,3),
        (uint64_t)panel_pwm_read(ctx,1),(uint64_t)panel_pwm_read(ctx,2));
    /* The Pro12,1 panel uses the PCH override. Only its duty page is writable. */
    bool ready=backlight_bind_profile((struct backlight_io){ctx,panel_pwm_read,pro121?pwm_write:pro81_pwm_write},
                                      pro121?BACKLIGHT_PRO12_1:BACKLIGHT_PRO8_1);
    if(!ready) {
        vmm_unmap_page(va+4096,NULL);
        vmm_unmap_page(va,NULL);
    }
    int initial=backlight_percent(0);
    console_printf("%s-backlight: provider=%s initial_percent=%u\n",model,ready?"ready":"unavailable",
        initial<0?0:(uint64_t)initial);
}
void laptop_pro81_brightness_init(void) { panel_brightness_init(false); }
void laptop_pro121_brightness_init(void) { panel_brightness_init(true); }

static bool pro_display_probe(bool brightness) {
    const struct pci_device *display=NULL;uint16_t pch=0;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(p->vendor_id!=0x8086) continue;
        if(p->device_id==0x0d26 && p->class_code==3) display=p;
        if(p->device_id==0x8c4b && p->class_code==6 && p->subclass==1) pch=p->device_id;
    }
    if(!display) return false;
    size_t n;const uint8_t *d=find("DSDT",&n);
    if(!laptop_pro_display_match(display->device_id,pch,d,n)) {
        console_write("pro-backlight: identity mismatch; no register access\n");return true;
    }
    uint32_t bar=display->bar[0];uint64_t base=bar&0xfffffff0u;
    if((bar&7)==4) base|=(uint64_t)display->bar[1]<<32;
    else if(bar&7) return true;
    if(!base || base>0x000ffffffff00000ull || !(pci_read_config16(display,4)&2)) return true;
    const uint64_t va=0xffffc001f3100000ull;
    if(!vmm_map_page(va,base+0x48000,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE) ||
       !vmm_map_page(va+4096,base+0xc8000,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|(brightness?VMM_PAGE_WRITABLE:0))) {
        console_write("pro-backlight: mapping unavailable\n");return true;
    }
    uint32_t cpu=*(volatile uint32_t *)(va+0x250),cd=*(volatile uint32_t *)(va+0x254);
    uint32_t pchctl=*(volatile uint32_t *)(va+4096+0x250),pd=*(volatile uint32_t *)(va+4096+0x254);
    struct laptop_backlight b=laptop_backlight_decode(cpu,cd,pchctl,pd);
    console_printf("pro-backlight: read-only cpu_ctl=%x cpu_duty=%x pch_ctl=%x pch_duty=%x mode=%u duty=%u period=%u\n",
        (uint64_t)cpu,(uint64_t)cd,(uint64_t)pchctl,(uint64_t)pd,(uint64_t)b.mode,(uint64_t)b.duty,(uint64_t)b.period);
    if(brightness) {
        bool ready=backlight_bind_profile((struct backlight_io){(void *)(uintptr_t)va,pwm_read,pwm_write},BACKLIGHT_PRO11_2);
        console_printf("backlight: Pro11,2 provider=%s initial_percent=%u; panel unchanged\n",ready?"ready":"unavailable",ready?(uint64_t)backlight_percent(0):0);
    } else console_write("pro-backlight: no PWM writes, provider binding or EC access\n");
    return true;
}
/* Only the Air6,1 has an accepted writable provider. Both models can
 * sample the same four Haswell PWM registers in an explicit probe. */
#ifdef SRVROS_LAPTOP_PROBE_HOST_TEST
static uint32_t air6_read(uint64_t address);
#else
static uint32_t air6_read(uint64_t address) { return *(volatile uint32_t *)address; }
#endif
#define AIR6_PWM_WINDOW 0xffffc001f3100000ull
static struct air62_pwm_sample air62_sample;
static uint64_t air62_base;
static bool air6_display_probe(bool brightness) {
    bool air62 = display_profile_is_air62();
    if (air62 && brightness) {
        console_write("backlight: Air6,2 provider unavailable; panel unchanged\n");
        return true;
    }
    const struct pci_device *display = NULL;
    uint16_t pch = 0;
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *p = pci_device_at(i);
        if (p->vendor_id != 0x8086 || p->bus || p->function) continue;
        if (p->device == 2 && p->device_id == 0x0a26 && p->class_code == 3) display = p;
        if (p->device == 31 && p->device_id == 0x9c43 && p->class_code == 6 && p->subclass == 1)
            pch = p->device_id;
    }
    if (!display && !air62) return false;
    size_t n;
    const uint8_t *d = find("DSDT", &n);
    if (!display || (air62 ?
        !laptop_air62_probe_match(display->device_id, pch, pci_read_config32(display, 0x2c), d, n) :
        !laptop_air61_display_match(display->device_id, pch, d, n))) {
        console_write("laptop-probe: Air6 identity mismatch; no register access\n");
        return true;
    }
    uint32_t bar = display->bar[0];
    uint64_t base = bar & 0xfffffff0u;
    if ((bar & 7) == 4) base |= (uint64_t)display->bar[1] << 32;
    else if (bar & 7) base = 0;
    const uint64_t va = AIR6_PWM_WINDOW;
    const uint64_t flags = VMM_PAGE_NO_EXECUTE | VMM_PAGE_CACHE_DISABLE;
    uint64_t previous;
    if (!base || base > 0x000ffffffff00000ull || !(pci_read_config16(display, 4) & 2) ||
        (air62 && ((bar & 15) != 4 || (base & 0x3fffff))) ||
        vmm_virt_to_phys(va, &previous) || vmm_virt_to_phys(va + 4096, &previous) ||
        !vmm_map_page(va, base + 0x48000, flags)) {
        console_write("laptop-probe: Air6 mapping unavailable\n");
        return true;
    }
    if (!vmm_map_page(va + 4096, base + 0xc8000, flags | (brightness ? VMM_PAGE_WRITABLE : 0))) {
        if (!vmm_unmap_page(va, NULL)) {
            if (air62) air62_sample.released=false;
            console_write("laptop-probe: Air6 unmap failed\n");
        }
        console_write("laptop-probe: Air6 mapping unavailable\n");
        return true;
    }
    uint32_t cpu = air6_read(va + 0x250), cd = air6_read(va + 0x254);
    uint32_t pchctl = air6_read(va + 4096 + 0x250), pd = air6_read(va + 4096 + 0x254);
    struct laptop_backlight b = laptop_backlight_decode(cpu, cd, pchctl, pd);
    if (!brightness) {
        bool released = vmm_unmap_page(va + 4096, NULL);
        if (!vmm_unmap_page(va, NULL) || !released) {
            if(air62) air62_sample.released=false;
            console_write("laptop-probe: Air6 unmap failed\n");
            return true;
        }
    }
    if(air62) {
        air62_sample=(struct air62_pwm_sample){cpu,cd,pchctl,pd,true,false,true};
        air62_base=base;
    }
    console_printf("%s read-only cpu_ctl=%x cpu_duty=%x pch_ctl=%x pch_duty=%x mode=%u duty=%u period=%u\n",
        air62 ? "laptop-probe: MacBookAir6,2" : "air61-backlight:",
        (uint64_t)cpu,(uint64_t)cd,(uint64_t)pchctl,(uint64_t)pd,(uint64_t)b.mode,(uint64_t)b.duty,(uint64_t)b.period);
    if (brightness) {
        bool ready=backlight_bind_profile((struct backlight_io){(void *)(uintptr_t)va,pwm_read,pwm_write},BACKLIGHT_AIR6_1);
        console_printf("backlight: Air6,1 provider=%s initial_percent=%u; panel unchanged\n",ready?"ready":"unavailable",ready?(uint64_t)backlight_percent(0):0);
    } else console_write(air62 ? "laptop-probe: Air6,2 reads=4 writes=0 mappings=0; no provider or EC access\n" :
                                "air61-backlight: no PWM writes, provider binding or EC access\n");
    return true;
}
bool laptop_air62_brightness_release(void) {
    bool pch=vmm_unmap_page(AIR6_PWM_WINDOW+4096,NULL);
    return vmm_unmap_page(AIR6_PWM_WINDOW,NULL) && pch;
}
/* For the regular desktop and attended trials, perform the complete
 * read-only probe and release its mappings. Refuse unknown PWM routes. */
struct air62_pwm_sample laptop_air62_brightness_start(void) {
    air62_sample=(struct air62_pwm_sample){.released=true};
    air62_base=0;
    if(!display_profile_is_air62() || !air6_display_probe(false)) return air62_sample;
    const uint64_t va=AIR6_PWM_WINDOW,flags=VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE;
    uint64_t previous;
    unsigned duty=air62_sample.pch_duty&65535;
    if(!air62_base || air62_sample.cpu || air62_sample.pch!=0xc0000000u ||
       (air62_sample.pch_duty>>16)!=2777 || duty<139 || duty>2777 ||
       vmm_virt_to_phys(va,&previous) || vmm_virt_to_phys(va+4096,&previous) ||
       !vmm_map_page(va,air62_base+0x48000,flags)) return air62_sample;
    if(!vmm_map_page(va+4096,air62_base+0xc8000,flags|VMM_PAGE_WRITABLE)) {
        air62_sample.released=vmm_unmap_page(va,NULL);
        return air62_sample;
    }
    air62_sample.released=false;
    if(air6_read(va+0x250)==air62_sample.cpu && air6_read(va+0x254)==air62_sample.cpu_duty &&
       air6_read(va+0x1250)==air62_sample.pch && air6_read(va+0x1254)==air62_sample.pch_duty)
        air62_sample.bound=backlight_bind_profile((struct backlight_io){(void *)(uintptr_t)va,pwm_read,pwm_write},BACKLIGHT_AIR6_2);
    if(!air62_sample.bound) air62_sample.released=laptop_air62_brightness_release();
    return air62_sample;
}
static void inspect(bool brightness) {
    if(air6_display_probe(brightness)) return;
    if(pro_display_probe(brightness)) return;
    const struct pci_device *display=NULL;bool chipset=false;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(p->vendor_id==0x8086 && p->device_id==0x1626 && p->class_code==3) display=p;
        if(p->vendor_id==0x8086 && p->device_id==0x9cc3 && p->class_code==6) chipset=true;
    }
    if(!display || !chipset) { console_write("laptop-probe: unsupported chipset; no register access\n");return; }
    size_t dn,en,fn;const uint8_t *dsdt=find("DSDT",&dn),*ecdt=find("ECDT",&en),*fadt=find("FACP",&fn);
    struct laptop_resources r;
    if(!laptop_firmware_match(dsdt,dn) || !laptop_resources_parse(&r,ecdt,en,fadt,fn)) {
        console_write("laptop-probe: firmware/resource identity mismatch; no register access\n");return;
    }
    uint16_t pm=read16(r.pm1_control);uint8_t ec=read8(r.status),gpe=read8(r.gpe_enable);
    console_printf("laptop-probe: read-only firmware=MacBookAir7,2 pm1_cnt=%x sci_enabled=%u ec_status=%x ec_gpe_enabled=%u\n",
        (uint64_t)pm,(uint64_t)(pm&1),(uint64_t)ec,(uint64_t)((gpe&r.gpe_mask)!=0));
    console_write("laptop-probe: no EC data/command access, ACPI mode changes, queries or PWM writes\n");
    uint32_t bar=display->bar[0];uint64_t base=bar&0xfffffff0u;
    if((bar&7)==4) base|=(uint64_t)display->bar[1]<<32;
    else if(bar&7) return;
    if(!base || base>0x000ffffffff00000ull || !(pci_read_config16(display,4)&2)) return;
    const uint64_t va=0xffffc001f3100000ull;
    if(!vmm_map_page(va,base+0x48000,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE) ||
       !vmm_map_page(va+4096,base+0xc8000,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|(brightness?VMM_PAGE_WRITABLE:0))) {
        console_write("laptop-probe: backlight mapping unavailable\n");return;
    }
    uint32_t cpu=*(volatile uint32_t *)(va+0x250),cd=*(volatile uint32_t *)(va+0x254);
    uint32_t pch=*(volatile uint32_t *)(va+4096+0x250),pd=*(volatile uint32_t *)(va+4096+0x254);
    struct laptop_backlight b=laptop_backlight_decode(cpu,cd,pch,pd);
    console_printf("laptop-probe: backlight cpu_ctl=%x cpu_duty=%x pch_ctl=%x pch_duty=%x mode=%u duty=%u period=%u\n",
        (uint64_t)cpu,(uint64_t)cd,(uint64_t)pch,(uint64_t)pd,(uint64_t)b.mode,(uint64_t)b.duty,(uint64_t)b.period);
    if(brightness) {
        bool ready=backlight_bind((struct backlight_io){(void *)(uintptr_t)va,pwm_read,pwm_write});
        console_printf("backlight: provider=%s initial_percent=%u; panel unchanged\n",ready?"ready":"unavailable",ready?(uint64_t)backlight_percent(0):0);
    }
}

void laptop_probe(void) { inspect(false); }
void laptop_brightness_init(void) { inspect(true); }

void laptop_battery_preflight(bool air71) {
    uint32_t subsystem=0;
    uint16_t gpu=0,pch=0;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(p->vendor_id!=0x8086||p->bus)continue;
        if(p->device==2&&!p->function&&p->class_code==3) {
            gpu=p->device_id;
            if(air71 && gpu==0x1626)subsystem=pci_read_config32(p,0x2c);
        }
        if(p->device==31&&!p->function&&p->class_code==6&&p->subclass==1)pch=p->device_id;
    }
    size_t dn,en,fn;const uint8_t *d=find("DSDT",&dn),*e=find("ECDT",&en),*f=find("FACP",&fn);
    bool admitted=air71 ? laptop_air71_power_resources(gpu,pch,subsystem,d,dn,e,en,f,fn)
                        : laptop_air61_power_resources(gpu,pch,d,dn,e,en,f,fn);
    if(!admitted) {
        console_write("battery-preflight: REFUSED identity/resources; no register access\n");return;
    }
    console_printf("battery-preflight: model=%s pm1_control=%x pm1_status=%x pm1_enable=%x ec_status=%x SCI=9 EC_GPE=0x4e\n",
        air71 ? "MacBookAir7,1" : "MacBookAir6,1",
        (uint64_t)read16(0x1804),(uint64_t)read16(0x1800),(uint64_t)read16(0x1802),(uint64_t)read8(0x66));
    for(unsigned i=0;i<16;i++)
        console_printf("battery-preflight: gpe_byte=%u status=%x enable=%x\n",
            (uint64_t)i,(uint64_t)read8(0x1880+i),(uint64_t)read8(0x1890+i));
    console_write("battery-preflight: complete reads=36 writes=0; no EC data/commands, AML, ACPI mode, SCI ownership or battery samples\n");
}
