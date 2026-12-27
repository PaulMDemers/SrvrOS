#include <srvros/ext4_inspect.h>
/* The reference Air's Samsung controller has no Marvell shutdown quirks.
 * Publish only Ubuntu's partition, never a raw disk or an EFI device. */
static const struct block_gpt_expected air72_layout[] = {
    {{0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b},2048,AIR72_ROOT-1},
    {{0xaf,0x3d,0xc6,0x0f,0x83,0x84,0x72,0x47,0x8e,0x79,0x3d,0x69,0xd8,0x47,0x7d,0xe4},
     AIR72_ROOT,AIR72_ROOT+AIR72_ROOT_SECTORS-1}
};

static bool air72_controller(const struct pci_device *p) {
    if (!p || p->class_code != 1 || p->subclass != 6 || p->prog_if != 1) return false;
#ifdef SRVROS_AIR72_SSD_QEMU
    return p->bus == 0 && p->device == 31 && p->function == 2 &&
        p->vendor_id == 0x8086 && p->device_id == 0x2922;
#else
    return p->bus == 4 && !p->device && !p->function && p->revision == 1 &&
        p->vendor_id == 0x144d && p->device_id == 0xa801;
#endif
}

bool ahci_air72_platform(void) {
#ifdef SRVROS_AIR72_SSD_QEMU
    return air72_controller(pci_find_by_class(1,6));
#else
    return display_profile_is_air72_board();
#endif
}

static bool air72_identify(const uint8_t *id) {
    static const char model[] = "APPLE SSD SM0256G";
    return air_identify(id,model,sizeof(model)-1,AIR72_SECTORS) &&
        read_u16(id+212) == 0x6003;
}

static bool air72_partition_read(struct block_device *view, uint64_t offset, void *buf, uint64_t len) {
    struct ahci_disk *disk = view->private_data;
    return disk && disk->block == view && disk->air72 == AIR72_ROOT_READ &&
        !(offset % AHCI_IO_PAGE_BYTES) && len == AHCI_IO_PAGE_BYTES &&
        offset <= AIR72_ROOT_SECTORS*512 - len &&
        ahci_read(view,AIR72_ROOT*512 + offset,buf,len);
}

static bool air72_gpt(struct ahci_disk *disk) {
    static uint8_t primary[34*512], backup[33*512];
    for (unsigned i=0; i<67; i++) {
        uint64_t lba = i<34 ? i : AIR72_SECTORS-33+(i-34);
        uint8_t *dst = i<34 ? primary+i*512 : backup+(i-34)*512;
        if (timer_monotonic_us()-disk->probe_start_us >= AIR61_SSD_PROBE_US ||
            !air61_read_sector(disk,ATA_CMD_READ_DMA_EXT,lba)) return false;
        for (unsigned k=0; k<512; k++) dst[k]=disk->io_buffer[k];
    }
    return block_gpt_verify_pair512(primary,backup,AIR72_SECTORS,air72_layout,2);
}

static bool air72_system(struct ahci_disk *disk) {
    /* Bind the filesystem independently of the controller and partition.
     * This fingerprint only identifies the selected volume. */
#ifdef SRVROS_AIR72_SSD_QEMU
    static const char expected[]="8bf057819da026a2a66dbf766ff7afa201d1bcdd8ae848872eef432b1301d9ce";
#else
    static const char expected[]="62876e754870173deeaf02a021c9ced76b719883a185fc51ba25cc808276133c";
#endif
    /* Validate the first page before putting any handle in the registry. */
    static uint8_t page[AHCI_IO_PAGE_BYTES];
    struct block_device raw = {.private_data=disk};
    if (!ahci_read(&raw,AIR72_ROOT*512,page,sizeof(page))) return false;
    const uint8_t *sb=page+1024;
    char hash[65];
    air61_hash(sb+104,16,hash);
    for (unsigned i=0; i<64; i++) if (hash[i]!=expected[i]) return false;
    /* The lazy mount checks the superblock CRC, clean state, feature masks,
     * group descriptors and root inode before publishing anything. */
    return read_u16(sb+56)==0xef53 && read_u16(sb+24)==2 && !read_u16(sb+26) &&
        (read_u16(sb+92)&4) && (read_u16(sb+100)&0x400) &&
        (read_u16(sb+4) | ((uint64_t)read_u16(sb+6)<<16)) == AIR72_ROOT_SECTORS/8;
}

