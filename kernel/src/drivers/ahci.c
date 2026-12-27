#include <srvros/latency.h>
#include <srvros/ahci.h>
#include <srvros/display_profile.h>
#include "../air62_files.h"
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>
#include <srvros/timer.h>
#include <srvros/scheduler.h>
#include <srvros/sha256.h>

#include <stdbool.h>
#include <stdint.h>

/* Both captured Air6 units use the same SD0128F. */
#define AIR6_SSD_SECTORS UINT64_C(236978176)
#define AIR72_SECTORS UINT64_C(490234752)
#define AIR72_DATA_PAGES (AIR72_ROOT_SECTORS/8)
#define AIR72_ROOT UINT64_C(2203648)
#define AIR72_ROOT_SECTORS UINT64_C(488028160)
#define PCI_COMMAND 0x04
#define PCI_COMMAND_MEMORY_SPACE 0x0002
#define PCI_COMMAND_BUS_MASTER 0x0004

#define AHCI_BAR 5
#define AHCI_MMIO_VIRTUAL 0xffffc001f2000000ull
#define AHCI_MMIO_PAGES 4
#define AHCI_MAX_PORTS 8
#define AHCI_SECTOR_SIZE 512
#define AHCI_IO_PAGE_BYTES 4096
#define AIR61_SSD_PROBE_US UINT64_C(5000000)
#define AIR61_SCRATCH_LBA UINT64_C(600000)
#define AIR61_SCRATCH_PAGE_SECTORS (AHCI_IO_PAGE_BYTES / AHCI_SECTOR_SIZE)
#define AIR61_WORK_LBA UINT64_C(228587520)
#define AIR61_WORK_SECTORS UINT64_C(8388608)
#define AIR61_WORK_GUARDS_LBA (AIR61_WORK_LBA + 2048)

#define HBA_GHC_AHCI_ENABLE (1u << 31)

#define HBA_PORT_CMD_ST (1u << 0)
#define HBA_PORT_CMD_FRE (1u << 4)
#define HBA_PORT_CMD_FR (1u << 14)
#define HBA_PORT_CMD_CR (1u << 15)
#define HBA_PORT_IS_PRCS (1u << 22)
#define HBA_PORT_IS_TFES (1u << 30)
#define HBA_PORT_DET_MASK 0xfu
#define HBA_PORT_DET_RESET 1u
#define FIS_TYPE_REG_D2H 0x34u

#define SATA_SIG_ATA 0x00000101u
#define FIS_TYPE_REG_H2D 0x27
#define ATA_CMD_SMART 0xb0
#define SMART_RETURN_STATUS 0xda
#define SMART_READ_DATA 0xd0
#define ATA_CMD_IDENTIFY 0xec
#define ATA_CMD_READ_DMA_EXT 0x25
#define ATA_CMD_WRITE_DMA_EXT 0x35
#define ATA_CMD_FLUSH_CACHE 0xe7
#define ATA_CMD_FLUSH_CACHE_EXT 0xea
#define ATA_STATUS_NOT_READY 0xa9u /* BSY, DF, DRQ, ERR */
#define AHCI_COMMAND_TIMEOUT_US 2000000ull
#ifndef AHCI_SERVICE_LIMIT
#define AHCI_SERVICE_LIMIT 4096
#endif
#ifndef AHCI_POLL_LIMIT
#define AHCI_POLL_LIMIT 100000000ull
#endif

struct hba_port {
    uint32_t clb;
    uint32_t clbu;
    uint32_t fb;
    uint32_t fbu;
    uint32_t is;
    uint32_t ie;
    uint32_t cmd;
    uint32_t reserved0;
    uint32_t tfd;
    uint32_t sig;
    uint32_t ssts;
    uint32_t sctl;
    uint32_t serr;
    uint32_t sact;
    uint32_t ci;
    uint32_t sntf;
    uint32_t fbs;
    uint32_t reserved1[11];
    uint32_t vendor[4];
} __attribute__((packed));

struct hba_memory {
    uint32_t cap;
    uint32_t ghc;
    uint32_t is;
    uint32_t pi;
    uint32_t vs;
    uint32_t ccc_ctl;
    uint32_t ccc_pts;
    uint32_t em_loc;
    uint32_t em_ctl;
    uint32_t cap2;
    uint32_t bohc;
    uint8_t reserved[0xa0 - 0x2c];
    uint8_t vendor[0x100 - 0xa0];
    struct hba_port ports[32];
} __attribute__((packed));

struct hba_command_header {
    uint16_t flags;
    uint16_t prdt_length;
    uint32_t prdbc;
    uint32_t ctba;
    uint32_t ctbau;
    uint32_t reserved[4];
} __attribute__((packed));

struct hba_prdt_entry {
    uint32_t dba;
    uint32_t dbau;
    uint32_t reserved;
    uint32_t dbc_i;
} __attribute__((packed));

struct hba_command_table {
    uint8_t cfis[64];
    uint8_t acmd[16];
    uint8_t reserved[48];
    struct hba_prdt_entry prdt[1];
} __attribute__((packed));

/* Slot zero, one IOC descriptor, READ DMA EXT only. Never reuse a
 * preceding transfer's evidence for a new request or a short DMA. */
#define AIR62_READ_IRQS ((1u << 5) | 1u) /* DPS and DHRS */
struct air62_completion {
    uint64_t command, lba, us, clb, fb;
    uint32_t sequence, sectors, prdbc, before_is, is, tfd, serr, ci, sact, d2h;
    uint32_t prior_is, prior_serr, before_serr, before_ssts, before_tfd, before_sig;
    uint32_t before_cmd, before_ci, before_sact, ssts, sig;
    bool complete;
};

/* A read capability covers whole filesystem blocks inside one validated
 * partition. A request must fit one block and one DMA page. */
struct ahci_read_window { uint64_t first, count; unsigned unit; };
struct ahci_read_stats { uint64_t commands, bytes, total_us, max_us, errors; };
struct ata_health {
    const char *status;
    uint8_t pending;
    unsigned count;
    struct { uint64_t raw; uint8_t id, current, worst; } attributes[30];
};

enum air72_phase {
    AIR72_OFF, AIR72_IDENTIFY, AIR72_SMART, AIR72_GPT, AIR72_ROOT_READ,
    AIR72_WRITE, AIR72_FLUSH, AIR72_VERIFY, AIR72_CLOSED
};

struct ahci_disk {
    enum air72_phase air72;
    bool air72_writable;
    uint32_t air72_page;
    struct ahci_read_window window;
    struct ahci_read_stats stats;
    struct ata_health health;
    struct block_device *block;
    bool probe_partition;
    bool air62_read_only, air62_live, air62_partition_reads;
    bool air62_efi_reads;
    bool air62_fs_active;
    enum air62_view air62_view;
    unsigned walk_commands;
    unsigned file_index, file_run, file_offset, file_commands;
    bool air62_super_read;
    bool air62_unsafe, terminal_reset;
    struct air62_completion last_read;
    ahci_view_check_fn check_view;
    const uint8_t *probe_primary;
    bool scratch_armed;
    uint8_t scratch_writes, scratch_flushes;
    uint64_t scratch_lba;
    bool used;
    bool failed;
    bool busy;
    uint8_t flush_command;
    volatile struct hba_port *port;
    uint8_t port_index;
    char name[8];
    uint64_t sectors;
    uint64_t probe_start_us;
    uint64_t command_list_phys;
    uint64_t fis_phys;
    uint64_t command_table_phys;
    uint64_t io_buffer_phys;
    struct hba_command_header *command_list;
    struct hba_command_table *command_table;
    uint8_t *io_buffer;
};

enum ahci_trace_phase {
    AHCI_TRACE_FIRMWARE, AHCI_TRACE_BEFORE_STOP, AHCI_TRACE_AFTER_STOP,
    AHCI_TRACE_BUFFERS, AHCI_TRACE_FIS_ENABLED, AHCI_TRACE_RESET_ASSERTED,
    AHCI_TRACE_RESET_RELEASED, AHCI_TRACE_RESET_RETURN, AHCI_TRACE_ENGINE_STARTED,
    AHCI_TRACE_IDENTIFY_RETURN, AHCI_TRACE_RETIRED, AHCI_TRACE_COUNT
};

struct ahci_port_state {
    bool valid, fis_valid;
    uint8_t port;
    uint64_t us, clb, fb;
    uint32_t ghc, cmd, tfd, sig, ssts, sctl, serr, is, ci, sact;
    uint32_t pio, d2h, sdb;
};

struct ahci_port_trace {
    bool ghc_valid;
    uint32_t firmware_ghc;
    const char *reset_result;
    unsigned reset_attempts;
    uint64_t reset_hold_us, reset_wait_us;
    struct ahci_port_state states[AHCI_TRACE_COUNT];
};

static volatile struct hba_memory *hba;
static uint64_t hba_physical;
static unsigned ahci_mmio_pages = AHCI_MMIO_PAGES;
static struct ahci_disk disks[AHCI_MAX_PORTS];
static struct ahci_disk *polled_disk;
static uint64_t disk_count;
static uint64_t commands_issued, service_windows, busy_rejects, failed_commands;
static uint64_t last_service_us;
struct ahci_request { uint64_t flags; bool services; };

static void zero_memory(void *address, uint64_t size) {
    uint8_t *bytes = address;
    for (uint64_t i = 0; i < size; i++) {
        bytes[i] = 0;
    }
}

