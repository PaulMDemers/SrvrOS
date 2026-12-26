#include "pci_claim_fixture.h"
#include <srvros/dma.h>

static struct pci_claim owner;
static const struct pci_device *group[]={devices,devices+1};
static void interrupt_writer(void) {
    assert(!pci_claim_open(&owner,group,2));
}

static void write_all(const struct pci_device *d) {
    pci_write_config8(d,0x41,0xab);
    pci_write_config16(d,4,6);
    pci_write_config32(d,0x70,0x18102000);
}

int main(void) {
    inventory();
    struct pci_claim other={0};
    struct pci_device alias=devices[0], wrong=alias;
    wrong.device_id++;
    const struct pci_device *one[]={&alias}, *bad[]={&wrong}, *duplicate[]={&alias,devices};
    const struct pci_device *conflict[]={devices+2,devices+1};
    assert(!pci_claim_open(&owner,group,0) && !pci_claim_open(&owner,group,PCI_CLAIM_MEMBERS+1));
    assert(!pci_claim_open(&owner,duplicate,2) && !pci_claim_open(&owner,bad,1));
    devices[device_count++]=alias;
    assert(!pci_claim_open(&owner,one,1));
    --device_count;
    ecam_available=false;
    on_store=interrupt_writer;
    write_all(&alias);
    assert(!owner.generation && legacy_stores==3 && !pci_writers);
    on_store=NULL;
    for (unsigned pass=0;pass<2;++pass) {
        ecam_available=pass;
        assert(pci_claim_open(&owner,group,2));
        struct pci_claim copy=owner;
        uint16_t id=0;
        assert(pci_claim_requester(&owner,&id) && id==0x200);
        assert(!pci_claim_requester(&copy,&id) && !pci_claim_release(&copy));
        assert(!pci_claim_open(&other,one,1) && !pci_claim_open(&other,conflict,2));
        assert(pci_claim_state(&owner)==PCI_CLAIMED);
        unsigned before=legacy_stores;
        write_all(&alias);
        write_all(devices+1);
        write_all(&(struct pci_device){.bus=1,.device=32});
        write_all(&(struct pci_device){.bus=2,.function=8});
        write_all(devices+2);
        if (pass) {
            assert(!pci_read_config16(&alias,4) && !pci_read_config8(devices+1,0x41));
            assert(!pci_read_config32(&alias,0x70) && pci_read_config32(devices+2,0x70)==0x18102000);
            assert(pci_read_config16(devices+2,4)==6 && pci_read_config8(devices+2,0x41)==0xab);
        } else assert(legacy_stores==before+3);
        assert(pci_claim_release(&owner) && !pci_claim_release(&owner));
        assert(pci_claim_open(&owner,group,2));
        uint64_t fresh=owner.generation;
        owner=copy;
        assert(!pci_claim_release(&owner) && !pci_claim_quarantine(&owner));
        owner.generation=fresh;
        assert(pci_claim_release(&owner));
    }
    struct dma_domain a={0},b={0};
    const struct pci_device *peer[]={devices+2};
    assert(pci_claim_open(&owner,group,2) && pci_claim_open(&other,peer,1));
    assert(pci_claim_pin_domain(&owner,&a) && !pci_claim_release(&owner));
    assert(!pci_claim_pin_domain(&owner,&b) && !pci_claim_pin_domain(&other,&a));
    assert(!pci_claim_attach(&other,&a) && !pci_claim_attach(&owner,&b));
    assert(pci_claim_attach(&owner,&a) && !pci_claim_unpin_domain(&owner,&a));
    assert(pci_claim_detach(&owner,&a) && !pci_claim_attach(&owner,&a));
    assert(!pci_claim_release(&owner) && !pci_claim_unpin_domain(&owner,&b));
    assert(pci_claim_unpin_domain(&owner,&a) && !pci_claim_unpin_domain(&owner,&a));
    assert(pci_claim_release(&owner) && pci_claim_release(&other));
    assert(pci_claim_open(&owner,one,1));
    assert(pci_claim_quarantine(&owner) && pci_claim_quarantine(&owner));
    write_all(&alias);
    assert(!pci_read_config16(&alias,4));
    assert(!pci_claim_release(&owner) && !pci_claim_open(&other,one,1));
    assert(pci_claim_state(&owner)==PCI_QUARANTINED);
    pci_generation=UINT64_MAX;
    assert(!pci_claim_open(&other,conflict,1));
    puts("PASS PCI group exclusion, aliases, stale handles, interrupted stores, peers and quarantine");
}
