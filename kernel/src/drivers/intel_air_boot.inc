/* Only the Air7,2 full-GT diagnostic consumes this same-boot EFI record. */
#include <srvros/air_gpu_boot.h>
static struct air_gpu_boot air_boot;
static struct air_gpu_boot air_boot_candidate;
static bool air_boot_buffer;
static unsigned air_boot_scanout_checks;
static const char *air_import_status;
static unsigned air_oem_tables;
/* Limine base revision 6 supplies the system table as an HHDM pointer.
 * The pointers stored by firmware inside that table are physical. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_efi_system_table_request air_efi_request = {
    .id=LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID
};
struct air_efi_system {
    uint64_t signature;
    uint32_t revision,header_size;
    uint32_t crc,reserved;
    uint64_t vendor;
    uint32_t firmware_revision,padding;
    uint64_t console[6],runtime,boot;
    uint64_t count,entries;
};
struct air_efi_entry { uint64_t guid_lo,guid_hi,address; };
_Static_assert(__builtin_offsetof(struct air_efi_system,count)==104,"EFI x64 layout");
_Static_assert(sizeof(struct air_gpu_boot)<=4096,"EFI configuration record fits in its NVS page");
static void entry_requester_base64(const uint8_t *,unsigned,char *);

static bool air_span(uint64_t base,uint64_t bytes,uint64_t type)
{
    const struct limine_memmap_response *m=memmap_request.response;
    if (!bytes || base>UINT64_MAX-bytes || !m || !m->entries || m->entry_count>4096) return false;
    unsigned matches=0;
    for (uint64_t i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if (!e || !e->length || e->base>UINT64_MAX-e->length) return false;
        if (base+bytes<=e->base || base>=e->base+e->length) continue;
        if (e->type!=type || e->base>base || e->base+e->length<base+bytes) return false;
        ++matches;
    }
    return matches==1;
}
static bool air_boot_range(uint64_t base,uint64_t bytes)
{
    return base>=0x100000 && !(base&4095) && bytes==AIR_HANDOFF_FRAMES*4096 &&
        base<=0x100000000ull-bytes && air_span(base,bytes,LIMINE_MEMMAP_ACPI_NVS);
}
static const void *air_read_span(uint64_t pa,uint64_t size,uint64_t type)
{
    if (!air_span(pa,size,type)) return NULL;
    for (uint64_t page=pa&~4095ull;page<=((pa+size-1)&~4095ull);page+=4096) {
        uint64_t actual;
        if (!vmm_virt_to_phys((uintptr_t)pmm_phys_to_virt(page),&actual) || actual!=page) return NULL;
        if (page==((pa+size-1)&~4095ull)) break;
    }
    return pmm_phys_to_virt(pa);
}
#ifdef SRVROS_INTEL_GT_EARLY
_Static_assert(__builtin_offsetof(struct air_efi_system,boot)==96,"EFI boot services offset");
static uint32_t air_system_crc(const struct air_efi_system *st)
{
    uint32_t crc=UINT32_MAX;
    const uint8_t *bytes=(const uint8_t *)st;
    for (unsigned i=0;i<sizeof(*st);i++) {
        if (i<16 || i>=20) crc^=bytes[i];
        for (unsigned b=0;b<8;b++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    return ~crc;
}
static bool air_services_exited(const struct air_efi_system *st)
{
    /* A notification alone cannot prove that the loader completed exit.
     * Accept only the inspected x64 table layout and post-exit fields. */
    if (st->header_size!=sizeof(*st) || st->reserved || st->boot || st->crc!=air_system_crc(st)) return false;
    for (unsigned i=0;i<6;i++) if (st->console[i]) return false;
    return true;
}
#endif
static bool air_config_record(uint64_t *address)
{
    const struct limine_efi_system_table_response *efi=air_efi_request.response;
#ifdef SRVROS_INTEL_GT_EARLY
    if (!efi || efi->revision) return false;
#else
    if (!efi) return true;
#endif
    uint64_t pa;
    if (!efi->address || !vmm_virt_to_phys((uintptr_t)efi->address,&pa) ||
        pmm_phys_to_virt(pa)!=efi->address || (pa&7)) return false;
    const struct air_efi_system *st=air_read_span(pa,sizeof(*st),LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!st || st->signature!=0x5453595320494249ull || st->header_size<sizeof(*st) ||
        st->count>1024) return false;
#ifdef SRVROS_INTEL_GT_EARLY
    if (!air_services_exited(st)) return false;
#endif
    if (!st->count) return true;
    if (!st->entries || (st->entries&7)) return false;
    const struct air_efi_entry *entries=air_read_span(st->entries,st->count*sizeof(*entries),
                                                       LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!entries) return false;
    for (uint64_t i=0;i<st->count;i++) {
        if (entries[i].guid_lo!=AIR_BOOT_GUID_LO || entries[i].guid_hi!=AIR_BOOT_GUID_HI) continue;
        if (*address || !entries[i].address || (entries[i].address&4095)) return false;
        *address=entries[i].address;
    }
    return true;
}
static bool air_boot_reserved(void)
{
    if (!air_boot_range(air_boot.ram,AIR_HANDOFF_FRAMES*4096)) return false;
    for (unsigned i=0;i<AIR_HANDOFF_FRAMES;i++) {
        uint64_t actual,pa=air_boot.ram+i*4096;
        if (!pmm_frame_has_tag(pa,PMM_FRAME_RESERVED) ||
            !vmm_virt_to_phys((uint64_t)pmm_phys_to_virt(pa),&actual) || actual!=pa) return false;
    }
    return true;
}
static bool air_boot_scrubbed(void)
{
    const uint64_t *ram=pmm_phys_to_virt(air_boot.ram);
    for (unsigned i=0;i<AIR_HANDOFF_FRAMES*512;i++) {
        uint64_t expected=i%512 ? 0 : AIR_BOOT_MARKER^air_boot.ram^(i/512);
        if (ram[i]!=expected) return false;
    }
    return true;
}
#ifdef SRVROS_INTEL_GT_EARLY
_Static_assert(sizeof(air_boot)+16<=4096 && sizeof(air_boot)%8==0,"EFI transfer layout");
static bool air_exit_matches(const struct air_gpu_boot *r)
{
    if (r->oem_revision!=10 || r->length!=sizeof(*r) ||
        r->ram>0x8b800000ull-AIR_HANDOFF_FRAMES*4096 ||
        !air_boot_range(r->ram,AIR_HANDOFF_FRAMES*4096) ||
        !pmm_frame_has_tag(r->ram,PMM_FRAME_RESERVED)) return false;
    const volatile uint64_t *ram=air_read_span(r->ram,4096,LIMINE_MEMMAP_ACPI_NVS);
    if (!ram || ram[0]!=(AIR_BOOT_MARKER^r->ram) ||
        __atomic_load_n(ram+1,__ATOMIC_ACQUIRE)!=(AIR_BOOT_EXIT^r->ram)) return false;
    for (unsigned i=0;i<sizeof(*r)/8;i++) {
        uint64_t word;
        __builtin_memcpy(&word,(const uint8_t *)r+8*i,8);
        if (ram[2+i]!=word) return false;
    }
    return ram[1]==(AIR_BOOT_EXIT^r->ram);
}
static bool air_boot_pristine(void)
{
    if (!air_exit_matches(&air_boot)) return false;
    const volatile uint64_t *ram=pmm_phys_to_virt(air_boot.ram);
    for (unsigned i=2+sizeof(air_boot)/8;i<AIR_HANDOFF_FRAMES*512;i++)
        if (ram[i]!=(i%512 ? 0 : AIR_BOOT_MARKER^air_boot.ram^(i/512))) return false;
    return true;
}
#else
#define air_boot_pristine air_boot_scrubbed
#endif
static bool air_valid_record(const struct air_gpu_boot *r)
{
    uint8_t sum=0;
#ifdef SRVROS_INTEL_GT_EARLY
    if (r->oem_revision!=10 || r->length!=sizeof(*r) || r->state!=AIR_BOOT_CAPTURED ||
        r->render_frames!=AIR_RENDER_FRAMES || r->ggtt_surveys!=2 ||
        r->seed_passes!=2 || r->seed_command!=7 || r->mmio!=0xc0000000 ||
        r->aperture!=0xb0000000 || r->scanout.first_pte!=0x8c001001) return false;
    for (unsigned i=0;i<26;i++)
        if (r->seed_entries[i]!=0x8f041001ull+4096ull*i) return false;
#else
    const size_t legacy=__builtin_offsetof(struct air_gpu_boot,display_branch);
    const size_t routes=__builtin_offsetof(struct air_gpu_boot,protocol_counts);
    const size_t inventory=__builtin_offsetof(struct air_gpu_boot,bcs);
    const size_t marker=__builtin_offsetof(struct air_gpu_boot,layout);
    const size_t layout=__builtin_offsetof(struct air_gpu_boot,scanout);
    if (!((r->oem_revision==6 && r->length==sizeof(*r)) ||
          (r->oem_revision==5 && r->length==layout) ||
          (r->oem_revision==4 && r->length==marker) ||
          (r->oem_revision==3 && r->length==inventory) ||
          (r->oem_revision==2 && r->length==routes) ||
          (r->oem_revision==1 && r->length==legacy))) return false;
#endif
    if (r->oem_revision>=3) {
        for (unsigned role=0;role<AIR_BOOT_PROTOCOL_ROLES;role++) {
            if (r->protocol_counts[role]>AIR_BOOT_PROTOCOL_LIMIT ||
                (r->protocol_counts[role] && (!r->display_branch || r->state!=AIR_BOOT_CAPTURED)))
                return false;
        }
    }
    if (r->oem_revision>=4) {
        const struct air_boot_bcs *b=&r->bcs;
        static const uint8_t driver[16]={0x1b,0xe5,0xb4,0x0c,0xca,0xa3,0xfe,0x4a,0xb5,0xb6,0xcb,0x38,0x7e,0xd1,0xae,0xe3};
        if (b->reserved || b->status>AIR_BOOT_BCS_OBSERVED) return false;
        if (b->status!=AIR_BOOT_BCS_OBSERVED && (b->pte || b->expected || b->first || b->second || b->timeouts))
            return false;
        bool require_driver=b->status!=AIR_BOOT_BCS_UNAVAILABLE;
#ifdef SRVROS_INTEL_GT_EARLY
        require_driver=true;
#endif
        if (require_driver &&
            (r->state!=AIR_BOOT_CAPTURED || !r->display_branch || r->driver_opens!=1 || r->firmware_files!=1 ||
             __builtin_memcmp(driver,r->driver_file_ids[0],sizeof(driver)))) return false;
        if (b->status==AIR_BOOT_BCS_OBSERVED &&
            (b->pte!=AIR_BOOT_BCS_MARKER_PTE || b->timeouts>255 || r->aperture!=0xb0000000 ||
             r->surface>=AIR_BOOT_BCS_MARKER_VA || r->framebuffer_bytes>AIR_BOOT_BCS_MARKER_VA-r->surface)) return false;
    }
    if (r->oem_revision>=5) {
        const struct air_boot_plane_layout *l=&r->layout;
        if (l->reserved || l->offset || (l->source&~0x1fff0fffu) ||
            (r->state==AIR_BOOT_CAPTURED ? !l->stride : (l->source || l->stride))) return false;
    }
    if (r->oem_revision>=6) {
        const struct air_boot_scanout *s=&r->scanout;
        if (s->reserved) return false;
        if (r->state==AIR_BOOT_CAPTURED) {
            unsigned pages=AIR_BOOT_SCANOUT_PAGES;
#if defined(SRVROS_AIR71_EFI_WAKE) || (defined(SRVROS_INTEL_GT_HANDOFF_ONLY) && !defined(SRVROS_INTEL_GT_WAKE_ONLY))
            if (r->subsystem==0x011a106b) {
                if (r->plane!=0x98000400 || r->surface || r->layout.source!=0x055502ff ||
                    r->layout.stride!=5632 || r->layout.offset) return false;
                pages=AIR71_OBSERVER_PAGES;
            }
#endif
            if (s->pages!=pages || s->first_pte<=1 || (s->first_pte&4095)!=1 ||
                s->first_pte>UINT32_MAX-4096ull*(pages-1)) return false;
        } else if (s->pages || s->first_pte) return false;
    }
    for (unsigned j=0;j<r->length;j++) sum+=((const uint8_t *)r)[j];
    return !sum && !__builtin_memcmp(r->signature,"OEMG",4) &&
        !__builtin_memcmp(r->oem,"SRVROS",6) && !__builtin_memcmp(r->table_id,"BDWBOOT1",8) &&
        r->step<=6 && (r->state!=AIR_BOOT_CAPTURED || r->step==6) &&
        r->revision==1 && r->state<=AIR_BOOT_CAPTURED &&
        r->first==AIR_BOOT_SLOT && r->protocols<=32 && r->firmware_files<=4 && r->firmware_files<=r->driver_opens;
}
static bool air_import_candidate(void)
{
#ifdef SRVROS_INTEL_GT_EARLY
    /* The VM can verify transport on a no-GPU record. Admission still
     * requires a captured Air and checks the whole arena again below. */
    const struct air_gpu_boot *r=&air_boot_candidate;
    bool transferred=air_exit_matches(r);
    console_printf("intel-efi-exit: transferred=%u gpu_grant=0\n",(uint64_t)transferred);
#if defined(SRVROS_INTEL_GT_HANDOFF_ONLY) || defined(SRVROS_INTEL_GT_PRESENT)
    air_import_status=transferred?"record-validation":"exit-transfer";
#endif
    if (!transferred) return false;
#endif
    return air_valid_record(&air_boot_candidate);
}
static const char *air_transport;
static void air_boot_import(void)
{
    const struct air_gpu_boot *candidate=NULL;
    air_oem_tables=0;
    air_transport="none";
    air_import_status="absent";
    air_boot=(struct air_gpu_boot){0};
    air_boot_buffer=false;
    air_boot_scanout_checks=0;
    uint64_t config=0;
    if (!air_config_record(&config)) { air_import_status="configuration-directory"; return; }
    if (config) {
        air_transport="uefi";
        air_import_status="configuration-record";
        const struct air_gpu_boot *record=air_read_span(config,sizeof(*candidate),LIMINE_MEMMAP_ACPI_NVS);
        if (!record || !pmm_frame_has_tag(config,PMM_FRAME_RESERVED) || config<AIR_HANDOFF_FRAMES*4096) return;
        __builtin_memcpy(&air_boot_candidate,record,sizeof(air_boot_candidate));
        if (air_boot_candidate.ram!=config-AIR_HANDOFF_FRAMES*4096 || !air_import_candidate()) return;
        candidate=&air_boot_candidate;
    }
    for (uint64_t i=0;i<acpi_table_count();i++) {
        const struct acpi_table_info *t=acpi_table_at(i);
        if (!t || __builtin_memcmp(t->signature,"OEMG",4)) continue;
        ++air_oem_tables;
        if (t->length!=sizeof(air_boot) && t->length!=__builtin_offsetof(struct air_gpu_boot,display_branch) &&
            t->length!=__builtin_offsetof(struct air_gpu_boot,protocol_counts) &&
            t->length!=__builtin_offsetof(struct air_gpu_boot,bcs) &&
            t->length!=__builtin_offsetof(struct air_gpu_boot,layout) &&
            t->length!=__builtin_offsetof(struct air_gpu_boot,scanout)) continue;
        const uint8_t *record=pmm_phys_to_virt(t->physical_address);
        uint32_t length;
        __builtin_memcpy(&length,record+__builtin_offsetof(struct air_gpu_boot,length),sizeof(length));
        if (length!=t->length) continue;
        if (__builtin_memcmp(record+__builtin_offsetof(struct air_gpu_boot,oem),"SRVROS",6) ||
            __builtin_memcmp(record+__builtin_offsetof(struct air_gpu_boot,table_id),"BDWBOOT1",8)) continue;
        if (candidate) { air_import_status="duplicate"; return; }
        air_transport="acpi";
        air_import_status="invalid";
        __builtin_memcpy(&air_boot_candidate,record,t->length);
        if (air_boot_candidate.length!=t->length || !air_import_candidate()) return;
        candidate=&air_boot_candidate;
    }
    if (!candidate) return;
    __builtin_memcpy(&air_boot,candidate,candidate->length);
    air_import_status="reservation";
    if (!air_boot_reserved()) return;
    air_boot_buffer=air_boot_pristine();
    air_import_status=air_boot_buffer?"ready":"contents";
}
static bool air_branch_selected(void)
{
    uint32_t selected=(uint32_t)air_boot.display_branch;
    unsigned child=selected&255, gop=selected>>8;
    return air_boot_buffer && air_boot.oem_revision>=2 && air_boot.state==AIR_BOOT_CAPTURED &&
        child>=1 && child<=16 && gop>=1 && gop<=16;
}
static bool air_boot_layout(void)
{
    const struct air_boot_plane_layout *layout=&air_boot.layout;
    if (air_boot.oem_revision<5 || result.status!=INTEL_CAPTURE_OBSERVED || result.fb.width!=(layout->source>>16)+1 ||
        result.fb.height!=(layout->source&0xfffu)+1 || result.fb.pitch!=layout->stride) return false;
    for (unsigned n=0;n<2;n++) {
        const struct intel_capture_sample *sample=&result.sample[n];
        if (sample->source[0]!=layout->source || sample->pipe[0][3]!=layout->stride ||
            sample->pipe[0][5]!=layout->offset) return false;
    }
    return true;
}
static bool air_boot_display(uint64_t mmio,uint64_t aperture)
{
    if (!air_branch_selected() || !air_boot_layout() || air_boot.pci_id!=result.after.id ||
        air_boot.subsystem!=result.after.subsystem || air_boot.mmio!=mmio || air_boot.aperture!=aperture ||
        air_boot.framebuffer!=result.fb.physical || !result.fb.pitch || !result.fb.height ||
        result.fb.height>air_boot.framebuffer_bytes/result.fb.pitch ||
        !(air_boot.plane&(1u<<31)) || air_boot.surface>=4096ull*AIR_BOOT_SLOT ||
        air_boot.framebuffer_bytes>4096ull*AIR_BOOT_SLOT-air_boot.surface ||
        air_boot.framebuffer<aperture || air_boot.framebuffer-aperture!=air_boot.surface) return false;
    for (unsigned n=0;n<2;n++) {
        const uint32_t *plane=result.sample[n].pipe[0];
        if (air_boot.plane!=plane[2] || air_boot.surface!=plane[6] || (plane[4]&~8u)!=air_boot.surface)
            return false;
    }
    return true;
}
static bool air_boot_matches(uint64_t mmio,uint64_t aperture,const uint64_t *words)
{
    if (!air_boot_display(mmio,aperture)) return false;
    for (unsigned i=0;i<AIR_BOOT_PAGES;i++)
        if (!(words[i]&1) || air_boot.entries[i]!=words[i]) return false;
    return true;
}
static bool air_boot_scanout_matches(uint64_t first_pte,unsigned pages)
{
    return air_boot.oem_revision>=6 && air_boot_buffer && air_boot.state==AIR_BOOT_CAPTURED &&
           air_boot.scanout.first_pte==first_pte && air_boot.scanout.pages==pages;
}

