#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#define AHCI_POLL_LIMIT 1000
#define AHCI_SERVICE_LIMIT 4
#define SRVROS_AHCI_HOST_TEST
#include "../kernel/src/drivers/ahci.c"
static struct hba_port model;
static struct hba_command_header header;
static struct hba_command_table table;
static uint8_t buffer[4096];
static uint64_t now, current_space;
static unsigned polls, behavior, issued_polls;
static bool services_enabled, in_service, io_active;
static unsigned yields, profile_depth;
static struct ahci_disk *active_disk;
static const char *failure_phase,*failure_reason;
static uint64_t failure_ci,failure_is,failure_elapsed;
static unsigned failure_logs;
static uint64_t probe_reads[74];
static bool short_efi, changed_efi;
static unsigned probe_count;
static uint8_t primary_gpt[34 * AHCI_SECTOR_SIZE];
static uint8_t backup_gpt[33 * AHCI_SECTOR_SIZE], scratch_medium[3 * AHCI_IO_PAGE_BYTES];
static bool short_write, flush_error;
static unsigned model_writes, model_flushes;
static uint64_t model_scratch_lba = AIR61_SCRATCH_LBA;
static uint64_t batched_lba[128];
static unsigned batched_sectors[128], batch_count;
static volatile struct hba_port *reset_port;
static uint32_t *reset_fis;
static unsigned reset_pulses;
static struct hba_port *discovery_port;
enum reset_case { RESET_READY, RESET_NO_STATUS, RESET_FROZEN, RESET_SHORT_PULSE, RESET_STAYS_BUSY };
static enum reset_case reset_case;
void latency_enter(enum latency_site site) { assert(site==LATENCY_AHCI); profile_depth++; }
void latency_leave(enum latency_site site) { assert(site==LATENCY_AHCI && profile_depth); profile_depth--; }
uint64_t block_test_irq_save(void) { return 0; }
void block_test_irq_restore(uint64_t flags) { assert(flags == 0); }
bool scheduler_io_begin(void) {
    if (!services_enabled || in_service) return false;
    assert(!io_active); io_active=true; return true;
}
bool scheduler_io_active(void) { return io_active; }
void scheduler_io_end(void) { assert(io_active && !in_service); io_active=false; }
bool scheduler_io_yield(void) {
    if (!io_active) return false;
    assert(io_active && current_space==2 && profile_depth==0 && active_disk->busy);
    yields++;
    in_service=true;
    uint8_t saved[4096]; memcpy(saved,buffer,sizeof(saved));
    struct block_device dev={.private_data=active_disk};
    uint8_t byte=0xff;
    assert(!ahci_write(&dev,0,&byte,1)); /* Never overwrite an in-flight bounce buffer. */
    assert(!memcmp(saved,buffer,sizeof(saved)));
    struct ahci_disk another=*active_disk; another.busy=false;
    dev.private_data=&another;
    assert(!ahci_read(&dev,0,&byte,1)); /* Cross-device storage rejected in service scope. */
    in_service=false;
    if (behavior==5 || (behavior==10 && yields==6) || (behavior==15 && yields==AHCI_SERVICE_LIMIT) || (behavior==17 && yields==AHCI_SERVICE_LIMIT+3)) model.ci=0;
    if (behavior==6 || (behavior==16 && yields==AHCI_SERVICE_LIMIT) || (behavior==17 && yields==3)) model.tfd=0;
    return true;
}
static const char *shutdown_reason;
static unsigned shutdown_samples;
void console_printf(const char *fmt, ...) {
    if (strstr(fmt, "air62-ssd-gate:")) {
        va_list args;
        va_start(args, fmt);
        shutdown_reason = va_arg(args, const char *);
        va_end(args);
    }
    if (strstr(fmt, "air62-ssd-snapshot:")) shutdown_samples++;
    if (!strstr(fmt,"failed; disk offline phase=")) return;
    va_list args;va_start(args,fmt);
    (void)va_arg(args,uint64_t);(void)va_arg(args,uint64_t);
    failure_phase=va_arg(args,const char *);failure_reason=va_arg(args,const char *);
    (void)va_arg(args,uint64_t);failure_elapsed=va_arg(args,uint64_t);
    (void)va_arg(args,uint64_t);(void)va_arg(args,uint64_t);
    failure_ci=va_arg(args,uint64_t);failure_is=va_arg(args,uint64_t);
    (void)va_arg(args,uint64_t);(void)va_arg(args,uint64_t);
    va_end(args);failure_logs++;
}
void console_write(const char *s) { (void)s; }
uint64_t vmm_current_address_space(void) { return current_space; }
uint64_t vmm_kernel_address_space(void) { return 1; }
void vmm_switch_address_space(uint64_t s) { current_space=s; }
bool vmm_virt_to_phys(uint64_t v, uint64_t *p) { *p=v; return true; }
bool vmm_map_page(uint64_t v, uint64_t p, uint64_t f) { (void)v;(void)p;(void)f; return true; }
bool timer_reference_ready(void) { return true; }
static unsigned terminal_case, terminal_pulses;
bool timer_delay_us(uint64_t delay) {
    if (terminal_case) {
        assert(delay == 1000 && model.sctl == 1 && !terminal_pulses && model.cmd == 0x114016);
        terminal_pulses++;
        now += delay;
        model.tfd = 0x7f;
        model.ssts = 0x100;
        return terminal_case != 12;
    }
    assert(reset_port && delay == 1000 && reset_port->sctl == 0x301 && !reset_pulses);
    reset_pulses++;
    if (reset_case == RESET_SHORT_PULSE) return false;
    now += delay;
    return true;
}
static void make_air61_identify(uint8_t *identify) {
    const char name[] = "APPLE SSD SD0128F";
    for (unsigned i = 0; i < 40; i++) identify[54 + (i ^ 1)] = i < sizeof(name) - 1 ? name[i] : ' ';
    for (unsigned i = 0; i < 8; i++) identify[200 + i] = AIR6_SSD_SECTORS >> (8 * i);
    identify[167] = 4;
}

enum shutdown_case {
    NO_SHUTDOWN, WAKE_BEFORE, WAKE_AFTER, ALWAYS_BUSY, CLOCK_STALLED, AT_DEADLINE,
    JUST_IN_TIME, HARD_ERROR, DMA_APPEARS, LATE_BUSY, LOST_CLOCK, SHARED_BUDGET
};
static enum shutdown_case shutdown_test;