static uint16_t read_u16(const uint8_t *data) {
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint64_t read_identify_lba_count(const uint8_t *identify) {
    uint64_t sectors =
        (uint64_t)read_u16(identify + 200) |
        ((uint64_t)read_u16(identify + 202) << 16) |
        ((uint64_t)read_u16(identify + 204) << 32) |
        ((uint64_t)read_u16(identify + 206) << 48);
    if (sectors != 0) {
        return sectors;
    }

    return (uint64_t)read_u16(identify + 120) |
        ((uint64_t)read_u16(identify + 122) << 16);
}

static uint64_t irq_save(void) {
#ifdef SRVROS_AHCI_HOST_TEST
    return 0;
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}

static void irq_restore(uint64_t flags) {
#ifdef SRVROS_AHCI_HOST_TEST
    (void)flags;
#else
    if ((flags & (1ull << 9)) != 0) {
        __asm__ volatile ("sti" : : : "memory");
    }
#endif
}

static bool stop_commands(volatile struct hba_port *port) {
    port->cmd &= ~HBA_PORT_CMD_ST;
    for (uint64_t limit = 1000000; (port->cmd & HBA_PORT_CMD_CR) != 0 && limit > 0; limit--) {
        __asm__ volatile ("pause");
    }
    return !(port->cmd & HBA_PORT_CMD_CR);
}

static bool stop_fis(volatile struct hba_port *port) {
    port->cmd &= ~HBA_PORT_CMD_FRE;
    for (uint64_t limit = 1000000; (port->cmd & HBA_PORT_CMD_FR) != 0 && limit > 0; limit--) {
        __asm__ volatile ("pause");
    }
    return (port->cmd & HBA_PORT_CMD_FR) == 0;
}

static bool stop_port(volatile struct hba_port *port) {
    return stop_commands(port) && stop_fis(port);
}

/* AHCI received-FIS area, section 4.2.1. Sample only the first dword
 * of each status FIS, in the page owned and programmed by this driver. */
static uint32_t fis_status(const volatile uint32_t *fis, unsigned byte_offset) {
    return fis[byte_offset / sizeof(*fis)];
}

static void trace_owned_fis(struct ahci_port_state *s, const struct ahci_disk *disk) {
    if (!disk || !disk->fis_phys || s->fb != disk->fis_phys) return;
    const volatile uint32_t *fis = pmm_phys_to_virt(disk->fis_phys);
    __asm__ volatile ("mfence" : : : "memory");
    s->pio = fis_status(fis, 0x20);
    s->d2h = fis_status(fis, 0x40);
    s->sdb = fis_status(fis, 0x58);
    s->fis_valid = true;
}

static void trace_port(struct ahci_port_trace *trace, enum ahci_trace_phase phase,
    volatile struct hba_port *port, uint8_t index, const struct ahci_disk *disk) {
    if (!trace) return;
    struct ahci_port_state *s = &trace->states[phase];
    *s = (struct ahci_port_state){
        .valid = true, .port = index, .us = timer_monotonic_us(), .ghc = hba->ghc,
        .cmd = port->cmd, .tfd = port->tfd, .sig = port->sig, .ssts = port->ssts,
        .sctl = port->sctl, .serr = port->serr, .is = port->is, .ci = port->ci,
        .sact = port->sact, .clb = port->clb | ((uint64_t)port->clbu << 32),
        .fb = port->fb | ((uint64_t)port->fbu << 32),
    };
    trace_owned_fis(s, disk);
}

static void enable_fis(struct ahci_disk *disk, struct ahci_port_trace *trace) {
    volatile struct hba_port *port = disk->port;
    port->cmd |= HBA_PORT_CMD_FRE;
    trace_port(trace, AHCI_TRACE_FIS_ENABLED, port, disk->port_index, disk);
}

static void start_port(struct ahci_disk *disk, struct ahci_port_trace *trace) {
    volatile struct hba_port *port = disk->port;
    port->cmd |= HBA_PORT_CMD_ST;
    trace_port(trace, AHCI_TRACE_ENGINE_STARTED, port, disk->port_index, disk);
}

static bool port_present(volatile struct hba_port *port) {
    uint32_t det = port->ssts & 0xf;
    uint32_t ipm = (port->ssts >> 8) & 0xf;
    return det == 3 && ipm == 1 && port->sig == SATA_SIG_ATA;
}

static bool allocate_port_memory(struct ahci_disk *disk) {
    /* These addresses have not been published to the controller. Roll back
     * only this attempt; timeout-owned backing follows the pinned policy. */
    uint64_t pages[4]={0};
    for(unsigned i=0;i<4;i++) {
        pages[i]=pmm_alloc_frame_tagged(PMM_FRAME_DMA);
        if(!pages[i]) {
            while(i)pmm_free_frame(pages[--i]);
            return false;
        }
    }
    disk->command_list_phys=pages[0];disk->fis_phys=pages[1];
    disk->command_table_phys=pages[2];disk->io_buffer_phys=pages[3];

    disk->command_list = pmm_phys_to_virt(disk->command_list_phys);
    disk->command_table = pmm_phys_to_virt(disk->command_table_phys);
    disk->io_buffer = pmm_phys_to_virt(disk->io_buffer_phys);
    zero_memory(disk->command_list, 4096);
    zero_memory((void *)pmm_phys_to_virt(disk->fis_phys), 4096);
    zero_memory(disk->command_table, 4096);
    zero_memory(disk->io_buffer, 4096);
    return true;
}

static bool ensure_mmio_mapping(void) {
    if (hba_physical == 0) {
        return false;
    }

    for (uint64_t i = 0; i < ahci_mmio_pages; i++) {
        uint64_t virtual_address = AHCI_MMIO_VIRTUAL + i * 4096;
        uint64_t translated = 0;
        if (vmm_virt_to_phys(virtual_address, &translated)) {
            continue;
        }

        if (!vmm_map_page(virtual_address,
                hba_physical + i * 4096,
                VMM_PAGE_WRITABLE | VMM_PAGE_CACHE_DISABLE)) {
            console_write("ahci: mmio remap failed\n");
            return false;
        }
    }

    return true;
}

static bool begin_request(struct ahci_disk *disk, struct ahci_request *request) {
    request->flags = irq_save();
    if (disk == NULL || disk->failed || disk->busy) {
        if (disk != NULL && disk->busy) busy_rejects++;
        irq_restore(request->flags);
        return false;
    }
    if (polled_disk) {
        if (disk != polled_disk) {
            irq_restore(request->flags);
            return false;
        }
        request->services = false;
        disk->busy = true;
        return true;
    }
    request->services = scheduler_io_begin();
    /* A service callback may not start storage work on another disk either. */
    if (!request->services && scheduler_io_active()) {
        busy_rejects++;
        irq_restore(request->flags);
        return false;
    }
    disk->busy = true;
    return true;
}

static void end_request(struct ahci_disk *disk, const struct ahci_request *request) {
    disk->busy = false;
    if (request->services) scheduler_io_end();
    irq_restore(request->flags);
}

static bool service_wait(const struct ahci_request *request, uint64_t caller_space) {
    if (!request->services) return false;
    /* Never context-switch with a temporary CR3: the scheduler records the
     * caller's normal address space, and restores that space when it resumes. */
    latency_leave(LATENCY_AHCI);
    vmm_switch_address_space(caller_space);
    bool yielded = scheduler_io_yield();
    if (yielded) service_windows++;
    vmm_switch_address_space(vmm_kernel_address_space());
    last_service_us = timer_monotonic_us();
    latency_enter(LATENCY_AHCI);
    return yielded;
}

/* Physical Air6,2 Ubuntu layout. Do not derive DMA permissions from
 * unverified descriptors, inode numbers or extents supplied by the disk. */
static bool air62_metadata_read(uint64_t lba, uint16_t sectors, enum air62_view view) {
    if (lba < 618496 || lba >= 236978110) return false;
    uint64_t sector = lba - 618496;
    if (sectors == 1) {
        if ((sector >= 8 && sector < 8 + 113) || sector == 8576) return true;
        if (view == AIR62_EXT4_RANGES)
            return sector == 75497728 || sector == 75497734 || sector == 79708221 || sector == 79708222;
        if (sector == 125829376) return true;
        if (view == AIR62_EXT4_WALK) return sector == 125829379 || sector == 130024574;
        for (unsigned i = 0; i < AIR62_FILE_COUNT; i++)
            if (sector == air62_files[i].inode_sector) return true;
        return sector == 125829380 || sector == 130024646;
    }
    if (sectors != 8 || sector % 8) return false;
    uint64_t block = sector / 8;
    /* Each 16-group flex packs the block and inode bitmaps together.
     * Flex zero follows the reserved GDT. The last flex has six groups. */
    uint64_t flex = block / 524288;
    uint64_t start = flex ? flex * 524288 : 1040;
    if (flex <= 56 && block >= start && block - start < (flex == 56 ? 12u : 32u)) return true;
    if (block == 9264) return true;
    if (view == AIR62_EXT4_RANGES)
        return block == 9445408 || block == 16101970 || block == 27785695;
    if (block == 15736864) return true;
    if (view == AIR62_EXT4_WALK) return block == 15736871 || block == 16261546;
    return block == 15736873 || block == 15912959 || block == 15921823 || block == 16261605;
}

/* The 32-sector cache may retain only a suffix of a directory when
 * the next selected path revisits it. Accept a miss run only inside one
 * already permitted 4 KiB block. Inode and descriptor reads remain exact. */
static bool air62_browse_metadata(uint64_t lba, uint16_t sectors) {
    if (!sectors || sectors > 8 || lba < 618496 || lba >= 236978110) return false;
    if (sectors == 1 && (air62_metadata_read(lba, 1, AIR62_EXT4_FILES) ||
                         air62_metadata_read(lba, 1, AIR62_EXT4_RANGES))) return true;
    unsigned offset = (unsigned)(lba & 7);
    if (sectors > 8 - offset) return false;
    uint64_t first = lba - offset;
    return air62_metadata_read(first, 8, AIR62_EXT4_FILES) ||
           air62_metadata_read(first, 8, AIR62_EXT4_RANGES);
}

/* Only the next sectors of the selected file, rounded to its last sector.
 * Each file is consumed once. Refuse padding blocks and any cross-file DMA. */
static bool air62_file_read(struct ahci_disk *disk, uint64_t lba, uint16_t sectors) {
    if (disk->file_index >= AIR62_FILE_COUNT || !sectors || sectors > 8) return false;
    const struct air62_file *targets = disk->air62_view == AIR62_EXT4_RANGES ? air62_ranges : air62_files;
    const struct air62_file *file = &targets[disk->file_index];
    if (disk->file_run >= file->count) return false;
    const struct air62_extent *run = &file->runs[disk->file_run];
    unsigned total = (file->bytes + 511) / 512 - run->logical * 8;
    if (total > run->blocks * 8) total = run->blocks * 8;
    if (lba != 618496ull + run->physical * 8ull + disk->file_offset ||
        disk->file_offset + sectors > total) return false;
    disk->file_offset += sectors;
    if (disk->file_offset == total) {
        disk->file_offset = 0;
        if (++disk->file_run == file->count) {
            disk->file_index++;
            disk->file_run = 0;
        }
    }
    disk->file_commands++;
    return true;
}

/* The session can revisit any part of an approved file. Never admit a
 * command spanning an extent end, EOF, a hole, or metadata after mount. */
static bool air62_browse_read(uint64_t lba, uint16_t sectors) {
    if (!sectors || sectors > 8 || lba < 618496) return false;
    for (unsigned set = 0; set < 2; set++) {
        const struct air62_file *files = set ? air62_ranges : air62_files;
        for (unsigned i = 0; i < AIR62_FILE_COUNT; i++) {
            const struct air62_file *f = &files[i];
            for (unsigned j = 0; j < f->count; j++) {
                const struct air62_extent *run = &f->runs[j];
                uint64_t start = 618496ull + run->physical * 8ull;
                unsigned n = (f->bytes + 511) / 512 - run->logical * 8;
                if (n > run->blocks * 8) n = run->blocks * 8;
                if (lba >= start && sectors <= n && lba - start <= n - sectors) return true;
            }
        }
    }
    return false;
}

static bool read_window_allows(struct ahci_read_window w, uint64_t lba, uint16_t sectors) {
    return w.unit && w.unit <= AHCI_IO_PAGE_BYTES / AHCI_SECTOR_SIZE &&
        w.count && w.count % w.unit == 0 && w.first <= UINT64_MAX - w.count &&
        sectors && sectors <= w.unit && lba >= w.first && lba - w.first <= w.count - sectors &&
        (lba - w.first) % w.unit + sectors <= w.unit;
}

static bool bind_read_window(struct ahci_read_window *w, const struct block_device *view,
                             uint64_t blocks, unsigned block_bytes) {
    if (!view || view->write || view->flush || view->block_size != AHCI_SECTOR_SIZE ||
        view->backing_offset % AHCI_SECTOR_SIZE || !blocks || !block_bytes ||
        block_bytes % AHCI_SECTOR_SIZE || block_bytes > AHCI_IO_PAGE_BYTES) return false;
    unsigned unit = block_bytes / AHCI_SECTOR_SIZE;
    if (blocks > view->block_count / unit) return false;
    struct ahci_read_window candidate = {view->backing_offset / AHCI_SECTOR_SIZE,blocks*unit,unit};
    if (!read_window_allows(candidate,candidate.first,unit)) return false;
    *w = candidate;
    return true;
}

static bool air62_partition_read(uint64_t lba,uint16_t sectors) {
    return read_window_allows((struct ahci_read_window){618496,29544951ull*8,8},lba,sectors);
}

static bool live_read_allowed(const struct ahci_disk *d, uint64_t lba, uint16_t sectors) {
    if (d->air62_view == AIR62_EXT4_LAZY)
        return read_window_allows(d->window,lba,sectors);
    return air62_partition_read(lba,sectors);
}

static bool browse_view(enum air62_view view) {
    return view == AIR62_EXT4_BROWSE || view == AIR62_EXT4_LAZY;
}

/* These checks run at the last common point before building a command FIS.
 * After admission the only addressable media is the validated Linux partition. */
static bool air72_allowed(const struct ahci_disk *d, uint8_t command, uint64_t lba,
                          uint16_t sectors, bool write) {
    if (!d->air62_read_only || !d->probe_partition || d->scratch_armed || d->failed) return false;
    if (d->air72 == AIR72_WRITE || d->air72 == AIR72_FLUSH || d->air72 == AIR72_VERIFY) {
        if (!d->air72_writable || !d->air62_live || !d->busy ||
            (d->flush_command != ATA_CMD_FLUSH_CACHE_EXT && d->flush_command != ATA_CMD_FLUSH_CACHE))
            return false;
        if (d->air72 == AIR72_FLUSH)
            return !write && command == d->flush_command && !lba && !sectors;
        if (d->air72_page>=AIR72_DATA_PAGES ||
            lba != AIR72_ROOT+(uint64_t)d->air72_page*8 || sectors != 8 ||
            lba > AIR72_ROOT + AIR72_ROOT_SECTORS - 8 || !read_window_allows(d->window,lba,sectors))
            return false;
        return d->air72 == AIR72_WRITE ? write && command == ATA_CMD_WRITE_DMA_EXT :
                                        !write && command == ATA_CMD_READ_DMA_EXT;
    }
    if (write) return false;
    switch (d->air72) {
    case AIR72_IDENTIFY:
        return command == ATA_CMD_IDENTIFY && !lba && !sectors;
    case AIR72_GPT:
        return command == ATA_CMD_READ_DMA_EXT && sectors == 1 &&
            (lba < 34 || (lba >= AIR72_SECTORS - 33 && lba < AIR72_SECTORS));
    case AIR72_ROOT_READ:
        return command == ATA_CMD_READ_DMA_EXT && sectors == 8 && read_window_allows(d->window,lba,sectors);
    default:
        return false;
    }
}

static bool smart_allowed(const struct ahci_disk *d, uint64_t lba, uint16_t sectors, bool write) {
    return (!d->air72 || d->air72 == AIR72_SMART) &&
        d->air62_read_only && d->air62_view == AIR62_EXT4_LAZY && d->probe_partition &&
        !d->air62_live && !d->air62_fs_active && !d->air62_efi_reads && !d->block &&
        !d->scratch_armed && !write && !lba &&
        ((d->health.pending == SMART_RETURN_STATUS && !sectors) ||
         (d->health.pending == SMART_READ_DATA && sectors == 1));
}

#ifdef SRVROS_AHCI_QEMU_VERIFY
static bool vm_allowed(struct ahci_disk *, uint8_t, uint64_t, uint16_t, bool);
#endif
static bool issue_command_locked(struct ahci_disk *disk, uint8_t command, uint64_t lba,
    uint16_t sectors, bool write, const struct ahci_request *request) {
    if (disk->air62_partition_reads) disk->last_read = (struct air62_completion){0};
#ifdef SRVROS_AHCI_QEMU_VERIFY
    if (!vm_allowed(disk, command, lba, sectors, write)) return false;
#endif
    bool smart = command == ATA_CMD_SMART;
    if (smart) {
        if (!smart_allowed(disk,lba,sectors,write)) return false;
    } else if (disk->air72) {
        if (!air72_allowed(disk,command,lba,sectors,write)) return false;
    } else if (disk->air62_read_only) {
        bool identify = command == ATA_CMD_IDENTIFY && !sectors && !lba;
        bool raw = sectors == 1 && (lba < 34 ||
            (lba >= AIR6_SSD_SECTORS - 33 && lba < AIR6_SSD_SECTORS) || lba == 4096);
        bool efi = disk->probe_partition && disk->air62_efi_reads && sectors == 8 &&
            (lba == 4096 || lba == 4128 || lba == 4136 || lba == 618488);
        if (disk->air62_live) {
            if (write || command != ATA_CMD_READ_DMA_EXT ||
                !(disk->air62_partition_reads ? live_read_allowed(disk,lba,sectors) :
                                                air62_browse_read(lba,sectors))) return false;
            disk->file_commands++;
        } else if (disk->air62_fs_active && disk->air62_view != AIR62_EFI) {
            if (write || command != ATA_CMD_READ_DMA_EXT) return false;
            if (!disk->air62_super_read) {
                if (lba != 618498 || sectors != 2) return false;
                disk->air62_super_read = true;
            } else {
                bool files = disk->air62_view == AIR62_EXT4_FILES || disk->air62_view == AIR62_EXT4_RANGES;
                bool browse = browse_view(disk->air62_view);
                if ((!files && !browse && disk->air62_view != AIR62_EXT4_WALK) ||
                    disk->walk_commands + disk->file_commands >= 3000) return false;
                if (disk->air62_view == AIR62_EXT4_LAZY) {
                    if (!read_window_allows(disk->window,lba,sectors)) return false;
                    disk->walk_commands++;
                } else if (browse ? air62_browse_metadata(lba, sectors) :
                             air62_metadata_read(lba, sectors, disk->air62_view)) disk->walk_commands++;
                else if (!files || !air62_file_read(disk, lba, sectors)) return false;
            }
        } else if (disk->air62_fs_active) {
            /* The temporary filesystem phase replaces the raw allowlist.
             * Bound the entire DMA, including the final sector, to the ESP. */
            if (write || command != ATA_CMD_READ_DMA_EXT || !disk->air62_efi_reads ||
                !sectors || sectors > AHCI_IO_PAGE_BYTES / AHCI_SECTOR_SIZE ||
                lba < 4096 || lba >= 618496 || sectors > 618496 - lba) return false;
        } else if (write || !(identify || (command == ATA_CMD_READ_DMA_EXT && (raw || efi)))) return false;
    }
    bool scratch_operation = !smart && !disk->air72 && disk->probe_partition &&
        (write || (command != ATA_CMD_IDENTIFY && command != ATA_CMD_READ_DMA_EXT));
    if (scratch_operation) {
        if (!disk->scratch_armed || (disk->scratch_lba != AIR61_SCRATCH_LBA &&
            disk->scratch_lba != AIR61_WORK_GUARDS_LBA) ||
            timer_monotonic_us() - disk->probe_start_us >= AIR61_SSD_PROBE_US)
            return false;
        if (write) {
            if (command != ATA_CMD_WRITE_DMA_EXT || sectors != 1 ||
                disk->scratch_writes >= AIR61_SCRATCH_PAGE_SECTORS ||
                lba != disk->scratch_lba + AIR61_SCRATCH_PAGE_SECTORS + disk->scratch_writes)
                return false;
        } else if (!disk->flush_command || command != disk->flush_command || sectors || lba ||
                   disk->scratch_writes != AIR61_SCRATCH_PAGE_SECTORS || disk->scratch_flushes) {
            return false;
        }
    }
    latency_enter(LATENCY_AHCI);
    uint64_t previous_address_space = vmm_current_address_space();
    uint64_t kernel_address_space = vmm_kernel_address_space();
    bool switched_address_space = previous_address_space != kernel_address_space;
    bool success = false;
    const char *phase = "ready", *reason = "task-file";
    uint64_t elapsed_us = 0, spins = 0, windows = 0;

    if (switched_address_space) {
        vmm_switch_address_space(kernel_address_space);
    }
    if (!ensure_mmio_mapping()) {
        goto out;
    }

    volatile struct hba_port *port = disk->port;
    struct hba_command_header *header = &disk->command_list[0];
    struct hba_command_table *table = disk->command_table;
    uint32_t byte_count = command == ATA_CMD_IDENTIFY ? AHCI_SECTOR_SIZE :
        (uint32_t)sectors * AHCI_SECTOR_SIZE;

    zero_memory(header, sizeof(*header));
    zero_memory(table, sizeof(*table));

    header->flags = 5 | (write ? (1u << 6) : 0);
    header->prdt_length = byte_count ? 1 : 0;
    header->ctba = (uint32_t)(disk->command_table_phys & 0xffffffffu);
    header->ctbau = (uint32_t)(disk->command_table_phys >> 32);

    table->prdt[0].dba = (uint32_t)(disk->io_buffer_phys & 0xffffffffu);
    table->prdt[0].dbau = (uint32_t)(disk->io_buffer_phys >> 32);
    table->prdt[0].dbc_i = byte_count ? (byte_count - 1) | (1u << 31) : 0;

    uint8_t *fis = table->cfis;
    fis[0] = FIS_TYPE_REG_H2D;
    fis[1] = 1u << 7;
    fis[2] = command;
    fis[4] = (uint8_t)lba;
    fis[5] = (uint8_t)(lba >> 8);
    fis[6] = (uint8_t)(lba >> 16);
    fis[7] = 1u << 6;
    fis[8] = (uint8_t)(lba >> 24);
    fis[9] = (uint8_t)(lba >> 32);
    fis[10] = (uint8_t)(lba >> 40);
    fis[12] = (uint8_t)sectors;
    fis[13] = (uint8_t)(sectors >> 8);
    if (smart) {
        fis[3] = disk->health.pending;
        fis[5] = 0x4f;
        fis[6] = 0xc2;
        fis[7] = 0;
        if (!disk->fis_phys || !disk->command_list_phys || port->ci || port->sact || (port->tfd & ATA_STATUS_NOT_READY) ||
            port->is & HBA_PORT_IS_TFES || port->serr || port->sig != SATA_SIG_ATA ||
            (port->fb | ((uint64_t)port->fbu << 32)) != disk->fis_phys ||
            (port->clb | ((uint64_t)port->clbu << 32)) != disk->command_list_phys) {
            reason = "smart-state";
            goto failed;
        }
    }

    /* Preserve diagnostics on both sides of the existing PxIS acknowledgement.
     * The PHY change can remain asserted while its SERR bits are latched. */
    if (disk->air62_partition_reads) {
        disk->last_read.prior_is = port->is;
        disk->last_read.prior_serr = port->serr;
    }
    port->is = 0xffffffffu;
#ifdef SRVROS_AHCI_HOST_TEST
    port->is = disk->air62_partition_reads && (port->serr & (1u << 16)) ?
        disk->last_read.prior_is & HBA_PORT_IS_PRCS : 0;
#endif
    uint64_t start = timer_monotonic_us();
    uint64_t window_progress_us = start;
    while ((port->tfd & 0x88) != 0) {
        if (++spins >= AHCI_POLL_LIMIT) { reason = "poll-limit"; goto ready_bound; }
        if ((elapsed_us = timer_monotonic_us() - start) >= AHCI_COMMAND_TIMEOUT_US) {
            reason = "deadline"; goto ready_bound;
        }
        /* Bound consecutive service turns without clock progress, without
         * shortening the normal deadline when a healthy clock advances. */
        if ((spins & 63) == 0 && service_wait(request, previous_address_space)) {
            if (last_service_us != window_progress_us) {
                window_progress_us = last_service_us;
                windows = 0;
            } else if (++windows >= AHCI_SERVICE_LIMIT) { reason = "service-limit"; goto ready_bound; }
        }
        __asm__ volatile ("pause");
        continue;
ready_bound:
        /* Hardware may become ready during the clock read or service turn.
         * A stale loop-entry observation must not quarantine a ready port. */
        if (port->tfd & 0x88) goto failed;
        break;
    }

    /* Publish DMA descriptors before ringing the command doorbell. */
    __asm__ volatile ("mfence" : : : "memory");
    phase = "completion";
    if (disk->air62_partition_reads) {
        struct air62_completion *r = &disk->last_read;
        r->before_cmd = port->cmd;
        r->before_sig = port->sig;
        r->before_ssts = port->ssts;
        r->before_tfd = port->tfd;
        r->before_serr = port->serr;
        r->before_is = port->is;
        r->before_ci = port->ci;
        r->before_sact = port->sact;
        if (r->before_ci || r->before_sact || (r->before_is & HBA_PORT_IS_TFES) ||
            (r->before_tfd & ATA_STATUS_NOT_READY)) {
            reason = "pre-command-state";
            goto failed;
        }
    }
    if (disk->air72 && (port->ci || port->sact || port->serr ||
        (port->is & HBA_PORT_IS_TFES) || (port->tfd & ATA_STATUS_NOT_READY) ||
        port->sig != SATA_SIG_ATA ||
        (port->fb | ((uint64_t)port->fbu << 32)) != disk->fis_phys ||
        (port->clb | ((uint64_t)port->clbu << 32)) != disk->command_list_phys)) {
        reason = "air72-pre-command";
        goto failed;
    }
    port->ci = 1;
    commands_issued++;
    if (scratch_operation) {
        if (write) disk->scratch_writes++;
        else disk->scratch_flushes++;
    }
    start = timer_monotonic_us();
    spins = 0;
    elapsed_us = windows = 0;
    window_progress_us = start;
    while ((port->ci & 1) != 0) {
        if (port->is & HBA_PORT_IS_TFES) { reason = "task-file"; goto failed; }
        if (++spins >= AHCI_POLL_LIMIT) { reason = "poll-limit"; goto completion_bound; }
        if ((elapsed_us = timer_monotonic_us() - start) >= AHCI_COMMAND_TIMEOUT_US) {
            reason = "deadline"; goto completion_bound;
        }
        /* Bound consecutive service turns without clock progress, without
         * shortening the normal deadline when a healthy clock advances. */
        if ((spins & 63) == 0 && service_wait(request, previous_address_space)) {
            if (last_service_us != window_progress_us) {
                window_progress_us = last_service_us;
                windows = 0;
            } else if (++windows >= AHCI_SERVICE_LIMIT) { reason = "service-limit"; goto completion_bound; }
        }
        __asm__ volatile ("pause");
        continue;
completion_bound:
        /* CI is asynchronous: completion can arrive after the loop check.
         * Recheck once at every bound; the final TFES check still wins. */
        if (port->ci & 1) goto failed;
        break;
    }
    __asm__ volatile ("mfence" : : : "memory");
    if (port->is & HBA_PORT_IS_TFES) { reason = "task-file"; goto failed; }
#ifdef SRVROS_AHCI_QEMU_VERIFY
    if (port->ci || port->sact || port->serr || (port->tfd & ATA_STATUS_NOT_READY) ||
        ((volatile struct hba_command_header *)header)->prdbc != byte_count) {
        reason = "vm-completion";
        goto failed;
    }
#endif
    if ((smart || disk->air72) && (port->ci || port->sact || port->serr || (port->tfd & ATA_STATUS_NOT_READY) ||
                  ((volatile struct hba_command_header *)header)->prdbc != byte_count)) {
        reason = smart ? "smart-completion" : "air72-completion";
        goto failed;
    }
    if (disk->air62_partition_reads && disk->air62_live && disk->air62_read_only &&
        command == ATA_CMD_READ_DMA_EXT && !write) {
        struct air62_completion *r = &disk->last_read;
        r->command = commands_issued;
        r->sequence = disk->file_commands;
        r->lba = lba;
        r->sectors = sectors;
        r->is = port->is;
        r->tfd = port->tfd;
        r->serr = port->serr;
        r->ssts = port->ssts;
        r->sig = port->sig;
        r->ci = port->ci;
        r->sact = port->sact;
        r->prdbc = ((volatile struct hba_command_header *)header)->prdbc;
        r->clb = port->clb | ((uint64_t)port->clbu << 32);
        r->fb = port->fb | ((uint64_t)port->fbu << 32);
        struct ahci_port_state fis = {.fb = r->fb};
        trace_owned_fis(&fis, disk);
        r->d2h = fis.d2h;
        r->us = timer_monotonic_us();
    }
    /* A chain of fast commands must also admit services. This bound spans
     * requests; the command-count fallback works without a reference clock. */
    if (request->services && (timer_monotonic_us() - last_service_us >= 1000 ||
        (commands_issued & 31) == 0)) service_wait(request, previous_address_space);
    success = true;
    goto out;
failed:
    /* Keep DMA storage pinned and never reuse it after uncertain completion.
     * Recovery/reset is deliberately a separate operation. */
    disk->failed = true;
    if(disk->block)block_invalidate(disk->block);
    failed_commands++;
    console_printf("ahci: port=%u command=%x failed; disk offline phase=%s reason=%s "
        "lba=%u elapsed_us=%u spins=%u windows=%u ci=%x is=%x tfd=%x serr=%x\n",
        (uint64_t)disk->port_index, (uint64_t)command, phase, reason, lba,
        elapsed_us, spins, windows, (uint64_t)port->ci, (uint64_t)port->is,
        (uint64_t)port->tfd, (uint64_t)port->serr);

out:
    if (switched_address_space) {
        vmm_switch_address_space(previous_address_space);
    }
    latency_leave(LATENCY_AHCI);
    return success;
}

static bool issue_command(struct ahci_disk *disk, uint8_t command, uint64_t lba, uint16_t sectors, bool write) {
    struct ahci_request request;
    if (!begin_request(disk, &request)) return false;
    bool ok = issue_command_locked(disk, command, lba, sectors, write, &request);
    end_request(disk, &request);
    return ok;
}

static bool ahci_read(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    if (device == 0 || buffer == 0) {
        return false;
    }

    struct ahci_disk *disk = device->private_data;
    if (disk == 0 || disk->failed || offset > disk->sectors * AHCI_SECTOR_SIZE ||
        length > disk->sectors * AHCI_SECTOR_SIZE - offset) {
        return false;
    }

    uint8_t *out = buffer;
    struct ahci_request request;
    if (!begin_request(disk, &request)) return false;
    /* Keep the admission deadline during the walk. Live requests get
     * their own deadline, independent of time spent in the desktop. */
    if (disk->air62_partition_reads) disk->last_read.complete = false;
    if (disk->air62_live) disk->probe_start_us = timer_monotonic_us();
    bool success = false;
    uint64_t copied = 0;
    while (copied < length) {
        uint64_t absolute = offset + copied;
        uint64_t lba = absolute / AHCI_SECTOR_SIZE;
        uint64_t sector_offset = absolute % AHCI_SECTOR_SIZE;
        uint64_t remaining = length - copied;
        uint16_t sectors = 1;
        if (disk->probe_partition) {
            if (timer_monotonic_us() - disk->probe_start_us >= AIR61_SSD_PROBE_US) goto out;
            if (!sector_offset && remaining >= AHCI_IO_PAGE_BYTES)
                sectors = AHCI_IO_PAGE_BYTES / AHCI_SECTOR_SIZE;
            else if (!sector_offset && remaining >= AHCI_SECTOR_SIZE)
                sectors = remaining / AHCI_SECTOR_SIZE;
        }
        bool measure = disk->air62_live && disk->air62_view == AIR62_EXT4_LAZY;
        uint64_t began = measure ? timer_monotonic_us() : 0;
        if (!issue_command_locked(disk, ATA_CMD_READ_DMA_EXT, lba, sectors, false, &request)) {
            if (measure) disk->stats.errors++;
            goto out;
        }

        uint64_t transferred = (uint64_t)sectors * AHCI_SECTOR_SIZE;
        if (disk->probe_partition &&
            (((volatile struct hba_command_header *)disk->command_list)->prdbc != transferred ||
             timer_monotonic_us() - disk->probe_start_us >= AIR61_SSD_PROBE_US)) {
            if (measure) disk->stats.errors++;
            goto out;
        }
        if (measure) {
            uint64_t elapsed = timer_monotonic_us() - began;
            disk->stats.commands++;
            disk->stats.bytes += transferred;
            disk->stats.total_us += elapsed;
            if (elapsed > disk->stats.max_us) disk->stats.max_us = elapsed;
        }
        uint64_t chunk = transferred - sector_offset;
        if (chunk > remaining) chunk = remaining;
        for (uint64_t i = 0; i < chunk; i++) {
            out[copied + i] = disk->io_buffer[sector_offset + i];
        }
        copied += chunk;
    }

    if (disk->air62_partition_reads && copied) disk->last_read.complete = true;
    success = true;
out:
    end_request(disk, &request);
    return success;
}

#ifdef SRVROS_AHCI_QEMU_VERIFY
#include "ahci_verify_vm.h"
#endif
static bool ahci_write(struct block_device *device, uint64_t offset, const void *buffer, uint64_t length) {
    if (device == 0 || buffer == 0) {
        return false;
    }

    struct ahci_disk *disk = device->private_data;
    if (disk == 0 || disk->failed || offset > disk->sectors * AHCI_SECTOR_SIZE ||
        length > disk->sectors * AHCI_SECTOR_SIZE - offset) {
        return false;
    }

    const uint8_t *in = buffer;
    struct ahci_request request;
    if (!begin_request(disk, &request)) return false;
#ifdef SRVROS_AHCI_QEMU_VERIFY
    bool verified = vm_write_locked(disk, offset, in, length, &request);
    end_request(disk, &request);
    return verified;
#else
    bool success = false;
    uint64_t copied = 0;
    while (copied < length) {
        uint64_t absolute = offset + copied;
        uint64_t lba = absolute / AHCI_SECTOR_SIZE;
        uint64_t sector_offset = absolute % AHCI_SECTOR_SIZE;
        uint64_t chunk = AHCI_SECTOR_SIZE - sector_offset;
        if (chunk > length - copied) {
            chunk = length - copied;
        }

        if (chunk != AHCI_SECTOR_SIZE) {
            if (!issue_command_locked(disk, ATA_CMD_READ_DMA_EXT, lba, 1, false, &request)) {
                goto out;
            }
        }

        for (uint64_t i = 0; i < chunk; i++) {
            disk->io_buffer[sector_offset + i] = in[copied + i];
        }

        if (!issue_command_locked(disk, ATA_CMD_WRITE_DMA_EXT, lba, 1, true, &request)) {
            goto out;
        }
        if (disk->probe_partition &&
            (((volatile struct hba_command_header *)disk->command_list)->prdbc != AHCI_SECTOR_SIZE ||
             timer_monotonic_us() - disk->probe_start_us >= AIR61_SSD_PROBE_US)) goto out;
        copied += chunk;
    }

    success = true;
out:
    end_request(disk, &request);
    return success;
#endif
}

static bool ahci_flush(struct block_device *device) {
    struct ahci_disk *disk = device->private_data;
    return disk != NULL && disk->flush_command != 0 &&
        issue_command(disk, disk->flush_command, 0, 0, false);
}

bool ahci_run_polled(struct block_device *device,bool (*work)(void *),void *context) {
    uint64_t flags=irq_save();
    struct ahci_disk *selected=NULL;
    if (device && work && !polled_disk && device->used && !device->offline && !device->backing) {
        for (unsigned i=0;i<AHCI_MAX_PORTS;i++) {
            struct ahci_disk *disk=&disks[i];
            if (disk->block==device && device->private_data==disk && !disk->busy && !disk->failed) {
                selected=disk;
                break;
            }
        }
    }
    bool ok=false;
    if (selected) {
        polled_disk=selected;
        ok=work(context);
        polled_disk=NULL;
    }
    irq_restore(flags);
    return ok;
}

static uint8_t identify_flush_command(const uint8_t *identify) {
    uint16_t supported = read_u16(identify + 83 * 2);
    if ((supported & 0xc000) != 0x4000) return 0;
    if (supported & (1u << 13)) return ATA_CMD_FLUSH_CACHE_EXT;
    if (supported & (1u << 12)) return ATA_CMD_FLUSH_CACHE;
    return 0;
}

static void make_disk_name(char *name, uint64_t index) {
    name[0] = 'a';
    name[1] = 'h';
    name[2] = 'c';
    name[3] = 'i';
    name[4] = (char)('0' + (index % 10));
    name[5] = '\0';
}

static bool prepare_port(struct ahci_disk *disk, uint8_t port_index, volatile struct hba_port *port,
    struct ahci_port_trace *trace) {
    disk->failed = false;
    disk->flush_command = 0;
    disk->port = port;
    disk->port_index = port_index;

    bool stopped = stop_port(port);
    trace_port(trace, AHCI_TRACE_AFTER_STOP, port, port_index, NULL);
    if (!stopped) return false;
    if (!allocate_port_memory(disk)) {
        return false;
    }

    port->clb = (uint32_t)(disk->command_list_phys & 0xffffffffu);
    port->clbu = (uint32_t)(disk->command_list_phys >> 32);
    port->fb = (uint32_t)(disk->fis_phys & 0xffffffffu);
    port->fbu = (uint32_t)(disk->fis_phys >> 32);
    port->serr = 0xffffffffu;
    port->is = 0xffffffffu;
    port->ie = 0;
    trace_port(trace, AHCI_TRACE_BUFFERS, port, port_index, disk);
    return true;
}

static bool air61_identify(const uint8_t *identify);
static enum ahci_probe_result air61_link_reset(struct ahci_disk *disk, struct ahci_port_trace *trace);

static enum ahci_probe_result init_port(uint8_t port_index, volatile struct hba_port *port,
    struct ahci_port_trace *trace) {
#ifdef SRVROS_AHCI_QEMU_VERIFY
    if (trace || port_index || vm_target) return AHCI_PROBE_REFUSED;
#endif
    if (disk_count >= AHCI_MAX_PORTS || !port_present(port)) return AHCI_PROBE_REFUSED;
    struct ahci_disk *disk = &disks[disk_count];
    make_disk_name(disk->name, disk_count);
    trace_port(trace, AHCI_TRACE_BEFORE_STOP, port, port_index, NULL);
    if (trace && (port->ci || port->sact)) return AHCI_PROBE_UNSAFE;
    if (!prepare_port(disk, port_index, port, trace)) return AHCI_PROBE_UNSAFE;
    disk->probe_partition = trace != NULL;
    enable_fis(disk, trace);
    if (trace) {
        enum ahci_probe_result reset = air61_link_reset(disk, trace);
        trace_port(trace, AHCI_TRACE_RESET_RETURN, port, port_index, disk);
        if (reset != AHCI_PROBE_PASS) return reset;
        port->serr = 0xffffffffu;
        port->is = 0xffffffffu;
    }
    start_port(disk, trace);
    if (trace) disk->probe_start_us = timer_monotonic_us();

    bool identified = issue_command(disk, ATA_CMD_IDENTIFY, 0, 0, false);
    trace_port(trace, AHCI_TRACE_IDENTIFY_RETURN, port, port_index, disk);
    if (!identified || (trace &&
        ((volatile struct hba_command_header *)disk->command_list)->prdbc != AHCI_SECTOR_SIZE)) {
        console_printf("ahci: port=%u identify failed\n", (uint64_t)port_index);
        return AHCI_PROBE_FAILED;
    }
    if (trace && !air61_identify(disk->io_buffer)) return AHCI_PROBE_REFUSED;

    disk->sectors = read_identify_lba_count(disk->io_buffer);
    disk->flush_command = identify_flush_command(disk->io_buffer);
    if (disk->sectors == 0 || disk->sectors > UINT64_MAX / AHCI_SECTOR_SIZE) {
        console_printf("ahci: port=%u no capacity\n", (uint64_t)port_index);
        return AHCI_PROBE_FAILED;
    }

#ifdef SRVROS_AHCI_QEMU_VERIFY
    if (!vm_admit(disk)) return AHCI_PROBE_REFUSED;
#endif
    struct block_device *device = block_register(disk->name, AHCI_SECTOR_SIZE,
        disk->sectors, ahci_read, trace ? NULL : ahci_write, disk);
    if (device == NULL) return AHCI_PROBE_FAILED;
    if (trace) device->max_transfer_bytes = AHCI_IO_PAGE_BYTES;
    else device->flush = ahci_flush;
#ifdef SRVROS_AHCI_QEMU_VERIFY
    device->max_transfer_bytes = AHCI_IO_PAGE_BYTES;
#endif

    disk->block = device;
    disk->used = true;
    disk_count++;
    console_printf("ahci: registered %s port=%u sectors=%u\n",
        disk->name,
        (uint64_t)port_index,
        disk->sectors);
    return AHCI_PROBE_PASS;
}

static bool init_controller(const struct pci_device *device, struct ahci_port_trace *trace) {
    if (device == 0 || device->prog_if != 0x01) {
        console_write("ahci: no controller\n");
        return false;
    }

#ifdef SRVROS_AHCI_QEMU_VERIFY
    if (trace || !vm_controller(device)) return false;
#endif
    uint16_t command = pci_read_config16(device, PCI_COMMAND);
    command |= PCI_COMMAND_MEMORY_SPACE | PCI_COMMAND_BUS_MASTER;
    pci_write_config16(device, PCI_COMMAND, command);

    uint32_t abar = pci_read_config32(device, 0x10 + AHCI_BAR * 4) & 0xfffffff0u;
    if (abar == 0) {
        console_write("ahci: missing abar\n");
        return false;
    }

    hba_physical = (uint64_t)abar;
    for (uint64_t i = 0; i < ahci_mmio_pages; i++) {
        if (!vmm_map_page(AHCI_MMIO_VIRTUAL + i * 4096,
                hba_physical + i * 4096,
                VMM_PAGE_WRITABLE | VMM_PAGE_CACHE_DISABLE)) {
            console_write("ahci: mmio map failed\n");
            hba_physical = 0;
            return false;
        }
    }

    hba = (volatile struct hba_memory *)AHCI_MMIO_VIRTUAL;
    if (trace) {
        /* GHC is readable with AE clear. Only sample a firmware port when
         * AHCI is already enabled and the captured port is implemented. */
        trace->ghc_valid = true;
        trace->firmware_ghc = hba->ghc;
        if ((trace->firmware_ghc & HBA_GHC_AHCI_ENABLE) && (hba->pi & 1))
            trace_port(trace, AHCI_TRACE_FIRMWARE, &hba->ports[0], 0, NULL);
    }
    hba->ghc |= HBA_GHC_AHCI_ENABLE;
    uint32_t ports = hba->pi;
    console_printf("ahci: abar=%x pi=%x cap=%x\n",
        (uint64_t)abar,
        (uint64_t)ports,
        (uint64_t)hba->cap);

    return true;
}

static bool air61_controller(const struct pci_device *device);

static enum ahci_probe_result ahci_discover(struct ahci_port_trace *trace) {
    if (disks[0].air62_read_only) return AHCI_PROBE_REFUSED;
    const struct pci_device *device = pci_find_by_class(0x01, 0x06);
    /* Never give this Air's internal Samsung disk a generic writable handle,
     * even if booted with the ordinary AHCI discovery options. */
    if (device && device->vendor_id == 0x144d && device->device_id == 0xa801 &&
        display_profile_is_air72_board()) return AHCI_PROBE_REFUSED;
    if (trace && (!air61_controller(device) || hba || disk_count || !timer_reference_ready()))
        return AHCI_PROBE_REFUSED;
    if (!init_controller(device, trace)) return AHCI_PROBE_FAILED;
    uint32_t ports = hba->pi;
    if (trace && ports != 1) return AHCI_PROBE_REFUSED;
    for (uint8_t port = 0; port < 32 && disk_count < AHCI_MAX_PORTS; port++) {
        if ((ports & (1u << port)) != 0) {
            enum ahci_probe_result result = init_port(port, &hba->ports[port], trace);
            if (trace) return result; /* The Air6,1 capture admits only port 0. */
        }
    }

    if (disk_count == 0) {
        console_write("ahci: no sata disks\n");
        return AHCI_PROBE_FAILED;
    }
    return AHCI_PROBE_PASS;
}

bool ahci_init(void) {
    return ahci_discover(NULL) == AHCI_PROBE_PASS;
}


static bool air61_controller(const struct pci_device *device) {
    return device && device->bus == 4 && device->device == 0 && device->function == 0 &&
        device->vendor_id == 0x1b4b && device->device_id == 0x9183 && device->revision == 0x14 &&
        device->class_code == 1 && device->subclass == 6 && device->prog_if == 1;
}

static bool air_identify(const uint8_t *identify, const char *model, unsigned length, uint64_t sectors) {
    for (unsigned i = 0; i < 40; i++) {
        uint8_t expected = i < length ? (uint8_t)model[i] : ' ';
        if (identify[54 + (i ^ 1)] != expected) return false;
    }
    uint16_t geometry = read_u16(identify + 106 * 2);
    return read_identify_lba_count(identify) == sectors &&
        (read_u16(identify + 83 * 2) & (1u << 10)) &&
        ((geometry & 0xd000) != 0x5000 ||
         (read_u16(identify + 117 * 2) == 256 && !read_u16(identify + 118 * 2)));
}

static bool air61_identify(const uint8_t *identify) {
    static const char model[] = "APPLE SSD SD0128F";
    return air_identify(identify, model, sizeof(model)-1, AIR6_SSD_SECTORS);
}

static const struct { uint64_t lba; unsigned sectors; } air61_samples[] = {
    {0, 34},                         /* Protective MBR and primary GPT. */
    {AIR6_SSD_SECTORS - 33, 33},     /* Backup GPT table and header. */
    {2048, 1},                       /* EFI partition boot sector, read raw. */
};

/* ATA SMART is sampled once, before partition discovery. No caller-supplied
 * feature registers, output payloads, enable operations or self-tests. */
static bool ata_attributes(struct ata_health *health, const uint8_t *page) {
    uint8_t sum = 0;
    for (unsigned i=0;i<512;i++) sum += page[i];
    if (sum || !read_u16(page) || read_u16(page)==0xffff) return false;
    unsigned count = 0;
    for (unsigned i=0;i<30;i++) {
        const uint8_t *a = page + 2 + 12*i;
        if (!a[0]) continue;
        for (unsigned j=0;j<count;j++) if (health->attributes[j].id==a[0]) return false;
        health->attributes[count].id=a[0];
        health->attributes[count].current=a[3];
        health->attributes[count].worst=a[4];
        uint64_t raw=0;
        for (unsigned j=0;j<6;j++) raw |= (uint64_t)a[5+j] << (8*j);
        health->attributes[count++].raw=raw;
    }
    health->count=count;
    return count!=0;
}

static bool ata_health_snapshot(struct ahci_disk *d) {
    const uint8_t *id=d->io_buffer;
    struct ata_health *h=&d->health;
    *h=(struct ata_health){.status="unknown"};
    if ((read_u16(id+166)&0xc000)!=0x4000) return true;
    if (!(read_u16(id+164)&1)) { h->status="unsupported"; return true; }
    if ((read_u16(id+174)&0xc000)!=0x4000) return true;
    if (!(read_u16(id+170)&1)) { h->status="disabled"; return true; }
    h->pending=SMART_RETURN_STATUS;
    bool ok=issue_command(d,ATA_CMD_SMART,0,0,false);
    h->pending=0;
    if (!ok) return false;
    const volatile uint32_t *fis=pmm_phys_to_virt(d->fis_phys);
    if (!(d->port->is & 1) || fis[16]!=0x00504034) {
        console_write("ahci: missing SMART status FIS\n");
        return false;
    }
    unsigned sig=(fis[17]>>8)&0xffff;
    if (sig!=0xc24f && sig!=0x2cf4) {
        console_write("ahci: unrecognized SMART return signature\n");
        return false;
    }
    h->status=sig==0xc24f?"ok":"threshold-exceeded";
    h->pending=SMART_READ_DATA;
    ok=issue_command(d,ATA_CMD_SMART,0,1,false);
    h->pending=0;
    if (!ok) return false;
    if (!ata_attributes(h,d->io_buffer)) {
        console_write("ahci: invalid SMART attribute page or checksum\n");
        return false;
    }
    return true;
}

void ahci_ssd_health(void) {
    const struct ahci_disk *d=&disks[0];
    const struct ata_health *h=&d->health;
    const struct ahci_read_stats *s=&d->stats;
    console_printf(d->air72 ? "air72-ssd-smart: snapshot=mount status=%s attributes=%u\n" :
                   "air62-ssd-smart: snapshot=boot status=%s attributes=%u\n",
        h->status?h->status:"unknown",(uint64_t)h->count);
    for (unsigned i=0;i<h->count;i++)
        console_printf(d->air72 ? "air72-ssd-attr: id=%u current=%u worst=%u raw=%u\n" :
                       "air62-ssd-attr: id=%u current=%u worst=%u raw=%u\n",
            (uint64_t)h->attributes[i].id,(uint64_t)h->attributes[i].current,
            (uint64_t)h->attributes[i].worst,h->attributes[i].raw);
    /* Interpret only fields corroborated for the matched SD0128F.
     * The USB verifier recomputes the summary from the original values. */
    for (unsigned i=0;!d->air72 && i<h->count;i++) {
        uint64_t raw=h->attributes[i].raw;
        switch (h->attributes[i].id) {
        case 9: console_printf("SSD power-on hours (boot): %u\n",raw & 0xffffffffu); break;
        case 12: console_printf("SSD power cycles (boot): %u\n",raw & 0xffffffffu); break;
        case 194: console_printf("SSD temperature (boot): %u C\n",raw & 0xffu); break;
        }
    }
    if (s->commands) console_printf("SSD mean read time: %u us\n",s->total_us/s->commands);
    console_printf(d->air72 ? "air72-ssd-perf: reads=%u bytes=%u total_us=%u max_us=%u errors=%u\n" :
                   "air62-ssd-perf: reads=%u bytes=%u total_us=%u max_us=%u errors=%u\n",
        s->commands,s->bytes,s->total_us,s->max_us,s->errors);
}

static bool air61_read_sector(struct ahci_disk *disk, uint8_t opcode, uint64_t lba) {
    uint16_t count = opcode == ATA_CMD_IDENTIFY ? 0 : 1;
    return (opcode == ATA_CMD_IDENTIFY || opcode == ATA_CMD_READ_DMA_EXT) &&
        issue_command(disk, opcode, lba, count, false) &&
        ((volatile struct hba_command_header *)disk->command_list)->prdbc == AHCI_SECTOR_SIZE;
}

static void air61_hash(const uint8_t *bytes, uint64_t length, char text[65]) {
    static const char hex[] = "0123456789abcdef";
    uint8_t digest[32];
    sha256_digest(bytes, length, digest);
    for (unsigned j = 0; j < sizeof(digest); j++) {
        text[j * 2] = hex[digest[j] >> 4];
        text[j * 2 + 1] = hex[digest[j] & 15];
    }
    text[64] = 0;
}

static bool air61_read_samples(struct ahci_disk *disk, uint64_t start) {
    static uint8_t bytes[34 * AHCI_SECTOR_SIZE];
    for (unsigned i = 0; i < sizeof(air61_samples) / sizeof(air61_samples[0]); i++) {
        uint64_t lba = air61_samples[i].lba;
        unsigned sectors = air61_samples[i].sectors;
        if (disk->probe_partition) {
            if (!block_read(disk->block, lba * AHCI_SECTOR_SIZE, bytes,
                sectors * AHCI_SECTOR_SIZE)) return false;
        } else {
            for (unsigned j = 0; j < sectors; j++) {
                /* Each dispatched command retains its existing polling bounds. */
                if (timer_monotonic_us() - start >= AIR61_SSD_PROBE_US ||
                    !air61_read_sector(disk, ATA_CMD_READ_DMA_EXT, lba + j)) return false;
                for (unsigned k = 0; k < AHCI_SECTOR_SIZE; k++)
                    bytes[j * AHCI_SECTOR_SIZE + k] = disk->io_buffer[k];
            }
        }
        if (timer_monotonic_us() - start >= AIR61_SSD_PROBE_US) return false;
        char text[65];
        air61_hash(bytes, sectors * AHCI_SECTOR_SIZE, text);
        console_printf("air61-ssd-sample: lba=%u sectors=%u sha256=%s\n", lba, (uint64_t)sectors, text);
    }
    return true;
}

static bool air6_efi_samples(struct ahci_disk *disk, struct block_device *efi,
    uint64_t start, const char *model, const uint8_t *boot_sector) {
    static uint8_t bytes[2 * AHCI_IO_PAGE_BYTES];
    const uint64_t offsets[] = {0, 32, efi->block_count - 8};
    const uint64_t counts[] = {8, 16, 8};
    block_forget(disk->block);
    for (unsigned i = 0; i < 3; i++) {
        uint64_t before = commands_issued;
        uint64_t size = counts[i] * AHCI_SECTOR_SIZE;
        if (timer_monotonic_us() - start >= AIR61_SSD_PROBE_US ||
            !block_read(efi, offsets[i] * AHCI_SECTOR_SIZE, bytes, size) ||
            commands_issued - before != size / AHCI_IO_PAGE_BYTES) return false;
        if (!i && boot_sector) {
            for (unsigned k = 0; k < AHCI_SECTOR_SIZE; k++)
                if (bytes[k] != boot_sector[k]) return false;
        }
        char hash[65];
        air61_hash(bytes, size, hash);
        console_printf("%s-ssd-partition: offset=%u sectors=%u commands=%u sha256=%s\n",
            model, offsets[i], counts[i], commands_issued - before, hash);
    }
    return timer_monotonic_us() - start < AIR61_SSD_PROBE_US;
}

static bool air61_partition_samples(struct ahci_disk *disk, uint64_t start) {
    static const uint8_t efi_type[16] = {
        0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b
    };
    static struct block_gpt_map map;
    if (!disk->block || disk->block->write || disk->block->flush ||
        !air61_read_samples(disk, start) || !block_gpt_scan(disk->block, &map)) return false;
    struct block_device *efi = NULL;
    for (unsigned i = 0; i < map.count; i++) {
        struct block_gpt_partition *part = &map.partitions[i];
        struct block_device *view = part->view;
        if (view->write || view->flush || block_parent(view) != disk->block) return false;
        bool is_efi = true;
        for (unsigned j = 0; j < sizeof(efi_type); j++) is_efi &= part->type[j] == efi_type[j];
        if (is_efi) {
            if (efi || view->backing_offset != 2048 * AHCI_SECTOR_SIZE || view->block_count < 56)
                return false;
            efi = view;
        }
        console_printf("air61-ssd-gpt: lba=%u sectors=%u efi=%u\n",
            view->backing_offset / AHCI_SECTOR_SIZE, view->block_count, (uint64_t)is_efi);
    }
    if (!efi) return false;

    return air6_efi_samples(disk, efi, start, "air61", NULL);
}

static bool air61_reset_idle(const struct ahci_disk *disk) {
    volatile struct hba_port *port = disk->port;
    const uint32_t engines = HBA_PORT_CMD_ST | HBA_PORT_CMD_CR | HBA_PORT_CMD_FRE | HBA_PORT_CMD_FR;
    return disk->port_index == 0 && disk->fis_phys && !(port->ci | port->sact) &&
        (port->cmd & engines) == (HBA_PORT_CMD_FRE | HBA_PORT_CMD_FR) &&
        (port->fb | ((uint64_t)port->fbu << 32)) == disk->fis_phys;
}

/* Single COMRESET, AHCI 10.4.2. The command engine stays stopped while
 * the probe-owned receive page records the device's reset response. */
static enum ahci_probe_result air61_link_reset(struct ahci_disk *disk, struct ahci_port_trace *trace) {
    volatile struct hba_port *port = disk->port;
    uint32_t control = port->sctl;
    trace->reset_result = "refused";
    if ((control & HBA_PORT_DET_MASK) || !air61_reset_idle(disk) || !timer_reference_ready())
        return AHCI_PROBE_FAILED;
    const volatile uint32_t *fis = pmm_phys_to_virt(disk->fis_phys);
    __asm__ volatile ("mfence" : : : "memory");
    if (fis_status(fis, 0x40)) return AHCI_PROBE_FAILED;

    trace->reset_attempts = 1;
    port->sctl = control | HBA_PORT_DET_RESET;
    bool asserted = port->sctl == (control | HBA_PORT_DET_RESET);
    trace_port(trace, AHCI_TRACE_RESET_ASSERTED, port, 0, disk);
    uint64_t hold = timer_monotonic_us();
    bool held = asserted && timer_delay_us(1000);
    trace->reset_hold_us = timer_monotonic_us() - hold;
    bool owned = air61_reset_idle(disk);
    __asm__ volatile ("mfence" : : : "memory");
    bool quiet = owned && !fis_status(fis, 0x40);
    if ((port->cmd & (HBA_PORT_CMD_ST | HBA_PORT_CMD_CR)) || port->ci || port->sact) {
        trace->reset_result = "ownership-lost";
        return AHCI_PROBE_UNSAFE;
    }
    port->sctl = control;
    bool released = port->sctl == control;
    trace_port(trace, AHCI_TRACE_RESET_RELEASED, port, 0, disk);
    if (!released) {
        trace->reset_result = "release-unproved";
        return AHCI_PROBE_UNSAFE;
    }
    if (!owned) {
        trace->reset_result = "ownership-lost";
        return AHCI_PROBE_UNSAFE;
    }
    if (!held || trace->reset_hold_us < 1000 || !quiet) {
        trace->reset_result = "pulse-unproved";
        return AHCI_PROBE_FAILED;
    }

    uint64_t begin = timer_monotonic_us();
    trace->reset_result = "timeout";
    for (uint64_t spin = 0; spin < AHCI_POLL_LIMIT; spin++) {
        trace->reset_wait_us = timer_monotonic_us() - begin;
        if (!air61_reset_idle(disk) || port->sctl != control) {
            trace->reset_result = "ownership-lost";
            return AHCI_PROBE_UNSAFE;
        }
        if (trace->reset_wait_us >= AHCI_COMMAND_TIMEOUT_US) break;
        __asm__ volatile ("mfence" : : : "memory");
        uint32_t d2h = fis_status(fis, 0x40);
        uint8_t status = d2h >> 16;
        if ((d2h & 0x0fffu) == FIS_TYPE_REG_D2H && status && !(status & ATA_STATUS_NOT_READY) &&
            port_present(port) && !(port->tfd & 0x88)) {
            trace->reset_result = "ready";
            return AHCI_PROBE_PASS;
        }
        __asm__ volatile ("pause");
    }
    return AHCI_PROBE_FAILED;
}

static enum ahci_probe_result air61_retire(struct ahci_disk *disk, struct ahci_port_trace *trace,
    enum ahci_probe_result result) {
    /* Retain all DMA memory and stop in the caller if ownership is uncertain. */
    volatile struct hba_port *port = disk->port;
    bool stopped = !port->ci && !port->sact && stop_port(port);
    if (disk->block) block_invalidate(disk->block);
    trace_port(trace, AHCI_TRACE_RETIRED, port, disk->port_index, disk);
    return stopped ? result : AHCI_PROBE_UNSAFE;
}

static bool air61_register_probe(struct ahci_disk *disk, uint64_t start) {
    disk->sectors = AIR6_SSD_SECTORS;
    disk->probe_start_us = start;
    disk->block = block_register("airssd", AHCI_SECTOR_SIZE, disk->sectors, ahci_read, NULL, disk);
    if (!disk->block) return false;
    disk->block->max_transfer_bytes = AHCI_IO_PAGE_BYTES;
    return air61_partition_samples(disk, start);
}

static const struct block_gpt_expected air62_layout[] = {
    {{0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b}, 4096, 618495},
    {{0xaf,0x3d,0xc6,0x0f,0x83,0x84,0x72,0x47,0x8e,0x79,0x3d,0x69,0xd8,0x47,0x7d,0xe4}, 618496, 236978109}
};

/* Scan the exact primary bytes validated by the mirror comparison.
 * Do not let a second, different on-disk table select the read ranges. */
static bool air62_probe_read(struct block_device *device, uint64_t offset, void *out, uint64_t length) {
    struct ahci_disk *disk = device->private_data;
    if (disk->air62_efi_reads || disk->air62_live) return ahci_read(device, offset, out, length);
    const uint8_t *primary = disk->probe_primary;
    if (!primary) return false;
    const uint64_t size = 34 * AHCI_SECTOR_SIZE;
    if (offset > size || length > size - offset) return false;
    for (uint64_t i = 0; i < length; i++) ((uint8_t *)out)[i] = primary[offset + i];
    return true;
}

static bool air62_partition_samples(struct ahci_disk *disk, uint64_t start,
    const uint8_t *primary, const uint8_t *esp) {
    static struct block_gpt_map map;
    disk->sectors = AIR6_SSD_SECTORS;
    disk->probe_start_us = start;
    disk->probe_primary = primary;
    disk->block = block_register("airssd", AHCI_SECTOR_SIZE, disk->sectors, air62_probe_read, NULL, disk);
    if (!disk->block || disk->block->write || disk->block->flush ||
        !block_gpt_scan(disk->block, &map) || map.count != 2) return false;
    for (unsigned i = 0; i < map.count; i++) {
        const struct block_gpt_expected *layout = &air62_layout[i];
        const struct block_gpt_partition *part = &map.partitions[i];
        struct block_device *view = part->view;
        if (!view || view->write || view->flush || block_parent(view) != disk->block ||
            view->block_size != AHCI_SECTOR_SIZE || view->backing_offset != layout->first * AHCI_SECTOR_SIZE ||
            view->block_count != layout->last - layout->first + 1) return false;
        for (unsigned k = 0; k < 16; k++) if (part->type[k] != layout->type[k]) return false;
        console_printf("air62-ssd-gpt: lba=%u sectors=%u efi=%u read_only=yes\n",
            layout->first, view->block_count, (uint64_t)(i == 0));
    }
    /* No other clients run during this terminal probe. Discard the scan
     * cache before switching the parent to the actual DMA transport. */
    disk->probe_primary = NULL;
    if (disk->air62_view == AIR62_EXT4_LAZY) {
        const struct block_device *root = map.partitions[1].view;
        /* Exact geometry is checked again on the clean superblock before
         * group or inode reads. Never include GPT partition padding. */
        if (!bind_read_window(&disk->window,root,29544951,4096)) return false;
    }
    disk->block->max_transfer_bytes = AHCI_IO_PAGE_BYTES;
    disk->air62_efi_reads = true;
    bool ok = air6_efi_samples(disk, map.partitions[0].view, start, "air62", esp);
    if (ok && disk->check_view) {
        block_forget(disk->block);
        disk->air62_fs_active = true;
        uint64_t before = commands_issued;
        enum ahci_probe_result result = disk->check_view(map.partitions[disk->air62_view == AIR62_EFI ? 0 : 1].view);
        disk->air62_fs_active = false;
        disk->air62_unsafe = result == AHCI_PROBE_UNSAFE;
        ok = result == AHCI_PROBE_PASS && timer_monotonic_us() - start < AIR61_SSD_PROBE_US;
        bool files = disk->air62_view == AIR62_EXT4_FILES || disk->air62_view == AIR62_EXT4_RANGES;
        if (browse_view(disk->air62_view)) {
            ok = ok && disk->air62_super_read && disk->walk_commands &&
                commands_issued - before == 1 + disk->walk_commands;
            console_printf("air62-ssd-walk-io: super=1 metadata=%u\n", (uint64_t)disk->walk_commands);
        } else if (disk->air62_view == AIR62_EXT4_WALK || files) {
            ok = ok && disk->air62_super_read && disk->walk_commands &&
                commands_issued - before == 1 + disk->walk_commands + disk->file_commands;
            if (files) {
                ok = ok && disk->file_index == AIR62_FILE_COUNT && !disk->file_offset && !disk->file_run;
                console_printf("air62-ssd-file-io: commands=%u completed=%u\n",
                    (uint64_t)disk->file_commands, (uint64_t)disk->file_index);
            }
            console_printf("air62-ssd-walk-io: super=1 metadata=%u\n", (uint64_t)disk->walk_commands);
        } else if (disk->air62_view == AIR62_EXT4_SUPER) {
            ok = ok && disk->air62_super_read && commands_issued - before == 1;
            console_printf("air62-ssd-super: lba=618498 sectors=2 commands=%u\n", commands_issued - before);
        }
    }
    disk->air62_efi_reads = false;
    return ok;
}

static bool air62_samples(struct ahci_disk *disk, uint64_t start) {
    static uint8_t primary[34 * 512], backup[33 * 512];
    uint8_t esp[512];
    const struct { uint64_t lba; unsigned count; uint8_t *bytes; } ranges[] = {
        {0, 34, primary}, {AIR6_SSD_SECTORS - 33, 33, backup}, {4096, 1, esp}
    };
    for (unsigned i = 0; i < 3; i++) {
        for (unsigned j = 0; j < ranges[i].count; j++) {
            if (timer_monotonic_us() - start >= AIR61_SSD_PROBE_US ||
                !air61_read_sector(disk, ATA_CMD_READ_DMA_EXT, ranges[i].lba + j)) return false;
            for (unsigned k = 0; k < 512; k++) ranges[i].bytes[j * 512 + k] = disk->io_buffer[k];
        }
        if (timer_monotonic_us() - start >= AIR61_SSD_PROBE_US) return false;
        if (i == 1) {
            if (!block_gpt_verify_pair512(primary, backup, AIR6_SSD_SECTORS, air62_layout, 2)) return false;
        }
        if (i == 2 && (esp[510] != 0x55 || esp[511] != 0xaa)) return false;
        char hash[65];
        air61_hash(ranges[i].bytes, ranges[i].count * 512, hash);
        console_printf("air62-ssd-sample: lba=%u sectors=%u sha256=%s\n",
            ranges[i].lba, (uint64_t)ranges[i].count, hash);
    }
    return !disk->probe_partition || air62_partition_samples(disk, start, primary, esp);
}

/* Both read-only profiles take ownership of an idle port, verify the DMA
 * pages and perform at most one link reset. Disk admission remains separate. */
enum air_profile { AIR61_PROBE, AIR62_READ_ONLY, AIR72_READ_ONLY };
static enum ahci_probe_result air_start(const struct pci_device *device, struct ahci_port_trace *trace,
    bool reset, bool partition, enum air_profile profile, enum air62_view view, ahci_view_check_fn check) {
    bool read_only = profile != AIR61_PROBE;
    bool air72 = profile == AIR72_READ_ONLY;
    if (!device || hba || disk_count || !timer_reference_ready() || (partition && !reset))
        return AHCI_PROBE_REFUSED;
    if (read_only && (!trace || !reset ||
        (pci_read_config32(device, 0x10 + AHCI_BAR * 4) & 0xfff))) return AHCI_PROBE_REFUSED;
    ahci_mmio_pages = air72 ? 2 : AHCI_MMIO_PAGES;
    if (!init_controller(device, trace)) return AHCI_PROBE_FAILED;

    uint32_t ports = hba->pi;
#ifdef SRVROS_AIR72_SSD_QEMU
    /* Q35 has six implemented ports including an ATAPI CD. Only ATA
     * port zero is eligible. No native build accepts this exception. */
    if (air72 && ports == 0x3f) ports = 1;
#endif
    if (read_only && ports != 1) return AHCI_PROBE_REFUSED;
    unsigned count = 0;
    uint8_t index = 0;
    for (uint8_t i = 0; i < 32; i++) {
        if ((ports & (1u << i)) && port_present(&hba->ports[i])) {
            index = i;
            count++;
        }
    }
    if (count != 1 || (reset && (index != 0 || ports != 1))) return AHCI_PROBE_REFUSED;
    volatile struct hba_port *port = &hba->ports[index];
    trace_port(trace, AHCI_TRACE_BEFORE_STOP, port, index, NULL);
    if (port->ci || port->sact) return AHCI_PROBE_UNSAFE;
    struct ahci_disk *disk = &disks[0];
    if (!prepare_port(disk, index, port, trace)) return AHCI_PROBE_UNSAFE;
    disk->probe_partition = partition;
    disk->air62_read_only = read_only;
    if (air72) disk->air72 = AIR72_IDENTIFY;
    disk->check_view = check;
    disk->air62_view = view;
    if (read_only) {
        uint64_t pages = disk->command_list_phys | disk->fis_phys |
            disk->command_table_phys | disk->io_buffer_phys;
        if ((!(hba->cap & (1u << 31)) && (pages >> 32)) || port->ci || port->sact ||
            (port->clb | ((uint64_t)port->clbu << 32)) != disk->command_list_phys ||
            (port->fb | ((uint64_t)port->fbu << 32)) != disk->fis_phys)
            return AHCI_PROBE_UNSAFE;
    }
    enable_fis(disk, trace);
    if (reset && (!read_only || (port->tfd & 0x88))) {
        enum ahci_probe_result reset_result = air61_link_reset(disk, trace);
        trace_port(trace, AHCI_TRACE_RESET_RETURN, port, index, disk);
        if (reset_result != AHCI_PROBE_PASS) {
            return air61_retire(disk,trace,reset_result);
        }
        port->serr = 0xffffffffu;
        port->is = 0xffffffffu;
    }
    if (read_only && !air61_reset_idle(disk)) return AHCI_PROBE_UNSAFE;
    start_port(disk, trace);
    return AHCI_PROBE_PASS;
}

#include "air72_ssd.inc"

static enum ahci_probe_result air6_probe(struct ahci_port_trace *trace, bool reset, bool partition, bool air62,
    enum air62_view view, ahci_view_check_fn check) {
    const struct pci_device *device = NULL;
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *candidate = pci_device_at(i);
        if (air61_controller(candidate)) {
            if (device) return AHCI_PROBE_REFUSED;
            device = candidate;
        }
    }
    enum ahci_probe_result result = air_start(device,trace,reset,partition,
        air62 ? AIR62_READ_ONLY : AIR61_PROBE,view,check);
    if (result != AHCI_PROBE_PASS) return result;
    struct ahci_disk *disk = &disks[0];
    volatile struct hba_port *port = disk->port;
    uint8_t index = disk->port_index;
    result = AHCI_PROBE_FAILED;
    uint64_t begin = timer_monotonic_us();
    bool identified = air61_read_sector(disk, ATA_CMD_IDENTIFY, 0);
    trace_port(trace, AHCI_TRACE_IDENTIFY_RETURN, port, index, disk);
    if (identified) {
        if (!air61_identify(disk->io_buffer)) result = AHCI_PROBE_REFUSED;
        else if (air62) {
            if (read_u16(disk->io_buffer + 106 * 2) != 0x6003) result = AHCI_PROBE_REFUSED;
            else {
                console_write("air62-ssd-device: pci=1b4b:9183 revision=14 bdf=04:00.0 sectors=236978176 block_size=512\n");
                if (view == AIR62_EXT4_LAZY && !ata_health_snapshot(disk)) goto retire;
                if (air62_samples(disk, begin)) result = AHCI_PROBE_PASS;
                if (disk->air62_unsafe) result = AHCI_PROBE_UNSAFE;
            }
        } else {
            console_write("air61-ssd-device: pci=1b4b:9183 revision=14 bdf=04:00.0 sectors=236978176 block_size=512\n");
            if (partition ? air61_register_probe(disk, begin) : air61_read_samples(disk, begin))
                result = AHCI_PROBE_PASS;
        }
    }
retire:
    if (air62 && browse_view(view) && result == AHCI_PROBE_PASS) {
        block_forget(disk->block);
        disk->air62_partition_reads = view == AIR62_EXT4_LAZY;
        disk->air62_live = true;
        return result;
    }
    return air61_retire(disk, trace, result);
}