static void air_boot_inventory_report(void)
{
    if (air_boot.oem_revision<3 || !air_branch_selected()) return;
    console_printf("intel-efi-inventory: v=1 branch=%x gop=%u child=%u pci_driver=%u eg2_driver=%u\n",
        air_boot.display_branch,(uint64_t)air_boot.protocol_counts[AIR_BOOT_GOP],
        (uint64_t)air_boot.protocol_counts[AIR_BOOT_GOP_CHILD],
        (uint64_t)air_boot.protocol_counts[AIR_BOOT_PCI_DRIVER],
        (uint64_t)air_boot.protocol_counts[AIR_BOOT_EG2_DRIVER]);
    for (unsigned role=0;role<AIR_BOOT_PROTOCOL_ROLES;role++) {
        unsigned n=air_boot.protocol_counts[role];
        if (!n) continue;
        char encoded[4*((AIR_BOOT_PROTOCOL_LIMIT*16+2)/3)+1];
        entry_requester_base64((const uint8_t *)&air_boot.handle_protocol_ids[role],n*16,encoded);
        console_printf("intel-efi-handle-guids: v=1 role=%u data=%s\n",(uint64_t)role,encoded);
    }
    if (air_boot.oem_revision>=4) {
        const struct air_boot_bcs *b=&air_boot.bcs;
        console_printf("intel-efi-bcs-marker: v=1 branch=%x pte=%x expected=%x first=%x second=%x timeouts=%u status=%u\n",
            air_boot.display_branch,b->pte,(uint64_t)b->expected,(uint64_t)b->first,(uint64_t)b->second,
            (uint64_t)b->timeouts,(uint64_t)b->status);
    }
}