uint64_t timer_monotonic_us(void) {
    if (terminal_case && terminal_pulses && !model.sctl) {
        if (terminal_case != 16) now += 1000;
        if (terminal_case == 14) model.sact = 1;
        model.tfd = 0x150;
        model.ssts = 0x133;
        model.serr = 0x4050002;
        model.is = terminal_case == 13 ? HBA_PORT_IS_TFES : 0x400040;
        if (terminal_case < 15) ((uint32_t *)pmm_phys_to_virt(model.fb))[16] = 0x01500034;
        return now;
    }
    if (behavior == 25 && !(model.cmd & HBA_PORT_CMD_FRE)) model.is &= ~0x21u;
    if (shutdown_test) {
        polls++;
        if (shutdown_test != CLOCK_STALLED) now += 1000;
        if (!(model.cmd & HBA_PORT_CMD_FRE)) {
            if (shutdown_test == LATE_BUSY) model.tfd = 0x80;
            return now;
        }
        if (shutdown_test == WAKE_AFTER && polls == 2) {
            model.tfd = 0x80;
            model.ssts = 0x133;
        }
        if (polls == 4) {
            if (shutdown_test == HARD_ERROR) model.is |= HBA_PORT_IS_TFES;
            if (shutdown_test == DMA_APPEARS) model.sact = 1;
            if (shutdown_test == LOST_CLOCK) now = 0;
        }
        if (((shutdown_test == WAKE_AFTER || shutdown_test == WAKE_BEFORE) && polls == 5) ||
            (shutdown_test == AT_DEADLINE && polls == 500) ||
            (shutdown_test == JUST_IN_TIME && polls == 498) ||
            (shutdown_test == SHARED_BUDGET && polls == 499)) {
            model.tfd = 0x50;
            model.ssts = 0x630;
        }
        assert(polls <= AIR62_STOP_POLLS + 2);
        return now;
    }
    if (discovery_port) {
        struct ahci_disk *disk = &disks[0];
        now += 10;
        if (discovery_port->cmd & HBA_PORT_CMD_ST) {
            discovery_port->cmd &= ~HBA_PORT_CMD_FR;
            if (discovery_port->ci) {
                assert(disk->command_table->cfis[2] == ATA_CMD_IDENTIFY);
                assert(!(disk->command_list->flags & (1u << 6)));
                make_air61_identify(disk->io_buffer);
                disk->command_list->prdbc = AHCI_SECTOR_SIZE;
                discovery_port->ci = 0;
            }
        } else if (discovery_port->cmd & HBA_PORT_CMD_FRE) {
            discovery_port->cmd |= HBA_PORT_CMD_FR;
            if (reset_pulses && discovery_port->sctl == 0x300) {
                uint32_t *fis = pmm_phys_to_virt(disk->fis_phys);
                fis[0x40 / 4] = 0x00504034;
                discovery_port->tfd = 0x50;
            }
        }
        return now;
    }
    if (reset_port) {
        polls++;
        if (reset_case != RESET_FROZEN) now += 250000;
        if (reset_pulses && reset_port->sctl == 0x300 &&
            (reset_case == RESET_READY || reset_case == RESET_STAYS_BUSY)) {
            *reset_fis = 0x00504034;
            if (reset_case == RESET_READY) reset_port->tfd = 0x50;
        }
        return now;
    }
    if (behavior != 4 && behavior != 15 && behavior != 16 && behavior != 17) now += behavior >= 5 ? 1000 : 100000;
    polls++;
    if(behavior==14 && model.tfd && polls==2) { model.tfd=0;now+=AHCI_COMMAND_TIMEOUT_US; }
    if(model.ci) {
#ifdef SRVROS_AHCI_QEMU_VERIFY
        if (behavior >= 200) {
            uint8_t *fis = table.cfis;
            unsigned lba = fis[4] | (fis[5] << 8) | (fis[6] << 16);
            unsigned bytes = fis[12] * AHCI_SECTOR_SIZE;
            if (fis[2] == ATA_CMD_FLUSH_CACHE_EXT) {
                assert(!bytes && !lba);
                if (behavior == 202) model.is = HBA_PORT_IS_TFES;
            } else {
                assert(lba >= VM_DATA_START && bytes && bytes <= sizeof(buffer));
                unsigned pos = (lba - VM_DATA_START) * AHCI_SECTOR_SIZE;
                assert(pos + bytes <= sizeof(scratch_medium));
                if (fis[2] == ATA_CMD_WRITE_DMA_EXT) {
                    memcpy(scratch_medium + pos, buffer, bytes);
                    if (behavior == 201) bytes--;
                } else {
                    assert(fis[2] == ATA_CMD_READ_DMA_EXT);
                    memcpy(buffer, scratch_medium + pos, bytes);
                    if (behavior == 203) buffer[bytes-1] ^= 1;
                }
            }
            header.prdbc = bytes;
            model.ci = 0;
            return now;
        }
#endif
        if (behavior>=110 && behavior<=113) {
            uint8_t *fis=table.cfis;
            unsigned lba=fis[4] | (fis[5]<<8) | (fis[6]<<16);
            unsigned bytes=fis[12]*512;
            if (fis[2]==ATA_CMD_FLUSH_CACHE_EXT) {
                assert(!lba && !bytes && commands_issued==2);
                if (behavior==112) model.is=HBA_PORT_IS_TFES;
            } else {
                assert(lba==AIR72_ROOT+800 && bytes==4096);
                if (fis[2]==ATA_CMD_WRITE_DMA_EXT) {
                    assert(commands_issued==1);
                    memcpy(scratch_medium,buffer,bytes);
                    if (behavior==111) bytes--;
                } else {
                    assert(fis[2]==ATA_CMD_READ_DMA_EXT && commands_issued==3);
                    memcpy(buffer,scratch_medium,bytes);
                    if (behavior==113) buffer[4095]^=1;
                }
            }
            header.prdbc=bytes;
            model.ci=0;
            return now;
        }
        if (behavior>=101 && behavior<=105) {
            assert(table.cfis[2]==ATA_CMD_SMART && table.cfis[5]==0x4f && table.cfis[6]==0xc2);
            assert(!(header.flags & (1u<<6)) && !table.cfis[4] && !table.cfis[7]);
            uint32_t *fis=pmm_phys_to_virt(model.fb);
            fis[16]=0x00504034;
            if (table.cfis[3]==SMART_RETURN_STATUS) {
                assert(commands_issued==1 && !table.cfis[12] && !header.prdt_length);
                fis[17]=behavior==102?0x2cf400:behavior==103?0:0xc24f00;
            } else {
                assert(commands_issued==2 && table.cfis[3]==SMART_READ_DATA && table.cfis[12]==1);
                assert(header.prdt_length==1 && table.prdt[0].dbc_i==0x800001ff);
                memset(buffer,0,512);
                buffer[0]=1;buffer[2]=194;buffer[5]=99;buffer[6]=91;buffer[7]=38;buffer[12]=1;
                for(unsigned i=0;i<511;i++) buffer[511]-=buffer[i];
                if(behavior==104) buffer[511]++;
                header.prdbc=behavior==105?511:512;
            }
            model.is=1;model.ci=0;
        }
        if (behavior == 22) {
            uint8_t opcode = table.cfis[2];
            unsigned count = table.cfis[12];
            uint64_t lba = (uint64_t)table.cfis[4] | (uint64_t)table.cfis[5] << 8 |
                (uint64_t)table.cfis[6] << 16 | (uint64_t)table.cfis[8] << 24;
            size_t size = count * AHCI_SECTOR_SIZE;
            if (opcode == ATA_CMD_READ_DMA_EXT) {
                assert(count && count <= AIR61_SCRATCH_PAGE_SECTORS && !(header.flags & (1u << 6)));
                if (lba < 34) {
                    assert(lba + count <= 34);
                    memcpy(buffer, primary_gpt + lba * AHCI_SECTOR_SIZE, size);
                } else if (lba >= AIR6_SSD_SECTORS - 33) {
                    assert(lba + count <= AIR6_SSD_SECTORS);
                    memcpy(buffer, backup_gpt + (lba - (AIR6_SSD_SECTORS - 33)) * AHCI_SECTOR_SIZE, size);
                } else {
                    assert(lba >= model_scratch_lba && lba + count <= model_scratch_lba + 24);
                    memcpy(buffer, scratch_medium + (lba - model_scratch_lba) * AHCI_SECTOR_SIZE, size);
                }
            } else if (opcode == ATA_CMD_WRITE_DMA_EXT) {
                assert(count == 1 && (header.flags & (1u << 6)) &&
                       lba == model_scratch_lba + AIR61_SCRATCH_PAGE_SECTORS + model_writes);
                model_writes++;
                if (short_write) size--;
                memcpy(scratch_medium + (lba - model_scratch_lba) * AHCI_SECTOR_SIZE, buffer, size);
            } else {
                assert(opcode == ATA_CMD_FLUSH_CACHE_EXT && !(header.flags & (1u << 6)) &&
                       count == 0 && lba == 0 && model_writes == AIR61_SCRATCH_PAGE_SECTORS);
                model_flushes++;
                if (flush_error) model.is = HBA_PORT_IS_TFES;
            }
            header.prdbc = size;
            model.ci = 0;
        }
        if (behavior == 23 || behavior == 24) {
            assert(table.cfis[2] == ATA_CMD_READ_DMA_EXT && !(header.flags & (1u << 6)));
            assert((!model.is || model.is == HBA_PORT_IS_PRCS) && table.prdt[0].dbc_i == 0x80000fff);
            model.is |= 0x21;
            model.ci = 0;
            header.prdbc = behavior == 23 ? 4096 : 4095;
            ((uint32_t *)pmm_phys_to_virt(model.fb))[16] = 0x00504034;
        }
        if (behavior == 20 || behavior == 21) {
            unsigned count = table.cfis[12];
            uint64_t lba = (uint64_t)table.cfis[4] | (uint64_t)table.cfis[5] << 8 |
                (uint64_t)table.cfis[6] << 16 | (uint64_t)table.cfis[8] << 24;
            assert(table.cfis[2] == ATA_CMD_READ_DMA_EXT && count >= 1 && count <= 8 &&
                   table.cfis[13] == 0 && !(header.flags & (1u << 6)) && batch_count < 128);
            assert((table.prdt[0].dbc_i & 0x3fffff) == count * AHCI_SECTOR_SIZE - 1);
            batched_lba[batch_count] = lba;
            batched_sectors[batch_count++] = count;
            for (unsigned i = 0; i < count; i++) {
                uint8_t *sector = buffer + i * AHCI_SECTOR_SIZE;
                if (lba + i < 34) memcpy(sector, primary_gpt + (lba + i) * AHCI_SECTOR_SIZE, AHCI_SECTOR_SIZE);
                else memset(sector, lba + i, AHCI_SECTOR_SIZE);
            }
            header.prdbc = count * AHCI_SECTOR_SIZE - (behavior == 21);
            model.ci = 0;
        }
        if (behavior == 18 || behavior == 19) {
            unsigned count = table.cfis[12];
            assert(table.cfis[2] == ATA_CMD_READ_DMA_EXT && count ==
                   (disks[0].air62_view != AIR62_EFI && disks[0].air62_fs_active && probe_count == 72 ? 2 :
                    probe_count < 68 || probe_count >= 72 ? 1 : 8) &&
                   !(header.flags & (1u << 6)) && probe_count < 74);
            probe_reads[probe_count++] = (uint64_t)table.cfis[4] |
                (uint64_t)table.cfis[5] << 8 | (uint64_t)table.cfis[6] << 16 |
                (uint64_t)table.cfis[8] << 24;
            if (disks[0].air62_read_only) {
                uint64_t n = probe_reads[probe_count - 1];
                if (n < 34) memcpy(buffer, primary_gpt + 512 * n, 512);
                else if (n >= AIR6_SSD_SECTORS - 33)
                    memcpy(buffer, backup_gpt + 512 * (n - (AIR6_SSD_SECTORS - 33)), 512);
                else {
                    if (count == 1 && probe_count <= 72) assert(n == 4096);
                    for (unsigned i = 0; i < count; i++) memset(buffer + i * 512, n + i, 512);
                    if (n == 4096) {
                        buffer[510] = 0x55;
                        buffer[511] = 0xaa;
                        if (count == 8 && changed_efi) buffer[0] ^= 1;
                    }
                }
            }
            header.prdbc = count * 512 - (behavior == 19 || (count == 8 && short_efi));
            model.ci = 0;
        }
        if((behavior==11 || behavior==12) && ++issued_polls==2) {
            model.ci=0;now+=AHCI_COMMAND_TIMEOUT_US;
            if(behavior==12) model.is=HBA_PORT_IS_TFES;
        }
        if(behavior==0 || behavior==6 || behavior==8 || behavior==14 || behavior==16) model.ci=0;
        if(behavior==2) model.is=HBA_PORT_IS_TFES;
        if(behavior==3) { model.is=HBA_PORT_IS_TFES; model.ci=0; }
    }
    return now;
}
static struct ahci_disk setup(unsigned mode) {
    memset(&model,0,sizeof(model)); memset(&header,0,sizeof(header)); memset(&table,0,sizeof(table));
    assert(profile_depth==0);
    failure_logs=0;failure_phase=failure_reason=NULL;failure_ci=failure_is=failure_elapsed=0;
    services_enabled=in_service=io_active=false; yields=0; last_service_us=0; commands_issued=0;
    hba_physical=0x1000; now=0; polls=issued_polls=0; behavior=mode; current_space=2;
    return (struct ahci_disk){.port=&model,.command_list=&header,.command_table=&table,
        .io_buffer=buffer,.sectors=8,.flush_command=ATA_CMD_FLUSH_CACHE_EXT};
}
static unsigned dma_calls,dma_fail,dma_frees;
static bool dma_live[5];
static _Alignas(4096) uint8_t dma_pages[5][4096];
uint64_t pmm_alloc_frame_tagged(enum pmm_frame_tag tag) {
    assert(tag==PMM_FRAME_DMA);unsigned n=++dma_calls;
    if(n==dma_fail)return 0;
    assert(n<=4);dma_live[n]=true;return n*4096;
}
void *pmm_phys_to_virt(uint64_t p) { assert(p/4096<=4);return dma_pages[p/4096]; }
void pmm_free_frame(uint64_t p) { assert(p && p/4096<=4 && dma_live[p/4096]);dma_live[p/4096]=false;dma_frees++; }
static void allocation_contract(void) {
    for(unsigned fail=1;fail<=4;fail++) {
        struct ahci_disk d={0};dma_calls=dma_frees=0;dma_fail=fail;memset(dma_live,0,sizeof(dma_live));
        assert(!allocate_port_memory(&d));
        assert(dma_frees==dma_calls-1);
        assert(!d.command_list_phys && !d.fis_phys && !d.command_table_phys && !d.io_buffer_phys);
        for(unsigned i=1;i<=4;i++)assert(!dma_live[i]);
    }
}
static bool terminal_read(void *context) {
    struct block_device *dev=context;
    uint8_t byte;
    assert(!ahci_run_polled(dev,terminal_read,dev));
    assert(!issue_command(&disks[1],ATA_CMD_READ_DMA_EXT,0,1,false));
    return ahci_read(dev,0,&byte,1) && ahci_write(dev,0,&byte,1) && ahci_flush(dev);
}
static void air61_probe_contract(void) {
    struct pci_device pci = {.bus=4, .vendor_id=0x1b4b, .device_id=0x9183,
        .revision=0x14, .class_code=1, .subclass=6, .prog_if=1};
    assert(air61_controller(&pci));
    pci.revision++;
    assert(!air61_controller(&pci));
    uint8_t identify[512] = {0};
    make_air61_identify(identify);
    assert(air61_identify(identify));
    identify[213] = 0x50;
    identify[235] = 2;
    assert(!air61_identify(identify));
    identify[235] = 1;
    assert(air61_identify(identify));
    identify[54] ^= 1;
    assert(!air61_identify(identify));

    struct ahci_disk disk = setup(18);
    probe_count = 0;
    assert(air61_read_samples(&disk, 0) && probe_count == 68);
    for (unsigned i = 0; i < 34; i++) assert(probe_reads[i] == i);
    for (unsigned i = 0; i < 33; i++) assert(probe_reads[34 + i] == AIR6_SSD_SECTORS - 33 + i);
    assert(probe_reads[67] == 2048);
    assert(!air61_read_sector(&disk, ATA_CMD_WRITE_DMA_EXT, 0));

    disk = setup(19);
    probe_count = 0;
    assert(!air61_read_samples(&disk, 0) && probe_count == 1);
    disk = setup(18);
    probe_count = 0;
    now = AIR61_SSD_PROBE_US;
    assert(!air61_read_samples(&disk, 0) && !probe_count);
}

static void put_le(uint8_t *out, uint64_t value, unsigned size) {
    for (unsigned i = 0; i < size; i++) out[i] = value >> (8 * i);
}