static void air6_print_trace(const struct ahci_port_trace *trace, const char *model) {
    static const char *const names[AHCI_TRACE_COUNT] = {
        "firmware", "before-stop", "after-stop", "buffers-programmed", "fis-enabled",
        "reset-asserted", "reset-released", "reset-return", "engine-started", "identify-return", "retire-return"
    };
    /* Print outside the initialization and command waits so console traffic
     * cannot intervene between the sampled register transitions. */
    if (trace->ghc_valid)
        console_printf("%s-ssd-controller: firmware_ghc=%x firmware_port=%u\n",
            model, (uint64_t)trace->firmware_ghc, (uint64_t)trace->states[AHCI_TRACE_FIRMWARE].valid);
    if (trace->reset_result)
        console_printf("%s-ssd-reset: result=%s attempts=%u hold_us=%u wait_us=%u\n",
            model, trace->reset_result, (uint64_t)trace->reset_attempts, trace->reset_hold_us, trace->reset_wait_us);
    for (unsigned i = 0; i < AHCI_TRACE_COUNT; i++) {
        const struct ahci_port_state *s = &trace->states[i];
        if (!s->valid) continue;
        console_printf("%s-ssd-port: phase=%s port=%u us=%u ghc=%x cmd=%x tfd=%x sig=%x "
            "ssts=%x sctl=%x serr=%x is=%x ci=%x sact=%x clb=%x fb=%x "
            "fis_valid=%u pio=%x d2h=%x sdb=%x\n",
            model, names[i], (uint64_t)s->port, s->us, (uint64_t)s->ghc, (uint64_t)s->cmd,
            (uint64_t)s->tfd, (uint64_t)s->sig, (uint64_t)s->ssts, (uint64_t)s->sctl,
            (uint64_t)s->serr, (uint64_t)s->is, (uint64_t)s->ci, (uint64_t)s->sact, s->clb, s->fb,
            (uint64_t)s->fis_valid, (uint64_t)s->pio, (uint64_t)s->d2h, (uint64_t)s->sdb);
    }
}