static void air_boot_report(void)
{
    console_printf("intel-efi-handoff: v=1 table=%u state=%u step=%u backing=%u drivers=%u children=%u protocols=%u files=%u ram=%x grants=0\n",
        (uint64_t)(air_boot.revision==1),(uint64_t)air_boot.state,(uint64_t)air_boot.step,(uint64_t)air_boot_buffer,
        (uint64_t)air_boot.driver_opens,(uint64_t)air_boot.child_opens,(uint64_t)air_boot.protocols,
        (uint64_t)air_boot.firmware_files,air_boot.ram);
    for (unsigned kind=0;kind<2;kind++) {
        unsigned count=kind?air_boot.firmware_files:air_boot.protocols;
        for (unsigned i=0;i<count;i++) {
            const uint8_t *id=kind?air_boot.driver_file_ids[i]:air_boot.protocol_ids[i];
            uint64_t lo,hi;
            __builtin_memcpy(&lo,id,8);
            __builtin_memcpy(&hi,id+8,8);
            console_printf("intel-efi-guid: v=1 kind=%u index=%u low=%x high=%x\n",(uint64_t)kind,(uint64_t)i,lo,hi);
        }
    }
    if (air_boot.state!=AIR_BOOT_CAPTURED) return;
    if (air_boot.oem_revision>=6)
        console_printf("intel-efi-scanout-checks: v=1 checks=%u\n",(uint64_t)air_boot_scanout_checks);
    console_printf("intel-efi-display: v=1 id=%x subsystem=%x mmio=%x aperture=%x framebuffer=%x bytes=%u plane=%x surface=%x\n",
        (uint64_t)air_boot.pci_id,(uint64_t)air_boot.subsystem,air_boot.mmio,air_boot.aperture,air_boot.framebuffer,
        air_boot.framebuffer_bytes,(uint64_t)air_boot.plane,(uint64_t)air_boot.surface);
    for (unsigned i=0;i<AIR_BOOT_PAGES;i++)
        console_printf("intel-efi-entry: v=1 slot=%u pte=%x\n",(uint64_t)AIR_BOOT_SLOT+i,air_boot.entries[i]);
}