static uint32_t fixture_crc(const uint8_t *bytes, unsigned count) {
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < count; i++) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static void air61_partition_contract(void) {
    primary_gpt[450] = 0xee;
    put_le(primary_gpt + 454, 1, 4);
    put_le(primary_gpt + 458, AIR6_SSD_SECTORS - 1, 4);
    put_le(primary_gpt + 510, 0xaa55, 2);
    uint8_t *gpt = primary_gpt + 512;
    uint8_t *entries = primary_gpt + 1024;
    memcpy(gpt, "EFI PART", 8);
    put_le(gpt + 8, 0x10000, 4);
    put_le(gpt + 12, 92, 4);
    put_le(gpt + 24, 1, 8);
    put_le(gpt + 32, AIR6_SSD_SECTORS - 1, 8);
    put_le(gpt + 40, 34, 8);
    put_le(gpt + 48, AIR6_SSD_SECTORS - 34, 8);
    gpt[56] = 1;
    put_le(gpt + 72, 2, 8);
    put_le(gpt + 80, 128, 4);
    put_le(gpt + 84, 128, 4);
    memcpy(entries, "\x28\x73\x2a\xc1\x1f\xf8\xd2\x11\xba\x4b\x00\xa0\xc9\x3e\xc9\x3b", 16);
    entries[16] = 1;
    put_le(entries + 32, 2048, 8);
    put_le(entries + 40, 4095, 8);
    put_le(gpt + 88, fixture_crc(entries, 128 * 128), 4);
    put_le(gpt + 16, fixture_crc(gpt, 92), 4);

    block_init();
    struct ahci_disk disk = setup(20);
    disk.probe_partition = true;
    batch_count = 0;
    assert(air61_register_probe(&disk, 0) && batch_count >= 4);
    const uint64_t want[] = {2048, 2080, 2088, 4088};
    for (unsigned i = 0; i < 4; i++) {
        unsigned n = batch_count - 4 + i;
        assert(batched_lba[n] == want[i] && batched_sectors[n] == 8);
    }
    struct block_device *view = block_find("airssdp1");
    assert(view && block_parent(view) == disk.block && !view->write && !disk.block->write);
    uint8_t data[4096];
    assert(block_read(view, 32 * 512, data, sizeof(data)));
    for (unsigned i = 0; i < sizeof(data); i++) assert(data[i] == (uint8_t)(2080 + i / 512));
    unsigned before = batch_count;
    assert(!block_enable_partition_writes(view) && !block_write(view, 0, data, sizeof(data)));
    assert(!block_read(view, 2047 * 512, data, sizeof(data)) && batch_count == before);
    assert(!issue_command(&disk, ATA_CMD_FLUSH_CACHE_EXT, 0, 0, false));
    block_invalidate(disk.block);
    assert(!block_read(view, 0, data, sizeof(data)) && batch_count == before);

    block_init();
    disk = setup(21);
    disk.probe_partition = true;
    batch_count = 0;
    assert(!air61_register_probe(&disk, 0) && batch_count == 1);
    block_init();
    disk = setup(20);
    disk.probe_partition = true;
    now = AIR61_SSD_PROBE_US;
    batch_count = 0;
    assert(!air61_register_probe(&disk, 0) && batch_count == 0);
    puts("air61-ahci-partition: PASS GPT views, four 4 KiB reads, deadline, short DMA and write refusal");
}

static void start_scratch_model(struct ahci_disk *disk) {
    block_init();
    *disk = setup(22);
    disk->probe_partition = true;
    disk->sectors = AIR6_SSD_SECTORS;
    disk->block = block_register("ahci0", AHCI_SECTOR_SIZE, disk->sectors, ahci_read, NULL, disk);
    assert(disk->block && !disk->block->write && !disk->block->flush);
    disk->block->max_transfer_bytes = AHCI_IO_PAGE_BYTES;
    model_writes = model_flushes = 0;
    short_write = flush_error = false;
}

static void air61_scratch_proof(uint8_t proof[64]) {
    uint8_t *gpt = primary_gpt + 512;
    uint8_t *entries = primary_gpt + 1024;
    put_le(gpt + 88, fixture_crc(entries, 128 * 128), 4);
    put_le(gpt + 16, 0, 4);
    put_le(gpt + 16, fixture_crc(gpt, 92), 4);
    memcpy(backup_gpt, entries, 128 * 128);
    uint8_t *backup_header = backup_gpt + 128 * 128;
    memcpy(backup_header, gpt, 512);
    put_le(backup_header + 24, AIR6_SSD_SECTORS - 1, 8);
    put_le(backup_header + 32, 1, 8);
    put_le(backup_header + 72, AIR6_SSD_SECTORS - 33, 8);
    put_le(backup_header + 16, 0, 4);
    put_le(backup_header + 16, fixture_crc(backup_header, 92), 4);
    sha256_digest(primary_gpt, sizeof(primary_gpt), proof);
    sha256_digest(backup_gpt, sizeof(backup_gpt), proof + 32);
}

static void air61_scratch_contract(void) {
    uint8_t *entries = primary_gpt + 1024;
    uint8_t *entry = entries + 128;
    memcpy(entry, "\xf1\x65\x03\x7a\xa3\xb9\xea\x40\x8e\x6a\xd1\xe2\xba\x82\x40\x70", 16);
    entry[16] = 2;
    put_le(entry + 32, AIR61_SCRATCH_LBA, 8);
    put_le(entry + 40, AIR61_SCRATCH_LBA + 23, 8);
    uint8_t proof[64], initial[sizeof(scratch_medium)];
    air61_scratch_proof(proof);
    for (unsigned i = 0; i < 3; i++) air61_scratch_page(proof, i, initial + i * AHCI_IO_PAGE_BYTES);
    memcpy(scratch_medium, initial, sizeof(initial));

    struct ahci_disk disk;
    start_scratch_model(&disk);
    assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, AIR61_SCRATCH_LBA + 8, 1, true));
    disk.scratch_lba = AIR61_SCRATCH_LBA;
    disk.scratch_armed = true;
    assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, AIR61_SCRATCH_LBA + 7, 1, true));
    assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, AIR61_SCRATCH_LBA + 8, 2, true));
    assert(!ahci_flush(disk.block) && !commands_issued);
    disk.scratch_armed = false;
    proof[32] ^= 1;
    assert(!air61_scratch_io(&disk, proof, false, false) && !model_writes && !model_flushes);
    proof[32] ^= 1;

    start_scratch_model(&disk);
    assert(air61_scratch_io(&disk, proof, false, false) && model_writes == 8 && model_flushes == 1);
    assert(!memcmp(scratch_medium, initial, AHCI_IO_PAGE_BYTES));
    assert(!memcmp(scratch_medium + 2 * AHCI_IO_PAGE_BYTES, initial + 2 * AHCI_IO_PAGE_BYTES, AHCI_IO_PAGE_BYTES));
    assert(memcmp(scratch_medium + AHCI_IO_PAGE_BYTES, initial + AHCI_IO_PAGE_BYTES, AHCI_IO_PAGE_BYTES));
    start_scratch_model(&disk);
    assert(air61_scratch_io(&disk, proof, true, false) && !model_writes && !model_flushes);
    assert(!air61_scratch_io(&disk, proof, false, false) && !model_writes && !model_flushes);
    scratch_medium[0] ^= 1;
    assert(!air61_scratch_io(&disk, proof, true, false) && !model_writes && !model_flushes);

    start_scratch_model(&disk);
    memcpy(scratch_medium, initial, sizeof(initial));
    short_write = true;
    assert(!air61_scratch_io(&disk, proof, false, false) && model_writes == 1 && !model_flushes && !disk.scratch_armed);
    start_scratch_model(&disk);
    memcpy(scratch_medium, initial, sizeof(initial));
    flush_error = true;
    assert(!air61_scratch_io(&disk, proof, false, false) && model_writes == 8 && model_flushes == 1 && disk.failed);
    puts("air61-ahci-scratch: PASS grant bounds, fixture refusal, exact write/flush, reboot verify, short DMA and flush failure");
}

static void air61_work_contract(void) {
    uint8_t *efi = primary_gpt + 1024;
    uint8_t *linux_root = efi + 128;
    uint8_t *work = linux_root + 128;
    memcpy(work, linux_root, 128);
    work[16] = 3;
    put_le(efi + 40, 2203647, 8);
    memcpy(linux_root, "\xaf\x3d\xc6\x0f\x83\x84\x72\x47\x8e\x79\x3d\x69\xd8\x47\x7d\xe4", 16);
    put_le(linux_root + 32, 2203648, 8);
    put_le(linux_root + 40, AIR61_WORK_LBA - 1, 8);
    put_le(work + 32, AIR61_WORK_LBA, 8);
    put_le(work + 40, AIR61_WORK_LBA + AIR61_WORK_SECTORS - 1, 8);

    uint8_t proof[64], initial[sizeof(scratch_medium)];
    struct ahci_disk disk;
    model_scratch_lba = AIR61_WORK_GUARDS_LBA;
    put_le(linux_root + 40, AIR61_WORK_LBA - 2, 8);
    air61_scratch_proof(proof);
    start_scratch_model(&disk);
    assert(!air61_scratch_io(&disk, proof, false, true) && !model_writes && !model_flushes);
    put_le(linux_root + 40, AIR61_WORK_LBA - 1, 8);
    air61_scratch_proof(proof);
    for (unsigned i = 0; i < 3; i++) air61_scratch_page(proof, i, initial + i * AHCI_IO_PAGE_BYTES);
    memcpy(scratch_medium, initial, sizeof(initial));
    start_scratch_model(&disk);
    assert(!air61_scratch_io(&disk, proof, false, false) && !model_writes && !model_flushes);

    disk.scratch_lba = AIR61_WORK_GUARDS_LBA;
    disk.scratch_armed = true;
    assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, AIR61_WORK_LBA - 1, 1, true));
    assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, AIR61_WORK_GUARDS_LBA, 1, true));
    assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, AIR61_WORK_GUARDS_LBA + 16, 1, true));
    assert(!ahci_flush(disk.block) && !model_writes && !model_flushes);

    start_scratch_model(&disk);
    assert(air61_scratch_io(&disk, proof, false, true) && model_writes == 8 && model_flushes == 1);
    assert(!memcmp(scratch_medium, initial, AHCI_IO_PAGE_BYTES));
    assert(!memcmp(scratch_medium + 2 * AHCI_IO_PAGE_BYTES, initial + 2 * AHCI_IO_PAGE_BYTES, AHCI_IO_PAGE_BYTES));
    start_scratch_model(&disk);
    assert(air61_scratch_io(&disk, proof, true, true) && !model_writes && !model_flushes);
    puts("air61-ahci-work: PASS exact internal layout, protected ranges, write/flush and read-only reboot verification");
}

static enum ahci_probe_result efi_outcome;
static enum ahci_probe_result check_efi_bounds(struct block_device *efi) {
    struct ahci_disk *disk = &disks[0];
    uint8_t out[512];
    assert(disk->air62_fs_active && efi == block_find("airssdp1"));
    assert(!block_read(block_find("airssdp2"), 0, out, sizeof(out)));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 0, 1, false));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 4095, 1, false));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 618495, 2, false));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, UINT64_MAX, 1, false));
    assert(!issue_command(disk, ATA_CMD_WRITE_DMA_EXT, 4096, 1, true));
    assert(!issue_command(disk, ATA_CMD_FLUSH_CACHE_EXT, 0, 0, false));
    assert(block_read(efi, 512 * 9, out, sizeof(out)));
    assert(block_read(efi, 512 * 614399, out, sizeof(out)));
    assert(probe_count == 74 && probe_reads[72] == 4105 && probe_reads[73] == 618495);
    return efi_outcome;
}