static struct ahci_port_trace browse_trace;

bool ahci_air62_browsing(void) { return disks[0].air62_live && !disks[0].air72; }
bool ahci_air62_enable_partition_reads(void) {
    struct ahci_disk *d=&disks[0];
    if(!d->air62_live || !d->air62_read_only || d->air62_view!=AIR62_EXT4_BROWSE ||
       !d->air62_super_read || d->busy || !d->file_commands) return false;
    d->air62_partition_reads=true;
    return true;
}
uint64_t ahci_air62_reads(void) { return disks[0].file_commands; }

/* Terminal read-only session only. The Air can idle in Slumber between
 * the final read and reboot. Preserve the sticky PHYRDY-change and COMWAKE
 * diagnostics in the trace. Never resume I/O based on this observation. */
static bool air62_idle_notification(const struct ahci_port_state *s) {
    return s->serr == ((1u << 16) | (1u << 18)) && s->ssts == 0x630 &&
           s->sig == SATA_SIG_ATA && s->tfd == 0x50 &&
           /* The PHYRDY change may also be latched in PxIS. */
           (s->is == 0 || s->is == HBA_PORT_IS_PRCS);
}

/* The only nonzero baseline admitted is the observed PHY change with
 * exactly PHYRDY-change and COMWAKE diagnostics. No new link/error
 * transition may be attributed to completion of the read. */
