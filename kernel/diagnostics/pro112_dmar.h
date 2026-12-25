#pragma once
#include <srvros/vtd_dmar.h>

/* Additional structural checks on the already pinned Pro firmware.
 * Keep the isolated graphics unit and its reservation out of dmar1.
 * No table walk, register access or ownership inference. */
static inline bool pro112_dmar_matches(const uint8_t *copy,size_t bytes) {
    struct vtd_dmar d;
    if (!vtd_dmar_parse(&d,copy,bytes) || d.physical_bits!=39 ||
        !d.interrupt_remapping || !d.include_all || d.units!=2 ||
        d.scope_count!=3 || d.reserved_count!=1 || d.reserved[0].source!=0x10 ||
        d.reserved[0].base!=0x7b800000 || d.reserved[0].end!=0x7fa00000 ||
        vtd_dmar_unit(&d,VTD_PCI,0x10,0)!=0xfed90000 ||
        vtd_dmar_unit(&d,VTD_IOAPIC,0xf0f8,2)!=0xfed91000 ||
        vtd_dmar_unit(&d,VTD_HPET,0xf078,0)!=0xfed91000) return false;
    const uint16_t peers[]={0x200,0xe2,0xfb,0xa0,0xe4,0x400};
    for (unsigned i=0;i<sizeof peers/sizeof *peers;++i)
        if (vtd_dmar_unit(&d,VTD_PCI,peers[i],0)!=0xfed91000) return false;
    return true;
}