static enum ahci_probe_result check_super_bounds(struct block_device *root) {
    struct ahci_disk *disk = &disks[0];
    uint8_t out[1024];
    assert(disk->air62_fs_active && root == block_find("airssdp2"));
    assert(!block_read(block_find("airssdp1"), 0, out, sizeof(out)));
    assert(!block_read(root, 0, out, sizeof(out)));
    assert(!block_read(root, 2048, out, sizeof(out)));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 618498, 3, false));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 618498, 1, false));
    assert(!issue_command(disk, ATA_CMD_WRITE_DMA_EXT, 618498, 2, true));
    assert(!issue_command(disk, ATA_CMD_FLUSH_CACHE_EXT, 0, 0, false));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 0, 1, false));
    assert(block_read(root, 1024, out, sizeof(out)));
    assert(block_read(root, 1024, out, sizeof(out))); /* driver hits parent cache */
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 618498, 2, false));
    assert(probe_count == 73 && probe_reads[72] == 618498);
    return efi_outcome;
}

static enum ahci_probe_result check_walk_bounds(struct block_device *root) {
    struct ahci_disk *disk = &disks[0];
    uint8_t out[1024];
    assert(!block_read(root, 4096, out, 512));
    assert(block_read(root, 1024, out, sizeof(out)));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 618498, 2, false));
    assert(!issue_command(disk, ATA_CMD_WRITE_DMA_EXT, 618504, 1, true));
    assert(!issue_command(disk, ATA_CMD_FLUSH_CACHE_EXT, 0, 0, false));
    assert(!block_read(root, 121 * 512, out, 512));
    assert(block_read(root, 4096, out, 64));
    assert(!block_read(root, 4096 * 16, out, 512));
    assert(probe_count == 74 && probe_reads[73] == 618504);
    return AHCI_PROBE_PASS;
}

static void air62_raw_contract(void) {
    uint8_t *efi = primary_gpt + 1024;
    uint8_t proof[64];
    memset(efi + 256, 0, 128);
    put_le(efi + 32, 4096, 8);
    put_le(efi + 40, 618495, 8);
    put_le(efi + 128 + 32, 618496, 8);
    put_le(efi + 128 + 40, 236978109, 8);
    air61_scratch_proof(proof);
    block_init();
    struct ahci_disk *disk = &disks[0];
    *disk = setup(18);
    disk->air62_read_only = true;
    probe_count = 0;
    assert(!issue_command(disk, ATA_CMD_WRITE_DMA_EXT, 4096, 1, true));
    assert(!issue_command(disk, ATA_CMD_FLUSH_CACHE_EXT, 0, 0, false));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 2048, 1, false));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 618496, 1, false));
    assert(!issue_command(disk, ATA_CMD_READ_DMA_EXT, 33, 2, false));
    assert(!commands_issued && air62_samples(disk, 0));
    assert(probe_count == 68 && commands_issued == 68 && probe_reads[67] == 4096);
    assert(!disk->block && !block_find("airssd") && !block_find("ahci0"));
    for (unsigned scenario = 0; scenario < 3; scenario++) {
        block_init();
        *disk = setup(18);
        disk->air62_read_only = disk->probe_partition = true;
        probe_count = 0;
        short_efi = scenario == 1;
        changed_efi = scenario == 2;
        assert(air62_samples(disk, 0) == (scenario == 0));
        assert(!disk->air62_efi_reads && !disk->probe_primary);
        if (scenario) {
            assert(probe_count == 69);
            continue;
        }
        assert(probe_count == 72 && commands_issued == 72);
        assert(probe_reads[68] == 4096 && probe_reads[69] == 4128 &&
               probe_reads[70] == 4136 && probe_reads[71] == 618488);
        struct block_device *esp = block_find("airssdp1"), *root = block_find("airssdp2");
        assert(esp && root && !esp->write && !root->write && !esp->flush && !root->flush);
        assert(!block_enable_partition_writes(esp) && !block_enable_partition_writes(root));
        uint8_t out[4096];
        disk->air62_efi_reads = true;
        assert(!block_read(root, 0, out, sizeof(out)));
        assert(!block_read(esp, 614393ull * 512, out, sizeof(out)));
        assert(!block_read(esp, 8 * 512, out, sizeof(out)));
        assert(!block_write(esp, 0, out, sizeof(out)));
        assert(!issue_command(disk, ATA_CMD_FLUSH_CACHE_EXT, 0, 0, false));
        assert(!issue_command(disk, ATA_CMD_WRITE_DMA_EXT, 4096, 1, true));
        disk->air62_efi_reads = false;
        block_invalidate(disk->block);
        assert(!block_read(esp, 0, out, sizeof(out)) && commands_issued == 72);
    }
    short_efi = changed_efi = false;
    for (efi_outcome = AHCI_PROBE_FAILED; efi_outcome <= AHCI_PROBE_UNSAFE; efi_outcome++) {
        block_init();
        *disk = setup(18);
        disk->air62_read_only = disk->probe_partition = true;
        disk->check_view = check_efi_bounds;
        probe_count = 0;
        assert(air62_samples(disk, 0) == (efi_outcome == AHCI_PROBE_PASS));
        assert(probe_count == 74 && !disk->air62_fs_active && !disk->air62_efi_reads);
        assert(disk->air62_unsafe == (efi_outcome == AHCI_PROBE_UNSAFE));
        block_invalidate(disk->block);
    }
    puts("air62-efi: PASS filesystem DMA bounds, write refusal, callback failure and cleanup");
    for (efi_outcome = AHCI_PROBE_FAILED; efi_outcome <= AHCI_PROBE_PASS; efi_outcome++) {
        block_init();
        *disk = setup(18);
        disk->air62_read_only = disk->probe_partition = true;
        disk->air62_view = AIR62_EXT4_SUPER;
        disk->check_view = check_super_bounds;
        probe_count = 0;
        assert(air62_samples(disk, 0) == (efi_outcome == AHCI_PROBE_PASS));
        assert(probe_count == 73 && !disk->air62_fs_active && !disk->air62_efi_reads);
        block_invalidate(disk->block);
    }
    puts("air62-ext4: PASS one superblock DMA, cache reuse, adjacent reads and writes refused");
    block_init();
    *disk = setup(18);
    disk->air62_read_only = disk->probe_partition = true;
    disk->air62_view = AIR62_EXT4_WALK;
    disk->check_view = check_walk_bounds;
    probe_count = 0;
    assert(air62_samples(disk, 0) && disk->walk_commands == 1 && !disk->air62_fs_active);
    block_invalidate(disk->block);
    for (unsigned i = 0; i < 902; i++) {
        unsigned start = i < 16 ? 1040 : i / 16 * 524288;
        unsigned bm = start + i % 16, im = bm + (i < 896 ? 16 : 6);
        assert(air62_metadata_read(618496 + bm * 8, 8, AIR62_EXT4_WALK) && air62_metadata_read(618496 + im * 8, 8, AIR62_EXT4_WALK));
        assert(!air62_metadata_read(618496 + bm * 8 + 1, 8, AIR62_EXT4_WALK));
    }
    assert(!air62_metadata_read(618496 + (29360128 + 12) * 8, 8, AIR62_EXT4_WALK));
    assert(!air62_metadata_read(UINT64_MAX, 8, AIR62_EXT4_WALK) && !air62_metadata_read(4096, 8, AIR62_EXT4_WALK));
    assert(air62_metadata_read(618496 + 8576, 1, AIR62_EXT4_WALK) && !air62_metadata_read(618496 + 8577, 1, AIR62_EXT4_WALK));
    assert(air62_metadata_read(618496 + 9264 * 8, 8, AIR62_EXT4_WALK) && !air62_metadata_read(618496 + 9265 * 8, 8, AIR62_EXT4_WALK));
    puts("air62-walk: PASS metadata-only bounds, phase order and write refusal");
    struct ahci_disk files = {.air62_read_only=true,.air62_super_read=true,.air62_fs_active=true,
                              .air62_view=AIR62_EXT4_FILES};
    assert(!air62_metadata_read(618496 + 130024574, 1, AIR62_EXT4_FILES));
    assert(!air62_metadata_read(618496 + 15736871 * 8, 8, AIR62_EXT4_FILES));
    assert(air62_metadata_read(618496 + 15912959 * 8, 8, AIR62_EXT4_FILES));
    assert(!issue_command(&files, ATA_CMD_FLUSH_CACHE_EXT, 0, 0, false));
    for (unsigned i = 0; i < AIR62_FILE_COUNT; i++) {
        const struct air62_file *f = &air62_files[i];
        assert(air62_metadata_read(618496 + f->inode_sector, 1, AIR62_EXT4_FILES));
        uint64_t start = 618496 + 8ull * f->runs[0].physical;
        unsigned sectors = (f->bytes + 511) / 512;
        assert(!air62_metadata_read(start, 8, AIR62_EXT4_FILES) && !air62_metadata_read(start, 8, AIR62_EXT4_WALK));
        assert(!issue_command(&files, ATA_CMD_WRITE_DMA_EXT, start, 1, true));
        assert(!air62_file_read(&files, start - 1, 1) && !air62_file_read(&files, start + 1, 1));
        assert(!air62_file_read(&files, start, 0) && !air62_file_read(&files, start, 9));
        while (sectors > 8) {
            assert(air62_file_read(&files, start, 8));
            start += 8;
            sectors -= 8;
        }
        assert(!air62_file_read(&files, start, sectors + 1));
        assert(air62_file_read(&files, start, sectors));
        assert(!air62_file_read(&files, start, sectors));
    }
    assert(files.file_index == 3 && !files.file_offset && files.file_commands == 13);
    struct ahci_disk ranges = {.air62_read_only=true,.air62_super_read=true,.air62_fs_active=true,
                               .air62_view=AIR62_EXT4_RANGES};
    assert(!air62_metadata_read(618496 + 125829376, 1, ranges.air62_view));
    assert(!air62_metadata_read(618496 + 15736864 * 8, 8, ranges.air62_view));
    assert(air62_metadata_read(618496 + 27785695 * 8, 8, ranges.air62_view));
    for (unsigned i=0;i<AIR62_FILE_COUNT;i++) {
        const struct air62_file *f=&air62_ranges[i];
        assert(air62_metadata_read(618496 + f->inode_sector, 1, ranges.air62_view));
        for (unsigned j=0;j<f->count;j++) {
            const struct air62_extent *run=&f->runs[j];
            uint64_t pos=618496+8ull*run->physical;
            unsigned left=(f->bytes+511)/512-run->logical*8;
            if (left>8*run->blocks) left=8*run->blocks;
            assert(!issue_command(&ranges,ATA_CMD_WRITE_DMA_EXT,pos,1,true));
            assert(!air62_file_read(&ranges,pos-1,1) && !air62_file_read(&ranges,pos+8,1));
            while (left) {
                unsigned n=left>8?8:left;
                assert(!air62_metadata_read(pos,n,ranges.air62_view));
                if (left<=8) assert(!air62_file_read(&ranges,pos,n+1));
                assert(air62_file_read(&ranges,pos,n));
                assert(!air62_file_read(&ranges,pos,1));
                left-=n; pos+=n;
            }
            assert(!air62_file_read(&ranges,pos,1));
        }
    }
    assert(ranges.file_index==3 && !ranges.file_run && !ranges.file_offset && ranges.file_commands==1257);
    /* Re-reading / after the first range file misses its first three
     * sectors. The terminal probes still require a full directory read. */
    const uint64_t root_lba=618496+9264*8;
    assert(!air62_metadata_read(root_lba,3,AIR62_EXT4_FILES));
    assert(!air62_metadata_read(root_lba,3,AIR62_EXT4_RANGES));
    assert(air62_browse_metadata(root_lba,3));
    const unsigned dirs[]={9264,15736864,15736873,15912959,15921823,16261605,9445408,16101970,27785695};
    for(unsigned i=0;i<sizeof dirs/sizeof dirs[0];i++) {
        uint64_t start=618496ull+8ull*dirs[i];
        for(unsigned off=0;off<8;off++) for(unsigned len=0;len<=9;len++)
            assert(air62_browse_metadata(start+off,len)==(len && off+len<=8));
        assert(!air62_browse_metadata(start-1,2) && !air62_browse_read(start,3));
    }
    assert(air62_browse_metadata(618496+8576,1));
    assert(!air62_browse_metadata(618496+8576,2) && !air62_browse_metadata(618496+8577,1));
    assert(!air62_browse_metadata(618498,2) && !air62_browse_metadata(UINT64_MAX,1));
    assert(!air62_browse_metadata(root_lba+8,1) && !air62_browse_metadata(618496+8*16842080,1));
    puts("air62-browse: PASS partial metadata cache misses and full containment");
    struct ahci_disk live={.air62_read_only=true,.air62_live=true,.air62_view=AIR62_EXT4_BROWSE};
    for (unsigned set=0;set<2;set++) {
        const struct air62_file *targets=set?air62_ranges:air62_files;
        for (unsigned i=0;i<AIR62_FILE_COUNT;i++) {
            const struct air62_file *f=&targets[i];
            assert(!air62_browse_read(618496+f->inode_sector,1));
            for (unsigned j=0;j<f->count;j++) {
                const struct air62_extent *run=&f->runs[j];
                uint64_t start=618496ull+8ull*run->physical;
                unsigned n=(f->bytes+511)/512-8*run->logical;
                if (n>8*run->blocks) n=8*run->blocks;
                assert(air62_browse_read(start+n-1,1) && air62_browse_read(start,1));
                assert(!air62_browse_read(start+n-1,2) && !air62_browse_read(start,9));
                assert(!issue_command(&live,ATA_CMD_WRITE_DMA_EXT,start,1,true));
            }
        }
    }
    assert(!air62_browse_read(UINT64_MAX,1) && !air62_browse_read(618498,2));
    assert(!issue_command(&live,ATA_CMD_FLUSH_CACHE_EXT,0,0,false));
    assert(!issue_command(&live,ATA_CMD_READ_DMA_EXT,4096,1,false));
    live.air62_partition_reads=true;
    assert(air62_partition_read(618496,8) && air62_partition_read(236978103,1));
    assert(!air62_partition_read(618495,2) && !air62_partition_read(236978103,2) && !air62_partition_read(236978104,1));
    assert(!air62_partition_read(618503,2) && !air62_partition_read(UINT64_MAX,8));
    assert(!air62_partition_read(618496,0) && !air62_partition_read(618496,9));
    assert(!issue_command(&live,ATA_CMD_WRITE_DMA_EXT,618496,1,true));
    assert(!issue_command(&live,ATA_CMD_WRITE_DMA_EXT,618496,1,false));
    assert(!issue_command(&live,ATA_CMD_READ_DMA_EXT,618496,1,true));
    assert(!issue_command(&live,ATA_CMD_FLUSH_CACHE_EXT,0,0,false));
    assert(!issue_command(&live,ATA_CMD_READ_DMA_EXT,4096,1,false));
    puts("air62-general: PASS partition and DMA bounds, write and flush refusal");
    puts("air62-browse: PASS random reads, cross-run, metadata, write and flush refusal");
    puts("air62-ranges: PASS ordered extents, gaps, sparse holes, partial EOF and write refusal");
    puts("air62-files: PASS exact ordered sectors, EOF, adjacent data, repeat and write refusals");
    block_init();
    *disk = setup(18);
    disk->air62_read_only = disk->probe_partition = true;
    puts("air62-partitions: PASS mirrored GPT, two read-only views, four EFI transfers and bounds");
    for (unsigned i = 0; i < 4; i++) {
        uint8_t *bad[] = {backup_gpt, backup_gpt + 16384 + 16, primary_gpt + 528, primary_gpt + 510};
        *bad[i] ^= 1;
        probe_count = 0;
        assert(!air62_samples(disk, 0) && probe_count == 67);
        assert(!disk->block && !block_find("airssd"));
        *bad[i] ^= 1;
    }
    put_le(efi + 32, 2048, 8);
    air61_scratch_proof(proof);
    probe_count = 0;
    assert(!air62_samples(disk, 0) && probe_count == 67);
    behavior = 19;
    probe_count = 0;
    assert(!air62_samples(disk, 0) && probe_count == 1);
    now = AIR61_SSD_PROBE_US;
    probe_count = 0;
    assert(!air62_samples(disk, 0) && !probe_count);
    *disk = (struct ahci_disk){0};
    puts("air62-ahci: PASS raw-only command bounds, GPT mirrors, geometry, short DMA and deadline");
}