static bool air62_read_baseline(const struct air62_completion *r) {
    bool clean = !r->before_is && !r->before_serr;
    bool phy = r->before_is == HBA_PORT_IS_PRCS && r->before_serr == 0x50000;
    return (clean || phy) && (r->prior_is == r->before_is ||
            r->prior_is == (r->before_is | AIR62_READ_IRQS)) &&
        r->prior_serr == r->before_serr && r->serr == r->before_serr &&
        r->is == (r->before_is | AIR62_READ_IRQS) &&
        r->before_ssts == 0x133 && r->ssts == r->before_ssts &&
        r->before_sig == SATA_SIG_ATA && r->sig == r->before_sig &&
        r->before_tfd == 0x50 && !r->before_ci && !r->before_sact &&
        (r->before_cmd & (HBA_PORT_CMD_ST | HBA_PORT_CMD_FRE)) == (HBA_PORT_CMD_ST | HBA_PORT_CMD_FRE);
}

/* Only a continuous pair of completion bits from the last validated
 * live read can accompany the normal link state. Never acknowledge PxIS
 * here. Check the raw retired port independently after disabling FRE. */
static bool air62_matches_read(const struct ahci_disk *disk, const struct ahci_port_state *s) {
    const struct air62_completion *r = &disk->last_read;
    if (!disk->air62_live || !disk->air62_read_only || !disk->air62_partition_reads ||
        !browse_view(disk->air62_view) || !disk->probe_partition || disk->failed ||
        disk->busy || disk->port_index || !disk->command_list || !r->complete || !r->sequence ||
        r->sequence != disk->file_commands || r->command != commands_issued ||
        !r->us || r->us > s->us || !live_read_allowed(disk,r->lba,r->sectors) ||
        !air62_read_baseline(r) || r->ci || r->sact ||
        (r->before_is && (!(s->is & HBA_PORT_IS_PRCS) || s->serr != r->serr)) ||
        r->tfd != 0x50 || r->d2h != 0x00504034 || r->prdbc != r->sectors * AHCI_SECTOR_SIZE ||
        !r->clb || r->clb != disk->command_list_phys || !r->fb || r->fb != disk->fis_phys)
        return false;
    volatile struct hba_port *p = disk->port;
    struct ahci_port_state fis = {.fb = p->fb | ((uint64_t)p->fbu << 32)};
    trace_owned_fis(&fis, disk);
    return fis.fis_valid && fis.d2h == r->d2h && (p->clb | ((uint64_t)p->clbu << 32)) == r->clb &&
        ((volatile struct hba_command_header *)disk->command_list)->prdbc == r->prdbc;
}

