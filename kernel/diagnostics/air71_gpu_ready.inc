#include <srvros/vmm.h>
#define AIR71_RC_PAGE 0xffffc001f3202000ull
static bool air_gpu_ready(const struct pci_device *air_gpu) {
    uint64_t base;
    struct package_pci_snapshot s;
    if(!air_gpu)return false;
    package_pci_read(&s,config_read,(void *)air_gpu);
    return s.state==1 && s.id==0x16268086 && s.class_code==0x030000 &&
        (s.flags&1) && !(s.pm&3) &&
        package_graphics_bar(pci_read_config32(air_gpu,16),pci_read_config32(air_gpu,20),
                             s.command,&base) && base==0xc0000000ull;
}