static void air62_shutdown_timing(void) {
    static struct hba_memory controller;
    hba = &controller;
    for (shutdown_test = WAKE_BEFORE; shutdown_test <= SHARED_BUDGET; shutdown_test++) {
        struct block_device dev = {.used=true, .block_size=512, .block_count=8};
        disks[0] = setup(1);
        disks[0].block = &dev;
        disks[0].air62_live = true;
        model.cmd = HBA_PORT_CMD_ST | HBA_PORT_CMD_FRE;
        model.sig = SATA_SIG_ATA;
        model.serr = 0x50000;
        model.is = HBA_PORT_IS_PRCS;
        bool idle = shutdown_test == WAKE_AFTER || shutdown_test == LATE_BUSY;
        model.tfd = idle ? 0x50 : 0x80;
        model.ssts = idle ? 0x630 : 0x133;
        bool pass = shutdown_test == WAKE_BEFORE || shutdown_test == WAKE_AFTER ||
                    shutdown_test == JUST_IN_TIME;
        bool unsafe = shutdown_test == DMA_APPEARS;
        shutdown_reason = NULL;
        shutdown_samples = 0;
        enum ahci_probe_result result = ahci_air62_stop();
        const char *reason = pass || shutdown_test == LATE_BUSY ? "ready" :
            unsafe ? "sact-active" : shutdown_test == HARD_ERROR ? "task-file-error" :
            shutdown_test == CLOCK_STALLED ? "poll-limit" : "deadline";
        assert(shutdown_reason && !strcmp(shutdown_reason, reason));
        assert(shutdown_samples == 2);
        assert(result == (unsafe ? AHCI_PROBE_UNSAFE : pass ? AHCI_PROBE_PASS : AHCI_PROBE_FAILED));
        assert(!commands_issued && model.serr == 0x50000 && (model.is & HBA_PORT_IS_PRCS));
        assert(ahci_air62_browsing() == unsafe);
        if (unsafe) assert(model.sact && (model.cmd & HBA_PORT_CMD_FRE));
        else assert(!model.cmd && dev.offline);
        if (shutdown_test == CLOCK_STALLED) assert(polls == AIR62_STOP_POLLS + 2);
        if (shutdown_test == ALWAYS_BUSY || shutdown_test == SHARED_BUDGET ||
            shutdown_test == AT_DEADLINE) assert(polls == 502);
        if (shutdown_test == HARD_ERROR || shutdown_test == LOST_CLOCK) assert(polls <= 7);
    }
    shutdown_test = NO_SHUTDOWN;
    disks[0] = (struct ahci_disk){0};
    hba = NULL;
    puts("air62-shutdown: PASS wake before/after ST, deadline, stalled clock, errors, DMA and late busy");
}

static void air62_recovery_contract(struct ahci_disk *disk) {
    hba->ghc = 0x80000002;
    hba->pi = 1;
    model.cmd = 0x11c017;
    struct air62_shutdown w = {.start = timer_monotonic_us()};
    assert(air62_wait_ready(disk, &w, false) == AHCI_PROBE_PASS && w.correlated_idle);
    model.cmd = 0x114016;
    model.tfd = 0x80;
    model.ssts = 0x133;
    model.is = HBA_PORT_IS_PRCS;
    assert(air62_wait_ready(disk, &w, true) == AHCI_PROBE_FAILED);
    assert(!strcmp(w.reason, "deadline") && w.phase[1].busy == w.phase[1].polls);
    for (unsigned i = 0; i <= 16; i++) {
        struct air62_shutdown copy = w;
        struct ahci_disk target = *disk;
        struct air62_recovery result = {0};
        model.sctl = model.ci = model.sact = 0;
        model.fb = 8192;
        model.cmd = 0x114016;
        model.tfd = 0x80;
        model.ssts = 0x133;
        model.serr = 0x50000;
        model.is = HBA_PORT_IS_PRCS;
        uint32_t *fis = pmm_phys_to_virt(model.fb);
        fis[16] = disk->last_read.d2h;
        terminal_case = i;
        terminal_pulses = 0;
        switch (i) {
            case 0: copy.correlated_idle = false; break;
            case 1: copy.link_changed = true; break;
            case 2: model.ci = 1; break;
            case 3: model.sact = 1; break;
            case 4: model.cmd |= HBA_PORT_CMD_ST; break;
            case 5: model.fb = 4096; break;
            case 6: model.serr |= 1; break;
            case 7: target.last_read.command--; break;
            case 8: model.tfd = 0x50; break;
            case 9: copy.elapsed--; break;
            case 10: model.sctl = 0x300; break;
        }
        air62_terminal_reset(&target, &copy, &result);
        assert(!strcmp(w.reason, "deadline") && commands_issued == 2);
        assert(target.failed == (i >= 11));
        assert(terminal_pulses == (i >= 11) && target.terminal_reset == (i >= 11));
        const char *expected = i < 11 ? "refused" : i == 11 ? "response" :
            i == 12 ? "pulse-unproved" : i == 13 ? "fault" : i == 14 ? "unsafe" : "timeout";
        assert(!strcmp(result.result, expected) && result.unsafe == (i == 14));
        if (i >= 11) assert(!model.sctl && !(model.cmd & HBA_PORT_CMD_ST));
        if (i == 11) assert(result.d2h == 0x01500034 && result.hold >= 1000);
        if (i == 16) assert(result.polls == AIR62_STOP_POLLS);
    }
    terminal_case = terminal_pulses = 0;
    hba->ghc = hba->pi = 0;
    puts("air62-recovery: PASS refusal, single response, short pulse, fault, ownership, stale FIS and stalled clock");
}

static void health_contract(void) {
    struct ahci_read_window w={0};
    struct block_device view={.block_size=512,.backing_offset=17*512,.block_count=27};
    assert(!bind_read_window(&w,&view,4,4096) && !bind_read_window(&w,&view,UINT64_MAX,4096));
    assert(!bind_read_window(&w,&view,1,4097) && bind_read_window(&w,&view,3,4096));
    assert(read_window_allows(w,17,8) && read_window_allows(w,40,1));
    assert(!read_window_allows(w,16,1) && !read_window_allows(w,24,2) && !read_window_allows(w,40,2));
    w.first=UINT64_MAX-10;
    assert(!read_window_allows(w,w.first,1));
    for(unsigned n=101;n<=105;n++) {
        struct ahci_disk d=setup(n);
        d.air62_read_only=d.probe_partition=true; d.air62_view=AIR62_EXT4_LAZY;
        d.command_list_phys=model.clb=4096; d.fis_phys=model.fb=8192;
        model.sig=SATA_SIG_ATA;model.tfd=0x50;
        assert(!issue_command(&d,ATA_CMD_SMART,0,1,false));
        memset(buffer,0,512);
        assert(ata_health_snapshot(&d) && !strcmp(d.health.status,"unknown"));
        buffer[167]=0x40;
        assert(ata_health_snapshot(&d) && !strcmp(d.health.status,"unsupported"));
        buffer[164]=1;buffer[175]=0x40;
        assert(ata_health_snapshot(&d) && !strcmp(d.health.status,"disabled") && !commands_issued);
        buffer[170]=1;
        assert(ata_health_snapshot(&d)==(n<=102));
        assert(!d.health.pending && commands_issued==(n==103?1:2));
        if(n<=102) {
            assert(!strcmp(d.health.status,n==101?"ok":"threshold-exceeded"));
            assert(d.health.count==1 && d.health.attributes[0].id==194 &&
                   d.health.attributes[0].raw==((1ull<<40)+38));
        }
        d.health.pending=SMART_READ_DATA;
        assert(!smart_allowed(&d,0,1,true) && !smart_allowed(&d,0,2,false) && !smart_allowed(&d,1,1,false));
        d.air62_live=true;
        assert(!smart_allowed(&d,0,1,false));
    }
    puts("AHCI: SMART status, raw attributes, invalid signature, checksum, short DMA and write refusal passed");
}