static void air62_print_read(const struct ahci_disk *disk) {
    if (!disk->air62_partition_reads) return;
    const struct air62_completion *r = &disk->last_read;
    console_printf("air62-ssd-read: complete=%u sequence=%u command=%u latest=%u us=%u lba=%u sectors=%u "
        "prdbc=%u before_is=%x is=%x tfd=%x serr=%x ci=%x sact=%x d2h=%x clb=%x fb=%x "
        "prior_is=%x prior_serr=%x before_serr=%x before_ssts=%x before_tfd=%x before_sig=%x "
        "before_cmd=%x before_ci=%x before_sact=%x ssts=%x sig=%x\n",
        (uint64_t)r->complete, (uint64_t)r->sequence, r->command, commands_issued, r->us, r->lba,
        (uint64_t)r->sectors, (uint64_t)r->prdbc, (uint64_t)r->before_is, (uint64_t)r->is,
        (uint64_t)r->tfd, (uint64_t)r->serr, (uint64_t)r->ci, (uint64_t)r->sact,
        (uint64_t)r->d2h, r->clb, r->fb, (uint64_t)r->prior_is, (uint64_t)r->prior_serr,
        (uint64_t)r->before_serr, (uint64_t)r->before_ssts, (uint64_t)r->before_tfd,
        (uint64_t)r->before_sig, (uint64_t)r->before_cmd, (uint64_t)r->before_ci,
        (uint64_t)r->before_sact, (uint64_t)r->ssts, (uint64_t)r->sig);
}