static struct ahci_port_trace air72_trace;

enum ahci_probe_result ahci_air72_open(struct block_device **out) {
    if (!out || !ahci_air72_platform() || hba || disk_count || block_find("airssd"))
        return AHCI_PROBE_REFUSED;
    *out=NULL;
    const struct pci_device *p=NULL;
    for (uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *candidate=pci_device_at(i);
        if (!air72_controller(candidate)) continue;
        if (p) return AHCI_PROBE_REFUSED;
        p=candidate;
    }
    if (!p) return AHCI_PROBE_REFUSED;
#ifndef SRVROS_AIR72_SSD_QEMU
    if (pci_read_config32(p,0x2c)!=0xa801144d || pci_read_config32(p,0x24)!=0xc1300000)
        return AHCI_PROBE_REFUSED;
#endif
    enum ahci_probe_result result=air_start(p,&air72_trace,true,true,AIR72_READ_ONLY,AIR62_EXT4_LAZY,NULL);
    if (result!=AHCI_PROBE_PASS) return result;

    struct ahci_disk *d=&disks[0];
    d->probe_start_us=timer_monotonic_us();
    const char *phase="identify";
    if (!air61_read_sector(d,ATA_CMD_IDENTIFY,0) || !air72_identify(d->io_buffer)) goto refuse;
    d->sectors=AIR72_SECTORS;
    d->flush_command=identify_flush_command(d->io_buffer);
    d->air72=AIR72_SMART;
    phase="smart";
    if (!ata_health_snapshot(d)) goto refuse;
    d->air72=AIR72_GPT;
    phase="gpt";
    if (!air72_gpt(d)) goto refuse;
    d->window=(struct ahci_read_window){AIR72_ROOT,AIR72_ROOT_SECTORS,8};
    d->air72=AIR72_ROOT_READ;
    phase="filesystem";
    if (!air72_system(d)) goto refuse;
    phase="registration";
    d->block=block_register("airssd",4096,AIR72_ROOT_SECTORS/8,air72_partition_read,NULL,d);
    if (!d->block || d->block->write || d->block->flush) goto refuse;
    d->air62_live=true;
    *out=d->block;
    console_write("air72-ssd: IDENTIFY and mirrored GPT verified, Ubuntu partition only\n");
    return AHCI_PROBE_PASS;
refuse:
    console_printf("air72-ssd: refused phase=%s\n",phase);
    d->air72=AIR72_CLOSED;
    return air61_retire(d,&air72_trace,AHCI_PROBE_REFUSED);
}

/* The registry remains read-only. The sole private writer leases the entire
 * partition. Arm DMA writes only after the clean ownership audit succeeds. */
static struct {
    struct block_device view;
    uint64_t lease, writes, flushes, verified;
} air72_data;

static bool air72_active(struct block_device *v) {
    struct ahci_disk *d=&disks[0];
    return v==&air72_data.view && air72_data.lease &&
        v->backing==d->block && d->air72==AIR72_ROOT_READ && !d->failed &&
        !d->busy && block_device_online(v);
}

static bool air72_data_read(struct block_device *v,uint64_t offset,void *buf,uint64_t len) {
    if (!buf || len!=4096 || offset%4096 || offset/4096>=AIR72_DATA_PAGES ||
        !air72_active(v)) return false;
    return air72_partition_read(v->backing,offset,buf,len);
}