static void air62_last_read_contract(void) {
    static struct hba_memory controller;
    hba = &controller;
    for (unsigned test = 0; test < 39; test++) {
        struct ahci_disk *disk = &disks[0];
        *disk = setup(23);
        struct block_device dev = {.used=true, .block_size=512, .block_count=AIR6_SSD_SECTORS, .private_data=disk};
        disk->block = &dev;
        disk->sectors = AIR6_SSD_SECTORS;
        disk->air62_live = disk->air62_read_only = disk->probe_partition = disk->air62_partition_reads = true;
        disk->air62_view = test%2 ? AIR62_EXT4_BROWSE : AIR62_EXT4_LAZY;
        disk->window = (struct ahci_read_window){618496,29544951ull*8,8};
        disk->command_list_phys = model.clb = 4096;
        disk->fis_phys = model.fb = 8192;
        model.cmd = HBA_PORT_CMD_ST | HBA_PORT_CMD_FRE;
        model.sig = SATA_SIG_ATA;
        model.tfd = 0x50;
        model.ssts = 0x133;
        uint8_t out[4096];
        assert(ahci_read(&dev, 618496ull*512, out, sizeof(out)));
        if (disk->air62_view == AIR62_EXT4_LAZY)
            assert(disk->stats.bytes==4096 && disk->stats.commands==1 && disk->stats.max_us &&
                   disk->stats.max_us==disk->stats.total_us && !disk->stats.errors);
        if (test >= 23) {
            model.serr = 0x50000;
            model.is |= HBA_PORT_IS_PRCS;
        }
        if (test == 37) {
            model.tfd = 0x51;
            assert(!ahci_read(&dev, 618504ull*512, out, sizeof(out)));
            assert(disk->failed && !disk->last_read.complete && commands_issued == 1);
            continue;
        }
        assert(ahci_read(&dev, 618504ull*512, out, sizeof(out)));
        struct air62_completion *r = &disk->last_read;
        assert(r->complete && r->sequence == 2 && r->command == 2 && r->lba == 618504 &&
               r->sectors == 8 && r->prdbc == 4096 && r->before_is == (test >= 23 ? HBA_PORT_IS_PRCS : 0) &&
               r->prior_is == r->is && (r->is ^ r->before_is) == 0x21 && air62_read_baseline(r));
        if (test == 20) {
            behavior = 24;
            assert(!ahci_read(&dev, 618512ull*512, out, sizeof(out)));
            assert(!r->complete && r->prdbc == 4095);
        }
        model.ssts = 0x630;
        model.serr = 0x50000;
        model.is = 0x400021;
        if (test == 38) { air62_recovery_contract(disk); continue; }
        switch (test) {
            case 1: r->before_is = 1; break;
            case 2: r->is = 0x20; break;
            case 3: r->sequence--; break;
            case 4: r->command--; break;
            case 5: r->prdbc--; break;
            case 6: r->serr = 1; break;
            case 7: r->ci = 1; break;
            case 8: r->sact = 1; break;
            case 9: r->tfd |= 1; break;
            case 10: r->d2h ^= 1; break;
            case 11: model.is |= 2; break;
            case 12: model.is &= ~1u; break;
            case 13: model.is |= HBA_PORT_IS_TFES; break;
            case 14: model.fb = 0x9000; break;
            case 15: model.clb++; break;
            case 16: header.prdbc--; break;
            case 17: model.serr |= 1; break;
            case 18: ((uint32_t *)pmm_phys_to_virt(model.fb))[16] ^= 1; break;
            case 19: model.tfd = 0x80; break;
            case 23: /* Observed sticky PHY pair before and after a verified read. */
            case 24: /* Wake clears inside the unchanged readiness window. */
            case 25: /* Persistent busy remains a failure after the IRQs disappear. */
                behavior = 25;
                if (test != 23) {
                    model.tfd = 0x80;
                    model.ssts = 0x133;
                    polls = 0;
                    shutdown_test = test == 24 ? WAKE_BEFORE : ALWAYS_BUSY;
                }
                assert(ahci_air62_stop() == (test == 25 ? AHCI_PROBE_FAILED : AHCI_PROBE_PASS));
                assert(!strcmp(shutdown_reason, test == 25 ? "deadline" : "ready"));
                assert(!model.cmd && model.is == HBA_PORT_IS_PRCS && commands_issued == 2);
                shutdown_test = NO_SHUTDOWN;
                continue;
            case 26: r->prior_is |= HBA_PORT_IS_TFES; break;
            case 27: r->before_is |= 1; break;
            case 28: r->before_serr = 0; break;
            case 29: r->prior_serr = 0; break;
            case 30: r->before_ssts = 0x630; break;
            case 31: r->ssts = 0; break;
            case 32: r->before_tfd = 0x80; break;
            case 33: r->before_sig = 0; break;
            case 34: r->before_ci = 1; break;
            case 35: r->serr |= 1; break;
            case 36: r->prior_serr = r->before_serr = r->serr = 0x50001; break;
            case 22: /* Model the physical disappearance of DPS and DHRS at retirement. */
                behavior = 25;
                assert(ahci_air62_stop() == AHCI_PROBE_PASS && !strcmp(shutdown_reason, "ready"));
                assert(!model.cmd && model.is == HBA_PORT_IS_PRCS && commands_issued == 2);
                continue;
            case 21: /* A raw pair still present at retirement must fail. */
                assert(ahci_air62_stop() == AHCI_PROBE_FAILED && !strcmp(shutdown_reason, "ready"));
                assert(!model.cmd && model.is == 0x400021);
                continue;
        }
        struct air62_shutdown wait = {.start=now};
        uint32_t raw = model.is;
        assert(air62_wait_ready(disk, &wait, false) == (test ? AHCI_PROBE_FAILED : AHCI_PROBE_PASS));
        assert(wait.before.port.is == raw && model.is == raw && model.cmd == 0x11);
        if (test == 0) {
            assert(!strcmp(wait.before.decision, "read-ready"));
            model.cmd &= ~HBA_PORT_CMD_ST;
            model.is = HBA_PORT_IS_PRCS;
            assert(air62_wait_ready(disk, &wait, true) == AHCI_PROBE_PASS && !wait.matching_read);
            model.is |= AIR62_READ_IRQS;
            assert(air62_wait_ready(disk, &wait, true) == AHCI_PROBE_FAILED);
        }
        assert(commands_issued == (test == 20 ? 3u : 2u));
    }
    disks[0] = (struct ahci_disk){0};
    hba = NULL;
    puts("air62-baseline: PASS clean and sticky PHY correlation, bounded wake, persistent busy and fault refusal");
    puts("air62-completion: PASS last DMA, stale and partial evidence refusal, raw retirement and faults");
}

static void air62_snapshot_contract(void) {
    static struct hba_memory controller;
    hba = &controller;
    const char *reasons[] = {"fis-disabled", "signature", "task-file-error", "task-file-status",
        "link-status", "sata-error", "interrupt-status", "ci-active", "sact-active", "engine-active"};
    for (unsigned i = 0; i < sizeof(reasons)/sizeof(*reasons); ++i) {
        struct ahci_disk disk = setup(1);
        struct air62_shutdown wait = {0};
        model = (struct hba_port){.cmd=HBA_PORT_CMD_FRE, .sig=SATA_SIG_ATA, .tfd=0x80,
            .ssts=0x133, .serr=0x50000, .is=HBA_PORT_IS_PRCS, .ie=7, .fb=0x1234, .clbu=5};
        controller.ghc = 0x80000002;
        controller.is = 1;
        disk.fis_phys = 0x9000; /* Never dereference an unrelated FB. */
        switch (i) {
            case 0: model.cmd = 0; break;
            case 1: model.sig = 0; break;
            case 2: model.is |= HBA_PORT_IS_TFES; break;
            case 3: model.tfd |= 1; break;
            case 4: model.ssts = 0; break;
            case 5: model.serr |= 1; break;
            case 6: model.is |= 1; break;
            case 7: model.ci = 1; break;
            case 8: model.sact = 1; break;
            case 9: model.cmd |= HBA_PORT_CMD_CR; break;
        }
        struct hba_port original = model;
        assert(air62_wait_ready(&disk, &wait, i == 9) ==
               (i >= 7 ? AHCI_PROBE_UNSAFE : AHCI_PROBE_FAILED));
        assert(!memcmp(&model, &original, sizeof(model)) && !commands_issued);
        model = (struct hba_port){0};
        const struct air62_sample *a = i == 9 ? &wait.stopped : &wait.before;
        const struct ahci_port_state *s = &a->port;
        assert(wait.polls == 1 && a->poll == 1 && s->valid && !s->fis_valid);
        assert(!strcmp(wait.reason, reasons[i]) && !strcmp(a->decision, reasons[i]));
        assert(a->global_is == 1 && a->ie == 7 && s->ghc == 0x80000002);
        assert(s->cmd == original.cmd && s->sig == original.sig && s->is == original.is &&
               s->tfd == original.tfd && s->ssts == original.ssts && s->serr == original.serr &&
               s->ci == original.ci && s->sact == original.sact && s->fb == 0x1234 &&
               s->clb == (5ull << 32) && !wait.rejection.port.valid);
    }
    hba = NULL;
    puts("air62-snapshot: PASS predicate inputs, first rejection, unchanged registers and foreign FIS refusal");
}

static void air62_stop_contract(void) {
    static struct hba_memory controller;
    hba = &controller;
    for (unsigned i=0;i<14;i++) {
        struct block_device dev={.used=true,.block_size=512,.block_count=8};
        disks[0]=setup(1); /* Leave any outstanding CI bit set. */
        disks[0].block=&dev;
        disks[0].air62_live=true;
        model.cmd=HBA_PORT_CMD_ST | HBA_PORT_CMD_FRE;
        model.tfd=0x50;
        model.sig=SATA_SIG_ATA;
        model.ssts=0x630;
        model.serr=0x50000;
        uint64_t claim=0;
        switch(i) {
            case 0: model.ssts=0x133; model.serr=0; break;
            case 1: model.is=0x00400000; break; /* Physical idle link at reboot. */
            case 12: break; /* No pending notification. */
            case 13: model.is=0x00400001; break; /* Extra interrupt. */
            case 2: model.serr|=1; break;
            case 3: model.ssts=0x133; break;
            case 4: disks[0].failed=true; break;
            case 5: model.tfd|=1; break;
            case 6: model.is=HBA_PORT_IS_TFES; break;
            case 7: model.sig=0; break;
            case 8: model.ci=1; break;
            case 9: model.sact=1; break;
            case 10: disks[0].busy=true; break;
            case 11: claim=block_claim_mount(&dev); assert(claim); break;
        }
        enum ahci_probe_result expected=(i<2 || i==12)?AHCI_PROBE_PASS:
            (i<8 || i==13)?AHCI_PROBE_FAILED:AHCI_PROBE_UNSAFE;
        assert(ahci_air62_stop()==expected && !commands_issued);
        assert(ahci_air62_browsing()==(expected==AHCI_PROBE_UNSAFE));
        if (expected!=AHCI_PROBE_UNSAFE) {
            const struct ahci_port_state *s=&browse_trace.states[AHCI_TRACE_RETIRED];
            assert(dev.offline && s->valid && !s->cmd && s->serr==model.serr && s->is==model.is);
        }
        if (claim) assert(block_claim_release(claim));
    }
    disks[0]=(struct ahci_disk){0};
    hba=NULL;
    puts("air62-stop: PASS idle notification, stopped faults, active DMA, busy and claim refusal");
}