/* One shared budget on both sides of clearing ST. Keep FIS reception
 * enabled until the last readiness sample. Never clear sticky errors,
 * wake the link, issue a command or retry a failed transfer here. */
#define AIR62_STOP_US 500000u
#define AIR62_STOP_POLLS 250000u
struct air62_sample {
    struct ahci_port_state port;
    uint64_t poll;
    const char *phase, *decision;
    uint32_t cap, global_is, pi, vs, ccc_ctl, ccc_pts, em_loc, em_ctl, cap2, bohc;
    uint32_t ie, sntf, fbs;
};

struct air62_busy {
    uint64_t polls, busy, first_us, last_us, cleared_us, transitions;
    uint32_t tfd, ssts;
};

struct air62_shutdown {
    struct air62_busy phase[2];
    uint64_t start, elapsed, polls;
    struct air62_sample before, stopped, rejection;
    bool matching_read, correlated_idle, link_changed;
    const char *reason;
};

/* Keep the predicate inputs, including CMD, CI and SACT, exactly as
 * tested. Sample the remaining non-reserved registers separately.
 * Never map an address supplied by the controller. */
static void air62_capture(struct air62_sample *out, struct ahci_port_state s,
    const struct ahci_disk *disk, uint64_t poll, bool stopped, const char *decision) {
    volatile struct hba_port *p = disk->port;
    s.valid = true;
    s.port = disk->port_index;
    s.ghc = hba->ghc;
    s.sctl = p->sctl;
    s.clb = p->clb | ((uint64_t)p->clbu << 32);
    s.fb = p->fb | ((uint64_t)p->fbu << 32);
    trace_owned_fis(&s, disk);
    *out = (struct air62_sample){
        .port = s, .poll = poll, .phase = stopped ? "after-st" : "before-st", .decision = decision,
        .cap = hba->cap, .global_is = hba->is, .pi = hba->pi, .vs = hba->vs,
        .ccc_ctl = hba->ccc_ctl, .ccc_pts = hba->ccc_pts, .em_loc = hba->em_loc,
        .em_ctl = hba->em_ctl, .cap2 = hba->cap2, .bohc = hba->bohc,
        .ie = p->ie, .sntf = p->sntf, .fbs = p->fbs
    };
}

static void air62_print_sample(const struct air62_sample *a) {
    const struct ahci_port_state *s = &a->port;
    if (!s->valid) return;
    console_printf("air62-ssd-snapshot: phase=%s poll=%u decision=%s us=%u port=%u "
        "cmd=%x tfd=%x sig=%x ssts=%x sctl=%x serr=%x is=%x ci=%x sact=%x "
        "clb=%x fb=%x ie=%x sntf=%x fbs=%x fis_valid=%u pio=%x d2h=%x sdb=%x ",
        a->phase, a->poll, a->decision, s->us, (uint64_t)s->port,
        (uint64_t)s->cmd, (uint64_t)s->tfd, (uint64_t)s->sig, (uint64_t)s->ssts,
        (uint64_t)s->sctl, (uint64_t)s->serr, (uint64_t)s->is, (uint64_t)s->ci, (uint64_t)s->sact,
        s->clb, s->fb, (uint64_t)a->ie, (uint64_t)a->sntf, (uint64_t)a->fbs,
        (uint64_t)s->fis_valid, (uint64_t)s->pio, (uint64_t)s->d2h, (uint64_t)s->sdb);
    console_printf("cap=%x ghc=%x global_is=%x pi=%x vs=%x ccc_ctl=%x ccc_pts=%x "
        "em_loc=%x em_ctl=%x cap2=%x bohc=%x\n",
        (uint64_t)a->cap, (uint64_t)s->ghc, (uint64_t)a->global_is, (uint64_t)a->pi,
        (uint64_t)a->vs, (uint64_t)a->ccc_ctl, (uint64_t)a->ccc_pts, (uint64_t)a->em_loc,
        (uint64_t)a->em_ctl, (uint64_t)a->cap2, (uint64_t)a->bohc);
}

static void air62_print_shutdown(const struct air62_shutdown *wait) {
    air62_print_sample(&wait->before);
    air62_print_sample(&wait->stopped);
    air62_print_sample(&wait->rejection);
    for (unsigned i = 0; i < 2; i++) {
        const struct air62_busy *b = &wait->phase[i];
        if (!b->polls) continue;
        console_printf("air62-ssd-busy: phase=%s polls=%u busy=%u first_us=%u last_us=%u "
            "cleared_us=%u transitions=%u end_tfd=%x end_ssts=%x\n",
            i ? "after-st" : "before-st", b->polls, b->busy, b->first_us, b->last_us,
            b->cleared_us, b->transitions, (uint64_t)b->tfd, (uint64_t)b->ssts);
    }
    console_printf("air62-ssd-gate: reason=%s\n", wait->reason);
}

static enum ahci_probe_result air62_wait_ready(const struct ahci_disk *disk,
    struct air62_shutdown *wait, bool stopped) {
    volatile struct hba_port *p = disk->port;
    struct air62_sample *first = stopped ? &wait->stopped : &wait->before;
    while (wait->polls < AIR62_STOP_POLLS) {
        struct ahci_port_state s = {
            .tfd = p->tfd, .ssts = p->ssts, .sig = p->sig, .serr = p->serr, .is = p->is
        };
        wait->polls++;
        s.us = timer_monotonic_us();
        wait->elapsed = s.us - wait->start;
        s.cmd = p->cmd;
        s.ci = p->ci;
        s.sact = p->sact;
        /* Reuse the exact gate samples, with no extra MMIO or clock calls. */
        struct air62_busy *b = &wait->phase[stopped];
        if (b->polls && (s.tfd != b->tfd || s.ssts != b->ssts)) b->transitions++;
        b->polls++;
        if (s.tfd & 0x80) {
            if (!b->busy) b->first_us = s.us;
            b->busy++;
            b->last_us = s.us;
            b->cleared_us = 0;
        } else if (b->tfd & 0x80) b->cleared_us = s.us;
        b->tfd = s.tfd;
        b->ssts = s.ssts;
        const char *reject = NULL;
        if (s.ci) reject = "ci-active";
        else if (s.sact) reject = "sact-active";
        else if (stopped && (s.cmd & (HBA_PORT_CMD_ST | HBA_PORT_CMD_CR))) reject = "engine-active";
        bool unsafe = reject != NULL;
        bool ready = false;
        if (!unsafe) {
            if (wait->elapsed >= AIR62_STOP_US) reject = "deadline";
            else if (!(s.cmd & HBA_PORT_CMD_FRE)) reject = "fis-disabled";
            else if (s.sig != SATA_SIG_ATA) reject = "signature";
            else if (s.is & HBA_PORT_IS_TFES) reject = "task-file-error";
            else if (disk->air62_partition_reads && (s.is & ~HBA_PORT_IS_PRCS)) {
                if ((s.is & ~HBA_PORT_IS_PRCS) != AIR62_READ_IRQS ||
                    (wait->polls != 1 && !wait->matching_read) || !air62_matches_read(disk, &s))
                    reject = "interrupt-status";
                else wait->matching_read = true;
            } else wait->matching_read = false;

            if (!reject) {
                struct ahci_port_state link = s;
                if (wait->matching_read) link.is &= ~AIR62_READ_IRQS;
                if (air62_idle_notification(&link) ||
                    (!s.serr && s.ssts == 0x133 && s.tfd == 0x50)) ready = true;
                else if (s.tfd != 0x80 && s.tfd != 0x50) reject = "task-file-status";
                else if (s.ssts != 0x133 && s.ssts != 0x630) reject = "link-status";
                else if (s.serr && s.serr != 0x50000) reject = "sata-error";
                else if (link.is & ~HBA_PORT_IS_PRCS) reject = "interrupt-status";
                else if (wait->polls == AIR62_STOP_POLLS) reject = "poll-limit";
            }
        }
        if (!stopped && wait->polls == 1 && ready && wait->matching_read)
            wait->correlated_idle = true;
        if (stopped && (s.tfd != 0x80 || s.ssts != 0x133 || s.cmd != 0x114016 ||
                        s.serr != 0x50000 || s.is != HBA_PORT_IS_PRCS || s.sig != SATA_SIG_ATA))
            wait->link_changed = true;
        if (!first->port.valid || reject)
            air62_capture(first->port.valid ? &wait->rejection : first, s, disk, wait->polls,
                          stopped, reject ? reject : wait->matching_read ?
                          (ready ? "read-ready" : "read-wait") : ready ? "ready" : "wait");
        if (reject) {
            wait->reason = reject;
            return unsafe ? AHCI_PROBE_UNSAFE : AHCI_PROBE_FAILED;
        }
        if (ready) {
            wait->reason = "ready";
            return AHCI_PROBE_PASS;
        }
        __asm__ volatile ("pause");
    }
    wait->reason = "poll-limit";
    return AHCI_PROBE_FAILED;
}

/* AHCI 1.3.1 section 10.4.2. Terminal recovery, never a retry of I/O.
 * Do not acknowledge SERR/PxIS, override BSY, edit the live receive page
 * or restart the engine. Only a new reset D2H can prove a response. */
struct air62_recovery {
    const char *result;
    bool unsafe;
    uint64_t hold, elapsed, polls;
    uint32_t asserted_tfd, asserted_ssts, tfd, ssts, serr, is, d2h;
};

static bool air62_reset_owned(const struct ahci_disk *disk) {
    volatile struct hba_port *p = disk->port;
    return hba->ghc == 0x80000002 && hba->pi == 1 && !p->ie &&
        p->cmd == 0x114016 && air61_reset_idle(disk) &&
        (p->clb | ((uint64_t)p->clbu << 32)) == disk->command_list_phys;
}

static bool air62_recovery_sample(const struct ahci_port_state *s,
                                  const struct ahci_disk *disk, bool before) {
    return s->valid && !s->port && !s->ci && !s->sact && !s->sctl &&
        s->cmd == (before ? 0x11c017u : 0x114016u) &&
        s->is == (before ? HBA_PORT_IS_PRCS | AIR62_READ_IRQS : HBA_PORT_IS_PRCS) &&
        s->tfd == (before ? 0x50u : 0x80u) && s->ssts == (before ? 0x630u : 0x133u) &&
        s->sig == SATA_SIG_ATA && s->serr == 0x50000 && s->ghc == 0x80000002 &&
        s->fis_valid && s->d2h == disk->last_read.d2h &&
        s->clb == disk->command_list_phys && s->fb == disk->fis_phys;
}

/* The original deadline is final. Only the specific, continuously busy
 * Slumber -> Active transition seen on port 0 qualifies for one pulse. */
static void air62_terminal_reset(struct ahci_disk *disk, const struct air62_shutdown *w,
                                 struct air62_recovery *out) {
    volatile struct hba_port *p = disk->port;
    const struct air62_busy *b = &w->phase[1];
    const struct ahci_port_state *end = &w->rejection.port;
    out->result = "refused";
    if (w->elapsed < AIR62_STOP_US || w->elapsed >= 2 * AIR62_STOP_US ||
        w->phase[0].polls != 1 || b->polls < 2 || b->busy != b->polls ||
        b->transitions || w->link_changed || !w->correlated_idle ||
        !air62_recovery_sample(&w->before.port, disk, true) ||
        !air62_recovery_sample(&w->stopped.port, disk, false) ||
        !air62_recovery_sample(end, disk, false) ||
        end->us < w->stopped.port.us || w->stopped.port.us < w->before.port.us ||
        disk->last_read.before_is != HBA_PORT_IS_PRCS || disk->air62_unsafe ||
        disk->terminal_reset || !disk->block || disk->block->write || disk->block->flush ||
        !block_claim_available(disk->block, NULL) || !timer_reference_ready() ||
        !air62_matches_read(disk, end) || p->sctl || p->tfd != 0x80 || p->ssts != 0x133 ||
        p->is != HBA_PORT_IS_PRCS || p->serr != 0x50000 || p->sig != SATA_SIG_ATA ||
        !air62_reset_owned(disk)) return;

    /* Quarantine the disk even if the reset response is perfect. */
    disk->failed = true;
    disk->terminal_reset = true;
    p->sctl = HBA_PORT_DET_RESET;
    bool asserted = p->sctl == HBA_PORT_DET_RESET;
    uint64_t start = timer_monotonic_us();
    bool held = timer_delay_us(1000);
    out->hold = timer_monotonic_us() - start;
    out->asserted_tfd = p->tfd;
    out->asserted_ssts = p->ssts;
    out->unsafe = true;
    out->result = "unsafe";
    if ((p->cmd & (HBA_PORT_CMD_ST | HBA_PORT_CMD_CR)) || p->ci || p->sact ||
        p->sctl != HBA_PORT_DET_RESET) return;
    if (!air62_reset_owned(disk)) return;
    p->sctl = 0;
    if (p->sctl || !air62_reset_owned(disk)) return;
    out->unsafe = false;
    if (!asserted || !held || out->hold < 1000 || out->hold >= AIR62_STOP_US ||
        out->asserted_tfd != 0x7f || (out->asserted_ssts & HBA_PORT_DET_MASK)) {
        out->result = "pulse-unproved";
        return;
    }

    uint64_t begin = timer_monotonic_us();
    out->result = "timeout";
    while (out->polls < AIR62_STOP_POLLS) {
        out->polls++;
        out->elapsed = timer_monotonic_us() - begin;
        if (p->sctl || !air62_reset_owned(disk)) {
            out->unsafe = true;
            out->result = "unsafe";
            return;
        }
        if (out->elapsed >= AIR62_STOP_US) return;
        struct ahci_port_state fis = {.fb = disk->fis_phys};
        trace_owned_fis(&fis, disk);
        out->d2h = fis.d2h;
        out->tfd = p->tfd;
        out->ssts = p->ssts;
        out->serr = p->serr;
        out->is = p->is;
        /* Only the PHY and reset diagnostics seen at initial COMRESET.
         * Keep all raw bits for the independent retirement decision. */
        if ((out->serr & ~0x4050002u) || (out->is & ~0x400040u) ||
            (out->d2h != disk->last_read.d2h && out->d2h != 0x01500034)) {
            out->result = "fault";
            return;
        }
        if (out->d2h == 0x01500034 && out->tfd == 0x150 && out->ssts == 0x133 &&
            p->sig == SATA_SIG_ATA && !p->sctl && air62_reset_owned(disk)) {
            out->result = "response";
            return;
        }
        __asm__ volatile ("pause");
    }
}

