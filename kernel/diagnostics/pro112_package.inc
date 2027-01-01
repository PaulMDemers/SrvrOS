/* Opt-in observations on the already-qualified native Pro11,2 CPU path.
 * No polling in idle, config writes, extended PCI reads or live log I/O. */
#include <srvros/initramfs.h>
#include <srvros/package_audit.h>
#include <srvros/pci.h>

struct pc_package_snapshot {
    uint64_t cfg,irtl3,irtl6,irtl7,count;
    struct {
        uint16_t bdf;
        struct package_pci_snapshot pci;
    } devices[32];
};
static struct pc_package_snapshot pc_package[2];
static unsigned pc_phases;

static uint32_t pc_config_read(void *device,unsigned offset) {
    return pci_read_config32(device,(uint8_t)offset);
}

static void pc_package_capture(unsigned phase) {
    if (phase!=pc_phases || phase>=2) return;
    if (!phase) {
        const struct initramfs_file *marker=initramfs_find("/Home-package-idle");
        if (!marker || marker->size!=1 || marker->data[0]!='1') return;
    }
    struct pc_package_snapshot *s=&pc_package[phase];
    s->cfg=pc_read(0xe2);
    s->irtl3=pc_read(0x60a);
    s->irtl6=pc_read(0x60b);
    s->irtl7=pc_read(0x60c);
    uint64_t count=pci_device_count();
    s->count=0;
    if (count<=sizeof s->devices/sizeof s->devices[0]) {
        for (unsigned i=0;i<count;i++) {
            const struct pci_device *dev=pci_device_at(i);
            if (!dev) return;
            s->devices[i].bdf=(dev->bus<<8)|(dev->device<<3)|dev->function;
            package_pci_read(&s->devices[i].pci,pc_config_read,(void *)dev);
        }
        s->count=count;
    }
    pc_phases++;
}

static void pc_package_report(void) {
    for (uint64_t phase=0;phase<pc_phases;phase++) {
        const struct pc_package_snapshot *s=&pc_package[phase];
        console_printf("pro112-pkg: phase=%u count=%u cfg=%u irtl3=%u irtl6=%u irtl7=%u\n",
            phase,s->count,s->cfg,s->irtl3,s->irtl6,s->irtl7);
        for (unsigned i=0;i<s->count;i++) {
            const struct package_pci_snapshot *v=&s->devices[i].pci;
            console_printf("pro112-pci: phase=%u bdf=%u id=%u class=%u state=%u command=%u flags=%u pm=%u link_cap=%u link=%u ltr_cap=%u ltr=%u\n",
                phase,(uint64_t)s->devices[i].bdf,(uint64_t)v->id,(uint64_t)v->class_code,
                (uint64_t)v->state,(uint64_t)v->command,(uint64_t)v->flags,(uint64_t)v->pm,
                (uint64_t)v->link_cap,(uint64_t)v->link,(uint64_t)v->ltr_cap,(uint64_t)v->ltr);
        }
    }
}