static void air61_port_trace_contract(void) {
    static struct hba_memory controller;
    struct ahci_port_trace trace = {0};
    struct ahci_disk disk = {0};
    volatile struct hba_port *port = &controller.ports[0];
    hba = &controller;
    controller.ghc = HBA_GHC_AHCI_ENABLE;
    port->cmd = HBA_PORT_CMD_ST | HBA_PORT_CMD_FRE;
    port->tfd = 0x80;
    port->fb = 0xdeadb000;
    dma_calls = dma_frees = dma_fail = 0;
    trace_port(&trace, AHCI_TRACE_FIRMWARE, port, 0, NULL);
    trace_port(&trace, AHCI_TRACE_BEFORE_STOP, port, 0, NULL);
    assert(trace.states[AHCI_TRACE_FIRMWARE].fb == 0xdeadb000);
    assert(!trace.states[AHCI_TRACE_FIRMWARE].fis_valid);
    assert(prepare_port(&disk, 0, port, &trace));
    enable_fis(&disk, &trace);
    start_port(&disk, &trace);
    assert(dma_calls == 4 && !dma_frees);
    assert(trace.states[AHCI_TRACE_BEFORE_STOP].cmd == (HBA_PORT_CMD_ST | HBA_PORT_CMD_FRE));
    assert(trace.states[AHCI_TRACE_AFTER_STOP].cmd == 0);
    assert(trace.states[AHCI_TRACE_BUFFERS].fb == disk.fis_phys);
    assert(trace.states[AHCI_TRACE_BUFFERS].fis_valid && !trace.states[AHCI_TRACE_BUFFERS].d2h);
    assert(trace.states[AHCI_TRACE_FIS_ENABLED].cmd == HBA_PORT_CMD_FRE);
    assert(trace.states[AHCI_TRACE_ENGINE_STARTED].cmd == (HBA_PORT_CMD_ST | HBA_PORT_CMD_FRE));
    uint32_t *fis = pmm_phys_to_virt(disk.fis_phys);
    fis[0x20 / 4] = 0x1122335f;
    fis[0x40 / 4] = 0x44556634;
    fis[0x58 / 4] = 0x778899a1;
    trace_port(&trace, AHCI_TRACE_IDENTIFY_RETURN, port, 0, &disk);
    const struct ahci_port_state *last = &trace.states[AHCI_TRACE_IDENTIFY_RETURN];
    assert(last->fis_valid && last->pio == 0x1122335f && last->d2h == 0x44556634 && last->sdb == 0x778899a1);
    assert(last->tfd == 0x80 && !last->ci && port->tfd == 0x80);
    port->fb = 0xdeadb000;
    trace_port(&trace, AHCI_TRACE_RETIRED, port, 0, &disk);
    assert(!trace.states[AHCI_TRACE_RETIRED].fis_valid && !trace.states[AHCI_TRACE_RETIRED].d2h);
    hba = NULL;
    puts("air61-ahci-port: PASS stop/FRE/ST snapshots, owned status FIS, foreign buffer refusal");
}

static void air61_reset_contract(void) {
    static struct hba_memory controller;
    hba = &controller;
    reset_port = &controller.ports[0];
    struct ahci_disk disk = {.port = reset_port, .fis_phys = 4096};
    reset_fis = (uint32_t *)pmm_phys_to_virt(disk.fis_phys) + 0x40 / 4;
    reset_port->cmd = HBA_PORT_CMD_FRE | HBA_PORT_CMD_FR;
    reset_port->ssts = 0x133;
    reset_port->sig = SATA_SIG_ATA;
    reset_port->fb = disk.fis_phys;
    reset_port->sctl = 0x300;
    for (reset_case = RESET_READY; reset_case <= RESET_STAYS_BUSY; reset_case++) {
        struct ahci_port_trace trace = {0};
        *reset_fis = 0;
        reset_port->tfd = 0x80;
        polls = reset_pulses = 0;
        now = 0;
        enum ahci_probe_result status = air61_link_reset(&disk, &trace);
        assert(status == (reset_case == RESET_READY ? AHCI_PROBE_PASS : AHCI_PROBE_FAILED));
        assert(reset_pulses == 1 && trace.reset_attempts == 1 && reset_port->sctl == 0x300);
        assert(trace.states[AHCI_TRACE_RESET_ASSERTED].sctl == 0x301);
        assert(trace.states[AHCI_TRACE_RESET_RELEASED].sctl == 0x300);
        assert(!(reset_port->cmd & HBA_PORT_CMD_ST) && !reset_port->ci && !reset_port->sact);
        if (reset_case == RESET_READY) assert(!strcmp(trace.reset_result, "ready") && trace.reset_wait_us < 2000000);
        else if (reset_case == RESET_SHORT_PULSE) assert(!strcmp(trace.reset_result, "pulse-unproved"));
        else {
            assert(!strcmp(trace.reset_result, "timeout"));
            if (reset_case == RESET_FROZEN) assert(!trace.reset_wait_us && polls <= AHCI_POLL_LIMIT + 10);
            else assert(trace.reset_wait_us == AHCI_COMMAND_TIMEOUT_US);
        }
    }
    struct ahci_port_trace trace = {0};
    reset_pulses = 0;
    *reset_fis = 0;
    reset_port->ci = 1;
    assert(air61_link_reset(&disk, &trace) == AHCI_PROBE_FAILED && !trace.reset_attempts);
    reset_port->ci = 0;
    disk.port_index = 1;
    assert(air61_link_reset(&disk, &trace) == AHCI_PROBE_FAILED && !trace.reset_attempts);
    disk.port_index = 0;
    *reset_fis = 0x00504034;
    assert(air61_link_reset(&disk, &trace) == AHCI_PROBE_FAILED && !trace.reset_attempts);
    assert(reset_port->sctl == 0x300 && !reset_pulses);
    reset_port = NULL;
    hba = NULL;
    puts("air61-ahci-reset: PASS one pulse, control restore, fresh FIS, BSY and clock bounds, foreign and active refusal");
}

static void air61_normal_init_contract(void) {
    static struct hba_memory controller;
    for (unsigned read_only = 0; read_only <= 1; read_only++) {
        struct ahci_port_trace trace = {0};
        (void)setup(0);
        block_init();
        memset(disks, 0, sizeof(disks));
        disk_count = dma_calls = reset_pulses = 0;
        hba = &controller;
        discovery_port = &controller.ports[0];
        *discovery_port = (struct hba_port){.ssts=0x133, .sig=SATA_SIG_ATA, .sctl=0x300,
            .tfd=read_only ? 0x80 : 0x50};
        reset_port = discovery_port;
        reset_case = RESET_READY;
        if (read_only) {
            discovery_port->ci = 1;
            assert(init_port(0, discovery_port, &trace) == AHCI_PROBE_UNSAFE);
            assert(!dma_calls && !reset_pulses && !disk_count);
            discovery_port->ci = 0;
            memset(&trace, 0, sizeof(trace));
        }
        assert(init_port(0, discovery_port, read_only ? &trace : NULL) == AHCI_PROBE_PASS);
        struct block_device *view = block_find("ahci0");
        assert(disk_count == 1 && view == disks[0].block && view->read == ahci_read && reset_pulses == read_only);
        if (read_only) {
            assert(!view->write && !view->flush && view->max_transfer_bytes == AHCI_IO_PAGE_BYTES);
            assert(trace.states[AHCI_TRACE_IDENTIFY_RETURN].valid && !trace.states[AHCI_TRACE_IDENTIFY_RETURN].ci);
            assert(air61_retire(&disks[0], &trace, AHCI_PROBE_PASS) == AHCI_PROBE_PASS);
            assert(view->offline && !trace.states[AHCI_TRACE_RETIRED].cmd);
        } else {
            assert(view->write == ahci_write && view->flush == ahci_flush && !view->max_transfer_bytes);
        }
        reset_port = discovery_port = NULL;
        hba = NULL;
        disk_count = 0;
    }
    puts("air61-ahci-discovery: PASS ordinary and read-only registration, one reset, ownership and retirement");
}
#ifdef SRVROS_AHCI_QEMU_VERIFY
static void verified_write_contract(void) {
    const uint64_t start = VM_DATA_START * AHCI_SECTOR_SIZE;
    uint8_t data[4500];
    memset(data, 0x5a, sizeof(data));
    for (unsigned mode = 200; mode <= 203; mode++) {
        struct ahci_disk disk = setup(mode);
        struct block_device dev = {.private_data = &disk};
        disk.block = &dev;
        disk.sectors = VM_DISK_SECTORS;
        memset(scratch_medium, 0xab, sizeof(scratch_medium));
        assert(!ahci_write(&dev, start, data, sizeof(data)));
        vm_target = &disk;
        assert(!ahci_write(&dev, start - 1, data, 2));
        assert(!ahci_write(&dev, VM_DATA_END * AHCI_SECTOR_SIZE - 4096, data, sizeof(data)));
        assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, VM_DATA_END - 1, 2, true));
        assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, VM_DATA_START, 9, true));
        disk.air62_read_only = true;
        assert(!issue_command(&disk, ATA_CMD_WRITE_DMA_EXT, VM_DATA_START, 1, true));
        disk.air62_read_only = false;
        assert(!commands_issued);
        if (mode == 200) {
            assert(ahci_write(&dev, start + 400, data, sizeof(data)));
            assert(commands_issued == 11); /* Two RMW edges and one full page. */
            for (unsigned i = 0; i < sizeof(scratch_medium); i++)
                assert(scratch_medium[i] == (i >= 400 && i < 400 + sizeof(data) ? 0x5a : 0xab));
        } else {
            assert(!ahci_write(&dev, start, data, sizeof(data)));
            assert(disk.failed && dev.offline && !disk.busy);
            assert(!ahci_write(&dev, start, data, 512));
            assert(commands_issued == mode - 200);
        }
        vm_target = NULL;
    }
    puts("AHCI VM verified write contracts passed");
}
#endif

/* The host controller suite never admits an actual filesystem. */
bool ext4_mount_large(const char *path,struct block_device *d) {
    (void)d;(void)path;
    return false;
}