static bool air72_commit(struct block_device *v,uint32_t page,const uint8_t *buf) {
    struct ahci_disk *d=&disks[0];
    struct ahci_request request;
    if (!d->air72_writable || !air72_active(v) || !begin_request(d,&request)) return false;
    bool ok=true;
    uint64_t lba=AIR72_ROOT+(uint64_t)page*8;
    if (buf) {
        d->air72_page=page;
        d->air72=AIR72_WRITE;
        for (unsigned i=0;i<4096;i++) d->io_buffer[i]=buf[i];
        ok=issue_command_locked(d,ATA_CMD_WRITE_DMA_EXT,lba,8,true,&request);
        if (ok) air72_data.writes++;
    }
    if (ok) {
        d->air72=AIR72_FLUSH;
        ok=issue_command_locked(d,d->flush_command,0,0,false,&request);
        if (ok) air72_data.flushes++;
    }
    if (ok && buf) {
        d->air72=AIR72_VERIFY;
        for (unsigned i=0;i<4096;i++) d->io_buffer[i]=~buf[i];
        ok=issue_command_locked(d,ATA_CMD_READ_DMA_EXT,lba,8,false,&request);
        for (unsigned i=0;ok && i<4096;i++) ok=d->io_buffer[i]==buf[i];
        if (ok) air72_data.verified++;
    }
    d->air72=AIR72_ROOT_READ;
    d->air72_page=0;
    if (!ok) {
        d->failed=true;
        block_invalidate(d->block);
        block_invalidate(v);
        console_write("air72-ssd: data commit failed, offline\n");
    }
    end_request(d,&request);
    return ok;
}

static bool air72_data_write(struct block_device *v,uint64_t offset,const void *buf,uint64_t len) {
    return buf && len==4096 && !(offset%4096) && offset/4096<AIR72_DATA_PAGES &&
        air72_commit(v,offset/4096,buf);
}

static bool air72_data_flush(struct block_device *v) {
    return air72_active(v) && (!air72_data.writes || air72_commit(v,0,NULL));
}

bool ahci_air72_mount_rw(struct block_device *root,const char *path) {
    struct ahci_disk *d=&disks[0];
    const char *s=d->health.status;
    if (!root || root!=d->block || root->write || root->flush || root->sync_view ||
        d->air72!=AIR72_ROOT_READ || !d->air62_live || d->busy || d->failed ||
        air72_data.lease || !d->flush_command || !s || s[0]!='o' || s[1]!='k' || s[2]) return false;
    struct block_device *v=&air72_data.view;
    *v=(struct block_device){.used=true,.name="airdata",.backing=root,
        .block_size=4096,.block_count=AIR72_DATA_PAGES,.read=air72_data_read,
        .write=air72_data_write,.flush=air72_data_flush};
    air72_data.lease=block_claim_raw(root,v);
    if (!air72_data.lease) return false;
    block_forget(root);
    if (!ext4_mount_large(path,v)) return false;
    d->air72_writable=true;
    root->sync_view=v;
    return true;
}

enum ahci_probe_result ahci_air72_stop(void) {
    struct ahci_disk *d=&disks[0];
    if (d->air72!=AIR72_ROOT_READ || !d->air62_live || d->busy) return AHCI_PROBE_UNSAFE;
    if (air72_data.lease) {
        if (!block_claim_release(air72_data.lease)) return AHCI_PROBE_UNSAFE;
        air72_data.lease=0;
        d->air72_writable=false;
        d->block->sync_view=NULL;
        block_forget(&air72_data.view);
        air72_data.view.used=false;
        console_printf("air72-ssd: writes=%u flushes=%u verified=%u\n",
            air72_data.writes,air72_data.flushes,air72_data.verified);
    }
    if (!block_claims_retired(d->block)) return AHCI_PROBE_UNSAFE;
    d->air72=AIR72_CLOSED;
    d->air62_live=false;
    enum ahci_probe_result result=air61_retire(d,&air72_trace,d->failed ? AHCI_PROBE_FAILED : AHCI_PROBE_PASS);
    const struct ahci_port_state *s=&air72_trace.states[AHCI_TRACE_RETIRED];
    if (!s->valid || s->ci || s->sact ||
        (s->cmd & (HBA_PORT_CMD_ST|HBA_PORT_CMD_CR|HBA_PORT_CMD_FRE|HBA_PORT_CMD_FR))) return AHCI_PROBE_UNSAFE;
    return result;
}