static void air62_print_recovery(const struct air62_recovery *r) {
    console_printf("air62-ssd-recovery: result=%s hold_us=%u wait_us=%u polls=%u "
        "asserted_tfd=%x asserted_ssts=%x tfd=%x ssts=%x serr=%x is=%x d2h=%x\n",
        r->result, r->hold, r->elapsed, r->polls, (uint64_t)r->asserted_tfd,
        (uint64_t)r->asserted_ssts, (uint64_t)r->tfd, (uint64_t)r->ssts,
        (uint64_t)r->serr, (uint64_t)r->is, (uint64_t)r->d2h);
}

enum ahci_probe_result ahci_air62_stop(void) {
    struct ahci_disk *disk = &disks[0];
    if (disk->air72 || !disk->air62_live || disk->terminal_reset || disk->busy || !block_claim_available(disk->block, NULL))
        return AHCI_PROBE_UNSAFE;

    /* Decide DMA safety independently of device health. A stopped port
     * with a failed read can still save a failure report to the USB. */
    volatile struct hba_port *p = disk->port;
    if (p->ci || p->sact) return AHCI_PROBE_UNSAFE;
    struct air62_shutdown wait = {.start = timer_monotonic_us(), .reason = "prior-failure"};
    enum ahci_probe_result ready = disk->failed ? AHCI_PROBE_FAILED :
        air62_wait_ready(disk, &wait, false);
    if (ready == AHCI_PROBE_UNSAFE || p->ci || p->sact || !stop_commands(p)) {
        air62_print_read(disk);
        air62_print_shutdown(&wait);
        return AHCI_PROBE_UNSAFE;
    }
    if (ready == AHCI_PROBE_PASS) ready = air62_wait_ready(disk, &wait, true);
    if (ready == AHCI_PROBE_UNSAFE || p->ci || p->sact) {
        air62_print_read(disk);
        air62_print_shutdown(&wait);
        return AHCI_PROBE_UNSAFE;
    }
    struct air62_recovery recovery = {0};
    if (ready == AHCI_PROBE_FAILED && wait.elapsed >= AIR62_STOP_US && wait.stopped.port.valid) {
        air62_terminal_reset(disk, &wait, &recovery);
        if (recovery.unsafe || p->ci || p->sact || (p->cmd & (HBA_PORT_CMD_ST | HBA_PORT_CMD_CR)) ||
            (disk->terminal_reset && (p->sctl || !air62_reset_owned(disk)))) {
            air62_print_read(disk);
            air62_print_shutdown(&wait);
            air62_print_recovery(&recovery);
            return AHCI_PROBE_UNSAFE;
        }
    }
    bool stopped = stop_fis(p);
    if (disk->block) block_invalidate(disk->block);
    trace_port(&browse_trace, AHCI_TRACE_RETIRED, p, disk->port_index, disk);
    const struct ahci_port_state *s = &browse_trace.states[AHCI_TRACE_RETIRED];
    air62_print_read(disk);
    air62_print_shutdown(&wait);
    if (recovery.result) air62_print_recovery(&recovery);
    console_printf("air62-ssd-ready: result=%s elapsed_us=%u polls=%u before_tfd=%u before_ssts=%u "
        "stopped_tfd=%u stopped_ssts=%u\n", ready == AHCI_PROBE_PASS ? "ready" : "failed",
        wait.elapsed, wait.polls, (uint64_t)wait.before.port.tfd, (uint64_t)wait.before.port.ssts,
        (uint64_t)wait.stopped.port.tfd, (uint64_t)wait.stopped.port.ssts);
    air6_print_trace(&browse_trace, "air62");
    if (!stopped || !s->valid || s->ci || s->sact ||
        (s->cmd & (HBA_PORT_CMD_ST | HBA_PORT_CMD_CR | HBA_PORT_CMD_FRE | HBA_PORT_CMD_FR)))
        return AHCI_PROBE_UNSAFE;
    disk->air62_live = false;
    if (ready != AHCI_PROBE_PASS || disk->failed || (s->tfd & 0xa9) || (s->is & HBA_PORT_IS_TFES) ||
        (disk->air62_partition_reads && (s->is & ~HBA_PORT_IS_PRCS)) ||
        (s->serr && !air62_idle_notification(s))) return AHCI_PROBE_FAILED;
    return AHCI_PROBE_PASS;
}

enum ahci_probe_result ahci_air62_probe(bool partition, enum air62_view view, ahci_view_check_fn check) {
    if ((check && !partition) || (view != AIR62_EFI && !check) || view > AIR62_EXT4_LAZY) return AHCI_PROBE_REFUSED;
    struct ahci_port_trace trace = {0};
    enum ahci_probe_result result = air6_probe(&trace, true, partition, true, view, check);
    if (browse_view(view) && result == AHCI_PROBE_PASS) browse_trace = trace;
    else air6_print_trace(&trace, "air62");
    return result;
}

enum ahci_probe_result ahci_air61_probe(bool port_state, bool reset, bool partition) {
    struct ahci_port_trace trace = {0};
    enum ahci_probe_result result = air6_probe(port_state || reset ? &trace : NULL, reset, partition, false, AIR62_EFI, NULL);
    air6_print_trace(&trace, "air61");
    return result;
}

enum ahci_probe_result ahci_air61_discovery(void) {
    struct ahci_port_trace trace = {0};
    enum ahci_probe_result result = ahci_discover(&trace);
    struct ahci_disk *disk = &disks[0];
    if (result == AHCI_PROBE_PASS) {
        console_write("air61-ssd-device: pci=1b4b:9183 revision=14 bdf=04:00.0 sectors=236978176 block_size=512\n");
        console_write("air61-ssd-discovery: initializer=normal device=ahci0 read_only=yes\n");
        if (!air61_partition_samples(disk, disk->probe_start_us)) result = AHCI_PROBE_FAILED;
    }
    if (trace.states[AHCI_TRACE_BEFORE_STOP].valid && disk->port && result != AHCI_PROBE_UNSAFE)
        result = air61_retire(disk, &trace, result);
    air6_print_trace(&trace, "air61");
    return result;
}

static bool air61_scratch_equal(const uint8_t *a, const uint8_t *b, uint64_t size) {
    for (uint64_t i = 0; i < size; i++) if (a[i] != b[i]) return false;
    return true;
}

static void air61_scratch_page(const uint8_t seed[32], uint8_t label, uint8_t *page) {
    uint8_t input[34];
    for (unsigned i = 0; i < 32; i++) input[i] = seed[i];
    input[32] = label;
    for (unsigned i = 0; i < AHCI_IO_PAGE_BYTES / 32; i++) {
        input[33] = i;
        sha256_digest(input, sizeof(input), page + i * 32);
    }
}

static bool air61_scratch_gpt(struct ahci_disk *disk, const uint8_t proof[64]) {
    static uint8_t bytes[34 * AHCI_SECTOR_SIZE];
    for (unsigned i = 0; i < 2; i++) {
        uint64_t size = air61_samples[i].sectors * AHCI_SECTOR_SIZE;
        if (!block_read(disk->block, air61_samples[i].lba * AHCI_SECTOR_SIZE, bytes, size)) return false;
        uint8_t actual[32];
        sha256_digest(bytes, size, actual);
        if (!air61_scratch_equal(actual, proof + i * 32, sizeof(actual))) return false;
    }
    return true;
}

static bool air61_scratch_extent(const struct block_gpt_partition *partition, const struct ahci_disk *disk,
    const uint8_t type[16], uint64_t lba, uint64_t sectors) {
    const struct block_device *view = partition->view;
    return air61_scratch_equal(partition->type, type, 16) && view &&
        view->backing == disk->block && !view->write && !view->flush &&
        view->backing_offset == lba * AHCI_SECTOR_SIZE && view->block_count == sectors;
}

/* The spare fixture and the internal partition use distinct layouts. Pin both
 * GPT regions before ever granting a command, and check the layout separately
 * so a mismatched host proof cannot put the write window elsewhere. */
static bool air61_scratch_fixture(struct ahci_disk *disk, const uint8_t proof[64], bool internal) {
    static const uint8_t scratch_type[16] = {
        0xf1, 0x65, 0x03, 0x7a, 0xa3, 0xb9, 0xea, 0x40, 0x8e, 0x6a, 0xd1, 0xe2, 0xba, 0x82, 0x40, 0x70
    };
    static const uint8_t efi_type[16] = {
        0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b
    };
    static const uint8_t linux_type[16] = {
        0xaf, 0x3d, 0xc6, 0x0f, 0x83, 0x84, 0x72, 0x47, 0x8e, 0x79, 0x3d, 0x69, 0xd8, 0x47, 0x7d, 0xe4
    };
    struct block_gpt_map map;
    if (!disk->block || disk->block->write || disk->block->flush ||
        !air61_scratch_gpt(disk, proof) || !block_gpt_scan(disk->block, &map)) return false;
    if (!internal)
        return map.count == 2 && air61_scratch_extent(&map.partitions[1], disk, scratch_type,
                                                     AIR61_SCRATCH_LBA, 3 * AIR61_SCRATCH_PAGE_SECTORS);
    return map.count == 3 &&
        air61_scratch_extent(&map.partitions[0], disk, efi_type, 2048, 2201600) &&
        air61_scratch_extent(&map.partitions[1], disk, linux_type, 2203648, AIR61_WORK_LBA - 2203648) &&
        air61_scratch_extent(&map.partitions[2], disk, scratch_type, AIR61_WORK_LBA, AIR61_WORK_SECTORS);
}

static bool air61_scratch_io(struct ahci_disk *disk, const uint8_t proof[64], bool verify, bool internal) {
    static uint8_t expected[3 * AHCI_IO_PAGE_BYTES], observed[3 * AHCI_IO_PAGE_BYTES];
    const uint64_t lba = internal ? AIR61_WORK_GUARDS_LBA : AIR61_SCRATCH_LBA;
    const uint64_t offset = lba * AHCI_SECTOR_SIZE;
    uint8_t *payload = expected + AHCI_IO_PAGE_BYTES;
    if (!disk->flush_command || !air61_scratch_fixture(disk, proof, internal)) return false;
    air61_scratch_page(proof, 0, expected);
    air61_scratch_page(proof, verify ? 3 : 1, payload);
    air61_scratch_page(proof, 2, expected + 2 * AHCI_IO_PAGE_BYTES);
    if (!ahci_read(disk->block, offset, observed, sizeof(observed)) ||
        !air61_scratch_equal(expected, observed, sizeof(expected))) return false;
    if (!verify) {
        air61_scratch_page(proof, 3, payload);
        disk->scratch_lba = lba;
        disk->scratch_armed = true;
        bool wrote = ahci_write(disk->block, offset + AHCI_IO_PAGE_BYTES, payload, AHCI_IO_PAGE_BYTES);
        bool flushed = wrote && ahci_flush(disk->block);
        disk->scratch_armed = false;
        if (!flushed || disk->scratch_writes != AIR61_SCRATCH_PAGE_SECTORS || disk->scratch_flushes != 1 ||
            !ahci_read(disk->block, offset, observed, sizeof(observed)) ||
            !air61_scratch_equal(expected, observed, sizeof(expected))) return false;
    }
    if (internal) {
        block_forget(disk->block);
        if (!air61_scratch_gpt(disk, proof)) return false;
    }
    if (timer_monotonic_us() - disk->probe_start_us >= AIR61_SSD_PROBE_US) return false;
    char hash[65];
    air61_hash(observed, sizeof(observed), hash);
    console_printf("air61-scratch: pages-sha256=%s lba=%u sectors=%u writes=%u flushes=%u\n",
        hash, lba + AIR61_SCRATCH_PAGE_SECTORS, (uint64_t)AIR61_SCRATCH_PAGE_SECTORS,
        (uint64_t)disk->scratch_writes, (uint64_t)disk->scratch_flushes);
    return true;
}

enum ahci_probe_result ahci_air61_scratch(const uint8_t proof[64], bool verify, bool internal) {
    struct ahci_port_trace trace = {0};
    enum ahci_probe_result result = ahci_discover(&trace);
    struct ahci_disk *disk = &disks[0];
    if (result == AHCI_PROBE_PASS) {
        uint64_t claim = block_claim_raw(disk->block, NULL);
        bool ok = claim && air61_scratch_io(disk, proof, verify, internal);
        result = air61_retire(disk, &trace, ok ? AHCI_PROBE_PASS : AHCI_PROBE_FAILED);
        if (result != AHCI_PROBE_UNSAFE && claim && !block_claim_release(claim))
            result = AHCI_PROBE_UNSAFE;
    } else if (trace.states[AHCI_TRACE_BEFORE_STOP].valid && disk->port && result != AHCI_PROBE_UNSAFE) {
        result = air61_retire(disk, &trace, result);
    }
    air6_print_trace(&trace, "air61");
    return result;
}

void ahci_print_status(void) {
    uint64_t flags = irq_save();
    uint64_t commands = commands_issued, windows = service_windows;
    uint64_t rejected = busy_rejects, failures = failed_commands;
    irq_restore(flags);
    console_printf("ahci: commands=%u service_windows=%u busy_rejects=%u failures=%u\n",
        commands, windows, rejected, failures);
}