static void air72_commit_contract(void) {
    uint8_t data[4096]={17};
    for (unsigned mode=110;mode<=113;mode++) {
        struct ahci_disk *d=&disks[0];
        *d=setup(mode);
        model.sig=SATA_SIG_ATA;
        struct block_device root={.used=true,.block_count=AIR72_ROOT_SECTORS/8,.block_size=4096};
        memset(&air72_data,0,sizeof(air72_data));
        struct block_device *v=&air72_data.view;
        *v=(struct block_device){.used=true,.block_size=4096,.block_count=AIR72_DATA_PAGES,.backing=&root};
        air72_data.lease=block_claim_raw(&root,v);
        assert(air72_data.lease && !block_claim_mount(&root));
        root.sync_view=v;
        d->block=&root;
        d->air72=AIR72_ROOT_READ;
        d->air62_live=d->air62_read_only=d->probe_partition=true;
        d->window=(struct ahci_read_window){AIR72_ROOT,AIR72_ROOT_SECTORS,8};
        assert(!air72_data_write(v,0,data,4096));
        d->air72_writable=true;
        assert(!air72_data_write(v,1,data,4096));
        assert(!air72_data_write(v,AIR72_DATA_PAGES*4096ull,data,4096));
        assert(!air72_data_write(&root,0,data,4096));
        assert(!commands_issued);
        assert(air72_data_write(v,100*4096,data,4096)==(mode==110));
        assert(!d->busy && !d->air72_page && d->air72==AIR72_ROOT_READ);
        if (mode==110) assert(air72_data.verified==1 && !d->failed && block_device_online(v));
        else {
            assert(!air72_data.verified && d->failed && v->offline && root.offline);
            assert(!air72_data_write(v,0,data,4096) && !air72_data_flush(v));
            assert(commands_issued==mode-110);
        }
        assert(block_claim_release(air72_data.lease));
        *d=(struct ahci_disk){0};
    }
    memset(&air72_data,0,sizeof(air72_data));
    puts("air72-ssd: PASS page readback, short DMA, flush failure and mismatch quarantine");
}

static void air72_contract(void) {
    struct pci_device p = {.class_code=1, .subclass=6, .prog_if=1, .bus=4,
                           .revision=1, .vendor_id=0x144d, .device_id=0xa801};
    assert(air72_controller(&p));
    p.bus++;
    assert(!air72_controller(&p));
    p.bus--;
    p.device_id++;
    assert(!air72_controller(&p));
    uint8_t id[512]={0};
    make_air61_identify(id);
    assert(!air72_identify(id));
    const char name[]="APPLE SSD SM0256G";
    for (unsigned i=0; i<sizeof(name)-1; i++) id[54+(i^1)]=name[i];
    for (unsigned i=0; i<8; i++) id[200+i]=AIR72_SECTORS>>(8*i);
    id[212]=3;
    id[213]=0x60;
    assert(air72_identify(id) && !air61_identify(id));
    id[212]++;
    assert(!air72_identify(id));
    id[212]--;
    id[200]++;
    assert(!air72_identify(id));

    struct ahci_disk d={.air72=AIR72_IDENTIFY, .air62_read_only=true, .probe_partition=true,
                        .air62_view=AIR62_EXT4_LAZY, .window={AIR72_ROOT,AIR72_ROOT_SECTORS,8}};
    assert(air72_allowed(&d,ATA_CMD_IDENTIFY,0,0,false));
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,0,1,false));
    d.air72=AIR72_GPT;
    assert(air72_allowed(&d,ATA_CMD_READ_DMA_EXT,33,1,false));
    assert(air72_allowed(&d,ATA_CMD_READ_DMA_EXT,AIR72_SECTORS-33,1,false));
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,34,1,false));
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,AIR72_SECTORS,1,false));
    assert(!smart_allowed(&d,0,1,false));
    d.health.pending=SMART_READ_DATA;
    assert(!smart_allowed(&d,0,1,false));
    d.air72=AIR72_SMART;
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(smart_allowed(&d,0,1,false) && !smart_allowed(&d,0,1,true));
    d.air72=AIR72_ROOT_READ;
    assert(!smart_allowed(&d,0,1,false));
    assert(air72_allowed(&d,ATA_CMD_READ_DMA_EXT,AIR72_ROOT,8,false));
    uint64_t end=AIR72_ROOT+AIR72_ROOT_SECTORS;
    assert(air72_allowed(&d,ATA_CMD_READ_DMA_EXT,end-8,8,false));
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,end,8,false));
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,end-1,8,false));
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,AIR72_ROOT-8,8,false));
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,AIR72_ROOT,1,false));
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,AIR72_ROOT,8,true));
    for (d.air72=AIR72_IDENTIFY; d.air72<=AIR72_CLOSED; d.air72++) {
        assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,AIR72_ROOT,8,true));
        assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,AIR72_ROOT,8,false));
        assert(!air72_allowed(&d,ATA_CMD_FLUSH_CACHE_EXT,0,0,false));
        assert(!air72_allowed(&d,ATA_CMD_FLUSH_CACHE,0,0,false));
    }
    d.air72_writable=true;
    d.air72=AIR72_WRITE;
    d.air72_page=100;
    d.air62_live=d.busy=true;
    d.flush_command=ATA_CMD_FLUSH_CACHE_EXT;
    uint64_t target=AIR72_ROOT+800;
    assert(air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,target,8,true));
    assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,target+8,8,true));
    assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,target,8,false));
    assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,target,1,true));
    assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,AIR72_ROOT+1600,8,true));
    d.air72_page=0;
    assert(air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,AIR72_ROOT,8,true));
    assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,AIR72_ROOT-8,8,true));
    d.air72_page=AIR72_DATA_PAGES;
    assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,end,8,true));
    d.air72_page=100;
    d.air72=AIR72_VERIFY;
    assert(air72_allowed(&d,ATA_CMD_READ_DMA_EXT,target,8,false));
    assert(!air72_allowed(&d,ATA_CMD_WRITE_DMA_EXT,target,8,true));
    d.air72=AIR72_FLUSH;
    assert(air72_allowed(&d,ATA_CMD_FLUSH_CACHE_EXT,0,0,false));
    assert(!air72_allowed(&d,ATA_CMD_FLUSH_CACHE,0,0,false));
    d.busy=false;
    assert(!air72_allowed(&d,ATA_CMD_FLUSH_CACHE_EXT,0,0,false));
    d.air72=AIR72_CLOSED;
    assert(!air72_allowed(&d,ATA_CMD_READ_DMA_EXT,AIR72_ROOT,8,false));
    puts("air72-ssd: PASS Samsung ID, geometry, GPT and partition bounds, SMART, write and flush refusal");
}

int main(void) {
#ifdef SRVROS_AHCI_QEMU_VERIFY
    verified_write_contract();
    return 0;
#endif
    allocation_contract();
    air61_probe_contract();
    air61_partition_contract();
    air61_scratch_contract();
    air61_work_contract();
    air72_contract();
    air72_commit_contract();
    air62_raw_contract();
    air62_stop_contract();
    air62_shutdown_timing();
    air62_snapshot_contract();
    health_contract();
    air62_last_read_contract();
    air61_port_trace_contract();
    air61_reset_contract();
    air61_normal_init_contract();
    struct ahci_disk disk=setup(0);
    assert(issue_command(&disk,ATA_CMD_IDENTIFY,0,0,false));
    assert(header.prdt_length==1 && (table.prdt[0].dbc_i&0x3fffff)==511 && current_space==2);
    assert(issue_command(&disk,ATA_CMD_WRITE_DMA_EXT,0x123456789aull,1,true));
    assert(header.flags&(1<<6)); assert(table.cfis[4]==0x9a && table.cfis[9]==0x12);
    struct block_device dev={.private_data=&disk}; assert(ahci_flush(&dev));
    assert(header.prdt_length==0 && table.cfis[2]==ATA_CMD_FLUSH_CACHE_EXT);
    for(unsigned mode=1;mode<=3;mode++) {
        disk=setup(mode); assert(!issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
        assert(disk.failed && current_space==2 && polls<30);
        assert(failure_logs==1 && !strcmp(failure_phase,"completion"));
        assert(!strcmp(failure_reason,mode==1?"deadline":"task-file"));
        if(mode==1)assert(failure_elapsed>=AHCI_COMMAND_TIMEOUT_US && failure_ci==1);
        else assert(failure_is&HBA_PORT_IS_TFES);
        unsigned old=polls; assert(!issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false)); assert(old==polls);
    }
    disk=setup(0); model.tfd=0x80; assert(!issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(disk.failed && model.ci==0 && polls<30);
    assert(!strcmp(failure_phase,"ready") && !strcmp(failure_reason,"deadline"));
    struct block_device published={.used=true};
    disk=setup(4);disk.block=&published;
    assert(!issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false) && published.offline && published.used);
    disk=setup(4); assert(!issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(disk.failed && polls<=1002 && !strcmp(failure_reason,"poll-limit"));
    disk=setup(5); services_enabled=true; active_disk=&disk;
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields>=1 && !disk.busy && !io_active && current_space==2 && profile_depth==0);
    disk=setup(6); services_enabled=true; active_disk=&disk; model.tfd=0x80;
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields>=1 && !disk.busy && current_space==2);
    disk=setup(7); services_enabled=true; active_disk=&disk;
    assert(!issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields>0 && disk.failed && !disk.busy && !io_active && profile_depth==0 && current_space==2);
    disk=setup(5); services_enabled=true; active_disk=&disk;
    memset(buffer,0x5a,sizeof(buffer));
    dev.private_data=&disk; uint8_t value=0x31;
    assert(ahci_write(&dev,10,&value,1));
    assert(buffer[9]==0x5a && buffer[10]==value && buffer[11]==0x5a && yields>=2 && !disk.busy);
    disk=setup(4); services_enabled=true; active_disk=&disk;
    assert(!issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields==AHCI_SERVICE_LIMIT && polls<AHCI_POLL_LIMIT && disk.failed && !disk.busy && !io_active);
    assert(!strcmp(failure_reason,"service-limit"));
    disk=setup(10); services_enabled=true; active_disk=&disk;
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields>AHCI_SERVICE_LIMIT && !disk.failed); /* Healthy time keeps its full deadline. */
    disk=setup(8); services_enabled=true; active_disk=&disk;
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields==1 && current_space==2); /* Fast completion still services a long sequence. */
    disk=setup(11);
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(!disk.failed && issued_polls==2 && !model.ci && current_space==2);
    disk=setup(12);assert(!issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(disk.failed && !model.ci && (model.is&HBA_PORT_IS_TFES));
    disk=setup(14);model.tfd=0x80;
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false) && !disk.failed);
    disk=setup(15);services_enabled=true;active_disk=&disk;
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields==AHCI_SERVICE_LIMIT && !disk.failed);
    disk=setup(16);services_enabled=true;active_disk=&disk;model.tfd=0x80;
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields==AHCI_SERVICE_LIMIT && !disk.failed);
    disk=setup(17);services_enabled=true;active_disk=&disk;model.tfd=0x80;
    assert(issue_command(&disk,ATA_CMD_READ_DMA_EXT,0,1,false));
    assert(yields==AHCI_SERVICE_LIMIT+3 && !disk.failed && failure_logs==0);
    puts("ahci-host: PASS completion/readiness at deadline/service bounds, phase budgets, error precedence and diagnostics");
    uint8_t identify[512]={0}; identify[167]=0x60; assert(identify_flush_command(identify)==ATA_CMD_FLUSH_CACHE_EXT);
    identify[167]=0x50; assert(identify_flush_command(identify)==ATA_CMD_FLUSH_CACHE);
    identify[167]=0x10; assert(identify_flush_command(identify)==0);
    disks[0]=setup(0);services_enabled=io_active=true;
    dev=(struct block_device){.used=true,.private_data=&disks[0]};disks[0].block=&dev;
    assert(ahci_run_polled(&dev,terminal_read,&dev));
    assert(io_active && !yields && !polled_disk && !disks[0].busy && !profile_depth);
    dev.backing=&dev;assert(!ahci_run_polled(&dev,terminal_read,&dev));
    puts("ahci-host: PASS terminal journal may use selected disk with service yields disabled and original I/O scope preserved");
    puts("ahci-host: PASS (DMA/flush descriptors, stuck busy/CI, errors, quarantine, address-space restore, ownership, service windows)");
}
