/* Host regression tests execute the driver's actual static helpers.
 * Unused kernel entry points are discarded by --gc-sections. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
static bool batch_trace;
#define XHCI_COMMAND_TIMEOUT 256ull
#define XHCI_TRANSFER_TIMEOUT 256ull
#define XHCI_RESET_TIMEOUT 256ull
#define XHCI_HALT_TIMEOUT 256ull
#define SRVROS_XHCI_TEST_MMIO
static uint32_t xhci_test_read32(uint64_t offset);
static void xhci_test_write32(uint64_t offset, uint32_t value);
struct xhci_device;
#ifdef SRVROS_XHCI_CAL5_MCU_TEST
#define SRVROS_XHCI_CAL5_DRAIN_TEST
struct xhci_trb;
static bool cal5_drain_test_parent(void);
static void cal5_drain_test_progress(void);
static bool cal5_drain_test_usb(struct xhci_device *,bool,uint32_t,uint32_t *);
static bool cal5_drain_test_delay(unsigned);
static bool cal5_drain_test_command(const struct xhci_trb *,unsigned,uint64_t *);
#endif
static void xhci_test_control_publish(struct xhci_device *, uint64_t, bool);
#define SRVROS_RTL8822BU_STATION_TEST
#include "../kernel/src/drivers/xhci.c"

static struct xhci_device *receive_test_device;
static unsigned scan_test_fault_visit=3,scan_test_fault_kind,scan_test_rf_visit=3,scan_test_history;
static void receive_test_command(void);
static void receive_test_control(void);
static void receive_test_allocate(void);
static void receive_test_tick(void);
static struct xhci_device *tune_test_device;
static void tune_test_bulk(unsigned);
static bool tune_test_delay(uint64_t);
static struct xhci_device *channel_test_device;
static void channel_test_bulk(unsigned);
static struct xhci_device *window_test_device;
static void window_test_tick(void);
static struct xhci_device *passive_test_device;
static void passive_test_tick(void);
static struct xhci_device *poweron_test_device;
static void poweron_test_bulk(unsigned);
#ifdef SRVROS_XHCI_CAL5_MCU_TEST
static struct xhci_device *cal5_mcu_test_device;
static void cal5_mcu_test_bulk(unsigned);
static bool early5_test_active;
static void early5_test_doorbell(uint64_t,unsigned);
static uint64_t prime5_test_alias_at;
static unsigned prime5_test_alias_kind;
#endif
static bool rx_guard_model;static uint32_t rx_guard_value;
static bool mac_cycle_model;
static void xhci_test_mac_publish(struct xhci_device *,uint64_t);
static bool xhci_test_mac_delay(uint64_t);
/* Model a controller inspecting setup before software gives it ownership. */
static void xhci_test_control_publish(struct xhci_device *d, uint64_t phys, bool cycle) {
    if(mac_cycle_model)xhci_test_mac_publish(d,phys);
    if(rx_guard_model)for(unsigned n=0;n<4;n++)d->descriptor_buffer[n]=(uint8_t)(rx_guard_value>>(8*n));
    unsigned i=(phys-d->ep0_ring_phys)/16;
    assert((d->ep0_ring[i].control & 1) != cycle);
    unsigned stages=(d->ep0_ring[i].control & (3u<<16)) ? 3 : 2;
    for(unsigned n=1;n<stages;n++) {
        if(++i==63) { assert((d->ep0_ring[i].control & 1)==cycle); i=0; cycle=!cycle; }
        assert((d->ep0_ring[i].control & 1)==cycle);
        assert(((d->ep0_ring[i].control>>10)&63)==(n==stages-1 ? XHCI_TRB_TYPE_STATUS_STAGE : XHCI_TRB_TYPE_DATA_STAGE));
    }
}
/* Exercise USB provider retirement through the real cache/alias registry. */
static uint64_t block_test_irq_save(void) { return 0; }
static void block_test_irq_restore(uint64_t flags) { (void)flags; }
#define SRVROS_BLOCK_HOST_TEST
#include "../kernel/src/block.c"
#define SRVROS_BLOCK_CLAIM_HOST_TEST
#include "../kernel/src/block_claim.c"

static _Alignas(4096) uint8_t pool[5 * 1024 * 1024];
static uint64_t pool_used;
static uint64_t fail_after;
static uint64_t freed;
static bool reclaim_check;static bool released_pages[1280];
static _Alignas(4096) uint8_t registers[XHCI_MMIO_MAP_SIZE];

/* A deterministic root-port model: delayed connection/reset acknowledgement,
 * real RW1C change bits, and a wrapping MFINDEX. Other tests use plain memory. */
static struct {
    bool active, frozen, connected, reset_pending, never_complete, disabled;
    bool change_during_first_reset,fs_during_first_reset;
    uint32_t now, connect_at, disconnect_at, reset_at, finished_at, state;
    unsigned resets,reset_acks;
    uint32_t reset_ack_value,after_ack;
} port_model;

static void model_update(void) {
    if (!port_model.connected && port_model.now >= port_model.connect_at) {
        port_model.connected = true;
        port_model.state |= XHCI_PORTSC_CCS | XHCI_PORTSC_CSC;
    }
    if (port_model.reset_pending) {
        uint32_t age = port_model.now - port_model.reset_at;
        if (age >= 80) port_model.state |= XHCI_PORTSC_PR; /* Posted reset. */
        if(port_model.resets==1 && port_model.change_during_first_reset && age>=80 && age<800) {
            port_model.state&=~(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
            port_model.state|=XHCI_PORTSC_CSC;
        }
        if (age >= 800 && !port_model.never_complete) {
            port_model.state &= ~XHCI_PORTSC_PR;
            port_model.state |= XHCI_PORTSC_PRC;
            if(port_model.change_during_first_reset && port_model.resets==1)port_model.state|=XHCI_PORTSC_CCS;
            if(port_model.fs_during_first_reset)
                port_model.state=(port_model.state & ~(15u<<10)) | ((port_model.resets==1?1u:3u)<<10);
            if (!port_model.disabled) port_model.state |= XHCI_PORTSC_PED;
            port_model.reset_pending = false;
            port_model.finished_at = port_model.now;
        }
    }
    if (port_model.disconnect_at && port_model.now >= port_model.disconnect_at) {
        port_model.state &= ~(XHCI_PORTSC_CCS | XHCI_PORTSC_PED);
        port_model.state |= XHCI_PORTSC_CSC;
    }
}

static bool usb_tree_model;
static bool reject_halt;static unsigned halt_reads,halt_after,halt_writes;
static bool sleep_model,sleep_drop_completion;
static unsigned sleep_ticks,sleep_stops,sleep_bells,sleep_reads,sleep_hid_stops;
static unsigned sleep_saves,sleep_restores,sleep_peer_bells,sleep_resume_tick,sleep_disk_resume;
static bool sleep_air;
static enum { READER_STABLE,READER_REJOIN,READER_GONE,READER_CHANGED,READER_CONFIG,
              READER_CSC,READER_RESET,READER_DISABLE,READER_DISK,READER_OTHER } reader_fault;
static unsigned reader_tick,reader_disabled,reader_requests;
static bool forbid_reader_writes;
static bool air_reader_model;
static unsigned air_reader_writes,air_reader_reads,air_reader_fault;
static unsigned disk_lost_tick;
static const uint8_t reader_device[18]={18,1,0,3,0,0,0,9,0xac,5,6,0x84,1,0,0,0,0,1};
static const uint8_t reader_config[18]={9,2,18,0,1,1,0,128,1,9,4,0,0,0,8,6,80,0};
static enum { SLEEP_OK,STOP_SLOT,STOP_STATE,REJECT_U3,REJECT_U0,NO_PLC,READ_FAIL,READ_CHANGED,
              SAVE_ERROR,SAVE_TIMEOUT,RESTORE_ERROR,RESTORE_TIMEOUT,NO_USB2_RESUME,STOP_KEYBOARD } sleep_fault;
static bool air_wake_active,air_reset_active;
static unsigned air_reset_fault,air_reset_count,air_os_requests,air_smi_writes,air_reset_delay;
static unsigned air_reset_polls,air_reset_change_at;
static unsigned air_sample_reads,air_sample_fault;
static uint32_t air_sample_power;
static uint32_t air_sample_read(unsigned field) {
    assert(air_reset_active && !air_reset_count && field==air_sample_reads%5);
    unsigned pass=air_sample_reads++/5;
    if (air_sample_fault==1+field) return UINT32_MAX;
    uint32_t v=air_sample_power;
    if (pass && air_sample_fault==6+field) v^=1u<<field;
    if (air_sample_fault==11 && field==4) *(uint32_t *)(registers+0x8000)&=~XHCI_LEGACY_OS_OWNED;
    switch (field) {
    case 0: return ((v&1)<<31)|0x70000000;
    case 1: return ((v&2)<<14)|0x10007fff;
    case 2: return ((v&4)<<9)|0x300007ff;
    case 3: return ((v&24)<<9)|0x40000fff;
    default: return 0x201343 ^ (pass && air_sample_fault==10 ? 0x20 : 0);
    }
}
static unsigned air_wake_fault,air_wake_headers,air_wake_status,air_wake_features;
static uint32_t xhci_test_read32(uint64_t offset) {
    if (air_reader_model && offset==xhci.op_base+port_offset(13)) {
        ++air_reader_reads;
        if (air_reader_fault==1 && air_reader_reads==3) return 0x201203;
    }
    if (air_reset_active) {
        assert(air_reset_count==air_reset_delay);
        if (offset==0x8154) return air_sample_read(0);
        if (offset==0x80e0) return air_sample_read(1);
        if (offset==0x550) return air_sample_read(4);
    }
    if (air_wake_active) {
        assert(offset<=24 || offset==xhci.op_base || offset==xhci.op_base+XHCI_OP_USBSTS);
        if (offset==0 && ++air_wake_headers<=3 && air_wake_fault==18) return 0;
        if (offset==12 && ++air_wake_features==2 && air_wake_fault==19) return 0x1;
        if (offset==xhci.op_base+XHCI_OP_USBSTS) {
            ++air_wake_status;
            if (air_wake_fault==17 && air_wake_status<=3) return XHCI_USBSTS_CNR;
            if (air_wake_fault==20 && air_wake_status==3) return XHCI_USBSTS_CNR;
        }
    }
    if(sleep_air && disk_lost_tick && sleep_ticks>=disk_lost_tick) {
        *(uint32_t *)(registers+xhci.op_base+port_offset(xhci.devices[0].port_id-1))=XHCI_PORTSC_PP|XHCI_PORTSC_CSC;
        disk_lost_tick=0;
    }
    if(sleep_air && reader_tick && sleep_ticks>=reader_tick && reader_fault!=READER_GONE) {
        *(uint32_t *)(registers+xhci.op_base+port_offset(13))=0x21203;
        reader_tick=0;
    }
    if(sleep_model && offset==xhci.rt_base)return sleep_ticks++ & 0x3fff;
    if(usb_tree_model && offset==xhci.rt_base)return port_model.now+=16;
    if(halt_after && offset==xhci.op_base+XHCI_OP_USBSTS && ++halt_reads>=halt_after)
        *(uint32_t *)(registers+offset)=XHCI_USBSTS_HCH;
    if (port_model.active) {
        if (offset == xhci.rt_base) {
            if (!port_model.frozen) port_model.now++;
            model_update();
            return port_model.now & 0x3fff;
        }
        if (offset == xhci.op_base + XHCI_OP_PORTS) {
            model_update();
            return port_model.state;
        }
    }
    return *(uint32_t *)(registers + offset);
}

static bool command_nested,event_flood,stop_on_doorbell;
static void (*native_boundary_mmio_hook)(uint64_t,uint32_t);
/* Model independent DMA event arrival at a clock sample; no production hook. */
static void (*native_boundary_clock_hook)(void);
static bool disable_auto,disable_wrong_slot,start_status_model;
static struct xhci_device *control_model;
static const uint8_t *mouse_descriptor;
static unsigned mouse_protocol;
static unsigned control_model_cc=1,control_model_stage=2;
static uint32_t hub_model_status=3;
static bool recovery_auto,recovery_bad_dequeue,recovery_wrong_slot,control_fail_clear;
static unsigned recovery_commands,recovery_fail_at,recovery_timeout_at;
static unsigned recovery_trace[8],recovery_trace_count;
static unsigned tt_calls,tt_fail_at,tt_change_address_at;static uint16_t tt_values[2],tt_indices[2];
static uint8_t disabled_order[32];static unsigned disabled_count;
static uint64_t test_space=1;
static bool retire_ready=true,storage_retire_ready=true,reject_bus_master;
static unsigned retire_calls;static uint16_t pci_command=6;
static struct pci_device reclaim_pci;
static unsigned flood_dequeues;
static struct xhci_device *mode_device;
static unsigned mode_doorbells;
static struct xhci_device *wifi_test_device;
static struct xhci_device *trim_reply_device;
static uint32_t trim_reply_value;
static unsigned wifi_doorbells;
static struct xhci_device *recovery_device;
static unsigned recovery_fault, recovery_calls;
static bool recovery_integrated, recovery_delay_ok=true;
static uint64_t rf_wait_expected_delay;
static bool rtl_test_clock;
static bool (*rtl_test_delay)(uint64_t);
static bool air_reset_wait(uint64_t us) {
    if (us==1000) {
        assert(air_reset_count==1 && !air_reset_delay++);
        if (air_reset_fault==7) pci_command=6;
        if (air_reset_fault==21) registers[4]++;
        return air_reset_fault!=6;
    }
    assert(us==10000);
    if (air_reset_fault==1) *(uint32_t *)(registers+0x8000)&=~XHCI_LEGACY_BIOS_OWNED;
    if (air_reset_fault==20) registers[xhci.op_base]=0;
    if (air_reset_count && ++air_reset_polls==air_reset_change_at) {
        uint32_t *cmd=(void *)(registers+xhci.op_base);
        switch (air_reset_fault) {
        case 22: *cmd=0; break;
        case 23: return false;
        case 24: *cmd=UINT32_MAX; break;
        case 25: *cmd=XHCI_USBCMD_HCRST|XHCI_USBCMD_RUN; break;
        case 26: pci_command=6; break;
        case 27: *cmd=0; registers[xhci.op_base+XHCI_OP_CONFIG]=1; break;
        }
    }
    return true;
}
bool timer_delay_us(uint64_t us) { if(air_reset_active)return air_reset_wait(us);if(rtl_test_clock){if(rtl_test_delay)return rtl_test_delay(us);assert(us==100 || us==1000);return true;}if(tune_test_device)return tune_test_delay(us);if(mac_cycle_model)return xhci_test_mac_delay(us);assert(us==(rf_wait_expected_delay?rf_wait_expected_delay:10000)); return recovery_delay_ok; }

static unsigned air_command_fault,air_bells,air_checks;
static bool air_command_active;
static bool air_test_translation(void) {
    assert(pci_command==2 || (pci_command==6 && air_bells));
    return ++air_checks!=(air_command_fault==1?1:air_command_fault==12?3:4);
}
static void air_command_write(uint64_t offset,uint32_t value) {
    assert(pci_command==6 && !xhci.operational);
    uint32_t *status=(void *)(registers+xhci.op_base+XHCI_OP_USBSTS);
    if (offset==xhci.db_base) {
        assert(!air_bells++ && !value && !*status);
        assert(xhci.command_ring[0].control==((23u<<10)|1) && !xhci.command_ring[1].control);
        assert(xhci.dcbaa[0]==air_arena+4*4096);
        uint64_t *array=pmm_phys_to_virt(xhci.dcbaa[0]);
        for (unsigned i=0;i<16;i++) assert(array[i]==air_arena+(5+i)*4096);
        for (unsigned i=1;i<=32;i++) assert(!xhci.dcbaa[i]);
        assert(!xhci.event_ring[0].control && xhci.erst->ring_segment_base==xhci.event_ring_phys);
        if (air_command_fault==5) return;
        struct xhci_trb *e=xhci.event_ring;
        *e++=(struct xhci_trb){13u<<24,0,1u<<24,(34u<<10)|1};
        *e=(struct xhci_trb){(uint32_t)xhci.command_ring_phys,xhci.command_ring_phys>>32,1u<<24,(33u<<10)|1};
        if (air_command_fault==6) e->parameter_low+=16;
        if (air_command_fault==7) e->status=2u<<24;
        if (air_command_fault==8) e->control|=1u<<24;
        if (air_command_fault==9) e->control=(32u<<10)|1;
        if (air_command_fault==10) e[-1].parameter_low=16u<<24;
        if (air_command_fault==13) reject_bus_master=true;
        return;
    }
    if (offset==xhci.op_base+XHCI_OP_USBSTS) return;
    if (offset==xhci.op_base) {
        assert(value<=1);
        if (value && air_command_fault!=4) *status=0;
        if (!value && air_command_fault!=11) *status=XHCI_USBSTS_HCH;
    }
    if (offset==xhci.op_base+XHCI_OP_DCBAAP && air_command_fault==3) return;
    assert(offset<xhci.op_base+XHCI_OP_PORTS || offset>=xhci.rt_base+XHCI_INTR0);
    *(uint32_t *)(registers+offset)=value;
}
static void xhci_test_write32(uint64_t offset, uint32_t value) {
    if (air_reader_model) {
        assert(offset==0x550 && !air_reader_writes++);
        uint32_t *status=(void *)(registers+offset);
        assert((*status==0x201343 && value==0x221341) ||
               (*status==0x220340 && value==0x220340));
        if (air_reader_fault!=2) *status&=~(XHCI_PORTSC_CSC|XHCI_PORTSC_PRC);
        if (air_reader_fault==3) *status|=XHCI_PORTSC_PRC;
        if (air_reader_fault==4) *status|=XHCI_PORTSC_CSC;
        if (air_reader_fault==5) pci_command=2;
        return;
    }
    assert(!air_wake_active);
    if (air_command_active) {air_command_write(offset,value);return;}
    if (air_reset_active) {
        assert(pci_command==2);
        if (offset==0x8000) {
            assert(!air_os_requests++ && value==(0x401|XHCI_LEGACY_OS_OWNED|XHCI_LEGACY_BIOS_OWNED));
        } else if (offset==0x8004) {
            assert(!air_smi_writes++ && value==(2|XHCI_LEGACY_EVENTS));
            if (air_reset_fault==4) return;
        } else {
            assert(offset==xhci.op_base && value==XHCI_USBCMD_HCRST && !air_reset_count++);
            if (air_reset_fault!=5 && air_reset_fault!=20 && air_reset_fault<22) value=0;
        }
        *(uint32_t *)(registers+offset)=value;
        return;
    }
    bool link=sleep_model && offset>=xhci.op_base+XHCI_OP_PORTS &&
        offset<xhci.op_base+XHCI_OP_PORTS+16*xhci.port_count && !(offset&15);
    assert(!forbid_reader_writes || offset!=xhci.op_base+port_offset(13));
    if(link && (value&XHCI_PORTSC_LWS)) {
        uint32_t *port=(uint32_t *)(registers+offset);
        assert(!(*port&XHCI_PORTSC_PLC) && !(value&(XHCI_PORTSC_PED|XHCI_PORTSC_PR|XHCI_PORTSC_CHANGE_MASK)));
        assert(sleep_stops==(sleep_air?6u+(air_input.deferred_lan!=NULL):3u) && !sleep_bells && op_read32(XHCI_OP_USBCMD)==1);
        bool usb2=port_speed(*port)<4;
        if((value&XHCI_PORTSC_PLS)==XHCI_PORTSC_PLS) {
            assert(usb2 && halt_writes==2 && (*port&XHCI_PORTSC_PLS)==XHCI_PORTSC_U3);
            if(sleep_fault!=NO_USB2_RESUME)*port|=XHCI_PORTSC_PLS;
            sleep_resume_tick=sleep_ticks;
        } else if(value&XHCI_PORTSC_PLS) {
            assert(!(halt_writes || (*port&XHCI_PORTSC_PLS)) && (value&XHCI_PORTSC_PLS)==XHCI_PORTSC_U3);
            if(sleep_fault!=REJECT_U3)*port|=XHCI_PORTSC_U3;
        } else {
            assert(halt_writes==2 && (*port&XHCI_PORTSC_PLS)==(usb2?XHCI_PORTSC_PLS:XHCI_PORTSC_U3));
            if(usb2) {
                assert(sleep_ticks-sleep_resume_tick>=161);
                if(offset==xhci.op_base+port_offset(xhci.devices[0].port_id-1))sleep_disk_resume++;
            }
            if(sleep_fault!=REJECT_U0)*port&=~XHCI_PORTSC_PLS;
            if(sleep_fault!=NO_PLC)*port|=XHCI_PORTSC_PLC;
            if(sleep_air && reader_fault && offset==xhci.op_base+port_offset(reader_fault==READER_OTHER?4:13)) {
                *port=0x202e0; /* Air 73a37021490bee03, connection change in Polling */
                if(reader_fault==READER_RESET)*port|=XHCI_PORTSC_PRC;
                reader_tick=sleep_ticks+200;
            }
        }
        return;
    }
    if(link && sleep_air && reader_fault && (value&XHCI_PORTSC_CSC)) {
        assert(offset==xhci.op_base+port_offset(13) && reader_disabled==1);
        assert((value&(XHCI_PORTSC_CHANGE_MASK|XHCI_PORTSC_PR|XHCI_PORTSC_PED))==XHCI_PORTSC_CSC);
        *(uint32_t *)(registers+offset)&=~XHCI_PORTSC_CSC;
        return;
    }
    if(link && (value&XHCI_PORTSC_PLC)) {
        assert(!(value&(XHCI_PORTSC_PED|XHCI_PORTSC_PR)));
        *(uint32_t *)(registers+offset)&=~XHCI_PORTSC_PLC;
        return;
    }
    if(sleep_air && offset>=xhci.db_base+8 && offset<=xhci.db_base+(air_input.deferred_lan?20:16)) {
        assert(value==1 && sleep_restores==1 && halt_writes==2);
        if(offset==xhci.db_base+16 && reader_fault) {
            struct xhci_device *fresh=device_by_slot(4);
            assert(reader_disabled==1 && fresh==&xhci.devices[4] && fresh->control_td_count==3);
            assert(reader_requests<4 && fresh->ep0_ring!=xhci.devices[3].ep0_ring);
            struct xhci_trb *setup=(void *)fresh->control_td[0];
            assert(setup->parameter_low==(reader_requests<2?0x01000680u:0x02000680u));
            unsigned length=setup->parameter_high>>16;
            assert(length==(reader_requests==0?8u:reader_requests==2?9u:18u));
            memcpy(fresh->descriptor_buffer,reader_requests<2?reader_device:reader_config,length);
            if(reader_requests==1 && reader_fault==READER_CHANGED)fresh->descriptor_buffer[12]++;
            if(reader_requests==3 && reader_fault==READER_CONFIG)fresh->descriptor_buffer[17]++;
            if(reader_requests==3 && reader_fault==READER_CSC)
                *(uint32_t *)(registers+xhci.op_base+port_offset(13))|=XHCI_PORTSC_CSC;
            if(reader_requests==3 && reader_fault==READER_DISK)
                *(uint32_t *)(registers+xhci.op_base+port_offset(12))|=XHCI_PORTSC_CSC;
            reader_requests++;
            uint64_t ptr=fresh->control_td[2];
            xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=(uint32_t)ptr,
                .parameter_high=ptr>>32,.status=1u<<24,.control=1u|(32u<<10)|(1u<<16)|(4u<<24)};
            return;
        }
        sleep_peer_bells++;
    }
    if(sleep_model && offset==xhci.db_base+4) {
        assert(halt_writes==2 && sleep_port_at(&xhci.devices[0],0) && (value==1 || value==4 || value==5));
        sleep_bells|=1u<<value;
    }
    if(sleep_model && offset==xhci.op_base+XHCI_OP_USBCMD && !reject_halt) {
        if(value==XHCI_USBCMD_CSS || value==XHCI_USBCMD_CRS) {
            uint32_t *st=(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBSTS);
            assert(*st==XHCI_USBSTS_HCH && pci_command==0x406 && halt_writes==1);
            if(value==XHCI_USBCMD_CSS) {
                assert(sleep_saves++==0 && !sleep_restores);
                if(sleep_fault==SAVE_ERROR)*st|=1u<<10;
                if(sleep_fault==SAVE_TIMEOUT)*st|=XHCI_USBSTS_SSS;
            } else {
                assert(sleep_air && sleep_saves==1 && sleep_restores++==0);
                if(sleep_fault==RESTORE_ERROR)*st|=1u<<10;
                if(sleep_fault==RESTORE_TIMEOUT)*st|=XHCI_USBSTS_RSS;
            }
            return;
        }
        if(value && sleep_air) {
            assert(sleep_restores==1 && !xhci.command_enqueue && xhci.command_cycle);
            assert(!xhci.command_ring[0].control && !xhci.command_ring[6].control);
            assert((xhci.command_ring[XHCI_TRB_COUNT-1].control&1)==1);
            assert(sleep_read_pair(xhci.op_base+XHCI_OP_CRCR)==(xhci.command_ring_phys|1));
        }
        assert((value&~XHCI_USBCMD_RUN)==0 && (pci_command&4));
        *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBSTS)=value?0:XHCI_USBSTS_HCH;
    }
    if(sleep_model && offset==xhci.db_base) {
        assert((pci_command&4) && op_read32(XHCI_OP_USBCMD)==1);
        if(sleep_drop_completion)return;
        uint32_t control=xhci.command_ring[xhci.command_enqueue-1].control,slot=0;
        if(((control>>10)&63)==XHCI_TRB_TYPE_STOP_ENDPOINT) {
            unsigned dci=(control>>16)&31;
            assert(control&XHCI_STOP_SUSPEND);
            if(air_input.stopping && !sleep_reads) {
                assert((control>>24)==3 && sleep_hid_stops<2);
                assert(dci==(sleep_hid_stops++?5:7));
                struct xhci_trb late={.control=(3u<<24)|(dci<<16)|(32u<<10),.status=26u<<24};
                dispatch_transfer_event(&late);
            } else {
                assert(sleep_reads==1);
                assert((control>>24)==(sleep_stops<3?1:sleep_stops-1));
                assert(dci==(sleep_stops==0?4:sleep_stops==1?5:1));
                sleep_stops++;
            }
            slot=control>>24;
            if(sleep_fault!=STOP_STATE && !(sleep_fault==STOP_KEYBOARD && dci==5))
                context_write32(xhci.devices[slot-1].output_context,dci,0,3);
            if(sleep_fault==STOP_SLOT)slot=2;
        } else if(((control>>10)&63)==XHCI_TRB_TYPE_DISABLE_SLOT) {
            assert(sleep_air && reader_fault && (control>>24)==4 && !reader_disabled++);
            slot=reader_fault==READER_DISABLE?3:4;
        } else if(((control>>10)&63)==XHCI_TRB_TYPE_ENABLE_SLOT) {
            assert(reader_disabled && !reader_tick && !xhci.dcbaa[4] && !device_by_slot(4));
            assert(sleep_port_at(&xhci.devices[3],0));
            slot=4;
        } else if(((control>>10)&63)==XHCI_TRB_TYPE_ADDRESS_DEVICE) {
            assert((control>>24)==4 && device_by_slot(4)==&xhci.devices[4]);
            slot=4;
        } else assert(((control>>10)&63)==XHCI_TRB_TYPE_NOOP);
        uint64_t ptr=xhci.command_ring_phys+(xhci.command_enqueue-1)*sizeof(struct xhci_trb);
        xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=(uint32_t)ptr,
            .parameter_high=ptr>>32,.status=1u<<24,.control=1u|(33u<<10)|(slot<<24)};
    }
    if(native_boundary_mmio_hook)native_boundary_mmio_hook(offset,value);
#ifdef SRVROS_XHCI_CAL5_MCU_TEST
    if(early5_test_active){early5_test_doorbell(offset,value);*(uint32_t *)(registers+offset)=value;return;}
    if(cal5_mcu_test_device && offset==xhci.db_base+4*cal5_mcu_test_device->slot_id && (value==11 || value==16))cal5_mcu_test_bulk(value);
#endif
    if(receive_test_device && offset==xhci.db_base && value==0)receive_test_command();
    if(tune_test_device && offset==xhci.db_base+4*tune_test_device->slot_id && (value==11 || value==16))tune_test_bulk(value);
    if(channel_test_device && offset==xhci.db_base+4*channel_test_device->slot_id && (value==11 || value==16))channel_test_bulk(value);
    else if(poweron_test_device && offset==xhci.db_base+4*poweron_test_device->slot_id && (value==11 || value==16))poweron_test_bulk(value);
    if(trim_reply_device && offset==xhci.db_base+4*trim_reply_device->slot_id && value==1)
        for(unsigned i=0;i<4;i++)trim_reply_device->descriptor_buffer[i]=(uint8_t)(trim_reply_value>>(8*i));
    if(recovery_device) {
        struct xhci_device *d=recovery_device;
        unsigned e=xhci.event_dequeue;unsigned cycle=xhci.event_cycle?1:0;
        if(offset==xhci.db_base && value==0) {
            unsigned ci=xhci.command_enqueue-1;
            struct xhci_trb *cmd=&xhci.command_ring[ci];unsigned type=(cmd->control>>10)&63;
            uint64_t ptr=cmd->parameter_low|((uint64_t)cmd->parameter_high<<32);
            if(type==15) {
                context_write32(d->output_context,1,0,3);
                context_write32(d->output_context,1,2,(uint32_t)d->firmware.control_data|1);
                xhci.event_ring[e++]=(struct xhci_trb){.parameter_low=d->firmware.control_data,.status=(26u<<24)|4,.control=(32u<<10)|(1u<<16)|(1u<<24)|cycle};
            } else {
                assert(type==16 && cmd->status==0);
                if(recovery_fault!=4) {
                    context_write32(d->output_context,1,2,(uint32_t)ptr);
                    context_write32(d->output_context,1,3,ptr>>32);
                }
            }
            if(recovery_fault!=3)xhci.event_ring[e]=(struct xhci_trb){
                .parameter_low=(uint32_t)(xhci.command_ring_phys+ci*16),
                .status=(recovery_fault==2?5u:1u)<<24,
                .control=(33u<<10)|((recovery_fault==1?2u:1u)<<24)|cycle};
        }
        if(recovery_integrated && offset==xhci.db_base+4 && value==1 && recovery_calls++) {
            uint64_t ptr=strict_control.status;
            if(strict_control.data_in)d->descriptor_buffer[0]=1;
            /* A stale success for the retired TD must not complete this retry. */
            xhci.event_ring[e++]=(struct xhci_trb){.parameter_low=0x9020,.status=1u<<24,.control=(32u<<10)|(1u<<16)|(1u<<24)|cycle};
            if(recovery_fault!=11)xhci.event_ring[e]=(struct xhci_trb){.parameter_low=(uint32_t)ptr,.parameter_high=ptr>>32,.status=1u<<24,.control=(32u<<10)|(1u<<16)|(1u<<24)|cycle};
        }
    }

    if (wifi_test_device && offset == xhci.db_base+4 && value == 1) {
        wifi_doorbells++;
        uint8_t *p = wifi_test_device->descriptor_buffer;
        p[0] = 1; p[1] = 0; p[2] = 0x10; p[3] = 0x76;
    }
    if(control_model && offset==xhci.db_base+4*control_model->slot_id && value==1) {
        struct xhci_device *d=control_model;
        struct xhci_trb *setup=(struct xhci_trb *)(uintptr_t)d->control_td[0];
        unsigned request=(setup->parameter_low>>8)&255;
        unsigned cc=control_fail_clear && ((setup->parameter_low>>8)&255)==USB_REQ_CLEAR_FEATURE?6:control_model_cc;
        if(recovery_auto && ((setup->parameter_low>>8)&255)==USB_REQ_CLEAR_FEATURE) {
            assert(recovery_trace_count<8);recovery_trace[recovery_trace_count++]=1;
        }
        if(request==8) {
            assert(tt_calls<2 && d->tt_cleanup_owner==1);
            tt_values[tt_calls]=setup->parameter_low>>16;tt_indices[tt_calls]=setup->parameter_high;
            tt_calls++;assert(recovery_trace_count<8);recovery_trace[recovery_trace_count++]=7+tt_calls;
            if(tt_calls==tt_fail_at)cc=6;
            if(tt_calls==tt_change_address_at)context_write32(xhci.devices[0].output_context,0,3,
                (context_read32(xhci.devices[0].output_context,0,3)&~255u)|38);
        }
        uint64_t ptr=d->control_td[cc==1 || control_model_stage>=d->control_td_count?d->control_td_count-1u:control_model_stage];
        if(cc==6)context_write32(d->output_context,1,0,2);
        if(mouse_descriptor) {
            if(request==USB_REQ_GET_DESCRIPTOR) {
                assert(setup->parameter_low==0x22000681 && setup->parameter_high==(64u<<16));
                memcpy(d->descriptor_buffer,mouse_descriptor,64);
            } else {
                assert(request==USB_REQ_SET_PROTOCOL && (setup->parameter_low&0xffff)==0x0b21);
                assert(!setup->parameter_high);
                mouse_protocol=setup->parameter_low>>16;
            }
        } else if(d->hub_ports)for(unsigned i=0;i<4;i++)d->descriptor_buffer[i]=hub_model_status>>(i*8);
        else {d->descriptor_buffer[0]=18;d->descriptor_buffer[1]=1;}
        xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=(uint32_t)ptr,
            .parameter_high=ptr>>32,.status=cc<<24,
            .control=(xhci.event_cycle?1u:0u)|(32u<<10)|((uint32_t)d->slot_id<<24)|(1u<<16)};
    }
    if(recovery_auto && offset==xhci.db_base) {
        unsigned index=(xhci.command_enqueue+XHCI_TRB_COUNT-2)%(XHCI_TRB_COUNT-1);
        struct xhci_trb *cmd=&xhci.command_ring[index];unsigned type=(cmd->control>>10)&63;
        assert(type==14 || type==15 || type==16);recovery_commands++;
        assert(recovery_trace_count<8);recovery_trace[recovery_trace_count++]=type;
        unsigned dci=(cmd->control>>16)&31;
        if(recovery_commands==recovery_timeout_at)return;
        unsigned cc=recovery_commands==recovery_fail_at?19:1;
        struct xhci_device *d=&xhci.devices[0];
        if(cc==1 && (type==14 || type==15))context_write32(d->output_context,dci,0,3);
        if(cc==1 && type==16 && !recovery_bad_dequeue) {
            context_write32(d->output_context,dci,2,cmd->parameter_low);
            context_write32(d->output_context,dci,3,cmd->parameter_high);
        }
        uint64_t ptr=xhci.command_ring_phys+index*sizeof(*cmd);
        xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=(uint32_t)ptr,
            .parameter_high=ptr>>32,.status=cc<<24,
            .control=(xhci.event_cycle?1u:0u)|(33u<<10)|((recovery_wrong_slot?2u:1u)<<24)};
    }
    if(disable_auto && offset==xhci.db_base) {
        uint64_t index=(xhci.command_enqueue+XHCI_TRB_COUNT-2)%(XHCI_TRB_COUNT-1);
        const struct xhci_trb *cmd=&xhci.command_ring[index];
        assert(((cmd->control>>10)&63)==XHCI_TRB_TYPE_DISABLE_SLOT);
        uint8_t slot=cmd->control>>24;assert(disabled_count<32);disabled_order[disabled_count++]=slot;
        uint64_t ptr=xhci.command_ring_phys+index*sizeof(*cmd);
        xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=(uint32_t)ptr,
            .parameter_high=ptr>>32,.status=1u<<24,
            .control=(xhci.event_cycle?1u:0u)|(33u<<10)|((uint32_t)(disable_wrong_slot?slot+1:slot)<<24)};
    }
    if(stop_on_doorbell && offset>=xhci.db_base && offset<xhci.db_base+8) {
        stop_on_doorbell=false;assert(xhci.sync_users==1 && !xhci_stop());
    }
    if(start_status_model && offset==xhci.op_base+XHCI_OP_USBSTS) {
        *(uint32_t *)(registers+offset)&=~(value&XHCI_USBSTS_EINT);return;
    }
    if(offset==xhci.op_base+XHCI_OP_USBCMD) {
        halt_writes++;if(reject_halt)return;
    }
    if(event_flood && offset==xhci.rt_base+XHCI_INTR0+XHCI_INTR_ERDP) {
        flood_dequeues++;
        /* Model a controller immediately refilling every retired event. */
        xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=0xa000,
            .status=1u<<24,.control=(xhci.event_cycle?1u:0u)|(32u<<10)|(1u<<24)|(3u<<16)};
    }
    if(command_nested && offset==xhci.db_base) {
        command_nested=false;uint64_t index=xhci.command_enqueue;
        assert(!submit_command(XHCI_TRB_TYPE_NOOP,0,NULL) && xhci.command_enqueue==index);
    }
    if (mode_device && offset==xhci.db_base+4 && value==1) {
        if (mode_device->trackpad.report_type==4) {
            if (!mode_doorbells) mode_device->descriptor_buffer[0]=2;
            else assert(mode_device->descriptor_buffer[0]==2 && mode_device->descriptor_buffer[1]==1);
        } else if (!mode_doorbells) for (unsigned i=0;i<8;i++) mode_device->descriptor_buffer[i]=0x80+i;
        else {
            assert(mode_device->descriptor_buffer[0]==1);
            for (unsigned i=1;i<8;i++) assert(mode_device->descriptor_buffer[i]==0x80+i);
        }
        mode_doorbells++;
    }
    if (port_model.active && offset == xhci.op_base + XHCI_OP_PORTS) {
        assert(!(value & XHCI_PORTSC_PED)); /* Would disable the port. */
        port_model.state = (port_model.state & ~XHCI_PORTSC_RWS) | (value & XHCI_PORTSC_RWS);
        port_model.state &= ~(value & XHCI_PORTSC_CHANGE_MASK);
        if(value&XHCI_PORTSC_RESET_CHANGES) {
            port_model.reset_acks++;
            port_model.reset_ack_value=value;
            port_model.state|=port_model.after_ack;
        }
        if (value & XHCI_PORTSC_PR) {
            assert(!(port_model.state & XHCI_PORTSC_PRC)); /* Stale PRC cleared. */
            assert(!port_model.reset_pending);
            port_model.reset_pending = true;
            port_model.reset_at = port_model.now;
            port_model.resets++;
        }
        return;
    }
    *(uint32_t *)(registers + offset) = value;
}

/* Removal admission must return before any provider registration/allocation. */
void *kcalloc(size_t count,size_t size) { (void)count;(void)size;abort(); }
#ifdef SRVROS_RTL8188CU_IP_TEST
static bool rtl_test_register(const struct net_device_ops *);
static bool rtl_test_retire(const struct net_device_ops *);
static void rtl_test_ethernet(const uint8_t *,uint16_t);
#else
/* Legacy controller-only tests never open the protected IP profile. */
__attribute__((weak)) bool net_device_registry_empty(void) { abort(); }
__attribute__((weak)) bool net_init_bounded_probe(void) { abort(); }
__attribute__((weak)) bool net_bounded_probe_init(struct net_bounded_probe *p,const struct net_bounded_probe_io *io,
    uint64_t epoch,uint64_t deadline) { (void)p;(void)io;(void)epoch;(void)deadline;abort(); }
__attribute__((weak)) bool net_bounded_probe_finish(struct net_bounded_probe *p) { (void)p;abort(); }
__attribute__((weak)) int64_t net_dhcp_request_bounded(struct net_bounded_probe *p) { (void)p;abort(); }
__attribute__((weak)) int64_t net_dns_resolve_bounded(struct net_bounded_probe *p,const char *name,uint32_t *ip) {
    (void)p;(void)name;(void)ip;abort();
}
__attribute__((weak)) int64_t net_http_status_bounded(struct net_bounded_probe *p,uint32_t ip) { (void)p;(void)ip;abort(); }
#endif
bool net_device_register(const struct net_device_ops *ops) {
#ifdef SRVROS_RTL8188CU_IP_TEST
    return rtl_test_register(ops);
#else
    (void)ops;abort();
#endif
}
bool net_device_select(void){abort();}
const char *net_device_name(void){abort();}
#ifndef SRVROS_XHCI_STACK5_TEST
const uint8_t *net_device_mac(void){abort();}
#endif
bool net_device_send(const uint8_t *frame,uint16_t length){(void)frame;(void)length;abort();}
void net_handle_ethernet_frame(const uint8_t *frame,uint16_t length) {
#ifdef SRVROS_RTL8188CU_IP_TEST
    rtl_test_ethernet(frame,length);
#else
    (void)frame;(void)length;abort();
#endif
}
bool usb_storage_inspect_readonly(struct usb_storage *s,bool (*check)(struct block_device *),bool keep) {
    (void)s;(void)check;(void)keep;abort();
}
static bool inspect_stub(struct block_device *p) {(void)p;abort();}
bool usb_storage_verify_readonly(struct usb_storage *old,struct usb_storage *fresh,void *ctx,
        usb_bulk_fn bulk,const uint8_t sector[512]) {
    (void)old;(void)fresh;(void)ctx;(void)bulk;(void)sector;abort();
}
bool usb_storage_resume_readonly(struct usb_storage *old,struct usb_storage *fresh,void *ctx,
        usb_bulk_fn bulk,const uint8_t sector[512]) {
    (void)old;(void)fresh;(void)ctx;(void)bulk;(void)sector;abort();
}
bool usb_storage_attach(struct usb_storage *s,void *context,usb_bulk_fn bulk,bool writable) {
    if(!usb_tree_model)abort();
    assert(s==&((struct xhci_device *)context)->storage && bulk==storage_bulk_transfer && !writable);
    return true;
}
bool usb_storage_retire(struct usb_storage *s) {if(!storage_retire_ready || s->busy || s->diagnostic_users)return false;s->failed=s->retired=true;return true;}
static uint32_t resume_pci_id,resume_pci_bar[2];
uint32_t pci_read_config32(const struct pci_device *p,uint8_t offset) {
    if (offset==0x40 || offset==0x44) {
        assert(p==&reclaim_pci && pci_command==2);
        return air_sample_read(offset==0x40 ? 2 : 3);
    }
    assert(p==&reclaim_pci && (!offset || offset==16 || offset==20));
    return offset?resume_pci_bar[(offset-16)/4]:resume_pci_id;
}
uint16_t pci_read_config16(const struct pci_device *p,uint8_t offset) {assert(p==&reclaim_pci && offset==4);return pci_command;}
void pci_write_config16(const struct pci_device *p,uint8_t offset,uint16_t value) {assert(p==&reclaim_pci && offset==4);if(!reject_bus_master)pci_command=value;}
bool net_device_retire(const struct net_device_ops *ops) {
#ifdef SRVROS_RTL8188CU_IP_TEST
    if(ops==&rtl_ip.ops || ops==&bu_ip.ops)return rtl_test_retire(ops);
#endif
    assert(ops && ops->send && ops->context);retire_calls++;return retire_ready;
}
uint64_t vmm_current_address_space(void) { return test_space; }
uint64_t vmm_kernel_address_space(void) { return 1; }
void console_write(const char *s) { if(batch_trace)fputs(s,stdout); }
/* HOST rendering is immediate; terminal holds now remain reachable through
 * the native HTTP ownership branch even in legacy controller fixtures. */
bool console_sync(void) { return true; }
void console_clear(void) {}
void console_set_framebuffer_muted(bool muted) {(void)muted;}
static void (*test_console_printf_hook)(const char *);
void console_printf(const char *fmt, ...) {
    if(test_console_printf_hook)test_console_printf_hook(fmt);
    if(!batch_trace)return;
    va_list a;va_start(a,fmt);
    for(const char *p=fmt;*p;p++){
        if(*p!='%'){putchar(*p);continue;}p++;
        if(*p=='u')printf("%llu",(unsigned long long)va_arg(a,uint64_t));
        else if(*p=='x')printf("0x%016llx",(unsigned long long)va_arg(a,uint64_t));
        else if(*p=='d')printf("%lld",(long long)va_arg(a,int64_t));
        else if(*p=='s')fputs(va_arg(a,const char *),stdout);
        else if(*p=='c')putchar(va_arg(a,int));
        else if(*p=='%')putchar('%');
        else assert(!"unsupported fixture trace format");
    }
    va_end(a);
}
uint64_t pmm_alloc_frames_tagged(uint64_t count, enum pmm_frame_tag tag) {
    assert(tag == PMM_FRAME_DMA);
#ifdef SRVROS_XHCI_CAL5_MCU_TEST
    if(prime5_test_alias_kind && pool_used==prime5_test_alias_at){
        unsigned kind=prime5_test_alias_kind;prime5_test_alias_kind=0;
        return kind==1?wifi_early5.physical[0]:kind==2?wifi_early5.ring:wifi_cal5.plan.physical[0];
    }
#endif
    if (pool_used + count > fail_after) return 0;
    uint64_t address = (uint64_t)(pool + pool_used * PMM_FRAME_SIZE);
    pool_used += count;
    if(receive_test_device)receive_test_allocate();
    assert(pool_used * PMM_FRAME_SIZE <= sizeof(pool));
    return address;
}
uint64_t pmm_alloc_frame_tagged(enum pmm_frame_tag tag) { return pmm_alloc_frames_tagged(1, tag); }
void *pmm_phys_to_virt(uint64_t address) { return (void *)address; }
void pmm_free_frame(uint64_t address) {
    assert(address!=0);
    if(reclaim_check) {
        assert(xhci.stopped && !(pci_command&4) && xhci.worker_retired && !xhci.poll_users && !xhci.diagnostic_users);
        assert(address>=(uint64_t)pool && address<(uint64_t)pool+sizeof(pool));
        uint64_t index=(address-(uint64_t)pool)/PMM_FRAME_SIZE;
        assert(!released_pages[index]);released_pages[index]=true;memset((void *)address,0xdd,PMM_FRAME_SIZE);
    }
    freed++;
}
void pmm_free_frame_range(uint64_t address,uint64_t count) {for(uint64_t i=0;i<count;i++)pmm_free_frame(address+i*PMM_FRAME_SIZE);}

static void reset_test(void) {
    native_boundary_clock_hook=NULL;native_boundary_mmio_hook=NULL;
    trim_reply_device=NULL;trim_reply_value=0;rf_wait_expected_delay=0;
    firmware_command_exact=firmware_command_failed=wifi_firmware_enabled=wifi_mac_startup=false;
    tt_calls=tt_fail_at=tt_change_address_at=0;
    control_model=NULL;control_model_cc=1;control_model_stage=2;hub_model_status=3;
    recovery_auto=recovery_bad_dequeue=recovery_wrong_slot=control_fail_clear=false;
    recovery_commands=recovery_fail_at=recovery_timeout_at=recovery_trace_count=0;
    disable_auto=disable_wrong_slot=start_status_model=false;disabled_count=0;
    reclaim_check=false;memset(released_pages,0,sizeof(released_pages));
    storage_retire_ready=true;reject_bus_master=false;pci_command=6;
    reject_halt=false;halt_reads=halt_after=halt_writes=0;test_space=1;retire_ready=true;retire_calls=0;stop_on_doorbell=false;
    memset(&port_model, 0, sizeof(port_model));
    memset(&xhci, 0, sizeof(xhci));
    memset(registers, 0, sizeof(registers));
    memset(pool, 0xa5, sizeof(pool));
    pool_used = freed = 0;
    fail_after = sizeof(pool) / PMM_FRAME_SIZE;
    xhci.mmio_virt = (uint64_t)registers;
    xhci.page_size = 1;
}

static unsigned pro121_seen;
static bool pro121_count_page(uint64_t pa,uint64_t n) {
    assert(n==1 && pa>=(uint64_t)pool && pa<(uint64_t)pool+pool_used*PMM_FRAME_SIZE);
    pro121_seen++;
    return true;
}
static void test_pro121_pages(void) {
    reset_test();
    struct pci_device port={.device=20,.vendor_id=0x8086,.device_id=0x9cb1};
    xhci.pci=&port;
    xhci.controller_owned=xhci.operational=true;
    xhci.hcs_params2=16u<<27;
    assert(allocate_runtime_structures());
    pro121_seen=0;
    assert(pro121_xhci_pages(pro121_count_page) && pro121_seen==21);
    xhci.devices[0].retired_interrupt_ring_phys=pmm_alloc_frame_tagged(PMM_FRAME_DMA);
    xhci.devices[0].trackpad.buffer_phys=pmm_alloc_frame_tagged(PMM_FRAME_DMA);
    pro121_seen=0;
    assert(pro121_xhci_pages(pro121_count_page) && pro121_seen==23);
    xhci.stopping=true;
    assert(!pro121_xhci_pages(pro121_count_page));
    reset_test();
}
static void test_scratchpads(void) {
    test_pro121_pages();
    assert(required_scratchpads(0) == 0);
    assert(required_scratchpads(2u << 27) == 2);
    assert(required_scratchpads((1u << 21) | (3u << 27)) == 35);
    assert(required_scratchpads(0xffffffffu) == 1023);
    const uint16_t counts[] = {0, 2, 35, 513, 1023};
    for (unsigned n = 0; n < sizeof(counts) / sizeof(counts[0]); n++) {
        reset_test();
        uint64_t dcbaa[256] = {0};
        xhci.dcbaa = dcbaa;
        uint16_t count = counts[n];
        xhci.hcs_params2 = ((uint32_t)(count & 31) << 27) | ((uint32_t)(count >> 5) << 21);
        assert(allocate_scratchpads());
        assert(xhci.scratchpads_allocated == count);
        assert((dcbaa[0] != 0) == (count != 0));
        uint64_t *array = (uint64_t *)dcbaa[0];
        for (uint16_t i = 0; i < count; i++) {
            assert((array[i] & 4095) == 0);
            assert(i == 0 || array[i] != array[i - 1]);
            uint8_t *buffer = (uint8_t *)array[i];
            for (unsigned j = 0; j < PMM_FRAME_SIZE; j++) assert(buffer[j] == 0);
        }
    }
    reset_test();
    uint64_t dcbaa[256] = {0};
    xhci.dcbaa = dcbaa;
    xhci.hcs_params2 = 2u << 27;
    fail_after = 2; /* Pointer array + first buffer succeed, second buffer fails. */
    assert(!allocate_scratchpads());
    assert(dcbaa[0] == 0 && freed == 2 && xhci.scratchpads_allocated == 0);
    xhci.page_size = 2;
    assert(!allocate_scratchpads());
}

static void test_handoff(void) {
    reset_test();
    assert(claim_firmware_ownership());
    assert(strcmp(xhci.handoff, "no-legacy-cap") == 0);
    xhci.hcc_params1 = 0x20u << 16; /* Extended capability at byte 0x80. */
    mmio_write32(0x80, XHCI_EXT_CAP_LEGACY);
    mmio_write32(0x84, 0xffffffffu);
    assert(claim_firmware_ownership());
    assert(mmio_read32(0x80) & XHCI_LEGACY_OS_OWNED);
    assert(mmio_read32(0x84) == (XHCI_LEGACY_PRESERVE | XHCI_LEGACY_EVENTS));
    /* Firmware never releases ownership. Do not alter SMI control or start/reset. */
    mmio_write32(0x80, XHCI_EXT_CAP_LEGACY | XHCI_LEGACY_BIOS_OWNED);
    mmio_write32(0x84, 0x12345678);
    assert(!claim_firmware_ownership());
    assert(strcmp(xhci.handoff, "BIOS-timeout") == 0);
    assert(mmio_read32(0x84) == 0x12345678);
    xhci.hcc_params1 = 0xffffu << 16;
    assert(!claim_firmware_ownership());
}

static void test_ep0_packet(void) {
    assert(default_ep0_packet_for_speed(1) == 8); /* Pro 0262, full speed. */
    assert(default_ep0_packet_for_speed(2) == 8);
    assert(default_ep0_packet_for_speed(3) == 64);
    assert(default_ep0_packet_for_speed(4) == 512);
    for (unsigned wide = 0; wide < 2; wide++) {
        for (unsigned failed = 0; failed < 2; failed++) {
            reset_test(); xhci.hcc_params1 = wide ? 4 : 0;
            uint8_t input[4096] = {0}, output[4096] = {0};
            uint8_t descriptor[18] = {18, USB_DESC_DEVICE}; descriptor[7] = 64;
            struct xhci_trb commands[64] = {0}, events[64] = {0};
            xhci.command_ring = commands; xhci.command_ring_phys = (uintptr_t)commands;
            xhci.command_cycle = true; xhci.event_ring = events; xhci.event_cycle = true;
            xhci.rt_base = 0x2000; xhci.db_base = 0x1000;
            events[0] = (struct xhci_trb){.parameter_low = (uint32_t)(uintptr_t)commands,
                .parameter_high = (uint32_t)((uintptr_t)commands >> 32),
                .status = (failed ? 17u : 1u) << 24,
                .control = 1 | (XHCI_TRB_TYPE_COMMAND_COMPLETION << 10) | (3u << 24)};
            struct xhci_device d = {.speed = 1, .slot_id = 3, .ep0_max_packet = 8,
                .input_context = input, .input_context_phys = (uintptr_t)input,
                .output_context = output, .descriptor_buffer = descriptor};
            context_write32(output, 1, 0, 0x10001); /* Preserve interval, clear EP state. */
            context_write32(output, 1, 1, (8u << 16) | 0x26);
            context_write32(output, 1, 2, 0x12345031); /* Live dequeue, not ring start. */
            context_write32(output, 1, 3, 0x12);
            assert(update_ep0_packet(&d) == !failed);
            assert(d.ep0_max_packet == (failed ? 8 : 64));
            assert(context_read32(input, 0, 0) == 0 && context_read32(input, 0, 1) == 2);
            assert(context_read32(input, 1, 0) == 0); /* No slot reconfiguration. */
            assert(context_read32(input, 2, 0) == 0x10000);
            assert(context_read32(input, 2, 1) == ((64u << 16) | 0x26));
            assert(context_read32(input, 2, 2) == 0x12345031 && context_read32(input, 2, 3) == 0x12);
            assert(((commands[0].control >> 10) & 63) == XHCI_TRB_TYPE_EVALUATE_CONTEXT);
            assert(context_read32(output, 1, 1) >> 16 == 8); /* Driver never writes output context. */
            unsigned queued = xhci.command_enqueue;
            descriptor[7] = 12; assert(!update_ep0_packet(&d));
            descriptor[0] = 0; descriptor[7] = 8; assert(!update_ep0_packet(&d));
            descriptor[0] = 18; descriptor[1] = USB_DESC_CONFIGURATION; assert(!update_ep0_packet(&d));
            descriptor[1] = USB_DESC_DEVICE; d.speed = 2; descriptor[7] = 64; assert(!update_ep0_packet(&d));
            d.speed = 3; descriptor[7] = 8; assert(!update_ep0_packet(&d));
            d.speed = 4; descriptor[7] = 0; assert(!update_ep0_packet(&d));
            descriptor[7] = 9; d.ep0_max_packet = 512; assert(update_ep0_packet(&d));
            d.speed = 1; descriptor[7] = 8; d.ep0_max_packet = 8; assert(update_ep0_packet(&d));
            assert(xhci.command_enqueue == queued);
        }
    }
    puts("xhci-ep0: PASS full-speed prefix sizing, live-context update, rejection, both context sizes and SuperSpeed encoding");
}

static void test_keyboard_context(const char *fixture, uint8_t interface, uint8_t dci, uint16_t packet) {
    reset_test();
    uint8_t descriptor[4096] = {0};
    FILE *file = fopen(fixture, "rb");
    assert(file != NULL);
    size_t length = fread(descriptor, 1, sizeof(descriptor), file);
    fclose(file);
    assert(length == 84);
    uint8_t config;
    uint8_t input[4096] = {0}, output[4096] = {0};
    struct xhci_device device = {.descriptor_buffer = descriptor, .speed = 1,
        .input_context = input, .output_context = output, .interrupt_ring_phys = 0x12345000};
    assert(parse_hid_input_config(&device, length, &config));
    assert(config == 1 && device.interface_count == 3);
    assert(device.interface_number == interface && device.interrupt_dci == dci);
    assert(device.interrupt_max_packet == packet && device.interrupt_interval == 8);
    assert(device.hid_boot_keyboard && !device.hid_mouse);
    assert(interrupt_interval_exponent(1, 8) == 6); /* 8ms = 64 microframes. */
    assert(interrupt_interval_exponent(2, 10) == 6);
    assert(interrupt_interval_exponent(1, 255) == 10);
    assert(interrupt_interval_exponent(3, 8) == 7);
    assert(interrupt_interval_exponent(3, 1) == 0);
    assert(interrupt_interval_exponent(3, 16) == 15);
    for (unsigned context64 = 0; context64 < 2; context64++) {
        xhci.hcc_params1 = context64 ? 1u << 2 : 0;
        context_write32(output, 0, 2, 0x0203); /* Preserve TT hub and port. */
        setup_interrupt_input_context(&device);
        assert(context_read32(input, 0, 1) == ((1u << 0) | (1u << dci)));
        assert(context_read32(input, 1, 2) == 0x0203);
        assert(context_read32(input, dci + 1, 0) == 6u << 16);
        assert(context_read32(input, dci + 1, 1) >> 16 == packet);
        assert(context_read32(input, dci + 1, 4) == (packet | ((uint32_t)packet << 16)));
        assert(context_read32(input, dci + 1, 2) == 0x12345001);
    }
    /* Configured interrupt TRBs request short packet events, e.g. 8 bytes
     * returned from a 64-byte Apple endpoint. Failed endpoint setup must not poll. */
    struct xhci_trb ring[64] = {0};
    uint8_t buffer[64];
    device.interrupt_ring = ring;
    device.interrupt_buffer = buffer;
    device.interrupt_buffer_phys = (uint64_t)buffer;
    device.interrupt_cycle = true;
    xhci.db_base = 0x1000;
    submit_interrupt_poll(&device);
    assert(!device.interrupt_pending);
    device.interrupt_ready = true;
    submit_interrupt_poll(&device);
    assert(device.interrupt_pending);
    assert((ring[0].control & (XHCI_TRB_ISP | XHCI_TRB_IOC)) == (XHCI_TRB_ISP | XHCI_TRB_IOC));
    assert(ring[0].status == packet);
}

static void setup_port_model(uint32_t connect_at) {
    reset_test();
    xhci.op_base = 0x100;
    xhci.rt_base = 0x2000;
    xhci.port_count = 1;
    port_model.active = true;
    port_model.connect_at = connect_at;
    port_model.state = (1u << 10) | XHCI_PORTSC_PP; /* Full speed, initially absent. */
}

static void test_address_recovery(void) {
    for (unsigned mode=0;mode<3;mode++) {
        setup_port_model(0);
        port_model.now=16350; /* Recovery crosses the 14-bit MFINDEX wrap. */
        port_model.frozen=mode==1;
        uint64_t dcbaa[256]={0};
        struct xhci_trb commands[256]={0},events[256]={0};
        xhci.dcbaa=dcbaa;xhci.max_slots=8;xhci.db_base=0x1000;
        xhci.command_ring=commands;xhci.command_ring_phys=(uintptr_t)commands;
        xhci.command_cycle=true;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned i=0;i<2;i++) {
            uint64_t ptr=(uintptr_t)&commands[i];
            events[i]=(struct xhci_trb){.parameter_low=(uint32_t)ptr,
                .parameter_high=ptr>>32,.status=((mode==2 && i==1)?17u:1u)<<24,
                .control=1|(XHCI_TRB_TYPE_COMMAND_COMPLETION<<10)|(1u<<24)};
        }
        struct xhci_device d={.speed=3,.port_id=1};
        assert(allocate_device_runtime(&d));
        uint64_t allocated=pool_used;
        assert(address_device(&d)==(mode==0));
        assert(d.ep0_enqueue==0); /* No early descriptor TD is submitted. */
        if(mode==0)assert(port_model.now>=16431 && !d.ep0_quarantined && d.addressed);
        if(mode==1)assert(port_model.now==16350 && d.ep0_quarantined && d.addressed);
        if(mode==2)assert(port_model.now==16350 && !d.addressed);
        assert(pool_used==allocated && freed==0); /* Retain controller-owned memory. */
    }
    puts("xhci-address: PASS recovery interval, clock wrap/stall and failed address command");
}

static void test_root_ports(void) {
    /* The old one-shot scan misses this device entirely. The reset is also
     * deliberately invisible for 10 ms; PR=0 is not reset completion. */
    setup_port_model(1600); /* 200 ms after controller start. */
    port_model.state &= ~XHCI_PORTSC_PP;
    port_model.state |= 7u << 25; /* Preserve wake enables on neutral writes. */
    reset_connected_ports();
    assert(port_model.state & XHCI_PORTSC_PP);
    assert((port_model.state & (7u << 25)) == (7u << 25));
    assert(!(xhci.ports[0].initial_portsc & XHCI_PORTSC_CCS));
    assert(xhci.ports[0].portsc & XHCI_PORTSC_PED);
    assert(port_model.reset_at >= 2400); /* Connection debounce >= 100 ms. */
    assert(port_model.resets == 1 && xhci.ports_enabled == 1);
    assert(port_model.finished_at >= port_model.reset_at + 800);
    assert(strcmp(xhci.ports[0].reset_result, "ready") == 0);
    assert(xhci.ports[0].reset_portsc & XHCI_PORTSC_PRC);

    /* Old completion and enabled bits must not short circuit a fresh reset. */
    setup_port_model(0);
    port_model.state |= XHCI_PORTSC_PRC | XHCI_PORTSC_PED;
    port_model.now = 16300; /* Reset/recovery crosses MFINDEX wrap. */
    assert(reset_port(0));
    assert(port_model.resets == 1 && port_model.finished_at != 0);
    assert(port_model.now - port_model.finished_at >= 80);

    setup_port_model(0);
    port_model.state |= XHCI_PORTSC_PED | XHCI_PORTSC_PRC;
    port_model.never_complete = true;
    assert(!reset_port(0));
    assert(!(xhci.ports[0].portsc & XHCI_PORTSC_PED));
    assert(strcmp(xhci.ports[0].reset_result, "reset-timeout") == 0);
    assert(port_model.now >= 4000 && port_model.now < 5000);

    setup_port_model(0);
    port_model.disabled = true;
    assert(!reset_port(0));
    assert(strcmp(xhci.ports[0].reset_result, "reset-disabled") == 0);

    setup_port_model(0);
    port_model.disconnect_at = 200;
    assert(!reset_port(0));
    assert(strcmp(xhci.ports[0].reset_result, "disconnected") == 0);

    setup_port_model(0);
    port_model.frozen = true;
    assert(!reset_port(0));
    assert(strcmp(xhci.ports[0].reset_result, "clock-stalled") == 0);

    setup_port_model(0);
    port_model.disconnect_at = 400; /* Disconnect after 50 ms: never stable. */
    reset_connected_ports();
    assert(port_model.resets == 0 && xhci.ports_enabled == 0);

    setup_port_model(0);
    port_model.frozen = true;
    port_model.state |= XHCI_PORTSC_PED;
    reset_connected_ports();
    assert(!(xhci.ports[0].portsc & XHCI_PORTSC_PED));
    assert(strcmp(xhci.ports[0].reset_result, "clock-stalled") == 0);

    setup_port_model(20000); /* No device within the bounded discovery window. */
    reset_connected_ports();
    assert(port_model.resets == 0 && xhci.ports_enabled == 0);
    assert(strcmp(xhci.ports[0].reset_result, "no-connect") == 0);
    assert(port_model.now >= 8000 && port_model.now < 9000);

    setup_port_model(0);
    port_model.state = (4u << 10) | XHCI_PORTSC_PP | XHCI_PORTSC_PED;
    reset_connected_ports();
    assert(port_model.resets == 0 && xhci.ports_enabled == 1);
    assert(strcmp(xhci.ports[0].reset_result, "link-ready") == 0);
}

static unsigned test_pointer_options,tap_injected;static uint8_t last_tap;
void mouse_trackpad_get_settings(unsigned *speed,unsigned *options) { *speed=3;*options=test_pointer_options; }
uint64_t mouse_overflow_count(void) { return 0; }
static unsigned injected, pointer_injected, pointer_canceled, net_wakeups,usb_mouse_cancels,last_usb_mouse;
static uint8_t usb_mouse_buttons;
static unsigned usb_mouse_events;static int32_t last_usb_dx,last_usb_dy;
static void assert_restart_refused(bool terminal);
void net_notify_rx(void) { net_wakeups++; }
static struct trackpad_motion last_pointer;
void mouse_inject_trackpad(int32_t x,int32_t y,uint8_t buttons) {
    pointer_injected++; last_pointer=(struct trackpad_motion){.dx=x,.dy=y,.buttons=buttons};
}
void mouse_cancel_trackpad(void) { pointer_canceled++;mouse_inject_trackpad(0,0,0); }
static unsigned keyboard_release_reports;
void keyboard_inject_hid_report(const uint8_t report[8], struct keyboard_hid_state *state) {
    (void)state; assert(report[2]==4 || report[2]==0); if(report[2]==4)injected++;
    if(!memcmp(report,(uint8_t[8]){0},8))keyboard_release_reports++;
}
void mouse_inject_event(int32_t x,int32_t y,uint8_t buttons) { (void)x;(void)y;(void)buttons; }
static int32_t last_usb_wx,last_usb_wy;
void mouse_inject_usb(unsigned source,int32_t x,int32_t y,int32_t wx,int32_t wy,uint8_t buttons) {
    last_usb_wx=wx;last_usb_wy=wy;
    usb_mouse_events++;last_usb_dx=x;last_usb_dy=y;last_usb_mouse=source;usb_mouse_buttons=buttons;
}
void mouse_cancel_usb(unsigned source) {last_usb_mouse=source;usb_mouse_buttons=0;usb_mouse_cancels++;}
void mouse_inject_trackpad_tap(uint8_t button) { tap_injected++;last_tap=button;mouse_inject_trackpad(0,0,button);mouse_inject_trackpad(0,0,0); }
static unsigned delivery_reports,delivery_changed;
void air61_delivery_report(uint64_t dispatch,bool changed) {
    (void)dispatch;delivery_reports++;delivery_changed+=changed;
}
void mouse_inject_trackpad_scroll(int32_t x,int32_t y,int32_t wx,int32_t wy,uint8_t buttons) {
    mouse_inject_trackpad(x,y,buttons); last_pointer.wheel_x=wx; last_pointer.wheel_y=wy;
}
static bool trace_bulk;
static uint64_t resume_delay,service_pause;
bool usb_storage_timing_enabled(void) { return trace_bulk; }
static uint64_t test_time, test_time_step=1000, complete_at;
static uint64_t test_clock_reads;
static struct xhci_device *complete_device;
static bool complete_control;
uint64_t timer_monotonic_us(void) {
    test_clock_reads++;
    test_time+=test_time_step;
    if(native_boundary_clock_hook)native_boundary_clock_hook();
    if(receive_test_device)receive_test_tick();
    if(passive_test_device)passive_test_tick();
    if(window_test_device)window_test_tick();
    if(complete_control && test_time>=complete_at && strict_control.device) {
        uint64_t ptr=strict_control.status;
        xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){
            .parameter_low=(uint32_t)ptr,.parameter_high=ptr>>32,.status=1u<<24,
            .control=(32u<<10)|((uint32_t)strict_control.device->slot_id<<24)|(1u<<16)|(xhci.event_cycle?1u:0u)};
        complete_control=false;
    }
    if(complete_device && test_time>=complete_at && complete_device->bulk_pending) {
        struct xhci_device *d=complete_device;
        xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){
            .parameter_low=(uint32_t)d->bulk_trb,.parameter_high=(uint32_t)(d->bulk_trb>>32),
            .status=1u<<24,.control=(32u<<10)|((uint32_t)d->slot_id<<24)|
                ((uint32_t)d->bulk_dci<<16)|(xhci.event_cycle?1u:0u)};
        complete_device=NULL;
    }
    return test_time;
}
static bool test_io_active,wait_refused,wait_keyboard,test_io_foreign,stop_on_wait;
static bool test_io_gate_allowed;
static void (*test_storage_wait_hook)(struct xhci_device *);
static unsigned wait_calls,bulk_wakes;
uint64_t timer_ticks(void) { return test_time/10000; }
bool scheduler_io_busy(void) { return test_io_foreign; }
bool scheduler_io_active(void) { return test_io_active; }
bool scheduler_io_yield(void) { return false; }
bool scheduler_io_begin(void) {
    if(!test_io_gate_allowed || test_io_active)return false;
    return test_io_active=true;
}
void scheduler_io_end(void) { assert(test_io_gate_allowed && test_io_active);test_io_active=false; }
bool timer_reference_ready(void) { return rtl_test_clock; }
void scheduler_wake_all(struct scheduler_wait_queue *q) { (void)q;bulk_wakes++; }
bool scheduler_io_wait_timeout(struct scheduler_wait_queue *q,
    scheduler_wait_condition_fn ready,void *arg,uint64_t deadline) {
    struct xhci_device *d=arg;
    assert(q==&d->bulk_wait && test_io_active && deadline==timer_ticks()+1);
    wait_calls++;
    if(stop_on_wait) {
        stop_on_wait=false;unsigned before=bulk_wakes;assert(xhci.sync_users==1 && !xhci_stop());
        assert(ready(arg) && bulk_wakes>before && d->bulk_pending);return true;
    }
    if(wait_refused)return false;
    if(ready(arg))return true;
    if(wait_keyboard) {
        struct xhci_device *kbd=&xhci.devices[1];
        struct xhci_trb key={.parameter_low=(uint32_t)kbd->interrupt_trb,.status=(13u<<24)|56,
            .control=(32u<<10)|(2u<<24)|(5u<<16)|1};
        dispatch_transfer_event(&key);wait_keyboard=false;
    }
    test_time=deadline*10000+service_pause;service_pause=0;
    if(test_storage_wait_hook)test_storage_wait_hook(d);
    (void)timer_monotonic_us();poll_hid_events_once();
    if(d->bulk_done)test_time+=resume_delay;
    return true;
}
static void test_storage(void) {
    reset_test();
    uint8_t descriptor[44], input[4096], output[4096]={0};
    FILE *file=fopen("tools/fixtures/phison-13fe-6700-config.bin","rb"); assert(file);
    assert(fread(descriptor,1,sizeof(descriptor),file)==sizeof(descriptor)); fclose(file);
    struct xhci_device d={.speed=4,.descriptor_buffer=descriptor,.input_context=input,.output_context=output};
    assert(parse_storage_config(&d,sizeof(descriptor)));
    assert(d.bulk_ep[0].dci==4 && d.bulk_ep[1].dci==3 && d.configuration_value==1);
    for(unsigned i=0;i<2;i++) assert(d.bulk_ep[i].packet==1024 && d.bulk_ep[i].burst==3);
    for(unsigned size64=0;size64<2;size64++) {
        xhci.hcc_params1=size64?1u<<2:0;
        d.bulk_ep[0].ring_phys=0x12000; d.bulk_ep[1].ring_phys=0x13000;
        context_write32(output,0,2,0x0304); setup_bulk_input_context(&d);
        assert(context_read32(input,0,1)==25);
        assert(context_read32(input,1,0)>>27==4 && context_read32(input,1,2)==0x0304);
        assert(context_read32(input,5,1)==((1024u<<16)|(3u<<8)|(2u<<3)|6));
        assert(context_read32(input,4,1)==((1024u<<16)|(3u<<8)|(6u<<3)|6));
        assert(context_read32(input,5,2)==0x12001 && context_read32(input,4,2)==0x13001);
        assert(context_read32(input,5,4)==4096);
    }
    for(unsigned i=0;i<sizeof(descriptor);i++) assert(!parse_storage_config(&d,i));
    descriptor[27]=16; assert(!parse_storage_config(&d,44)); descriptor[27]=3; /* burst */
    descriptor[28]=1; assert(!parse_storage_config(&d,44)); descriptor[28]=0; /* streams */
    descriptor[33]=0x81; assert(!parse_storage_config(&d,44)); descriptor[33]=2; /* duplicate IN */
    descriptor[25]=5; assert(!parse_storage_config(&d,44)); descriptor[25]=6;
    descriptor[12]=1; assert(!parse_storage_config(&d,44)); descriptor[12]=0; /* alternate */
    d.speed=2; assert(!parse_storage_config(&d,44));

    /* A HID service consumes events while a bulk caller has yielded. Wrong
     * pointers are ignored, exact matches are retained for their waiter. */
    reset_test(); injected=0;
    struct xhci_trb events[64]={0}; xhci.event_ring=events; xhci.event_cycle=true;
    xhci.event_ring_phys=0x1000; xhci.rt_base=0x2000;
    struct xhci_device *disk=&xhci.devices[0], *kbd=&xhci.devices[1];
    *disk=(struct xhci_device){.present=true,.slot_id=1,.bulk_pending=true,.bulk_trb=0x9000,.bulk_dci=3};
    uint8_t report[64]={0,0,4};
    *kbd=(struct xhci_device){.present=true,.slot_id=2,.hid_keyboard=true,.interrupt_pending=true,
        .interrupt_trb=0xa000,.interrupt_dci=5,.interrupt_max_packet=64,.interrupt_buffer=report};
    events[0]=(struct xhci_trb){.parameter_low=0x9990,.status=1u<<24,.control=(32u<<10)|(1u<<24)|(3u<<16)|1};
    events[1]=(struct xhci_trb){.parameter_low=0xa000,.status=(13u<<24)|56,.control=(32u<<10)|(2u<<24)|(5u<<16)|1};
    events[2]=(struct xhci_trb){.parameter_low=0x9000,.status=1u<<24,.control=(32u<<10)|(1u<<24)|(3u<<16)|1};
    disk->bulk_timed=true;
    dispatch_transfer_event(&events[0]);assert(!disk->bulk_timing.observed);
    poll_hid_events_once();
    assert(disk->bulk_timing.observed && !disk->bulk_timing.seen);
    uint64_t observed=disk->bulk_timing.observed;
    dispatch_transfer_event(&events[2]);assert(disk->bulk_timing.observed==observed);
    assert(injected==1 && kbd->hid_reports==1 && !kbd->interrupt_pending);
    assert(disk->bulk_done && !disk->bulk_pending && disk->bulk_completion==1);
    /* A successful HID completion rearms immediately, including when consumed
     * by a bulk waiter. Old TRB events cannot consume the replacement request. */
    struct xhci_trb hid_ring[64]={0};
    kbd->interrupt_ready=true;kbd->interrupt_pending=true;kbd->interrupt_trb=0xa000;
    kbd->interrupt_ring=hid_ring;kbd->interrupt_ring_phys=0xb000;kbd->interrupt_cycle=true;
    report[0]=2; /* A distinct modifier report, not the duplicate suppression path. */
    dispatch_transfer_event(&events[1]);
    assert(kbd->interrupt_pending && kbd->interrupt_trb==0xb000 && kbd->hid_reports==2);
    dispatch_transfer_event(&events[1]);assert(kbd->hid_reports==2);
    report[2]=4;
    struct xhci_trb next_key=events[1];next_key.parameter_low=0xb000;
    dispatch_transfer_event(&next_key);
    assert(kbd->interrupt_pending && kbd->interrupt_trb==0xb010 && kbd->hid_reports==3);
    /* Bounded stalled transfer: reject all later submissions, preserving DMA. */
    struct xhci_trb ring[64]={0}; uint8_t bounce[4096], caller[512];
    disk->bulk_ep[1]=(struct xhci_bulk_endpoint){.dci=3,.ring=ring,.ring_phys=0x9000,.cycle=true};
    disk->bulk_buffer=bounce; disk->bulk_buffer_phys=0x10000;
    uint32_t actual=0;
    assert(!storage_bulk_transfer(disk,true,caller,512,&actual));
    assert(disk->bulk_failed && disk->bulk_pending && disk->bulk_ep[1].enqueue==1);
    assert(!strcmp(disk->bulk_reason,"deadline") && !disk->bulk_done && !disk->bulk_completion);
    assert(disk->bulk_length==512 && disk->bulk_elapsed_us>=2000000 && disk->bulk_spins>0);
    assert(!storage_bulk_transfer(disk,true,caller,512,&actual) && disk->bulk_ep[1].enqueue==1);
    /* A late exact completion retires pending state, but cannot unquarantine
     * storage or reclaim/reuse backing after an uncertain timeout/removal. */
    uint64_t retained_frees=freed;
    struct xhci_trb late_bulk={.parameter_low=0x9000,.status=1u<<24,
        .control=(32u<<10)|(1u<<24)|(3u<<16)|1};
    dispatch_transfer_event(&late_bulk);
    assert(disk->bulk_done && !disk->bulk_pending && disk->bulk_failed);
    assert(!storage_bulk_transfer(disk,true,caller,512,&actual));
    assert(disk->bulk_ep[1].enqueue==1 && disk->bulk_buffer==bounce &&
        disk->bulk_ep[1].ring==ring && freed==retained_frees);
    /* Fresh simulated controller: distinguish a received error event from a timeout. */
    disk->bulk_failed=disk->bulk_pending=false;disk->bulk_ep[1].enqueue=0;
    events[3]=(struct xhci_trb){.parameter_low=0x9000,.status=6u<<24,
        .control=(32u<<10)|(1u<<24)|(3u<<16)|1};
    assert(!storage_bulk_transfer(disk,true,caller,13,&actual));
    assert(!strcmp(disk->bulk_reason,"completion-code") && disk->bulk_completion==6 && disk->bulk_done);
    assert(disk->bulk_length==13 && disk->bulk_spins==0);
    /* A 500 ms status read on a fast CPU must survive the former total spin
     * budget. Model three microseconds per 256 polls (as on the laptop). */
    disk->bulk_failed=disk->bulk_pending=false;
    test_time_step=3;complete_device=disk;complete_at=test_time+500000;
    memset(bounce,0x5a,sizeof(bounce));memset(caller,0,sizeof(caller));
    assert(storage_bulk_transfer(disk,true,caller,13,&actual));
    assert(actual==13 && !memcmp(caller,bounce,13) && !disk->bulk_failed);
    assert(!strcmp(disk->bulk_reason,"completed") && test_time>=complete_at);
    assert(disk->bulk_ep[1].enqueue==2); /* Exactly one submission, no retry. */
    /* A progressing clock still enforces the original two-second deadline,
     * even when reaching it needs more than the old iteration allowance. */
    uint64_t before=test_time;
    assert(!storage_bulk_transfer(disk,true,caller,13,&actual));
    assert(!strcmp(disk->bulk_reason,"deadline") && test_time-before>=2000000);
    assert(disk->bulk_spins>XHCI_TRANSFER_TIMEOUT && disk->bulk_failed && disk->bulk_pending);
    /* A frozen reference must remain bounded and preserve DMA quarantine. */
    disk->bulk_failed=disk->bulk_pending=false;test_time_step=0;
    assert(!storage_bulk_transfer(disk,true,caller,13,&actual));
    assert(!strcmp(disk->bulk_reason,"clock-stalled") && disk->bulk_elapsed_us==0);
    assert(disk->bulk_spins<=XHCI_TRANSFER_TIMEOUT && disk->bulk_failed && disk->bulk_pending);
    uint64_t enqueue=disk->bulk_ep[1].enqueue;
    assert(!storage_bulk_transfer(disk,true,caller,13,&actual));
    assert(disk->bulk_ep[1].enqueue==enqueue);
    test_time_step=1000;
}

static void test_service_gap_edges(void) {
    struct xhci_device d={0};
    test_time=100;test_time_step=0;complete_device=NULL;
    d.bulk_timing.service_valid=true;d.bulk_service_at=100;storage_timing_device=&d;
    storage_service_check();assert(d.bulk_timing.service_checks==1 && d.bulk_timing.service_samples==1);
    for(unsigned i=0;i<255;i++)storage_service_check();
    assert(d.bulk_timing.service_checks==256 && d.bulk_timing.service_samples==1);
    test_time=100100;storage_service_check();
    assert(d.bulk_timing.service_gap_max_us==100000 && d.bulk_timing.service_samples==2);
    storage_service_sample(&d,100101,true);assert(d.bulk_timing.completion_gap_us==1);
    storage_service_sample(&d,99,false);assert(!d.bulk_timing.service_valid);
    d.bulk_timing.service_valid=true;d.bulk_timing.service_checks=UINT64_MAX;
    storage_service_check();assert(!d.bulk_timing.service_valid && d.bulk_timing.service_checks==UINT64_MAX);
    storage_timing_device=NULL;test_time_step=1000;
}
static void test_service_ring_results(void) {
    reset_test();test_time=100;test_time_step=0;complete_device=NULL;
    struct xhci_device d={0};
    struct xhci_trb ring[XHCI_EVENT_TRB_COUNT]={0},event={0};
    xhci.event_ring=ring;xhci.event_ring_phys=0x1000;xhci.event_cycle=true;xhci.rt_base=0x2000;
    d.bulk_timing.service_valid=true;d.bulk_service_at=100;storage_timing_device=&d;
    uint64_t clocks=test_clock_reads;
    assert(!poll_event(&event));
    assert(d.bulk_timing.service_checks==1 && d.bulk_timing.empty_checks==1 &&
        !d.bulk_timing.event_checks && d.bulk_timing.last_empty_sample_us==100);
    test_time=200;
    for(unsigned i=0;i<255;i++)assert(!poll_event(&event));
    assert(d.bulk_timing.service_checks==256 && d.bulk_timing.empty_checks==256 &&
        d.bulk_timing.last_empty_sample_us==100); /* Unsampled checks add no clock. */
    ring[0]=(struct xhci_trb){.parameter_low=0x1234,.control=(32u<<10)|1u};
    assert(poll_event(&event) && event.parameter_low==0x1234 && xhci.event_dequeue==1);
    assert(d.bulk_timing.service_checks==257 && d.bulk_timing.event_checks==1 &&
        d.bulk_timing.last_empty_sample_us==100 && d.bulk_timing.service_samples==2);
    test_time=300;
    for(unsigned i=0;i<255;i++)assert(!poll_event(&event));
    assert(d.bulk_timing.last_empty_sample_us==100);
    assert(!poll_event(&event));
    assert(d.bulk_timing.service_checks==513 && d.bulk_timing.empty_checks==512 &&
        d.bulk_timing.event_checks==1 && d.bulk_timing.last_empty_sample_us==300 &&
        d.bulk_timing.service_samples==3 && d.bulk_timing.service_valid);
    assert(test_clock_reads-clocks==3); /* Only the original every256 samples. */
    /* Overflow/rollback invalidate evidence without altering ring behavior. */
    d.bulk_timing.empty_checks=UINT64_MAX;
    assert(!poll_event(&event) && d.bulk_timing.empty_checks==UINT64_MAX &&
        !d.bulk_timing.service_valid && xhci.event_dequeue==1);
    d.bulk_timing.service_valid=true;d.bulk_timing.empty_checks=0;
    d.bulk_timing.event_checks=UINT64_MAX;ring[1].control=1;
    assert(poll_event(&event) && d.bulk_timing.event_checks==UINT64_MAX &&
        !d.bulk_timing.service_valid && xhci.event_dequeue==2);
    d.bulk_timing=(struct usb_bulk_timing){.service_valid=true};d.bulk_service_at=300;
    test_time=299;
    assert(!poll_event(&event) && !d.bulk_timing.service_valid && !d.bulk_timing.last_empty_sample_us);
    /* A stale saved observer cannot classify a replacement's check. */
    struct xhci_device peer={0};storage_timing_device=&peer;
    storage_service_result(&d,true,false);
    assert(!d.bulk_timing.service_valid && !peer.bulk_timing.empty_checks);
    storage_timing_device=NULL;
    struct usb_bulk_timing saved=d.bulk_timing;
    clocks=test_clock_reads;
    assert(!poll_event(&event) && !memcmp(&saved,&d.bulk_timing,sizeof(saved)));
    assert(test_clock_reads==clocks);
    test_time_step=1000;
    puts("xhci-service-ring: PASS exact existing checks, sampled empty head, unrelated event and invalid/foreign observation");
}
static void test_storage_wait(void) {
    assert(storage_poll_us==20000);storage_poll_us=4000; /* Retain initial-policy regression cases. */
    reset_test();test_time=100000;test_time_step=3;test_io_active=true;
    struct xhci_trb events[64]={0},ring[64]={0};
    uint8_t bounce[4096]={0x5a},caller[512]={0},report[64]={0,0,4};
    xhci.event_ring=events;xhci.event_cycle=true;xhci.event_ring_phys=0x1000;xhci.rt_base=0x2000;
    struct xhci_device *d=&xhci.devices[0];
    *d=(struct xhci_device){.present=true,.slot_id=1,.bulk_buffer=bounce,.bulk_buffer_phys=0x10000};
    d->bulk_ep[1]=(struct xhci_bulk_endpoint){.dci=3,.ring=ring,.ring_phys=0x9000,.cycle=true};
    xhci.devices[1]=(struct xhci_device){.present=true,.slot_id=2,.hid_keyboard=true,.interrupt_pending=true,
        .interrupt_trb=0xa000,.interrupt_dci=5,.interrupt_max_packet=64,.interrupt_buffer=report};
    uint32_t actual=0;unsigned before=injected;wait_calls=bulk_wakes=0;
    trace_bulk=true;
    complete_device=d;complete_at=test_time+2000;
    assert(storage_bulk_transfer(d,true,caller,13,&actual) && !wait_calls && actual==13);
    struct usb_bulk_timing sample;storage_bulk_timing(d,&sample);
    assert(sample.seen && sample.observed-sample.submitted>=2000 && sample.resumed-sample.observed==3);
    resume_delay=12345;
    complete_device=d;complete_at=test_time+500000;wait_keyboard=true;
    assert(storage_bulk_transfer(d,true,caller,13,&actual) && wait_calls>20);
    storage_bulk_timing(d,&sample);
    assert(sample.seen && sample.observed-sample.submitted>=500000 && sample.resumed-sample.observed==resume_delay+2*test_time_step);
    assert(sample.service_valid && sample.service_checks>=sample.service_samples);
    assert(sample.service_samples==(sample.service_checks-1)/256+1);
    assert(sample.empty_checks>0 && sample.event_checks>0 &&
        sample.empty_checks+sample.event_checks==sample.service_checks &&
        sample.last_empty_sample_us>=sample.submitted && sample.last_empty_sample_us<=sample.observed);
    assert(sample.service_gap_max_us<11000 && sample.completion_gap_us<=sample.service_gap_max_us);
    assert(!storage_timing_device);
    resume_delay=0;
    complete_device=d;complete_at=test_time+500000;service_pause=75000;
    assert(storage_bulk_transfer(d,true,caller,13,&actual));
    storage_bulk_timing(d,&sample);
    assert(sample.service_valid && sample.service_gap_max_us>=75000 && sample.service_gap_max_us<86000);
    assert(injected==before+1 && bulk_wakes==3 && actual==13 && caller[0]==0x5a);
    assert(d->bulk_wait_calls==wait_calls && d->bulk_wait_us>400000);
    assert(d->bulk_ep[1].enqueue==3 && !d->bulk_pending && !d->bulk_failed);
    uint64_t start=test_time;unsigned waited=wait_calls;
    assert(!storage_bulk_transfer(d,true,caller,13,&actual));
    assert(wait_calls>waited && test_time-start>=2000000 && test_time-start<2020000);
    assert(d->bulk_failed && d->bulk_pending && !strcmp(d->bulk_reason,"deadline"));
    storage_bulk_timing(d,&sample);assert(!sample.seen && !sample.observed && !sample.resumed && !storage_timing_device);
    trace_bulk=false;
    uint64_t enqueue=d->bulk_ep[1].enqueue;
    assert(!storage_bulk_transfer(d,true,caller,13,&actual) && d->bulk_ep[1].enqueue==enqueue);
    d->bulk_failed=d->bulk_pending=false;wait_refused=true;
    complete_device=d;complete_at=test_time+10000;
    assert(storage_bulk_transfer(d,true,caller,13,&actual)); /* bounded poll fallback */
    wait_refused=false;
    uint64_t old=99;test_io_foreign=true;
    assert(!xhci_storage_wait_policy(0,&old) && old==99);test_io_foreign=false;
    test_io_active=false;assert(!xhci_storage_wait_policy(0,&old));test_io_active=true;
    assert(!xhci_storage_wait_policy(123,&old) && !xhci_storage_wait_policy(0,NULL));
    d->bulk_pending=true;assert(!xhci_storage_wait_policy(0,&old));d->bulk_pending=false;
    d->bulk_failed=true;assert(!xhci_storage_wait_policy(0,&old));d->bulk_failed=false;
    /* Controlled completion latency, identical driver/event fixture and clock
     * phase. Demonstrate the tick-quantization cost rather than hide it. */
    static const uint64_t delay[]={2000,5000,9000,15000,25000,100000};
    for(unsigned i=0;i<sizeof(delay)/sizeof(delay[0]);i++) {
        uint64_t duration[3];static const uint64_t policies[]={0,4000,20000};
        for(unsigned mode=0;mode<3;mode++) {
            assert(xhci_storage_wait_policy(policies[mode],&old));
            test_time=((test_time/10000)+1)*10000;
            uint64_t began=test_time;complete_device=d;complete_at=began+delay[i];
            unsigned before_wait=wait_calls;
            assert(storage_bulk_transfer(d,true,caller,13,&actual));
            duration[mode]=test_time-began;
            assert(duration[mode]>=delay[i] && duration[mode]<=delay[i]+10020);
            if(!policies[mode] || delay[i]<policies[mode])assert(wait_calls==before_wait);
            if(policies[mode] && delay[i]>policies[mode]+10000)assert(wait_calls>before_wait);
        }
        if(delay[i]==5000)assert(duration[1]>duration[0]+4000 && duration[2]<duration[0]+20);
        printf("storage-wait-latency: device_us=%llu poll_us=%llu wait4_us=%llu wait20_us=%llu\n",
            (unsigned long long)delay[i],(unsigned long long)duration[0],
            (unsigned long long)duration[1],(unsigned long long)duration[2]);
    }
    assert(xhci_storage_wait_policy(20000,&old));
    test_io_active=false;test_time_step=1000;
    puts("xhci-storage-wait: PASS fast path, delayed completion/HID, wake, bounded deadline, no retry and refusal fallback");
}

static void test_pro121_trackpad(void) {
    reset_test();
    uint8_t descriptor[4096]={0},config=0;
    FILE *file=fopen("tools/fixtures/apple-05ac-0273-config.bin","rb");
    assert(file && fread(descriptor,1,sizeof(descriptor),file)==141);
    fclose(file);
    struct xhci_device d={.present=true,.slot_id=1,.vendor_id=0x05ac,.product_id=0x0273,
        .speed=1,.device_bcd=0x0622,.descriptor_buffer=descriptor,
        .descriptor_buffer_phys=(uintptr_t)descriptor};
    assert(parse_hid_input_config(&d,141,&config));
    assert(d.hid_boot_keyboard && d.interface_number==1 && d.interrupt_dci==5);
    xhci_set_trackpad_capture(false);
    assert(!parse_trackpad_config(&d,141));
    xhci_set_trackpad_capture(true);
    xhci_set_trackpad_pointer(true);
    assert(!parse_trackpad_config(&d,141));
    xhci_set_trackpad_gestures(true);
    xhci_set_trackpad_pointer(false);
    assert(!parse_trackpad_config(&d,141)); /* capture plus gestures */
    xhci_set_trackpad_capture(false);
    assert(!parse_trackpad_config(&d,141)); /* gestures without pointing */
    xhci_set_trackpad_pointer(true);
    assert(parse_trackpad_config(&d,141) && d.trackpad.report_type==4);
    xhci_set_trackpad_gestures(false);
    assert(parse_trackpad_config(&d,141) && d.trackpad.report_type==4);
    xhci_set_trackpad_pointer(false);
    xhci_set_trackpad_capture(true);
    d.device_bcd++; assert(!parse_trackpad_config(&d,141)); d.device_bcd--;
    d.product_id++; assert(!parse_trackpad_config(&d,141)); d.product_id--;
    for(unsigned n=0;n<141;n++) assert(!parse_trackpad_config(&d,n));
    descriptor[79]=0x82; assert(!parse_trackpad_config(&d,141)); descriptor[79]=0x83;
    assert(parse_trackpad_config(&d,141));
    assert(d.trackpad.report_type==4 && d.trackpad.dci==7 && d.trackpad.interval==1);
    for(unsigned fail=0;fail<3;fail++) {
        struct xhci_trb ring[64]={0},events[64]={0};
        d.control_failed=d.control_pending=d.ep0_quarantined=false;
        d.ep0_ring=ring; d.ep0_ring_phys=0x9000; d.ep0_enqueue=0; d.ep0_cycle=true;
        xhci.db_base=0x1000; xhci.rt_base=0x2000; xhci.event_ring=events;
        xhci.event_cycle=true; xhci.event_dequeue=0;
        for(unsigned i=0;i<2;i++) events[i]=(struct xhci_trb){.parameter_low=0x9020+48*i,
            .status=((fail==i+1)?6u:1u)<<24,.control=(32u<<10)|(1u<<24)|(1u<<16)|1};
        mode_device=&d; mode_doorbells=0;
        assert(enable_trackpad_mode(&d)==(fail==0));
        assert(mode_doorbells==(fail==1?1u:2u));
        assert(ring[0].parameter_low==0x030201a1 && ring[0].parameter_high==0x00020002);
        if (fail!=1) assert(ring[3].parameter_low==0x03020921 && ring[3].parameter_high==0x00020002);
        mode_device=NULL;
    }
    xhci_set_trackpad_capture(false);
    /* Reproduce a Type 4 press, held movement and lift on the keyboard's sibling endpoint. */
    reset_test();
    xhci_set_trackpad_pointer(true);
    struct xhci_trb ring[64]={0};
    uint8_t data[APPLE_TRACKPAD_TYPE4_MAX]={0};
    struct xhci_device *pad=&xhci.devices[0];
    pad->present=true; pad->slot_id=1;
    struct xhci_trackpad_endpoint *t=&pad->trackpad;
    t->candidate=true; t->report_type=4; t->dci=7; t->ready=true;
    t->ring=ring; t->ring_phys=0xb000; t->cycle=true;
    t->buffer=data; t->buffer_phys=(uintptr_t)data;
    submit_trackpad_poll(pad);
    assert(t->pending && ring[0].status==526);
    for (unsigned i=0;i<3;i++) {
        if (i<2) { data[31]=1; data[50]=20+64*i; data[52]=100-32*i; data[64]=181; }
        struct xhci_trb event={.parameter_low=(uint32_t)t->trb,.status=(13u<<24)|(526u-(i==2?46:76)),
            .control=(32u<<10)|(1u<<24)|(7u<<16)};
        dispatch_transfer_event(&event);
        assert(last_pointer.buttons==(i<2));
        if(i==1) assert(last_pointer.dx>0 && last_pointer.dy>0);
    }
    assert(t->reports==3 && t->pointer_motion==1 && t->pointer_buttons==2 && t->lifts==1);
    /* Type 4 uses a 46-byte header and two prefixed 30-byte contacts.
     * Identical motion must scroll only in the explicit gesture profile. */
    for(unsigned gestures=0;gestures<2;gestures++) {
        xhci_set_trackpad_gestures(gestures);
        test_pointer_options=SRV_POINTER_TAPS|SRV_POINTER_DISABLE_WHILE_TYPING;
        unsigned before=pointer_injected,taps=tap_injected;
        for (unsigned i=0;i<4;i++) {
            if (i<3) {
                data[50]=32; data[80]=128;
                data[52]=data[82]=i==1?192:32;
                data[64]=181; data[94]=94;
            }
            struct xhci_trb event={.parameter_low=(uint32_t)t->trb,
                .status=(13u<<24)|(526u-(i==3?46:106)),.control=(32u<<10)|(1u<<24)|(7u<<16)};
            dispatch_transfer_event(&event);
            if(gestures && (i==1 || i==2)) {
                assert(last_pointer.wheel_y==(i==1?10:-10));
                assert(!last_pointer.dx && !last_pointer.dy && !last_pointer.buttons);
            }
        }
        assert(pointer_injected==before+2*gestures && t->scroll_events==2*gestures);
        assert(tap_injected==taps && !t->malformed && !t->errors);
    }
    test_pointer_options=0;
    xhci_set_trackpad_gestures(false);
    xhci_set_trackpad_pointer(false);
    puts("pro121-trackpad: PASS mode gating, keyboard selection, Type 4 drag, lift and two-finger scroll");
}

static void test_pro112_trial_input(void) {
    bool pointer=trackpad_pointer_enabled,gestures=trackpad_gestures;
    reset_test();
    xhci_set_trackpad_pointer(true);
    xhci_set_trackpad_gestures(true);
    struct xhci_device *d=&xhci.devices[0];
    *d=(struct xhci_device){.present=true,.addressed=true,.port_id=12,.slot_id=7,
        .vendor_id=0x05ac,.product_id=0x0262,.control_failed=true};
    assert(!xhci_pro112_trial_input_ready());
    d->control_failed=false;d->configured=true;d->hid_keyboard=true;
    d->interrupt_ready=true;d->interrupt_dci=7;
    assert(!xhci_pro112_trial_input_ready());
    d->trackpad=(struct xhci_trackpad_endpoint){.ready=true,.candidate=true,.dci=3,.report_type=2};
    assert(xhci_pro112_trial_input_ready());
    d->interrupt_failed=true;assert(!xhci_pro112_trial_input_ready());d->interrupt_failed=false;
    d->removed=true;assert(!xhci_pro112_trial_input_ready());d->removed=false;
    d->trackpad.ready=false;xhci.devices[1]=*d;xhci.devices[1].trackpad.ready=true;
    xhci.devices[1].port_id=3;
    assert(!xhci_pro112_trial_input_ready());
    xhci_set_trackpad_pointer(pointer);
    xhci_set_trackpad_gestures(gestures);
    reset_test();
}

static void test_pro_trackpad(const char *fixture) {
    test_pro112_trial_input();
    reset_test();
    uint8_t descriptor[4096]={0},input[4096]={0},output[4096]={0};
    FILE *file=fopen(fixture,"rb");assert(file && fread(descriptor,1,84,file)==84);fclose(file);
    struct xhci_device d={.present=true,.slot_id=1,.vendor_id=0x05ac,.product_id=0x0262,.speed=1,
        .descriptor_buffer=descriptor,.descriptor_buffer_phys=(uintptr_t)descriptor,
        .input_context=input,.output_context=output};
    xhci_set_trackpad_capture(true);
    assert(parse_trackpad_config(&d,84));
    assert(d.trackpad.dci==3 && d.trackpad.report_type==2 && d.trackpad.packet==64 && d.trackpad.interval==2);
    d.product_id=0x0263;assert(!parse_trackpad_config(&d,84));d.product_id=0x0262;
    descriptor[54]=0x82;assert(!parse_trackpad_config(&d,84));descriptor[54]=0x81;
    descriptor[56]=32;assert(!parse_trackpad_config(&d,84));descriptor[56]=64;
    for(unsigned wide=0;wide<2;wide++) {
        xhci.hcc_params1=wide?4:0;
        context_write32(output,0,0,7u<<27);setup_trackpad_input_context(&d);
        assert(context_read32(input,0,1)==(1u|(1u<<3)));
        assert(context_read32(input,1,0)>>27==7 && context_read32(input,8,1)==0);
        assert(context_read32(input,4,1)>>16==64);
    }
    for(unsigned fail=0;fail<3;fail++) {
        struct xhci_trb ring[64]={0},events[64]={0};
        d.control_failed=d.control_pending=false; /* Independent modeled device per failure case. */
        d.ep0_ring=ring;d.ep0_ring_phys=0x9000;d.ep0_enqueue=0;d.ep0_cycle=true;
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;xhci.event_dequeue=0;
        for(unsigned i=0;i<2;i++) events[i]=(struct xhci_trb){.parameter_low=0x9020+48*i,
            .status=((fail==i+1)?6u:1u)<<24,.control=(32u<<10)|(1u<<24)|(1u<<16)|1};
        mode_device=&d;mode_doorbells=0;
        assert(enable_trackpad_mode(&d)==(fail==0));
        assert(mode_doorbells==(fail==1?1u:2u));
        assert(((ring[0].control>>16)&3)==3 && (ring[1].control&XHCI_DATA_DIR_IN));
        if(fail!=1) {
            assert(((ring[3].control>>16)&3)==2 && !(ring[4].control&XHCI_DATA_DIR_IN));
            assert(ring[5].control&XHCI_STATUS_DIR_IN);
            assert(ring[3].parameter_low==0x03000921);
        }
        mode_device=NULL;
    }
    xhci_set_trackpad_capture(false);
    struct xhci_trb input_ring[64]={0};uint8_t report[APPLE_TRACKPAD_REPORT_MAX]={0};
    xhci.devices[0]=d;struct xhci_trackpad_endpoint *t=&xhci.devices[0].trackpad;
    t->ready=true;t->pending=true;t->trb=0xa000;t->ring=input_ring;t->ring_phys=0xb000;
    t->cycle=true;t->buffer=report;t->buffer_phys=(uintptr_t)report;
    report[15]=1;report[30]=4;report[32]=123;report[34]=45;report[46]=10;
    struct xhci_trb event={.parameter_low=0xa000,.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-58),
        .control=(32u<<10)|(1u<<24)|(3u<<16)};
    dispatch_transfer_event(&event);
    assert(t->reports==1 && t->frame.count==1 && t->frame.button && t->frame.contacts[0].x==123);
    puts("pro-trackpad: PASS exact interface/DCI, keyboard preservation, feature read/modify/write and failures");
}

static void test_trackpad(const char *fixture,bool pointer,bool gestures,uint16_t product) {
    xhci_set_trackpad_gestures(false);
    xhci_set_trackpad_pointer(false); pointer_injected=0;pointer_canceled=0;
    tap_injected=0;test_pointer_options=0;
    reset_test();
    uint8_t descriptor[84];
    FILE *file=fopen(fixture,"rb"); assert(file);
    assert(fread(descriptor,1,sizeof(descriptor),file)==84); fclose(file);
    uint8_t input[4096]={0},output[4096]={0},keyboard[64]={0,0,4};
    uint8_t buffer[APPLE_TRACKPAD_REPORT_MAX];
    struct xhci_trb ring[64]={0};
    struct xhci_device *d=&xhci.devices[0];
    *d=(struct xhci_device){.present=true,.slot_id=1,.vendor_id=0x05ac,.product_id=product,.device_bcd=0x0171,.speed=1,
        .descriptor_buffer=descriptor,.input_context=input,.output_context=output,
        .hid_keyboard=true,.interrupt_dci=5,.interrupt_max_packet=64,.interrupt_buffer=keyboard,
        .interrupt_pending=true,.interrupt_trb=0xa000};
    xhci_set_trackpad_capture(false); assert(!parse_trackpad_config(d,84));
    xhci_set_trackpad_capture(!pointer); xhci_set_trackpad_pointer(pointer); xhci_set_trackpad_gestures(gestures);
    for (unsigned n=0;n<84;n++) assert(!parse_trackpad_config(d,n));
    d->product_id=0x0292; assert(!parse_trackpad_config(d,84)); d->product_id=product;
    if (product==0x0290) {
        d->device_bcd=0x0170; assert(!parse_trackpad_config(d,84)); d->device_bcd=0x0171;
        d->vendor_id=0x1234; assert(!parse_trackpad_config(d,84)); d->vendor_id=0x05ac;
        d->speed=3; assert(!parse_trackpad_config(d,84)); d->speed=1;
        descriptor[81]=32; assert(!parse_trackpad_config(d,84)); descriptor[81]=64;
        descriptor[83]=2; assert(!parse_trackpad_config(d,84)); descriptor[83]=1;
        assert(!pointer_injected);
    }
    descriptor[62]=1; assert(!parse_trackpad_config(d,84)); descriptor[62]=0; /* alternate */
    descriptor[79]=0x82; assert(!parse_trackpad_config(d,84)); descriptor[79]=0x83;
    assert(parse_trackpad_config(d,84));
    assert(d->trackpad.candidate && d->trackpad.dci==7 && d->trackpad.interval==1);
    assert(d->trackpad.report_type==3 && enable_trackpad_mode(d)); /* No EP0 mode write. */
    struct xhci_trackpad_endpoint *t=&d->trackpad;
    t->ring_phys=0xb000; t->ring=ring; t->buffer=buffer; t->buffer_phys=0xc000; t->cycle=true;
    for (unsigned wide=0;wide<2;wide++) {
        xhci.hcc_params1=wide?1u<<2:0;
        context_write32(output,0,0,5u<<27); context_write32(output,0,2,0x203);
        setup_trackpad_input_context(d);
        assert(context_read32(input,0,1)==(1u|(1u<<7)));
        assert(context_read32(input,1,0)>>27==7 && context_read32(input,1,2)==0x203);
        assert(context_read32(input,6,1)==0); /* Keyboard context untouched. */
        assert(context_read32(input,8,0)==3u<<16);
        assert(context_read32(input,8,1)>>16==64);
        assert(context_read32(input,8,4)==(APPLE_TRACKPAD_REPORT_MAX|(64u<<16)));
        assert(context_read32(input,8,2)==0xb001);
        context_write32(output,0,0,9u<<27); setup_trackpad_input_context(d);
        assert(context_read32(input,1,0)>>27==9); /* Preserve larger slot entries. */
    }
    submit_trackpad_poll(d); assert(!t->pending);
    t->ready=true; submit_trackpad_poll(d);
    assert(t->pending && t->trb==0xb000 && ring[0].status==APPLE_TRACKPAD_REPORT_MAX);
    assert((ring[0].control&(XHCI_TRB_IOC|XHCI_TRB_ISP))==(XHCI_TRB_IOC|XHCI_TRB_ISP));
    buffer[23]=1; buffer[38]=4; buffer[40]=123; buffer[42]=45; buffer[54]=10;
    struct xhci_trb e={.parameter_low=0xb000,.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-66),
        .control=(32u<<10)|(1u<<24)|(7u<<16)};
    d->bulk_pending=true; d->bulk_dci=3; d->bulk_trb=0xd000;
    delivery_reports=delivery_changed=0;
    dispatch_transfer_event(&e);
    assert(delivery_reports==pointer && delivery_changed==pointer);
    assert(pointer_injected==(pointer?1u:0u));
    if (pointer) assert(last_pointer.buttons==1 && !last_pointer.dx && !last_pointer.dy);
    assert(t->reports==1 && t->contact_reports==1 && t->button_reports==1);
    assert(t->frame.count==1 && t->frame.contacts[0].x==123 && t->last_length==66);
    assert(t->samples[1].length==66 && t->samples[1].data[40]==123 && t->samples[3].length==66);
    assert(t->pending && t->trb==0xb010 && d->interrupt_pending && d->bulk_pending);
    dispatch_transfer_event(&e); assert(t->reports==1); /* Old pointer ignored. */
    e.parameter_low=0xb010; e.control=(32u<<10)|(1u<<24)|(5u<<16);
    dispatch_transfer_event(&e); assert(t->reports==1 && t->pending); /* Wrong DCI ignored. */
    assert(delivery_reports==pointer);
    e.parameter_low=0xa000; e.status=(13u<<24)|56;
    unsigned before=injected; dispatch_transfer_event(&e);
    assert(injected==before+1 && !d->interrupt_pending && t->pending && d->bulk_pending);
    if (gestures) assert(t->typing_until>test_time);
    e.parameter_low=0xb010; e.control=(32u<<10)|(1u<<24)|(7u<<16);
    e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-38); dispatch_transfer_event(&e);
    assert(t->reports==2 && t->frame.count==0 && !t->frame.button && !t->last_contact_us); /* Lift frame. */
    assert(pointer_injected==(pointer?2u:0u));
    if (pointer) assert(!last_pointer.buttons);
    assert(t->lifts==1 && t->max_contacts==1 && t->samples[1].data[40]==123);
    e.parameter_low=0xb020; e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-65);
    dispatch_transfer_event(&e); assert(t->malformed==1 && t->reports==2 && t->pending);
    assert(t->samples[4].length==65);
    buffer[54]=10; buffer[82]=10;
    e.parameter_low=0xb030; e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-94);
    dispatch_transfer_event(&e); assert(t->max_contacts==2 && t->samples[2].length==94);
    if (pointer) {
        /* Release after malformed input, then start a new drag on the same
         * endpoint while the original bulk request remains pending. */
        buffer[23]=1; buffer[54]=10; buffer[40]=32;
        e.parameter_low=(uint32_t)t->trb; e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-66);
        dispatch_transfer_event(&e); assert(last_pointer.buttons==1 && d->bulk_pending);
        buffer[23]=1; buffer[54]=10; buffer[40]=64;
        e.parameter_low=(uint32_t)t->trb;
        dispatch_transfer_event(&e); assert(last_pointer.dx==2 && last_pointer.buttons==1);
    }
    if (gestures) {
        t->typing_until=0;
        buffer[54]=buffer[82]=10;
        e.parameter_low=(uint32_t)t->trb; e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-94);
        dispatch_transfer_event(&e); /* New centroid baseline, releases the drag. */
        buffer[54]=buffer[82]=10; buffer[42]=buffer[70]=160;
        e.parameter_low=(uint32_t)t->trb; dispatch_transfer_event(&e);
        assert(last_pointer.wheel_y==10 && !last_pointer.dx && !last_pointer.dy && t->scroll_events==1);
        assert(t->scroll_positive==1 && !t->scroll_negative);
        buffer[54]=buffer[82]=10; buffer[42]=buffer[70]=0;
        e.parameter_low=(uint32_t)t->trb; dispatch_transfer_event(&e);
        assert(last_pointer.wheel_y==-10 && !last_pointer.dx && !last_pointer.dy && t->scroll_events==2);
        buffer[23]=1; buffer[54]=10;
        e.parameter_low=(uint32_t)t->trb; e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-66);
        dispatch_transfer_event(&e); assert(last_pointer.buttons==1);
    }
    if (gestures) {
        /* Actual Type 3 bytes through the shared transfer dispatcher: the
         * stationary click contact must not dilute second-finger steering. */
        unsigned events=pointer_injected;
        for(unsigned step=0;step<3;step++) {
            unsigned x=1000+160*step;
            buffer[23]=1;buffer[54]=buffer[82]=10;
            buffer[40]=64;buffer[42]=160;
            buffer[68]=x&255;buffer[69]=x>>8;buffer[70]=160;
            e.parameter_low=(uint32_t)t->trb;
            e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-94);
            dispatch_transfer_event(&e);
            assert(d->bulk_pending && t->pointer.buttons==1);
        }
        assert(pointer_injected==events+1 && last_pointer.dx==10 && !last_pointer.dy);
        assert(last_pointer.buttons==1 && !last_pointer.wheel_x && !last_pointer.wheel_y);
        assert(t->drag_frames==3 && t->drag_rebases==2 && !t->drag_handoffs);
    }
    if(gestures) {
        xhci_set_vertical_study(true);
        /* Full Apple reports complete one primary and one secondary tap. */
        e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-38);
        dispatch_transfer_event(&e);test_pointer_options=SRV_POINTER_TAPS;test_time_step=20000;
        for(unsigned contacts=1;contacts<=2;contacts++) {
            unsigned before=tap_injected;
            buffer[54]=10;buffer[40]=64;
            if(contacts==2) { buffer[82]=10;buffer[68]=232;buffer[69]=3; }
            e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-(38+28*contacts));
            dispatch_transfer_event(&e);assert(tap_injected==before);
            e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-38);
            dispatch_transfer_event(&e);
            assert(tap_injected==before+1 && last_tap==contacts && !last_pointer.buttons && d->bulk_pending);
        }
        assert(t->pointer.vertical_study && t->tap_pending_frames==1);
        xhci_set_vertical_study(false);
        assert(!t->secondary_presses && t->tap_primary==1 && t->tap_secondary==1);test_pointer_options=0;test_time_step=1000;
        /* Physical secondary press survives one finger lifting, even with
         * tapping disabled, while bulk transport remains active. */
        buffer[23]=1;buffer[54]=buffer[82]=10;
        e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-94);
        dispatch_transfer_event(&e);assert(last_pointer.buttons==2 && d->bulk_pending);
        buffer[23]=1;buffer[54]=10;buffer[40]=64;
        e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-66);
        dispatch_transfer_event(&e);assert(t->pointer.buttons==2 && !t->pointer.tap_armed);
        buffer[23]=0;e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-38);
        dispatch_transfer_event(&e);assert(!last_pointer.buttons && tap_injected==2);
    }
    e.parameter_low=(uint32_t)t->trb; e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX+1);
    dispatch_transfer_event(&e); assert(t->errors==1 && !t->ready && !t->pending);
    if (pointer) assert(!last_pointer.buttons && t->pointer_cancels==2 && t->pointer_motion==(gestures?2u:1u));
    if(pointer && !gestures) assert(pointer_canceled==1); /* Fault is not a normal release. */
    submit_trackpad_poll(d); assert(!t->pending); /* Error doesn't become a retry storm. */
    struct xhci_trackpad_capture capture;
    xhci_trackpad_snapshot(&capture);
    assert(capture.vendor_id==0x05ac && capture.product_id==product &&
           capture.device_bcd==0x0171 && capture.report_type==3);
    assert(capture.tap_pending_frames==gestures && !capture.vertical_commits);
    assert(capture.secondary_presses==gestures);
    assert(capture.scroll_positive==gestures && capture.scroll_negative==gestures);
    assert(capture.held_motion==(pointer ? (gestures ? 2u : 1u) : 0u));
    assert(capture.found && capture.max_contacts==2 && capture.lifts==(gestures?5u:1u) && capture.errors==1);
    assert(capture.tap_primary==(gestures?1u:0u) && capture.tap_secondary==(gestures?1u:0u));
    assert(capture.drag_frames==(gestures?4u:0u) && capture.drag_rebases==(gestures?3u:0u));
    assert(capture.samples[2].length==94 && capture.samples[1].data[40]==123);
    t->pointer.tap_rejections.count[TAP_REJECT_MOVEMENT]=7;
    t->pointer.tap_rejections.two_finger[TAP_REJECT_MOVEMENT]=3;
    t->pointer.tap_rejections.max_age_us[TAP_REJECT_MOVEMENT]=20000;
    t->pointer.tap_rejections.max_travel[TAP_REJECT_MOVEMENT]=96;
    bool armed=t->pointer.tap_armed;
    xhci_trackpad_reset_capture(); xhci_trackpad_snapshot(&capture);
    assert(!capture.tap_pending_frames && !capture.vertical_commits && !capture.typing_two_frames);
    assert(!capture.secondary_presses && !capture.scroll_positive && !capture.scroll_negative);
    assert(t->pointer.tap_armed==armed);
    for(unsigned i=0;i<TAP_REJECT_COUNT;i++) {
        assert(!t->pointer.tap_rejections.count[i] && !t->pointer.tap_rejections.two_finger[i]);
        assert(!t->pointer.tap_rejections.max_age_us[i] && !t->pointer.tap_rejections.max_travel[i]);
    }
    assert(capture.found && !capture.reports && !capture.samples[1].length && capture.errors==1);
    assert(!capture.drag_frames && !capture.drag_rebases && !capture.drag_handoffs && !capture.tap_primary && !capture.tap_secondary);
    if (pointer) assert(capture.pointer_enabled && capture.pointer_cancels==0);
    if(gestures) {
        /* A broad contact interrupting a held press is cancellation, not a
         * widget-activating release. Do not rearm while the pad stays pressed. */
        t->ready=true;t->pointer=(struct trackpad_pointer){0};submit_trackpad_poll(d);
        buffer[23]=1;buffer[54]=10;buffer[55]=0;
        e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-66);
        dispatch_transfer_event(&e);assert(last_pointer.buttons==1);
        unsigned canceled=pointer_canceled;
        buffer[54]=601&255;buffer[55]=601>>8;e.parameter_low=(uint32_t)t->trb;
        dispatch_transfer_event(&e);assert(pointer_canceled==canceled+1 && !last_pointer.buttons);
        buffer[54]=10;buffer[55]=0;e.parameter_low=(uint32_t)t->trb;
        dispatch_transfer_event(&e);assert(!t->pointer.buttons && pointer_canceled==canceled+1);
        buffer[23]=0;e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-38);
        dispatch_transfer_event(&e);
        buffer[23]=1;e.parameter_low=(uint32_t)t->trb;e.status=(13u<<24)|(APPLE_TRACKPAD_REPORT_MAX-66);
        dispatch_transfer_event(&e);assert(last_pointer.buttons==1);
        cancel_trackpad_pointer(t);assert(pointer_canceled==canceled+2);
    }
    assert(t->rearm_time.count>0);
    if(gestures) assert(t->contact_gap.count>0);
    xhci_set_trackpad_capture(false); xhci_set_trackpad_pointer(false); xhci_set_trackpad_gestures(false);
    puts("trackpad-transport: PASS opt-in, exact descriptor, independent context/ring, multi-packet length, keyboard/bulk coexistence, stale events, errors; synthetic only");
}

static void test_network_transport(void) {
    reset_test();test_time=0;test_time_step=1;complete_device=NULL;
    xhci.op_base=0x100;xhci.db_off=0x3000;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS)=XHCI_PORTSC_CCS;
    struct xhci_network n={.ready=true};
    struct xhci_device d={.network=&n,.slot_id=1,.port_id=1};
    xhci_poll_worker_started=false;xhci.operational=true;xhci_input_probe_active=false;
    assert(!network_rx_wake_ready(&d));
    xhci_poll_worker_started=true;assert(network_rx_wake_ready(&d));
    xhci_input_probe_active=true;assert(!network_rx_wake_ready(&d));xhci_input_probe_active=false;
    xhci.operational=false;assert(!network_rx_wake_ready(&d));xhci.operational=true;
    n.ready=false;assert(!network_rx_wake_ready(&d));n.ready=true;
    xhci_poll_worker_started=false;
    struct xhci_trb rings[3][XHCI_TRB_COUNT];uint8_t buffers[3][4096];
    memset(rings,0,sizeof(rings));memset(buffers,0,sizeof(buffers));
    for(unsigned i=0;i<3;i++) {
        n.ep[i].hw=(struct xhci_bulk_endpoint){.dci=(uint8_t)(i+2),.packet=64,
            .ring=rings[i],.ring_phys=(uint64_t)rings[i],.cycle=true};
        n.ep[i].buffer=buffers[i];n.ep[i].buffer_phys=(uint64_t)buffers[i];
        write_link_trb(rings[i],(uint64_t)rings[i],true);
    }
    network_service(&d);assert(n.ep[1].pending && n.ep[2].pending && !n.ep[0].pending);
    /* Captured ECM configuration 3 reports speed/link on data interface 1.
     * Generic devices must continue to reject that unexpected interface. */
    uint8_t speed[]={0xa1,0x2a,0,0,1,0,8,0,0,0xca,0x9a,0x3b,0,0xca,0x9a,0x3b};
    n.config.data_interface=1;
    memcpy(n.ep[2].buffer,speed,sizeof(speed));
    unsigned notification_wakes=net_wakeups;
    assert(network_event(&d,4,n.ep[2].trb,13,64-sizeof(speed)));
    assert(net_wakeups==notification_wakes && n.notify_completed_us==test_time);
    network_service(&d);
    assert(n.notifications==0 && !n.link.downstream_bps);
    n.config.notify_data_interface=true;
    memcpy(n.ep[2].buffer,speed,sizeof(speed));
    assert(network_event(&d,4,n.ep[2].trb,13,64-sizeof(speed)));network_service(&d);
    assert(n.notifications==1 && n.link.downstream_bps==1000000000);
    assert(net_wakeups==notification_wakes); /* Speed updates alone do not wake RX. */
    uint8_t up[]={0xa1,0,1,0,1,0,0,0};
    memcpy(n.ep[2].buffer,up,sizeof(up));
    assert(network_event(&d,4,n.ep[2].trb,13,64-sizeof(up)));network_service(&d);
    assert(n.link.up && net_wakeups==notification_wakes+1);
    for(unsigned i=0;i<20;i++) {
        memcpy(n.ep[2].buffer,up,sizeof(up));
        assert(network_event(&d,4,n.ep[2].trb,13,64-sizeof(up)));network_service(&d);
    }
    assert(net_wakeups==notification_wakes+1); /* Repeated link-up reports stay quiet. */
    uint8_t frame[1514];memset(frame,0x5a,sizeof(frame));
    assert(!network_send(&d,frame,13) && !network_send(&d,frame,1515));
    for(unsigned i=0;i<XHCI_NET_QUEUE;i++) assert(network_send(&d,frame,64));
    assert(!network_send(&d,frame,64));frame[0]=0; /* Queue owns a copy. */
    uint64_t wakes=net_wakeups;
    assert(!network_event(&d,3,n.ep[1].trb+16,1,0));
    assert(!network_event(&d,4,n.ep[1].trb,1,0));
    assert(network_event(&d,3,n.ep[1].trb,13,4096-60));
    assert(net_wakeups==wakes+1 && network_complete(&d,1));
    n.ep[1].done=false;
    for(unsigned i=0;i<300;i++) { /* Cross the link TRB repeatedly with ZLPs. */
        network_service(&d);assert(n.ep[0].pending && n.ep[0].requested==64);
        assert(n.ep[0].buffer[0]==0x5a && n.tx_zero);
        uint64_t original=n.ep[0].trb;
        assert(network_event(&d,2,original,1,0));
        network_service(&d);assert(n.ep[0].pending && !n.ep[0].requested && !n.tx_zero);
        assert(n.tx_packets==i && !network_event(&d,2,original,1,0));
        assert(network_event(&d,2,n.ep[0].trb,1,0));
        network_service(&d);assert(n.tx_packets==i+1);
        frame[0]=0x5a;assert(network_send(&d,frame,64));
    }
    n.count=0; /* Finish the in-flight frame before exercising a short frame. */
    assert(network_event(&d,2,n.ep[0].trb,1,0));network_service(&d);
    assert(n.ep[0].pending && !n.ep[0].requested);
    assert(network_event(&d,2,n.ep[0].trb,1,0));network_service(&d);
    uint64_t count=n.tx_packets;
    assert(network_send(&d,frame,65));network_service(&d);
    assert(n.ep[0].requested==65 && !n.tx_zero);
    assert(network_event(&d,2,n.ep[0].trb,1,0));network_service(&d);
    assert(n.tx_packets==count+1 && !n.ep[0].pending);
    /* Ethernet cable changes preserve USB ownership, drop stale queued TX,
     * reject new TX while down, and resume on a fresh up notification. */
    assert(network_send(&d,frame,65));
    uint8_t down[]={0xa1,0,0,0,1,0,0,0};
    memcpy(n.ep[2].buffer,down,sizeof(down));
    assert(network_event(&d,4,n.ep[2].trb,13,64-sizeof(down)));
    network_service(&d);
    assert(n.ready && !n.failed && n.link.known && !n.link.up);
    assert(!n.count && !n.ep[0].pending && n.ep[1].pending);
    assert(!network_send(&d,frame,65));
    down[2]=1;memcpy(n.ep[2].buffer,down,sizeof(down));
    assert(network_event(&d,4,n.ep[2].trb,13,64-sizeof(down)));
    network_service(&d);assert(n.link.up && n.ready);
    assert(network_send(&d,frame,65));network_service(&d);
    assert(n.ep[0].pending);
    assert(network_event(&d,2,n.ep[0].trb,1,0));network_service(&d);
    /* A cable loss with an in-flight transfer must not revoke DMA ownership. */
    assert(network_send(&d,frame,65));network_service(&d);
    uint64_t inflight=n.ep[0].trb;
    assert(network_send(&d,frame,65));
    down[2]=0;memcpy(n.ep[2].buffer,down,sizeof(down));
    assert(network_event(&d,4,n.ep[2].trb,13,64-sizeof(down)));
    network_service(&d);
    assert(n.ready && n.ep[0].pending && n.ep[0].trb==inflight && !n.count && !freed);
    test_time+=3000000;network_service(&d);
    assert(n.ready && n.tx_suspended && n.ep[0].pending && n.ep[0].trb==inflight && !freed);
    down[2]=1;memcpy(n.ep[2].buffer,down,sizeof(down));
    assert(network_event(&d,4,n.ep[2].trb,13,64-sizeof(down)));
    network_service(&d);assert(n.ready && n.link.up && !n.tx_suspended);
    assert(n.ep[0].pending && n.ep[0].trb==inflight && !freed);
    assert(network_event(&d,2,inflight,1,0));network_service(&d);
    assert(n.ready && !n.ep[0].pending && n.ep[1].pending);
    /* Malformed residue quarantines; pending receive buffers remain owned. */
    assert(network_event(&d,3,n.ep[1].trb,13,4097));network_service(&d);
    assert(n.failed && !n.ready && n.errors==1 && !freed);
    assert(!network_send(&d,frame,64));
    n.failed=false;n.ready=true;n.link.known=false;n.ep[1].done=false;
    assert(network_send(&d,frame,64));network_service(&d);
    test_time+=2000000;network_service(&d);assert(n.failed && n.errors==2 && !freed);
    n.failed=false;n.ready=true;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS)=0;
    network_service(&d);assert(n.failed && n.errors==3 && !freed);
    /* Device removal followed by exact late events cannot rearm endpoints,
     * clear quarantine, or release the retained DMA allocations. */
    struct xhci_network_endpoint retained[3];memcpy(retained,n.ep,sizeof(retained));
    for(unsigned i=0;i<3;i++) if(retained[i].pending)
        assert(network_event(&d,retained[i].hw.dci,retained[i].trb,1,0));
    network_service(&d);
    assert(n.failed && !n.ready && !freed && !network_send(&d,frame,64));
    for(unsigned i=0;i<3;i++) assert(n.ep[i].buffer==retained[i].buffer &&
        n.ep[i].hw.ring==retained[i].hw.ring && n.ep[i].hw.enqueue==retained[i].hw.enqueue);

    puts("xhci-network: PASS owned TX queue, ZLP framing, ring wrap, stale events, RX wakeup, residue errors, deadlines and disconnect quarantine");
}

static void test_device_inventory(void) {
    memset(&xhci,0,sizeof(xhci));
    struct xhci_device *d=&xhci.devices[3];
    d->present=true;d->configured=true;d->slot_id=7;d->port_id=5;d->vendor_id=0x05ac;d->product_id=0x0291;
    d->hid_keyboard=true;d->interrupt_ready=true;d->trackpad.ready=true;d->hid_reports=14;d->trackpad.reports=25;
    d->first_interface_class=3;struct srv_device_info info;
    assert(xhci_device_snapshot(0,&info)==4 && info.index==3 && info.bus_kind==SRV_DEVICE_USB);
    assert(info.vendor_id==0x05ac && info.product_id==0x0291 && info.port==5 && info.reports==39);
    assert((info.flags&(SRV_DEVICE_KEYBOARD|SRV_DEVICE_TRACKPAD))==(SRV_DEVICE_KEYBOARD|SRV_DEVICE_TRACKPAD));
    d->trackpad.ready=false;d->interrupt_ready=false;d->bulk_failed=true;
    assert(xhci_device_snapshot(3,&info)==4 && !(info.flags&(SRV_DEVICE_KEYBOARD|SRV_DEVICE_TRACKPAD)) && (info.flags&SRV_DEVICE_FAILED));
    assert(!xhci_device_snapshot(4,&info) && !xhci_device_snapshot(UINT64_MAX,&info));
}

static struct xhci_trb control_event(uint64_t pointer, unsigned cc, unsigned residue) {
    return (struct xhci_trb){.parameter_low = (uint32_t)pointer,
        .parameter_high = pointer >> 32, .status = (cc << 24) | residue,
        .control = (32u << 10) | (1u << 24) | (1u << 16) | 1};
}

static void test_control_worker_completion(void) {
    reset_test();
    struct xhci_device d = {.slot_id=1};
    strict_control.device=&d; strict_control.setup=0x9000;
    strict_control.data=0x9010; strict_control.status=0x9020;
    strict_control.length=4; strict_control.actual=4; strict_control.data_in=true;
    strict_control.short_seen=false; strict_control.done=false;
    struct xhci_trb event=control_event(0xdead,1,0);
    dispatch_transfer_event(&event);
    assert(!strict_control.done);
    event=control_event(0x9010,13,1);
    dispatch_transfer_event(&event);
    assert(!strict_control.done && strict_control.actual==3);
    event=control_event(0x9020,1,0);
    dispatch_transfer_event(&event);
    assert(strict_control.done && !d.ep0_quarantined);
    /* Completion consumed by another worker must remain visible to the owner. */
    assert(wait_control_exact(&d)==3 && !strict_control.device);
    puts("xhci-control-worker: PASS dispatched short/status completion and stale events");
}

static void test_strict_no_data(void) {
    for (unsigned fault=0;fault<6;fault++) {
        reset_test();
        struct xhci_trb ring[64]={0}, events[64]={0};
        struct xhci_device d={.slot_id=1,.ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        struct usb_setup_packet request={.request_type=0x40,.request=1,.value=1};
        events[0]=control_event(0x9010,1,0);
        if(fault==1) events[0]=control_event(0x9000,6,0);
        if(fault==2) events[0]=control_event(0x9010,6,0);
        if(fault==3) events[0]=control_event(0x9010,13,0);
        if(fault==4) events[0]=control_event(0x9010,1,1);
        if(fault==5) events[0]=(struct xhci_trb){0};
        int actual=-1;
        assert(control_transfer_internal(&d,&request,0,0,false,&actual)==!fault);
        assert(d.ep0_enqueue==2 && ((ring[0].control>>16)&3)==0);
        assert(ring[1].control&XHCI_STATUS_DIR_IN);
        assert(d.ep0_quarantined==!!fault && actual==(fault?-1:0));
        if(fault) assert(!control_transfer_internal(&d,&request,0,0,false,&actual) && d.ep0_enqueue==2);
    }
    puts("xhci-no-data: PASS exact status retirement, setup/status errors, residue, timeout and quarantine");
}

static void test_strict_control(void) {
    for (unsigned output = 0; output < 2; ++output) for (unsigned wrap = 0; wrap < 2; ++wrap) for (unsigned scenario = 0; scenario < 16; ++scenario) {
        reset_test();
        struct xhci_trb ring[64] = {0}, events[64] = {0};
        uint8_t buffer[64] = {0};
        unsigned first = wrap ? 61 : 0;
        uint64_t setup = 0x9000 + first*16, data = setup+16, status = wrap ? 0x9000 : setup+32;
        struct xhci_device d = {.slot_id = 1, .ep0_ring = ring, .ep0_ring_phys = 0x9000,
            .ep0_enqueue = first, .ep0_cycle = true, .descriptor_buffer = buffer};
        xhci.db_base = 0x1000; xhci.rt_base = 0x2000;
        xhci.event_ring = events; xhci.event_cycle = true;
        struct usb_setup_packet request = {.request_type = output ? 0x40 : 0xc0, .request = output ? 6 : 7, .length = 4};
        int expected = -1;
        switch (scenario) {
        case 0: events[0] = control_event(status, 1, 0); expected = 4; break;
        case 1: case 2: case 3: case 4:
            events[0] = control_event(data, 13, scenario);
            events[1] = control_event(status, 1, 0); expected = 4-scenario; break;
        case 5: events[0] = control_event(data, 13, 5); break;
        case 6: events[0] = control_event(setup, 6, 0); break;
        case 7: events[0] = control_event(data, 6, 0); break;
        case 8: events[0] = control_event(status, 6, 0); break;
        case 9: events[0] = control_event(data, 13, 2); break; /* Missing status. */
        case 10: break; /* No event: bounded timeout. */
        case 11: events[0] = control_event(status, 1, 1); break;
        case 12: events[0] = control_event(data, 13, 2);
            events[1] = events[0]; events[2] = control_event(status, 1, 0); break;
        case 14: events[0] = control_event(status, 13, 0); break;
        case 15: events[0] = control_event(status, 1, 0); events[0].control |= 4; break;
        case 13: /* Stale same-endpoint and unrelated slot events cannot retire us. */
            events[0] = control_event(0xdead, 1, 0);
            events[1] = control_event(status, 1, 0); events[1].control ^= 3u << 24;
            events[2] = control_event(status, 1, 0); expected = 4; break;
        }
        if (output && scenario >= 1 && scenario <= 4) expected = -1;
        int actual = 42;
        assert(control_transfer_internal(&d, &request, 0xa000, 4, !output, &actual) == (expected >= 0));
        assert(actual == expected && d.ep0_quarantined == (expected < 0));
        assert(!!(ring[first+1].control & XHCI_TRB_ISP) == !output);
        assert(!!(ring[wrap ? 0 : 2].control & XHCI_STATUS_DIR_IN) == !!output);
        assert(!(ring[first+1].control & XHCI_TRB_IOC));
        assert(ring[wrap ? 0 : 2].control & XHCI_TRB_IOC);
        assert(!freed && d.ep0_ring == ring && d.descriptor_buffer == buffer);
        if (expected < 0) {
            uint64_t enqueue = d.ep0_enqueue;
            assert(!control_transfer(&d, &request, 0xa000, 4, true));
            uint8_t wire[8] = {0xc0,7,0,0,0,0,4,0}, output[4];
            buffer[0] = 0x5a;
            assert(wifi_read_identity(&d, wire, output) == -1);
            assert(buffer[0] == 0x5a && d.ep0_enqueue == enqueue && !freed);
        }
    }
    puts("xhci-strict-control: PASS full/short/zero, stale events, ring wrap, faults and retained DMA quarantine");
}

static void test_wifi_probe(void) {
    uint8_t fixture[92];
    FILE *file = fopen("tools/fixtures/edimax-7392-a711-usb.bin", "rb");
    assert(file && fread(fixture, 1, sizeof fixture, file) == sizeof fixture); fclose(file);
    assert(mt76_probe_config(fixture+18,74));
    for (unsigned n = 0; n < 74; ++n) assert(!mt76_probe_config(fixture+18,n));
    for (unsigned n = 9; n < 74; ++n) {
        fixture[18+n] ^= 1; assert(!mt76_probe_config(fixture+18,74)); fixture[18+n] ^= 1;
    }
    for (unsigned fault = 0; fault < 11; ++fault) {
        reset_test();
        struct xhci_trb ring[64] = {0}, events[64] = {0};
        uint8_t buffer[4096] = {0}; memcpy(buffer, fixture+18, 74);
        struct xhci_device d = {.slot_id = 1, .vendor_id = 0x7392, .product_id = 0xa711,
            .device_bcd = 0x0100, .speed = 3, .ep0_max_packet = 64, .configuration_count = 1,
            .ep0_ring = ring, .ep0_ring_phys = 0x9000, .ep0_cycle = true,
            .descriptor_buffer = buffer, .descriptor_buffer_phys = (uintptr_t)buffer};
        xhci.db_base = 0x1000; xhci.rt_base = 0x2000; xhci.event_ring = events; xhci.event_cycle = true;
        events[0] = control_event(0x9020, 1, 0); events[1] = control_event(0x9050, 1, 0);
        if (fault == 9) {
            events[1] = control_event(0x9040, 13, 1);
            events[2] = control_event(0x9050, 1, 0);
        }
        if (fault == 10) events[0] = control_event(0x9010, 6, 0);
        wifi_test_device = &d; wifi_doorbells = 0; xhci_set_wifi_probe_enabled(fault != 1);
        if (fault == 2) d.vendor_id++;
        if (fault == 3) d.product_id++;
        if (fault == 4) d.device_bcd++;
        if (fault == 5) d.speed = 1;
        if (fault == 6) buffer[18+2] ^= 1;
        if (fault == 7) d.ep0_max_packet = 8;
        if (fault == 8) d.configuration_count = 2;
        assert(probe_wifi(&d,74,NULL) == (fault == 0 || fault >= 9));
        assert(wifi_doorbells == (fault == 0 || fault == 9 ? 2u : fault == 10 ? 1u : 0u));
        assert(d.ep0_quarantined == (fault == 10));
        if (fault) assert(!d.wifi_identity.asic && !d.wifi_identity.mac);
        assert(d.wifi_probe_ok == (fault == 0));
        if (!fault) {
            assert(d.wifi_identity.asic == 0x76100001 && d.wifi_identity.mac == 0x76100001);
            assert(!d.network && !d.configured);
            assert(ring[0].parameter_low == 0x000007c0 && ring[0].parameter_high == 0x00040000);
            assert(ring[3].parameter_high == 0x00041000);
        }
        wifi_test_device = NULL;
    }
    assert(!xhci_wifi_identity_ready());
    xhci.devices[0] = (struct xhci_device){.present=true,.wifi_probe_attempted=true,.wifi_probe_ok=true};
    assert(xhci_wifi_identity_ready());
    xhci.devices[0].ep0_quarantined=true; assert(!xhci_wifi_identity_ready());
    xhci.devices[0].ep0_quarantined=false;
    xhci.devices[1] = (struct xhci_device){.present=true,.wifi_probe_attempted=true};
    assert(!xhci_wifi_identity_ready());
    xhci_set_wifi_probe_enabled(false);
    puts("xhci-wifi: PASS opt-in, captured profile refusals and two read-only register requests");
}

static void test_wifi_write_guard(void) {
    for (unsigned fault=0;fault<10;++fault) {
        reset_test();
        uint8_t buffer[4096]={0}; struct xhci_trb ring[64]={0},events[64]={0};
        struct xhci_device d={.slot_id=1,.wifi_probe_ok=true,.wifi_calibration_active=true,
            .wifi_identity={0x76100002,0x76502000},.wifi_efuse_control_valid=true,.wifi_efuse_control=0x80003fc0,
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true,
            .descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,1,0);
        uint32_t address=0x24,value=0xc0103f00;
        if(fault==1) address=0x28;
        if(fault==2) value|=0x40; /* Never programming/physical mode. */
        if(fault==3) value=0xc2003f00; /* Address outside logical EEPROM. */
        if(fault==4) value|=1u<<16; /* Unaligned block. */
        if(fault==5) d.wifi_calibration_active=false;
        if(fault==6) d.wifi_efuse_control_valid=false;
        if(fault==7) d.wifi_identity.mac++;
        if(fault==8) value^=0x100; /* Cannot change timing fields. */
        if(fault==9) events[0]=control_event(0x9010,6,0);
        assert(wifi_calibration_write(&d,address,value)==(fault==0));
        assert(d.ep0_enqueue==(fault==0||fault==9?3u:0u));
        assert(d.ep0_quarantined==(fault==9));
        if(fault==0) {
            assert(ring[0].parameter_low==0x00000640 && ring[0].parameter_high==0x00040024);
            assert(buffer[0]==0 && buffer[1]==0x3f && buffer[2]==0x10 && buffer[3]==0xc0);
            assert(!wifi_calibration_write(&d,address,value) && d.ep0_enqueue==3); /* Fresh read required. */
        }
    }
    puts("xhci-wifi-write: PASS logical mode/address/timing/identity/ownership gates and error quarantine");
}

static void test_wifi_firmware_configuration(void) {
    for(unsigned failure=0;failure<4;failure++) {
        reset_test();uint8_t input[4096]={0},output[4096]={0};struct xhci_trb ring[64]={0},commands[64]={0},events[64]={0};
        struct xhci_device d={.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true,.input_context=input,.input_context_phys=(uintptr_t)input,.output_context=output};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        xhci.command_ring=commands;xhci.command_ring_phys=0xa000;xhci.command_cycle=true;
        events[0]=control_event(0x9010,1,0);
        events[1]=(struct xhci_trb){.parameter_low=failure==1?0xb000:0xa000,.status=(failure==2?6u:1u)<<24,
            .control=(XHCI_TRB_TYPE_COMMAND_COMPLETION<<10)|(1u<<24)|1};
        if(failure==3)d.wifi_identity.mac++;
        assert(configure_wifi_firmware(&d)==!failure);
        assert(d.firmware.configured==!failure && !freed);
        if(failure<3){assert(!(d.firmware.buffer_phys&16383));assert(d.firmware.buffer_phys>=d.firmware.allocation);
            assert(d.firmware.buffer_phys+16384<=d.firmware.allocation+8*4096);
            assert(context_read32(input,0,1)==(1u|(1u<<16)));
            assert(context_read32(input,17,1)==((3u<<1)|(2u<<3)|(512u<<16)));
        }
        assert(firmware_command_failed==(failure==1||failure==2));
        if(failure==3)assert(!d.ep0_enqueue && !pool_used);
    }
    puts("xhci-firmware-config: PASS dedicated EP08 context, aligned retained DMA, exact command pointer, failed command quarantine and identity gate");
}

static void test_wifi_firmware_stop(void) {
    for(unsigned fault=0;fault<9;fault++) {
        reset_test();struct xhci_trb ring[64]={0},commands[64]={0},events[64]={0};
        uint8_t output[4096]={0},buffer[4096]={0};
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.ep0_quarantined=true,
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.descriptor_buffer=buffer,.output_context=output};
        d->firmware=(struct xhci_wifi_firmware){.active=true,.configured=true,.control_timeout=true,
            .control_setup=0x9000,.control_data=0x9010,.control_status=0x9020};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;
        xhci.command_ring=commands;xhci.command_ring_phys=0xa000;xhci.command_cycle=true;
        xhci.event_ring=events;xhci.event_cycle=true;
        /* Model the output context returned by a completed Stop Endpoint. */
        context_write32(output,1,0,3);context_write32(output,1,2,0x9011);
        events[0]=control_event(0x9010,26,4);
        events[1]=(struct xhci_trb){.parameter_low=0xdead,.status=1u<<24,
            .control=(33u<<10)|(1u<<24)|1}; /* Stale successful command. */
        events[2]=(struct xhci_trb){.parameter_low=0xa000,.status=(fault==1?5u:1u)<<24,
            .control=(33u<<10)|((fault==2?2u:1u)<<24)|1};
        if(fault==3)events[2]=(struct xhci_trb){0};
        if(fault==4)d->firmware.control_timeout=false;
        if(fault==5)d->firmware.active=false;
        if(fault==6)d->ep0_quarantined=false;
        if(fault==7)firmware_command_failed=true;
        if(fault==8)strict_control.device=d;
        wifi_fw_stop_timeout(d);
        bool attempted=fault<4,ok=fault==0;
        assert(d->firmware.stop_attempted==attempted && d->firmware.stop_ok==ok);
        assert(xhci.command_enqueue==(attempted?1u:0u));
        assert(firmware_command_failed==((fault>=1 && fault<=3)||fault==7));
        if(attempted) {
            assert(commands[0].control==((15u<<10)|(1u<<16)|(1u<<24)|1));
            assert(!commands[0].parameter_low && !commands[0].parameter_high && !commands[0].status);
            assert(d->firmware.stop_event_cc==26 && d->firmware.stop_event_pointer==0x9010);
            assert(d->firmware.stop_event_residue==4 && d->ep0_quarantined);
        }
        assert(d->firmware.stop_state==(ok?3u:0u) && d->firmware.stop_dequeue==(ok?0x9011u:0u));
        wifi_fw_stop_timeout(d);assert(xhci.command_enqueue==(attempted?1u:0u));
        assert(!d->ep0_enqueue && !freed && d->ep0_ring==ring && d->descriptor_buffer==buffer);
        strict_control.device=0;
    }
    puts("xhci-firmware-stop: PASS exact stop command, stale/wrong-slot/error/timeout, refusal, retained DMA and no restart");
}

static void test_wifi_firmware_control_guards(void) {
    for(unsigned fault=0;fault<7;fault++) {
        reset_test();struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.configured=true,.active=true,
            .preparation={.mac_startup=fault!=2,.attempted=fault!=3},.reset_seen=fault==4,.mac_startup_written=fault==5};
        d.ep0_max_packet=64;
        wifi_mac_startup=fault!=1;
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==6?6:1,0);
        assert(wifi_fw_write(&d,0x1004,0x2c)==!fault);
        if(!fault)assert(d.firmware.control_idt && (ring[1].control & XHCI_TRB_IDT) && ring[1].parameter_low==0x2c && !ring[1].parameter_high);
        assert(d.ep0_enqueue==(fault==0||fault==6?3u:0u));
        if(!fault)assert(d.firmware.mac_startup_written && !wifi_fw_write(&d,0x1004,0x2c));
        assert(!freed);
    }

    for(unsigned fault=0;fault<7;fault++) {
        reset_test();struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.configured=true,.active=true,
            .wlan_valid=fault!=1,.wlan_before=fault==2?0xffffffffu:fault==3?0x5a120004:0x5a120000,.wlan_written=fault==4};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==6?6:1,0);
        assert(wifi_fw_write(&d,0x80,fault==5?0x5b120003:0x5a120003)==!fault);
        assert(d.ep0_enqueue==(fault==0||fault==6?3u:0u));
        if(!fault) {
            assert(ring[0].parameter_high==0x00040080 && buffer[0]==3 && buffer[3]==0x5a);
            assert(!wifi_fw_write(&d,0x80,0x5a120003) && d.ep0_enqueue==3);
        }
        assert(!freed);
    }

    for(unsigned fault=0;fault<5;fault++) {
        reset_test();struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.configured=true,.active=true};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==4?6:1,0);
        if(fault==3)d.firmware.active=false;
        assert(wifi_fw_write(&d,fault==2?0x1008:0x1004,fault==1?0x2c:0x20)==!fault);
        assert(d.ep0_enqueue==(fault==0||fault==4?3u:0u));
        assert(d.firmware.failed==(fault==4));
        if(!fault)assert(buffer[0]==0x20 && ring[0].parameter_high==0x00041004);
    }
    for(unsigned fault=0;fault<8;fault++) {
        reset_test();test_time=0;test_time_step=fault==7?0:1000;complete_control=fault==6;complete_at=250000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t output[4096]={0};
        struct xhci_device d={.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true,.output_context=output};
        context_write32(output,1,0,1);context_write32(output,1,2,0x9031);
        d.firmware=(struct xhci_wifi_firmware){.configured=true,.active=true};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(fault==1?0x9000:fault>=4?0x9990:0x9010,
            fault==1||fault==2||fault>=4?6:1,fault==3?1:0);
        if(fault==5)events[1]=control_event(0x9010,1,0);
        bool ok=fault==0||fault==5||fault==6;
        assert(wifi_fw_reset(&d)==ok);
        assert(!wifi_fw_reset(&d) && d.ep0_enqueue==2 && d.firmware.control_count==1);
        assert(ring[0].parameter_low==0x00010140 && ring[0].parameter_high==0);
        assert(d.firmware.control_request==1 && d.firmware.control_value==1);
        assert(d.firmware.control_length==0 && d.firmware.control_index==0);
        assert(d.firmware.control_ok==ok && d.firmware.control_actual==(ok?0:-1));
        assert(d.firmware.control_timeout==(fault==4||fault==7));
        assert(d.firmware.control_cc==(fault==4||fault==7?0u:fault==1||fault==2?6u:1u));
        assert(d.firmware.control_stage==(fault==4||fault==7?0u:fault==1?1u:3u));
        assert(d.firmware.control_residue==(fault==3?1u:0u));
        assert(d.ep0_quarantined==!ok && !freed);
        assert(d.firmware.control_ep_state==1 && d.firmware.control_dequeue==0x9031);
        assert(context_read32(output,1,2)==0x9031);
        if(fault==4)assert(d.firmware.control_elapsed_us>=300000);
        if(fault==6)assert(d.firmware.control_elapsed_us>=249000 && d.firmware.control_elapsed_us<300000);
        if(fault==7)assert(d.firmware.control_elapsed_us==0);
        test_time_step=1000;complete_control=false;
    }
    puts("xhci-firmware-control: PASS disabled-MAC-only write, register/ownership refusals, I/O quarantine and one-shot reset");
}

static void test_wifi_firmware_transport(void) {
    for(unsigned fault=0;fault<6;fault++) {
        reset_test();
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t scratch[32]={0},dma[32]={0},image[104]={67,0,0,0,5};
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.active=true,.configured=true,.phase=2,.scratch=scratch,.buffer=dma,
            .buffer_phys=0x10000,.image=image,.image_size=sizeof image,.ep={.ring=ring,.ring_phys=0x9000,.cycle=true,.dci=16}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9000,1,0);events[0].control=(32u<<10)|(1u<<24)|(16u<<16)|1;
        if(fault==1)events[0].status=13u<<24;
        if(fault==2)events[0].status=(1u<<24)|1;
        if(fault==3)events[0].control|=4;
        if(fault==4)events[0]=(struct xhci_trb){0};
        if(fault==5)f->active=false;
        assert(wifi_fw_bulk(d,scratch,12)==(fault?-1:12));
        assert(f->failed==(fault>0 && fault<5));assert(freed==0);
        if(fault && fault<5){uint64_t enqueue=f->ep.enqueue;assert(wifi_fw_bulk(d,scratch,12)==-1 && f->ep.enqueue==enqueue);}
        if(!fault){assert(f->phase==3 && !memcmp(dma,scratch,12));assert(ring[0].parameter_low==0x10000 && ring[0].status==12);}
    }
    for(unsigned fault=0;fault<4;fault++) {
        reset_test();struct xhci_trb ring[64]={0},events[64]={0};uint8_t image[104]={67,0,0,0,5};
        struct xhci_device d={.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true};
        d.firmware=(struct xhci_wifi_firmware){.configured=true,.active=true,.image=image,.image_size=sizeof image,
            .preparation={.prepared=true},.upload={.attempted=true}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9010,1,0);events[1]=control_event(0x9030,fault==1?6:1,0);
        if(fault==2)d.firmware.active=false;
        assert(wifi_fw_fce(&d,fault==3?0x238:0x230,64)==!fault);
        if(!fault){assert(ring[0].parameter_low==0x00404240 && ring[0].parameter_high==0x230);
            assert(ring[2].parameter_low==0x4240 && ring[2].parameter_high==0x232 && d.firmware.phase==1);}
        if(fault==1)assert(d.ep0_quarantined && d.firmware.failed && d.firmware.phase==0);
        if(fault>=2)assert(!d.ep0_enqueue);
    }
    puts("xhci-firmware: PASS dedicated bulk completion/residue/ED/timeout quarantine, ownership and exact FCE halfword requests");
}

static void test_control_publication(void) {
    for(unsigned cycle=0;cycle<2;cycle++) for(unsigned first=0;first<63;first++)
    for(unsigned kind=0;kind<3;kind++) {
        reset_test();
        struct xhci_trb ring[64]={0}, events[64]={0};
        struct xhci_device d={.slot_id=1,.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_enqueue=first,.ep0_cycle=cycle};
        xhci.db_base=0x1000; xhci.rt_base=0x2000;
        xhci.event_ring=events; xhci.event_cycle=true;
        unsigned last=(first+(kind?2:1))%63;
        events[0]=control_event(0x9000+last*16,1,0);
        struct usb_setup_packet req={.request_type=kind==2?0xc0:0x40,.request=6,.length=kind?4:0};
        int actual=-1;
        assert(control_transfer_internal(&d,&req,0xa000,req.length,kind==2,&actual));
        assert(actual==req.length);
        assert((ring[first].control&1)==cycle);
    }
}

static void test_firmware_immediate_data(void) {
    for(unsigned fault=0;fault<12;fault++) {
        uint8_t bytes[8]={0x12,0x34,0x80,0xff,0xaa,0xbb,0xcc,0xdd};
        struct xhci_device d={.descriptor_buffer=bytes,.descriptor_buffer_phys=0x12340000,.ep0_max_packet=64};
        d.firmware.active=true; d.firmware.configured=true;
        struct usb_setup_packet req={.request_type=0x40,.request=6,.length=4};
        uint64_t phys=d.descriptor_buffer_phys; unsigned length=4; bool in=false;
        if(fault==1)d.firmware.active=false;
        if(fault==2)d.firmware.configured=false;
        if(fault==3)d.descriptor_buffer=NULL;
        if(fault==4)phys++;
        if(fault==5)d.ep0_max_packet=4;
        if(fault==6)in=true;
        if(fault==7)length=64;
        if(fault==8)req.length=0;
        if(fault==9)req.request_type=0xc0;
        if(fault==10)req.request=1;
        if(fault==11)phys=d.descriptor_buffer_phys=0;
        struct xhci_trb t={.parameter_low=0x12340000,.parameter_high=1,.status=4,.control=XHCI_TRB_TYPE_DATA_STAGE<<10};
        struct xhci_trb before=t;
        assert(firmware_immediate_data(&d,&req,phys,length,in,&t)==!fault);
        if(fault)assert(!memcmp(&t,&before,sizeof(t)));
        else assert(t.parameter_low==0xff803412 && !t.parameter_high && t.status==4 && t.control==((XHCI_TRB_TYPE_DATA_STAGE<<10)|XHCI_TRB_IDT));
    }
}

static void test_wifi_recovery(void) {
    for(unsigned in=0;in<2;in++) for(unsigned fault=0;fault<17;fault++) {
        reset_test();struct xhci_trb ring[64]={0},commands[64]={0},events[64]={0};
        uint8_t output[4096]={0},buffer[4096]={1};
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
          .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true,.ep0_quarantined=true,.ep0_max_packet=64,
          .descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer,.output_context=output};
        d->firmware=(struct xhci_wifi_firmware){.active=true,.configured=true,.control_timeout=true,.reset_seen=true,
          .stop_ok=true,.stop_state=3,.stop_event_cc=26,.stop_event_residue=4,.stop_event_pointer=0x9010,
          .control_data=0x9010,.stop_dequeue=0x9011,.preparation={.prepared=in},.upload={.attempted=in},.phase=in?4:0};
        context_write32(output,1,0,3);context_write32(output,1,2,0x9011);
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.command_ring=commands;xhci.command_ring_phys=0xa000;xhci.command_cycle=true;
        xhci.event_ring=events;xhci.event_cycle=true;
        recovery_device=d;recovery_fault=fault;recovery_integrated=false;recovery_delay_ok=fault!=10;
        if(fault==5)d->firmware.stop_state=1;
        if(fault==6)d->firmware.retry_mask=in?2:1;
        if(fault==7)d->firmware.reset_seen=false,d->firmware.phase=0;
        if(fault==8)d->wifi_identity.asic++;
        if(fault==9)fail_after=pool_used+1;
        if(fault==11)d->firmware.stop_event_pointer=0xdead;
        if(fault==12)d->removed=true;
        if(fault==13)d->retiring=true;
        if(fault==14)xhci.stopping=true;
        if(fault==15)xhci.command_failed=true;
        if(fault==16)xhci.sync_users=1;
        d->control_pending=d->control_failed=true;
        struct usb_setup_packet req={.request_type=in?0xc0:0x40,.request=in?7:6,.index=in?0x730:0x800,.length=4};
        uint64_t oldbuffer=d->descriptor_buffer_phys;
        assert(wifi_fw_recover(d,&req,oldbuffer,4,in)==!fault);
        assert(d->ep0_quarantined==!!fault && !freed);
        assert(d->control_pending==!!fault && d->control_failed==!!fault);
        if(!fault) {
            assert(d->ep0_ring!=ring && d->descriptor_buffer!=buffer && d->ep0_cycle && !d->ep0_enqueue);
            assert(d->descriptor_buffer[0]==(in?0:1));
            assert(d->firmware.retired_ring[0]==0x9000 && d->firmware.retired_buffer[0]==oldbuffer);
            assert(!wifi_fw_recover(d,&req,d->descriptor_buffer_phys,4,in));
        }
        recovery_device=NULL;
    }
    for(unsigned in=0;in<2;in++) for(unsigned fault=0;fault<=11;fault+=11) {
        reset_test();struct xhci_trb ring[64]={0},commands[64]={0},events[64]={0};
        uint8_t output[4096]={0},buffer[4096]={1};struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
            .ep0_ring=ring,.ep0_ring_phys=0x9000,.ep0_cycle=true,.ep0_max_packet=64,.descriptor_buffer=buffer,
            .descriptor_buffer_phys=(uintptr_t)buffer,.output_context=output};
        d->firmware=(struct xhci_wifi_firmware){.active=true,.configured=true,.reset_seen=true,.preparation={.prepared=in},.upload={.attempted=in},.phase=in?4:0};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.command_ring=commands;xhci.command_ring_phys=0xa000;xhci.command_cycle=true;
        xhci.event_ring=events;xhci.event_cycle=true;
        recovery_device=d;recovery_fault=fault;recovery_integrated=true;recovery_calls=0;recovery_delay_ok=true;
        uint32_t value=0;
        assert((in?wifi_fw_read(d,0x730,&value):wifi_fw_write(d,0x800,1))==!fault);
        if(in && !fault)assert(value==1);
        assert(recovery_calls==2 && d->firmware.recovery_success==1 && d->firmware.control_count==2);
        assert(!xhci.sync_users && d->control_failed==!!fault && d->control_pending==!!fault);
        assert(d->ep0_quarantined==!!fault && !freed);
        recovery_device=NULL;recovery_integrated=false;
    }
    recovery_delay_ok=true;
    puts("xhci-wifi-recovery: PASS fresh DMA, exact dequeue, faults, bounded retry and stale-event exclusion");
}

static void test_wifi_radio_binding(void) {
    for(unsigned release=0;release<2;release++)for(unsigned fault=0;fault<10;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset_active=true,.radio_reset_writes=release,
            .radio_reset={.attempted=true,.reset_attempted=true,.writes=release+1,.delay_us=release?200000:0}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==8?6:1,0);
        uint32_t address=0x1004,value=release?0:3;
        if(fault==1)d.firmware.radio_reset_active=false;
        if(fault==2)d.firmware.ready=false;
        if(fault==3)value=0x0c;
        if(fault==4)address=0x1000;
        if(fault==5)d.firmware.radio_reset.writes++;
        if(fault==6)d.firmware.mcu.configured=true;
        if(fault==7)d.firmware.radio_reset.reset_attempted=false;
        if(fault==9) { d.firmware.radio_reset_writes=1;d.firmware.radio_reset.writes=2;
            d.firmware.radio_reset.delay_us=199999;value=0; }
        assert(wifi_radio_write(&d,address,value)==!fault);
        assert(!freed);
        if(!fault) {
            assert(buffer[0]==value && d.firmware.radio_reset_writes==release+1);
            assert(!wifi_radio_write(&d,address,value));
        }
        if(fault && fault!=8)assert(d.ep0_enqueue==0);
        if(fault==8)assert(d.ep0_quarantined && d.firmware.failed);
        uint32_t ignored;
        assert(!wifi_radio_read(&d,0x80,&ignored));
    }
    puts("xhci-radio-reset: PASS ordered restricted writes, ownership/phase gates and transfer-failure quarantine");
}

static void test_wifi_mcu_queue_order(void) {
    for(unsigned fault=0;fault<4;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0};
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<3;n++) {
            events[n]=control_event(n==2?0xb000:0x9000+16*n,n==2?13:1,n==2?1008:0);
            events[n].control=(32u<<10)|(1u<<24)|((n==2?11u:16u)<<16)|1;
        }
        if(fault)events[fault-1].status=6u<<24;
        int queued,sent;int got=wifi_mcu_read_identity(d,&queued,&sent);
        assert(queued==(fault==1?-1:16));
        assert(sent==(fault==1 || fault==2?-1:16));
        assert(got==(fault?-1:16));assert(!freed);
        assert(f->ep.enqueue==(fault==1?1u:2u));
        assert(f->mcu.response.enqueue==(fault==1 || fault==2?0u:1u));
        if(fault)assert(f->failed && f->mcu.failed && d->ep0_quarantined);
        if(fault==1)assert(tx[2]==0x10 && tx[4]==1 && tx[8]==1);
        else assert(tx[2]==0xa1 && tx[4]==0 && tx[5]==0x10 && tx[6]==0x41);
    }
    puts("xhci-mcu-queue: PASS ordered no-reply selection/read/response and stop on each failure");
}

static void test_wifi_mcu_write_probe(void) {
    for(unsigned fault=0;fault<10;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0};
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,
            .buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<2;n++) {
            events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1016:0);
            events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.write_attempted=true;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        int sent;int got=wifi_mcu_write_disabled(d,&sent);
        assert(got==(fault?-1:8));assert(!freed);
        if(fault>=1 && fault<=6)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            const uint8_t expected[16]={8,0,0xc2,0x50,4,0x10,0x41,0,0,0,0,0,0,0,0,0};
            assert(!memcmp(tx,expected,16));
            assert(f->ep.enqueue==1 && f->mcu.write_attempted);
            assert(wifi_mcu_write_disabled(d,&sent)==-1);
            assert(f->ep.enqueue==1);
            if(fault)assert(f->failed && f->mcu.failed && d->ep0_quarantined);
        }
    }
    puts("xhci-mcu-write: PASS fixed disabled-MAC packet, prerequisites, one attempt, stale events and failure quarantine");
}

static void test_wifi_mcu_pair_probe(void) {
    for(unsigned fault=0;fault<12;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0};
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,.write_attempted=true,.write_validated=true,
            .buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<2;n++) {
            events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1016:0);
            events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.pair_attempted=true;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        if(fault==10)f->mcu.write_validated=false;
        if(fault==11)f->mcu.write_attempted=false;
        int sent;int got=wifi_mcu_write_pair(d,&sent,false);
        assert(got==(fault?-1:8));assert(!freed);
        if((fault>=1 && fault<=6) || fault>=10)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            const uint8_t expected[24]={16,0,0xc3,0x50,4,0x10,0x41,0,0,0,0,0,4,0x10,0x41,0,0,0,0,0,0,0,0,0};
            assert(!memcmp(tx,expected,24));
            assert(f->ep.enqueue==1 && f->mcu.pair_attempted);
            assert(wifi_mcu_write_pair(d,&sent,false)==-1);
            assert(f->ep.enqueue==1);
            if(fault)assert(f->failed && f->mcu.failed && d->ep0_quarantined);
        }
    }
    puts("xhci-mcu-pair: PASS fixed two-pair disabled-MAC packet, prerequisites, one attempt, stale events and failure quarantine");
}

static void test_wifi_mcu_timing_probe(void) {
    for(unsigned fault=0;fault<13;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0};
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,.write_attempted=true,.write_validated=true,.timing_active=true,
            .buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<2;n++) {
            events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1016:0);
            events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.pair_attempted=true;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        if(fault==10)f->mcu.write_validated=false;
        if(fault==11)f->mcu.write_attempted=false;
        if(fault==12)f->mcu.timing_active=false;
        int sent;int got=wifi_mcu_write_pair(d,&sent,true);
        assert(got==(fault?-1:8));assert(!freed);
        if((fault>=1 && fault<=6) || fault>=10)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            const uint8_t expected[24]={16,0,0xc3,0x50,0,0x11,0x41,0,0x10,0x10,0xa4,0x33,4,0x11,0x41,0,9,2,0,0,0,0,0,0};
            assert(!memcmp(tx,expected,24));
            assert(f->ep.enqueue==1 && f->mcu.pair_attempted);
            assert(wifi_mcu_write_pair(d,&sent,true)==-1);
            assert(f->ep.enqueue==1);
            if(fault)assert(f->failed && f->mcu.failed && d->ep0_quarantined);
        }
    }
    puts("xhci-mcu-timing: PASS fixed distinct timing packet, prerequisites, one attempt, stale events and failure quarantine");
}

static void test_wifi_timing_reads(void) {
    for(unsigned reg=0;reg<2;reg++)for(unsigned fault=0;fault<7;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .mcu={.timing_active=true,.write_validated=true}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==6?6:1,0);
        uint32_t address=reg?0x1104:0x1100,value;
        if(fault==1)d.firmware.mcu.timing_active=false;
        if(fault==2)d.firmware.mcu.write_validated=false;
        if(fault==3)d.firmware.mcu.pending=true;
        if(fault==4)address=0x1004;
        if(fault==5)d.firmware.active=false;
        assert(wifi_mcu_timing_read(&d,address,&value)==!fault);
        assert(!freed);
        if(!fault) {
            assert(d.firmware.control_type==0xc0);
            assert(d.firmware.control_request==7);
            assert(d.firmware.control_index==address && d.firmware.control_length==4);
        }
        if(fault && fault!=6)assert(d.ep0_enqueue==0);
        if(fault==6)assert(d.ep0_quarantined && d.firmware.failed);
    }
    puts("xhci-timing-read: PASS exact offsets/read request, phase/ownership gates and transfer failure quarantine");
}

static void test_wifi_timing_exchange_refusal(void) {
    reset_test();
    struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
        .wifi_identity={0x76100002,0x76502000}};
    d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
        .radio_reset={.prepared=true},.mcu={.timing_active=true,.configured=true,
        .identity_validated=true,.write_validated=true,.write_attempted=true}};
    uint8_t packet[24]={16,0,0xc3,0x50,0,0x11,0x41,0,0x10,0x10,0xa4,0x33,
        4,0x11,0x41,0,9,2,0,0,0,0,0,0},reply[1024];
    for(unsigned i=0;i<24;i++)for(unsigned bit=0;bit<8;bit++) {
        packet[i]^=1u<<bit;
        assert(wifi_timing_exchange(&d,packet,24,reply,1024)==-1);
        assert(!d.firmware.mcu.pair_attempted);
        packet[i]^=1u<<bit;
    }
    assert(wifi_timing_exchange(&d,packet,23,reply,1024)==-1);
    assert(wifi_timing_exchange(&d,packet,24,reply,1023)==-1);
    assert(wifi_timing_exchange(&d,NULL,24,reply,1024)==-1);
    assert(wifi_timing_exchange(&d,packet,24,NULL,1024)==-1);
    assert(!d.firmware.mcu.pair_attempted && !freed);
    puts("xhci-timing-exchange: PASS exact packet enforcement and no submission on malformed input");
}

static void test_wifi_mac_binding(void) {
    for(unsigned fault=0;fault<19;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0},packet[24],reply[1024];
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,
            .write_validated=true,.mac_active=true,.timing={.complete=true,.ack_validated=true},
            .mac={.attempted=true,.batches_attempted=1},.buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<4;n++) {
            events[n]=control_event((n%2?0xb000:0x9000)+(n/2)*16,n%2?13:1,n%2?1008:0);
            events[n].control=(32u<<10)|(1u<<24)|((n%2?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.timing.complete=false;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        if(fault==10)f->mcu.write_validated=false;
        if(fault==11)f->mcu.timing.ack_validated=false;
        if(fault==12)f->mcu.mac_active=false;
        if(fault==13)f->mcu.mac.attempted=false;
        if(fault==14)f->mcu.mac.batches_attempted=2;
        if(fault==15)f->mcu.mac.batches_completed=1;
        if(fault==16)f->mcu.mac.ack_mask=1;
        if(fault==17)f->mcu.mac_submitted=2;
        if(fault==18)f->mcu.configured=false;
        assert(mt76_mcu_mac_packet(0,packet,sizeof packet)==24);
        assert(wifi_mac_exchange(d,packet,24,reply,sizeof reply)==(fault?-1:16));
        assert(!freed);
        if(fault>=7 && fault<=9)assert(f->mcu.mac_submitted==1 && f->failed && d->ep0_quarantined);
        else if(fault)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            assert(!memcmp(tx,packet,24) && f->mcu.mac_submitted==1);
            assert(wifi_mac_exchange(d,packet,24,reply,sizeof reply)==-1);
            mt76_mcu_mac_packet(1,packet,24);
            f->mcu.mac.batches_attempted=2;
            assert(wifi_mac_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.mac.ack_mask=1;
            assert(wifi_mac_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.mac.batches_completed=1;
            for(unsigned i=0;i<24;i++)for(unsigned bit=0;bit<8;bit++) {
                packet[i]^=1u<<bit;
                assert(wifi_mac_exchange(d,packet,24,reply,sizeof reply)==-1);
                packet[i]^=1u<<bit;
            }
            assert(wifi_mac_exchange(d,packet,23,reply,sizeof reply)==-1);
            assert(wifi_mac_exchange(d,packet,24,reply,1023)==-1);
            assert(wifi_mac_exchange(d,NULL,24,reply,sizeof reply)==-1);
            assert(wifi_mac_exchange(d,packet,24,NULL,sizeof reply)==-1);
            assert(f->mcu.mac_submitted==1 && f->ep.enqueue==1);
            assert(wifi_mac_exchange(d,packet,24,reply,sizeof reply)==16);
            assert(!memcmp(tx,packet,24) && f->mcu.mac_submitted==2);
            assert(wifi_mac_exchange(d,packet,24,reply,sizeof reply)==-1);
        }
    }
    puts("xhci-mac-binding: PASS prerequisites, ordered unique batches, exact packets, stale events and quarantine");
}

static void test_wifi_mac_reads(void) {
    const uint32_t addresses[]={0x1004,0x1408,0x140c,0x1400,0x1018};
    for(unsigned reg=0;reg<5;reg++)for(unsigned fault=0;fault<5;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.mcu={.configured=true,.mac_active=true,
            .identity_validated=true,.write_validated=true,.timing={.complete=true,.ack_validated=true}}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==4?6:1,0);
        uint32_t address=addresses[reg],value;
        if(fault==1)d.firmware.mcu.mac_active=false;
        if(fault==2)d.firmware.mcu.pending=true;
        if(fault==3)address=0x1100;
        assert(wifi_mac_read(&d,address,&value)==!fault);
        assert(!freed);
        if(!fault)assert(d.firmware.control_type==0xc0 && d.firmware.control_request==7 &&
            d.firmware.control_index==address && d.firmware.control_length==4);
        if(fault && fault!=4)assert(d.ep0_enqueue==0);
        if(fault==4)assert(d.ep0_quarantined && d.firmware.failed);
    }
    puts("xhci-mac-read: PASS exact read scope and failure quarantine");
}

static void test_wifi_format_binding(void) {
    for(unsigned fault=0;fault<22;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0},packet[24],reply[1024];
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,
            .write_validated=true,.format_active=true,.mac={.complete=true,.ack_mask=3,.batches_completed=2},.timing={.complete=true,.ack_validated=true},
            .format={.attempted=true,.batches_attempted=1},.buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<4;n++) {
            events[n]=control_event((n%2?0xb000:0x9000)+(n/2)*16,n%2?13:1,n%2?1008:0);
            events[n].control=(32u<<10)|(1u<<24)|((n%2?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.timing.complete=false;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        if(fault==10)f->mcu.write_validated=false;
        if(fault==11)f->mcu.timing.ack_validated=false;
        if(fault==12)f->mcu.format_active=false;
        if(fault==13)f->mcu.format.attempted=false;
        if(fault==14)f->mcu.format.batches_attempted=2;
        if(fault==15)f->mcu.format.batches_completed=1;
        if(fault==16)f->mcu.format.ack_mask=1;
        if(fault==17)f->mcu.format_submitted=2;
        if(fault==18)f->mcu.configured=false;
        if(fault==19)f->mcu.mac.complete=false;
        if(fault==20)f->mcu.mac.ack_mask=1;
        if(fault==21)f->mcu.mac.batches_completed=1;
        assert(mt76_mcu_format_packet(0,packet,sizeof packet)==24);
        assert(wifi_format_exchange(d,packet,24,reply,sizeof reply)==(fault?-1:16));
        assert(!freed);
        if(fault>=7 && fault<=9)assert(f->mcu.format_submitted==1 && f->failed && d->ep0_quarantined);
        else if(fault)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            assert(!memcmp(tx,packet,24) && f->mcu.format_submitted==1);
            assert(wifi_format_exchange(d,packet,24,reply,sizeof reply)==-1);
            mt76_mcu_format_packet(1,packet,24);
            f->mcu.format.batches_attempted=2;
            assert(wifi_format_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.format.ack_mask=1;
            assert(wifi_format_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.format.batches_completed=1;
            for(unsigned i=0;i<24;i++)for(unsigned bit=0;bit<8;bit++) {
                packet[i]^=1u<<bit;
                assert(wifi_format_exchange(d,packet,24,reply,sizeof reply)==-1);
                packet[i]^=1u<<bit;
            }
            assert(wifi_format_exchange(d,packet,23,reply,sizeof reply)==-1);
            assert(wifi_format_exchange(d,packet,24,reply,1023)==-1);
            assert(wifi_format_exchange(d,NULL,24,reply,sizeof reply)==-1);
            assert(wifi_format_exchange(d,packet,24,NULL,sizeof reply)==-1);
            assert(f->mcu.format_submitted==1 && f->ep.enqueue==1);
            assert(wifi_format_exchange(d,packet,24,reply,sizeof reply)==16);
            assert(!memcmp(tx,packet,24) && f->mcu.format_submitted==2);
            assert(wifi_format_exchange(d,packet,24,reply,sizeof reply)==-1);
        }
    }
    puts("xhci-format-binding: PASS prerequisites, ordered unique batches, exact packets, stale events and quarantine");
}

static void test_wifi_format_reads(void) {
    const uint32_t addresses[]={0x1004,0x0250,0x0260,0x1410,0x150c};
    for(unsigned reg=0;reg<5;reg++)for(unsigned fault=0;fault<5;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.mcu={.configured=true,.format_active=true,.mac={.complete=true,.ack_mask=3,.batches_completed=2},
            .identity_validated=true,.write_validated=true,.timing={.complete=true,.ack_validated=true}}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==4?6:1,0);
        uint32_t address=addresses[reg],value;
        if(fault==1)d.firmware.mcu.format_active=false;
        if(fault==2)d.firmware.mcu.pending=true;
        if(fault==3)address=0x1100;
        assert(wifi_format_read(&d,address,&value)==!fault);
        assert(!freed);
        if(!fault)assert(d.firmware.control_type==0xc0 && d.firmware.control_request==7 &&
            d.firmware.control_index==address && d.firmware.control_length==4);
        if(fault && fault!=4)assert(d.ep0_enqueue==0);
        if(fault==4)assert(d.ep0_quarantined && d.firmware.failed);
    }
    puts("xhci-format-read: PASS exact read scope and failure quarantine");
}

static void test_wifi_bbp_setup_binding(void) {
    for(unsigned fault=0;fault<26;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0},packet[24],reply[1024];
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,
            .write_validated=true,.bbp_setup_active=true,.format={.complete=true,.ack_mask=3},.bbp={.complete=true,.core=0xf000f200},.mac={.complete=true,.ack_mask=3,.batches_completed=2},.timing={.complete=true,.ack_validated=true},
            .bbp_setup={.attempted=true,.batches_attempted=1},.buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<4;n++) {
            events[n]=control_event((n%2?0xb000:0x9000)+(n/2)*16,n%2?13:1,n%2?1008:0);
            events[n].control=(32u<<10)|(1u<<24)|((n%2?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.timing.complete=false;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        if(fault==10)f->mcu.write_validated=false;
        if(fault==11)f->mcu.timing.ack_validated=false;
        if(fault==12)f->mcu.bbp_setup_active=false;
        if(fault==13)f->mcu.bbp_setup.attempted=false;
        if(fault==14)f->mcu.bbp_setup.batches_attempted=2;
        if(fault==15)f->mcu.bbp_setup.batches_completed=1;
        if(fault==16)f->mcu.bbp_setup.ack_mask=1;
        if(fault==17)f->mcu.bbp_setup_submitted=2;
        if(fault==18)f->mcu.configured=false;
        if(fault==19)f->mcu.mac.complete=false;
        if(fault==20)f->mcu.mac.ack_mask=1;
        if(fault==21)f->mcu.mac.batches_completed=1;
        if(fault==22)f->mcu.format.complete=false;
        if(fault==23)f->mcu.format.ack_mask=1;
        if(fault==24)f->mcu.bbp.complete=false;
        if(fault==25)f->mcu.bbp.core=0;
        assert(mt76_mcu_bbp_packet(0,packet,sizeof packet)==24);
        assert(wifi_bbp_setup_exchange(d,packet,24,reply,sizeof reply)==(fault?-1:16));
        assert(!freed);
        if(fault>=7 && fault<=9)assert(f->mcu.bbp_setup_submitted==1 && f->failed && d->ep0_quarantined);
        else if(fault)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            assert(!memcmp(tx,packet,24) && f->mcu.bbp_setup_submitted==1);
            assert(wifi_bbp_setup_exchange(d,packet,24,reply,sizeof reply)==-1);
            mt76_mcu_bbp_packet(1,packet,24);
            f->mcu.bbp_setup.batches_attempted=2;
            assert(wifi_bbp_setup_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.bbp_setup.ack_mask=1;
            assert(wifi_bbp_setup_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.bbp_setup.batches_completed=1;
            for(unsigned i=0;i<24;i++)for(unsigned bit=0;bit<8;bit++) {
                packet[i]^=1u<<bit;
                assert(wifi_bbp_setup_exchange(d,packet,24,reply,sizeof reply)==-1);
                packet[i]^=1u<<bit;
            }
            assert(wifi_bbp_setup_exchange(d,packet,23,reply,sizeof reply)==-1);
            assert(wifi_bbp_setup_exchange(d,packet,24,reply,1023)==-1);
            assert(wifi_bbp_setup_exchange(d,NULL,24,reply,sizeof reply)==-1);
            assert(wifi_bbp_setup_exchange(d,packet,24,NULL,sizeof reply)==-1);
            assert(f->mcu.bbp_setup_submitted==1 && f->ep.enqueue==1);
            assert(wifi_bbp_setup_exchange(d,packet,24,reply,sizeof reply)==16);
            assert(!memcmp(tx,packet,24) && f->mcu.bbp_setup_submitted==2);
            assert(wifi_bbp_setup_exchange(d,packet,24,reply,sizeof reply)==-1);
        }
    }
    puts("xhci-bbp-core-binding: PASS prerequisites, ordered unique batches, exact packets, stale events and quarantine");
}

static void test_wifi_bbp_setup_reads(void) {
    const uint32_t addresses[]={0x1004,0x2004,0x2010,0x2060,0x2080,0x2000};
    for(unsigned reg=0;reg<6;reg++)for(unsigned fault=0;fault<5;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.mcu={.configured=true,.bbp_setup_active=true,.format={.complete=true,.ack_mask=3},.bbp={.complete=true,.core=0xf000f200},.mac={.complete=true,.ack_mask=3,.batches_completed=2},
            .identity_validated=true,.write_validated=true,.timing={.complete=true,.ack_validated=true}}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==4?6:1,0);
        uint32_t address=addresses[reg],value;
        if(fault==1)d.firmware.mcu.bbp_setup_active=false;
        if(fault==2)d.firmware.mcu.pending=true;
        if(fault==3)address=0x1100;
        assert(wifi_bbp_setup_read(&d,address,&value)==!fault);
        assert(!freed);
        if(!fault)assert(d.firmware.control_type==0xc0 && d.firmware.control_request==7 &&
            d.firmware.control_index==address && d.firmware.control_length==4);
        if(fault && fault!=4)assert(d.ep0_enqueue==0);
        if(fault==4)assert(d.ep0_quarantined && d.firmware.failed);
    }
    puts("xhci-bbp-core-read: PASS exact read scope and failure quarantine");
}

static void test_wifi_bbp_front_binding(void) {
    for(unsigned fault=0;fault<29;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0},packet[24],reply[1024];
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,
            .write_validated=true,.bbp_front_active=true,.format={.complete=true,.ack_mask=3},.bbp_setup={.complete=true,.ack_mask=3,.batches_completed=2},.bbp={.complete=true,.core=0xf000f200},.mac={.complete=true,.ack_mask=3,.batches_completed=2},.timing={.complete=true,.ack_validated=true},
            .bbp_front={.attempted=true,.batches_attempted=1},.buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<4;n++) {
            events[n]=control_event((n%2?0xb000:0x9000)+(n/2)*16,n%2?13:1,n%2?1008:0);
            events[n].control=(32u<<10)|(1u<<24)|((n%2?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.timing.complete=false;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        if(fault==10)f->mcu.write_validated=false;
        if(fault==11)f->mcu.timing.ack_validated=false;
        if(fault==12)f->mcu.bbp_front_active=false;
        if(fault==13)f->mcu.bbp_front.attempted=false;
        if(fault==14)f->mcu.bbp_front.batches_attempted=2;
        if(fault==15)f->mcu.bbp_front.batches_completed=1;
        if(fault==16)f->mcu.bbp_front.ack_mask=1;
        if(fault==17)f->mcu.bbp_front_submitted=2;
        if(fault==18)f->mcu.configured=false;
        if(fault==19)f->mcu.mac.complete=false;
        if(fault==20)f->mcu.mac.ack_mask=1;
        if(fault==21)f->mcu.mac.batches_completed=1;
        if(fault==22)f->mcu.format.complete=false;
        if(fault==23)f->mcu.format.ack_mask=1;
        if(fault==24)f->mcu.bbp.complete=false;
        if(fault==25)f->mcu.bbp.core=0;
        if(fault==26)f->mcu.bbp_setup.complete=false;
        if(fault==27)f->mcu.bbp_setup.ack_mask=1;
        if(fault==28)f->mcu.bbp_setup.batches_completed=1;
        assert(mt76_mcu_bbp_front_packet(0,packet,sizeof packet)==24);
        assert(wifi_bbp_front_exchange(d,packet,24,reply,sizeof reply)==(fault?-1:16));
        assert(!freed);
        if(fault>=7 && fault<=9)assert(f->mcu.bbp_front_submitted==1 && f->failed && d->ep0_quarantined);
        else if(fault)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            assert(!memcmp(tx,packet,24) && f->mcu.bbp_front_submitted==1);
            assert(wifi_bbp_front_exchange(d,packet,24,reply,sizeof reply)==-1);
            mt76_mcu_bbp_front_packet(1,packet,24);
            f->mcu.bbp_front.batches_attempted=2;
            assert(wifi_bbp_front_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.bbp_front.ack_mask=1;
            assert(wifi_bbp_front_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.bbp_front.batches_completed=1;
            for(unsigned i=0;i<24;i++)for(unsigned bit=0;bit<8;bit++) {
                packet[i]^=1u<<bit;
                assert(wifi_bbp_front_exchange(d,packet,24,reply,sizeof reply)==-1);
                packet[i]^=1u<<bit;
            }
            assert(wifi_bbp_front_exchange(d,packet,23,reply,sizeof reply)==-1);
            assert(wifi_bbp_front_exchange(d,packet,24,reply,1023)==-1);
            assert(wifi_bbp_front_exchange(d,NULL,24,reply,sizeof reply)==-1);
            assert(wifi_bbp_front_exchange(d,packet,24,NULL,sizeof reply)==-1);
            assert(f->mcu.bbp_front_submitted==1 && f->ep.enqueue==1);
            assert(wifi_bbp_front_exchange(d,packet,24,reply,sizeof reply)==16);
            assert(!memcmp(tx,packet,24) && f->mcu.bbp_front_submitted==2);
            assert(wifi_bbp_front_exchange(d,packet,24,reply,sizeof reply)==-1);
        }
    }
    puts("xhci-bbp-front-binding: PASS prerequisites, ordered unique batches, exact packets, stale events and quarantine");
}

static void test_wifi_bbp_front_reads(void) {
    const uint32_t addresses[]={0x1004,0x20a8,0x20b0,0x212c,0x2300,0x2000};
    for(unsigned reg=0;reg<6;reg++)for(unsigned fault=0;fault<5;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.mcu={.configured=true,.bbp_front_active=true,.format={.complete=true,.ack_mask=3},.bbp_setup={.complete=true,.ack_mask=3,.batches_completed=2},.bbp={.complete=true,.core=0xf000f200},.mac={.complete=true,.ack_mask=3,.batches_completed=2},
            .identity_validated=true,.write_validated=true,.timing={.complete=true,.ack_validated=true}}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==4?6:1,0);
        uint32_t address=addresses[reg],value;
        if(fault==1)d.firmware.mcu.bbp_front_active=false;
        if(fault==2)d.firmware.mcu.pending=true;
        if(fault==3)address=0x1100;
        assert(wifi_bbp_front_read(&d,address,&value)==!fault);
        assert(!freed);
        if(!fault)assert(d.firmware.control_type==0xc0 && d.firmware.control_request==7 &&
            d.firmware.control_index==address && d.firmware.control_length==4);
        if(fault && fault!=4)assert(d.ep0_enqueue==0);
        if(fault==4)assert(d.ep0_quarantined && d.firmware.failed);
    }
    puts("xhci-bbp-front-read: PASS exact read scope and failure quarantine");
}

static void test_wifi_bbp_agc_binding(void) {
    for(unsigned fault=0;fault<32;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0},packet[24],reply[1024];
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,
            .write_validated=true,.bbp_agc_active=true,.format={.complete=true,.ack_mask=3},.bbp_front={.complete=true,.ack_mask=3,.batches_completed=2},.bbp_setup={.complete=true,.ack_mask=3,.batches_completed=2},.bbp={.complete=true,.core=0xf000f200},.mac={.complete=true,.ack_mask=3,.batches_completed=2},.timing={.complete=true,.ack_validated=true},
            .bbp_agc={.attempted=true,.batches_attempted=1},.buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<4;n++) {
            events[n]=control_event((n%2?0xb000:0x9000)+(n/2)*16,n%2?13:1,n%2?1008:0);
            events[n].control=(32u<<10)|(1u<<24)|((n%2?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.timing.complete=false;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        if(fault==10)f->mcu.write_validated=false;
        if(fault==11)f->mcu.timing.ack_validated=false;
        if(fault==12)f->mcu.bbp_agc_active=false;
        if(fault==13)f->mcu.bbp_agc.attempted=false;
        if(fault==14)f->mcu.bbp_agc.batches_attempted=2;
        if(fault==15)f->mcu.bbp_agc.batches_completed=1;
        if(fault==16)f->mcu.bbp_agc.ack_mask=1;
        if(fault==17)f->mcu.bbp_agc_submitted=2;
        if(fault==18)f->mcu.configured=false;
        if(fault==19)f->mcu.mac.complete=false;
        if(fault==20)f->mcu.mac.ack_mask=1;
        if(fault==21)f->mcu.mac.batches_completed=1;
        if(fault==22)f->mcu.format.complete=false;
        if(fault==23)f->mcu.format.ack_mask=1;
        if(fault==24)f->mcu.bbp.complete=false;
        if(fault==25)f->mcu.bbp.core=0;
        if(fault==26)f->mcu.bbp_setup.complete=false;
        if(fault==27)f->mcu.bbp_setup.ack_mask=1;
        if(fault==28)f->mcu.bbp_setup.batches_completed=1;
        if(fault==29)f->mcu.bbp_front.complete=false;
        if(fault==30)f->mcu.bbp_front.ack_mask=1;
        if(fault==31)f->mcu.bbp_front.batches_completed=1;
        assert(mt76_mcu_bbp_agc_packet(0,packet,sizeof packet)==24);
        assert(wifi_bbp_agc_exchange(d,packet,24,reply,sizeof reply)==(fault?-1:16));
        assert(!freed);
        if(fault>=7 && fault<=9)assert(f->mcu.bbp_agc_submitted==1 && f->failed && d->ep0_quarantined);
        else if(fault)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            assert(!memcmp(tx,packet,24) && f->mcu.bbp_agc_submitted==1);
            assert(wifi_bbp_agc_exchange(d,packet,24,reply,sizeof reply)==-1);
            mt76_mcu_bbp_agc_packet(1,packet,24);
            f->mcu.bbp_agc.batches_attempted=2;
            assert(wifi_bbp_agc_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.bbp_agc.ack_mask=1;
            assert(wifi_bbp_agc_exchange(d,packet,24,reply,sizeof reply)==-1);
            f->mcu.bbp_agc.batches_completed=1;
            for(unsigned i=0;i<24;i++)for(unsigned bit=0;bit<8;bit++) {
                packet[i]^=1u<<bit;
                assert(wifi_bbp_agc_exchange(d,packet,24,reply,sizeof reply)==-1);
                packet[i]^=1u<<bit;
            }
            assert(wifi_bbp_agc_exchange(d,packet,23,reply,sizeof reply)==-1);
            assert(wifi_bbp_agc_exchange(d,packet,24,reply,1023)==-1);
            assert(wifi_bbp_agc_exchange(d,NULL,24,reply,sizeof reply)==-1);
            assert(wifi_bbp_agc_exchange(d,packet,24,NULL,sizeof reply)==-1);
            assert(f->mcu.bbp_agc_submitted==1 && f->ep.enqueue==1);
            assert(wifi_bbp_agc_exchange(d,packet,24,reply,sizeof reply)==16);
            assert(!memcmp(tx,packet,24) && f->mcu.bbp_agc_submitted==2);
            assert(wifi_bbp_agc_exchange(d,packet,24,reply,sizeof reply)==-1);
        }
    }
    puts("xhci-bbp-agc-binding: PASS prerequisites, ordered unique batches, exact packets, stale events and quarantine");
}

static void test_wifi_bbp_agc_reads(void) {
    const uint32_t addresses[]={0x1004,0x2304,0x2308,0x233c,0x2358,0x2000};
    for(unsigned reg=0;reg<6;reg++)for(unsigned fault=0;fault<5;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.mcu={.configured=true,.bbp_agc_active=true,.format={.complete=true,.ack_mask=3},.bbp_front={.complete=true,.ack_mask=3,.batches_completed=2},.bbp_setup={.complete=true,.ack_mask=3,.batches_completed=2},.bbp={.complete=true,.core=0xf000f200},.mac={.complete=true,.ack_mask=3,.batches_completed=2},
            .identity_validated=true,.write_validated=true,.timing={.complete=true,.ack_validated=true}}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==4?6:1,0);
        uint32_t address=addresses[reg],value;
        if(fault==1)d.firmware.mcu.bbp_agc_active=false;
        if(fault==2)d.firmware.mcu.pending=true;
        if(fault==3)address=0x1100;
        assert(wifi_bbp_agc_read(&d,address,&value)==!fault);
        assert(!freed);
        if(!fault)assert(d.firmware.control_type==0xc0 && d.firmware.control_request==7 &&
            d.firmware.control_index==address && d.firmware.control_length==4);
        if(fault && fault!=4)assert(d.ep0_enqueue==0);
        if(fault==4)assert(d.ep0_quarantined && d.firmware.failed);
    }
    puts("xhci-bbp-agc-read: PASS exact read scope and failure quarantine");
}

static void test_wifi_bbp_batch_binding(void) {
    for(unsigned fault=0;fault<32;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0},packet[40],reply[1024];
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.buffer=tx,.buffer_phys=0x10000,
            .ep={.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,
            .write_validated=true,.bbp_batch_active=true,.format={.complete=true,.ack_mask=3},.bbp_front={.complete=true,.ack_mask=3,.batches_completed=2},.bbp_setup={.complete=true,.ack_mask=3,.batches_completed=2},.bbp={.complete=true,.core=0xf000f200},.mac={.complete=true,.ack_mask=3,.batches_completed=2},.timing={.complete=true,.ack_validated=true},
            .bbp_batch={.attempted=true,.batches_attempted=1},.buffer=rx,.buffer_phys=0x20000,
            .response={.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<4;n++) {
            events[n]=control_event((n%2?0xb000:0x9000)+(n/2)*16,n%2?13:1,n%2?1008:0);
            events[n].control=(32u<<10)|(1u<<24)|((n%2?11u:16u)<<16)|1;
        }
        if(fault==1)f->mcu.identity_validated=false;
        if(fault==2)f->radio_reset.prepared=false;
        if(fault==3)f->mcu.timing.complete=false;
        if(fault==4)f->mcu.pending=true;
        if(fault==5)f->active=false;
        if(fault==6)d->wifi_identity.mac=0;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[1].status=6u<<24;
        if(fault==9)events[1].parameter_low+=16;
        if(fault==10)f->mcu.write_validated=false;
        if(fault==11)f->mcu.timing.ack_validated=false;
        if(fault==12)f->mcu.bbp_batch_active=false;
        if(fault==13)f->mcu.bbp_batch.attempted=false;
        if(fault==14)f->mcu.bbp_batch.batches_attempted=2;
        if(fault==15)f->mcu.bbp_batch.batches_completed=1;
        if(fault==16)f->mcu.bbp_batch.ack_mask=1;
        if(fault==17)f->mcu.bbp_batch_submitted=2;
        if(fault==18)f->mcu.configured=false;
        if(fault==19)f->mcu.mac.complete=false;
        if(fault==20)f->mcu.mac.ack_mask=1;
        if(fault==21)f->mcu.mac.batches_completed=1;
        if(fault==22)f->mcu.format.complete=false;
        if(fault==23)f->mcu.format.ack_mask=1;
        if(fault==24)f->mcu.bbp.complete=false;
        if(fault==25)f->mcu.bbp.core=0;
        if(fault==26)f->mcu.bbp_setup.complete=false;
        if(fault==27)f->mcu.bbp_setup.ack_mask=1;
        if(fault==28)f->mcu.bbp_setup.batches_completed=1;
        if(fault==29)f->mcu.bbp_front.complete=false;
        if(fault==30)f->mcu.bbp_front.ack_mask=1;
        if(fault==31)f->mcu.bbp_front.batches_completed=1;
        assert(mt76_mcu_bbp_batch_packet(0,packet,sizeof packet)==40);
        if(!fault) {
            for(unsigned i=0;i<40;i++)for(unsigned bit=0;bit<8;bit++) {
                packet[i]^=1u<<bit;
                assert(wifi_bbp_batch_exchange(d,packet,40,reply,sizeof reply)==-1);
                packet[i]^=1u<<bit;
            }
            assert(wifi_bbp_batch_exchange(d,packet,39,reply,sizeof reply)==-1);
            assert(wifi_bbp_batch_exchange(d,packet,40,reply,1023)==-1);
            assert(wifi_bbp_batch_exchange(d,NULL,40,reply,sizeof reply)==-1);
            assert(wifi_bbp_batch_exchange(d,packet,40,NULL,sizeof reply)==-1);
            assert(f->ep.enqueue==0 && f->mcu.bbp_batch_submitted==0);
        }
        assert(wifi_bbp_batch_exchange(d,packet,40,reply,sizeof reply)==(fault?-1:16));
        assert(!freed);
        if(fault>=7 && fault<=9)assert(f->mcu.bbp_batch_submitted==1 && f->failed && d->ep0_quarantined);
        else if(fault)assert(f->ep.enqueue==0 && f->mcu.response.enqueue==0);
        else {
            assert(!memcmp(tx,packet,40) && f->mcu.bbp_batch_submitted==1);
            assert(wifi_bbp_batch_exchange(d,packet,40,reply,sizeof reply)==-1);
            f->mcu.bbp_batch.batches_attempted=2;f->mcu.bbp_batch.batches_completed=1;f->mcu.bbp_batch.ack_mask=1;
            assert(wifi_bbp_batch_exchange(d,packet,40,reply,sizeof reply)==-1);
            assert(f->ep.enqueue==1 && f->mcu.bbp_batch_submitted==1);
        }
    }
    puts("xhci-bbp-batch-binding: PASS prerequisites, ordered unique batches, exact packets, stale events and quarantine");
}

static void test_wifi_bbp_batch_reads(void) {
    const uint32_t addresses[]={0x1004,0x2304,0x2308,0x233c,0x2358,0x2000};
    for(unsigned reg=0;reg<6;reg++)for(unsigned fault=0;fault<5;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.mcu={.configured=true,.bbp_batch_active=true,.format={.complete=true,.ack_mask=3},.bbp_front={.complete=true,.ack_mask=3,.batches_completed=2},.bbp_setup={.complete=true,.ack_mask=3,.batches_completed=2},.bbp={.complete=true,.core=0xf000f200},.mac={.complete=true,.ack_mask=3,.batches_completed=2},
            .identity_validated=true,.write_validated=true,.timing={.complete=true,.ack_validated=true}}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==4?6:1,0);
        uint32_t address=addresses[reg],value;
        if(fault==1)d.firmware.mcu.bbp_batch_active=false;
        if(fault==2)d.firmware.mcu.pending=true;
        if(fault==3)address=0x1100;
        assert(wifi_bbp_batch_read(&d,address,&value)==!fault);
        assert(!freed);
        if(!fault)assert(d.firmware.control_type==0xc0 && d.firmware.control_request==7 &&
            d.firmware.control_index==address && d.firmware.control_length==4);
        if(fault && fault!=4)assert(d.ep0_enqueue==0);
        if(fault==4)assert(d.ep0_quarantined && d.firmware.failed);
    }
    puts("xhci-bbp-batch-read: PASS exact read scope and failure quarantine");
}

static void compact_fixture(struct xhci_device *d,unsigned phase) {
    *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000}};
    d->firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,.radio_reset={.prepared=true}};
    struct xhci_wifi_mcu *m=&d->firmware.mcu;
    *m=(struct xhci_wifi_mcu){.configured=true,.identity_validated=true,.write_validated=true,
        .timing={.complete=true,.ack_validated=true},.compact_mode=true,.compact_active=true,
        .compact_limit=12,.compact_next=phase,.bbp={.complete=true,.core=0xf000f200}};
    for(unsigned n=0;n<phase;n++) {m->compact[n]=(struct mt76_mcu_mac){.complete=true,.ack_mask=1,.batches_completed=1};m->compact_submitted[n]=1;}
    m->compact[phase]=(struct mt76_mcu_mac){.attempted=true,.batches_attempted=1};
}
static void test_wifi_compact_binding(void) {
    for(unsigned pair=0;pair<2;pair++) for(unsigned phase=pair?11:0;phase<12;phase++)for(unsigned fault=0;fault<(pair?35u:28u);fault++) {
        if((fault==11 || fault==12) && phase<2)continue;
        if(fault>=13 && fault<=16 && !phase)continue;
        if(fault==27 && phase<5)continue;
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
        uint8_t tx[200]={0},rx[1024]={0},packet[40],reply[1024];
        struct xhci_device *d=&xhci.devices[0];compact_fixture(d,phase);
        struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
        if(pair){m->clock_pair_mode=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;}
        if(fault==28)m->clock_mode=false;
        if(fault==29)m->clock.complete=false;
        if(fault==30)m->clock.written=false;
        if(fault==31)m->clock_submitted=false;
        if(fault==32)m->clock_active=true;
        if(fault==33)m->clock.pbf_after=0x80000;
        if(fault==34)m->bbp.pbf=0x80000;
        f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
        m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
        if(fault==1)m->identity_validated=false;
        if(fault==2)m->write_validated=false;
        if(fault==3)m->timing.complete=false;
        if(fault==4)m->timing.ack_validated=false;
        if(fault==5)f->radio_reset.prepared=false;
        if(fault==6)m->pending=true;
        if(fault==7)f->active=false;
        if(fault==8)m->compact_mode=false;
        if(fault==9)m->compact_active=false;
        if(fault==10)m->compact_next=12;
        if(fault==11)m->bbp.complete=false;
        if(fault==12)m->bbp.core=0;
        if(fault==13)m->compact[phase-1].complete=false;
        if(fault==14)m->compact[phase-1].ack_mask=0;
        if(fault==15)m->compact[phase-1].batches_completed=0;
        if(fault==16)m->compact_submitted[phase-1]=0;
        if(fault==17)m->compact[phase].attempted=false;
        if(fault==18)m->compact[phase].batches_attempted=2;
        if(fault==19)m->compact[phase].batches_completed=1;
        if(fault==20)m->compact[phase].ack_mask=1;
        if(fault==21)m->compact_submitted[phase]=1;
        if(fault==22)events[0].status=6u<<24;
        if(fault==23)events[1].status=6u<<24;
        if(fault==24)events[1].parameter_low+=16;
        if(fault==25)m->compact_limit=0;
        if(fault==26)m->compact_limit=13;
        if(fault==27)m->compact_limit=phase;
        if(!fault && phase<11)m->compact_limit=phase<5?5:phase+1; /* Preserve the accepted five-phase profile. */
        if(pair){uint32_t v;assert(!wifi_compact_read(d,0x2730,&v));assert(!wifi_compact_read(d,0x2734,&v));}
        size_t length=pair?24:40;
        assert((pair?mt76_mcu_clock_pair_packet(packet,40):mt76_mcu_compact_packet(phase,packet,40))==length);
        if(!fault){
            for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){
                packet[i]^=1u<<bit;assert(wifi_compact_exchange(d,packet,length,reply,1024)==-1);packet[i]^=1u<<bit;
            }
            assert(wifi_compact_exchange(d,packet,length-1,reply,1024)==-1);
            assert(wifi_compact_exchange(d,packet,length,reply,1023)==-1);
            assert(wifi_compact_exchange(d,NULL,length,reply,1024)==-1);
            assert(wifi_compact_exchange(d,packet,length,NULL,1024)==-1);
            assert(!f->ep.enqueue && !m->compact_submitted[phase]);
        }
        assert(wifi_compact_exchange(d,packet,length,reply,1024)==(fault?-1:16));assert(!freed);
        if(fault>=22 && fault<=24)assert(m->compact_submitted[phase]==1 && f->failed && d->ep0_quarantined);
        else if(fault)assert(!f->ep.enqueue && !m->response.enqueue);
        else {assert(!memcmp(tx,packet,length) && m->compact_submitted[phase]==1);assert(wifi_compact_exchange(d,packet,length,reply,1024)==-1);}
    }
    reset_test();struct xhci_device d;compact_fixture(&d,2);d.firmware.mcu.bbp_active=true;
    assert(wifi_bbp_owned(&d));d.firmware.mcu.compact[0].ack_mask=0;assert(!wifi_bbp_owned(&d));
    d.firmware.mcu.compact[0].ack_mask=1;d.firmware.mcu.compact_next=3;assert(!wifi_bbp_owned(&d));
    puts("xhci-compact-binding: PASS twelve phases, prerequisite/prefix/readiness guards, exact packets, no retry and quarantine");
}
static void test_wifi_compact_reads(void) {
    const uint32_t addresses[12][6]={{0x1004,0x1408,0x140c,0x1400,0x1018,0x1100},{0x1004,0x250,0x260,0x1410,0x150c,0x2000},{0x1004,0x2004,0x2010,0x2060,0x2080,0x2000},{0x1004,0x20a8,0x20b0,0x212c,0x2300,0x2000},{0x1004,0x233c,0x2358,0x2304,0x2308,0x2000},{0x1004,0x235c,0x2360,0x2364,0x2368,0x2000},{0x1004,0x2384,0x2388,0x2394,0x23a4,0x2000},{0x1004,0x23e4,0x23ec,0x23fc,0x2400,0x2000},{0x1004,0x2404,0x2504,0x2508,0x250c,0x2000},{0x1004,0x2510,0x2514,0x251c,0x2620,0x2000},{0x1004,0x2700,0x2710,0x2718,0x2720,0x2000},{0x1004,0x2724,0x2728,0x2730,0x2734,0x2000}};
    for(unsigned phase=0;phase<12;phase++)for(unsigned n=0;n<6;n++)for(unsigned fault=0;fault<4;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};struct xhci_device d;compact_fixture(&d,phase);
        d.ep0_ring=ring;d.ep0_ring_phys=0x9000;d.ep0_cycle=true;d.descriptor_buffer=buffer;d.descriptor_buffer_phys=(uintptr_t)buffer;
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==3?6:1,0);
        if(fault==1)d.firmware.mcu.pending=true;
        if(fault==2)d.firmware.mcu.compact_active=false;
        bool allowed=phase>=2 || n<5;uint32_t value;
        assert(wifi_compact_read(&d,addresses[phase][n],&value)==(!fault && allowed));assert(!freed);
        if(!allowed || fault==1 || fault==2)assert(!d.ep0_enqueue);
        else if(fault==3)assert(d.ep0_quarantined && d.firmware.failed);
        else assert(d.firmware.control_index==addresses[phase][n] && d.firmware.control_type==0xc0 && d.firmware.control_request==7 && d.firmware.control_length==4);
    }
    puts("xhci-compact-read: PASS fixed phase read scopes, ownership and failure quarantine");
}

static void test_wifi_txbe_observe(void) {
 const uint32_t addresses[]={0x1004,0x2000,0x2724,0x2728,0x2730,0x2734,0x272c};
 for(unsigned reg=0;reg<7;reg++)for(unsigned fault=0;fault<25;fault++) {
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device d;compact_fixture(&d,11);struct xhci_wifi_mcu *m=&d.firmware.mcu;
  m->compact_limit=11;m->compact_active=false;m->compact[11]=(struct mt76_mcu_mac){0};m->txbe_observe_active=true;
  d.ep0_ring=ring;d.ep0_ring_phys=0x9000;d.ep0_cycle=true;d.descriptor_buffer=buffer;d.descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==24?6:1,0);
  if(fault==1)m->txbe_observe_active=false;
  if(fault==2)m->compact_mode=false;
  if(fault==3)m->compact_active=true;
  if(fault==4)m->compact_limit=12;
  if(fault==5)m->compact_next=10;
  if(fault==6)m->compact_submitted[11]=1;
  if(fault==7)m->compact[11].attempted=true;
  if(fault==8)m->configured=false;
  if(fault==9)m->pending=true;
  if(fault==10)m->identity_validated=false;
  if(fault==11)m->write_validated=false;
  if(fault==12)m->timing.complete=false;
  if(fault==13)m->timing.ack_validated=false;
  if(fault==14)d.firmware.radio_reset.prepared=false;
  if(fault==15)m->bbp.complete=false;
  if(fault==16)m->bbp.core=0;
  if(fault==17)m->compact[10].complete=false;
  if(fault==18)m->compact[10].ack_mask=0;
  if(fault==19)m->compact[10].batches_completed=0;
  if(fault==20)m->compact_submitted[10]=0;
  if(fault==21)d.firmware.active=false;
  if(fault==22)d.wifi_identity.mac=0;
  if(fault==23)m->txbe_observation.samples=8;
  uint32_t value;
  assert(wifi_txbe_observe_read(&d,addresses[reg],&value)==(!fault && reg<6));
  assert(!freed && m->compact_submitted[11]==(fault==6));
  if(reg==6 || (fault && fault!=24))assert(!d.ep0_enqueue);
  else if(fault==24)assert(d.ep0_quarantined && d.firmware.failed);
  else assert(d.firmware.control_index==addresses[reg] && d.firmware.control_type==0xc0 && d.firmware.control_request==7 && d.firmware.control_length==4);
 }
 puts("xhci TXBE observation: PASS exact read scope, prerequisite refusal and failure quarantine");
}

static void test_wifi_txbe_first_reads(void) {
 const uint32_t addresses[]={0x1004,0x2000,0x2724,0x2728,0x2730,0x2734,0x272c};
 for(unsigned stage=0;stage<2;stage++)for(unsigned reg=0;reg<7;reg++)for(unsigned fault=0;fault<26;fault++) {
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device d;compact_fixture(&d,11);struct xhci_wifi_mcu *m=&d.firmware.mcu;
  m->compact_limit=11;m->compact_active=false;m->compact[11]=(struct mt76_mcu_mac){0};m->txbe_first_active=true;
  m->txbe_first.write_attempted=stage;m->txbe_first.ack_validated=stage;
  d.ep0_ring=ring;d.ep0_ring_phys=0x9000;d.ep0_cycle=true;d.descriptor_buffer=buffer;d.descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==24?6:1,0);
  if(fault==1)m->txbe_first_active=false;
  if(fault==2)m->compact_mode=false;
  if(fault==3)m->compact_active=true;
  if(fault==4)m->compact_limit=12;
  if(fault==5)m->compact_next=10;
  if(fault==6)m->compact_submitted[11]=1;
  if(fault==7)m->compact[11].attempted=true;
  if(fault==8)m->configured=false;
  if(fault==9)m->pending=true;
  if(fault==10)m->identity_validated=false;
  if(fault==11)m->write_validated=false;
  if(fault==12)m->timing.complete=false;
  if(fault==13)m->timing.ack_validated=false;
  if(fault==14)d.firmware.radio_reset.prepared=false;
  if(fault==15)m->bbp.complete=false;
  if(fault==16)m->bbp.core=0;
  if(fault==17)m->compact[10].complete=false;
  if(fault==18)m->compact[10].ack_mask=0;
  if(fault==19)m->compact[10].batches_completed=0;
  if(fault==20)m->compact_submitted[10]=0;
  if(fault==21)d.firmware.active=false;
  if(fault==22)d.wifi_identity.mac=0;
  if(fault==23){if(stage)m->txbe_first.after.samples=8;else m->txbe_first.before.samples=8;}
  if(fault==25){if(stage)m->txbe_first.ack_validated=false;else m->txbe_observation.attempted=true;}
  uint32_t value;
  assert(wifi_txbe_first_read(&d,addresses[reg],&value)==(!fault && reg<6));
  assert(!freed && m->compact_submitted[11]==(fault==6));
  if(reg==6 || (fault && fault!=24))assert(!d.ep0_enqueue);
  else if(fault==24)assert(d.ep0_quarantined && d.firmware.failed);
  else assert(d.firmware.control_index==addresses[reg] && d.firmware.control_type==0xc0 && d.firmware.control_request==7 && d.firmware.control_length==4);
 }
 puts("xhci TXBE first reads: PASS exact read scope, prerequisite refusal and failure quarantine");
}

static void test_wifi_txbe_first_binding(void) {
 for(unsigned second=0;second<2;second++)for(unsigned fault=0;fault<18;fault++) {
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
  uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,11);
  struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=11;m->compact[11]=(struct mt76_mcu_mac){0};m->txbe_first_active=true;m->txbe_second_mode=second;
  m->txbe_first=(struct mt76_txbe_first){.attempted=true,.write_attempted=true,.before={.attempted=true,.complete=true,.reads=64,.samples=8}};
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->txbe_first_active=false;
  if(fault==2)m->txbe_observe_active=true;
  if(fault==3)m->txbe_observation.attempted=true;
  if(fault==4)m->txbe_first.attempted=false;
  if(fault==5)m->txbe_first.write_attempted=false;
  if(fault==6)m->txbe_first.before.complete=false;
  if(fault==7)m->txbe_first.before.reads=63;
  if(fault==8)m->txbe_first.before.samples=7;
  if(fault==9)m->txbe_first.after.attempted=true;
  if(fault==10)m->txbe_first.ack_validated=true;
  if(fault==11)m->txbe_first_submitted=true;
  if(fault==12)m->compact_submitted[11]=1;
  if(fault==13)m->compact_limit=12;
  if(fault==14)m->compact[10].complete=false;
  if(fault==15)events[0].status=6u<<24;
  if(fault==16)events[1].status=6u<<24;
  if(fault==17)events[1].parameter_low+=16;
  assert((second?mt76_txbe_second_packet(packet,16):mt76_txbe_first_packet(packet,16))==16);
  if(!fault){
   for(unsigned i=0;i<16;i++)for(unsigned b=0;b<8;b++){
    packet[i]^=1u<<b;assert(wifi_txbe_first_exchange(d,packet,16,reply,1024)==-1);packet[i]^=1u<<b;
   }
   assert(wifi_txbe_first_exchange(d,packet,15,reply,1024)==-1);
   assert(wifi_txbe_first_exchange(d,packet,16,reply,1023)==-1);
   assert(wifi_txbe_first_exchange(d,NULL,16,reply,1024)==-1);
   assert(wifi_txbe_first_exchange(d,packet,16,NULL,1024)==-1);
   assert(!m->txbe_first_submitted && !f->ep.enqueue);
  }
  assert(wifi_txbe_first_exchange(d,packet,16,reply,1024)==(fault?-1:16));assert(!freed);
  if(fault>=15)assert(m->txbe_first_submitted && f->failed && d->ep0_quarantined);
  else if(fault)assert(!f->ep.enqueue && !m->response.enqueue);
  else {assert(!memcmp(tx,packet,16) && m->txbe_first_submitted);assert(wifi_txbe_first_exchange(d,packet,16,reply,1024)==-1);}
 }
 puts("xhci TXBE first binding: PASS exact packet, lifecycle prerequisites, no retry, error quarantine");
}

static void test_wifi_txbe_access_reads(void) {
 const uint32_t addresses[]={0x1004,0x2000,0x2724,0x2728,0x2730,0x2734,0x272c};
 for(unsigned stage=0;stage<2;stage++)for(unsigned reg=0;reg<7;reg++)for(unsigned fault=0;fault<28;fault++) {
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device d;compact_fixture(&d,11);struct xhci_wifi_mcu *m=&d.firmware.mcu;
  m->compact_limit=11;m->compact_active=false;m->compact[11]=(struct mt76_mcu_mac){0};m->txbe_access_active=true;
  m->txbe_access.request_attempted=stage;m->txbe_access.reply_validated=stage;
  d.ep0_ring=ring;d.ep0_ring_phys=0x9000;d.ep0_cycle=true;d.descriptor_buffer=buffer;d.descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==24?6:1,0);
  if(fault==1)m->txbe_access_active=false;
  if(fault==2)m->compact_mode=false;
  if(fault==3)m->compact_active=true;
  if(fault==4)m->compact_limit=12;
  if(fault==5)m->compact_next=10;
  if(fault==6)m->compact_submitted[11]=1;
  if(fault==7)m->compact[11].attempted=true;
  if(fault==8)m->configured=false;
  if(fault==9)m->pending=true;
  if(fault==10)m->identity_validated=false;
  if(fault==11)m->write_validated=false;
  if(fault==12)m->timing.complete=false;
  if(fault==13)m->timing.ack_validated=false;
  if(fault==14)d.firmware.radio_reset.prepared=false;
  if(fault==15)m->bbp.complete=false;
  if(fault==16)m->bbp.core=0;
  if(fault==17)m->compact[10].complete=false;
  if(fault==18)m->compact[10].ack_mask=0;
  if(fault==19)m->compact[10].batches_completed=0;
  if(fault==20)m->compact_submitted[10]=0;
  if(fault==21)d.firmware.active=false;
  if(fault==22)d.wifi_identity.mac=0;
  if(fault==23){if(stage)m->txbe_access.after.samples=8;else m->txbe_access.before.samples=8;}
  if(fault==25){if(stage)m->txbe_access.reply_validated=false;else m->txbe_observation.attempted=true;}
  if(fault==26)m->txbe_first.attempted=true;
  if(fault==27)m->txbe_first_active=true;
  uint32_t value;
  assert(wifi_txbe_access_read(&d,addresses[reg],&value)==(!fault && reg<6));
  assert(!freed && m->compact_submitted[11]==(fault==6));
  if(reg==6 || (fault && fault!=24))assert(!d.ep0_enqueue);
  else if(fault==24)assert(d.ep0_quarantined && d.firmware.failed);
  else assert(d.firmware.control_index==addresses[reg] && d.firmware.control_type==0xc0 && d.firmware.control_request==7 && d.firmware.control_length==4);
 }
 puts("xhci TXBE first reads: PASS exact read scope, prerequisite refusal and failure quarantine");
}

static void test_wifi_txbe_access_binding(void) {
 for(unsigned direct=0;direct<2;direct++)for(unsigned fault=0;fault<20;fault++) {
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};
  uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,11);
  struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=11;m->compact[11]=(struct mt76_mcu_mac){0};m->txbe_access_active=true;
  m->txbe_access=(struct mt76_txbe_access){.attempted=true,.request_attempted=true,.before={.attempted=true,.complete=true,.reads=64,.samples=8}};
  m->txbe_direct_mode=direct;m->txbe_direct_submitted=direct;m->txbe_access.control_written=direct;
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->txbe_access_active=false;
  if(fault==2)m->txbe_observe_active=true;
  if(fault==3)m->txbe_observation.attempted=true;
  if(fault==4)m->txbe_access.attempted=false;
  if(fault==5)m->txbe_access.request_attempted=false;
  if(fault==6)m->txbe_access.before.complete=false;
  if(fault==7)m->txbe_access.before.reads=63;
  if(fault==8)m->txbe_access.before.samples=7;
  if(fault==9)m->txbe_access.after.attempted=true;
  if(fault==10)m->txbe_access.reply_validated=true;
  if(fault==11)m->txbe_access_submitted=true;
  if(fault==12)m->compact_submitted[11]=1;
  if(fault==13)m->compact_limit=12;
  if(fault==14)m->compact[10].complete=false;
  if(fault==15)events[0].status=6u<<24;
  if(fault==16)events[1].status=6u<<24;
  if(fault==17)events[1].parameter_low+=16;
  if(fault==18){m->txbe_direct_mode=true;m->txbe_access.control_written=false;}
  if(fault==19){m->txbe_direct_mode=true;m->txbe_access.control_written=true;m->txbe_direct_submitted=false;}
  assert(mt76_txbe_access_packet(packet,16)==16);
  if(!fault){
   for(unsigned i=0;i<16;i++)for(unsigned b=0;b<8;b++){
    packet[i]^=1u<<b;assert(wifi_txbe_access_exchange(d,packet,16,reply,1024)==-1);packet[i]^=1u<<b;
   }
   assert(wifi_txbe_access_exchange(d,packet,15,reply,1024)==-1);
   assert(wifi_txbe_access_exchange(d,packet,16,reply,1023)==-1);
   assert(wifi_txbe_access_exchange(d,NULL,16,reply,1024)==-1);
   assert(wifi_txbe_access_exchange(d,packet,16,NULL,1024)==-1);
   assert(!m->txbe_access_submitted && !f->ep.enqueue);
  }
  assert(wifi_txbe_access_exchange(d,packet,16,reply,1024)==(fault?-1:16));assert(!freed);
  if(fault>=15 && fault<=17)assert(m->txbe_access_submitted && f->failed && d->ep0_quarantined);
  else if(fault)assert(!f->ep.enqueue && !m->response.enqueue);
  else {assert(!memcmp(tx,packet,16) && m->txbe_access_submitted);assert(wifi_txbe_access_exchange(d,packet,16,reply,1024)==-1);}
 }
 puts("xhci TXBE first binding: PASS exact packet, lifecycle prerequisites, no retry, error quarantine");
}


static void test_wifi_txbe_direct(void) {
 for(unsigned clocked=0;clocked<2;clocked++) for(unsigned fault=0;fault<(clocked?25u:19u);fault++) {
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096];memset(buffer,0xa5,sizeof buffer);
  struct xhci_device d;compact_fixture(&d,11);struct xhci_wifi_mcu *m=&d.firmware.mcu;
  m->compact_limit=11;m->compact_active=false;m->compact[11]=(struct mt76_mcu_mac){0};m->txbe_access_active=true;m->txbe_direct_mode=true;
  m->txbe_access=(struct mt76_txbe_access){.attempted=true,.control_attempted=true,.before={.complete=true,.reads=64,.samples=8}};
  d.ep0_ring=ring;d.ep0_ring_phys=0x9000;d.ep0_cycle=true;d.descriptor_buffer=buffer;d.descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==18?6:1,0);
  if(clocked){m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;}
  if(fault==19)m->clock.complete=false;
  if(fault==20)m->clock.written=false;
  if(fault==21)m->clock_submitted=false;
  if(fault==22)m->clock_active=true;
  if(fault==23)m->clock.pbf_after=0x80000;
  if(fault==24)m->bbp.pbf=0x80000;
  if(fault==1)m->txbe_direct_mode=false;
  if(fault==2)m->txbe_direct_submitted=true;
  if(fault==3)m->txbe_access.attempted=false;
  if(fault==4)m->txbe_access.control_attempted=false;
  if(fault==5)m->txbe_access.control_written=true;
  if(fault==6)m->txbe_access.before.complete=false;
  if(fault==7)m->txbe_access.before.reads=63;
  if(fault==8)m->txbe_access.before.samples=7;
  if(fault==9)m->txbe_access.request_attempted=true;
  if(fault==10)m->txbe_access.after.attempted=true;
  if(fault==11)m->txbe_access_submitted=true;
  if(fault==12)m->txbe_access.before.values[7][2]=1;
  if(fault==13)m->txbe_access_active=false;
  if(fault==14)m->txbe_first.attempted=true;
  if(fault==15)m->compact_submitted[11]=1;
  if(fault==16)m->pending=true;
  if(fault==17)m->compact[10].complete=false;
  assert(wifi_txbe_direct_write(&d)==(!fault));
  if(!fault){assert(m->txbe_direct_submitted && !buffer[0] && !buffer[1] && !buffer[2] && !buffer[3]);assert(d.firmware.control_index==0x2728 && d.firmware.control_type==0x40 && d.firmware.control_request==6 && d.firmware.control_length==4);assert(!wifi_txbe_direct_write(&d));}
  else if(fault==18)assert(d.ep0_quarantined && d.firmware.failed && m->txbe_direct_submitted);
  else assert(!d.ep0_enqueue);
 }
 puts("xhci TXBE direct: PASS fixed zero payload, exclusive ownership, no retry, control error quarantine");
}

static void test_wifi_full_table(void){
 for(unsigned fault=0;fault<12;fault++){
  reset_test();
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);
  struct xhci_wifi_firmware *f=&d->firmware;
  struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=m->table_active=m->clock_mode=true;
  m->bbp.pbf=0x80c00;
  f->home_resident=true;
  m->clock=(struct mt76_clock_probe){.attempted=true,.complete=true,.reads=6,.pbf_before=0x80c00,.pbf_after=0x80c00};
  if(fault==1)f->home_resident=false;
  if(fault==2)m->clock.reads--;
  if(fault==3)m->clock.write_attempted=true;
  if(fault==4)m->clock_submitted=true;
  if(fault==5)m->clock.written=true;
  if(fault==6)m->clock.pbf_before=0x80000;
  if(fault==7)m->clock.mac_after=4;
  if(fault==8)m->clock.status_before=2;
  if(fault==9)f->reset_seen=true;
  if(fault==10)f->upload.attempted=true;
  if(fault==11)f->chunk=1;
  assert(wifi_table_owned(d)==!fault);
 }
 puts("xhci resident clock: PASS only a verified Air handoff can skip the table clock write");
 for(unsigned chunk=0;chunk<3;chunk++)for(unsigned fault=0;fault<27;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->table=(struct mt76_bbp_table){.attempted=true,.reads=62,.chunks_attempted=chunk+1,.chunks_completed=chunk};m->table_submitted=chunk;
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->table_mode=false;
  if(fault==2)m->table_active=false;
  if(fault==3)m->clock.complete=false;
  if(fault==4)m->clock.written=false;
  if(fault==5)m->clock_submitted=false;
  if(fault==6)m->clock.pbf_after=0x80000;
  if(fault==7)m->bbp.pbf=0x80000;
  if(fault==8)m->compact_limit=11;
  if(fault==9)m->compact_next=3;
  if(fault==10)m->compact[1].complete=false;
  if(fault==11)m->pending=true;
  if(fault==12)m->timing.ack_validated=false;
  if(fault==13)m->table.reads=61;
  if(fault==14)m->table.chunks_attempted++;
  if(fault==15)m->table.chunks_completed++;
  if(fault==16)m->table.ack_validated=true;
  if(fault==17)m->table.complete=true;
  if(fault==18)m->table.attempted=false;
  if(fault==19)m->clock_active=true;
  if(fault==20)m->compact[2].attempted=true;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22){if(chunk<2)continue;events[1].status=6u<<24;}
  if(fault==25)m->mac_raw_mode=true;
  if(fault==26)m->mac_route_mode=true;
  if(fault==23)m->mac_snapshot_mode=true;
  if(fault==24){m->mac_snapshot_mode=true;m->mac_snapshot.complete=true;m->mac_snapshot_active=true;}
  size_t length=mt76_bbp_table_packet(chunk,packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_table_read(d,0x1000,&value));
   assert(!wifi_mac_snapshot_owned(d));m->mac_snapshot_mode=true;m->mac_snapshot_active=true;m->table.attempted=false;
   if(!chunk){assert(wifi_mac_snapshot_owned(d));assert(!wifi_mac_snapshot_read(d,0x1000,&value));assert(!wifi_mac_snapshot_read(d,0x2728,&value));}
   else assert(!wifi_mac_snapshot_owned(d));
   m->mac_snapshot_active=false;m->mac_snapshot.complete=true;m->table.attempted=true;

   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_table_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_table_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_table_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:chunk<2?0:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->table_submitted==chunk+1);assert(m->response.enqueue==(chunk==2?1u:0u));assert(wifi_table_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->table_submitted==chunk+1 && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci full BBP: PASS exact fixed chunks, no response for first chunks, ownership, no retry and quarantine");
}

static void test_wifi_bbp_after_mac(void){
 for(unsigned chunk=0;chunk<3;chunk++)for(unsigned fault=0;fault<69;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;
  m->table=(struct mt76_bbp_table){.attempted=true,.reads=62,.chunks_attempted=chunk+1,.chunks_completed=chunk};m->table_submitted=chunk;
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->table_mode=false;
  if(fault==2)m->table_active=false;
  if(fault==3)m->clock.complete=false;
  if(fault==4)m->clock.written=false;
  if(fault==5)m->clock_submitted=false;
  if(fault==6)m->clock.pbf_after=0x80000;
  if(fault==7)m->bbp.pbf=0x80000;
  if(fault==8)m->compact_limit=11;
  if(fault==9)m->compact_next=3;
  if(fault==10)m->compact[1].complete=false;
  if(fault==11)m->pending=true;
  if(fault==12)m->timing.ack_validated=false;
  if(fault==13)m->table.reads=61;
  if(fault==14)m->table.chunks_attempted++;
  if(fault==15)m->table.chunks_completed++;
  if(fault==16)m->table.ack_validated=true;
  if(fault==17)m->table.complete=true;
  if(fault==18)m->table.attempted=false;
  if(fault==19)m->clock_active=true;
  if(fault==20)m->compact[2].attempted=true;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22){if(chunk<2)continue;events[1].status=6u<<24;}
  if(fault==25)m->mac_raw_mode=true;
  if(fault==26)m->bbp_after_mac_mode=false;
  if(fault==23)m->mac_snapshot_mode=true;
  if(fault==24){m->mac_snapshot_mode=true;m->mac_snapshot.complete=true;m->mac_snapshot_active=true;}
  if(fault==27)m->mac_route_mode=false;
  if(fault==28)m->mac_route.complete=false;
  if(fault==29)m->mac_route_submitted=false;
  if(fault==30)m->mac_route_active=true;
  if(fault==31)m->mac_policy_mode=false;
  if(fault==32)m->mac_policy.complete=false;
  if(fault==33)m->mac_policy_submitted=false;
  if(fault==34)m->mac_policy_active=true;
  if(fault==35)m->mac_protect_mode=false;
  if(fault==36)m->mac_protect.complete=false;
  if(fault==37)m->mac_protect_submitted=false;
  if(fault==38)m->mac_protect_active=true;
  if(fault==39)m->mac_contention_mode=false;
  if(fault==40)m->mac_contention.complete=false;
  if(fault==41)m->mac_contention_submitted=false;
  if(fault==42)m->mac_contention_active=true;
  if(fault==43)m->mac_txsw_mode=false;
  if(fault==44)m->mac_txsw.complete=false;
  if(fault==45)m->mac_txsw_submitted=false;
  if(fault==46)m->mac_txsw_active=true;
  if(fault==47)m->mac_beacon_mode=false;
  if(fault==48)m->mac_beacon.complete=false;
  if(fault==49)m->mac_beacon_submitted=false;
  if(fault==50)m->mac_beacon_active=true;
  if(fault==51)m->mac_vht_mode=false;
  if(fault==52)m->mac_vht.complete=false;
  if(fault==53)m->mac_vht_submitted=false;
  if(fault==54)m->mac_vht_active=true;
  if(fault==55)m->mac_buffer_mode=false;
  if(fault==56)m->mac_buffer.complete=false;
  if(fault==57)m->mac_buffer_submitted=false;
  if(fault==58)m->mac_buffer_active=true;
  if(fault==59)m->mac_fce_mode=false;
  if(fault==60)m->mac_fce.complete=false;
  if(fault==61)m->mac_fce_submitted=false;
  if(fault==62)m->mac_fce_active=true;
  if(fault==63)m->mac_ampdu_mode=false;
  if(fault==64)m->mac_ampdu.complete=false;
  if(fault==65)m->mac_ampdu_submitted=false;
  if(fault==66)m->mac_ampdu_active=true;
  if(fault==67)m->mac_policy_validate=false;
  if(fault==68)m->mac_fce_validate=false;
  size_t length=mt76_bbp_table_packet(chunk,packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_table_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_table_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_table_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  if(fault && fault!=13 && fault!=14 && fault!=15 && fault!=16 && fault!=17 && fault!=18 && fault!=21 && fault!=22 && fault!=26)assert(!wifi_table_capture_owned(d));
  assert(wifi_table_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:chunk<2?0:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->table_submitted==chunk+1);assert(m->response.enqueue==(chunk==2?1u:0u));assert(wifi_table_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->table_submitted==chunk+1 && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci BBP after MAC: PASS exact fixed chunks, no response for first chunks, ownership, no retry and quarantine");
}

static void test_wifi_bbp_switch(void){
 for(unsigned i=0;i<20;i++)for(unsigned fault=0;fault<25;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;
  m->bbp_switch_mode=true;m->bbp_switch_active=true;m->bbp_switch_submitted=i;
  m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.reads=26+2*i,.writes_attempted=i+1,.writes_completed=i};m->bbp_switch.write_core[i]=0xf000f200;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==24?6:1,0);
  if(fault==1)m->bbp_switch_mode=false;
  if(fault==2)m->bbp_switch_active=false;
  if(fault==3)m->bbp_after_mac_mode=false;
  if(fault==4)m->table.complete=false;
  if(fault==5)m->table.ack_validated=false;
  if(fault==6)m->table.reads--;
  if(fault==7)m->table.chunks_attempted--;
  if(fault==8)m->table.chunks_completed--;
  if(fault==9)m->table_submitted--;
  if(fault==10)m->bbp_switch.attempted=false;
  if(fault==11)m->bbp_switch.complete=true;
  if(fault==12)m->bbp_switch.reads--;
  if(fault==13)m->bbp_switch.writes_attempted++;
  if(fault==14)m->bbp_switch.writes_completed++;
  if(fault==15)m->bbp_switch_submitted++;
  if(fault==16)m->bbp_switch.write_mac[i]=1;
  if(fault==17)m->bbp_switch.write_core[i]=0;
  if(fault==18)m->pending=true;
  if(fault==19)m->mac_ampdu.complete=false;
  if(fault==20)m->mac_policy_validate=false;
  if(fault==21)m->mac_fce_validate=false;
  if(fault==22)m->table_active=false;
  if(fault==23)m->table.attempted=false;
  uint32_t a=mt76_bbp_switch_address(i),v=mt76_bbp_switch_value(i);
  if(!fault){
   for(unsigned bit=0;bit<32;bit++){assert(!wifi_bbp_switch_write(d,i,a^(1u<<bit),v));assert(!wifi_bbp_switch_write(d,i,a,v^(1u<<bit)));}
   assert(!wifi_bbp_switch_write(d,20,a,v));uint32_t value;assert(!wifi_bbp_switch_read(d,0x2cbc,&value));
  }
  assert(wifi_bbp_switch_write(d,i,a,v)==(!fault));
  if(!fault){assert(m->bbp_switch_submitted==i+1);for(unsigned n=0;n<4;n++)assert(buffer[n]==(uint8_t)(v>>(8*n)));assert(d->firmware.control_index==a && d->firmware.control_request==6 && d->firmware.control_type==0x40 && d->firmware.control_length==4);assert(!wifi_bbp_switch_write(d,i,a,v));}
  else if(fault==24)assert(d->ep0_quarantined && d->firmware.failed && m->bbp_switch_submitted==i+1);
  else assert(!d->ep0_enqueue);
 }
 puts("xhci BBP switch: PASS fixed payload/order, ownership, table prerequisites, no retry and error quarantine");
}

static void test_wifi_dcoc(void){
 for(unsigned fault=0;fault<28;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[80]={0},rx[1024]={0},packet[80],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;

  m->bbp_switch_mode=true;m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.complete=true,.reads=88,.writes_attempted=20,.writes_completed=20};m->bbp_switch_submitted=20;
  for(unsigned i=0;i<20;i++)m->bbp_switch.after[i]=mt76_bbp_switch_value(i);
  m->dcoc_mode=true;m->dcoc_active=true;m->dcoc=(struct mt76_dcoc){.attempted=true,.command_attempted=true,.reads=13,.core={0xf000f200,0xf000f200}};
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->dcoc_mode=false;
  if(fault==2)m->dcoc_active=false;
  if(fault==3)m->bbp_switch_active=true;
  if(fault==4)m->bbp_switch.complete=false;
  if(fault==5)m->bbp_switch.reads--;
  if(fault==6)m->bbp_switch.writes_attempted--;
  if(fault==7)m->bbp_switch.writes_completed--;
  if(fault==8)m->bbp_switch_submitted--;
  if(fault==9)m->bbp_switch.mismatches=1;
  if(fault==10)m->bbp_switch.after[19]^=1;
  if(fault==11)m->bbp_switch.attempted=false;
  if(fault==12)m->table.complete=false;
  if(fault==13)m->mac_ampdu.complete=false;
  if(fault==14)m->pending=true;
  if(fault==15)m->dcoc_submitted=true;
  if(fault==16)m->dcoc.attempted=false;
  if(fault==17)m->dcoc.command_attempted=false;
  if(fault==18)m->dcoc.complete=true;
  if(fault==19)m->dcoc.ack_validated=true;
  if(fault==20)m->dcoc.reads--;
  if(fault==21)m->dcoc.mac[0]=1;
  if(fault==22)m->dcoc.mac[1]=1;
  if(fault==23)m->dcoc.core[0]=0;
  if(fault==24)m->dcoc.core[1]=0;
  if(fault==25)events[0].status=6u<<24;
  if(fault==26)events[1].status=6u<<24;
  if(fault==27)m->bbp_switch_mode=false;
  assert(mt76_dcoc_packet(packet,80)==80);
  if(!fault){
   for(unsigned i=0;i<80;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_dcoc_exchange(d,packet,80,reply,1024)==-1);packet[i]^=1u<<bit;}
   assert(wifi_dcoc_exchange(d,packet,79,reply,1024)==-1);uint32_t v;assert(!wifi_dcoc_read(d,0x2800,&v));
  }
  assert(wifi_dcoc_exchange(d,packet,80,reply,1024)==(fault?-1:16));
  if(!fault){assert(m->dcoc_submitted && !memcmp(tx,packet,80));assert(wifi_dcoc_exchange(d,packet,80,reply,1024)==-1);}
  else if(fault==25 || fault==26)assert(m->dcoc_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci DCOC: PASS exact packet, switch prerequisites, ownership, guards, no retry and quarantine");
}

static void test_wifi_skey(void){
 for(unsigned op=0;op<576;op++)for(unsigned fault=0;fault<14;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0},data[32]={0};
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;

  m->bbp_switch_mode=true;m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.complete=true,.reads=88,.writes_attempted=20,.writes_completed=20};m->bbp_switch_submitted=20;
  for(unsigned i=0;i<20;i++)m->bbp_switch.after[i]=mt76_bbp_switch_value(i);
  m->dcoc_mode=true;m->dcoc_active=true;m->dcoc=(struct mt76_dcoc){.attempted=true,.command_attempted=true,.reads=13,.core={0xf000f200,0xf000f200}};

  m->dcoc.complete=true;m->dcoc.ack_validated=true;m->dcoc.reads=26;m->dcoc_submitted=true;
  for(unsigned i=0;i<9;i++)m->dcoc.after[i]=mt76_dcoc_value(i);
  m->skey_mode=true;m->skey_active=true;m->skey_submitted=op;m->skey=(struct mt76_skey){.attempted=true,.operations=op,.slots=op/9};
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==13?6:1,0);
  if(fault==1)m->skey_mode=false;
  if(fault==2)m->skey_active=false;
  if(fault==3)m->dcoc.complete=false;
  if(fault==4)m->dcoc.ack_validated=false;
  if(fault==5)m->dcoc_submitted=false;
  if(fault==6)m->dcoc.reads--;
  if(fault==7)m->dcoc.mismatches=1;
  if(fault==8)m->dcoc.after[8]^=1;
  if(fault==9)m->skey_submitted++;
  if(fault==10)m->skey.complete=true;
  if(fault==11)m->pending=true;
  if(fault==12)m->bbp_switch.complete=false;
  bool w;uint32_t a;unsigned n;assert(mt76_skey_request(op,&w,&a,&n));
  if(!fault){assert(!wifi_skey_transfer(d,op,w,a+1,data,n));assert(!wifi_skey_transfer(d,op,w,a,data,n-1));}
  assert(wifi_skey_transfer(d,op,w,a,data,n)==(!fault));
  if(!fault){assert(m->skey_submitted==op+1 && d->firmware.control_count==1);assert(d->firmware.control_index==a && d->firmware.control_request==(w?6:7) && d->firmware.control_length==n);assert(!wifi_skey_transfer(d,op,w,a,data,n));}
  else if(fault==13)assert(d->ep0_quarantined && d->firmware.failed && m->skey_submitted==op+1 && d->firmware.control_count==1);
  else assert(!d->ep0_enqueue);
 }
 puts("xhci shared-key reset: PASS fixed operations, completed DCOC prerequisite, single-attempt controls and quarantine");
}

static void test_wifi_wcid(void){
 for(unsigned op=0;op<1792;op++)for(unsigned fault=0;fault<24;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0},data[32]={0};
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;

  m->bbp_switch_mode=true;m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.complete=true,.reads=88,.writes_attempted=20,.writes_completed=20};m->bbp_switch_submitted=20;
  for(unsigned i=0;i<20;i++)m->bbp_switch.after[i]=mt76_bbp_switch_value(i);
  m->dcoc_mode=true;m->dcoc_active=true;m->dcoc=(struct mt76_dcoc){.attempted=true,.command_attempted=true,.reads=13,.core={0xf000f200,0xf000f200}};

  m->dcoc.complete=true;m->dcoc.ack_validated=true;m->dcoc.reads=26;m->dcoc_submitted=true;
  for(unsigned i=0;i<9;i++)m->dcoc.after[i]=mt76_dcoc_value(i);
  m->skey_mode=true;m->skey_active=true;m->skey_submitted=576;
  m->skey=(struct mt76_skey){.attempted=true,.complete=true,.operations=576,.reads=448,.writes=128,.slots=64,.mode_verified=64,.key_zero=64};
  m->wcid_mode=true;m->wcid_active=true;m->wcid_submitted=op;m->wcid=(struct mt76_wcid){.attempted=true,.operations=op,.slots=op<1024?op/8:128+(op-1024)/6};
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==13?6:1,0);
  if(fault==1)m->wcid_mode=false;
  if(fault==2)m->wcid_active=false;
  if(fault==3)m->dcoc.complete=false;
  if(fault==4)m->dcoc.ack_validated=false;
  if(fault==5)m->dcoc_submitted=false;
  if(fault==6)m->dcoc.reads--;
  if(fault==7)m->dcoc.mismatches=1;
  if(fault==8)m->dcoc.after[8]^=1;
  if(fault==9)m->wcid_submitted++;
  if(fault==10)m->wcid.complete=true;
  if(fault==11)m->pending=true;
  if(fault==12)m->bbp_switch.complete=false;
  if(fault==14)m->skey_mode=false;
  if(fault==15)m->skey_active=false;
  if(fault==16)m->skey.attempted=false;
  if(fault==17)m->skey.complete=false;
  if(fault==18)m->skey.operations--;
  if(fault==19)m->skey_submitted--;
  if(fault==20)m->skey.reads--;
  if(fault==21)m->skey.writes--;
  if(fault==22)m->skey.mode_verified--;
  if(fault==23)m->skey.key_zero--;
  bool w;uint32_t a;unsigned n;assert(mt76_wcid_request(op,&w,&a,&n));
  if(!fault){assert(!wifi_wcid_transfer(d,op,w,a+1,data,n));assert(!wifi_wcid_transfer(d,op,w,a,data,n-1));}
  assert(wifi_wcid_transfer(d,op,w,a,data,n)==(!fault));
  if(!fault){assert(m->wcid_submitted==op+1 && d->firmware.control_count==1);assert(d->firmware.control_index==a && d->firmware.control_request==(w?6:7) && d->firmware.control_length==n);assert(!wifi_wcid_transfer(d,op,w,a,data,n));}
  else if(fault==13)assert(d->ep0_quarantined && d->firmware.failed && m->wcid_submitted==op+1 && d->firmware.control_count==1);
  else assert(!d->ep0_enqueue);
 }
 puts("xhci WCID reset: PASS fixed operations, completed shared-key prerequisite, single-attempt controls and quarantine");
}

static void test_wifi_mac_tail(void){
 for(unsigned op=0;op<26;op++)for(unsigned fault=0;fault<18;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;

  m->bbp_switch_mode=true;m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.complete=true,.reads=88,.writes_attempted=20,.writes_completed=20};m->bbp_switch_submitted=20;
  for(unsigned i=0;i<20;i++)m->bbp_switch.after[i]=mt76_bbp_switch_value(i);
  m->dcoc_mode=true;m->dcoc_active=true;m->dcoc=(struct mt76_dcoc){.attempted=true,.command_attempted=true,.reads=13,.core={0xf000f200,0xf000f200}};

  m->dcoc.complete=true;m->dcoc.ack_validated=true;m->dcoc.reads=26;m->dcoc_submitted=true;
  for(unsigned i=0;i<9;i++)m->dcoc.after[i]=mt76_dcoc_value(i);
  m->skey_mode=true;m->skey_active=true;m->skey_submitted=576;
  m->skey=(struct mt76_skey){.attempted=true,.complete=true,.operations=576,.reads=448,.writes=128,.slots=64,.mode_verified=64,.key_zero=64};
  m->wcid_mode=true;m->wcid_active=true;m->wcid_submitted=1792;
  m->wcid=(struct mt76_wcid){.attempted=true,.complete=true,.operations=1792,.reads=1408,.writes=384,.slots=256,.attributes_zero=256,.addresses_zero=128};
  m->mac_tail_mode=true;m->mac_tail_active=true;m->mac_tail_submitted=op;m->mac_tail=(struct mt76_mac_tail){.attempted=true,.reads=op};
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==17?6:1,0);
  if(fault==1)m->mac_tail_mode=false;
  if(fault==2)m->mac_tail_active=false;
  if(fault==3)m->wcid.complete=false;
  if(fault==4)m->wcid.attempted=false;
  if(fault==5)m->wcid_submitted--;
  if(fault==6)m->wcid.operations--;
  if(fault==7)m->wcid.reads--;
  if(fault==8)m->wcid.writes--;
  if(fault==9)m->wcid.slots--;
  if(fault==10)m->wcid.attributes_zero--;
  if(fault==11)m->wcid.addresses_zero--;
  if(fault==12)m->mac_tail_submitted++;
  if(fault==13)m->mac_tail.complete=true;
  if(fault==14)m->mac_tail.attempted=false;
  if(fault==15)m->pending=true;
  if(fault==16)m->skey.complete=false;
  uint32_t address=mt76_mac_tail_request(op),value=0;
  if(!fault){assert(!wifi_mac_tail_read(d,address+1,&value));assert(!wifi_mac_tail_read(d,address,0));}
  assert(wifi_mac_tail_read(d,address,&value)==(!fault));
  if(!fault){assert(m->mac_tail_submitted==op+1 && d->firmware.control_count==1);assert(d->firmware.control_index==address && d->firmware.control_request==7 && d->firmware.control_length==4);assert(!wifi_mac_tail_read(d,address,&value));}
  else if(fault==17)assert(d->ep0_quarantined && d->firmware.failed && m->mac_tail_submitted==op+1 && d->firmware.control_count==1);
  else assert(!d->ep0_enqueue);
 }
 puts("xhci MAC tail: PASS read-only exact order, completed WCID prerequisites, one attempt and error quarantine");
}

static void mac_board_fixture(struct xhci_device *d){
 const unsigned header=0,write=0;
  compact_fixture(d,2);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;

  m->bbp_switch_mode=true;m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.complete=true,.reads=88,.writes_attempted=20,.writes_completed=20};m->bbp_switch_submitted=20;
  for(unsigned i=0;i<20;i++)m->bbp_switch.after[i]=mt76_bbp_switch_value(i);
  m->dcoc_mode=true;m->dcoc_active=true;m->dcoc=(struct mt76_dcoc){.attempted=true,.command_attempted=true,.reads=13,.core={0xf000f200,0xf000f200}};

  m->dcoc.complete=true;m->dcoc.ack_validated=true;m->dcoc.reads=26;m->dcoc_submitted=true;
  for(unsigned i=0;i<9;i++)m->dcoc.after[i]=mt76_dcoc_value(i);
  m->skey_mode=true;m->skey_active=true;m->skey_submitted=576;
  m->skey=(struct mt76_skey){.attempted=true,.complete=true,.operations=576,.reads=448,.writes=128,.slots=64,.mode_verified=64,.key_zero=64};
  m->wcid_mode=true;m->wcid_active=true;m->wcid_submitted=1792;
  m->wcid=(struct mt76_wcid){.attempted=true,.complete=true,.operations=1792,.reads=1408,.writes=384,.slots=256,.attributes_zero=256,.addresses_zero=128};
  m->mac_tail_mode=true;m->mac_tail_active=true;m->mac_tail_submitted=26;m->mac_tail=(struct mt76_mac_tail){.attempted=true,.complete=true,.reads=26};
  const unsigned idx[4]={7,8,10,19};for(unsigned i=0;i<4;i++)m->mac_tail.values[idx[i]]=mt76_mac_fixed_initial(i);

  m->mac_fixed_mode=m->mac_fixed_active=true;m->mac_fixed_submitted=32;
  m->mac_fixed=(struct mt76_mac_fixed){.attempted=true,.complete=true,.operations=32,.reads=28,.writes=4,.verified=4};
  for(unsigned i=0;i<4;i++){m->mac_fixed.before[i]=mt76_mac_fixed_initial(i);m->mac_fixed.after[i]=mt76_mac_fixed_value(i);}
  for(unsigned i=0;i<8;i++)m->mac_fixed.core[i]=0xf000f200;
  m->efuse_map_mode=m->efuse_map_active=true;m->efuse_map.attempted=true;

  m->efuse_map=(struct mt76_efuse_map){.attempted=true,.complete=true,.valid=true,.reads=24,.writes=2,.polls=2,.blocks=2};
  m->efuse_map_gate=(struct mt76_efuse_map_gate){.phase=15,.block=2,.submitted=26,.polls=2};
  m->mac_address_mode=true;m->mac_address_validate_mode=1;m->mac_header_active=header;m->mac_address_active=!header;
  m->mac_header=(struct mt76_mac_header_result){.attempted=true,.complete=!header,.valid=!header,.reads=12,.writes=1,.polls=1,.blocks=1};
  m->mac_header_gate=(struct mt76_efuse_map_gate){.phase=header?(write?4:0):15,.block=header?0:1,.submitted=header?0:13,.polls=header?0:1,.control=0x81e0a540};
  const uint8_t private_header[16]={0x10,0x76,1,2,2,0x11,0x22,0x33,0x44,0x55};memcpy(m->mac_header_private,private_header,16);

  m->mac_header_active=m->mac_address_active=false;memset(m->mac_header_private,0,16);
  m->mac_address=(struct mt76_mac_address_result){.attempted=true,.complete=true,.operations=160,.reads=140,.writes=20,.verified=20};
  m->mac_address_gate=(struct mt76_mac_address_gate){.captured_readback=true,.operations=160,.submitted=160};
  for(unsigned i=0;i<40;i++)m->mac_address_gate.core[i]=0xf000f200;
  const unsigned indexes[4]={4,5,20,21};for(unsigned i=0;i<4;i++)m->mac_tail.values[indexes[i]]=mt76_mac_board_initial(i);
  m->mac_board_mode=m->mac_board_active=true;
}
static void test_wifi_mac_board(void){
 const unsigned indexes[4]={4,5,20,21};
 for(unsigned target=0;target<4;target++)for(unsigned write=0;write<2;write++)for(unsigned fault=0;fault<34;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];mac_board_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  unsigned op=8*target+(write?4:0);uint32_t address=write?mt76_mac_board_address(target):0x1004;
  m->mac_board=(struct mt76_mac_board){.attempted=true,.operations=op};m->mac_board_submitted=op;
  m->mac_board.before[target]=mt76_mac_board_initial(target);m->mac_board.core[target*2]=0xf000f200;
  uint8_t data[4]={0};if(write)for(unsigned j=0;j<4;j++)data[j]=(uint8_t)(mt76_mac_board_value(target)>>(8*j));
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==31?6:1,0);
  if(fault==1)m->mac_board_mode=false;
  if(fault==2)m->mac_board_active=false;
  if(fault==3)m->mac_address_validate_mode=false;
  if(fault==4)m->mac_address.complete=false;
  if(fault==5)m->mac_address.operations--;
  if(fault==6)m->mac_address.reads--;
  if(fault==7)m->mac_address.writes--;
  if(fault==8)m->mac_address.verified--;
  if(fault==9)m->mac_address_gate.captured_readback=false;
  if(fault==10)m->mac_address_gate.operations--;
  if(fault==11)m->mac_address_gate.submitted--;
  if(fault==12)m->mac_address_gate.pending=true;
  if(fault==13)m->mac_address_gate.failed=true;
  if(fault==14)m->mac_header.complete=false;
  if(fault==15)m->mac_header.valid=false;
  if(fault==16)m->mac_header.blocks=0;
  if(fault==17)m->mac_header.writes=0;
  if(fault==18)m->mac_header_gate.phase=0;
  if(fault==19)m->mac_header_gate.failed=true;
  if(fault==20)m->mac_header_gate.pending=true;
  if(fault==21)m->mac_address_gate.mac[target]=1;
  if(fault==22)m->mac_address_gate.core[target]=0;
  if(fault==23)m->mac_address_gate.dma[target]=1;
  if(fault==24)m->mac_header_private[4]=1;
  if(fault==25)m->mac_tail.values[indexes[target]]^=1;
  if(fault==26)address++;
  if(fault==27){if(write)data[0]^=1;else address++;}
  if(fault==28)m->mac_board.attempted=false;
  if(fault==29)m->mac_board.operations++;
  if(fault==30)m->mac_board_submitted++;
  if(fault==32)m->efuse_map.complete=false;
  if(fault==33)m->mac_fixed_active=false;
  bool ok=wifi_mac_board_transfer(d,op,write,address,data,4);assert(ok==(!fault));
  if(!fault){assert(d->firmware.control_count==1 && m->mac_board_submitted==op+1);for(unsigned i=0;i<4;i++)assert(!buffer[i]);assert(!wifi_mac_board_transfer(d,op,write,address,data,4));}
  else if(fault==31)assert(d->ep0_quarantined && d->firmware.failed && d->firmware.control_count==1 && m->mac_board_submitted==op+1);
  else assert(!d->ep0_enqueue && !d->firmware.control_count);
 }
 puts("xhci board: PASS completed exact private MAC/header/map prerequisites, fixed targets/values/order, no replay, no USB on refusal, error quarantine");
}


static void antenna_ready_fixture(struct xhci_device *d){
 mac_board_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->mac_board=(struct mt76_mac_board){.attempted=true,.complete=true,.operations=32,.reads=28,.writes=4,.verified=4};m->mac_board_submitted=32;
 for(unsigned i=0;i<4;i++){m->mac_board.before[i]=mt76_mac_board_initial(i);m->mac_board.after[i]=mt76_mac_board_value(i);}
 for(unsigned i=0;i<8;i++)m->mac_board.core[i]=0xf000f200;
 m->ant_init_mode=m->ant_snapshot_mode=m->ant_snapshot_active=true;
 m->ant_snapshot=(struct mt76_ant_snapshot){.attempted=true,.complete=true,.reads=11,.core={0xf000f200,0xf000f200}};m->ant_snapshot_submitted=11;
 for(unsigned i=0;i<5;i++)m->ant_snapshot.values[i]=mt76_ant_init_initial(i);
}
static void rf_probe_fixture(struct xhci_device *d) {
 antenna_ready_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->ant_fields=(struct mt76_ant_fields){.attempted=true,.complete=true,.valid=true,.reads=24,.writes=2,.polls=2,.blocks=2,.antenna=0x17ff,.cfg1=0xffef,.nic0=0xfd11,.nic1=0x1004};
 m->ant_fields_gate=(struct mt76_efuse_map_gate){.phase=15,.block=2,.submitted=26,.polls=2};for(unsigned i=0;i<4;i++)m->ant_fields_gate.core[i]=0xf000f200;
 m->ant_init_active=m->rf_probe_mode=m->rf_probe_active=true;
 m->ant_init=(struct mt76_ant_init){.attempted=true,.complete=true,.operations=40,.reads=35,.writes=5,.verified=5};m->ant_init_submitted=40;
 for(unsigned i=0;i<5;i++){m->ant_init.before[i]=mt76_ant_init_initial(i);m->ant_init.after[i]=mt76_ant_init_value(i);}
 for(unsigned i=0;i<10;i++)m->ant_init.core[i]=0xf000f200;
 m->rf_probe=(struct mt76_rf_probe){.attempted=true,.request_attempted=true,.reads=3,.core={0xf000f200,0}};m->rf_probe_reads=3;
}
static void test_wifi_rf_probe(void) {
 for(unsigned fault=0;fault<29;fault++) {
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];rf_probe_fixture(d);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->rf_probe_mode=false;
  if(fault==2)m->rf_probe_active=false;
  if(fault==3)m->ant_init.complete=false;
  if(fault==4)m->ant_init.attempted=false;
  if(fault==5)m->ant_init.operations--;
  if(fault==6)m->ant_init.reads--;
  if(fault==7)m->ant_init.writes--;
  if(fault==8)m->ant_init.verified--;
  if(fault==9)m->ant_init_submitted--;
  if(fault==10)m->ant_fields.valid=false;
  if(fault==11)m->ant_init.before[4]^=1;
  if(fault==12)m->ant_init.after[4]^=1;
  if(fault==13)m->ant_init.mac[9]=1;
  if(fault==14)m->ant_init.core[9]=0;
  if(fault==15)m->ant_init.dma[4]=1;
  if(fault==16)m->rf_probe_submitted=true;
  if(fault==17)m->rf_probe.reads--;
  if(fault==18)m->rf_probe_reads--;
  if(fault==19)m->rf_probe.request_attempted=false;
  if(fault==20)m->rf_probe.reply_valid=true;
  if(fault==21)m->rf_probe.complete=true;
  if(fault==22)m->rf_probe.attempted=false;
  if(fault==23)m->rf_probe.mac[0]=1;
  if(fault==24)m->rf_probe.core[0]=0;
  if(fault==25)m->rf_probe.dma[0]=1;
  if(fault==26)m->pending=true;
  if(fault==27)events[0].status=6u<<24;
  if(fault==28)events[1].status=6u<<24;
  assert(mt76_rf_probe_packet(packet,sizeof packet)==16);
  if(!fault) {
   for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_probe_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}
   assert(wifi_rf_probe_exchange(d,packet,15,reply,1024)==-1);
   assert(wifi_rf_probe_exchange(d,packet,16,reply,1023)==-1);
  }
  int received=wifi_rf_probe_exchange(d,packet,16,reply,1024);assert(received==(fault?-1:16));
  if(!fault){assert(m->rf_probe_submitted && !memcmp(tx,packet,16));assert(wifi_rf_probe_exchange(d,packet,16,reply,1024)==-1);}
  else if(fault>=27)assert(m->rf_probe_submitted && m->failed && d->firmware.failed && !freed);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 for(unsigned n=0;n<6;n++)for(unsigned fault=0;fault<6;fault++) {
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_probe_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->rf_probe.reads=n+1;m->rf_probe_reads=n;m->rf_probe.request_attempted=m->rf_probe.reply_valid=m->rf_probe_submitted=n>=3;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==5?6:1,0);
  uint32_t a=mt76_rf_probe_read_address(n),v;
  if(fault==1)a++;
  if(fault==2)m->rf_probe_reads++;
  if(fault==3)m->rf_probe_submitted=!m->rf_probe_submitted;
  if(fault==4)m->rf_probe.complete=true;
  assert(wifi_rf_probe_read(d,a,&v)==!fault);
  if(!fault){assert(m->rf_probe_reads==n+1 && d->firmware.control_type==0xc0 && d->firmware.control_request==7);assert(!wifi_rf_probe_read(d,a,&v));}
  else if(fault==5)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue);
 }
 puts("xhci RF probe: PASS antenna ownership, fixed read-only payload/order, no retry/USB on refusal and failure quarantine");
}
static void rf_central_fixture(struct xhci_device *d,unsigned op){
 rf_probe_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_central_mode=m->rf_central_active=true;m->rf_central_submitted=op;
 m->rf_probe=(struct mt76_rf_probe){.attempted=true,.request_attempted=true,.reply_valid=true,.complete=true,.reads=6,.received=16,.core={0xf000f200,0xf000f200},.words={0x4a080008,0x80000016,0,0x4a080008}};
 m->rf_probe_reads=6;m->rf_probe_submitted=true;
 unsigned i=op/8,step=op%8;
 struct mt76_rf_central *s=&m->rf_central;
 *s=(struct mt76_rf_central){.attempted=true,.operations=op,.reads=i*6+(step<3?step:3)+(step>5?step-5:0),.exchanges=i*2+(step>3)+(step>4),.acks=i+(step>3),.verified=i+(step>4),.received=16};
 for(unsigned j=0;j<44;j++){s->values[j]=mt76_rf_central_value(j);s->guards[2*j][1]=s->guards[2*j+1][1]=0xf000f200;}
 if(step>=4){uint32_t h=0x4a000008|(mt76_rf_central_sequence(i,step==4)<<16);s->words[0]=s->words[3]=h;s->words[1]=mt76_rf_central_address(i);s->words[2]=mt76_rf_central_value(i);}
}
static void test_wifi_rf_central(void){
 for(unsigned op=0;op<352;op++)if(op%8==3 || op%8==4){
  unsigned faults=(op==3 || op==348)?35:1;
  for(unsigned fault=0;fault<faults;fault++){
   reset_test();test_time=0;test_time_step=1000;
   struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
   struct xhci_device *d=&xhci.devices[0];rf_central_fixture(d,op);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;struct mt76_rf_central *s=&m->rf_central;
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
   m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   if(fault==1)m->rf_central_mode=false;
   if(fault==2)m->rf_central_active=false;
   if(fault==3)m->rf_probe_mode=false;
   if(fault==4)m->rf_probe.complete=false;
   if(fault==5)m->rf_probe.reply_valid=false;
   if(fault==6)m->rf_probe.reads--;
   if(fault==7)m->rf_probe_reads--;
   if(fault==8)m->rf_probe_submitted=false;
   if(fault==9)m->rf_probe.value=1;
   if(fault==10)m->rf_probe.words[2]=1;
   if(fault==11)m->rf_probe.words[0]^=1;
   if(fault==12)m->rf_probe.words[1]^=1;
   if(fault==13)m->rf_probe.words[3]^=1;
   if(fault==14)m->rf_probe.received=15;
   if(fault==15)m->rf_probe.mac[1]=1;
   if(fault==16)m->rf_probe.core[1]=0;
   if(fault==17)m->rf_probe.dma[1]=1;
   if(fault==18)m->ant_init.complete=false;
   if(fault==19)s->attempted=false;
   if(fault==20)s->complete=true;
   if(fault==21)s->operations++;
   if(fault==22)s->reads++;
   if(fault==23)s->exchanges++;
   if(fault==24)s->acks++;
   if(fault==25)s->verified++;
   if(fault==26)s->guards[2*(op/8)][0]=1;
   if(fault==27)s->guards[2*(op/8)][1]=0;
   if(fault==28)s->guards[2*(op/8)][2]=1;
   if(fault==29)m->rf_central_submitted++;
   if(fault==30)m->pending=true;
   if(fault==31){if(op==348)s->values[0]^=1;else m->rf_probe.request_attempted=false;}
   if(fault==32){if(op==348)s->words[2]^=1;else m->rf_probe.attempted=false;}
   if(fault==33)events[0].status=6u<<24;
   if(fault==34)events[1].status=6u<<24;
   assert(mt76_rf_central_packet(op,packet,sizeof packet)==16);
   if(!fault){
    for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_central_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}
    assert(wifi_rf_central_exchange(d,packet,15,reply,1024)==-1);
    assert(wifi_rf_central_exchange(d,packet,16,reply,1023)==-1);
   }
   assert(wifi_rf_central_exchange(d,packet,16,reply,1024)==(fault?-1:16));
   if(!fault){assert(m->rf_central_submitted==op+1 && !memcmp(tx,packet,16));assert(wifi_rf_central_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=33)assert(m->rf_central_submitted==op+1 && m->failed && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue);
  }
 }
 for(unsigned op=0;op<352;op++)if(op%8<3 || op%8>=5)for(unsigned fault=0;fault<6;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_central_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==5?6:1,0);
  uint32_t a=mt76_rf_central_guard_address(op),v;
  if(fault==1)a++;
  if(fault==2)m->rf_central_submitted++;
  if(fault==3)m->rf_central_mode=false;
  if(fault==4)m->rf_central.complete=true;
  assert(wifi_rf_central_read(d,a,&v)==!fault);
  if(!fault){assert(m->rf_central_submitted==op+1 && d->firmware.control_type==0xc0 && d->firmware.control_request==7);assert(!wifi_rf_central_read(d,a,&v));}
  else if(fault==5)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_rf_central());
 puts("xhci RF central: PASS 88 fixed commands/264 guard admissions, prerequisite faults, all payload-bit mutations, no retry and DMA quarantine");
}

static void rf_six_fixture(struct xhci_device *d,unsigned op){
 rf_central_fixture(d,44);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_six_mode=m->rf_six_active=true;m->rf_central_submitted=45;m->rf_central_status=MT76_TIMING_STATE;
 m->rf_central.exchanges=12;m->rf_central.words[0]=m->rf_central.words[3]=0x4a050008;
 m->rf_central.words[2]=0;m->rf_central.values[5]=0;
 unsigned requests=op<4?0:(op-4)/4+1;m->rf_six_submitted=op;
 struct mt76_rf_six *s=&m->rf_six;*s=(struct mt76_rf_six){.attempted=true,.operations=op,.requests=requests,.reads=op-requests,.received=16};
 for(unsigned i=0;i<6;i++)s->guards[i][1]=0xf000f200;
 const uint8_t regs[5]={6,1,2,6,22},values[5]={0,1,17,0,0};
 for(unsigned i=0;i<5;i++){s->values[i]=values[i];s->words[i][0]=s->words[i][3]=0x4a000008|((6+i)<<16);s->words[i][1]=0x80000000|regs[i];s->words[i][2]=values[i];}
}
static void test_wifi_rf_six(void){
 for(unsigned op=0;op<53;op++){
  reset_test();struct xhci_device *d=&xhci.devices[0];rf_central_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->rf_six_mode=true;assert(wifi_rf_six_prefix_authorize(d)==(op<45));
  if(op>=45){
   uint8_t packet[16],reply[1024];uint32_t value;
   assert(!wifi_rf_central_read(d,mt76_rf_central_guard_address(op),&value));
   if(mt76_rf_central_packet(op,packet,16))assert(wifi_rf_central_exchange(d,packet,16,reply,1024)==-1);
  }
 }
 for(unsigned op=3;op<23;op+=4)for(unsigned fault=0;fault<21;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];rf_six_fixture(d,op);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;struct mt76_rf_six *s=&m->rf_six;
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->rf_six_mode=false;
  if(fault==2)m->rf_six_active=false;
  if(fault==3)m->rf_central.reads--;
  if(fault==4)m->rf_central.words[1]^=1;
  if(fault==5)m->rf_central_status=MT76_TIMING_REPLY;
  if(fault==6)m->rf_central.complete=true;
  if(fault==7)m->rf_central.guards[10][0]=1;
  if(fault==8)m->rf_central.values[0]^=1;
  if(fault==9)m->failed=true;
  if(fault==10)m->rf_central_submitted=44;
  if(fault==11)s->attempted=false;
  if(fault==12)s->complete=true;
  if(fault==13)s->operations++;
  if(fault==14)s->reads++;
  if(fault==15)s->requests++;
  if(fault==16)s->guards[0][1]=0;
  if(fault==17){if(op>3)s->words[0][0]^=1;else m->rf_central.received=15;}
  if(fault==18)m->pending=true;
  if(fault==19)events[0].status=6u<<24;
  if(fault==20)events[1].status=6u<<24;
  assert(mt76_rf_six_packet(op,packet,sizeof packet)==16);
  if(!fault){
   for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_six_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}
   assert(wifi_rf_six_exchange(d,packet,15,reply,1024)==-1 && wifi_rf_six_exchange(d,packet,16,reply,1023)==-1);
  }
  assert(wifi_rf_six_exchange(d,packet,16,reply,1024)==(fault?-1:16));
  if(!fault){assert(m->rf_six_submitted==op+1 && !memcmp(tx,packet,16));assert(wifi_rf_six_exchange(d,packet,16,reply,1024)==-1);}
  else if(fault>=19)assert(m->rf_six_submitted==op+1 && m->failed && f->failed && !freed);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 for(unsigned op=0;op<23;op++)if(mt76_rf_six_guard_address(op)!=UINT32_MAX)for(unsigned fault=0;fault<6;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_six_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==5?6:1,0);
  uint32_t a=mt76_rf_six_guard_address(op),v;
  if(fault==1)a++;
  if(fault==2)m->rf_six_submitted++;
  if(fault==3)m->rf_six_mode=false;
  if(fault==4)m->rf_six.complete=true;
  assert(wifi_rf_six_read(d,a,&v)==!fault);
  if(!fault){assert(m->rf_six_submitted==op+1 && d->firmware.control_type==0xc0 && d->firmware.control_request==7);assert(!wifi_rf_six_read(d,a,&v));}
  else if(fault==5)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_rf_six());
 puts("xhci RF six: PASS independent six-write cap, fixed read-only comparison, prefix/ownership faults, exact payload/order, no replay and quarantine");
}

static void rf_csr_fixture(struct xhci_device *d,unsigned op){
 rf_six_fixture(d,23);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_six.complete=true;m->rf_csr_mode=m->rf_csr_active=true;m->rf_csr_submitted=op;
 struct mt76_rf_csr *s=&m->rf_csr;*s=(struct mt76_rf_csr){.attempted=true,.operations=op,.index=op/9,.phase=op%9,.writes=op/9+(op%9>4)};s->reads=op-s->writes;
 for(unsigned i=0;i<5;i++){
  unsigned phase=i<s->index?9:i==s->index?s->phase:0;
  s->polls[i][0]=phase>3;s->polls[i][1]=phase>5;
  s->idle[i]=0;s->result[i]=(mt76_rf_csr_selector(i)&0x3ff00)|(i==1?1:i==2?17:0);
  s->guards[2*i][1]=s->guards[2*i+1][1]=0xf000f200;
 }
}
static void test_wifi_rf_csr(void){
 for(unsigned op=0;op<45;op++)for(unsigned fault=0;fault<25;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_csr_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==24?6:1,0);
  bool write;uint32_t address,value;assert(mt76_rf_csr_request(&m->rf_csr,&write,&address,&value));
  if(fault==1)m->rf_csr_mode=false;
  if(fault==2)m->rf_csr_active=false;
  if(fault==3)m->rf_six.complete=false;
  if(fault==4)m->rf_six_submitted--;
  if(fault==5)m->rf_central_submitted--;
  if(fault==6)m->rf_central_status=MT76_TIMING_REPLY;
  if(fault==7)m->rf_six.words[0][0]^=1;
  if(fault==8)m->rf_six.values[1]^=1;
  if(fault==9)m->rf_six.guards[5][2]=UINT32_MAX;
  if(fault==10)m->rf_six.reads--;
  if(fault==11)m->rf_six.requests--;
  if(fault==12)m->rf_six.operations--;
  if(fault==13)m->rf_six.received=15;
  if(fault==14)m->rf_csr_submitted++;
  if(fault==15)m->rf_csr.complete=true;
  if(fault==16)m->rf_csr.reads++;
  if(fault==17)address++;
  if(fault==18)write=!write;
  if(fault==19)m->failed=true;
  if(fault==20)m->pending=true;
  if(fault==21)m->rf_six_active=false;
  if(fault==22)m->rf_central.guards[10][0]=1;
  if(fault==23)m->rf_central.values[0]^=1;
  if(!fault && write){
   for(unsigned b=0;b<32;b++){uint32_t wrong=value^(1u<<b);assert(!wifi_rf_csr_transfer(d,op,write,address,&wrong));}
  }
  assert(wifi_rf_csr_transfer(d,op,write,address,&value)==!fault);
  if(!fault){assert(m->rf_csr_submitted==op+1 && d->firmware.control_request==(write?6:7) && d->firmware.control_length==4 && d->firmware.control_index==address);assert(!wifi_rf_csr_transfer(d,op,write,address,&value));}
  else if(fault==24)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_csr_submitted==op+(fault==14));
 }
 reset_test();assert(!xhci_wifi_capture_rf_csr());
 puts("xhci RF CSR: PASS fixed selector/guard admissions, full prefix and comparison prerequisites, every selector bit, replay and DMA quarantine");
}

static void rf_table_fixture(struct xhci_device *d,unsigned op){
 rf_central_fixture(d,0);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_central_mode=m->rf_central_active=false;m->rf_table_mode=m->rf_table_active=true;m->rf_table_submitted=op;
 unsigned q=op/7,step=op%7,ex=q+(step>3),acks=ex<44?ex:44;
 struct mt76_rf_table *t=&m->rf_table;*t=(struct mt76_rf_table){.attempted=true,.operations=op,.reads=q*6+(step<3?step:3)+(step>4?step-4:0),.exchanges=ex,.acks=acks,.observed=ex-acks,.received=ex?16:-1};
 for(unsigned i=0;i<176;i++){t->guards[i][1]=0xf000f200;t->guards[i][2]=0x40000050;}
 for(unsigned i=0;i<t->observed;i++){t->values[i]=mt76_rf_central_value(i)^(i==5);if(i==5)t->mismatch_mask|=1ull<<i;else t->equal++;}
 for(unsigned j=0;j<ex;j++){unsigned i=j%44;t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_rf_table_sequence(j)<<16);t->words[j][1]=mt76_rf_central_address(i);t->words[j][2]=j<44?mt76_rf_central_value(i):t->values[i];}
 assert(mt76_rf_table_admit(t,op));
}
static void rf_table_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault==1)m->rf_table_mode=false;
 if(fault==2)m->rf_table_active=false;
 if(fault==3)m->rf_probe_mode=false;
 if(fault==4)m->rf_probe.complete=false;
 if(fault==5)m->rf_probe.reply_valid=false;
 if(fault==6)m->rf_probe.reads--;
 if(fault==7)m->rf_probe_reads--;
 if(fault==8)m->rf_probe_submitted=false;
 if(fault==9)m->rf_probe.value=1;
 if(fault==10)m->rf_probe.words[2]=1;
 if(fault==11)m->rf_probe.words[0]^=1;
 if(fault==12)m->rf_probe.words[1]^=1;
 if(fault==13)m->rf_probe.words[3]^=1;
 if(fault==14)m->rf_probe.received=15;
 if(fault==15)m->rf_probe.mac[1]=1;
 if(fault==16)m->rf_probe.core[1]=0;
 if(fault==17)m->rf_probe.dma[1]=1;
 if(fault==18)m->ant_init.complete=false;
 if(fault==19)m->rf_table.attempted=false;
 if(fault==20)m->rf_table.complete=true;
 if(fault==21)m->rf_table.operations++;
 if(fault==22)m->rf_table.reads++;
 if(fault==23)m->rf_table.exchanges++;
 if(fault==24)m->rf_table.acks++;
 if(fault==25)m->rf_table.observed++;
 if(fault==26)m->rf_table.equal++;
 if(fault==27)m->rf_table.mismatch_mask^=1ull<<43;
 if(fault==28)m->rf_table_submitted++;
 if(fault==29)m->pending=true;
 if(fault==30)m->failed=true;
 if(fault==31)m->ant_init_active=false;
}
static void test_wifi_rf_table(void){
 for(unsigned op=0;op<616;op++)if(op%7==3){
  for(unsigned fault=0;fault<((op==3 || op==612)?34u:1u);fault++){
   reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
   struct xhci_device *d=&xhci.devices[0];rf_table_fixture(d,op);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   rf_table_fault(m,fault);if(fault==32)events[0].status=6u<<24;if(fault==33)events[1].status=6u<<24;
   assert(mt76_rf_table_packet(op,packet,16)==16);
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_table_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}assert(wifi_rf_table_exchange(d,packet,15,reply,1024)==-1);assert(wifi_rf_table_exchange(d,packet,16,reply,1023)==-1);}
   assert(wifi_rf_table_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_table_submitted==op+1);assert(wifi_rf_table_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=32)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue && m->rf_table_submitted==op+(fault==28));
  }
 }
 for(unsigned op=0;op<616;op++)if(op%7!=3)for(unsigned fault=0;fault<((op==0 || op==615)?34u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_table_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==33?6:1,0);
  uint32_t address=mt76_rf_table_guard_address(op),value=0;rf_table_fault(m,fault);if(fault==32)address++;
  assert(wifi_rf_table_read(d,address,&value)==!fault);
  if(!fault){assert(m->rf_table_submitted==op+1 && d->firmware.control_request==7);assert(!wifi_rf_table_read(d,address,&value));}
  else if(fault==33)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_table_submitted==op+(fault==28));
 }
 reset_test();assert(!xhci_wifi_capture_rf_table());
 puts("xhci RF table: PASS all fixed command/guard positions, packet-bit mutation, prefix faults, no replay and quarantine");
}

static void rf_bank5_fixture(struct xhci_device *d,unsigned op){
 rf_table_fixture(d,615);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_table.operations=616;m->rf_table.reads=528;m->rf_table.complete=true;m->rf_table.values[5]=0;m->rf_table.words[49][2]=0;m->rf_table_submitted=616;
 assert(mt76_rf_table_zero_profile_valid(&m->rf_table));
 m->rf_bank5_mode=m->rf_bank5_active=true;m->rf_bank5_submitted=op;
 unsigned q=op/7,step=op%7,ex=q+(step>3),acks=ex<68?ex:68;
 struct mt76_rf_table *t=&m->rf_bank5;*t=(struct mt76_rf_table){.attempted=true,.operations=op,.reads=q*6+(step<3?step:3)+(step>4?step-4:0),.exchanges=ex,.acks=acks,.observed=ex-acks,.received=ex?16:-1};
 for(unsigned i=0;i<272;i++){t->guards[i][1]=0xf000f200;t->guards[i][2]=0x40000050;}
 for(unsigned i=0;i<t->observed;i++){t->values[i]=mt76_rf_bank5_value(i)^(i==5);if(i==5)t->mismatch_mask|=1ull<<i;else t->equal++;}
 for(unsigned j=0;j<ex;j++){unsigned i=j%68;t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_rf_bank5_sequence(j)<<16);t->words[j][1]=mt76_rf_bank5_address(i);t->words[j][2]=j<68?mt76_rf_bank5_value(i):t->values[i];}
 assert(mt76_rf_bank5_admit(t,op));
}
static void rf_bank5_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault==1)m->rf_bank5_mode=false;
 if(fault==2)m->rf_bank5_active=false;
 if(fault==3)m->rf_probe_mode=false;
 if(fault==4)m->rf_probe.complete=false;
 if(fault==5)m->rf_probe.reply_valid=false;
 if(fault==6)m->rf_probe.reads--;
 if(fault==7)m->rf_probe_reads--;
 if(fault==8)m->rf_probe_submitted=false;
 if(fault==9)m->rf_probe.value=1;
 if(fault==10)m->rf_probe.words[2]=1;
 if(fault==11)m->rf_probe.words[0]^=1;
 if(fault==12)m->rf_probe.words[1]^=1;
 if(fault==13)m->rf_probe.words[3]^=1;
 if(fault==14)m->rf_probe.received=15;
 if(fault==15)m->rf_probe.mac[1]=1;
 if(fault==16)m->rf_probe.core[1]=0;
 if(fault==17)m->rf_probe.dma[1]=1;
 if(fault==18)m->ant_init.complete=false;
 if(fault==19)m->rf_bank5.attempted=false;
 if(fault==20)m->rf_bank5.complete=true;
 if(fault==21)m->rf_bank5.operations++;
 if(fault==22)m->rf_bank5.reads++;
 if(fault==23)m->rf_bank5.exchanges++;
 if(fault==24)m->rf_bank5.acks++;
 if(fault==25)m->rf_bank5.observed++;
 if(fault==26)m->rf_bank5.equal++;
 if(fault==27)m->rf_bank5.mismatch_mask^=1ull<<43;
 if(fault==28)m->rf_bank5_submitted++;
 if(fault==29)m->pending=true;
 if(fault==30)m->failed=true;
 if(fault==31)m->ant_init_active=false;
 if(fault==32)m->rf_table.complete=false;
 if(fault==33)m->rf_table_submitted--;
 if(fault==34)m->rf_table.values[5]=1;
 if(fault==35)m->rf_table.words[49][2]=1;
 if(fault==36)m->rf_table.guards[175][2]=UINT32_MAX;
 if(fault==37)m->rf_table.equal--;
 if(fault==38)m->rf_table.mismatch_mask=0;
 if(fault==39)m->rf_table.mismatch_hi=1;
 if(fault==40)m->rf_bank5.mismatch_hi^=8;
 if(fault==41)m->rf_table_active=false;
 if(fault==42)m->rf_table_mode=false;
}
static struct {
 unsigned calls,writes,fail,change;
 uint32_t values[11];
} warm_idle;
static const uint32_t warm_regs[]={0x208,0x238,0x1314,0x1318,0x131c,0x1320,0x1324,0x13d4,0x13d8,0x13dc,0x13b0};
static const uint32_t warm_original[]={0x30,0xc00000,0x3d3d3f3f,0x3d3d3c3f,0x3f3f3c3f,0x3d3d3f3f,
                                        0x3c3f,0x3c003c,0x3c3c003f,0x3c3c003c,0x2f2f0505};
static const uint32_t warm_target[]={0x40000050,0xc00020,0,0,0,0,0,0,0,0,0x2f2f1b1b};
static bool warm_transfer(struct xhci_device *d,bool write,uint32_t a,uint32_t *v){
 assert(d==&xhci.devices[0]);
 if(++warm_idle.calls==warm_idle.fail)return false;
 unsigned i=0;while(i<11 && warm_regs[i]!=a)i++;
 if(write){
  assert(i<11 && i==warm_idle.writes && *v==warm_target[i] && warm_idle.values[i]==warm_original[i]);
  warm_idle.values[i]=*v;warm_idle.writes++;
 }else{
  assert(i<11 || a==0x1004 || a==0x2000 || a==0x1200);
  *v=i<11?warm_idle.values[i]:a==0x2000?0xf000f200:0;
  if(warm_idle.calls==warm_idle.change)*v^=1;
 }
 return true;
}
static void warm_profile(struct xhci_device *d){
 struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
 f->home_resident=m->ant_init.resident=true;
 f->home=(struct mt76_home_state){.step=8,.mcu=1,.usb=0xc00000,.wpdma=0x30};
 m->rf_probe.value=m->rf_probe.words[2]=0x44;
 m->mac_tail.values[1]=0x30;m->mac_tail.values[9]=0x2f2f0505;
 for(unsigned i=0;i<8;i++)m->mac_tail.values[11+i]=warm_original[i+2];
 const uint8_t prior[]={0x47,0x39,1};
 for(unsigned i=0;i<3;i++)m->rf_table.values[4+i]=m->rf_table.words[48+i][2]=prior[i];
 m->rf_table.equal=41;m->rf_table.mismatch_mask=0x70;
}
static struct xhci_device *warm_device(void){
 reset_test();struct xhci_device *d=&xhci.devices[0];rf_bank5_fixture(d,0);
 warm_profile(d);d->firmware.mcu.rf_bank5=(struct mt76_rf_table){0};
 memset(&warm_idle,0,sizeof warm_idle);memcpy(warm_idle.values,warm_original,sizeof warm_original);
 return d;
}
static void test_wifi_rf_bank5(void){
 struct xhci_device *air=warm_device();
 assert(!wifi_rf_bank5_owned(air) && wifi_home_restore_idle(air,warm_transfer));
 assert(warm_idle.writes==11 && !memcmp(warm_idle.values,warm_target,sizeof warm_target));
 assert(wifi_rf_bank5_owned(air) && !wifi_home_restore_idle(air,warm_transfer));
 unsigned total=warm_idle.calls;assert(total==120);
 /* RF0:6 was 0x39 in the traffic test and 0x3b at the next Home boot.
  * Both RF0:5/7 pairs must still reject mixed or corrupt captures. */
 for(unsigned mask=0;mask<4;mask++)for(unsigned bit=0;bit<8;bit++){
  air=warm_device();
  struct mt76_rf_table *t=&air->firmware.mcu.rf_table;
  if(mask&1)t->values[4]=t->words[48][2]=0x48;
  if(mask&2){t->values[6]=t->words[50][2]=0;t->equal=42;t->mismatch_mask=0x30;}
  t->values[5]=t->words[49][2]=0x39^(1u<<bit);
  bool expected=(mask==0 || mask==3) && bit>=1 && bit<=3;
  assert(wifi_home_restore_idle(air,warm_transfer)==expected);
  assert(wifi_rf_bank5_owned(air)==expected);
  assert(warm_idle.calls==(expected?total:0));
  if(expected)assert(warm_idle.writes==11 && !memcmp(warm_idle.values,warm_target,sizeof warm_target));
 }
 for(unsigned i=1;i<=total;i++){
  air=warm_device();warm_idle.fail=i;
  assert(!wifi_home_restore_idle(air,warm_transfer) && !wifi_rf_bank5_owned(air));
  assert(!wifi_home_restore_idle(air,warm_transfer) && warm_idle.calls==i);
  if(i>=23 && i<=103 && (i-23)%8==0)continue;
  air=warm_device();warm_idle.change=i;
  assert(!wifi_home_restore_idle(air,warm_transfer) && !wifi_rf_bank5_owned(air) && warm_idle.calls==i);
 }
 for(unsigned fault=1;fault<17;fault++){
  struct xhci_device *d=warm_device();
  struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  if(fault==1)f->home_resident=m->ant_init.resident=false;
  if(fault==2)m->mac_tail.values[1]^=1;
  if(fault==3)f->home.usb^=1;
  if(fault==4)f->home.step=7;
  if(fault==5)f->home.mcu=0;
  if(fault==6)m->rf_probe.value=m->rf_probe.words[2]=0;
  if(fault==7)m->mac_tail.values[9]^=1;
  if(fault==8)m->rf_table.words[48][2]^=1;
  if(fault>=9)m->mac_tail.values[11+fault-9]^=1;
  assert(!wifi_home_restore_idle(d,warm_transfer) && !wifi_rf_bank5_owned(d) && !warm_idle.calls);
 }
 puts("xhci warm idle PASS matched Air profile, 120 transfer failures, all changed reads, no replay");
 for(unsigned op=0;op<952;op++)if(op%7==3){
  for(unsigned fault=0;fault<((op==3 || op==948)?46u:1u);fault++){
   reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
   struct xhci_device *d=&xhci.devices[0];rf_bank5_fixture(d,op);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   rf_bank5_fault(m,fault);if(fault==44)events[0].status=6u<<24;if(fault==45)events[1].status=6u<<24;
   assert(mt76_rf_bank5_packet(op,packet,16)==16);if(fault==43)packet[4]^=1;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_bank5_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}assert(wifi_rf_bank5_exchange(d,packet,15,reply,1024)==-1);assert(wifi_rf_bank5_exchange(d,packet,16,reply,1023)==-1);}
   assert(wifi_rf_bank5_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_bank5_submitted==op+1);assert(wifi_rf_bank5_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=44)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue && m->rf_bank5_submitted==op+(fault==28));
  }
 }
 for(unsigned op=0;op<952;op++)if(op%7!=3)for(unsigned fault=0;fault<((op==0 || op==951)?45u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_bank5_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==44?6:1,0);
  uint32_t address=mt76_rf_bank5_guard_address(op),value=0;rf_bank5_fault(m,fault);if(fault==43)address++;
  assert(wifi_rf_bank5_read(d,address,&value)==!fault);
  if(!fault){assert(m->rf_bank5_submitted==op+1 && d->firmware.control_request==7);assert(!wifi_rf_bank5_read(d,address,&value));}
  else if(fault==44)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_bank5_submitted==op+(fault==28));
 }
 reset_test();assert(!xhci_wifi_capture_rf_bank5());
 puts("xhci RF bank5: PASS all fixed command/guard positions, packet-bit mutation, prefix faults, no replay and quarantine");
}

static void rf_bank6_fixture(struct xhci_device *d,unsigned op){
 rf_bank5_fixture(d,951);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_bank5.operations=952;m->rf_bank5.reads=816;m->rf_bank5.complete=true;
 m->rf_bank5.values[5]=mt76_rf_bank5_value(5);m->rf_bank5.words[73][2]=mt76_rf_bank5_value(5);
 m->rf_bank5.equal=68;m->rf_bank5.mismatch_mask=0;m->rf_bank5_submitted=952;
 assert(mt76_rf_bank5_exact_profile_valid(&m->rf_bank5));
 m->rf_bank6_mode=m->rf_bank6_active=true;m->rf_bank6_submitted=op;
 unsigned q=op/7,step=op%7,ex=q+(step>3),acks=ex<38?ex:38;
 struct mt76_rf_table *t=&m->rf_bank6;*t=(struct mt76_rf_table){.attempted=true,.operations=op,.reads=q*6+(step<3?step:3)+(step>4?step-4:0),.exchanges=ex,.acks=acks,.observed=ex-acks,.received=ex?16:-1};
 for(unsigned i=0;i<152;i++){t->guards[i][1]=0xf000f200;t->guards[i][2]=0x40000050;}
 for(unsigned i=0;i<t->observed;i++){t->values[i]=mt76_rf_bank6_value(i)^(i==5);if(i==5)t->mismatch_mask|=1ull<<i;else t->equal++;}
 for(unsigned j=0;j<ex;j++){unsigned i=j%38;t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_rf_bank6_sequence(j)<<16);t->words[j][1]=mt76_rf_bank6_address(i);t->words[j][2]=j<38?mt76_rf_bank6_value(i):t->values[i];}
 assert(mt76_rf_bank6_admit(t,op));
}
static void rf_bank6_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault==1)m->rf_bank6_mode=false;
 if(fault==2)m->rf_bank6_active=false;
 if(fault==3)m->rf_probe_mode=false;
 if(fault==4)m->rf_probe.complete=false;
 if(fault==5)m->rf_probe.reply_valid=false;
 if(fault==6)m->rf_probe.reads--;
 if(fault==7)m->rf_probe_reads--;
 if(fault==8)m->rf_probe_submitted=false;
 if(fault==9)m->rf_probe.value=1;
 if(fault==10)m->rf_probe.words[2]=1;
 if(fault==11)m->rf_probe.words[0]^=1;
 if(fault==12)m->rf_probe.words[1]^=1;
 if(fault==13)m->rf_probe.words[3]^=1;
 if(fault==14)m->rf_probe.received=15;
 if(fault==15)m->rf_probe.mac[1]=1;
 if(fault==16)m->rf_probe.core[1]=0;
 if(fault==17)m->rf_probe.dma[1]=1;
 if(fault==18)m->ant_init.complete=false;
 if(fault==19)m->rf_bank6.attempted=false;
 if(fault==20)m->rf_bank6.complete=true;
 if(fault==21)m->rf_bank6.operations++;
 if(fault==22)m->rf_bank6.reads++;
 if(fault==23)m->rf_bank6.exchanges++;
 if(fault==24)m->rf_bank6.acks++;
 if(fault==25)m->rf_bank6.observed++;
 if(fault==26)m->rf_bank6.equal++;
 if(fault==27)m->rf_bank6.mismatch_mask^=1ull<<43;
 if(fault==28)m->rf_bank6_submitted++;
 if(fault==29)m->pending=true;
 if(fault==30)m->failed=true;
 if(fault==31)m->ant_init_active=false;
 if(fault==32)m->rf_table.complete=false;
 if(fault==33)m->rf_table_submitted--;
 if(fault==34)m->rf_table.values[5]=1;
 if(fault==35)m->rf_table.words[49][2]=1;
 if(fault==36)m->rf_table.guards[175][2]=UINT32_MAX;
 if(fault==37)m->rf_table.equal--;
 if(fault==38)m->rf_table.mismatch_mask=0;
 if(fault==39)m->rf_table.mismatch_hi=1;
 if(fault==40)m->rf_bank6.mismatch_hi^=8;
 if(fault==41)m->rf_table_active=false;
 if(fault==42)m->rf_table_mode=false;
 if(fault==43)m->rf_bank5.complete=false;
 if(fault==44)m->rf_bank5_submitted--;
 if(fault==45)m->rf_bank5.values[5]^=1;
 if(fault==46)m->rf_bank5.words[73][2]^=1;
 if(fault==47)m->rf_bank5.guards[271][2]=UINT32_MAX;
 if(fault==48)m->rf_bank5.equal--;
 if(fault==49)m->rf_bank5.mismatch_mask=1;
 if(fault==50)m->rf_bank5.mismatch_hi=1;
 if(fault==51)m->rf_bank5_active=false;
 if(fault==52)m->rf_bank5_mode=false;
}
static void test_wifi_rf_bank6(void){
 for(unsigned op=0;op<532;op++)if(op%7==3){
  for(unsigned fault=0;fault<((op==3 || op==528)?56u:1u);fault++){
   reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
   struct xhci_device *d=&xhci.devices[0];rf_bank6_fixture(d,op);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   rf_bank6_fault(m,fault);if(fault==54)events[0].status=6u<<24;if(fault==55)events[1].status=6u<<24;
   assert(mt76_rf_bank6_packet(op,packet,16)==16);if(fault==53)packet[4]^=1;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_bank6_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}assert(wifi_rf_bank6_exchange(d,packet,15,reply,1024)==-1);assert(wifi_rf_bank6_exchange(d,packet,16,reply,1023)==-1);}
   assert(wifi_rf_bank6_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_bank6_submitted==op+1);assert(wifi_rf_bank6_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=54)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue && m->rf_bank6_submitted==op+(fault==28));
  }
 }
 for(unsigned op=0;op<532;op++)if(op%7!=3)for(unsigned fault=0;fault<((op==0 || op==531)?55u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_bank6_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==54?6:1,0);
  uint32_t address=mt76_rf_bank6_guard_address(op),value=0;rf_bank6_fault(m,fault);if(fault==53)address++;
  assert(wifi_rf_bank6_read(d,address,&value)==!fault);
  if(!fault){assert(m->rf_bank6_submitted==op+1 && d->firmware.control_request==7);assert(!wifi_rf_bank6_read(d,address,&value));}
  else if(fault==54)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_bank6_submitted==op+(fault==28));
 }
 reset_test();assert(!xhci_wifi_capture_rf_bank6());
 puts("xhci RF bank6: PASS all fixed command/guard positions, packet-bit mutation, prefix faults, no replay and quarantine");
}

static void rf_vga_fixture(struct xhci_device *d,unsigned op){
 rf_bank6_fixture(d,531);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_bank6.operations=532;m->rf_bank6.reads=456;m->rf_bank6.complete=true;
 m->rf_bank6.values[5]=mt76_rf_bank6_value(5);m->rf_bank6.words[43][2]=mt76_rf_bank6_value(5);
 m->rf_bank6.equal=38;m->rf_bank6.mismatch_mask=0;m->rf_bank6_submitted=532;
 assert(mt76_rf_bank6_exact_profile_valid(&m->rf_bank6));
 m->rf_vga_mode=m->rf_vga_active=true;m->rf_vga_submitted=op;
 unsigned q=op/7,step=op%7,ex=q+(step>3),acks=ex<35?ex:35;
 struct mt76_rf_table *t=&m->rf_vga;*t=(struct mt76_rf_table){.attempted=true,.operations=op,.reads=q*6+(step<3?step:3)+(step>4?step-4:0),.exchanges=ex,.acks=acks,.observed=ex-acks,.received=ex?16:-1};
 for(unsigned i=0;i<140;i++){t->guards[i][1]=0xf000f200;t->guards[i][2]=0x40000050;}
 for(unsigned i=0;i<t->observed;i++){t->values[i]=mt76_rf_vga_value(i)^(i==5);if(i==5)t->mismatch_mask|=1ull<<i;else t->equal++;}
 for(unsigned j=0;j<ex;j++){unsigned i=j%35;t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_rf_vga_sequence(j)<<16);t->words[j][1]=mt76_rf_vga_address(i);t->words[j][2]=j<35?mt76_rf_vga_value(i):t->values[i];}
 assert(mt76_rf_vga_admit(t,op));
}
static void rf_vga_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault==1)m->rf_vga_mode=false;
 if(fault==2)m->rf_vga_active=false;
 if(fault==3)m->rf_probe_mode=false;
 if(fault==4)m->rf_probe.complete=false;
 if(fault==5)m->rf_probe.reply_valid=false;
 if(fault==6)m->rf_probe.reads--;
 if(fault==7)m->rf_probe_reads--;
 if(fault==8)m->rf_probe_submitted=false;
 if(fault==9)m->rf_probe.value=1;
 if(fault==10)m->rf_probe.words[2]=1;
 if(fault==11)m->rf_probe.words[0]^=1;
 if(fault==12)m->rf_probe.words[1]^=1;
 if(fault==13)m->rf_probe.words[3]^=1;
 if(fault==14)m->rf_probe.received=15;
 if(fault==15)m->rf_probe.mac[1]=1;
 if(fault==16)m->rf_probe.core[1]=0;
 if(fault==17)m->rf_probe.dma[1]=1;
 if(fault==18)m->ant_init.complete=false;
 if(fault==19)m->rf_vga.attempted=false;
 if(fault==20)m->rf_vga.complete=true;
 if(fault==21)m->rf_vga.operations++;
 if(fault==22)m->rf_vga.reads++;
 if(fault==23)m->rf_vga.exchanges++;
 if(fault==24)m->rf_vga.acks++;
 if(fault==25)m->rf_vga.observed++;
 if(fault==26)m->rf_vga.equal++;
 if(fault==27)m->rf_vga.mismatch_mask^=1ull<<43;
 if(fault==28)m->rf_vga_submitted++;
 if(fault==29)m->pending=true;
 if(fault==30)m->failed=true;
 if(fault==31)m->ant_init_active=false;
 if(fault==32)m->rf_table.complete=false;
 if(fault==33)m->rf_table_submitted--;
 if(fault==34)m->rf_table.values[5]=1;
 if(fault==35)m->rf_table.words[49][2]=1;
 if(fault==36)m->rf_table.guards[175][2]=UINT32_MAX;
 if(fault==37)m->rf_table.equal--;
 if(fault==38)m->rf_table.mismatch_mask=0;
 if(fault==39)m->rf_table.mismatch_hi=1;
 if(fault==40)m->rf_vga.mismatch_hi^=8;
 if(fault==41)m->rf_table_active=false;
 if(fault==42)m->rf_table_mode=false;
 if(fault==43)m->rf_bank5.complete=false;
 if(fault==44)m->rf_bank5_submitted--;
 if(fault==45)m->rf_bank5.values[5]^=1;
 if(fault==46)m->rf_bank5.words[73][2]^=1;
 if(fault==47)m->rf_bank5.guards[271][2]=UINT32_MAX;
 if(fault==48)m->rf_bank5.equal--;
 if(fault==49)m->rf_bank5.mismatch_mask=1;
 if(fault==50)m->rf_bank5.mismatch_hi=1;
 if(fault==51)m->rf_bank5_active=false;
 if(fault==52)m->rf_bank5_mode=false;
 if(fault==53)m->rf_bank6.complete=false;
 if(fault==54)m->rf_bank6_submitted--;
 if(fault==55)m->rf_bank6.values[5]^=1;
 if(fault==56)m->rf_bank6.words[43][2]^=1;
 if(fault==57)m->rf_bank6.guards[151][2]=UINT32_MAX;
 if(fault==58)m->rf_bank6.equal--;
 if(fault==59)m->rf_bank6.mismatch_mask=1;
 if(fault==60)m->rf_bank6.mismatch_hi=1;
 if(fault==61)m->rf_bank6_active=false;
 if(fault==62)m->rf_bank6_mode=false;
}
static void test_wifi_rf_vga(void){
 for(unsigned op=0;op<490;op++)if(op%7==3){
  for(unsigned fault=0;fault<((op==3 || op==486)?66u:1u);fault++){
   reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
   struct xhci_device *d=&xhci.devices[0];rf_vga_fixture(d,op);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   rf_vga_fault(m,fault);if(fault==64)events[0].status=6u<<24;if(fault==65)events[1].status=6u<<24;
   assert(mt76_rf_vga_packet(op,packet,16)==16);if(fault==63)packet[4]^=1;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_vga_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}assert(wifi_rf_vga_exchange(d,packet,15,reply,1024)==-1);assert(wifi_rf_vga_exchange(d,packet,16,reply,1023)==-1);}
   assert(wifi_rf_vga_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_vga_submitted==op+1);assert(wifi_rf_vga_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=64)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue && m->rf_vga_submitted==op+(fault==28));
  }
 }
 for(unsigned op=0;op<490;op++)if(op%7!=3)for(unsigned fault=0;fault<((op==0 || op==489)?65u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_vga_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==64?6:1,0);
  uint32_t address=mt76_rf_vga_guard_address(op),value=0;rf_vga_fault(m,fault);if(fault==63)address++;
  assert(wifi_rf_vga_read(d,address,&value)==!fault);
  if(!fault){assert(m->rf_vga_submitted==op+1 && d->firmware.control_request==7);assert(!wifi_rf_vga_read(d,address,&value));}
  else if(fault==64)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_vga_submitted==op+(fault==28));
 }
 reset_test();assert(!xhci_wifi_capture_rf_vga());
 puts("xhci RF vga: PASS all fixed command/guard positions, packet-bit mutation, prefix faults, no replay and quarantine");
}

static void rf_g20_fixture(struct xhci_device *d,unsigned op){
 rf_vga_fixture(d,489);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_vga.operations=490;m->rf_vga.reads=420;m->rf_vga.complete=true;
 m->rf_vga.values[5]=mt76_rf_vga_value(5);m->rf_vga.words[40][2]=mt76_rf_vga_value(5);
 m->rf_vga.equal=35;m->rf_vga.mismatch_mask=0;m->rf_vga_submitted=490;
 assert(mt76_rf_vga_exact_profile_valid(&m->rf_vga));
 m->rf_g20_mode=m->rf_g20_active=true;m->rf_g20_submitted=op;
 unsigned q=op/7,step=op%7,ex=q+(step>3),acks=ex<19?ex:19;
 struct mt76_rf_table *t=&m->rf_g20;*t=(struct mt76_rf_table){.attempted=true,.operations=op,.reads=q*6+(step<3?step:3)+(step>4?step-4:0),.exchanges=ex,.acks=acks,.observed=ex-acks,.received=ex?16:-1};
 for(unsigned i=0;i<76;i++){t->guards[i][1]=0xf000f200;t->guards[i][2]=0x40000050;}
 for(unsigned i=0;i<t->observed;i++){t->values[i]=mt76_rf_g20_value(i)^(i==5);if(i==5)t->mismatch_mask|=1ull<<i;else t->equal++;}
 for(unsigned j=0;j<ex;j++){unsigned i=j%19;t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_rf_g20_sequence(j)<<16);t->words[j][1]=mt76_rf_g20_address(i);t->words[j][2]=j<19?mt76_rf_g20_value(i):t->values[i];}
 assert(mt76_rf_g20_admit(t,op));
}
/* First seven words from the Air. Model a retained high-band PA and
 * channel table under the G-band selection, and separately the idle banks. */
static const uint32_t channel_inherited[42]={
 0x50007,0x3e0002,1,0x63707400,0x89040000,0x45,0x44,
 0,64,64,3,64,64,170,64,64,32,0,0x36,0x55,0,0x21,0x32,0xeb,0x84,64,0,0,0,0,0,
 0x33,2,2,8,8,10,10,5,5,2,2};
static const uint32_t channel_idle[42]={
 0,0,1,0x6c6c6c6c,0xc9540000,0,0,
 0,16,16,0,16,16,138,0,0,0,0,0,0,0,0,0,0,0,0,0,18,0,0,0};
static struct {
 unsigned calls,fail,commands,corrupt,writes,drift;
 uint32_t values[42];
 uint8_t tx[16],rx[1024];
} warm_channel;
static unsigned channel_index(uint32_t a){
 for(unsigned i=0;i<42;i++)if(mt76_home_channel_address(i)==a)return i;
 return 42;
}
static bool channel_usb(struct xhci_device *d,bool write,uint32_t a,uint32_t *v){
 if(++warm_channel.calls==warm_channel.fail)return false;
 unsigned i=channel_index(a);
 if(i==42)return warm_transfer(d,write,a,v);
 assert(i<5);
 if(write){
  assert(i!=2 && *v==channel_idle[i] && warm_channel.values[i]!=*v);
  warm_channel.writes++;warm_channel.values[i]=*v;
 }else *v=warm_channel.values[i];
 return true;
}
static int channel_bulk(struct xhci_device *d,bool in,size_t length){
 if(++warm_channel.calls==warm_channel.fail)return -1;
 assert(d==&xhci.devices[0] && length==(in?1024:16));
 if(in)return 16;
 uint8_t *tx=warm_channel.tx,*rx=warm_channel.rx;
 unsigned seq=(3+warm_channel.commands++)%15+1;
 assert(tx[0]==8 && !tx[1] && (tx[2]&15)==seq && tx[3]==0x50);
 assert((tx[2]>>4)==10 || (tx[2]>>4)==12);
 for(unsigned j=9;j<16;j++)assert(!tx[j]);
 uint32_t address=0;for(unsigned j=0;j<4;j++)address|=(uint32_t)tx[4+j]<<(8*j);
 unsigned i=channel_index(address);assert(i>=5 && i<42);
 if((tx[2]>>4)==12){
  assert(tx[8]==channel_idle[i] && warm_channel.values[i]!=tx[8]);
  warm_channel.writes++;warm_channel.values[i]=tx[8];
 }else assert(tx[8]==0);
 memcpy(rx,tx,16);rx[2]=seq;rx[3]=0x4a;rx[8]=warm_channel.values[i];memcpy(rx+12,rx,4);
 if(warm_channel.corrupt)rx[warm_channel.corrupt-1]^=1;
 if(warm_channel.commands==warm_channel.drift)rx[8]^=1;
 return 16;
}
static struct xhci_device *channel_device(void){
 reset_test();struct xhci_device *d=&xhci.devices[0];rf_g20_fixture(d,0);warm_profile(d);
 struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->home_baseline_attempted=m->home_baseline_complete=true;
 m->home_baseline_writes=m->home_baseline_verified=11;
 memset(&warm_idle,0,sizeof warm_idle);memcpy(warm_idle.values,warm_target,sizeof warm_target);
 memset(&warm_channel,0,sizeof warm_channel);memcpy(warm_channel.values,channel_inherited,sizeof channel_inherited);
 d->firmware.buffer=warm_channel.tx;m->buffer=warm_channel.rx;
 memset(&wifi_5ghz_band,0,sizeof wifi_5ghz_band);wifi_5ghz_band.d=d;wifi_5ghz_band.active=true;
 wifi_5ghz_band_requested=wifi_5ghz_prereq_requested=wifi_5ghz_channel_requested=wifi_a20_cycle_requested=true;
 return d;
}
static void test_wifi_home_channel(void){
 unsigned total=0;
 for(unsigned variant=0;variant<4;variant++){
  struct xhci_device *d=channel_device();
  if(variant&1)memset(&warm_channel.values[19],0,5*sizeof(uint32_t));
  if(variant&2)memset(&warm_channel.values[31],0,11*sizeof(uint32_t));
  assert(wifi_home_restore_channel(d,channel_usb,channel_bulk));
  struct xhci_home_channel *s=&d->firmware.mcu.home_channel;
  assert(s->complete && s->sampled==42 && s->verified==42 && s->writes==warm_channel.writes);
  assert(s->commands==74+3*(s->writes-4) && !memcmp(warm_channel.values,channel_idle,sizeof channel_idle));
  assert(!wifi_home_restore_channel(d,channel_usb,channel_bulk));
  if(!variant)total=warm_channel.calls;
 }
 for(unsigned i=0;i<42;i++){
  struct xhci_device *d=channel_device();warm_channel.values[i]^=1;
  assert(!wifi_home_restore_channel(d,channel_usb,channel_bulk) && !warm_channel.writes);
 }
 for(unsigned i=1;i<=16;i++){
  struct xhci_device *d=channel_device();warm_channel.corrupt=i;
  assert(!wifi_home_restore_channel(d,channel_usb,channel_bulk) && !warm_channel.writes);
 }
 for(unsigned i=38;i<=40;i++){
  struct xhci_device *d=channel_device();warm_channel.drift=i;
  assert(!wifi_home_restore_channel(d,channel_usb,channel_bulk) && warm_channel.writes==(i!=38));
 }
 for(unsigned i=1;i<=total;i++){
  struct xhci_device *d=channel_device();warm_channel.fail=i;
  assert(!wifi_home_restore_channel(d,channel_usb,channel_bulk) && !d->firmware.mcu.home_channel.complete);
  assert(!wifi_home_restore_channel(d,channel_usb,channel_bulk) && warm_channel.calls==i);
 }
 for(unsigned i=0;i<5;i++){
  struct xhci_device *d=channel_device();
  if(!i)d->firmware.home_resident=false;
  if(i==1)d->firmware.mcu.home_baseline_verified--;
  if(i==2)d->firmware.mcu.rf_vga_submitted--;
  if(i==3)wifi_5ghz_band.state.attempted=true;
  if(i==4)wifi_5ghz_band.active=false;
  assert(!wifi_home_restore_channel(d,channel_usb,channel_bulk) && !warm_channel.calls);
 }
 memset(&wifi_5ghz_band,0,sizeof wifi_5ghz_band);
 wifi_5ghz_band_requested=wifi_5ghz_prereq_requested=wifi_5ghz_channel_requested=wifi_a20_cycle_requested=false;
 reset_test();
 printf("xhci warm channel PASS 42 source mutations, four profiles, %u transfer failures, malformed replies, no replay\n",total);
}
static void rf_g20_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault==1)m->rf_g20_mode=false;
 if(fault==2)m->rf_g20_active=false;
 if(fault==3)m->rf_probe_mode=false;
 if(fault==4)m->rf_probe.complete=false;
 if(fault==5)m->rf_probe.reply_valid=false;
 if(fault==6)m->rf_probe.reads--;
 if(fault==7)m->rf_probe_reads--;
 if(fault==8)m->rf_probe_submitted=false;
 if(fault==9)m->rf_probe.value=1;
 if(fault==10)m->rf_probe.words[2]=1;
 if(fault==11)m->rf_probe.words[0]^=1;
 if(fault==12)m->rf_probe.words[1]^=1;
 if(fault==13)m->rf_probe.words[3]^=1;
 if(fault==14)m->rf_probe.received=15;
 if(fault==15)m->rf_probe.mac[1]=1;
 if(fault==16)m->rf_probe.core[1]=0;
 if(fault==17)m->rf_probe.dma[1]=1;
 if(fault==18)m->ant_init.complete=false;
 if(fault==19)m->rf_g20.attempted=false;
 if(fault==20)m->rf_g20.complete=true;
 if(fault==21)m->rf_g20.operations++;
 if(fault==22)m->rf_g20.reads++;
 if(fault==23)m->rf_g20.exchanges++;
 if(fault==24)m->rf_g20.acks++;
 if(fault==25)m->rf_g20.observed++;
 if(fault==26)m->rf_g20.equal++;
 if(fault==27)m->rf_g20.mismatch_mask^=1ull<<43;
 if(fault==28)m->rf_g20_submitted++;
 if(fault==29)m->pending=true;
 if(fault==30)m->failed=true;
 if(fault==31)m->ant_init_active=false;
 if(fault==32)m->rf_table.complete=false;
 if(fault==33)m->rf_table_submitted--;
 if(fault==34)m->rf_table.values[5]=1;
 if(fault==35)m->rf_table.words[49][2]=1;
 if(fault==36)m->rf_table.guards[175][2]=UINT32_MAX;
 if(fault==37)m->rf_table.equal--;
 if(fault==38)m->rf_table.mismatch_mask=0;
 if(fault==39)m->rf_table.mismatch_hi=1;
 if(fault==40)m->rf_g20.mismatch_hi^=8;
 if(fault==41)m->rf_table_active=false;
 if(fault==42)m->rf_table_mode=false;
 if(fault==43)m->rf_bank5.complete=false;
 if(fault==44)m->rf_bank5_submitted--;
 if(fault==45)m->rf_bank5.values[5]^=1;
 if(fault==46)m->rf_bank5.words[73][2]^=1;
 if(fault==47)m->rf_bank5.guards[271][2]=UINT32_MAX;
 if(fault==48)m->rf_bank5.equal--;
 if(fault==49)m->rf_bank5.mismatch_mask=1;
 if(fault==50)m->rf_bank5.mismatch_hi=1;
 if(fault==51)m->rf_bank5_active=false;
 if(fault==52)m->rf_bank5_mode=false;
 if(fault==53)m->rf_bank6.complete=false;
 if(fault==54)m->rf_bank6_submitted--;
 if(fault==55)m->rf_bank6.values[5]^=1;
 if(fault==56)m->rf_bank6.words[43][2]^=1;
 if(fault==57)m->rf_bank6.guards[151][2]=UINT32_MAX;
 if(fault==58)m->rf_bank6.equal--;
 if(fault==59)m->rf_bank6.mismatch_mask=1;
 if(fault==60)m->rf_bank6.mismatch_hi=1;
 if(fault==61)m->rf_bank6_active=false;
 if(fault==62)m->rf_bank6_mode=false;
 if(fault==63)m->rf_vga.complete=false;
 if(fault==64)m->rf_vga_submitted--;
 if(fault==65)m->rf_vga.values[5]^=1;
 if(fault==66)m->rf_vga.words[40][2]^=1;
 if(fault==67)m->rf_vga.guards[139][2]=UINT32_MAX;
 if(fault==68)m->rf_vga.equal--;
 if(fault==69)m->rf_vga.mismatch_mask=1;
 if(fault==70)m->rf_vga.mismatch_hi=1;
 if(fault==71)m->rf_vga_active=false;
 if(fault==72)m->rf_vga_mode=false;
}
static void test_wifi_rf_g20(void){
 for(unsigned op=0;op<266;op++)if(op%7==3){
  for(unsigned fault=0;fault<((op==3 || op==262)?76u:1u);fault++){
   reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[74]={0},in[74]={0},events[74]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
   struct xhci_device *d=&xhci.devices[0];rf_g20_fixture(d,op);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   rf_g20_fault(m,fault);if(fault==74)events[0].status=6u<<24;if(fault==75)events[1].status=6u<<24;
   assert(mt76_rf_g20_packet(op,packet,16)==16);if(fault==73)packet[4]^=1;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_g20_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}assert(wifi_rf_g20_exchange(d,packet,15,reply,1024)==-1);assert(wifi_rf_g20_exchange(d,packet,16,reply,1023)==-1);}
   assert(wifi_rf_g20_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_g20_submitted==op+1);assert(wifi_rf_g20_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=74)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue && m->rf_g20_submitted==op+(fault==28));
  }
 }
 for(unsigned op=0;op<266;op++)if(op%7!=3)for(unsigned fault=0;fault<((op==0 || op==265)?75u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[74]={0},events[74]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_g20_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==74?6:1,0);
  uint32_t address=mt76_rf_g20_guard_address(op),value=0;rf_g20_fault(m,fault);if(fault==73)address++;
  assert(wifi_rf_g20_read(d,address,&value)==!fault);
  if(!fault){assert(m->rf_g20_submitted==op+1 && d->firmware.control_request==7);assert(!wifi_rf_g20_read(d,address,&value));}
  else if(fault==74)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_g20_submitted==op+(fault==28));
 }
 reset_test();assert(!xhci_wifi_capture_rf_g20());
 puts("xhci RF g20: PASS all fixed command/guard positions, packet-bit mutation, prefix faults, no replay and quarantine");
}

static void rf_trim_fixture(struct xhci_device *d,unsigned op){
 rf_g20_fixture(d,265);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_g20.operations=266;m->rf_g20.reads=228;m->rf_g20.complete=true;
 m->rf_g20.values[5]=mt76_rf_g20_value(5);m->rf_g20.words[24][2]=mt76_rf_g20_value(5);
 m->rf_g20.equal=19;m->rf_g20.mismatch_mask=0;m->rf_g20_submitted=266;
 assert(mt76_rf_g20_exact_profile_valid(&m->rf_g20));
 m->trim_fields=(struct mt76_trim_fields){.attempted=true,.complete=true,.valid=true,.reads=24,.writes=2,.polls=2,.blocks=2,.nic0=0xfd11,.nic1=0x1004,.base=0x44,.trim=0x44};
 m->trim_fields_gate=(struct mt76_efuse_map_gate){.phase=15,.block=2,.submitted=26,.polls=2};for(unsigned i=0;i<4;i++)m->trim_fields_gate.core[i]=0xf000f200;
 m->rf_trim_mode=m->rf_trim_active=true;m->rf_trim_submitted=op;
 unsigned q=op/7,step=op%7,ex=q+(step>3),acks=ex<1?ex:1;
 struct mt76_rf_table *t=&m->rf_trim;*t=(struct mt76_rf_table){.attempted=true,.operations=op,.reads=q*6+(step<3?step:3)+(step>4?step-4:0),.exchanges=ex,.acks=acks,.observed=ex-acks,.received=ex?16:-1};
 for(unsigned i=0;i<4;i++){t->guards[i][1]=0xf000f200;t->guards[i][2]=0x40000050;}
 for(unsigned i=0;i<t->observed;i++){t->values[i]=mt76_rf_trim_value(i)^(i==0);if(i==0)t->mismatch_mask|=1ull<<i;else t->equal++;}
 for(unsigned j=0;j<ex;j++){unsigned i=j%1;t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_rf_trim_sequence(j)<<16);t->words[j][1]=mt76_rf_trim_address(i);t->words[j][2]=j<1?mt76_rf_trim_value(i):t->values[i];}
 assert(mt76_rf_trim_admit(t,op));
}
static void rf_trim_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault==1)m->rf_trim_mode=false;
 if(fault==2)m->rf_trim_active=false;
 if(fault==3)m->rf_probe_mode=false;
 if(fault==4)m->rf_probe.complete=false;
 if(fault==5)m->rf_probe.reply_valid=false;
 if(fault==6)m->rf_probe.reads--;
 if(fault==7)m->rf_probe_reads--;
 if(fault==8)m->rf_probe_submitted=false;
 if(fault==9)m->rf_probe.value=1;
 if(fault==10)m->rf_probe.words[2]=1;
 if(fault==11)m->rf_probe.words[0]^=1;
 if(fault==12)m->rf_probe.words[1]^=1;
 if(fault==13)m->rf_probe.words[3]^=1;
 if(fault==14)m->rf_probe.received=15;
 if(fault==15)m->rf_probe.mac[1]=1;
 if(fault==16)m->rf_probe.core[1]=0;
 if(fault==17)m->rf_probe.dma[1]=1;
 if(fault==18)m->ant_init.complete=false;
 if(fault==19)m->rf_trim.attempted=false;
 if(fault==20)m->rf_trim.complete=true;
 if(fault==21)m->rf_trim.operations++;
 if(fault==22)m->rf_trim.reads++;
 if(fault==23)m->rf_trim.exchanges++;
 if(fault==24)m->rf_trim.acks++;
 if(fault==25)m->rf_trim.observed++;
 if(fault==26)m->rf_trim.equal++;
 if(fault==27)m->rf_trim.mismatch_mask^=1ull<<43;
 if(fault==28)m->rf_trim_submitted++;
 if(fault==29)m->pending=true;
 if(fault==30)m->failed=true;
 if(fault==31)m->ant_init_active=false;
 if(fault==32)m->rf_table.complete=false;
 if(fault==33)m->rf_table_submitted--;
 if(fault==34)m->rf_table.values[5]=1;
 if(fault==35)m->rf_table.words[49][2]=1;
 if(fault==36)m->rf_table.guards[175][2]=UINT32_MAX;
 if(fault==37)m->rf_table.equal--;
 if(fault==38)m->rf_table.mismatch_mask=0;
 if(fault==39)m->rf_table.mismatch_hi=1;
 if(fault==40)m->rf_trim.mismatch_hi^=8;
 if(fault==41)m->rf_table_active=false;
 if(fault==42)m->rf_table_mode=false;
 if(fault==43)m->rf_bank5.complete=false;
 if(fault==44)m->rf_bank5_submitted--;
 if(fault==45)m->rf_bank5.values[5]^=1;
 if(fault==46)m->rf_bank5.words[73][2]^=1;
 if(fault==47)m->rf_bank5.guards[271][2]=UINT32_MAX;
 if(fault==48)m->rf_bank5.equal--;
 if(fault==49)m->rf_bank5.mismatch_mask=1;
 if(fault==50)m->rf_bank5.mismatch_hi=1;
 if(fault==51)m->rf_bank5_active=false;
 if(fault==52)m->rf_bank5_mode=false;
 if(fault==53)m->rf_bank6.complete=false;
 if(fault==54)m->rf_bank6_submitted--;
 if(fault==55)m->rf_bank6.values[5]^=1;
 if(fault==56)m->rf_bank6.words[43][2]^=1;
 if(fault==57)m->rf_bank6.guards[151][2]=UINT32_MAX;
 if(fault==58)m->rf_bank6.equal--;
 if(fault==59)m->rf_bank6.mismatch_mask=1;
 if(fault==60)m->rf_bank6.mismatch_hi=1;
 if(fault==61)m->rf_bank6_active=false;
 if(fault==62)m->rf_bank6_mode=false;
 if(fault==63)m->rf_vga.complete=false;
 if(fault==64)m->rf_vga_submitted--;
 if(fault==65)m->rf_vga.values[5]^=1;
 if(fault==66)m->rf_vga.words[40][2]^=1;
 if(fault==67)m->rf_vga.guards[139][2]=UINT32_MAX;
 if(fault==68)m->rf_vga.equal--;
 if(fault==69)m->rf_vga.mismatch_mask=1;
 if(fault==70)m->rf_vga.mismatch_hi=1;
 if(fault==71)m->rf_vga_active=false;
 if(fault==72)m->rf_vga_mode=false;
 if(fault==73)m->rf_g20.complete=false;
 if(fault==74)m->rf_g20_submitted--;
 if(fault==75)m->rf_g20.values[5]^=1;
 if(fault==76)m->rf_g20.words[24][2]^=1;
 if(fault==77)m->rf_g20.guards[75][2]=UINT32_MAX;
 if(fault==78)m->rf_g20.equal--;
 if(fault==79)m->rf_g20.mismatch_mask=1;
 if(fault==80)m->rf_g20.mismatch_hi=1;
 if(fault==81)m->rf_g20_active=false;
 if(fault==82)m->rf_g20_mode=false;
 if(fault==83)m->trim_fields.valid=false;
 if(fault==84)m->trim_fields.complete=false;
 if(fault==85)m->trim_fields.base^=1;
 if(fault==86)m->trim_fields.correction=1;
 if(fault==87)m->trim_fields.trim=0;
 if(fault==88)m->trim_fields.nic0^=1;
 if(fault==89)m->trim_fields.nic1^=1;
 if(fault==90)m->trim_fields.reads--;
 if(fault==91)m->trim_fields.polls--;
 if(fault==92)m->trim_fields_gate.phase=14;
 if(fault==93)m->trim_fields_gate.block=1;
 if(fault==94)m->trim_fields_gate.pending=true;
 if(fault==95)m->trim_fields_gate.failed=true;
 if(fault==96)m->trim_fields_gate.submitted--;
 if(fault==97)m->trim_fields_gate.mac[3]=1;
 if(fault==98)m->trim_fields_gate.core[3]=0;
 if(fault==99)m->trim_fields_gate.dma[1]=1;
 if(fault==100)m->trim_fields_active=true;
 if(fault==101)m->trim_fields_gate.polls--;
 if(fault==102)m->trim_fields.blocks=1;
 if(fault==103)m->trim_fields.writes=1;
}
static void test_wifi_rf_trim(void){
 for(unsigned op=0;op<14;op++)if(op%7==3){
  for(unsigned fault=0;fault<((op==3 || op==10)?107u:1u);fault++){
   reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};uint8_t tx[200]={0},rx[1024]={0},packet[16],reply[1024];
   struct xhci_device *d=&xhci.devices[0];rf_trim_fixture(d,op);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   rf_trim_fault(m,fault);if(fault==105)events[0].status=6u<<24;if(fault==106)events[1].status=6u<<24;
   assert(mt76_rf_trim_packet(op,packet,16)==16);if(fault==104)packet[4]^=1;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_trim_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}assert(wifi_rf_trim_exchange(d,packet,15,reply,1024)==-1);assert(wifi_rf_trim_exchange(d,packet,16,reply,1023)==-1);}
   assert(wifi_rf_trim_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_trim_submitted==op+1);assert(wifi_rf_trim_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=105)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue && m->rf_trim_submitted==op+(fault==28));
  }
 }
 for(unsigned op=0;op<14;op++)if(op%7!=3)for(unsigned fault=0;fault<((op==0 || op==13)?106u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[105]={0},events[105]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_trim_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==105?6:1,0);
  uint32_t address=mt76_rf_trim_guard_address(op),value=0;rf_trim_fault(m,fault);if(fault==104)address++;
  assert(wifi_rf_trim_read(d,address,&value)==!fault);
  if(!fault){assert(m->rf_trim_submitted==op+1 && d->firmware.control_request==7);assert(!wifi_rf_trim_read(d,address,&value));}
  else if(fault==105)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_trim_submitted==op+(fault==28));
 }
 reset_test();assert(!xhci_wifi_capture_rf_trim());
 puts("xhci RF trim: PASS all fixed command/guard positions, packet-bit mutation, prefix faults, no replay and quarantine");
}

static void rf_cal_fixture(struct xhci_device *d,unsigned op){
 rf_trim_fixture(d,13);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_trim.complete=true;m->rf_trim.operations=14;m->rf_trim.reads=12;m->rf_trim.equal=1;m->rf_trim.mismatch_mask=0;
 m->rf_trim.values[0]=68;m->rf_trim.words[1][2]=68;m->rf_trim_submitted=14;
 assert(mt76_rf_trim_exact_profile_valid(&m->rf_trim));
 m->rf_cal_active=m->rf_cal_mode=true;m->rf_cal_submitted=op;
 unsigned q=op/7,n=op%7,ex=q+(n>3),acks=0;struct mt76_rf_cal *t=&m->rf_cal;
 *t=(struct mt76_rf_cal){.attempted=true,.operations=op,.reads=q*6+(n<3?n:3)+(n>4?n-4:0),.exchanges=ex,.received=ex?16:-1};
 const unsigned values[]={0x93,0x93,0x93,0x13,0x13,0x93,0x30,0xb0,0x93,0x30};
 for(unsigned j=0;j<ex;j++){
  t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_rf_cal_sequence(j)<<16);
  t->words[j][1]=mt76_rf_cal_address(j);t->words[j][2]=values[j];if(mt76_rf_cal_write(j))acks++;
 }
 t->acks=acks;t->observed=ex-acks;
 for(unsigned j=0;j<20;j++){t->guards[j][1]=0xf000f200;t->guards[j][2]=0x40000050;}
 assert(mt76_rf_cal_admit(t,op));
}
static void rf_cal_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault<=103){if(fault==20)m->rf_trim.complete=false;else rf_trim_fault(m,fault);}
 if(fault==104)m->rf_cal_mode=false;
 if(fault==105)m->rf_cal_active=false;
 if(fault==106)m->rf_cal.attempted=false;
 if(fault==107)m->rf_cal.complete=true;
 if(fault==108)m->rf_cal.operations++;
 if(fault==109)m->rf_cal.reads++;
 if(fault==110)m->rf_cal.exchanges++;
 if(fault==111)m->rf_cal.acks++;
 if(fault==112)m->rf_cal.observed++;
 if(fault==113)m->rf_cal_submitted++;
}
static void test_wifi_rf_cal(void){
 for(unsigned op=0;op<70;op++)for(unsigned fault=0;fault<((op==0 || op==3 || op==66 || op==69)?117u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};
  uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];struct xhci_device *d=&xhci.devices[0];rf_cal_fixture(d,op);
  struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(op%7==3){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   assert(mt76_rf_cal_packet(&m->rf_cal,op,packet,16)==16);
   rf_cal_fault(m,fault);
   if(fault==114)packet[4]^=1;
   if(fault==115)events[0].status=6u<<24;
   if(fault==116)events[1].status=6u<<24;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_cal_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}}
   assert(wifi_rf_cal_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_cal_submitted==op+1);assert(wifi_rf_cal_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=115)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;
   events[0]=control_event(0x9020,fault>=115?6:1,0);
   uint32_t address=mt76_rf_cal_guard_address(op),value=0;rf_cal_fault(m,fault);if(fault==114)address++;
   assert(wifi_rf_cal_read(d,address,&value)==!fault);
   if(!fault){assert(m->rf_cal_submitted==op+1);assert(!wifi_rf_cal_read(d,address,&value));}
   else if(fault>=115)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!d->ep0_enqueue);
  }
 }
 reset_test();assert(!xhci_wifi_capture_rf_cal());
 puts("xhci RF DAC/VCO: PASS all70 operations,113 prerequisite/state faults, every packet bit, no replay and quarantine");
}

static void rf_wait_fixture(struct xhci_device *d,unsigned op){
 rf_cal_fixture(d,69);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_cal.complete=true;m->rf_cal.operations=70;m->rf_cal.reads=60;m->rf_cal.words[9][2]=176;m->rf_cal_submitted=70;
 assert(mt76_rf_cal_pending_profile_valid(&m->rf_cal));
 m->rf_wait_mode=m->rf_wait_active=true;m->rf_wait_submitted=op;
 unsigned q=op/7,n=op%7,ex=q+(n>3);struct mt76_rf_wait *t=&m->rf_wait;
 *t=(struct mt76_rf_wait){.attempted=true,.operations=op,.reads=q*6+(n<3?n:3)+(n>4?n-4:0),.exchanges=ex,.received=ex?16:-1,.waits=q+1};
 for(unsigned j=0;j<=q;j++)t->delay_us+=mt76_rf_wait_delay(j);
 m->rf_wait_delays=t->waits;
 for(unsigned j=0;j<ex;j++){t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_rf_wait_sequence(j)<<16);t->words[j][1]=0x80000004;t->words[j][2]=176;}
 for(unsigned j=0;j<12;j++){t->guards[j][1]=0xf000f200;t->guards[j][2]=0x40000050;}
 assert(mt76_rf_wait_admit(t,op));
}
static void rf_wait_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault<=113){if(fault==107)m->rf_cal.complete=false;else rf_cal_fault(m,fault);}
 if(fault==114)m->rf_wait_mode=false;
 if(fault==115)m->rf_wait_active=false;
 if(fault==116)m->rf_wait.attempted=false;
 if(fault==117)m->rf_wait.complete=true;
 if(fault==118)m->rf_wait.operations++;
 if(fault==119)m->rf_wait.reads++;
 if(fault==120)m->rf_wait.exchanges++;
 if(fault==121)m->rf_wait.waits++;
 if(fault==122)m->rf_wait.delay_us++;
 if(fault==123)m->rf_wait.first_clear++;
 if(fault==124)m->rf_wait_submitted++;
 if(fault==125)m->rf_wait_delays++;
}
static void test_wifi_rf_wait(void){
 for(unsigned op=0;op<42;op++)for(unsigned fault=0;fault<((op==0 || op==3 || op==38 || op==41)?129u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};
  uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];struct xhci_device *d=&xhci.devices[0];rf_wait_fixture(d,op);
  struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(op%7==3){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   assert(mt76_rf_wait_packet(&m->rf_wait,op,packet,16)==16);
   rf_wait_fault(m,fault);
   if(fault==126)packet[4]^=1;
   if(fault==127)events[0].status=6u<<24;
   if(fault==128)events[1].status=6u<<24;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_wait_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}}
   assert(wifi_rf_wait_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_wait_submitted==op+1);assert(wifi_rf_wait_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=127)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;
   events[0]=control_event(0x9020,fault>=127?6:1,0);
   uint32_t address=mt76_rf_wait_guard_address(op),value=0;rf_wait_fault(m,fault);if(fault==126)address++;
   assert(wifi_rf_wait_read(d,address,&value)==!fault);
   if(!fault){assert(m->rf_wait_submitted==op+1);assert(!wifi_rf_wait_read(d,address,&value));}
   else if(fault>=127)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!d->ep0_enqueue);
  }
 }
 reset_test();assert(!xhci_wifi_capture_rf_cal());
 puts("xhci RF delayed VCO: PASS all42 operations,125 prerequisite/state faults, every packet bit, no replay and quarantine");
}
static void test_wifi_vco_ready(void){
 for(unsigned op=0;op<42;op++)for(unsigned fault=0;fault<((op==0 || op==3 || op==38 || op==41)?132u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};
  uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];struct xhci_device *d=&xhci.devices[0];rf_wait_fixture(d,op);
  d->firmware.mcu.vco_ready_mode=d->firmware.mcu.channel_observe_mode=d->firmware.mcu.channel_state_mode=true;d->firmware.mcu.rf_cal.words[9][2]=48;
  struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(op%7==3){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   assert(mt76_rf_wait_packet(&m->rf_wait,op,packet,16)==16);
   rf_wait_fault(m,fault);
   if(fault==126)m->vco_ready_mode=false;
   if(fault==127)m->channel_observe_mode=false;
   if(fault==128)m->channel_state_mode=false;
   if(fault==129)packet[4]^=1;
   if(fault==130)events[0].status=6u<<24;
   if(fault==131)events[1].status=6u<<24;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_rf_wait_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}}
   assert(wifi_rf_wait_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->rf_wait_submitted==op+1);assert(wifi_rf_wait_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=130)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;
   events[0]=control_event(0x9020,fault>=130?6:1,0);
   uint32_t address=mt76_rf_wait_guard_address(op),value=0;rf_wait_fault(m,fault);if(fault==126)m->vco_ready_mode=false;
   if(fault==127)m->channel_observe_mode=false;
   if(fault==128)m->channel_state_mode=false;
   if(fault==129)address++;
   assert(wifi_rf_wait_read(d,address,&value)==!fault);
   if(!fault){assert(m->rf_wait_submitted==op+1);assert(!wifi_rf_wait_read(d,address,&value));}
   else if(fault>=130)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!d->ep0_enqueue);
  }
 }
 reset_test();assert(!xhci_wifi_capture_vco_ready());
 puts("xhci RF early-clear VCO: PASS all42 operations,128 prerequisite/state/mode faults, every packet bit, no replay and quarantine");
}

static void test_wifi_rf_wait_delays(void){
 for(unsigned q=0;q<6;q++)for(unsigned fault=0;fault<9;fault++){
  reset_test();recovery_delay_ok=true;struct xhci_device *d=&xhci.devices[0];rf_wait_fixture(d,q*7);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct mt76_rf_wait *t=&m->rf_wait;
  t->waits--;t->delay_us-=mt76_rf_wait_delay(q);m->rf_wait_delays--;unsigned us=mt76_rf_wait_delay(q);rf_wait_expected_delay=us;
  if(fault==1)us++;
  if(fault==2)t->waits++;
  if(fault==3)m->rf_wait_delays++;
  if(fault==4)m->rf_wait_submitted++;
  if(fault==5)m->rf_cal.words[9][2]=48;
  if(fault==6)m->rf_wait_active=false;
  if(fault==7)t->delay_us++;
  if(fault==8)recovery_delay_ok=false;
  unsigned submitted=m->rf_wait_delays;
  assert(wifi_rf_wait_delay(d,us)==!fault);
  if(!fault){assert(m->rf_wait_delays==submitted+1);assert(!wifi_rf_wait_delay(d,us));}
  else if(fault==8)assert(m->failed && !freed && m->rf_wait_delays==submitted+1);
  else assert(m->rf_wait_delays==submitted && !m->failed);
 }
 reset_test();recovery_delay_ok=true;puts("xhci delayed VCO: PASS every fixed wait boundary, wrong duration/proof/order refusal, no replay and timer-failure quarantine");
}
static void test_wifi_vco_ready_delays(void){
 for(unsigned q=0;q<6;q++){
  reset_test();recovery_delay_ok=true;struct xhci_device *d=&xhci.devices[0];rf_wait_fixture(d,q*7);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->vco_ready_mode=m->channel_observe_mode=m->channel_state_mode=true;m->rf_cal.words[9][2]=48;
  m->rf_wait.waits--;m->rf_wait.delay_us-=mt76_rf_wait_delay(q);m->rf_wait_delays--;rf_wait_expected_delay=mt76_rf_wait_delay(q);
  assert(wifi_rf_wait_delay(d,rf_wait_expected_delay));assert(!wifi_rf_wait_delay(d,rf_wait_expected_delay));
 }
 reset_test();recovery_delay_ok=true;puts("xhci early-clear VCO delays: PASS all six waits retained, no replay");
}
static void path_fixture(struct xhci_device *d,unsigned op){
 rf_wait_fixture(d,41);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->rf_wait.complete=true;m->rf_wait.operations=42;m->rf_wait.reads=36;m->rf_wait.first_clear=1;
 for(unsigned q=0;q<6;q++)m->rf_wait.words[q][2]=48;
 m->rf_wait_submitted=42;assert(mt76_rf_wait_clear_profile_valid(&m->rf_wait));
 m->path_mode=m->path_active=true;m->path_submitted=op;
 struct mt76_path *t=&m->path;*t=(struct mt76_path){.attempted=true,.operations=op};
 const uint32_t initial[]={0x21418,0xabcdef03};
 for(unsigned i=0;i<2;i++){
  unsigned done=op>=9*(i+1)?9:op>9*i?op-9*i:0;t->before[i]=initial[i];t->after[i]=mt76_path_value(i,initial[i]);
  if(done>4)t->writes++;
  if(done>5)t->verified++;
 }
 t->reads=op-t->writes;
 for(unsigned q=0;q<4;q++){t->guards[q][1]=0xf000f200;t->guards[q][2]=0x40000050;}
}
static void path_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault<=125){if(fault==117)m->rf_wait.complete=false;else rf_wait_fault(m,fault);}
 if(fault==126)m->path_mode=false;
 if(fault==127)m->path_active=false;
 if(fault==128)m->path.attempted=false;
 if(fault==129)m->path.complete=true;
 if(fault==130)m->path.operations++;
 if(fault==131)m->path.reads++;
 if(fault==132)m->path.writes++;
 if(fault==133)m->path.verified++;
 if(fault==134)m->path_submitted++;
}
static void test_wifi_path(void){
 for(unsigned op=0;op<18;op++)for(unsigned fault=0;fault<((op==0 || op==4 || op==13 || op==17)?138u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[105]={0},events[105]={0};uint8_t buffer[4096]={0},data[4]={0};
  struct xhci_device *d=&xhci.devices[0];path_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==137?6:1,0);
  bool write;uint32_t a;assert(mt76_path_request(op,&write,&a));unsigned step=op%9,i=op/9;
  uint32_t v=write?mt76_path_value(i,m->path.before[i]):step==3?m->path.before[i]:step==5?m->path.after[i]:step<3?m->path.guards[i*2][step]:m->path.guards[i*2+1][step-6];
  if(write)for(unsigned b=0;b<4;b++)data[b]=(uint8_t)(v>>(8*b));else{trim_reply_device=d;trim_reply_value=v;}
  if(!fault){
   assert(!wifi_path_transfer(d,op,write,a,data,3));
   if(write)for(unsigned bit=0;bit<32;bit++){data[bit/8]^=1u<<(bit%8);assert(!wifi_path_transfer(d,op,write,a,data,4));data[bit/8]^=1u<<(bit%8);}
  }
  path_fault(m,fault);if(fault==135)a++;if(fault==136)write=!write;
  assert(wifi_path_transfer(d,op,write,a,data,4)==!fault);
  if(!fault){assert(m->path_submitted==op+1);assert(!wifi_path_transfer(d,op,write,a,data,4));for(unsigned b=0;b<4;b++)assert(!buffer[b]);}
  else if(fault==137)assert(d->ep0_quarantined && m->failed && !freed);
  else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_path());puts("xhci baseband path: PASS all18 fixed transfers,134 prerequisite/state faults, every write bit, no USB/replay on refusal and quarantine");
}

static void channel_state_fixture(struct xhci_device *d,unsigned op){
 path_fixture(d,17);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->path.complete=true;m->path.operations=18;m->path.reads=16;m->path.before[0]=m->path.after[0]=0x21400;m->path.before[1]=m->path.after[1]=0;m->path_submitted=18;
 assert(mt76_path_exact_profile_valid(&m->path));
 m->channel_state_mode=m->channel_state_active=true;m->channel_state_submitted=op;
 struct mt76_channel_state *t=&m->channel_state;*t=(struct mt76_channel_state){.attempted=true,.reads=op};
 for(unsigned q=0;q<12;q++)t->values[q]=q*0x111111;
 for(unsigned q=0;q<2;q++){t->guards[q][1]=0xf000f200;t->guards[q][2]=0x40000050;}
}
static void channel_state_fault(struct xhci_wifi_mcu *m,unsigned fault){
 if(fault<=134){if(fault==129)m->path.complete=false;else path_fault(m,fault);}
 if(fault==135)m->channel_state_mode=false;
 if(fault==136)m->channel_state_active=false;
 if(fault==137)m->channel_state.attempted=false;
 if(fault==138)m->channel_state.complete=true;
 if(fault==139)m->channel_state.reads++;
 if(fault==140)m->channel_state_submitted++;
 if(fault==141)m->path.before[0]^=1;
 if(fault==142)m->path.after[1]=1;
 if(fault==143)m->path.guards[3][2]=1;
 if(fault==144)m->path.verified--;
}
static void test_wifi_channel_state(void){
 for(unsigned op=0;op<18;op++)for(unsigned fault=0;fault<((op==0 || op==3 || op==17)?147u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[105]={0},events[105]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];channel_state_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==146?6:1,0);
  uint32_t a=mt76_channel_state_request(op),v=0;trim_reply_device=d;trim_reply_value=op<3?m->channel_state.guards[0][op]:op>=15?m->channel_state.guards[1][op-15]:m->channel_state.values[op-3];
  channel_state_fault(m,fault);if(fault==145)a++;
  assert(wifi_channel_state_read(d,a,&v)==!fault);
  if(!fault){assert(m->channel_state_submitted==op+1 && d->firmware.control_request==7);assert(!wifi_channel_state_read(d,a,&v));for(unsigned b=0;b<4;b++)assert(!buffer[b]);}
  else if(fault==146)assert(d->ep0_quarantined && m->failed && !freed);
  else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_channel_state());puts("xhci channel prerequisite inventory: PASS all18 fixed reads,144 prerequisite/state faults, no USB/replay on refusal and quarantine");
}

static void test_wifi_channel_observe(void){
 for(unsigned op=0;op<18;op++)for(unsigned fault=0;fault<((op==0 || op==3 || op==17)?149u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[105]={0},events[105]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];channel_state_fixture(d,op);d->firmware.mcu.channel_observe_mode=true;d->firmware.mcu.channel_state.raw_ibi9=true;
  d->firmware.mcu.channel_state.values[8]=UINT32_MAX;struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==148?6:1,0);
  uint32_t a=mt76_channel_state_request(op),v=0;trim_reply_device=d;trim_reply_value=op<3?m->channel_state.guards[0][op]:op>=15?m->channel_state.guards[1][op-15]:m->channel_state.values[op-3];
  channel_state_fault(m,fault);if(fault==145)m->channel_observe_mode=false;if(fault==146)m->channel_state.raw_ibi9=false;if(fault==147)a++;
  assert(wifi_channel_state_read(d,a,&v)==!fault);
  if(!fault){assert(m->channel_state_submitted==op+1 && d->firmware.control_request==7);assert(!wifi_channel_state_read(d,a,&v));for(unsigned b=0;b<4;b++)assert(!buffer[b]);}
  else if(fault==148)assert(d->ep0_quarantined && m->failed && !freed);
  else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_channel_observe());puts("xhci IBI9 channel observation: PASS all18 fixed reads,146 prerequisite/state/policy faults, no USB/replay on refusal and quarantine");
}

static void test_wifi_vco_ready_inventory_ownership(void){
 for(unsigned op=0;op<18;op++){
  reset_test();struct xhci_device *d=&xhci.devices[0];channel_state_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->channel_observe_mode=m->vco_ready_mode=m->channel_state.raw_ibi9=true;m->rf_cal.words[9][2]=48;
  assert(wifi_channel_state_owned(d));m->vco_ready_mode=false;assert(!wifi_channel_state_owned(d));
  m->vco_ready_mode=true;m->rf_wait.complete=false;assert(!wifi_channel_state_owned(d));
 }
 reset_test();puts("xhci early-clear inventory: PASS all18 ownership positions require full delayed-read/path proof and explicit mode");
}
static void usb_cycle_fixture(struct xhci_device *d,unsigned op){
 channel_state_fixture(d,17);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->vco_ready_mode=m->channel_observe_mode=true;
 m->channel_state.complete=m->channel_state.raw_ibi9=true;m->channel_state.reads=m->channel_state_submitted=18;
 const uint32_t values[]={0,0x583f,2,0x21400,0,4,0xffe4,0x601,0xffffffff,0x2f2f1b1b,0x640,0xc00020};
 for(unsigned i=0;i<12;i++)m->channel_state.values[i]=values[i];
 assert(mt76_channel_observe_exact_profile_valid(&m->channel_state));
 m->usb_cycle_mode=m->usb_cycle_active=true;m->usb_cycle_submitted=op;
 m->usb_cycle=(struct mt76_usb_cycle){.attempted=true,.operations=op,.writes=op>4,.verified=op>5,.reads=op-(op>4)};
 m->usb_cycle.after[0]=30;
 for(unsigned i=0;i<2;i++){m->usb_cycle.guards[i][1]=0xf000f200;m->usb_cycle.guards[i][2]=0x40000050;}
}
static void test_wifi_usb_cycle(void){
 for(unsigned op=0;op<9;op++)for(unsigned fault=0;fault<159;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[105]={0},events[105]={0};uint8_t buffer[4096]={0},data[4]={0};
  struct xhci_device *d=&xhci.devices[0];usb_cycle_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==158?6:1,0);
  bool write;uint32_t a;assert(mt76_usb_cycle_request(op,&write,&a));
  uint32_t v=write?30:op==3?0:op==5?30:op<3?m->usb_cycle.guards[0][op]:m->usb_cycle.guards[1][op-6];
  if(write)data[0]=30;else{trim_reply_device=d;trim_reply_value=v;}
  if(fault<=144){if(fault==138)m->channel_state.complete=false;else channel_state_fault(m,fault);}
  if(fault==145)m->usb_cycle_mode=false;
  if(fault==146)m->usb_cycle_active=false;
  if(fault==147)m->vco_ready_mode=false;
  if(fault==148)m->channel_observe_mode=false;
  if(fault==149)m->channel_state.raw_ibi9=false;
  if(fault==150)m->channel_state_submitted++;
  if(fault==151)m->channel_state.complete=false;
  if(fault==152)m->usb_cycle.operations++;
  if(fault==153)m->usb_cycle_submitted++;
  if(fault==154)m->usb_cycle.complete=true;
  if(fault==155)a++;
  if(fault==156)write=!write;
  if(fault==157){if(op>=4)m->usb_cycle.before[0]=1;else m->channel_state.values[0]=1;}
  bool ok=wifi_usb_cycle_transfer(d,op,write,a,data,4);if(ok!=!fault)fprintf(stderr,"usb-cycle op=%u fault=%u ok=%u\n",op,fault,ok);assert(ok==!fault);
  if(!fault){assert(m->usb_cycle_submitted==op+1);assert(!wifi_usb_cycle_transfer(d,op,write,a,data,4));}
  else if(fault==158)assert(d->ep0_quarantined && m->failed && !freed);
  else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_usb_cycle());puts("xhci USB cycle: PASS all9 transfers,157 prerequisite/state/profile faults, no USB on refusal, no replay and quarantine");
}
static void bw_observe_fixture(struct xhci_device *d,unsigned op){
 usb_cycle_fixture(d,8);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->usb_cycle.complete=true;m->usb_cycle.operations=m->usb_cycle_submitted=9;m->usb_cycle.reads=8;
 assert(mt76_usb_cycle_exact_profile_valid(&m->usb_cycle));
 m->bw_observe_mode=m->bw_observe_active=true;m->bw_observe_submitted=op;
 m->bw_observe=(struct mt76_bw_observe){.attempted=true,.operations=op,.reads=op-(op>3),.exchanges=op>3,.received=op>3?16:-1,.words={0x4a0f0008,1,2,3}};
 for(unsigned j=0;j<2;j++){m->bw_observe.guards[j][1]=0xf000f200;m->bw_observe.guards[j][2]=0x40000050;}
}
static void test_wifi_bw_observe(void){
 for(unsigned op=0;op<7;op++)for(unsigned fault=0;fault<161;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];bw_observe_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct xhci_wifi_firmware *f=&d->firmware;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(fault<=144){if(fault==138)m->channel_state.complete=false;else channel_state_fault(m,fault);}
  if(fault==145)m->bw_observe_mode=false;
  if(fault==146)m->bw_observe_active=false;
  if(fault==147)m->usb_cycle.complete=false;
  if(fault==148)m->usb_cycle.after[0]^=1;
  if(fault==149)m->usb_cycle.before[0]^=1;
  if(fault==150)m->usb_cycle.guards[1][2]=1;
  if(fault==151)m->usb_cycle_submitted++;
  if(fault==152)m->bw_observe_submitted++;
  if(fault==153)m->bw_observe.operations++;
  if(fault==154)m->bw_observe.reads++;
  if(fault==155)m->bw_observe.complete=true;
  if(fault==156)m->usb_cycle_mode=false;
  if(fault==157)m->vco_ready_mode=false;
  if(op==3){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   assert(mt76_bw_observe_packet(packet,16)==16);
   if(fault==158)packet[4]^=1;
   if(fault==159)events[0].status=6u<<24;
   if(fault==160)events[1].status=6u<<24;
   if(!fault)for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_bw_observe_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}
   assert(wifi_bw_observe_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault)assert(wifi_bw_observe_exchange(d,packet,16,reply,1024)==-1);
   else if(fault>=159)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;events[0]=control_event(0x9020,fault>=159?6:1,0);
   uint32_t a=mt76_bw_observe_guard_address(op),v=0;if(fault==158)a++;
   assert(wifi_bw_observe_read(d,a,&v)==!fault);
   if(!fault)assert(!wifi_bw_observe_read(d,a,&v));
   else if(fault>=159)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!d->ep0_enqueue);
  }
 }
 reset_test();assert(!xhci_wifi_capture_bw_observe());puts("xhci bandwidth observation: PASS all7 positions,157 prerequisite/state faults, every packet bit, no replay/refused USB and quarantine");
}
static void bbp20_fixture(struct xhci_device *d,unsigned op){
 bw_observe_fixture(d,6);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->bw_observe.complete=true;m->bw_observe.operations=m->bw_observe_submitted=7;m->bw_observe.reads=6;
 m->bw_observe.words[1]=2;m->bw_observe.words[2]=0;m->bw_observe.words[3]=0x4a0f0008;
 assert(mt76_bw_observe_exact_profile_valid(&m->bw_observe));
 m->bbp20_mode=m->bbp20_active=true;m->bbp20_submitted=op;m->bbp20=(struct mt76_bbp20){.attempted=true,.operations=op};
 for(unsigned i=0;i<5;i++){unsigned done=op>=9*(i+1)?9:op>9*i?op-9*i:0;m->bbp20.before[i]=mt76_bbp20_initial(i);m->bbp20.after[i]=mt76_bbp20_value(i,m->bbp20.before[i]);if(done>4)m->bbp20.writes++;if(done>5)m->bbp20.verified++;}
 m->bbp20.reads=op-m->bbp20.writes;
 for(unsigned j=0;j<10;j++){m->bbp20.guards[j][1]=0xf000f200;m->bbp20.guards[j][2]=0x40000050;}
}
static void test_wifi_bbp20(void){
 for(unsigned op=0;op<45;op++)for(unsigned fault=0;fault<167;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[105]={0},events[105]={0};uint8_t buffer[4096]={0},data[4]={0};
  struct xhci_device *d=&xhci.devices[0];bbp20_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==166?6:1,0);
  bool write;uint32_t a;assert(mt76_bbp20_request(op,&write,&a));
  unsigned step=op%9,index=op/9;uint32_t v=write?mt76_bbp20_value(index,m->bbp20.before[index]):step==3?m->bbp20.before[index]:step==5?m->bbp20.after[index]:step<3?m->bbp20.guards[2*index][step]:m->bbp20.guards[2*index+1][step-6];
  if(write){for(unsigned j=0;j<4;j++)data[j]=(uint8_t)(v>>(8*j));}else{trim_reply_device=d;trim_reply_value=v;}
  if(fault<=144){if(fault==138)m->channel_state.complete=false;else channel_state_fault(m,fault);}
  if(fault==145)m->bbp20_mode=false;
  if(fault==146)m->bbp20_active=false;
  if(fault==147)m->vco_ready_mode=false;
  if(fault==148)m->channel_observe_mode=false;
  if(fault==149)m->channel_state.raw_ibi9=false;
  if(fault==150)m->channel_state_submitted++;
  if(fault==151)m->channel_state.complete=false;
  if(fault==152)m->bbp20.operations++;
  if(fault==153)m->bbp20_submitted++;
  if(fault==154)m->bbp20.complete=true;
  if(fault==155)a++;
  if(fault==156)write=!write;
  if(fault==157){if(op%9>=4)m->bbp20.before[op/9]^=1;else m->channel_state.values[0]=1;}
  if(fault>=158 && fault<=161)m->bw_observe.words[fault-158]^=1;
  if(fault==162)m->bw_observe.complete=false;
  if(fault==163)m->bw_observe_submitted++;
  if(fault==164)m->bw_observe_mode=false;
  if(fault==165)m->usb_cycle.complete=false;
  bool ok=wifi_bbp20_transfer(d,op,write,a,data,4);if(ok!=!fault)fprintf(stderr,"bbp20 op=%u fault=%u ok=%u\n",op,fault,ok);assert(ok==!fault);
  if(!fault){assert(m->bbp20_submitted==op+1);assert(!wifi_bbp20_transfer(d,op,write,a,data,4));}
  else if(fault==166)assert(d->ep0_quarantined && m->failed && !freed);
  else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_bbp20());puts("xhci BBP20: PASS all45 transfers,165 prerequisite/state/profile faults, no USB on refusal, no replay and quarantine");
}
static void channel_probe_fixture(struct xhci_device *d,unsigned op){
 bbp20_fixture(d,44);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->bbp20.complete=true;m->bbp20.operations=m->bbp20_submitted=45;m->bbp20.reads=40;
 assert(mt76_bbp20_exact_profile_valid(&m->bbp20));
 unsigned ex=op<11?0:(op-11)/7+((op-11)%7>3);m->channel_probe_mode=m->channel_probe_active=true;m->channel_probe_submitted=op;
 m->channel_probe=(struct mt76_channel_probe){.attempted=true,.operations=op,.reads=op-ex,.exchanges=ex,.received=ex?16:-1};
 for(unsigned j=0;j<32;j++){m->channel_probe.guards[j][1]=0xf000f200;m->channel_probe.guards[j][2]=0x40000050;}
 for(unsigned q=0;q<15;q++){m->channel_probe.words[q][0]=m->channel_probe.words[q][3]=0x4a000008|((q+1)<<16);m->channel_probe.words[q][1]=mt76_channel_probe_rf_address(q);m->channel_probe.words[q][2]=q;}
 assert(mt76_channel_probe_admit(&m->channel_probe,op));
}
static void test_wifi_channel_probe(void){
 for(unsigned op=0;op<116;op++)for(unsigned fault=0;fault<((op==0 || op==14 || op==115)?164u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];channel_probe_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct xhci_wifi_firmware *f=&d->firmware;bool command;uint32_t a;assert(mt76_channel_probe_request(op,&command,&a));
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(fault<=144){if(fault==138)m->channel_state.complete=false;else channel_state_fault(m,fault);}
  if(fault==145)m->channel_probe_mode=false;
  if(fault==146)m->channel_probe_active=false;
  if(fault==147)m->bbp20.complete=false;
  if(fault==148)m->bbp20.before[0]^=1;
  if(fault==149)m->bbp20.after[4]^=1;
  if(fault==150)m->bbp20.guards[9][2]=1;
  if(fault==151)m->bbp20_submitted++;
  if(fault==152)m->channel_probe.operations++;
  if(fault==153)m->channel_probe.reads++;
  if(fault==154)m->channel_probe.exchanges++;
  if(fault==155)m->channel_probe_submitted++;
  if(fault==156)m->channel_probe.complete=true;
  if(fault==157)m->bbp20_mode=false;
  if(fault==158)m->bw_observe_submitted++;
  if(fault==159)m->bw_observe.words[2]=1;
  if(fault==160)m->channel_probe.attempted=false;
  if(command){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   uint8_t payload[8]={0};for(unsigned j=0;j<4;j++)payload[j]=(uint8_t)(a>>(8*j));assert(mt76_mcu_encode(10,(op-11)/7+1,payload,8,packet,16)==16);
   if(fault==161)packet[4]^=1;
   if(fault==162)events[0].status=6u<<24;
   if(fault==163)events[1].status=6u<<24;
   if(!fault)for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_channel_probe_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}
   assert(wifi_channel_probe_exchange(d,packet,16,reply,1024)==(!fault?16:-1));if(!fault)assert(wifi_channel_probe_exchange(d,packet,16,reply,1024)==-1);
   else if(fault>=162)assert(d->ep0_quarantined && f->failed && !freed);else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;events[0]=control_event(0x9020,fault>=162?6:1,0);uint32_t v=0;if(fault==161)a++;
   assert(wifi_channel_probe_read(d,a,&v)==!fault);if(!fault)assert(!wifi_channel_probe_read(d,a,&v));else if(fault>=162)assert(d->ep0_quarantined && f->failed && !freed);else assert(!d->ep0_enqueue);
  }
 }
 reset_test();assert(!xhci_wifi_capture_channel_probe());puts("xhci channel prerequisites: PASS116 positions,160 ownership/state faults, every packet bit, refused USB/no replay/quarantine");
}

static void band2g_fixture(struct xhci_device *d,unsigned op){
 channel_probe_fixture(d,115);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->channel_probe.complete=true;m->channel_probe.operations=m->channel_probe_submitted=116;m->channel_probe.reads=101;
 const uint32_t mac[]={0,0,0x6c6c6c6c,0xc9540000,1};for(unsigned i=0;i<5;i++)m->channel_probe.mac[i]=mac[i];
 for(unsigned i=0;i<15;i++)m->channel_probe.words[i][2]=i==2?51:0;
 assert(mt76_channel_probe_exact_profile_valid(&m->channel_probe));
 unsigned q=op/7,n=op%7,ex=q+(n>3),acks=ex<70?ex:70,obs=ex-acks;
 m->band2g_mode=m->band2g_active=true;m->band2g_submitted=op;
 struct mt76_rf_table *t=&m->band2g;*t=(struct mt76_rf_table){.attempted=true,.operations=op,.reads=op-ex,.exchanges=ex,.acks=acks,.observed=obs,.equal=obs,.received=ex?16:-1};
 for(unsigned i=0;i<280;i++){t->guards[i][1]=0xf000f200;t->guards[i][2]=0x40000050;}
 for(unsigned i=0;i<70;i++)t->values[i]=mt76_rf_band2g_value(i);
 for(unsigned i=0;i<140;i++){t->words[i][0]=t->words[i][3]=0x4a000008|(mt76_rf_band2g_sequence(i)<<16);t->words[i][1]=mt76_rf_band2g_address(i%70);t->words[i][2]=mt76_rf_band2g_value(i%70);}
 if(op<980)assert(mt76_rf_band2g_admit(t,op));else{t->complete=true;assert(mt76_rf_band2g_exact_profile_valid(t));}
}
static void band2g_fault(struct xhci_wifi_mcu *m,unsigned f){
 if(f<=144){if(f==138)m->channel_state.complete=false;else channel_state_fault(m,f);}
 if(f==145)m->band2g_mode=false;
 if(f==146)m->band2g_active=false;
 if(f==147)m->channel_probe_mode=false;
 if(f==148)m->channel_probe_active=false;
 if(f==149)m->channel_probe.complete=false;
 if(f==150)m->channel_probe.operations++;
 if(f==151)m->channel_probe_submitted++;
 if(f==152)m->channel_probe.mac[0]=1;
 if(f==153)m->channel_probe.mac[4]=0;
 if(f==154)m->channel_probe.words[0][2]=1;
 if(f==155)m->channel_probe.words[14][0]^=1;
 if(f==156)m->channel_probe.guards[31][2]^=1;
 if(f==157)m->bbp20.complete=false;
 if(f==158)m->bbp20_submitted++;
 if(f==159)m->bbp20.after[4]^=1;
 if(f==160)m->band2g.operations++;
 if(f==161)m->band2g_submitted++;
 if(f==162)m->band2g.complete=true;
}
static void test_wifi_band2g(void){
 for(unsigned op=0;op<980;op++)for(unsigned fault=0;fault<((op==0 || op==3 || op==979)?166u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];band2g_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct xhci_wifi_firmware *f=&d->firmware;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(fault<=162)band2g_fault(m,fault);
  if(op%7==3){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   assert(mt76_rf_band2g_packet(op,packet,16)==16);
   if(fault==163)packet[4]^=1;
   if(fault==164)events[0].status=6u<<24;
   if(fault==165)events[1].status=6u<<24;
   if(!fault)for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_band2g_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}
   int result=wifi_band2g_exchange(d,packet,16,reply,1024);assert(result==(!fault?16:-1));if(!fault)assert(wifi_band2g_exchange(d,packet,16,reply,1024)==-1);
   else if(fault>=164)assert(d->ep0_quarantined && f->failed && !freed);else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   uint32_t a=mt76_rf_band2g_guard_address(op);d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;events[0]=control_event(0x9020,fault>=164?6:1,0);uint32_t v=0;
  if(fault==163)a++;
   assert(wifi_band2g_read(d,a,&v)==!fault);if(!fault)assert(!wifi_band2g_read(d,a,&v));else if(fault>=164)assert(d->ep0_quarantined && f->failed && !freed);else assert(!d->ep0_enqueue);
  }
 }
 for(unsigned op=0;op<18;op++)for(unsigned fault=0;fault<11;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},events[105]={0};uint8_t buf[64]={0},data[4]={0};struct xhci_device *d=&xhci.devices[0];band2g_fixture(d,980);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->band_mac_active=true;m->band_mac_submitted=op;unsigned n=op%9,i=op/9,writes=i+(n>4),verified=i+(n>5);m->band_mac=(struct mt76_band_mac){.attempted=true,.operations=op,.reads=op-writes,.writes=writes,.verified=verified};
  for(unsigned j=0;j<4;j++){m->band_mac.guards[j][1]=0xf000f200;m->band_mac.guards[j][2]=0x40000050;}
  m->band_mac.after[0]=0x50007;m->band_mac.after[1]=0x3e0002;
  bool write;uint32_t a;assert(mt76_band_mac_request(op,&write,&a));uint32_t value=mt76_band_mac_value(i,0);if(write)for(unsigned j=0;j<4;j++)data[j]=(uint8_t)(value>>(8*j));
  d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buf;d->descriptor_buffer_phys=(uintptr_t)buf;events[0]=control_event(0x9020,fault==10?6:1,0);xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(fault==1)m->band_mac_active=false;
  if(fault==2)m->band2g.complete=false;
  if(fault==3)m->band2g.values[69]^=1;
  if(fault==4)m->band2g.guards[279][1]=0;
  if(fault==5)m->band2g_submitted++;
  if(fault==6)m->band_mac.operations++;
  if(fault==7)a++;
  if(fault==8)write=!write;
  if(fault==9)m->band_mac.complete=true;
  bool ok=wifi_band_mac_transfer(d,op,write,a,data,4);if(ok!=!fault)fprintf(stderr,"band MAC op=%u fault=%u ok=%u\n",op,fault,ok);assert(ok==!fault);
  if(!fault)assert(!wifi_band_mac_transfer(d,op,write,a,data,4));else if(fault==10)assert(d->ep0_quarantined && m->failed && !freed);else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_band2g());puts("xhci band2g: PASS980 RF and18 MAC positions,162 prerequisite/state faults, every command bit, refusal/no replay/quarantine");
}

static void synth1_fixture(struct xhci_device *d,unsigned op){
 band2g_fixture(d,980);struct xhci_wifi_mcu *m=&d->firmware.mcu;
 m->band_mac_active=true;m->band_mac_submitted=18;m->band_mac=(struct mt76_band_mac){.attempted=true,.complete=true,.operations=18,.reads=16,.writes=2,.verified=2,.after={0x50007,0x3e0002}};
 for(unsigned g=0;g<4;g++){m->band_mac.guards[g][1]=0xf000f200;m->band_mac.guards[g][2]=0x40000050;}
 assert(mt76_band_mac_exact_profile_valid(&m->band_mac));
 unsigned ex=op/7+(op%7>3),acks=(ex+1)/3;m->synth1_active=m->synth1_mode=true;m->synth1_submitted=op;
 m->synth1=(struct mt76_synth1){.attempted=true,.operations=op,.reads=op-ex,.exchanges=ex,.acks=acks,.observed=ex-acks,.received=ex?16:-1};
 for(unsigned g=0;g<126;g++){m->synth1.guards[g][1]=0xf000f200;m->synth1.guards[g][2]=0x40000050;}
 for(unsigned q=0;q<63;q++){uint32_t *w=m->synth1.words[q];w[0]=w[3]=0x4a000008|(mt76_synth1_sequence(q)<<16);w[1]=mt76_synth1_address(q/3);w[2]=q%3?mt76_synth1_value(q/3,mt76_synth1_initial(q/3)):mt76_synth1_initial(q/3);}
 assert(mt76_synth1_admit(&m->synth1,op));
}
static void synth1_fault(struct xhci_wifi_mcu *m,unsigned f){
 if(f<=162){if(f==162)m->band2g.complete=false;else band2g_fault(m,f);}
 if(f==163)m->band_mac_active=false;
 if(f==164)m->band_mac.complete=false;
 if(f==165)m->band_mac.operations++;
 if(f==166)m->band_mac_submitted++;
 if(f==167)m->band_mac.before[0]=1;
 if(f==168)m->band_mac.after[1]^=1;
 if(f==169)m->band_mac.guards[3][2]^=1;
 if(f==170)m->band2g.values[69]^=1;
 if(f==171)m->synth1_mode=false;
 if(f==172)m->synth1_active=false;
 if(f==173)m->synth1.operations++;
 if(f==174)m->synth1_submitted++;
 if(f==175)m->synth1.complete=true;
 if(f==176)m->synth1.attempted=false;
 if(f==177)m->synth1.reads++;
 if(f==178)m->synth1.exchanges++;
 if(f==179)m->synth1.acks++;
 if(f==180)m->synth1.observed++;
 if(f==181)m->band_mac.writes++;
 if(f==182)m->band_mac.verified++;
 if(f==183)m->band2g.guards[279][2]^=1;
}
static void test_wifi_synth1(void){
 for(unsigned op=0;op<441;op++)for(unsigned fault=0;fault<((op==0 || op==3 || op==440)?187u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];synth1_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct xhci_wifi_firmware *f=&d->firmware;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(op%7==3)assert(mt76_synth1_packet(&m->synth1,op,packet,16)==16);
  if(fault<=183)synth1_fault(m,fault);
  if(op%7==3){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   if(fault==184)packet[4]^=1;
   if(fault==185)events[0].status=6u<<24;
   if(fault==186)events[1].status=6u<<24;
   if(!fault)for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_synth1_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}
   int result=wifi_synth1_exchange(d,packet,16,reply,1024);assert(result==(!fault?16:-1));if(!fault)assert(wifi_synth1_exchange(d,packet,16,reply,1024)==-1);
   else if(fault>=185)assert(d->ep0_quarantined && f->failed && !freed);else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   uint32_t a=mt76_synth1_guard_address(op);d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;events[0]=control_event(0x9020,fault>=185?6:1,0);uint32_t v=0;
  if(fault==184)a++;
   assert(wifi_synth1_read(d,a,&v)==!fault);if(!fault)assert(!wifi_synth1_read(d,a,&v));else if(fault>=185)assert(d->ep0_quarantined && f->failed && !freed);else assert(!d->ep0_enqueue);
  }
 }
 reset_test();assert(!xhci_wifi_capture_synth1());puts("xhci synth1: PASS441 positions,183 ownership/state faults, every packet bit, no USB on refusal/no replay/quarantine");
}

static void post_fixture(struct xhci_device *d,unsigned op){
 synth1_fixture(d,440);struct xhci_wifi_mcu *m=&d->firmware.mcu;m->synth1.complete=true;m->synth1.operations=m->synth1_submitted=441;m->synth1.reads=378;assert(mt76_synth1_exact_profile_valid(&m->synth1));
 unsigned ex=op/7+(op%7>3),acks=ex<19?ex:19,obs=ex-acks;m->post_mode=m->post_active=true;m->post_submitted=op;struct mt76_rf_table *t=&m->post;
 *t=(struct mt76_rf_table){.attempted=true,.operations=op,.reads=op-ex,.exchanges=ex,.acks=acks,.observed=obs,.equal=obs,.received=ex?16:-1};
 for(unsigned g=0;g<76;g++){t->guards[g][1]=0xf000f200;t->guards[g][2]=0x40000050;}
 for(unsigned q=0;q<38;q++){t->words[q][0]=t->words[q][3]=0x4a000008|(mt76_post_sequence(q)<<16);t->words[q][1]=mt76_post_address(q%19);t->words[q][2]=mt76_post_value(q%19);}
 for(unsigned i=0;i<19;i++)t->values[i]=mt76_post_value(i);
 if(op<266)assert(mt76_post_admit(t,op));else{t->complete=true;assert(mt76_post_exact_profile_valid(t));}
}
static void post_fault(struct xhci_wifi_mcu *m,unsigned f){
 if(f<=183){if(f==175)m->synth1.complete=false;else synth1_fault(m,f);}
 if(f==184)m->post_mode=false;
 if(f==185)m->post_active=false;
 if(f==186)m->synth1.complete=false;
 if(f==187)m->synth1.words[62][2]^=1;
 if(f==188)m->synth1_submitted++;
 if(f==189)m->trim_fields.nic0^=0x100;
 if(f==190)m->post.operations++;
 if(f==191)m->post_submitted++;
 if(f==192)m->post.complete=true;
 if(f==193)m->post.reads++;
 if(f==194)m->post.exchanges++;
 if(f==195)m->post.equal++;
 if(f==196)m->trim_fields.valid=false;
}
static void test_wifi_post(void){
 for(unsigned op=0;op<266;op++)for(unsigned fault=0;fault<((op==0 || op==3 || op==265)?200u:1u);fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];
  struct xhci_device *d=&xhci.devices[0];post_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct xhci_wifi_firmware *f=&d->firmware;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(fault<=196)post_fault(m,fault);
  if(op%7==3){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   assert(mt76_post_packet(op,packet,16)==16);
   if(fault==197)packet[4]^=1;
   if(fault==198)events[0].status=6u<<24;
   if(fault==199)events[1].status=6u<<24;
   if(!fault)for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_post_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}
   int result=wifi_post_exchange(d,packet,16,reply,1024);assert(result==(!fault?16:-1));if(!fault)assert(wifi_post_exchange(d,packet,16,reply,1024)==-1);
   else if(fault>=198)assert(d->ep0_quarantined && f->failed && !freed);else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   uint32_t a=mt76_post_guard_address(op);d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;events[0]=control_event(0x9020,fault>=198?6:1,0);uint32_t v=0;
  if(fault==197)a++;
   assert(wifi_post_read(d,a,&v)==!fault);if(!fault)assert(!wifi_post_read(d,a,&v));else if(fault>=198)assert(d->ep0_quarantined && f->failed && !freed);else assert(!d->ep0_enqueue);
  }
 }
 for(unsigned op=0;op<27;op++)for(unsigned fault=0;fault<11;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},events[105]={0};uint8_t buf[64]={0},data[4]={0};struct xhci_device *d=&xhci.devices[0];post_fixture(d,266);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->post_mac_active=true;m->post_mac_submitted=op;unsigned n=op%9,i=op/9,writes=i+(n>4),verified=i+(n>5);m->post_mac=(struct mt76_post_mac){.attempted=true,.operations=op,.reads=op-writes,.writes=writes,.verified=verified};
  for(unsigned j=0;j<6;j++){m->post_mac.guards[j][1]=0xf000f200;m->post_mac.guards[j][2]=0x40000050;}
  for(unsigned k=0;k<3;k++){m->post_mac.before[k]=mt76_post_mac_initial(k);m->post_mac.after[k]=mt76_post_mac_value(k,m->post_mac.before[k]);}
  bool write;uint32_t a;assert(mt76_post_mac_request(op,&write,&a));uint32_t value=mt76_post_mac_value(i,m->post_mac.before[i]);if(write)for(unsigned j=0;j<4;j++)data[j]=(uint8_t)(value>>(8*j));
  d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buf;d->descriptor_buffer_phys=(uintptr_t)buf;events[0]=control_event(0x9020,fault==10?6:1,0);xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(fault==1)m->post_mac_active=false;
  if(fault==2)m->post.complete=false;
  if(fault==3)m->post.values[18]^=1;
  if(fault==4)m->post.guards[75][1]=0;
  if(fault==5)m->post_submitted++;
  if(fault==6)m->post_mac.operations++;
  if(fault==7)a++;
  if(fault==8)write=!write;
  if(fault==9)m->post_mac.complete=true;
  bool ok=wifi_post_mac_transfer(d,op,write,a,data,4);if(ok!=!fault)fprintf(stderr,"band MAC op=%u fault=%u ok=%u\n",op,fault,ok);assert(ok==!fault);
  if(!fault)assert(!wifi_post_mac_transfer(d,op,write,a,data,4));else if(fault==10)assert(d->ep0_quarantined && m->failed && !freed);else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_post());puts("xhci post: PASS266 RF and27 MAC positions,196 ownership/state/PA faults, all packet bits, refusal/no replay/quarantine");
}

static void gain_fixture(struct xhci_device *d){
 post_fixture(d,266);struct xhci_wifi_mcu *m=&d->firmware.mcu;m->post_mac_active=true;m->post_mac_submitted=27;m->post_mac=(struct mt76_post_mac){.attempted=true,.complete=true,.operations=27,.reads=24,.writes=3,.verified=3};
 for(unsigned j=0;j<3;j++){m->post_mac.before[j]=mt76_post_mac_initial(j);m->post_mac.after[j]=mt76_post_mac_value(j,m->post_mac.before[j]);}
 for(unsigned j=0;j<6;j++){m->post_mac.guards[j][1]=0xf000f200;m->post_mac.guards[j][2]=0x40000050;}
 assert(mt76_post_mac_exact_profile_valid(&m->post_mac));m->gain_mode=m->gain_active=true;
}
static void gain_fault(struct xhci_wifi_mcu *m,unsigned f){
 if(f<=196){if(f==192)m->post.complete=false;else post_fault(m,f);}
 if(f==197)m->gain_mode=false;
 if(f==198)m->gain_active=false;
 if(f==199)m->post_mac.complete=false;
 if(f==200)m->post_mac.before[0]^=1;
 if(f==201)m->post_mac.after[2]^=1;
 if(f==202)m->post_mac_submitted++;
}
static void test_wifi_gain(void){
 const unsigned phases[]={0,1,2,3,4,5,8,9,10,11,12,13,14};
 for(unsigned j=0;j<13;j++)for(unsigned fault=0;fault<208;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};struct xhci_device *d=&xhci.devices[0];gain_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;unsigned phase=phases[j];uint32_t cmd;assert(mt76_rx_fields_command(0x8000a500,0,&cmd));
  m->gain_fields.attempted=true;m->gain_gate=(struct mt76_efuse_map_gate){.phase=phase,.control=0x8000a500,.command=cmd};
  uint32_t value=phase==1 || phase==14?0xf000f200:phase==2?0x40000050:phase==3?0x8000a500:phase==5 || phase==8?cmd&~(1u<<30):0;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==207?6:1,0);
  uint32_t a=phase==0 || phase==13?0x1004:phase==1 || phase==14?0x2000:phase==2?0x208:phase>=9 && phase<=12?0x28+(phase-9)*4:0x24;
  if(phase!=4){trim_reply_device=d;trim_reply_value=value;}
  if(fault<=202)gain_fault(m,fault);
  if(fault==203)m->gain_inventory_active=true;
  if(fault==204)a++;
  if(fault==205)m->gain_gate.pending=true;
  if(fault==206){if(phase==4)cmd^=0x40;else a++;}
  bool ok=phase==4?wifi_gain_fields_write(d,a,cmd):wifi_gain_fields_read(d,a,&value);assert(ok==!fault);
  if(fault==207)assert(d->ep0_quarantined && m->failed && !freed);else if(fault)assert(!d->ep0_enqueue);
 }
 for(unsigned op=0;op<27;op++)for(unsigned fault=0;fault<217;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};struct xhci_device *d=&xhci.devices[0];gain_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->gain_inventory_active=true;m->gain_fields=(struct mt76_rx_fields){.attempted=true,.complete=true,.valid=true,.reads=12,.writes=1,.polls=1,.blocks=1};mt76_rx_gain_decode(10,0x07fd,&m->gain_fields);
  m->gain_gate=(struct mt76_efuse_map_gate){.phase=15,.block=1,.submitted=13,.polls=1};m->gain_gate.core[0]=m->gain_gate.core[1]=0xf000f200;m->gain_gate.dma[0]=0x40000050;m->gain_inventory_submitted=op;m->gain_inventory=(struct mt76_gain_inventory){.attempted=true,.reads=op};for(unsigned g=0;g<2;g++){m->gain_inventory.guards[g][1]=0xf000f200;m->gain_inventory.guards[g][2]=0x40000050;}
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==213?6:1,0);uint32_t a=mt76_gain_inventory_address(op),v=0;
  if(fault<=202)gain_fault(m,fault);
  if(fault==203)m->gain_inventory_active=false;
  if(fault==204)m->gain_fields.valid=false;
  if(fault==205)m->gain_fields.agc8^=1;
  if(fault==206)m->gain_gate.failed=true;
  if(fault==207)m->gain_gate.submitted++;
  if(fault==208)m->gain_inventory.reads++;
  if(fault==209)m->gain_inventory_submitted++;
  if(fault==210)m->gain_inventory.complete=true;
  if(fault==211)a++;
  if(fault==212)m->gain_gate.pending=true;
  if(fault==214)m->gain_gate.mac[0]=1;
  if(fault==215)m->gain_gate.core[1]^=1;
  if(fault==216)m->gain_gate.dma[0]^=1;
  bool ok=wifi_gain_inventory_read(d,a,&v);assert(ok==!fault);if(!fault)assert(!wifi_gain_inventory_read(d,a,&v));else if(fault==213)assert(d->ep0_quarantined && m->failed && !freed);else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_gain());puts("xhci gain: PASS13 mapped read-select phases,27 inventory positions,216 ownership/state/profile faults, no USB on refusal/no replay/quarantine");
}

static void channel_bbp_fixture(struct xhci_device *d){
 gain_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;m->gain_inventory_active=true;
 m->gain_fields=(struct mt76_rx_fields){.attempted=true,.complete=true,.valid=true,.reads=12,.writes=1,.polls=1,.blocks=1};mt76_rx_gain_decode(0,0x0101,&m->gain_fields);
 m->gain_gate=(struct mt76_efuse_map_gate){.phase=15,.block=1,.submitted=13,.polls=1};for(unsigned g=0;g<2;g++)m->gain_gate.core[g]=0xf000f200;m->gain_gate.dma[0]=0x40000050;
 m->gain_inventory_submitted=27;m->gain_inventory=(struct mt76_gain_inventory){.attempted=true,.complete=true,.reads=27};for(unsigned g=0;g<2;g++){m->gain_inventory.guards[g][1]=0xf000f200;m->gain_inventory.guards[g][2]=0x40000050;}
 for(unsigned q=0;q<21;q++)m->gain_inventory.values[q]=mt76_channel_bbp_initial(q);
 m->channel_bbp_mode=m->channel_bbp_active=true;assert(wifi_channel_bbp_owned(d));
}
static void test_wifi_channel_bbp(void){
 for(unsigned op=0;op<189;op++)for(unsigned fault=0;fault<223;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};struct xhci_device *d=&xhci.devices[0];channel_bbp_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->channel_bbp_submitted=op;struct mt76_channel_bbp *v=&m->channel_bbp;*v=(struct mt76_channel_bbp){.attempted=true,.operations=op};
  for(unsigned q=0;q<21;q++){unsigned done=op>=9*(q+1)?9:op>9*q?op-9*q:0;
   if(done>3)v->before[q]=mt76_channel_bbp_initial(q);
   if(done>4)v->writes++;
   if(done>5){v->after[q]=mt76_channel_bbp_value(q,v->before[q]);v->verified++;}
   for(unsigned j=0;j<3;j++){if(done>j)v->guards[2*q][j]=j==1?0xf000f200:j==2?0x40000050:0;
   if(done>6+j)v->guards[2*q+1][j]=j==1?0xf000f200:j==2?0x40000050:0;}
  }v->reads=op-v->writes;
  bool write;uint32_t a;assert(mt76_channel_bbp_request(op,&write,&a));uint8_t data[4]={0};
   if(write){uint32_t word=mt76_channel_bbp_value(op/9,v->before[op/9]);for(unsigned j=0;j<4;j++)data[j]=(uint8_t)(word>>(8*j));}
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==222?6:1,0);
  if(fault<=202)gain_fault(m,fault);
  if(fault==203)m->gain_inventory_active=false;
   if(fault==204)m->gain_fields.valid=false;
  if(fault==205)m->gain_fields.agc8^=1;
   if(fault==206)m->gain_gate.failed=true;
  if(fault==207)m->gain_gate.submitted++;
   if(fault==208)m->gain_inventory.reads++;
  if(fault==209)m->gain_inventory_submitted++;
   if(fault==210)m->gain_inventory.complete=false;
  if(fault==211)m->gain_inventory.values[20]^=1;
   if(fault==212)m->gain_gate.pending=true;
  if(fault==213)m->channel_bbp_mode=false;
   if(fault==214)m->channel_bbp_active=false;
  if(fault==215)m->gain_fields.lna_raw=255;
   if(fault==216)m->gain_fields.rssi[0]=2;
  if(fault==217)m->channel_bbp_submitted++;
   if(fault==218)v->reads++;
  if(fault==219)v->complete=true;
   if(fault==220)a++;
   if(fault==221){if(write)data[0]^=1;else a++;}
  bool ok=wifi_channel_bbp_transfer(d,op,write,a,data,4);assert(ok==!fault);
  if(!fault)assert(!wifi_channel_bbp_transfer(d,op,write,a,data,4));else if(fault==222)assert(d->ep0_quarantined && m->failed && !freed);else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_channel_bbp());puts("xhci channel BBP: PASS189 positions,221 ownership/state/profile faults,no USB on refusal,no replay,quarantine");
}

static void post_vco_fixture(struct xhci_device *d,unsigned op){
 channel_bbp_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct mt76_channel_bbp *b=&m->channel_bbp;
 *b=(struct mt76_channel_bbp){.attempted=true,.complete=true,.operations=189,.reads=168,.writes=21,.verified=21};m->channel_bbp_submitted=189;
 for(unsigned j=0;j<21;j++){b->before[j]=mt76_channel_bbp_initial(j);b->after[j]=mt76_channel_bbp_value(j,b->before[j]);}
 for(unsigned j=0;j<42;j++){b->guards[j][1]=0xf000f200;b->guards[j][2]=0x40000050;}
 m->post_vco_mode=m->post_vco_active=true;m->post_vco_submitted=op;
 unsigned q=op/7,n=op%7,ex=q+(n>3),waits=q>=3?q-2:0;struct mt76_post_vco *t=&m->post_vco;
 *t=(struct mt76_post_vco){.attempted=true,.operations=op,.reads=q*6+(n<3?n:3)+(n>4?n-4:0),.exchanges=ex,.received=ex?16:-1,.waits=waits,.acks=ex>=2?1:0,.observed=ex-(ex>=2?1:0)};
 for(unsigned j=0;j<waits;j++)t->delay_us+=mt76_post_vco_delay(j);
 m->post_vco_delays=waits;
 for(unsigned j=0;j<ex;j++){t->words[j][0]=t->words[j][3]=0x4a000008|(mt76_post_vco_sequence(j)<<16);t->words[j][1]=0x80000004;t->words[j][2]=j?176:48;}
 for(unsigned j=0;j<18;j++){t->guards[j][1]=0xf000f200;t->guards[j][2]=0x40000050;}
 assert(wifi_post_vco_owned(d) && mt76_post_vco_admit(t,op));
}
static void post_vco_fault(struct xhci_wifi_mcu *m,unsigned f){
 if(f<=202)gain_fault(m,f);
 if(f==203)m->gain_inventory_active=false;
 if(f==204)m->gain_fields.valid=false;
 if(f==205)m->gain_fields.agc8^=1;
 if(f==206)m->gain_gate.failed=true;
 if(f==207)m->gain_gate.submitted++;
 if(f==208)m->gain_inventory.reads++;
 if(f==209)m->gain_inventory_submitted++;
 if(f==210)m->gain_inventory.complete=false;
 if(f==211)m->gain_inventory.values[20]^=1;
 if(f==212)m->gain_gate.pending=true;
 if(f==213)m->channel_bbp_mode=false;
 if(f==214)m->channel_bbp_active=false;
 if(f==215)m->gain_fields.lna_raw=255;
 if(f==216)m->gain_fields.rssi[0]=2;
 if(f==217)m->channel_bbp_submitted++;
 if(f==218)m->channel_bbp.reads++;
 if(f==219)m->channel_bbp.complete=false;
 if(f==220)m->channel_bbp.after[20]^=1;
 if(f==221)m->channel_bbp.guards[41][2]^=1;
 if(f==222)m->post_vco_mode=false;
 if(f==223)m->post_vco_active=false;
 if(f==224)m->post_vco_submitted++;
 if(f==225)m->post_vco.reads++;
 if(f==226)m->post_vco.complete=true;
 if(f==227)m->post_vco.waits++;
 if(f==228)m->post_vco.first_clear++;
 if(f==229)m->post_vco_delays++;
}
static void test_wifi_post_vco(void){
 for(unsigned op=0;op<63;op++)for(unsigned fault=0;fault<233u;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb out[105]={0},in[105]={0},events[105]={0};
  uint8_t tx[4096]={0},rx[1024]={0},packet[16],reply[1024];struct xhci_device *d=&xhci.devices[0];post_vco_fixture(d,op);
  struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  if(op%7==3){
   f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
   for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
   assert(mt76_post_vco_packet(&m->post_vco,op,packet,16)==16);
   post_vco_fault(m,fault);
   if(fault==230)packet[4]^=1;
   if(fault==231)events[0].status=6u<<24;
   if(fault==232)events[1].status=6u<<24;
   if(!fault){for(unsigned n=0;n<16;n++)for(unsigned b=0;b<8;b++){packet[n]^=1u<<b;assert(wifi_post_vco_exchange(d,packet,16,reply,1024)==-1);packet[n]^=1u<<b;}}
   assert(wifi_post_vco_exchange(d,packet,16,reply,1024)==(!fault?16:-1));
   if(!fault){assert(m->post_vco_submitted==op+1);assert(wifi_post_vco_exchange(d,packet,16,reply,1024)==-1);}
   else if(fault>=231)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!f->ep.enqueue && !m->response.enqueue);
  }else{
   d->ep0_ring=out;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=tx;d->descriptor_buffer_phys=(uintptr_t)tx;
   events[0]=control_event(0x9020,fault>=231?6:1,0);
   uint32_t address=mt76_post_vco_guard_address(op),value=0;post_vco_fault(m,fault);if(fault==230)address++;
   assert(wifi_post_vco_read(d,address,&value)==!fault);
   if(!fault){assert(m->post_vco_submitted==op+1);assert(!wifi_post_vco_read(d,address,&value));}
   else if(fault>=231)assert(d->ep0_quarantined && f->failed && !freed);
   else assert(!d->ep0_enqueue);
  }
 }
 reset_test();assert(!xhci_wifi_capture_post_vco());
 puts("xhci RF delayed VCO: PASS all63 operations,229 prerequisite/state faults, every packet bit, no replay and quarantine");
}

static void test_wifi_post_vco_delays(void){
 for(unsigned q=0;q<6;q++)for(unsigned fault=0;fault<9;fault++){
  reset_test();recovery_delay_ok=true;struct xhci_device *d=&xhci.devices[0];post_vco_fixture(d,(q+3)*7);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct mt76_post_vco *t=&m->post_vco;
  t->waits--;t->delay_us-=mt76_post_vco_delay(q);m->post_vco_delays--;unsigned us=mt76_post_vco_delay(q);rf_wait_expected_delay=us;
  if(fault==1)us++;
  if(fault==2)t->waits++;
  if(fault==3)m->post_vco_delays++;
  if(fault==4)m->post_vco_submitted++;
  if(fault==5)m->channel_bbp.after[20]^=1;
  if(fault==6)m->post_vco_active=false;
  if(fault==7)t->delay_us++;
  if(fault==8)recovery_delay_ok=false;
  unsigned submitted=m->post_vco_delays;assert(wifi_post_vco_delay(d,us)==!fault);
  if(!fault){assert(m->post_vco_delays==submitted+1);assert(!wifi_post_vco_delay(d,us));}
  else if(fault==8)assert(m->failed && !freed && m->post_vco_delays==submitted+1);
  else assert(m->post_vco_delays==submitted && !m->failed);
 }
 reset_test();recovery_delay_ok=true;puts("xhci post VCO delays: PASS all six waits,wrong duration/state/order,no replay,timer-failure quarantine");
}

static void agc_state_fixture(struct xhci_device *d,unsigned op){
 post_vco_fixture(d,62);struct xhci_wifi_mcu *m=&d->firmware.mcu;struct mt76_post_vco *p=&m->post_vco;
 p->complete=true;p->operations=63;p->reads=54;p->first_clear=1;for(unsigned j=3;j<9;j++)p->words[j][2]=48;
 m->post_vco_submitted=63;assert(mt76_post_vco_captured_profile_valid(p));m->agc_state_mode=m->agc_state_active=true;m->agc_state_submitted=op;
 m->agc_state=(struct mt76_agc_state){.attempted=true,.reads=op};
 if(op>=4)m->agc_state.raw[0]=0x16344ef0;
 if(op>=5)m->agc_state.raw[1]=0x12345678;
 for(unsigned j=0;j<2;j++){m->agc_state.guards[j][1]=0xf000f200;m->agc_state.guards[j][2]=0x40000050;}
 assert(wifi_agc_state_owned(d) && mt76_agc_state_admit(&m->agc_state,op));
}
static void test_wifi_agc_state(void){
 for(unsigned op=0;op<8;op++)for(unsigned fault=0;fault<245;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};struct xhci_device *d=&xhci.devices[0];agc_state_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==244?6:1,0);
  uint32_t a=mt76_agc_state_address(op),v=0;
  if(fault<=229)post_vco_fault(m,fault);
  if(fault==226)m->post_vco.complete=false;
  if(fault==230)m->post_vco.guards[17][2]^=1;
  if(fault==231)m->post_vco_submitted++;
  if(fault==232)m->post_vco.words[8][2]=176;
  if(fault==233)m->agc_state_mode=false;
  if(fault==234)m->agc_state_active=false;
  if(fault==235)m->agc_state_submitted++;
  if(fault==236)m->agc_state.reads++;
  if(fault==237)m->agc_state.complete=true;
  if(fault==238)m->agc_state.init_done=true;
  if(fault==239)m->agc_state.low_gain=-1;
  if(fault==240)m->agc_state.initial[0]=78;
  if(fault==241)m->agc_state.current[1]=1;
  if(fault==242)a++;
  if(fault==243)m->post_vco.words[2][2]=48;
  bool ok=wifi_agc_state_read(d,a,&v);assert(ok==!fault);
  if(!fault)assert(!wifi_agc_state_read(d,a,&v));else if(fault==244)assert(d->ep0_quarantined && m->failed && !freed);else assert(!d->ep0_enqueue);
 }
 reset_test();assert(!xhci_wifi_capture_agc_state());puts("xhci AGC state: PASS8 read positions,243 prerequisite/state/profile faults,no USB on refusal,no replay,quarantine");
}
static void test_wifi_agc_scan_timing(void){
 /* Native v100: acknowledged b0 write, immediate30, six measured delayed30.
  * Replay each AGC callback with both timing variants; legacy modes stay exact. */
 for(unsigned early=0;early<2;early++)for(unsigned op=0;op<8;op++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];agc_state_fixture(d,op);
  struct xhci_wifi_mcu *m=&d->firmware.mcu;
  if(early)m->post_vco.words[2][2]=0x30;
  assert(wifi_agc_state_owned(d)==!early);
  m->scan_mode=true;assert(wifi_agc_state_owned(d));
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;
  d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;
  xhci.event_cycle=true;events[0]=control_event(0x9020,1,0);
  uint32_t v=0;assert(wifi_agc_state_read(d,mt76_agc_state_address(op),&v));
  assert(m->agc_state_submitted==op+1);
  assert(!wifi_agc_state_read(d,mt76_agc_state_address(op),&v));
 }
 reset_test();puts("xhci scan AGC timing: PASS16 callbacks,two exact same-unit timing variants,legacy refusal and no replay");
}
static void test_wifi_trim_fields(void){
 const unsigned phases[]={0,1,2,3,4,5,8,9,10,11,12,13,14};
 for(unsigned block=0;block<2;block++)for(unsigned n=0;n<sizeof phases/sizeof *phases;n++)for(unsigned fault=0;fault<4;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_trim_fixture(d,0);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->rf_trim_active=false;m->trim_fields_active=true;m->trim_fields.complete=false;
  unsigned phase=phases[n];uint32_t cmd;assert(mt76_trim_fields_command(0x8000a500,block,&cmd));
  m->trim_fields_gate=(struct mt76_efuse_map_gate){.phase=phase,.block=block,.control=0x8000a500,.command=cmd};
  uint32_t value=phase==1 || phase==14?0xf000f200:phase==3?0x8000a500:phase==8?cmd&~(1u<<30):0;
  for(unsigned i=0;i<4;i++)buffer[i]=(uint8_t)(value>>(8*i));
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==3?6:1,0);
  if(fault==1)m->rf_g20.complete=false;
  if(fault==2)m->rf_trim_active=true;
  uint32_t address=phase==0 || phase==13?0x1004:phase==1 || phase==14?0x2000:phase==2?0x208:phase>=9 && phase<=12?0x28+(phase-9)*4:0x24;
  if(phase!=4){trim_reply_device=d;trim_reply_value=value;}
  bool ok=phase==4?wifi_trim_fields_write(d,address,cmd):wifi_trim_fields_read(d,address,&value);
  assert(ok==!fault);
  if(fault<3 && fault)assert(!d->ep0_enqueue);
  if(fault==3)assert(d->ep0_quarantined && d->firmware.failed && !freed);
 }
 puts("xhci trim fields: PASS all transfer phases/two fixed blocks, G20 ownership, no USB on refusal and quarantine");
}
static void rf_write_fixture(struct xhci_device *d,unsigned op){
 rf_csr_fixture(d,45);struct xhci_wifi_mcu *m=&d->firmware.mcu;m->rf_csr.complete=true;
 m->rf_write_mode=m->rf_write_active=true;m->rf_write_submitted=op;
 struct mt76_rf_write *s=&m->rf_write;*s=(struct mt76_rf_write){.attempted=true,.operations=op,.phase=op,.writes=(op>4)+(op>9)};s->reads=op-s->writes;
 const unsigned phases[]={3,5,10};
 for(unsigned i=0;i<3;i++){s->polls[i]=op>phases[i];s->guards[i][1]=0xf000f200;s->words[i]=i==0?0x1600:i==1?0x40000641:0x600;}
}
static void test_wifi_rf_write(void){
 for(unsigned op=0;op<14;op++)for(unsigned fault=0;fault<27;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_write_fixture(d,op);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==26?6:1,0);
  bool write;uint32_t address,value;assert(mt76_rf_write_request(&m->rf_write,&write,&address,&value));
  if(fault==1)m->rf_write_mode=false;
  if(fault==2)m->rf_write_active=false;
  if(fault==3)m->rf_csr.complete=false;
  if(fault==4)m->rf_csr_submitted--;
  if(fault==5)m->rf_csr.reads--;
  if(fault==6)m->rf_csr.writes--;
  if(fault==7)m->rf_csr.polls[1][0]=0;
  if(fault==8)m->rf_csr.result[0]=0x641;
  if(fault==9)m->rf_csr.result[3]=0x641;
  if(fault==10)m->rf_csr.guards[9][2]=UINT32_MAX;
  if(fault==11)m->rf_six.values[0]=1;
  if(fault==12)m->rf_six.values[3]=1;
  if(fault==13)m->rf_central.words[2]=1;
  if(fault==14)m->rf_write_submitted++;
  if(fault==15)m->rf_write.complete=true;
  if(fault==16)m->rf_write.reads++;
  if(fault==17)address++;
  if(fault==18)write=!write;
  if(fault==19)m->failed=true;
  if(fault==20)m->pending=true;
  if(fault==21)m->rf_csr_active=false;
  if(fault==22)m->rf_central.guards[10][0]=1;
  if(fault==23)m->rf_six.complete=false;
  if(fault==24)m->rf_csr.phase=1;
  if(fault==25)m->rf_csr.index=4;
  if(!fault && write){for(unsigned b=0;b<32;b++){uint32_t wrong=value^(1u<<b);assert(!wifi_rf_write_transfer(d,op,write,address,&wrong));}}
  assert(wifi_rf_write_transfer(d,op,write,address,&value)==!fault);
  if(!fault){assert(m->rf_write_submitted==op+1 && d->firmware.control_request==(write?6:7) && d->firmware.control_length==4 && d->firmware.control_index==address);assert(!wifi_rf_write_transfer(d,op,write,address,&value));}
  else if(fault==26)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_write_submitted==op+(fault==14));
 }
 reset_test();assert(!xhci_wifi_capture_rf_write());
 puts("xhci RF write: PASS exact write/read selectors, zero-profile and full-prefix admission, request mutation/replay and quarantine");
}

static void test_wifi_rf_state(void){
 for(unsigned op=0;op<14;op++)for(unsigned fault=0;fault<24;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];rf_write_fixture(d,14);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->rf_write.complete=true;m->rf_state_mode=m->rf_state_active=true;m->rf_state_submitted=op;
  m->rf_state=(struct mt76_rf_state){.attempted=true,.reads=op};m->rf_state.guards[0][1]=m->rf_state.guards[1][1]=0xf000f200;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==23?6:1,0);
  uint32_t address=mt76_rf_state_request(op),value=0;
  if(fault==1)m->rf_state_mode=false;
  if(fault==2)m->rf_state_active=false;
  if(fault==3)m->rf_write.complete=false;
  if(fault==4)m->rf_write_submitted--;
  if(fault==5)m->rf_write.reads--;
  if(fault==6)m->rf_write.writes--;
  if(fault==7)m->rf_write.polls[1]=0;
  if(fault==8)m->rf_write.words[2]=0x641;
  if(fault==9)m->rf_write.words[1]^=0x100;
  if(fault==10)m->rf_write.guards[2][2]=UINT32_MAX;
  if(fault==11)m->rf_six.values[0]=1;
  if(fault==12)m->rf_six.values[3]=1;
  if(fault==13)m->rf_central.words[2]=1;
  if(fault==14)m->rf_state_submitted++;
  if(fault==15)m->rf_state.complete=true;
  if(fault==16)m->rf_state.reads=14;
  if(fault==17)address++;
  if(fault==18)m->rf_write.guards[0][1]=0;
  if(fault==19)m->failed=true;
  if(fault==20)m->pending=true;
  if(fault==21)m->rf_write_active=false;
  if(fault==22)m->rf_csr.complete=false;
  assert(wifi_rf_state_read(d,address,&value)==!fault);
  if(!fault){assert(m->rf_state_submitted==op+1 && d->firmware.control_request==7 && d->firmware.control_length==4 && d->firmware.control_index==address);assert(!wifi_rf_state_read(d,address,&value));}
  else if(fault==23)assert(d->ep0_quarantined && d->firmware.failed && !freed);
  else assert(!d->ep0_enqueue && m->rf_state_submitted==op+(fault==14));
 }
 reset_test();assert(!xhci_wifi_capture_rf_state());
 puts("xhci RF state: PASS fixed read-only requests, zero-comparison/full-prefix admission, replay and quarantine");
}

static void test_wifi_ant_init(void){
 /* Air warm snapshot. Clock bits must survive both the write and the
  * ownership checks leading into the initial RF read. */
 reset_test();
 {
  struct xhci_device *d=&xhci.devices[0];rf_table_fixture(d,0);
  struct xhci_wifi_mcu *m=&d->firmware.mcu;
  uint32_t prior[]={0xff000013,0xe007c9,0x33ffef,0x6f008843,0x19};
  uint32_t target[]={0xff000013,0xe007ff,0x33ffef,0x6f008843,0x19};
  memcpy(m->ant_snapshot.values,prior,sizeof prior);
  memcpy(m->ant_init.before,prior,sizeof prior);
  memcpy(m->ant_init.after,target,sizeof target);
  assert(!wifi_ant_ready(d));
  d->firmware.home_resident=true;m->ant_init.resident=true;
  assert(wifi_ant_ready(d) && wifi_rf_probe_owned(d) && wifi_rf_table_owned(d));
  for(unsigned i=0;i<5;i++){
   m->ant_init.after[i]^=1;assert(!wifi_rf_probe_owned(d));m->ant_init.after[i]^=1;
   m->ant_init.before[i]^=1;assert(!wifi_rf_probe_owned(d));m->ant_init.before[i]^=1;
  }
  m->ant_init.after[1]=0xc007ff;assert(!wifi_rf_probe_owned(d));m->ant_init.after[1]=target[1];
  for(unsigned i=0;i<256;i++){
   m->rf_probe.value=m->rf_probe.words[2]=i;
   assert(wifi_rf_table_owned(d)==(i==0 || i==0x44));
  }
  m->rf_probe.value=0x44;assert(!wifi_rf_table_owned(d));
  m->rf_probe.words[2]=0x44;
  wifi_frontend.d=d;wifi_frontend.state.values[41]=0x44;wifi_trim5.fields.trim=0x44;
  assert(wifi_trim5_retained(d));
  wifi_trim5.fields.trim=0x45;assert(!wifi_trim5_retained(d));wifi_trim5.fields.trim=0x44;
  wifi_frontend.state.values[41]=0;assert(!wifi_trim5_retained(d));
  wifi_frontend.d=NULL;wifi_trim5.fields.trim=0;
  d->firmware.reset_seen=true;assert(!wifi_rf_table_owned(d));
  d->firmware.reset_seen=false;d->firmware.home_resident=false;m->ant_init.resident=false;
  for(unsigned i=0;i<5;i++){
   m->ant_init.before[i]=m->ant_snapshot.values[i]=mt76_ant_init_initial(i);
   m->ant_init.after[i]=mt76_ant_init_value(i);
  }
  assert(wifi_rf_probe_owned(d) && !wifi_rf_table_owned(d));
 }

 for(unsigned target=0;target<5;target++)for(unsigned write=0;write<2;write++)for(unsigned fault=0;fault<34;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];antenna_ready_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->ant_fields=(struct mt76_ant_fields){.attempted=true,.complete=true,.valid=true,.reads=24,.writes=2,.polls=2,.blocks=2,.antenna=0x17ff,.cfg1=0xffef,.nic0=0xfd11,.nic1=0x1004};
  m->ant_fields_gate=(struct mt76_efuse_map_gate){.phase=15,.block=2,.submitted=26,.polls=2};for(unsigned i=0;i<4;i++)m->ant_fields_gate.core[i]=0xf000f200;
  m->ant_init_active=true;unsigned op=target*8+(write?4:0);uint32_t address=write?mt76_ant_init_address(target):0x1004;
  m->ant_init=(struct mt76_ant_init){.attempted=true,.operations=op};m->ant_init_submitted=op;m->ant_init.before[target]=mt76_ant_init_initial(target);m->ant_init.core[2*target]=0xf000f200;
  uint8_t data[4]={0};if(write)for(unsigned i=0;i<4;i++)data[i]=(uint8_t)(mt76_ant_init_value(target)>>(8*i));
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==33?6:1,0);
  if(fault==1)m->ant_init_mode=false;
  if(fault==2)m->ant_init_active=false;
  if(fault==3)m->ant_fields_active=true;
  if(fault==4)m->ant_snapshot.complete=false;
  if(fault==5)m->ant_snapshot.reads--;
  if(fault==6)m->ant_snapshot_submitted--;
  if(fault==7)m->ant_snapshot.values[target]^=1;
  if(fault==8)m->ant_snapshot.mac[target%2]=1;
  if(fault==9)m->ant_snapshot.core[target%2]=0;
  if(fault==10)m->ant_snapshot.dma[target%2]=1;
  if(fault==11)m->ant_fields.valid=false;
  if(fault==12)m->ant_fields.complete=false;
  if(fault==13)m->ant_fields.antenna^=1;
  if(fault==14)m->ant_fields.cfg1^=1;
  if(fault==15)m->ant_fields.nic0^=1;
  if(fault==16)m->ant_fields.nic1^=1;
  if(fault==17)m->ant_fields.reads--;
  if(fault==18)m->ant_fields_gate.phase=0;
  if(fault==19)m->ant_fields_gate.block=0;
  if(fault==20)m->ant_fields_gate.pending=true;
  if(fault==21)m->ant_fields_gate.failed=true;
  if(fault==22)m->ant_fields_gate.submitted--;
  if(fault==23)m->ant_fields_gate.polls++;
  if(fault==24)m->ant_fields_gate.mac[target%4]=1;
  if(fault==25)m->ant_fields_gate.core[target%4]=0;
  if(fault==26)m->ant_fields_gate.dma[target%2]=1;
  if(fault==27)m->ant_init_submitted++;
  if(fault==28)address++;
  if(fault==29){if(write)data[0]^=1;else address++;}
  if(fault==30)m->mac_board.complete=false;
  if(fault==31)m->ant_init.complete=true;
  if(fault==32)m->ant_init.attempted=false;
  bool ok=wifi_ant_init_transfer(d,op,write,address,data,4);assert(ok==(!fault));
  if(!fault){assert(d->firmware.control_count==1 && m->ant_init_submitted==op+1);assert(!wifi_ant_init_transfer(d,op,write,address,data,4));}
  else if(fault==33)assert(d->ep0_quarantined && d->firmware.failed && d->firmware.control_count==1);
  else assert(!d->ep0_enqueue && !d->firmware.control_count);
 }
 for(unsigned block=0;block<2;block++)for(unsigned write=0;write<2;write++)for(unsigned fault=0;fault<9;fault++){
  reset_test();test_time=0;test_time_step=1000;struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];antenna_ready_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->ant_fields_active=true;m->ant_fields.attempted=true;m->ant_fields_gate=(struct mt76_efuse_map_gate){.phase=write?4:0,.block=block,.control=0x8000a500};
  uint32_t address=write?0x24:0x1004,value=0;if(write)assert(mt76_ant_fields_command(0x8000a500,block,&value));
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;events[0]=control_event(0x9020,fault==8?6:1,0);
  if(fault==1)m->ant_fields_active=false;
  if(fault==2)m->ant_init_active=true;
  if(fault==3)m->ant_fields.complete=true;
  if(fault==4)m->ant_fields_gate.failed=true;
  if(fault==5)m->ant_fields.attempted=false;
  if(fault==6)address++;
  if(fault==7){if(write)value^=1;else m->ant_fields_gate.pending=true;}
  bool ok=wifi_ant_fields_transfer(d,write,address,&value);assert(ok==(!fault));
  if(!fault){assert(d->firmware.control_count==1);assert(!wifi_ant_fields_transfer(d,write,address,&value));}
  else if(fault==8)assert(d->ep0_quarantined && d->firmware.failed && d->firmware.control_count==1);
  else assert(!d->ep0_enqueue && !d->firmware.control_count);
 }
 puts("xhci antenna setup: PASS fresh fields/snapshot/board admission, exact requests, no replay or USB on refusal, failure quarantine");
}
static void test_wifi_ant_snapshot(void){
 for(unsigned op=0;op<11;op++)for(unsigned fault=0;fault<27;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];mac_board_fixture(d);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->mac_board=(struct mt76_mac_board){.attempted=true,.complete=true,.operations=32,.reads=28,.writes=4,.verified=4};m->mac_board_submitted=32;
  for(unsigned i=0;i<4;i++){m->mac_board.before[i]=mt76_mac_board_initial(i);m->mac_board.after[i]=mt76_mac_board_value(i);}
  for(unsigned i=0;i<8;i++)m->mac_board.core[i]=0xf000f200;
  m->ant_snapshot_mode=m->ant_snapshot_active=true;m->ant_snapshot=(struct mt76_ant_snapshot){.attempted=true,.reads=op};m->ant_snapshot_submitted=op;
  uint32_t address=mt76_ant_snapshot_request(op),value=0;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==26?6:1,0);
  if(fault==1)m->ant_snapshot_mode=false;
  if(fault==2)m->ant_snapshot_active=false;
  if(fault==3)m->mac_board_mode=false;
  if(fault==4)m->mac_board_active=false;
  if(fault==5)m->mac_board.attempted=false;
  if(fault==6)m->mac_board.complete=false;
  if(fault==7)m->mac_board.operations--;
  if(fault==8)m->mac_board_submitted--;
  if(fault==9)m->mac_board.reads--;
  if(fault==10)m->mac_board.writes--;
  if(fault==11)m->mac_board.verified--;
  if(fault==12)m->mac_board.before[op%4]^=1;
  if(fault==13)m->mac_board.after[op%4]^=1;
  if(fault==14)m->mac_board.dma[op%4]|=1;
  if(fault==15)m->mac_board.mac[op%8]=1;
  if(fault==16)m->mac_board.core[op%8]^=1;
  if(fault==17)m->mac_address.complete=false;
  if(fault==18)m->mac_header_private[4]=1;
  if(fault==19)m->ant_snapshot.attempted=false;
  if(fault==20)m->ant_snapshot.complete=true;
  if(fault==21)m->ant_snapshot.reads=11;
  if(fault==22)m->ant_snapshot_submitted++;
  if(fault==23)address++;
  if(fault==24)m->mac_address_gate.pending=true;
  bool ok=wifi_ant_snapshot_read(d,address,fault==25?NULL:&value);assert(ok==(!fault));
  if(!fault){assert(d->firmware.control_count==1 && m->ant_snapshot_submitted==op+1);assert(!wifi_ant_snapshot_read(d,address,&value));}
  else if(fault==26)assert(d->ep0_quarantined && d->firmware.failed && d->firmware.control_count==1 && m->ant_snapshot_submitted==op+1);
  else assert(!d->ep0_enqueue && !d->firmware.control_count);
 }
 puts("xhci antenna snapshot: PASS exact reads, completed board/private prerequisites, no replay, no USB on refusal, error quarantine");
}
static void test_wifi_mac_private(void){
 for(unsigned profile=0;profile<2;profile++)for(unsigned header=0;header<2;header++)for(unsigned write=0;write<2;write++)for(unsigned fault=0;fault<33;fault++){
  if(fault>=29 && (header || write))continue;
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;

  m->bbp_switch_mode=true;m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.complete=true,.reads=88,.writes_attempted=20,.writes_completed=20};m->bbp_switch_submitted=20;
  for(unsigned i=0;i<20;i++)m->bbp_switch.after[i]=mt76_bbp_switch_value(i);
  m->dcoc_mode=true;m->dcoc_active=true;m->dcoc=(struct mt76_dcoc){.attempted=true,.command_attempted=true,.reads=13,.core={0xf000f200,0xf000f200}};

  m->dcoc.complete=true;m->dcoc.ack_validated=true;m->dcoc.reads=26;m->dcoc_submitted=true;
  for(unsigned i=0;i<9;i++)m->dcoc.after[i]=mt76_dcoc_value(i);
  m->skey_mode=true;m->skey_active=true;m->skey_submitted=576;
  m->skey=(struct mt76_skey){.attempted=true,.complete=true,.operations=576,.reads=448,.writes=128,.slots=64,.mode_verified=64,.key_zero=64};
  m->wcid_mode=true;m->wcid_active=true;m->wcid_submitted=1792;
  m->wcid=(struct mt76_wcid){.attempted=true,.complete=true,.operations=1792,.reads=1408,.writes=384,.slots=256,.attributes_zero=256,.addresses_zero=128};
  m->mac_tail_mode=true;m->mac_tail_active=true;m->mac_tail_submitted=26;m->mac_tail=(struct mt76_mac_tail){.attempted=true,.complete=true,.reads=26};
  const unsigned idx[4]={7,8,10,19};for(unsigned i=0;i<4;i++)m->mac_tail.values[idx[i]]=mt76_mac_fixed_initial(i);

  m->mac_fixed_mode=m->mac_fixed_active=true;m->mac_fixed_submitted=32;
  m->mac_fixed=(struct mt76_mac_fixed){.attempted=true,.complete=true,.operations=32,.reads=28,.writes=4,.verified=4};
  for(unsigned i=0;i<4;i++){m->mac_fixed.before[i]=mt76_mac_fixed_initial(i);m->mac_fixed.after[i]=mt76_mac_fixed_value(i);}
  for(unsigned i=0;i<8;i++)m->mac_fixed.core[i]=0xf000f200;
  m->efuse_map_mode=m->efuse_map_active=true;m->efuse_map.attempted=true;

  m->efuse_map=(struct mt76_efuse_map){.attempted=true,.complete=true,.valid=true,.reads=24,.writes=2,.polls=2,.blocks=2};
  m->efuse_map_gate=(struct mt76_efuse_map_gate){.phase=15,.block=2,.submitted=26,.polls=2};
  m->mac_address_mode=true;m->mac_address_validate_mode=profile;m->mac_header_active=header;m->mac_address_active=!header;
  m->mac_header=(struct mt76_mac_header_result){.attempted=true,.complete=!header,.valid=!header,.reads=12,.writes=1,.polls=1,.blocks=1};
  m->mac_header_gate=(struct mt76_efuse_map_gate){.phase=header?(write?4:0):15,.block=header?0:1,.submitted=header?0:13,.polls=header?0:1,.control=0x81e0a540};
  const uint8_t private_header[16]={0x10,0x76,1,2,2,0x11,0x22,0x33,0x44,0x55};memcpy(m->mac_header_private,private_header,16);
  unsigned op=fault==29?13:write?4:0;uint32_t address=write?(header?0x24:0x1008):0x1004,value=0;
  if(fault==29)address=0x100c;
  m->mac_address=(struct mt76_mac_address_result){.attempted=true,.operations=op};
  m->mac_address_gate=(struct mt76_mac_address_gate){.captured_readback=profile,.operations=op,.submitted=op};
  if(write){if(header)assert(mt76_mac_header_command(m->mac_header_gate.control,&value));else value=0x33221102;}
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==28?6:1,fault==30?2:0);
  if(fault==31)events[0]=(struct xhci_trb){0};
  if(fault==1)m->mac_address_mode=false;
  if(fault==2){if(header)m->mac_header_active=false;else m->mac_address_active=false;}
  if(fault==3)m->efuse_map.complete=false;
  if(fault==4)m->efuse_map.valid=false;
  if(fault==5)m->efuse_map.reads--;
  if(fault==6)m->efuse_map.writes--;
  if(fault==7)m->efuse_map.polls--;
  if(fault==8)m->efuse_map.blocks--;
  if(fault==9)m->efuse_map_gate.phase--;
  if(fault==10)m->efuse_map_gate.block--;
  if(fault==11)m->efuse_map_gate.submitted--;
  if(fault==12)m->efuse_map_gate.pending=true;
  if(fault==13)m->mac_fixed.complete=false;
  if(fault==14)m->mac_tail.complete=false;
  if(fault==15)m->pending=true;
  if(fault==16)m->skey.complete=false;
  if(fault==17){if(header)m->mac_header_gate.pending=true;else m->mac_address_gate.pending=true;}
  if(fault==18){if(header)m->mac_header_gate.failed=true;else m->mac_address_gate.failed=true;}
  if(fault==19){if(header)m->mac_header_gate.block=1;else m->mac_header.valid=false;}
  if(fault==20){if(header)m->mac_header.complete=true;else m->mac_header.complete=false;}
  if(fault==21){if(header)m->mac_address_active=true;else m->mac_header_active=true;}
  if(fault==22)address++;
  if(fault==23){if(write)value^=1;else address++;}
  if(fault==24){if(header)m->mac_header.attempted=false;else m->mac_address.attempted=false;}
  if(fault==25){if(header)m->mac_header_gate.phase=15;else m->mac_address.operations++;}
  if(fault==26){if(header)m->mac_header_gate.phase=6;else m->mac_header_private[4]|=1;}
  if(fault==27){if(header)m->mac_header_gate.phase=7;else m->mac_header_gate.submitted--;}
  if(fault==32)m->mac_address_gate.captured_readback=!profile;
  bool ok=header?wifi_mac_header_transfer(d,write,address,&value):wifi_mac_address_transfer(d,op,write,address,&value);
  assert(ok==(!fault));
  if(!fault){assert(d->firmware.control_count==1 && !d->firmware.control_idt);for(unsigned i=0;i<4;i++)assert(!buffer[i]);assert(ring[1].parameter_low==(uint32_t)(uintptr_t)buffer);}
  else if(fault==28 || fault==30 || fault==31)assert(d->ep0_quarantined && d->firmware.failed && d->firmware.control_count==1);
  else if(fault==29){
   assert(m->mac_address_gate.failure==MT76_ADDRESS_MISMATCH && m->mac_address_gate.compared);
   assert(!m->mac_address_gate.address_match && m->mac_address_gate.control_match==profile);
   assert(m->mac_address_gate.expected_control==(profile?0:0xff0000) && !m->mac_address_gate.observed_control);
  }else assert(!d->ep0_enqueue);
  if(!header && (!fault || (fault>=28 && fault<=31))){
   assert(m->mac_address_usb.attempted && m->mac_address_usb.operation==op);
   assert(m->mac_address_usb.ok==(!fault || fault==29));
   assert(m->mac_address_usb.actual==d->firmware.control_actual && m->mac_address_usb.cc==d->firmware.control_cc);
   assert(m->mac_address_usb.timeout==(fault==31));
   if(fault==28 || fault==30 || fault==31)assert(m->mac_address_gate.failure==MT76_ADDRESS_TRANSPORT && !m->mac_address_gate.compared);
   d->firmware.control_actual=-99;d->firmware.control_cc=99;
   assert(m->mac_address_usb.actual!=-99 && m->mac_address_usb.cc!=99);
  }
 }
 reset_test();struct xhci_device *d=&xhci.devices[0];memset(d->firmware.mcu.mac_header_private,0xaa,16);
 assert(!wifi_mcu_mac_address(d));for(unsigned i=0;i<16;i++)assert(!d->firmware.mcu.mac_header_private[i]);
 puts("xhci private MAC: PASS header/map/prior ownership, address admission, private DMA (no IDT), scratch clearing, one attempt and timeout quarantine");
}

static void test_wifi_efuse_map(void){
 for(unsigned write=0;write<2;write++)for(unsigned fault=0;fault<24;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;

  m->bbp_switch_mode=true;m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.complete=true,.reads=88,.writes_attempted=20,.writes_completed=20};m->bbp_switch_submitted=20;
  for(unsigned i=0;i<20;i++)m->bbp_switch.after[i]=mt76_bbp_switch_value(i);
  m->dcoc_mode=true;m->dcoc_active=true;m->dcoc=(struct mt76_dcoc){.attempted=true,.command_attempted=true,.reads=13,.core={0xf000f200,0xf000f200}};

  m->dcoc.complete=true;m->dcoc.ack_validated=true;m->dcoc.reads=26;m->dcoc_submitted=true;
  for(unsigned i=0;i<9;i++)m->dcoc.after[i]=mt76_dcoc_value(i);
  m->skey_mode=true;m->skey_active=true;m->skey_submitted=576;
  m->skey=(struct mt76_skey){.attempted=true,.complete=true,.operations=576,.reads=448,.writes=128,.slots=64,.mode_verified=64,.key_zero=64};
  m->wcid_mode=true;m->wcid_active=true;m->wcid_submitted=1792;
  m->wcid=(struct mt76_wcid){.attempted=true,.complete=true,.operations=1792,.reads=1408,.writes=384,.slots=256,.attributes_zero=256,.addresses_zero=128};
  m->mac_tail_mode=true;m->mac_tail_active=true;m->mac_tail_submitted=26;m->mac_tail=(struct mt76_mac_tail){.attempted=true,.complete=true,.reads=26};
  const unsigned idx[4]={7,8,10,19};for(unsigned i=0;i<4;i++)m->mac_tail.values[idx[i]]=mt76_mac_fixed_initial(i);

  m->mac_fixed_mode=m->mac_fixed_active=true;m->mac_fixed_submitted=32;
  m->mac_fixed=(struct mt76_mac_fixed){.attempted=true,.complete=true,.operations=32,.reads=28,.writes=4,.verified=4};
  for(unsigned i=0;i<4;i++){m->mac_fixed.before[i]=mt76_mac_fixed_initial(i);m->mac_fixed.after[i]=mt76_mac_fixed_value(i);}
  for(unsigned i=0;i<8;i++)m->mac_fixed.core[i]=0xf000f200;
  m->efuse_map_mode=m->efuse_map_active=true;m->efuse_map.attempted=true;
  m->efuse_map_gate.phase=write?4:0;m->efuse_map_gate.control=0x8000a500;
  uint32_t value=0;if(write)assert(mt76_efuse_map_command(m->efuse_map_gate.control,0,&value));
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==22?6:1,0);
  if(fault==1)m->efuse_map_mode=false;
  if(fault==2)m->efuse_map_active=false;
  if(fault==3)m->mac_fixed.complete=false;
  if(fault==4)m->mac_fixed.operations--;
  if(fault==5)m->mac_fixed_submitted--;
  if(fault==6)m->mac_fixed.reads--;
  if(fault==7)m->mac_fixed.writes--;
  if(fault==8)m->mac_fixed.verified--;
  if(fault==9)m->mac_fixed.after[0]^=1;
  if(fault==10)m->mac_fixed.dma[0]|=1;
  if(fault==11)m->mac_fixed.mac[0]=1;
  if(fault==12)m->mac_fixed.core[7]^=1;
  if(fault==13)m->mac_fixed_active=false;
  if(fault==14)m->mac_tail.complete=false;
  if(fault==15)m->pending=true;
  if(fault==16)m->skey.complete=false;
  if(fault==17)m->efuse_map_gate.pending=true;
  if(fault==18)m->efuse_map_gate.failed=true;
  if(fault==19)m->efuse_map_gate.block=2;
  if(fault==20)m->efuse_map_gate.phase=15;
  if(fault==21){if(write)value^=1;else m->efuse_map_gate.phase=1;}
  uint32_t address=write?0x24:0x1004;if(fault==23)address++;
  assert(wifi_efuse_map_transfer(d,write,address,&value)==(!fault));
  if(!fault){assert(m->efuse_map_gate.submitted==1 && d->firmware.control_count==1);assert(d->firmware.control_index==address && d->firmware.control_request==(write?6:7));for(unsigned i=0;i<4;i++)assert(buffer[i]==0);assert(!wifi_efuse_map_transfer(d,write,address,&value));}
  else if(fault==22)assert(d->ep0_quarantined && d->firmware.failed && m->efuse_map_gate.failed && d->firmware.control_count==1);
  else assert(!d->ep0_enqueue);
 }
 puts("xhci EFUSE map: PASS independent ownership/sequence/command gates, descriptor clearing, one attempt and uncertain DMA quarantine");
}

static void test_wifi_mac_fixed(void){
 for(unsigned op=0;op<32;op++)for(unsigned fault=0;fault<19;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_mcu *m=&d->firmware.mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->bbp_after_mac_mode=true;m->mac_policy_validate=true;m->mac_fce_validate=true;
  m->mac_route_mode=true;m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_mode=true;m->mac_policy.complete=true;m->mac_policy_submitted=true;
  m->mac_protect_mode=true;m->mac_protect.complete=true;m->mac_protect_submitted=true;
  m->mac_contention_mode=true;m->mac_contention.complete=true;m->mac_contention_submitted=true;
  m->mac_txsw_mode=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true;
  m->mac_beacon_mode=true;m->mac_beacon.complete=true;m->mac_beacon_submitted=true;
  m->mac_vht_mode=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;
  m->mac_buffer_mode=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true;
  m->mac_fce_mode=true;m->mac_fce.complete=true;m->mac_fce_submitted=true;
  m->mac_ampdu_mode=true;m->mac_ampdu.complete=true;m->mac_ampdu_submitted=true;

  m->table=(struct mt76_bbp_table){.attempted=true,.complete=true,.reads=124,.chunks_attempted=3,.chunks_completed=3,.ack_validated=true};m->table_submitted=3;

  m->bbp_switch_mode=true;m->bbp_switch=(struct mt76_bbp_switch){.attempted=true,.complete=true,.reads=88,.writes_attempted=20,.writes_completed=20};m->bbp_switch_submitted=20;
  for(unsigned i=0;i<20;i++)m->bbp_switch.after[i]=mt76_bbp_switch_value(i);
  m->dcoc_mode=true;m->dcoc_active=true;m->dcoc=(struct mt76_dcoc){.attempted=true,.command_attempted=true,.reads=13,.core={0xf000f200,0xf000f200}};

  m->dcoc.complete=true;m->dcoc.ack_validated=true;m->dcoc.reads=26;m->dcoc_submitted=true;
  for(unsigned i=0;i<9;i++)m->dcoc.after[i]=mt76_dcoc_value(i);
  m->skey_mode=true;m->skey_active=true;m->skey_submitted=576;
  m->skey=(struct mt76_skey){.attempted=true,.complete=true,.operations=576,.reads=448,.writes=128,.slots=64,.mode_verified=64,.key_zero=64};
  m->wcid_mode=true;m->wcid_active=true;m->wcid_submitted=1792;
  m->wcid=(struct mt76_wcid){.attempted=true,.complete=true,.operations=1792,.reads=1408,.writes=384,.slots=256,.attributes_zero=256,.addresses_zero=128};
  m->mac_tail_mode=true;m->mac_tail_active=true;m->mac_tail_submitted=26;m->mac_tail=(struct mt76_mac_tail){.attempted=true,.complete=true,.reads=26};
  const unsigned idx[4]={7,8,10,19};for(unsigned i=0;i<4;i++)m->mac_tail.values[idx[i]]=mt76_mac_fixed_initial(i);
  m->mac_fixed_mode=true;m->mac_fixed_active=true;m->mac_fixed_submitted=op;m->mac_fixed=(struct mt76_mac_fixed){.attempted=true,.operations=op};
  unsigned row=op/8;m->mac_fixed.before[row]=mt76_mac_fixed_initial(row);m->mac_fixed.core[2*row]=0xf000f200;
  d->ep0_ring=ring;d->ep0_ring_phys=0x9000;d->ep0_cycle=true;d->descriptor_buffer=buffer;d->descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==17?6:1,0);
  if(fault==1)m->mac_fixed_mode=false;
  if(fault==2)m->mac_fixed_active=false;
  if(fault==3)m->mac_tail.complete=false;
  if(fault==4)m->mac_tail.reads--;
  if(fault==5)m->mac_tail_submitted--;
  if(fault==6)m->mac_tail.values[7]^=1;
  if(fault==7)m->mac_tail.values[8]^=1;
  if(fault==8)m->mac_tail.values[10]^=1;
  if(fault==9)m->mac_tail.values[19]^=1;
  if(fault==10)m->wcid.complete=false;
  if(fault==11)m->mac_fixed_submitted++;
  if(fault==12)m->mac_fixed.complete=true;
  if(fault==13)m->mac_fixed.attempted=false;
  if(fault==14)m->mac_fixed.operations++;
  if(fault==15)m->pending=true;
  if(fault==16)m->skey.complete=false;
  if(fault==18)m->mac_tail_active=false;
  bool w;uint32_t address;unsigned n;uint8_t data[4]={0};assert(mt76_mac_fixed_request(op,&w,&address,&n));
  if(w)for(unsigned j=0;j<4;j++)data[j]=(uint8_t)(mt76_mac_fixed_value(row)>>(8*j));
  if(!fault){assert(!wifi_mac_fixed_transfer(d,op,w,address+1,data,n));assert(!wifi_mac_fixed_transfer(d,op,w,address,data,n-1));}
  assert(wifi_mac_fixed_transfer(d,op,w,address,data,n)==(!fault));
  if(!fault){assert(m->mac_fixed_submitted==op+1 && d->firmware.control_count==1);assert(d->firmware.control_index==address && d->firmware.control_request==(w?6:7) && d->firmware.control_length==4);assert(!wifi_mac_fixed_transfer(d,op,w,address,data,n));}
  else if(fault==17)assert(d->ep0_quarantined && d->firmware.failed && m->mac_fixed_submitted==op+1 && d->firmware.control_count==1);
  else assert(!d->ep0_enqueue);
 }
 puts("xhci MAC fixed: PASS exact controls/order, prior snapshot admission, one attempt and error quarantine");
}

static void test_wifi_mac_route(void){
 for(unsigned warm=0;warm<2;warm++)for(unsigned fault=0;fault<(warm?29u:23u);fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route_mode=true;m->mac_route_active=true;
  m->mac_route=(struct mt76_mcu_mac){.attempted=true,.reads=4,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={0x03ff0233,0x41040}};

  if(warm){
   f->home_resident=true;
   m->bbp_after_mac_mode=m->mac_policy_validate=m->mac_fce_validate=true;
   m->clock_submitted=false;
   m->clock=(struct mt76_clock_probe){.attempted=true,.complete=true,.reads=6,.pbf_before=0x80c00,.pbf_after=0x80c00};
   m->mac_route.before[0]=0x03ff0223;m->mac_route.before[1]=0x41201;
   if(fault==23)f->home_resident=false;
   if(fault==24)f->preparation.attempted=true;
   if(fault==25)m->mac_route.before[0]=0x03ff0233;
   if(fault==26)m->mac_route.before[1]=0x41040;
   if(fault==27)m->mac_policy_validate=false;
   if(fault==28)m->bbp_after_mac_mode=false;
  }
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_route_mode=false;
  if(fault==2)m->mac_route_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_route_submitted=true;
  if(fault==6)m->mac_route.before[0]^=1;
  if(fault==7)m->mac_route.before[1]^=1;
  if(fault==8)m->mac_route.mac_before=1;
  if(fault==9)m->mac_route.core_before=0;
  if(fault==10)m->mac_route.reads=3;
  if(fault==11)m->mac_route.batches_attempted=0;
  if(fault==12)m->mac_route.batches_completed=1;
  if(fault==13)m->mac_route.ack_mask=1;
  if(fault==14)m->mac_route.complete=true;
  if(fault==15)m->mac_route.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  size_t length=mt76_mac_route_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_route_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_route_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_route_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_route_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_route_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_route_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_route_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC route: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_policy(void){
 for(unsigned observe=0;observe<4;observe++)for(unsigned fault=0;fault<(observe==3?33u:28u);fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_observe=observe==1;m->mac_policy_validate=observe==2; m->mac_policy_mode=true;m->mac_policy_active=true;
  m->mac_policy=(struct mt76_mcu_mac){.attempted=true,.reads=6,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={0x7f0020,0x10f0a90,0x4bb80407,7}};

  if(observe==3){
   f->home_resident=true;
   m->bbp_after_mac_mode=m->mac_policy_validate=m->mac_fce_validate=true;
   m->clock_submitted=false;
   m->clock=(struct mt76_clock_probe){.attempted=true,.complete=true,.reads=6,.pbf_before=0x80c00,.pbf_after=0x80c00};
   const uint32_t retained[]={0x7f1020,0xa2490,0x47d01f0f,3};
   memcpy(m->mac_policy.before,retained,sizeof retained);
   if(fault==28)f->home_resident=false;
   if(fault==29)f->upload.attempted=true;
   if(fault==30)m->mac_fce_validate=false;
   if(fault==31)m->mac_policy_validate=false;
   if(fault==32)f->reset_seen=true;
  }
  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_policy_mode=false;
  if(fault==2)m->mac_policy_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_policy_submitted=true;
  if(fault==6)m->mac_policy.before[0]=observe==3?UINT32_MAX:(m->mac_policy.before[0]^1);
  if(fault==7)m->mac_policy.before[1]=observe==3?UINT32_MAX:(m->mac_policy.before[1]^1);
  if(fault==8)m->mac_policy.mac_before=1;
  if(fault==9)m->mac_policy.core_before=0;
  if(fault==10)m->mac_policy.reads=3;
  if(fault==11)m->mac_policy.batches_attempted=0;
  if(fault==12)m->mac_policy.batches_completed=1;
  if(fault==13)m->mac_policy.ack_mask=1;
  if(fault==14)m->mac_policy.complete=true;
  if(fault==15)m->mac_policy.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_policy.before[2]=observe==3?UINT32_MAX:(m->mac_policy.before[2]^1);
  if(fault==24)m->mac_policy.before[3]=observe==3?UINT32_MAX:(m->mac_policy.before[3]^1);
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  size_t length=mt76_mac_policy_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_policy_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_policy_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_policy_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_policy_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_policy_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_policy_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_policy_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC policy: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_protect(void){
 for(unsigned fault=0;fault<32;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_validate=true;m->mac_policy.complete=true;m->mac_policy_submitted=true; m->mac_protect_mode=true;m->mac_protect_active=true;
  m->mac_protect=(struct mt76_mcu_mac){.attempted=true,.reads=6,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={0x100003,0x200003,0x1002004,0x2002084}};

  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_protect_mode=false;
  if(fault==2)m->mac_protect_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_protect_submitted=true;
  if(fault==6)m->mac_protect.before[0]^=1;
  if(fault==7)m->mac_protect.before[1]^=1;
  if(fault==8)m->mac_protect.mac_before=1;
  if(fault==9)m->mac_protect.core_before=0;
  if(fault==10)m->mac_protect.reads=3;
  if(fault==11)m->mac_protect.batches_attempted=0;
  if(fault==12)m->mac_protect.batches_completed=1;
  if(fault==13)m->mac_protect.ack_mask=1;
  if(fault==14)m->mac_protect.complete=true;
  if(fault==15)m->mac_protect.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_protect.before[2]^=1;
  if(fault==24)m->mac_protect.before[3]^=1;
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  if(fault==28)m->mac_policy_validate=false;
  if(fault==29)m->mac_policy.complete=false;
  if(fault==30)m->mac_policy_submitted=false;
  if(fault==31)m->mac_policy_active=true;
  size_t length=mt76_mac_protect_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_protect_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_protect_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_protect_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_protect_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_protect_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_protect_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_protect_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC protection: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_contention(void){
 for(unsigned fault=0;fault<35;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_validate=true;m->mac_policy.complete=true;m->mac_policy_submitted=true; m->mac_protect.complete=true;m->mac_protect_submitted=true; m->mac_contention_mode=true;m->mac_contention_active=true;
  m->mac_contention=(struct mt76_mcu_mac){.attempted=true,.reads=6,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={0x402004,0x802084,0x400243f,0xffff07}};

  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_contention_mode=false;
  if(fault==2)m->mac_contention_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_contention_submitted=true;
  if(fault==6)m->mac_contention.before[0]^=1;
  if(fault==7)m->mac_contention.before[1]^=1;
  if(fault==8)m->mac_contention.mac_before=1;
  if(fault==9)m->mac_contention.core_before=0;
  if(fault==10)m->mac_contention.reads=3;
  if(fault==11)m->mac_contention.batches_attempted=0;
  if(fault==12)m->mac_contention.batches_completed=1;
  if(fault==13)m->mac_contention.ack_mask=1;
  if(fault==14)m->mac_contention.complete=true;
  if(fault==15)m->mac_contention.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_contention.before[2]^=1;
  if(fault==24)m->mac_contention.before[3]^=1;
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  if(fault==28)m->mac_policy_validate=false;
  if(fault==29)m->mac_policy.complete=false;
  if(fault==30)m->mac_policy_submitted=false;
  if(fault==31)m->mac_policy_active=true;
  if(fault==32)m->mac_protect.complete=false;
  if(fault==33)m->mac_protect_submitted=false;
  if(fault==34)m->mac_protect_active=true;
  size_t length=mt76_mac_contention_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_contention_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_contention_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_contention_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_contention_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_contention_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_contention_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_contention_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC contention: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_txsw(void){
 for(unsigned fault=0;fault<38;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_validate=true;m->mac_policy.complete=true;m->mac_policy_submitted=true; m->mac_protect.complete=true;m->mac_protect_submitted=true; m->mac_contention.complete=true;m->mac_contention_submitted=true; m->mac_txsw_mode=true;m->mac_txsw_active=true;
  m->mac_txsw=(struct mt76_mcu_mac){.attempted=true,.reads=6,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={0x204080c,0xc0808,0xc0408,0}};

  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_txsw_mode=false;
  if(fault==2)m->mac_txsw_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_txsw_submitted=true;
  if(fault==6)m->mac_txsw.before[0]^=1;
  if(fault==7)m->mac_txsw.before[1]^=1;
  if(fault==8)m->mac_txsw.mac_before=1;
  if(fault==9)m->mac_txsw.core_before=0;
  if(fault==10)m->mac_txsw.reads=3;
  if(fault==11)m->mac_txsw.batches_attempted=0;
  if(fault==12)m->mac_txsw.batches_completed=1;
  if(fault==13)m->mac_txsw.ack_mask=1;
  if(fault==14)m->mac_txsw.complete=true;
  if(fault==15)m->mac_txsw.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_txsw.before[2]^=1;
  if(fault==24)m->mac_txsw.before[3]^=1;
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  if(fault==28)m->mac_policy_validate=false;
  if(fault==29)m->mac_policy.complete=false;
  if(fault==30)m->mac_policy_submitted=false;
  if(fault==31)m->mac_policy_active=true;
  if(fault==32)m->mac_protect.complete=false;
  if(fault==33)m->mac_protect_submitted=false;
  if(fault==34)m->mac_protect_active=true;
  if(fault==35)m->mac_contention.complete=false;
  if(fault==36)m->mac_contention_submitted=false;
  if(fault==37)m->mac_contention_active=true;
  size_t length=mt76_mac_txsw_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_txsw_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_txsw_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_txsw_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_txsw_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_txsw_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_txsw_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_txsw_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC TX controls: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_vht(void){
 for(unsigned fault=0;fault<44;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_validate=true;m->mac_policy.complete=true;m->mac_policy_submitted=true; m->mac_protect.complete=true;m->mac_protect_submitted=true; m->mac_contention.complete=true;m->mac_contention_submitted=true; m->mac_beacon.complete=true;m->mac_beacon_submitted=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true; m->mac_vht_mode=true;m->mac_vht_active=true;
  m->mac_vht=(struct mt76_mcu_mac){.attempted=true,.reads=6,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={0xe3f02004,0xe3f02084,0xe3f02104,0xedcba988}};

  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_vht_mode=false;
  if(fault==2)m->mac_vht_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_vht_submitted=true;
  if(fault==6)m->mac_vht.before[0]^=1;
  if(fault==7)m->mac_vht.before[1]^=1;
  if(fault==8)m->mac_vht.mac_before=1;
  if(fault==9)m->mac_vht.core_before=0;
  if(fault==10)m->mac_vht.reads=3;
  if(fault==11)m->mac_vht.batches_attempted=0;
  if(fault==12)m->mac_vht.batches_completed=1;
  if(fault==13)m->mac_vht.ack_mask=1;
  if(fault==14)m->mac_vht.complete=true;
  if(fault==15)m->mac_vht.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_vht.before[2]^=1;
  if(fault==24)m->mac_vht.before[3]^=1;
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  if(fault==28)m->mac_policy_validate=false;
  if(fault==29)m->mac_policy.complete=false;
  if(fault==30)m->mac_policy_submitted=false;
  if(fault==31)m->mac_policy_active=true;
  if(fault==32)m->mac_protect.complete=false;
  if(fault==33)m->mac_protect_submitted=false;
  if(fault==34)m->mac_protect_active=true;
  if(fault==35)m->mac_contention.complete=false;
  if(fault==36)m->mac_contention_submitted=false;
  if(fault==37)m->mac_contention_active=true;
  if(fault==38)m->mac_txsw.complete=false;
  if(fault==39)m->mac_txsw_submitted=false;
  if(fault==40)m->mac_txsw_active=true;
  if(fault==41)m->mac_beacon.complete=false;
  if(fault==42)m->mac_beacon_submitted=false;
  if(fault==43)m->mac_beacon_active=true;
  size_t length=mt76_mac_vht_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_vht_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_vht_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_vht_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_vht_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_vht_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_vht_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_vht_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC VHT protection: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_buffer(void){
 for(unsigned fault=0;fault<47;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_validate=true;m->mac_policy.complete=true;m->mac_policy_submitted=true; m->mac_protect.complete=true;m->mac_protect_submitted=true; m->mac_contention.complete=true;m->mac_contention_submitted=true; m->mac_beacon.complete=true;m->mac_beacon_submitted=true;m->mac_txsw.complete=true;m->mac_txsw_submitted=true; m->mac_vht.complete=true;m->mac_vht_submitted=true; m->mac_buffer_mode=true;m->mac_buffer_active=true;
  m->mac_buffer=(struct mt76_mcu_mac){.attempted=true,.reads=6,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={0x1f9f1f1f,0xfe9f,0x3fdc1cf5,0}};

  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_buffer_mode=false;
  if(fault==2)m->mac_buffer_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_buffer_submitted=true;
  if(fault==6)m->mac_buffer.before[0]^=1;
  if(fault==7)m->mac_buffer.before[1]^=1;
  if(fault==8)m->mac_buffer.mac_before=1;
  if(fault==9)m->mac_buffer.core_before=0;
  if(fault==10)m->mac_buffer.reads=3;
  if(fault==11)m->mac_buffer.batches_attempted=0;
  if(fault==12)m->mac_buffer.batches_completed=1;
  if(fault==13)m->mac_buffer.ack_mask=1;
  if(fault==14)m->mac_buffer.complete=true;
  if(fault==15)m->mac_buffer.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_buffer.before[2]^=1;
  if(fault==24)m->mac_buffer.before[3]^=1;
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  if(fault==28)m->mac_policy_validate=false;
  if(fault==29)m->mac_policy.complete=false;
  if(fault==30)m->mac_policy_submitted=false;
  if(fault==31)m->mac_policy_active=true;
  if(fault==32)m->mac_protect.complete=false;
  if(fault==33)m->mac_protect_submitted=false;
  if(fault==34)m->mac_protect_active=true;
  if(fault==35)m->mac_contention.complete=false;
  if(fault==36)m->mac_contention_submitted=false;
  if(fault==37)m->mac_contention_active=true;
  if(fault==38)m->mac_txsw.complete=false;
  if(fault==39)m->mac_txsw_submitted=false;
  if(fault==40)m->mac_txsw_active=true;
  if(fault==41)m->mac_beacon.complete=false;
  if(fault==42)m->mac_beacon_submitted=false;
  if(fault==43)m->mac_beacon_active=true;
  if(fault==44)m->mac_vht.complete=false;
  if(fault==45)m->mac_vht_submitted=false;
  if(fault==46)m->mac_vht_active=true;
  size_t length=mt76_mac_buffer_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_buffer_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_buffer_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_buffer_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_buffer_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_buffer_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_buffer_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_buffer_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC packet buffer: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_beacon(void){
 for(unsigned fault=0;fault<39;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_validate=true;m->mac_policy.complete=true;m->mac_policy_submitted=true; m->mac_protect.complete=true;m->mac_protect_submitted=true; m->mac_contention.complete=true;m->mac_contention_submitted=true; m->mac_txsw.complete=true;m->mac_txsw_submitted=true; m->mac_beacon_mode=true;m->mac_beacon_active=true;
  m->mac_beacon=(struct mt76_mcu_mac){.attempted=true,.reads=4,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={0xece8e4e0,0xfcf8f4f0}};

  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_beacon_mode=false;
  if(fault==2)m->mac_beacon_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_beacon_submitted=true;
  if(fault==6)m->mac_beacon.before[0]^=1;
  if(fault==7)m->mac_beacon.before[1]^=1;
  if(fault==8)m->mac_beacon.mac_before=1;
  if(fault==9)m->mac_beacon.core_before=0;
  if(fault==10)m->mac_beacon.reads=3;
  if(fault==11)m->mac_beacon.batches_attempted=0;
  if(fault==12)m->mac_beacon.batches_completed=1;
  if(fault==13)m->mac_beacon.ack_mask=1;
  if(fault==14)m->mac_beacon.complete=true;
  if(fault==15)m->mac_beacon.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_txsw.complete=false;
  if(fault==24)m->mac_txsw_submitted=false;
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  if(fault==28)m->mac_policy_validate=false;
  if(fault==29)m->mac_policy.complete=false;
  if(fault==30)m->mac_policy_submitted=false;
  if(fault==31)m->mac_policy_active=true;
  if(fault==32)m->mac_protect.complete=false;
  if(fault==33)m->mac_protect_submitted=false;
  if(fault==34)m->mac_protect_active=true;
  if(fault==35)m->mac_contention.complete=false;
  if(fault==36)m->mac_contention_submitted=false;
  if(fault==37)m->mac_contention_active=true;
  if(fault==38)m->mac_txsw_active=true;
  size_t length=mt76_mac_beacon_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_beacon_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_beacon_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_beacon_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_beacon_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_beacon_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_beacon_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_beacon_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC beacon offsets: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_fce(void){
 for(unsigned fault=0;fault<48;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_validate=true;m->mac_policy.complete=true;m->mac_policy_submitted=true; m->mac_protect.complete=true;m->mac_protect_submitted=true; m->mac_contention.complete=true;m->mac_contention_submitted=true; m->mac_txsw.complete=true;m->mac_txsw_submitted=true; m->mac_beacon.complete=true;m->mac_beacon_submitted=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true; m->mac_fce_mode=true;m->mac_fce_active=true;
  m->mac_fce=(struct mt76_mcu_mac){.attempted=true,.reads=4,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={5,0x03ff0223}};

  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_fce_mode=false;
  if(fault==2)m->mac_fce_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_fce_submitted=true;
  if(fault==6)m->mac_fce.before[0]^=1;
  if(fault==7)m->mac_fce.before[1]^=1;
  if(fault==8)m->mac_fce.mac_before=1;
  if(fault==9)m->mac_fce.core_before=0;
  if(fault==10)m->mac_fce.reads=3;
  if(fault==11)m->mac_fce.batches_attempted=0;
  if(fault==12)m->mac_fce.batches_completed=1;
  if(fault==13)m->mac_fce.ack_mask=1;
  if(fault==14)m->mac_fce.complete=true;
  if(fault==15)m->mac_fce.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_txsw.complete=false;
  if(fault==24)m->mac_txsw_submitted=false;
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  if(fault==28)m->mac_policy_validate=false;
  if(fault==29)m->mac_policy.complete=false;
  if(fault==30)m->mac_policy_submitted=false;
  if(fault==31)m->mac_policy_active=true;
  if(fault==32)m->mac_protect.complete=false;
  if(fault==33)m->mac_protect_submitted=false;
  if(fault==34)m->mac_protect_active=true;
  if(fault==35)m->mac_contention.complete=false;
  if(fault==36)m->mac_contention_submitted=false;
  if(fault==37)m->mac_contention_active=true;
  if(fault==38)m->mac_txsw_active=true;
  if(fault==39)m->mac_beacon.complete=false;
  if(fault==40)m->mac_beacon_submitted=false;
  if(fault==41)m->mac_beacon_active=true;
  if(fault==42)m->mac_vht.complete=false;
  if(fault==43)m->mac_vht_submitted=false;
  if(fault==44)m->mac_vht_active=true;
  if(fault==45)m->mac_buffer.complete=false;
  if(fault==46)m->mac_buffer_submitted=false;
  if(fault==47)m->mac_buffer_active=true;
  size_t length=mt76_mac_fce_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_fce_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_fce_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_fce_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_fce_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_fce_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_fce_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_fce_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC FCE observation: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_mac_ampdu(void){
 for(unsigned fault=0;fault<52;fault++){
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb out[64]={0},in[64]={0},events[64]={0};uint8_t tx[200]={0},rx[1024]={0},packet[200],reply[1024];
  struct xhci_device *d=&xhci.devices[0];compact_fixture(d,2);struct xhci_wifi_firmware *f=&d->firmware;struct xhci_wifi_mcu *m=&f->mcu;
  m->compact_active=false;m->compact_limit=2;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;
  m->table_mode=true;m->table_active=true;m->clock_mode=true;m->clock.complete=true;m->clock.written=true;m->clock_submitted=true;m->clock.pbf_after=0x80c00;m->bbp.pbf=0x80c00;
  m->mac_route.complete=true;m->mac_route_submitted=true;
  m->mac_policy_validate=true;m->mac_policy.complete=true;m->mac_policy_submitted=true; m->mac_protect.complete=true;m->mac_protect_submitted=true; m->mac_contention.complete=true;m->mac_contention_submitted=true; m->mac_txsw.complete=true;m->mac_txsw_submitted=true; m->mac_beacon.complete=true;m->mac_beacon_submitted=true;m->mac_vht.complete=true;m->mac_vht_submitted=true;m->mac_buffer.complete=true;m->mac_buffer_submitted=true; m->mac_fce_validate=true;m->mac_fce.complete=true;m->mac_fce_submitted=true; m->mac_ampdu_mode=true;m->mac_ampdu_active=true;
  m->mac_ampdu=(struct mt76_mcu_mac){.attempted=true,.reads=4,.batches_attempted=1,.mac_before=0,.core_before=0xf000f200,.before={UINT32_MAX,0x03ff0223}};

  f->buffer=tx;f->buffer_phys=0x10000;f->ep=(struct xhci_bulk_endpoint){.ring=out,.ring_phys=0x9000,.cycle=true,.dci=16};
  m->buffer=rx;m->buffer_phys=0x20000;m->response=(struct xhci_bulk_endpoint){.ring=in,.ring_phys=0xb000,.cycle=true,.dci=11};
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  for(unsigned n=0;n<2;n++){events[n]=control_event(n?0xb000:0x9000,n?13:1,n?1008:0);events[n].control=(32u<<10)|(1u<<24)|((n?11u:16u)<<16)|1;}
  if(fault==1)m->mac_ampdu_mode=false;
  if(fault==2)m->mac_ampdu_active=false;
  if(fault==3)m->mac_raw_mode=true;
  if(fault==4)m->mac_snapshot_mode=true;
  if(fault==5)m->mac_ampdu_submitted=true;
  if(fault==6)m->mac_ampdu.before[0]^=1;
  if(fault==7)m->mac_ampdu.before[1]^=1;
  if(fault==8)m->mac_ampdu.mac_before=1;
  if(fault==9)m->mac_ampdu.core_before=0;
  if(fault==10)m->mac_ampdu.reads=3;
  if(fault==11)m->mac_ampdu.batches_attempted=0;
  if(fault==12)m->mac_ampdu.batches_completed=1;
  if(fault==13)m->mac_ampdu.ack_mask=1;
  if(fault==14)m->mac_ampdu.complete=true;
  if(fault==15)m->mac_ampdu.attempted=false;
  if(fault==16)m->table.attempted=true;
  if(fault==17)m->table_submitted=1;
  if(fault==18)m->pending=true;
  if(fault==19)m->compact[2].attempted=true;
  if(fault==20)m->clock.complete=false;
  if(fault==21)events[0].status=6u<<24;
  if(fault==22)events[1].status=6u<<24;
  if(fault==23)m->mac_txsw.complete=false;
  if(fault==24)m->mac_txsw_submitted=false;
  if(fault==25)m->mac_route.complete=false;
  if(fault==26)m->mac_route_submitted=false;
  if(fault==27)m->mac_route_active=true;
  if(fault==28)m->mac_policy_validate=false;
  if(fault==29)m->mac_policy.complete=false;
  if(fault==30)m->mac_policy_submitted=false;
  if(fault==31)m->mac_policy_active=true;
  if(fault==32)m->mac_protect.complete=false;
  if(fault==33)m->mac_protect_submitted=false;
  if(fault==34)m->mac_protect_active=true;
  if(fault==35)m->mac_contention.complete=false;
  if(fault==36)m->mac_contention_submitted=false;
  if(fault==37)m->mac_contention_active=true;
  if(fault==38)m->mac_txsw_active=true;
  if(fault==39)m->mac_beacon.complete=false;
  if(fault==40)m->mac_beacon_submitted=false;
  if(fault==41)m->mac_beacon_active=true;
  if(fault==42)m->mac_vht.complete=false;
  if(fault==43)m->mac_vht_submitted=false;
  if(fault==44)m->mac_vht_active=true;
  if(fault==45)m->mac_buffer.complete=false;
  if(fault==46)m->mac_buffer_submitted=false;
  if(fault==47)m->mac_buffer_active=true;
  if(fault==48)m->mac_fce_validate=false;
  if(fault==49)m->mac_fce.complete=false;
  if(fault==50)m->mac_fce_submitted=false;
  if(fault==51)m->mac_fce_active=true;
  size_t length=mt76_mac_ampdu_packet(packet,sizeof packet);
  if(!fault){
   uint32_t value;assert(!wifi_mac_ampdu_read(d,0x1000,&value));
   for(unsigned i=0;i<length;i++)for(unsigned bit=0;bit<8;bit++){packet[i]^=1u<<bit;assert(wifi_mac_ampdu_exchange(d,packet,length,reply,sizeof reply)==-1);packet[i]^=1u<<bit;}
   assert(wifi_mac_ampdu_exchange(d,packet,length-1,reply,sizeof reply)==-1);
  }
  assert(wifi_mac_ampdu_exchange(d,packet,length,reply,sizeof reply)==(fault?-1:16));
  if(!fault){assert(!memcmp(tx,packet,length) && m->mac_ampdu_submitted);assert(m->response.enqueue==1u);assert(wifi_mac_ampdu_exchange(d,packet,length,reply,sizeof reply)==-1);}
  else if(fault==21 || fault==22)assert(m->mac_ampdu_submitted && f->failed && d->ep0_quarantined);
  else assert(!f->ep.enqueue && !m->response.enqueue);
 }
 puts("xhci MAC AMPDU: PASS exact packet, precondition gates, ownership, no retry and quarantine");
}

static void test_wifi_clock(void) {
 for(unsigned pair=0;pair<3;pair++) for(unsigned write=0;write<2;write++)for(unsigned fault=0;fault<26;fault++) {
  reset_test();test_time=0;test_time_step=1000;
  struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
  struct xhci_device d;compact_fixture(&d,2);struct xhci_wifi_mcu *m=&d.firmware.mcu;
  m->table_mode=pair==2;m->clock_pair_mode=pair==1;m->compact_limit=pair==2?2:pair?12:11;m->compact_active=false;m->compact[2]=(struct mt76_mcu_mac){0};m->compact_submitted[2]=0;m->bbp=(struct mt76_bbp_probe){0};
  m->clock_mode=true;m->clock_active=true;
  m->clock=(struct mt76_clock_probe){.attempted=true,.write_attempted=true,.reads=3,.pbf_before=0x80000};
  d.ep0_ring=ring;d.ep0_ring_phys=0x9000;d.ep0_cycle=true;d.descriptor_buffer=buffer;d.descriptor_buffer_phys=(uintptr_t)buffer;
  xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
  events[0]=control_event(0x9020,fault==25?6:1,0);
  if(fault==1)m->clock_mode=false;
  if(fault==2)m->clock_active=false;
  if(fault==3)m->compact_active=true;
  if(fault==4)m->compact_limit=pair?10:12;
  if(fault==5)m->compact_next=3;
  if(fault==6)m->compact[2].attempted=true;
  if(fault==7)m->compact_submitted[2]=1;
  if(fault==8)m->bbp.attempted=true;
  if(fault==9)m->pending=true;
  if(fault==10)m->timing.ack_validated=false;
  if(fault==11)m->compact[1].complete=false;
  if(fault==12)m->identity_validated=false;
  if(fault==13)m->write_validated=false;
  if(fault==14)d.firmware.radio_reset.prepared=false;
  if(fault==15)m->configured=false;
  if(write){
   if(fault==16)m->clock_submitted=true;
   if(fault==17)m->clock.attempted=false;
   if(fault==18)m->clock.write_attempted=false;
   if(fault==19)m->clock.written=true;
   if(fault==20)m->clock.complete=true;
   if(fault==21)m->clock.reads=2;
   if(fault==22)m->clock.mac_before=4;
   if(fault==23)m->clock.status_before=1;
   if(fault==24)m->clock.pbf_before=0x80c00;
   if(!fault){assert(!wifi_clock_write(&d,0x401,0x80c00));assert(!wifi_clock_write(&d,0x400,0x80000));}
   assert(wifi_clock_write(&d,0x400,0x80c00)==(!fault));
   if(!fault){assert(buffer[0]==0 && buffer[1]==12 && buffer[2]==8 && buffer[3]==0);assert(!wifi_clock_write(&d,0x400,0x80c00));}
  }else{
   if(fault>=16 && fault<=24)continue;
   uint32_t value;
   if(!fault)assert(!wifi_clock_read(&d,0x2728,&value));
   assert(wifi_clock_read(&d,0x400,&value)==(!fault));
  }
  if(fault==25)assert(d.ep0_quarantined && d.firmware.failed);
  else if(fault)assert(!d.ep0_enqueue);
  else assert(d.firmware.control_index==0x400 && d.firmware.control_type==(write?0x40:0xc0) && d.firmware.control_request==(write?6:7) && d.firmware.control_length==4);
 }
 puts("xhci clock: PASS exact control transfer, completed-phase ownership, one write and quarantine");
}
static void test_wifi_bbp_reads(void) {
    const uint32_t addresses[]={0x1004,0x1200,0x0400,0x2000};
    for(unsigned reg=0;reg<4;reg++)for(unsigned fault=0;fault<13;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[4096]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.ep0_ring=ring,.ep0_ring_phys=0x9000,
            .ep0_cycle=true,.descriptor_buffer=buffer,.descriptor_buffer_phys=(uintptr_t)buffer};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .radio_reset={.prepared=true},.mcu={.configured=true,.bbp_active=true,
            .format={.complete=true,.ack_mask=3,.batches_completed=2},.mac={.complete=true},
            .identity_validated=true,.write_validated=true,.timing={.complete=true}}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9020,fault==4?6:1,0);
        uint32_t address=addresses[reg],value;
        if(fault==1)d.firmware.mcu.bbp_active=false;
        if(fault==2)d.firmware.mcu.pending=true;
        if(fault==3)address=0x2004;
        if(fault==5)d.firmware.mcu.format.complete=false;
        if(fault==6)d.firmware.mcu.format.ack_mask=1;
        if(fault==7)d.firmware.mcu.format.batches_completed=1;
        if(fault==8)d.firmware.mcu.mac.complete=false;
        if(fault==9)d.firmware.mcu.timing.complete=false;
        if(fault==10)d.firmware.active=false;
        if(fault==11)d.wifi_identity.mac=0;
        if(fault==12)events[0].parameter_low+=16;
        assert(wifi_bbp_read(&d,address,&value)==!fault);
        assert(!freed);
        if(!fault)assert(d.firmware.control_type==0xc0 && d.firmware.control_request==7 &&
            d.firmware.control_index==address && d.firmware.control_length==4);
        if(fault && fault!=4 && fault!=12)assert(d.ep0_enqueue==0);
        if(fault==4 || fault==12)assert(d.ep0_quarantined && d.firmware.failed);
    }
    puts("xhci-bbp-read: PASS exact offsets, prior phase completion, ownership, stale events and quarantine");
}

static void test_wifi_mcu_transport(void) {
    for(unsigned in=0;in<2;in++)for(unsigned fault=0;fault<9;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        struct xhci_trb ring[64]={0},events[64]={0};uint8_t buffer[1024]={0};
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000}};
        struct xhci_wifi_firmware *f=&d->firmware;
        *f=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true,
            .buffer=buffer,.buffer_phys=0x10000,
            .ep={.ring=ring,.ring_phys=0x9000,.cycle=true,.dci=16}};
        f->mcu=(struct xhci_wifi_mcu){.configured=true,.buffer=buffer,.buffer_phys=0x10000,
            .response={.ring=ring,.ring_phys=0x9000,.cycle=true,.dci=11}};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        events[0]=control_event(0x9000,1,0);
        events[0].control=(32u<<10)|(1u<<24)|((in?11u:16u)<<16)|1;
        if(fault==1)events[0].status=(13u<<24)|8;
        if(fault==2)events[0].status=(1u<<24)|33;
        if(fault==3)events[0].control|=4;
        if(fault==4)events[0].parameter_low=0x9010;
        if(fault==5)events[0].control=(32u<<10)|(2u<<24)|((in?11u:16u)<<16)|1;
        if(fault==6)f->ready=false;
        if(fault==7)events[0].status=6u<<24;
        if(fault==8)events[0].control=(32u<<10)|(1u<<24)|(9u<<16)|1;
        int expected=fault==0?32:(fault==1 && in?24:-1);
        assert(wifi_mcu_bulk(d,in,32)==expected);
        assert(!freed);
        if(expected<0 && fault!=6) {
            assert(f->mcu.failed && f->failed && d->ep0_quarantined);
            assert(wifi_mcu_bulk(d,in,32)==-1);
        }
        if(fault==6)assert(!f->mcu.pending && !f->mcu.failed);
    }
    for(unsigned fault=0;fault<5;fault++) {
        reset_test();test_time=0;test_time_step=1000;
        uint8_t input[4096]={0},output[4096]={0};struct xhci_trb commands[64]={0},events[64]={0};
        struct xhci_device d={.present=true,.slot_id=1,.wifi_probe_ok=true,
            .wifi_identity={0x76100002,0x76502000},.input_context=input,
            .input_context_phys=(uintptr_t)input,.output_context=output};
        d.firmware=(struct xhci_wifi_firmware){.ready=true,.active=true,.configured=true};
        xhci.db_base=0x1000;xhci.rt_base=0x2000;xhci.event_ring=events;xhci.event_cycle=true;
        xhci.command_ring=commands;xhci.command_ring_phys=0xa000;xhci.command_cycle=true;
        events[0]=(struct xhci_trb){.parameter_low=0xa000,.status=(fault==1?6u:1u)<<24,
            .control=(XHCI_TRB_TYPE_COMMAND_COMPLETION<<10)|((fault==2?2u:1u)<<24)|1};
        if(fault==3)fail_after=1;
        if(fault==4)d.wifi_identity.mac++;
        assert(configure_wifi_mcu(&d)==!fault);
        assert(!freed);
        if(!fault) {
            assert(context_read32(input,0,1)==(1u|(1u<<11)));
            assert(context_read32(input,12,1)==((3u<<1)|(6u<<3)|(512u<<16)));
            assert((context_read32(input,1,0)>>27)==16);
            assert(!configure_wifi_mcu(&d));
        }
    }
    puts("xhci-mcu: PASS endpoint configuration, bounded IN/OUT, short packets, stale events, quarantine and DMA retention");
}

#include "test_xhci_wifi_rx.inc"
#include "test_xhci_wifi_mac_cycle.inc"
#include "test_xhci_wifi_cal_probe.inc"
#include "test_xhci_wifi_poweron.inc"
#ifdef SRVROS_XHCI_CAL5_MCU_TEST
#include "test_xhci_wifi_cal5_mcu.inc"
#include "test_xhci_wifi_early5.inc"
#include "test_xhci_wifi_survey5.inc"
#endif
#include "test_xhci_wifi_passive.inc"
#include "test_xhci_wifi_channel.inc"
#include "test_xhci_wifi_tune.inc"
#include "test_xhci_wifi_receive.inc"
#include "test_xhci_wifi_scan.inc"
#include "test_xhci_wifi_burst.inc"
#include "test_xhci_wifi_window.inc"

static void test_pa5_refusal(void){
    struct xhci_device d={0};uint32_t v=0;uint8_t packet[16]={0},reply[1024]={0};
    assert(!wifi_pa5_parent(NULL) && !wifi_pa5_parent(&d));
    assert(!wifi_pa5_owned(NULL) && !wifi_pa5_owned(&wifi_pa5));
    assert(!wifi_pa5_transfer(&wifi_pa5,false,0x1004,&v));
    assert(!wifi_pa5_transfer(&wifi_pa5,true,0x518,&v));
    assert(wifi_pa5_exchange(&wifi_pa5,packet,16,reply,sizeof reply)<0);
    assert(!wifi_pa5.submitted && !wifi_pa5.state.attempted);
    assert(!wifi_bbp5_parent(NULL) && !wifi_bbp5_parent(&d));
    assert(!wifi_gain5_owned(NULL) && !wifi_gain5_owned(&wifi_bbp5));
    assert(!wifi_gain5_transfer(&wifi_bbp5,false,0x24,&v));
    assert(!wifi_gain5_transfer(&wifi_bbp5,true,0x24,&v));
    assert(!wifi_bbp5_transfer(&wifi_bbp5,true,0x2320,&v));
    assert(!wifi_bbp5.submitted && !wifi_bbp5.gain.transport.attempted);
    assert(!wifi_held_parent(NULL) && !wifi_held_parent(&d));
    assert(!wifi_held_owned(NULL) && !wifi_held_owned(&wifi_held));
    assert(!wifi_held_transfer(&wifi_held,false,0x1004,&v));
    assert(!wifi_held_transfer(&wifi_held,true,0x518,&v));
    assert(wifi_held_exchange(&wifi_held,packet,16,reply,sizeof reply)<0);
    assert(!wifi_held.submitted && !wifi_held.state.attempted);
    wifi_held_requested=true;assert(!xhci_wifi_capture_held_channel());wifi_held_requested=false;
    assert(!wifi_trim5_parent(NULL) && !wifi_trim5_parent(&d));
    assert(!wifi_trim5_owned(NULL) && !wifi_trim5_owned(&wifi_trim5));
    assert(!wifi_trim5_fields_owned(NULL) && !wifi_trim5_fields_owned(&wifi_trim5));
    assert(!wifi_trim5_fields_read(&wifi_trim5,0x24,&v));
    assert(!wifi_trim5_fields_write(&wifi_trim5,0x24,0));
    assert(!wifi_trim5_fields_wait(&wifi_trim5,2));
    assert(!wifi_trim5_transfer(&wifi_trim5,false,0x1004,&v));
    assert(!wifi_trim5_transfer(&wifi_trim5,true,0x518,&v));
    assert(!wifi_trim5_mac(&wifi_trim5,0,false,0x1004,packet,4));
    assert(wifi_trim5_exchange(&wifi_trim5,packet,16,reply,sizeof reply)<0);
    assert(!wifi_trim5.submitted && !wifi_trim5.gate.submitted && !wifi_trim5.fields.attempted && !wifi_trim5.state.attempted);
    wifi_trim5_requested=true;assert(!xhci_wifi_capture_trim5_channel());wifi_trim5_requested=false;
    wifi_held_requested=true;assert(!xhci_wifi_capture_trim5_channel());wifi_held_requested=false;
    assert(!wifi_dac5_parent(NULL) && !wifi_dac5_parent(&d));
    assert(!wifi_dac5_owned(NULL) && !wifi_dac5_owned(&wifi_dac5));
    assert(!wifi_dac5_read(&wifi_dac5,0x1004,&v));
    assert(!wifi_dac5_read(NULL,0x208,&v));
    assert(wifi_dac5_exchange(&wifi_dac5,packet,16,reply,sizeof reply)<0);
    assert(!wifi_dac5.submitted && !wifi_dac5.state.attempted);
    wifi_dac5_requested=true;assert(!xhci_wifi_capture_dac5());wifi_dac5_requested=false;
    wifi_trim5_requested=true;assert(!xhci_wifi_capture_dac5());wifi_trim5_requested=false;
    wifi_dac5.state.attempted=true;assert(!xhci_wifi_capture_dac5());wifi_dac5.state.attempted=false;
    assert(!wifi_vco5_parent(NULL) && !wifi_vco5_parent(&d));
    assert(!wifi_vco5_owned(NULL) && !wifi_vco5_owned(&wifi_vco5));
    assert(!wifi_vco5_read(&wifi_vco5,0x1004,&v));
    assert(!wifi_vco5_delay(&wifi_vco5,10000));
    assert(wifi_vco5_exchange(&wifi_vco5,packet,16,reply,sizeof reply)<0);
    assert(!wifi_vco5.submitted && !wifi_vco5.delays && !wifi_vco5.state.attempted);
    wifi_vco5_requested=true;assert(!xhci_wifi_capture_vco5());wifi_vco5_requested=false;
    wifi_dac5_requested=true;assert(!xhci_wifi_capture_vco5());wifi_dac5_requested=false;
    wifi_vco5.state.attempted=true;assert(!xhci_wifi_capture_vco5());wifi_vco5.state.attempted=false;
    /* Exact5GHz fresh-field binding must not require the untouched legacy
     * G-band object. This predicate alone still grants no native I/O. */
    assert(!wifi_cal5_fields(NULL) && !wifi_cal5_fields(&d));
    wifi_trim5.d=&d;
    wifi_trim5.fields=(struct mt76_trim_fields){.attempted=true,.complete=true,.valid=true,.reads=24,.writes=2,.polls=2,.blocks=2,.nic0=0xfd11,.nic1=0x1004,.base=0x44,.trim=0x44};
    wifi_trim5.gate=(struct mt76_efuse_map_gate){.phase=15,.block=2,.polls=2,.submitted=26};
    d.firmware.mcu.ant_fields=(struct mt76_ant_fields){.attempted=true,.complete=true,.valid=true,.reads=24,.writes=2,.polls=2,.blocks=2,.antenna=0x17ff,.cfg1=0xffef,.nic0=0xfd11,.nic1=0x1004};
    assert(!d.firmware.mcu.trim_fields.attempted && wifi_cal5_fields(&d));
    for(unsigned n=0;n<7;n++){
        if(n==0)wifi_trim5.fields.complete=false;
        if(n==1)wifi_trim5.fields.nic0^=1;
        if(n==2)wifi_trim5.gate.failed=true;
        if(n==3)wifi_trim5.gate.pending=true;
        if(n==4)wifi_trim5.gate.submitted++;
        if(n==5)wifi_trim5.gate.polls++;
        if(n==6)wifi_trim5.d=NULL;
        assert(!wifi_cal5_fields(&d));
        if(n==0)wifi_trim5.fields.complete=true;
        if(n==1)wifi_trim5.fields.nic0^=1;
        if(n==2)wifi_trim5.gate.failed=false;
        if(n==3)wifi_trim5.gate.pending=false;
        if(n==4)wifi_trim5.gate.submitted--;
        if(n==5)wifi_trim5.gate.polls--;
        wifi_trim5.d=&d;
    }
    assert(wifi_cal5_fields(&d) && !wifi_cal5_owned(&wifi_cal5,false));
    memset(&wifi_trim5,0,sizeof wifi_trim5);memset(&d.firmware.mcu.ant_fields,0,sizeof d.firmware.mcu.ant_fields);
    puts("xhci cal5: PASS fresh5GHz fields with empty legacy object;invalid board/gate/device refuse;scalar proof grants no I/O");
    assert(!wifi_cal5_owned(NULL,false) && !wifi_cal5_owned(&wifi_cal5,true));
    assert(!wifi_cal5_inspect(NULL) && !wifi_cal5_inspect(&wifi_channel_vco5));
    assert(!wifi_cal5_cal_read(&wifi_cal5,0x1004,&v));
    assert(!wifi_cal5_cal_write(&wifi_cal5,0x2124,0xffffff7e));
    assert(!wifi_cal5_command(&wifi_cal5,MT76_POWERON_R,0));
    assert(!wifi_cal5_delay(&wifi_cal5,500,false));
    assert(!wifi_cal5_stop() && !wifi_cal5.operations && !wifi_cal5.posts);
    assert(!wifi_discovery5_owned(NULL,NULL) && !wifi_discovery5_owned(&wifi_cal5,&wifi_cal5.window));
    wifi_discovery5_requested=true;assert(!xhci_wifi_capture_discovery5());wifi_discovery5_requested=false;
    wifi_cal5.attempted=true;assert(!xhci_wifi_capture_discovery5());wifi_cal5.attempted=false;
    wifi_cal5_requested=true;assert(!xhci_wifi_capture_cal5());wifi_cal5_requested=false;
    wifi_cal5.attempted=true;assert(!xhci_wifi_capture_cal5());wifi_cal5.attempted=false;
    assert(!wifi_channel_vco5_parent(NULL) && !wifi_channel_vco5_parent(&d));
    assert(!wifi_channel_vco5_owned(NULL) && !wifi_channel_vco5_owned(&wifi_channel_vco5));
    assert(!wifi_channel_vco5_read(&wifi_channel_vco5,0x1004,&v));
    assert(!wifi_channel_vco5_delay(&wifi_channel_vco5,10000));
    assert(wifi_channel_vco5_exchange(&wifi_channel_vco5,packet,16,reply,sizeof reply)<0);
    assert(!wifi_channel_vco5.submitted && !wifi_channel_vco5.delays && !wifi_channel_vco5.state.attempted);
    wifi_channel_vco5_requested=true;assert(!xhci_wifi_capture_channel_vco5());wifi_channel_vco5_requested=false;
    wifi_vco5_requested=true;assert(!xhci_wifi_capture_channel_vco5());wifi_vco5_requested=false;
    wifi_channel_vco5.state.attempted=true;assert(!xhci_wifi_capture_channel_vco5());wifi_channel_vco5.state.attempted=false;
    puts("xhci channel VCO5: PASS inactive/stale/private parent,read/command/delay,reentrant/replay refusal before USB");
    puts("xhci VCO5: PASS inactive/stale parent,read/command/delay owner,reentrant/replay refuse before USB");
    puts("xhci DAC5: PASS unknown/inactive/stale parent and read/command owner,reentrant/replayed capture refuse before USB");
    puts("xhci trim5: PASS unknown/inactive fresh-field and RF owners, fixed transfer and reentrant profile refuse before USB");
    puts("xhci held: PASS unknown/inactive owner and reentrant profile refuse before USB");
    puts("xhci BBP5: PASS unowned gain/control/read/write and BBP direct transfer refuse before USB");
    puts("xhci PA5: PASS unowned/unknown context refuses direct read/write and MCU exchange before USB");
}
static void test_command_identity(void) {
    reset_test();
    static struct xhci_trb commands[XHCI_TRB_COUNT],events[XHCI_EVENT_TRB_COUNT];
    memset(commands,0,sizeof(commands));memset(events,0,sizeof(events));
    xhci.command_ring=commands;xhci.command_ring_phys=(uint64_t)commands;
    xhci.event_ring=events;xhci.event_ring_phys=(uint64_t)events;
    xhci.command_cycle=xhci.event_cycle=true;xhci.rt_base=0x2000;xhci.db_base=0x1000;
    uint64_t pointer=(uint64_t)commands;
    events[0]=(struct xhci_trb){.parameter_low=(uint32_t)(pointer+16),.parameter_high=(uint32_t)((pointer+16)>>32),.status=1u<<24,.control=1|(33u<<10)|(3u<<24)};
    events[1]=(struct xhci_trb){.parameter_low=(uint32_t)pointer,.parameter_high=(uint32_t)(pointer>>32),.status=1u<<24,.control=1|(33u<<10)|(7u<<24)};
    command_nested=true;
    uint64_t slot=99;assert(submit_command(XHCI_TRB_TYPE_NOOP,0,&slot) && slot==7);
    for(unsigned i=0;i<2*XHCI_TRB_COUNT;i++) {
        uint64_t current=pointer+xhci.command_enqueue*sizeof(*commands);
        events[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=(uint32_t)current,
            .parameter_high=(uint32_t)(current>>32),.status=(i==0?17u:1u)<<24,
            .control=(xhci.event_cycle?1u:0u)|(33u<<10)|(7u<<24)};
        slot=99;assert(submit_command(XHCI_TRB_TYPE_NOOP,0,&slot)==(i!=0));
        assert(slot==(i?7u:99u) && !xhci.command_pending && !xhci.command_failed);
    }
    assert(((commands[XHCI_TRB_COUNT-1].control&1u)!=0)!=xhci.command_cycle);
    memset(events,0,sizeof(events));xhci.event_dequeue=0;xhci.event_cycle=true;
    uint64_t late=pointer+xhci.command_enqueue*sizeof(*commands);
    slot=99;assert(!submit_command(XHCI_TRB_TYPE_NOOP,0,&slot) && slot==99);
    uint64_t enqueue=xhci.command_enqueue;
    static struct xhci_trb saved[XHCI_TRB_COUNT];memcpy(saved,commands,sizeof(saved));
    /* A late success cannot authorize reuse after ambiguous progress. */
    events[0]=(struct xhci_trb){.parameter_low=(uint32_t)late,.parameter_high=(uint32_t)(late>>32),.status=1u<<24,.control=1|(33u<<10)};
    for(unsigned i=0;i<2*XHCI_TRB_COUNT;i++)assert(!submit_command(XHCI_TRB_TYPE_NOOP,0,&slot));
    assert(xhci.command_enqueue==enqueue && !memcmp(saved,commands,sizeof(saved)) && !freed);
    puts("xhci-command: PASS exact identity, timeout, late completion and saturation refusal");
}
static void stop_fixture(void) {
    reset_test();
    static struct xhci_trb commands[XHCI_TRB_COUNT],events[XHCI_EVENT_TRB_COUNT];
    memset(commands,0,sizeof(commands));memset(events,0,sizeof(events));
    xhci.present=xhci.operational=xhci.controller_owned=true;xhci.op_base=0x100;xhci.rt_base=0x2000;xhci.db_base=0x1000;
    xhci.command_ring=commands;xhci.command_ring_phys=(uint64_t)commands;xhci.command_cycle=true;
    xhci.event_ring=events;xhci.event_cycle=true;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBCMD)=XHCI_USBCMD_RUN;
    halt_after=4;
}
static void test_terminal_stop(void) {
    stop_fixture();
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBCMD)=UINT32_MAX;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBSTS)=UINT32_MAX;
    assert(!halt_controller()); /* Inaccessible MMIO is not a halt acknowledgement. */
    stop_fixture();reject_halt=true;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBSTS)=XHCI_USBSTS_HCH;
    assert(!halt_controller()); /* Stale HCH cannot override rejected R/S write. */
    stop_fixture();xhci.controller_owned=false;assert(!xhci_stop() && !halt_writes && xhci.operational);
    stop_fixture();test_space=2;assert(!xhci_stop() && xhci.operational);test_space=1;
    struct xhci_network network={.ready=true,.registered=true};
    struct xhci_device *d=&xhci.devices[0];
    *d=(struct xhci_device){.present=true,.slot_id=1,.network=&network,.bulk_buffer_phys=0x9000};
    xhci.sync_users=1;retire_ready=false;
    assert(!xhci_stop() && xhci.stopping && !xhci.operational && !halt_writes);
    xhci.sync_users=0;assert(!xhci_stop() && !halt_writes);
    retire_ready=true;
    xhci.event_ring[0]=(struct xhci_trb){.control=1|(32u<<10)|(1u<<24)};
    xhci.event_ring[1]=(struct xhci_trb){.control=1|(33u<<10)};
    assert(xhci_stop() && xhci.stopped && xhci.stop_events==2 && !network.registered);
    assert(d->bulk_buffer_phys==0x9000 && !freed && retire_calls==3);
    unsigned writes=halt_writes;assert(xhci_stop() && halt_writes==writes);
    uint64_t slot=99;assert(!submit_command(XHCI_TRB_TYPE_NOOP,0,&slot) && slot==99);
    stop_fixture();stop_on_doorbell=true;slot=99;
    assert(!submit_command(XHCI_TRB_TYPE_NOOP,0,&slot) && slot==99 && !xhci.sync_users);
    assert(xhci_stop() && !freed);
    stop_fixture();stop_on_doorbell=true;
    struct xhci_device control={.slot_id=1,.ep0_ring=xhci.command_ring,
        .ep0_ring_phys=xhci.command_ring_phys,.ep0_cycle=true};
    struct usb_setup_packet setup={0};
    assert(!control_transfer(&control,&setup,0,0,false) && !xhci.sync_users);
    assert(xhci_stop());
    stop_fixture();
    static uint8_t bounce[4096],caller[64];
    d=&xhci.devices[0];*d=(struct xhci_device){.present=true,.slot_id=1,.bulk_buffer=bounce,
        .bulk_buffer_phys=(uint64_t)bounce};
    d->bulk_ep[1]=(struct xhci_bulk_endpoint){.dci=3,.ring=xhci.command_ring,
        .ring_phys=xhci.command_ring_phys,.cycle=true};
    test_time=0;test_time_step=1000;test_io_active=true;stop_on_wait=true;uint32_t actual=99;
    assert(!storage_bulk_transfer(d,true,caller,sizeof(caller),&actual));
    assert(!stop_on_wait && !xhci.sync_users && actual==99 && !freed);
    test_io_active=false;assert(xhci_stop());
    stop_fixture();halt_after=0;assert(!xhci_stop() && !xhci.stopped && !freed);
    halt_after=1;assert(xhci_stop()); /* Explicit retry after a late acknowledgement. */
    stop_fixture();event_flood=true;xhci.event_ring[0]=(struct xhci_trb){.control=1|(32u<<10)};
    assert(!xhci_stop() && !xhci.stopped && !freed);event_flood=false;
    assert(xhci_stop() && !freed);
    puts("xhci-stop: PASS verified halt, caller/provider drain, in-call cancellation, bounded events, retry and pinned backing");
}
static struct xhci_device *control_fixture(void) {
    stop_fixture();xhci.port_count=1;halt_after=0;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS)=XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
    struct xhci_device *d=&xhci.devices[0];
    *d=(struct xhci_device){.present=true,.configured=true,.slot_id=1,.port_id=1,.speed=1};
    assert(allocate_device_runtime(d));return d;
}
static void test_ep0_recovery(void) {
    struct usb_setup_packet setup={.request=USB_REQ_GET_STATUS,.length=4};
    for(unsigned stage=0;stage<3;stage++) {
        struct xhci_device *d=control_fixture();control_model=d;control_model_cc=6;control_model_stage=stage;
        d->ep0_enqueue=62; /* Setup/Data/Status straddle the Link TRB. */
        assert(!control_transfer(d,&setup,d->descriptor_buffer_phys,4,true));
        assert(d->control_failed && !d->control_pending && d->control_completion==6 && !xhci.sync_users);
        uint64_t old=d->ep0_ring_phys,allocated=pool_used;
        xhci.sync_users=1;assert(!xhci_recover_control(1) && pool_used==allocated);xhci.sync_users=0;
        d->parent_slot_id=2;assert(!xhci_recover_control(1) && pool_used==allocated);d->parent_slot_id=0;
        d->storage.block=(struct block_device *)1;
        assert(!xhci_recover_control(1) && pool_used==allocated);d->storage.block=NULL;
        recovery_auto=true;assert(xhci_recover_control(1));
        assert(recovery_commands==2 && !d->control_failed && d->retired_ep0_ring_phys==old &&
            d->ep0_ring_phys!=old && d->ep0_enqueue==0 && d->ep0_cycle && !freed);
        struct xhci_trb late={.parameter_low=(uint32_t)old,.parameter_high=old>>32,
            .status=6u<<24,.control=(32u<<10)|(1u<<24)|(1u<<16)};
        assert(!control_event_result(d,&late));
        control_model_cc=1;assert(control_transfer(d,&setup,d->descriptor_buffer_phys,4,true));
        assert(!xhci_recover_control(1) && recovery_commands==2 && pool_used==allocated+1);
    }
    for(unsigned failure=0;failure<6;failure++) {
        struct xhci_device *d=control_fixture();d->control_failed=true;d->control_completion=6;
        context_write32(d->output_context,1,0,2);recovery_auto=true;
        if(failure<2)recovery_fail_at=failure+1;
        if(failure==2 || failure==3)recovery_timeout_at=failure-1;
        if(failure==4)recovery_bad_dequeue=true;
        if(failure==5)recovery_wrong_slot=true;
        uint64_t old=d->ep0_ring_phys;
        assert(!xhci_recover_control(1) && d->control_failed && d->ep0_ring_phys==old &&
            d->retired_ep0_ring_phys && d->control_recovery_attempted && !freed);
        assert(!xhci_recover_control(1));
    }
    struct xhci_device *d=control_fixture();
    assert(!control_transfer(d,&setup,d->descriptor_buffer_phys,4,true));
    assert(d->control_pending && !d->control_completion && !xhci_recover_control(1));
    puts("xhci-ep0: PASS every TD stage/wrap, fresh dequeue, no replay, wrong state/owner/storage/command refusal and retained rings");
}
#include "test_xhci_usb_tree.inc"

static void test_hub_changes(void) {
    struct xhci_device *hub=control_fixture();hub->hub_ports=2;
    struct xhci_device *child=&xhci.devices[1],*grandchild=&xhci.devices[2],*sibling=&xhci.devices[3];
    *child=(struct xhci_device){.present=true,.configured=true,.slot_id=2,.port_id=1,.parent_slot_id=1,.hub_port_id=1};
    *grandchild=(struct xhci_device){.present=true,.configured=true,.slot_id=3,.port_id=1,.parent_slot_id=2,.hub_port_id=1};
    *sibling=(struct xhci_device){.present=true,.configured=true,.slot_id=4,.port_id=1,.parent_slot_id=1,.hub_port_id=2};
    control_model=hub;hub_model_status=3|(1u<<16); /* CCS high after missed unplug/replug. */
    test_time=100;test_time_step=0;
    service_hub_changes();assert(hub->hub_status_pending && hub->control_pending && !child->removed);
    struct xhci_trb event;assert(poll_event(&event));dispatch_transfer_event(&event);
    assert(child->removed && grandchild->removed && sibling->configured && !sibling->removed &&
        !hub->removed && !hub->control_pending && hub->hub_poll_port==2 && !freed);
    hub_model_status=3;service_hub_changes();assert(poll_event(&event));dispatch_transfer_event(&event);
    assert(!sibling->removed && hub->hub_poll_port==1);
    /* Short status refuses stale trailing bytes, even with later successful Status. */
    control_model=NULL;service_hub_changes();assert(hub->hub_status_pending);
    uint64_t ptr=hub->control_td[1];event=(struct xhci_trb){.parameter_low=(uint32_t)ptr,.parameter_high=ptr>>32,
        .status=(13u<<24)|2,.control=(32u<<10)|(1u<<24)|(1u<<16)};
    dispatch_transfer_event(&event);assert(hub->hub_status_pending);
    ptr=hub->control_td[2];event.parameter_low=ptr;event.parameter_high=ptr>>32;event.status=1u<<24;
    dispatch_transfer_event(&event);assert(hub->removed && sibling->removed && !freed);
    hub=control_fixture();hub->hub_ports=1;test_time=100;test_time_step=0;
    service_hub_changes();assert(hub->control_pending);
    test_time=2000100;service_hub_changes();assert(hub->removed && hub->control_pending && !freed);
    uint64_t enqueue=hub->ep0_enqueue;service_hub_changes();assert(hub->ep0_enqueue==enqueue);
    /* A reset bit stuck high must never be reported as successful enumeration. */
    hub=control_fixture();hub->hub_ports=1;control_model=hub;hub_model_status=3|(1u<<4);
    uint32_t status=0xdeadbeef;
    assert(!reset_connected_hub_port(hub,1,hub_model_status,&status,0) && status==0xdeadbeef && !xhci.hub_ports_reset);
    hub=control_fixture();hub->hub_ports=1;control_model=hub;hub_model_status=3;
    assert(!reset_connected_hub_port(hub,1,hub_model_status,&status,0) && !xhci.hub_ports_reset); /* Rejected reset with stale enable. */
    hub=control_fixture();hub->hub_ports=1;control_model=hub;hub_model_status=3|(1u<<20);control_fail_clear=true;
    assert(!reset_connected_hub_port(hub,1,hub_model_status,&status,0) && hub->control_failed && hub->control_completion==6 && !xhci.hub_ports_reset);
    puts("xhci-hub-change: PASS asynchronous poll, missed disconnect, descendant/sibling isolation, short/timeout quarantine and stuck reset refusal");
}

static void test_wifi_hub_path(void) {
    struct xhci_device *hub=control_fixture();
    hub->addressed=true;hub->speed=3;hub->hub_ports=4;hub->hub_poll_port=2;
    struct xhci_device *wifi=&xhci.devices[1],*sibling=&xhci.devices[2];
    *wifi=(struct xhci_device){.present=true,.addressed=true,.slot_id=2,.port_id=1,
        .speed=3,.parent_slot_id=1,.hub_port_id=2,.route_string=2,.wifi_probe_ok=true};
    *sibling=(struct xhci_device){.present=true,.addressed=true,.slot_id=3,.port_id=1,
        .speed=3,.parent_slot_id=1,.hub_port_id=4,.route_string=4};
    wifi->firmware.configured=wifi->firmware.ready=true;
    wifi->firmware.mcu.configured=wifi->firmware.mcu.rx.configured=true;
    wifi->firmware.mcu.scan_batch_mode=wifi->firmware.mcu.scan.batch.complete=true;
    assert(!wifi_scan_service_present(wifi));
    control_model=hub;hub_model_status=0x503;test_time=100;test_time_step=0;
    service_hub_changes();
    struct xhci_trb event;assert(poll_event(&event));dispatch_transfer_event(&event);
    assert(wifi_scan_service_present(wifi) && !wifi_hub_path_present(sibling));
    wifi_desktop5.device=wifi;assert(wifi_desktop5_present(&wifi_desktop5));
    wifi->route_string=4;assert(!wifi_scan_service_present(wifi));wifi->route_string=2;
    hub->ep0_quarantined=true;assert(!wifi_desktop5_present(&wifi_desktop5));hub->ep0_quarantined=false;
    uint32_t *root=(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS);
    *root|=XHCI_PORTSC_CSC;assert(!wifi_scan_service_present(wifi));*root&=~XHCI_PORTSC_CSC;
    apply_hub_port_status(hub,4,0x100);
    assert(sibling->removed && wifi_scan_service_present(wifi));
    apply_hub_port_status(hub,2,0x10503); /* Old leaf cannot survive a latched reconnect. */
    assert(wifi->removed && !wifi_desktop5_present(&wifi_desktop5) && !hub->removed);
    apply_hub_port_status(hub,2,0x503);assert(!wifi_scan_service_present(wifi));
    wifi_desktop5.device=NULL;
    puts("xhci-wifi-hub: PASS live port required, sibling removal isolated, lost route and latched reconnect rejected");
}

static unsigned rtl_probe_case,rtl_probe_hub_requests,rtl_probe_device_requests;
static const uint8_t rtl_probe_config[]={
    9,2,46,0,1,1,0,0x80,250,9,4,0,0,4,0xff,0xff,0xff,0,
    7,5,0x81,2,0,2,0,7,5,2,2,0,2,0,7,5,3,2,0,2,0,7,5,0x84,3,64,0,1
};

static void rtl_probe_model(uint64_t offset,uint32_t value) {
    if(value!=1 || offset<=xhci.db_base || offset>xhci.db_base+4*4)return;
    unsigned slot=(unsigned)(offset-xhci.db_base)/4;
    assert(slot==1 || slot==2);
    struct xhci_device *d=&xhci.devices[slot-1];
    bool strict=strict_control.device==d;
    uint64_t setup_ptr=strict?strict_control.setup:d->control_td[0];
    uint64_t status_ptr=strict?strict_control.status:d->control_td[d->control_td_count-1];
    const struct xhci_trb *setup=(const struct xhci_trb *)(uintptr_t)setup_ptr;
    uint32_t control=(32u<<10)|(slot<<24)|(1u<<16)|(xhci.event_cycle?1u:0u);
    unsigned event=xhci.event_dequeue;
    if(slot==1) {
        assert(!strict && setup->parameter_low==0x000000a3 && setup->parameter_high==0x00040001);
        rtl_probe_hub_requests++;
        uint32_t status=0x503;
        if(rtl_probe_case==5 || (rtl_probe_case==9 && rtl_probe_hub_requests==2))status|=1u<<16;
        for(unsigned i=0;i<4;i++)d->descriptor_buffer[i]=status>>(8*i);
    } else {
        switch(++rtl_probe_device_requests) {
        case 1:
            assert(!strict && setup->parameter_low==0x02000680 && setup->parameter_high==0x002e0000);
            memcpy(d->descriptor_buffer,rtl_probe_config,sizeof rtl_probe_config);
            if(rtl_probe_case==6)d->descriptor_buffer[20]^=1;
            break;
        case 2:
            assert(!strict && setup->parameter_low==0x00010900 && setup->parameter_high==0);
            break;
        case 3:
            assert(strict && setup->parameter_low==0x00f005c0 && setup->parameter_high==0x00040000);
            d->descriptor_buffer[0]=0x37;d->descriptor_buffer[1]=7;d->descriptor_buffer[2]=0x40;
            d->descriptor_buffer[3]=rtl_probe_case==8?0x0c:0x04;
            if(rtl_probe_case==7) {
                uint64_t data_ptr=strict_control.data;
                xhci.event_ring[event++]=(struct xhci_trb){.parameter_low=(uint32_t)data_ptr,
                    .parameter_high=data_ptr>>32,.status=(13u<<24)|1,.control=control};
            }
            if(rtl_probe_case==10) {
                xhci.event_ring[event]=(struct xhci_trb){.parameter_low=(uint32_t)setup_ptr,
                    .parameter_high=setup_ptr>>32,.status=6u<<24,.control=control};
                return;
            }
            break;
        case 4:
            assert(strict && setup->parameter_low==0x000a05c0 && setup->parameter_high==0x00010000);
            d->descriptor_buffer[0]=0x20;
            break;
        case 5:
            assert(strict && setup->parameter_low==0x008005c0 && setup->parameter_high==0x00010000);
            d->descriptor_buffer[0]=0;
            break;
        default:assert(false);
        }
    }
    xhci.event_ring[event]=(struct xhci_trb){.parameter_low=(uint32_t)status_ptr,
        .parameter_high=status_ptr>>32,.status=1u<<24,.control=control};
}

static struct xhci_device *rtl_hub_fixture(void) {
    struct xhci_device *hub=control_fixture();
    hub->addressed=true;hub->speed=3;hub->hub_ports=4;hub->vendor_id=0x05e3;hub->product_id=0x0608;
    struct xhci_device *rtl=&xhci.devices[1],*edimax=&xhci.devices[2],*netgear=&xhci.devices[3];
    *rtl=(struct xhci_device){.present=true,.addressed=true,.slot_id=2,.port_id=1,
        .speed=3,.parent_slot_id=1,.hub_port_id=1,.route_string=1,.vendor_id=0x0bda,
        .product_id=0x8176,.device_bcd=0x0200,.configuration_count=1,.ep0_max_packet=64};
    *edimax=(struct xhci_device){.present=true,.addressed=true,.slot_id=3,.port_id=1,
        .speed=3,.parent_slot_id=1,.hub_port_id=2,.route_string=2,.vendor_id=0x7392,.product_id=0xa711};
    *netgear=(struct xhci_device){.present=true,.addressed=true,.slot_id=4,.port_id=1,
        .speed=3,.parent_slot_id=1,.hub_port_id=4,.route_string=4,.vendor_id=0x0846,.product_id=0x9055};
    assert(allocate_device_runtime(rtl));
    return rtl;
}

static void test_rtl8188cu_probe(void) {
    static const unsigned hub_calls[]={2,0,0,0,0,1,1,1,1,2,1};
    static const unsigned device_calls[]={5,0,0,0,0,0,1,3,3,5,3};
    for(rtl_probe_case=0;rtl_probe_case<sizeof hub_calls/sizeof hub_calls[0];rtl_probe_case++) {
        rtl_probe_hub_requests=rtl_probe_device_requests=0;
        struct xhci_device *rtl=rtl_hub_fixture(), *hub=&xhci.devices[0];
        struct xhci_device *edimax=&xhci.devices[2],*netgear=&xhci.devices[3];
        if(rtl_probe_case==1)rtl->present=false;
        if(rtl_probe_case==2){netgear->vendor_id=0x0bda;netgear->product_id=0x8176;}
        if(rtl_probe_case==3)rtl->device_bcd=0x0100;
        if(rtl_probe_case==4)rtl->route_string=2;
        native_boundary_mmio_hook=rtl_probe_model;
        assert(xhci_rtl8188cu_capture_identity()==(rtl_probe_case==0));
        assert(!xhci_rtl8188cu_capture_identity());
        assert(rtl_probe_hub_requests==hub_calls[rtl_probe_case]);
        assert(rtl_probe_device_requests==device_calls[rtl_probe_case]);
        assert(!hub->removed && !edimax->removed && !netgear->removed &&
            !edimax->control_success && !netgear->control_success);
        assert(!xhci.sync_users && !strict_control.device && !network_count);
        assert(rtl->ep0_quarantined==(rtl_probe_case==10));
        assert(rtl->removed==(rtl_probe_case==5 || rtl_probe_case==9));
    }
    native_boundary_mmio_hook=NULL;
    puts("rtl8188cu: PASS native hub and EP0 path, three exact reads, sibling isolation and 10 refusal cases");
}

enum rtl_fw_fault {
    RTL_FW_NORMAL,RTL_FW_BAD_IMAGE,RTL_FW_WARM,RTL_FW_POWER,RTL_FW_RADIO,
    RTL_FW_SHORT,RTL_FW_CHECKSUM,RTL_FW_READY,RTL_FW_REPLACED,RTL_FW_CLOCK,
    RTL_FW_ENABLE_DROPPED,RTL_FW_PAGE_DROPPED,RTL_FW_POWER_SAMPLE,
    RTL_FW_ISO_ALREADY_CLEAR,RTL_FW_ISO_UNEXPECTED,RTL_FW_ISO_READBACK,RTL_FW_ISO_HIGH_BYTE,
};
static struct {
    const uint8_t *image;
    enum rtl_fw_fault fault;
    unsigned bytes,blocks,ports,writes,pages,arm_writes,mac_on_writes,iso_clears;
    uint8_t *shared_regs;
    bool rx_drift;
    uint8_t regs[0x101];
} rtl_fw_model;

static void rtl_firmware_completion(uint64_t pointer,unsigned slot,unsigned cc,unsigned residue) {
    xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){
        .parameter_low=(uint32_t)pointer,.parameter_high=pointer>>32,.status=(cc<<24)|residue,
        .control=(32u<<10)|(slot<<24)|(1u<<16)|(xhci.event_cycle?1u:0u),
    };
}

enum rtl8822bu_probe_case {
    BU_OK,BU_ABSENT,BU_DUPLICATE,BU_WRONG_REV,BU_WRONG_HUB,BU_REPLACED,BU_DESCRIPTOR,
    BU_CONFIG_FAILED,BU_SHORT,BU_STALL,BU_WRONG_CHIP,BU_REPLACED_AFTER,
};
static enum rtl8822bu_probe_case bu_probe_case;
static unsigned bu_hub_reads,bu_leaf_requests;

static void rtl8822bu_probe_model(uint64_t offset,uint32_t value) {
    if(value!=1 || offset<=xhci.db_base || offset>xhci.db_base+4*4)return;
    unsigned slot=(offset-xhci.db_base)/4;
    assert(slot==1 || slot==4);
    struct xhci_device *d=&xhci.devices[slot-1];
    bool vendor=slot==4 && bu_leaf_requests==2;
    uint64_t pointer=vendor?strict_control.status:d->control_td[d->control_td_count-1];
    if(slot==1) {
        const struct xhci_trb *setup=(const void *)(uintptr_t)d->control_td[0];
        assert(setup->parameter_low==0xa3 && setup->parameter_high==0x00040004);
        bu_hub_reads++;
        uint32_t status=0x503;
        if(bu_probe_case==BU_REPLACED || (bu_probe_case==BU_REPLACED_AFTER && bu_hub_reads==2))status|=1u<<16;
        for(unsigned i=0;i<4;i++)d->descriptor_buffer[i]=status>>(8*i);
    } else {
        const struct xhci_trb *setup=(const void *)(uintptr_t)(vendor?strict_control.setup:d->control_td[0]);
        switch(++bu_leaf_requests) {
        case 1: {
            static const uint8_t configuration[]={
                9,2,53,0,1,1,0,0x80,250,9,4,0,0,5,0xff,0xff,0xff,2,
                7,5,0x84,2,0,2,0,7,5,5,2,0,2,0,7,5,6,2,0,2,0,7,5,0x87,3,64,0,3,7,5,8,2,0,2,0,
            };
            assert(setup->parameter_low==0x02000680 && setup->parameter_high==0x00350000);
            memcpy(d->descriptor_buffer,configuration,sizeof configuration);
            if(bu_probe_case==BU_DESCRIPTOR)d->descriptor_buffer[20]^=1;
            break;
        }
        case 2:
            assert(setup->parameter_low==0x00010900 && setup->parameter_high==0);
            if(bu_probe_case==BU_CONFIG_FAILED){rtl_firmware_completion(pointer,slot,6,0);return;}
            break;
        case 3: {
            assert(strict_control.device==d && strict_control.data_in && strict_control.length==4);
            assert(setup->parameter_low==0x00f005c0 && setup->parameter_high==0x00040000);
            uint8_t bytes[]={0x35,0x3d,0x49,bu_probe_case==BU_WRONG_CHIP?4:12};
            memcpy(d->descriptor_buffer,bytes,sizeof bytes);
            if(bu_probe_case==BU_STALL){rtl_firmware_completion(strict_control.setup,slot,6,0);return;}
            if(bu_probe_case==BU_SHORT){
                unsigned head=xhci.event_dequeue,next=(head+1)%XHCI_EVENT_TRB_COUNT;
                rtl_firmware_completion(pointer,slot,1,0);
                xhci.event_ring[next]=xhci.event_ring[head];
                if(!next)xhci.event_ring[next].control^=1;
                rtl_firmware_completion(strict_control.data,slot,13,1);
                return;
            }
            break;
        }
        default:assert(false);
        }
    }
    rtl_firmware_completion(pointer,slot,1,0);
}

static void test_rtl8822bu_probe(void) {
    for(bu_probe_case=BU_OK;bu_probe_case<=BU_REPLACED_AFTER;bu_probe_case++) {
        struct xhci_device *rtl=rtl_hub_fixture(),*hub=&xhci.devices[0],*d=&xhci.devices[3];
        d->device_bcd=0x0210;d->configuration_count=1;d->ep0_max_packet=64;
        assert(allocate_device_runtime(d));
        if(bu_probe_case==BU_ABSENT)d->present=false;
        if(bu_probe_case==BU_DUPLICATE){rtl->vendor_id=d->vendor_id;rtl->product_id=d->product_id;}
        if(bu_probe_case==BU_WRONG_REV)d->device_bcd++;
        if(bu_probe_case==BU_WRONG_HUB)hub->product_id++;
        bu_hub_reads=bu_leaf_requests=0;
        native_boundary_mmio_hook=rtl8822bu_probe_model;
        assert(xhci_rtl8822bu_capture_identity()==(bu_probe_case==BU_OK));
        unsigned leaf_requests=bu_probe_case>BU_OK && bu_probe_case<=BU_REPLACED?0:bu_probe_case==BU_DESCRIPTOR?1:
            bu_probe_case==BU_CONFIG_FAILED?2:3;
        assert(bu_leaf_requests==leaf_requests);
        unsigned hub_reads=bu_probe_case==BU_OK || bu_probe_case>=BU_WRONG_CHIP?2:
            bu_probe_case<=BU_WRONG_HUB?0:1;
        assert(bu_hub_reads==hub_reads);
        assert(!rtl->removed && !rtl->control_success && !xhci.devices[2].removed &&
            !xhci.devices[2].control_success && !network_count && !d->configured);
        assert(!xhci_rtl8822bu_capture_identity() && bu_leaf_requests==leaf_requests);
    }
    native_boundary_mmio_hook=NULL;
    puts("rtl8822bu: PASS native Netgear USB2 route, one exact read, sibling isolation and eleven refusal cases");
}

#include "fixtures/wpa2-handshake-synthetic.h"
#include "test_xhci_rtl8822bu_firmware.inc"

static void rtl_firmware_model(uint64_t offset,uint32_t value) {
    if(value!=1 || offset<=xhci.db_base || offset>xhci.db_base+4*4)return;
    unsigned slot=(unsigned)(offset-xhci.db_base)/4;
    assert(slot==1 || slot==2);
    struct xhci_device *d=&xhci.devices[slot-1];
    struct xhci_device *rtl=&xhci.devices[1];
    assert(rtl->rtl8188cu_firmware_active);
    if(slot==1) {
        const struct xhci_trb *setup=(const struct xhci_trb *)(uintptr_t)d->control_td[0];
        assert(setup->parameter_low==0x000000a3 && setup->parameter_high==0x00040001);
        rtl_fw_model.ports++;
        uint32_t status=0x503;
        if(rtl_fw_model.fault==RTL_FW_REPLACED && rtl_fw_model.ports==3)status|=1u<<16;
        for(unsigned i=0;i<4;i++)d->descriptor_buffer[i]=status>>(8*i);
        rtl_firmware_completion(d->control_td[d->control_td_count-1],slot,1,0);
        return;
    }
    assert(strict_control.device==d && !d->firmware.active && d->control_pending);
    const struct xhci_trb *setup=(const struct xhci_trb *)(uintptr_t)strict_control.setup;
    const struct xhci_trb *data=(const struct xhci_trb *)(uintptr_t)strict_control.data;
    unsigned reg=setup->parameter_low>>16, length=setup->parameter_high>>16;
    assert((setup->parameter_low&0xffff)==(strict_control.data_in?0x05c0:0x0540));
    assert((setup->parameter_high&0xffff)==0 && length==strict_control.length);
    assert(((uint64_t)data->parameter_high<<32 | data->parameter_low)==d->descriptor_buffer_phys);
    assert(data->status==length && !!(data->control&XHCI_DATA_DIR_IN)==strict_control.data_in);
    uint8_t *regs=rtl_fw_model.shared_regs?rtl_fw_model.shared_regs:rtl_fw_model.regs;
    if(strict_control.data_in) {
        assert(reg+length<=sizeof rtl_fw_model.regs && (length==1 || length==2 || length==4));
        if(reg==0x00 && length==2 && rtl_fw_model.mac_on_writes && rtl_fw_model.fault==RTL_FW_POWER_SAMPLE) {
            rtl_firmware_completion(strict_control.status,slot,6,0);
            return;
        }
        memcpy(d->descriptor_buffer,regs+reg,length);
    } else if(reg>=0x1000) {
        unsigned bytes=rtl_fw_model.bytes;
        unsigned expected=RTL8188CU_IMAGE_SIZE-RTL8188CU_HEADER_SIZE-bytes;
        expected=expected>=64?64:expected>=8?8:1;
        assert(reg==0x1000+bytes%4096 && length==expected && (regs[0x82]&7)==bytes/4096);
        assert((regs[0x80]&7)==5 && rtl_fw_model.arm_writes==1);
        assert(!memcmp(d->descriptor_buffer,rtl_fw_model.image+RTL8188CU_HEADER_SIZE+bytes,length));
        if(rtl_fw_model.fault==RTL_FW_SHORT && rtl_fw_model.blocks==64) {
            rtl_firmware_completion(strict_control.data,slot,13,1);
            return;
        }
        rtl_fw_model.bytes+=length;
        rtl_fw_model.blocks++;
        if(rtl_fw_model.bytes==RTL8188CU_IMAGE_SIZE-RTL8188CU_HEADER_SIZE &&
           rtl_fw_model.fault==RTL_FW_CHECKSUM)regs[0x80]&=~4;
    } else {
        rtl_fw_model.writes++;
        const uint8_t *buffer=d->descriptor_buffer;
        uint8_t old_cpu=regs[3],old_status=regs[0x80];
        switch(reg) {
        case 0x00:
            assert(length==1 && !buffer[0] && !rtl_fw_model.mac_on_writes);
            if(d->rtl8188cu_power_valid==1) {
                assert(rtl_fw_model.writes==1 && regs[0]==0xf8 && regs[1]==0x82);
                rtl_fw_model.iso_clears++;
                if(rtl_fw_model.fault==RTL_FW_ISO_READBACK) {
                    rtl_firmware_completion(strict_control.status,slot,1,0);
                    return;
                }
                if(rtl_fw_model.fault==RTL_FW_ISO_HIGH_BYTE)regs[1]=0x80;
            }
            break;
        case 0x02: assert(length==2 && buffer[0]==regs[2] && !((buffer[1]^old_cpu)&~4));break;
        case 0x04: assert(length==2 && (buffer[1]&1));break;
        case 0x11: assert(length==1 && buffer[0]==0x2b && regs[0]==0 && regs[1]==0x82);break;
        case 0x1c: assert(length==1 && buffer[0]==0);break;
        case 0x21: assert(length==1 && buffer[0]==(regs[0x21]|1));break;
        case 0x80:
            assert(length==4 && !memcmp(buffer+1,regs+0x81,3));
            if(buffer[0]&1) {
                assert(!rtl_fw_model.bytes && !(buffer[0]&0xc2));
                assert(++rtl_fw_model.arm_writes==1 && buffer[0]==(old_status|1));
            }
            if(buffer[0]&2)
                assert(rtl_fw_model.bytes==16094 && (old_status&0xc7)==4 && buffer[0]==6);
            break;
        case 0x82:
            assert(length==1 && (buffer[0]&~7)==(regs[0x82]&~7));
            assert((buffer[0]&7)==rtl_fw_model.pages++);
            if(rtl_fw_model.fault==RTL_FW_PAGE_DROPPED) {
                rtl_firmware_completion(strict_control.status,slot,1,0);
                return;
            }
            break;
        default:assert(false); /* No write to RF, MAC TX, baseband or a sibling. */
        }
        memcpy(regs+reg,buffer,length);
        if(reg==0x04) {
            rtl_fw_model.mac_on_writes++;
            regs[5]&=~1;
            regs[0]&=~0x20u; /* Modeled isolation side effect of MAC auto-on. */
        }
        if(reg==0x80) {
            if(rtl_fw_model.fault==RTL_FW_ENABLE_DROPPED)regs[0x80]&=~1;
            if((regs[0x80]&2) && rtl_fw_model.fault!=RTL_FW_READY) {
                regs[0x80]|=0xc0;
                if(rtl_fw_model.rx_drift) {
                    assert(rtl_fw_model.shared_regs);
                    regs[0x100]&=~(1u<<5);
                }
            }
        }
    }
    rtl_firmware_completion(strict_control.status,slot,1,0);
}

static void test_rtl8188cu_firmware(const char *path) {
    uint8_t image[RTL8188CU_IMAGE_SIZE];
    FILE *firmware=fopen(path,"rb");
    assert(firmware && fread(image,1,sizeof image,firmware)==sizeof image && fgetc(firmware)==EOF);
    assert(fclose(firmware)==0 && rtl8188cu_image_matches(image,sizeof image));
    for(enum rtl_fw_fault fault=RTL_FW_NORMAL;fault<=RTL_FW_ISO_HIGH_BYTE;fault++) {
        struct xhci_device *rtl=rtl_hub_fixture();
        test_time_step=1;
        rtl_probe_case=rtl_probe_hub_requests=rtl_probe_device_requests=0;
        native_boundary_mmio_hook=rtl_probe_model;
        assert(xhci_rtl8188cu_capture_identity());
        memset(&rtl_fw_model,0,sizeof rtl_fw_model);
        rtl_fw_model.image=image;rtl_fw_model.fault=fault;
        rtl_fw_model.regs[0]=fault==RTL_FW_ISO_ALREADY_CLEAR?0:fault==RTL_FW_ISO_UNEXPECTED?0xf0:0xf8;
        rtl_fw_model.regs[1]=0x82;
        rtl_fw_model.regs[4]=fault==RTL_FW_POWER?0:2;
        rtl_fw_model.regs[0x0a]=0x20;rtl_fw_model.regs[0x1f]=fault==RTL_FW_RADIO?7:0;
        rtl_fw_model.regs[0x80]=fault==RTL_FW_WARM?0xc6:5;
        rtl_fw_model.regs[0x82]=fault==RTL_FW_PAGE_DROPPED?3:0x0b;
        rtl_fw_model.regs[0xf0]=0x35;rtl_fw_model.regs[0xf1]=7;
        rtl_fw_model.regs[0xf2]=0x40;rtl_fw_model.regs[0xf3]=4;
        rtl_test_clock=fault!=RTL_FW_CLOCK;
        native_boundary_mmio_hook=rtl_firmware_model;
        if(fault==RTL_FW_BAD_IMAGE)image[32]^=1;
        bool ready=fault==RTL_FW_NORMAL || fault==RTL_FW_ISO_ALREADY_CLEAR;
        assert(xhci_rtl8188cu_capture_firmware(image,sizeof image)==ready);
        if(fault==RTL_FW_BAD_IMAGE)image[32]^=1;
        unsigned attempted=rtl_fw_model.writes;
        assert(!xhci_rtl8188cu_capture_firmware(image,sizeof image) && attempted==rtl_fw_model.writes);
        assert(!xhci.sync_users && !strict_control.device && !rtl->rtl8188cu_firmware_active && !network_count);
        assert(!xhci.devices[0].removed && !xhci.devices[2].removed && !xhci.devices[3].removed);
        assert(!xhci.devices[2].control_success && !xhci.devices[3].control_success);
        assert(rtl->ep0_quarantined==(fault==RTL_FW_SHORT || fault==RTL_FW_POWER_SAMPLE) &&
               rtl->removed==(fault==RTL_FW_REPLACED));
        if(ready) {
            assert(rtl_fw_model.bytes==16094 && rtl_fw_model.blocks==260 && rtl_fw_model.pages==4);
            assert((rtl_fw_model.regs[0x80]&0xc7)==0xc6 && (rtl_fw_model.regs[0x82]&0x0f)==0x0b);
            assert(rtl->rtl8188cu_power_valid==0x1f && rtl_fw_model.mac_on_writes==1);
            assert(rtl_fw_model.iso_clears==(fault==RTL_FW_NORMAL?1u:0u));
            assert(rtl->rtl8188cu_power_samples[RTL8188CU_POWER_BEFORE_REGULATOR]==
                   (fault==RTL_FW_NORMAL?0x82f80002u:0x82000002u));
            assert(rtl->rtl8188cu_power_samples[RTL8188CU_POWER_AFTER_ISO_CLEAR]==0x82000002);
            assert(rtl->rtl8188cu_power_samples[RTL8188CU_POWER_BEFORE_AUTO_ON]==0x82000002);
            assert(rtl->rtl8188cu_power_samples[RTL8188CU_POWER_AFTER_AUTO_ON]==0x82000002);
            assert(rtl->rtl8188cu_power_samples[RTL8188CU_POWER_FIRMWARE_READY]==0x82000002);
        }
        if(fault==RTL_FW_POWER_SAMPLE)
            assert(!rtl_fw_model.bytes && rtl_fw_model.mac_on_writes==1 && rtl->rtl8188cu_power_valid==7 &&
                   rtl->rtl8188cu_power_samples[RTL8188CU_POWER_BEFORE_AUTO_ON]==0x82000002);
        if(fault==RTL_FW_ISO_UNEXPECTED)
            assert(!attempted && !rtl_fw_model.mac_on_writes && rtl->rtl8188cu_power_valid==1);
        if(fault==RTL_FW_ISO_READBACK || fault==RTL_FW_ISO_HIGH_BYTE)
            assert(attempted==1 && rtl_fw_model.iso_clears==1 && !rtl_fw_model.mac_on_writes &&
                   !rtl_fw_model.bytes && rtl->rtl8188cu_power_valid==3 &&
                   rtl->rtl8188cu_power_samples[RTL8188CU_POWER_AFTER_ISO_CLEAR]==
                       (fault==RTL_FW_ISO_READBACK?0x82f80002u:0x80000002u));
        if(fault==RTL_FW_CHECKSUM || fault==RTL_FW_READY)assert(!(rtl_fw_model.regs[0x80]&3));
        if(fault==RTL_FW_BAD_IMAGE || fault==RTL_FW_WARM || fault==RTL_FW_POWER || fault==RTL_FW_CLOCK)
            assert(!attempted && !rtl_fw_model.bytes);
        if(fault==RTL_FW_SHORT || fault==RTL_FW_REPLACED)assert(rtl_fw_model.bytes==4096);
        if(fault==RTL_FW_ENABLE_DROPPED || fault==RTL_FW_PAGE_DROPPED)
            assert(!rtl_fw_model.bytes && !(rtl_fw_model.regs[0x80]&3));
    }
    rtl_test_clock=false;test_time_step=1000;
    native_boundary_mmio_hook=NULL;
    puts("rtl8188cu: PASS native cold byte write and high-byte guard, firmware, sibling isolation and fifteen faults");
}

enum rtl_radio_fault {
    RTL_RADIO_OK,RTL_RADIO_PROFILE,RTL_RADIO_LLT,RTL_RADIO_APS_BUSY,RTL_RADIO_APS_READBACK,
    RTL_RADIO_XTAL_READBACK,RTL_RADIO_XTAL_DRIFT,RTL_RADIO_WAIT,RTL_RADIO_CAL_BUSY,
    RTL_RADIO_POST_TEST_MODE,RTL_RADIO_POST_CAL_BUSY,
    RTL_RADIO_CHANNEL,RTL_RADIO_DMA_CONTROL,RTL_RADIO_USB_AGG,
    RTL_RADIO_FILTER,RTL_RADIO_DRIVER_INFO,RTL_RADIO_BASEBAND,RTL_RADIO_RF0,RTL_RADIO_RF0_READ,
    RTL_RADIO_PATH,RTL_RADIO_LED_MUX,RTL_RADIO_LED_MUX_DRIFT,RTL_RADIO_SIFS,RTL_RADIO_SIFS_RETRY,RTL_RADIO_B68,
    RTL_RADIO_E4C,RTL_RADIO_IQ_MODE,RTL_RADIO_RX_IQ,RTL_RADIO_RX_IQ_EXT,RTL_RADIO_TX_IQ,RTL_RADIO_PROTOCOL,
    RTL_RADIO_RX_GATE_DRIFT,RTL_RADIO_SILENT,RTL_RADIO_SAMPLE,RTL_RADIO_PHY_SAMPLE,RTL_RADIO_REPORT,
    RTL_RADIO_DECODE_REPORT,RTL_RADIO_STOP,RTL_RADIO_FW_SHORT,RTL_RADIO_FW_CHECKSUM,
    RTL_RADIO_FW_GATE_DRIFT,RTL_RADIO_BAD_IMAGE,RTL_RADIO_APSD_STUCK,
    RTL_RADIO_SCHEDULE_READBACK,RTL_RADIO_SCHEDULE_DRIFT,RTL_RADIO_SCHEDULE_PARK,
    RTL_RADIO_TX_GATE_DRIFT,RTL_RADIO_TX_PAUSE_DRIFT,
    RTL_RADIO_SECURITY_READBACK,RTL_RADIO_SECURITY_DRIFT,RTL_RADIO_SECURITY_PARK,
    RTL_RADIO_LOOPBACK_READY,RTL_RADIO_LOOPBACK_BASELINE,RTL_RADIO_LOOPBACK_READBACK,RTL_RADIO_LOOPBACK_DRIFT,
    RTL_RADIO_USB_IF_READY,RTL_RADIO_USB_IF_BASELINE,RTL_RADIO_USB_IF_READBACK,RTL_RADIO_USB_IF_STUCK,
    RTL_RADIO_USB_IF_SHORT,RTL_RADIO_USB_IF_DRIFT,RTL_RADIO_RCR_READBACK,RTL_RADIO_RCR_DRIFT,
    RTL_RADIO_IQ_TUNE_DRIFT,RTL_RADIO_MAC_LISTEN_READBACK,RTL_RADIO_MAC_LISTEN_PAUSE,
    RTL_RADIO_MAC_LISTEN_DRIFT,RTL_RADIO_MAC_LISTEN_PARK,RTL_RADIO_RX_STALE_WRAP,
    RTL_RADIO_RX_LINK_STOP,RTL_RADIO_RX_LINK_PENDING,RTL_RADIO_RX_LATE_COMPLETE,
    RTL_RADIO_RX_BAD_CYCLE,RTL_RADIO_RX_BAD_CURSOR
};
static struct {
    const uint8_t *profile;
    enum rtl_radio_fault fault;
    unsigned writes,links,profile_writes,profile_waits,post_lc_triggers,post_lc_waits,posts,commands;
    unsigned report_selector,report_writes,report_bad_echoes,iq_writes,b68_writes,ledcfg_writes,sifs_writes,e4c_writes;
    unsigned dma_writes,aps_writes,apsd_polls,xtal_writes,rx_gate_writes,security_writes,loopback_writes;
    unsigned usb_if_writes,usb_if_busy_reads,listen_writes;
    unsigned tx_queue_step,out_status_reads;
    unsigned rx_index,rx_wraps;
    uint64_t stopped_dequeue;
    bool rx_cycle;
    uint32_t channel,rf0,rf_read_address;
    uint8_t reg[65536];
} rtl_radio_model;

static unsigned rtl_radio_cr(void) {
    return rtl_radio_model.reg[0x100]|(unsigned)rtl_radio_model.reg[0x101]<<8;
}

static unsigned rtl_radio_startup_cr(void) {
    return rtl_station.requested && xhci.devices[2].present?0x02bf:0x02ba;
}

static bool rtl_radio_delay(uint64_t us) {
    unsigned writes=rtl_radio_model.profile_writes;
    if(rtl_station.enabled && us==25000) {
        test_time+=us;
        return true;
    }
    if(writes==482 || writes==483) {
        assert(us==100000 && rtl_radio_model.profile_waits==writes-482);
        rtl_radio_model.profile_waits++;
        if(rtl_radio_model.fault==RTL_RADIO_WAIT)return false;
        if(writes==482 && rtl_radio_model.fault!=RTL_RADIO_CAL_BUSY)rtl_radio_model.channel&=~0x8000u;
    } else if(writes==495 && us==100000) {
        assert(rtl_radio_model.post_lc_triggers==1 && !rtl_radio_model.post_lc_waits);
        rtl_radio_model.post_lc_waits++;
        if(rtl_radio_model.fault!=RTL_RADIO_POST_CAL_BUSY)rtl_radio_model.channel&=~0x8000u;
        rtl_radio_model.rf0=0x130df4;
    } else {
        assert(us==1000 || (us==100 && !rtl_fw_model.mac_on_writes));
        if(writes>=488 && writes<=493) {
            assert(rtl_radio_model.profile_waits==writes-486);
            rtl_radio_model.profile_waits++;
        }
    }
    test_time+=us;
    return true;
}

static void rtl_radio_transfer_event(unsigned offset,uint64_t pointer,unsigned code,unsigned residue) {
    unsigned index=xhci.event_dequeue+offset;
    bool cycle=xhci.event_cycle;
    if(index>=XHCI_EVENT_TRB_COUNT){index-=XHCI_EVENT_TRB_COUNT;cycle=!cycle;}
    xhci.event_ring[index]=(struct xhci_trb){
        .parameter_low=(uint32_t)pointer,.parameter_high=pointer>>32,.status=(code<<24)|residue,
        .control=(XHCI_TRB_TYPE_TRANSFER_EVENT<<10)|(2u<<24)|(3u<<16)|cycle,
    };
}

#ifdef SRVROS_RTL8188CU_STATION_TEST
#include "test_xhci_rtl8188cu_station.inc"
#endif

static void rtl_radio_beacon(unsigned attempt) {
    static const uint8_t body[]={
        0x80,0,0,0,0xff,0xff,0xff,0xff,0xff,0xff,0x02,1,2,3,4,5,0x02,1,2,3,4,5,
        0,0,0,0,0,0,0,0,0,0,100,0,0x11,0,
        0,9,'D','e','m','e','r','s','2','.','4',1,1,0x82,3,1,10,48,2,1,0,
    };
    uint8_t *dma=rtl_passive.buffer;
    const unsigned frame_offset=24+32+2;
    const uint8_t trailer[]={0xde,0xad,0xbe,0xef};
    unsigned actual=frame_offset+sizeof body+sizeof trailer;
    memset(dma+24,0xa5,32+2);
    memcpy(dma+frame_offset,body,sizeof body);
    memcpy(dma+frame_offset+sizeof body,trailer,sizeof trailer);
    dma[0]=sizeof body+sizeof trailer;
    dma[2]=4; /* Four eight-byte driver-info units. */
    dma[3]=6; /* PHY status present, two alignment bytes. */
    if(attempt==1)dma[1]=0x40; /* CRC error */
    if(attempt==2)dma[frame_offset+38]='X'; /* unrelated SSID */
    if(attempt==3)dma[frame_offset+52]=9; /* other channel */
    if(attempt==4)dma[frame_offset]=0x08; /* data frame */
    if(attempt==5)actual=24+8; /* Truncated PHY status. */
    if(attempt==6)dma[0]=3; /* Shorter than the FCS. */
    if(attempt==7)dma[1]=0x80; /* ICV error */
#ifdef SRVROS_RTL8188CU_STATION_TEST
    if(rtl_station.requested && attempt==14) {
        size_t end=frame_offset+sizeof body-4;
        memcpy(dma+end,hs_rsne,sizeof hs_rsne);
        memcpy(dma+end+sizeof hs_rsne,trailer,sizeof trailer);
        actual+=sizeof hs_rsne-4;
        dma[0]+=sizeof hs_rsne-4;
    }
#endif
    if(attempt==8)actual=0;
    if(attempt==9)actual=23;
    if(attempt==10)actual--;
    if(attempt==11)dma[1]=0xc0;
    if(attempt==12)dma[frame_offset+sizeof body-3]=250; /* IE exceeds the frame. */
    if(attempt==13)dma[frame_offset+50]=7; /* Replace DS Parameter Set IE. */
    rtl_radio_transfer_event(0,rtl_passive.trb,13,RTL_CU_RX_BYTES-actual);
}

static void rtl_radio_transport(uint64_t offset,uint32_t value) {
    struct xhci_device *d=&xhci.devices[1];
    if(offset==xhci.db_base && value==0) {
        unsigned index=(unsigned)(xhci.command_enqueue+62)%63;
        const struct xhci_trb *cmd=&xhci.command_ring[index];
        unsigned type=(cmd->control>>10)&63;
        unsigned event_offset=0;
        assert((cmd->control>>24)==2);
        if(!rtl_radio_model.commands) {
            assert(rtl_radio_model.rx_gate_writes==1 && rtl_radio_cr()==rtl_radio_startup_cr() &&
                   rtl_radio_model.reg[0x522]==0xff && rtl_passive.early_rx_us);
            assert(rtl_passive.loopback_reads==2 && rtl_passive.loopback_after==0xe9 && rtl_radio_model.reg[0x15]==0xe9);
            assert(rtl_radio_model.loopback_writes==(rtl_radio_model.fault==RTL_RADIO_LOOPBACK_READY?0u:1u));
            assert(rtl_passive.usb_if_ready && rtl_passive.usb_if_after==0x008de0);
            assert(rtl_radio_model.reg[0xfe40]==0xe0 && rtl_radio_model.reg[0xfe41]==0x8d && !rtl_radio_model.reg[0xfe42]);
            bool already=rtl_radio_model.fault==RTL_RADIO_USB_IF_READY;
            assert(rtl_passive.usb_if_before==(already?0x008de0u:0x01ade7u) &&
                   rtl_passive.usb_if_first42==(already?0u:0x80u) && rtl_radio_model.usb_if_writes==(already?0u:3u));
            assert(rtl_radio_model.links==256 && rtl_radio_model.reg[0x114]==0xf9 &&
                rtl_radio_model.reg[0x116]==0xff && rtl_radio_model.reg[0x117]==0x27 &&
                rtl_radio_model.reg[0x104]==0x11);
            assert(rtl_passive.startup_rf_valid && rtl_passive.startup_rf_channel==0x7401 &&
                rtl_passive.profile_waits==8 && rtl_passive.profile_wait_us>=206000);
            assert(rtl_radio_model.post_lc_triggers==1 && rtl_radio_model.post_lc_waits==1 &&
                rtl_passive.post_lc_triggered && rtl_passive.post_lc_read_valid &&
                rtl_passive.post_lc_channel==0x7401 && rtl_passive.post_lc_wait_us>=100000 &&
                rtl_passive.gain_valid==3 && rtl_passive.gain[0]==0x69543420 && rtl_passive.gain[1]==0x69543420);
            assert(rtl_passive.admission_ok && rtl_passive.admission_valid==0x3ff &&
                rtl_passive.admission[RTL_CU_FILTER_RCR]==0xf000790f &&
                rtl_passive.admission[RTL_CU_FILTER_MGT]==0xffff &&
                !rtl_passive.admission[RTL_CU_FILTER_CTL] && rtl_passive.admission[RTL_CU_FILTER_DATA]==0xffff &&
                rtl_passive.admission[RTL_CU_DRIVER_INFO]==4 &&
                rtl_passive.admission[RTL_CU_FPGA0_RFMOD]==0x83040000 &&
                !rtl_passive.admission[RTL_CU_FPGA1_RFMOD] &&
                rtl_passive.admission[RTL_CU_OFDM_TRX]==0x03a05611 &&
                rtl_passive.admission[RTL_CU_MAR0]==UINT32_MAX && rtl_passive.admission[RTL_CU_MAR1]==UINT32_MAX);
            assert(rtl_passive.dma_ready && rtl_passive.dma_reads==10 && rtl_passive.dma_before_valid==3 &&
                   rtl_passive.trxdma_before==(rtl_station.queue_ready?0xfaf7:0xabf7) &&
                   rtl_passive.dma_regs[RTL_CU_DMA_TRXDMA]==(rtl_station.queue_ready?0xfaf0:0xabf0) &&
                   rtl_passive.usb_opt_before==0x28 && rtl_passive.dma_regs[RTL_CU_DMA_USB_OPTION]==0x20 &&
                   rtl_radio_model.dma_writes==2);
            assert(type==XHCI_TRB_TYPE_CONFIGURE_ENDPOINT);
            assert(rtl_passive.phy_radio_ready && rtl_passive.phy_radio_reads==28 &&
                   rtl_passive.rf0_write_ok && rtl_passive.rf0_valid==15 &&
                   rtl_passive.rf0[RTL_CU_RF0_BEFORE_WRITE]==0x132e15 &&
                   rtl_passive.rf0[RTL_CU_RF0_PRE_LC]==0x132e14 &&
                   rtl_passive.rf0[RTL_CU_RF0_POST_LC]==0x130df4 &&
                   rtl_passive.rf0[RTL_CU_RF0_TUNED]==0x130e14);
            assert(rtl_passive.iq_ready && rtl_passive.iq_valid==0x3ff &&
                   rtl_passive.iq_retained && rtl_passive.iq_verified_us<rtl_passive.post_lc_started_us &&
                   rtl_passive.iq_startup_reads==6 &&
                   rtl_passive.ledcfg_valid==3 && rtl_passive.ledcfg_before==0x00028282 &&
                   rtl_passive.ledcfg_after==0x00828282 && rtl_passive.iq_startup[0]==0x00828282 &&
                   rtl_radio_model.ledcfg_writes==1 &&
                   rtl_passive.iq_startup[1]==0x07071616 && rtl_passive.sifs_valid &&
                   rtl_passive.sifs_readback==0x07070a10 && rtl_radio_model.sifs_writes==1 &&
                   rtl_passive.iq_startup[5]==0x000028d1 && rtl_passive.e4c_valid &&
                   rtl_passive.e4c_readback==0x001028d1 && rtl_radio_model.e4c_writes==1 &&
                   rtl_passive.iq_startup[2]==0x80000000 &&
                   rtl_passive.b68_attempted && rtl_passive.b68_valid &&
                   rtl_passive.b68_readback==0x00080000 && rtl_radio_model.b68_writes==1 &&
                   rtl_passive.iq_before[RTL_CU_IQ_RX]==0x40000100 &&
                   rtl_passive.iq_after[RTL_CU_IQ_RX]==0x400004f7 &&
                   !rtl_passive.iq_before[RTL_CU_IQ_RX_EXT] && !rtl_passive.iq_after[RTL_CU_IQ_RX_EXT] &&
                   rtl_passive.iq_before[RTL_CU_IQ_TX]==0x40000100 &&
                   rtl_passive.iq_after[RTL_CU_IQ_TX]==0x400b0102 &&
                   !rtl_passive.iq_after[RTL_CU_IQ_TX_EXT] &&
                   rtl_passive.iq_after[RTL_CU_IQ_TX_CCA]==0x007f037f &&
                   rtl_radio_model.iq_writes==2);
            assert(context_read32(d->input_context,0,1)==(1u|(1u<<3)|(rtl_station.requested?(1u<<4):0)));
            assert(context_read32(d->input_context,4,1)==((3u<<1)|(6u<<3)|(512u<<16)));
            assert(context_read32(d->input_context,5,1)==(rtl_station.requested?((3u<<1)|(2u<<3)|(512u<<16)):0));
            if(rtl_station.requested) {
                context_write32(d->output_context,4,0,1);
                uint32_t out_info=context_read32(d->input_context,5,1);
#ifdef SRVROS_RTL8188CU_STATION_TEST
                if(rtl_station_fixture==RTL_STATION_OUT_BAD_CONTEXT)out_info=(out_info&0xffff)|(64u<<16);
#endif
                context_write32(d->output_context,4,1,out_info);
                context_write32(d->output_context,4,2,context_read32(d->input_context,5,2));
                context_write32(d->output_context,4,3,context_read32(d->input_context,5,3));
            }
            context_write32(d->output_context,3,0,1);
            context_write32(d->output_context,3,2,context_read32(d->input_context,4,2));
            context_write32(d->output_context,3,3,context_read32(d->input_context,4,3));
            rtl_radio_model.rx_cycle=true;
        } else if(rtl_station.requested && rtl_radio_model.commands==1) {
            assert(type==XHCI_TRB_TYPE_STOP_ENDPOINT && ((cmd->control>>16)&31)==4);
            bool pending=rtl_station.pending;
#ifdef SRVROS_RTL8188CU_STATION_TEST
            if(rtl_station_fixture==RTL_STATION_USB_LATE) {
                assert(pending);
                rtl_radio_out_event(event_offset++,rtl_station.trb,1,0,false);
                pending=false;
            }
#endif
            uint64_t pointer=(pending?rtl_station.trb:rtl_station.ep.ring_phys+rtl_station.ep.enqueue*16)|
                (pending?rtl_station.trb_cycle:rtl_station.ep.cycle);
#ifdef SRVROS_RTL8188CU_STATION_TEST
            if(pending)rtl_radio_out_event(event_offset++,pointer&~1ull,26,rtl_station.auth_out.length,false);
#endif
            context_write32(d->output_context,4,0,3);
            context_write32(d->output_context,4,2,(uint32_t)pointer);
            context_write32(d->output_context,4,3,pointer>>32);
        } else {
            assert(rtl_radio_model.commands==(rtl_station.requested?2u:1u) && type==XHCI_TRB_TYPE_STOP_ENDPOINT);
            assert(((cmd->control>>16)&31)==3);
            if(rtl_radio_model.fault==RTL_RADIO_RX_LATE_COMPLETE) {
                assert(rtl_passive.pending && rtl_radio_model.posts==65);
                rtl_radio_beacon(14);
                rtl_radio_model.rx_index++;
                event_offset=1;
            } else if(rtl_radio_model.posts>=160 && rtl_passive.pending) {
                rtl_radio_transfer_event(0,rtl_passive.trb,26,4096);
                event_offset=1;
            }
            context_write32(d->output_context,3,0,rtl_radio_model.fault==RTL_RADIO_STOP?1:3);
            uint64_t pointer=(rtl_passive.ep.ring_phys+rtl_radio_model.rx_index*16)|rtl_radio_model.rx_cycle;
            if(rtl_radio_model.fault==RTL_RADIO_RX_BAD_CYCLE)pointer^=1;
            if(rtl_radio_model.fault==RTL_RADIO_RX_BAD_CURSOR)pointer+=16;
            rtl_radio_model.stopped_dequeue=pointer;
            context_write32(d->output_context,3,2,(uint32_t)pointer);
            context_write32(d->output_context,3,3,pointer>>32);
        }
        rtl_radio_model.commands++;
        uint64_t pointer=xhci.command_ring_phys+index*16;
        unsigned event_index=xhci.event_dequeue+event_offset;
        bool event_cycle=xhci.event_cycle;
        if(event_index>=XHCI_EVENT_TRB_COUNT){event_index-=XHCI_EVENT_TRB_COUNT;event_cycle=!event_cycle;}
        xhci.event_ring[event_index]=(struct xhci_trb){.parameter_low=(uint32_t)pointer,
            .parameter_high=pointer>>32,.status=1u<<24,
            .control=(33u<<10)|(2u<<24)|event_cycle};
        return;
    }
#ifdef SRVROS_RTL8188CU_STATION_TEST
    if(offset==xhci.db_base+8 && rtl_radio_station_doorbell(value)) {
        if(value==RTL_CU_RX_DCI) {
            rtl_radio_model.posts++;
        }
        return;
    }
#endif
    if(offset==xhci.db_base+8 && value==3) {
        assert(rtl_radio_cr()==(rtl_radio_startup_cr()|0x40) && rtl_radio_model.reg[0x522]==0xff && rtl_radio_model.listen_writes==1);
        assert((rtl_radio_model.channel&0x3ff)==10);
        assert(rtl_passive.pending && rtl_passive.completed==rtl_radio_model.posts &&
               rtl_passive.inspected==rtl_passive.completed);
        unsigned attempt=++rtl_radio_model.posts;
        if(rtl_radio_model.rx_index==63) {
            const struct xhci_trb *link=&rtl_passive.ep.ring[63];
            assert(((uint64_t)link->parameter_high<<32|link->parameter_low)==rtl_passive.ep.ring_phys);
            assert(link->control==((XHCI_TRB_TYPE_LINK<<10)|2u|rtl_radio_model.rx_cycle));
            if(rtl_radio_model.fault==RTL_RADIO_RX_LINK_PENDING) {
                assert(attempt==64 && rtl_passive.trb==rtl_passive.ep.ring_phys &&
                       rtl_passive.ep.ring[0].control==((XHCI_TRB_TYPE_NORMAL<<10)|XHCI_TRB_IOC|XHCI_TRB_ISP));
                test_time_step=50000;
                return;
            }
            rtl_radio_model.rx_index=0;
            rtl_radio_model.rx_cycle=!rtl_radio_model.rx_cycle;
            rtl_radio_model.rx_wraps++;
        }
        assert(rtl_passive.trb==rtl_passive.ep.ring_phys+rtl_radio_model.rx_index*16);
        const struct xhci_trb *trb=(const struct xhci_trb *)(uintptr_t)rtl_passive.trb;
        assert(((uint64_t)trb->parameter_high<<32|trb->parameter_low)==rtl_passive.physical);
        assert(trb->status==4096);
        assert(trb->control==((XHCI_TRB_TYPE_NORMAL<<10)|XHCI_TRB_IOC|XHCI_TRB_ISP|rtl_radio_model.rx_cycle));
        for(unsigned i=0;i<4096;i++)assert(rtl_passive.buffer[i]==0);
        if(rtl_radio_model.fault==RTL_RADIO_MAC_LISTEN_DRIFT) {
            rtl_radio_model.reg[0x100]&=~(1u<<6);
            test_time_step=50000;
            return;
        }
        if(rtl_radio_model.fault==RTL_RADIO_SILENT || rtl_radio_model.fault==RTL_RADIO_SAMPLE ||
           rtl_radio_model.fault==RTL_RADIO_PHY_SAMPLE || rtl_radio_model.fault==RTL_RADIO_REPORT ||
           rtl_radio_model.fault==RTL_RADIO_DECODE_REPORT) {
            test_time_step=50000;
            rtl_radio_model.reg[0x11c]=0x40;
            rtl_radio_model.reg[0x284]=1;
            rtl_radio_model.reg[0x288]=2;
            rtl_radio_model.reg[0xda2]=3;
            rtl_radio_model.reg[0xcf0]=7;
            return;
        }
        if(attempt==160 || (attempt==65 && rtl_radio_model.fault==RTL_RADIO_RX_LATE_COMPLETE)) {
            test_time_step=50000;
            return;
        }
        test_time+=20000;
        bool target=attempt==64 || attempt==127;
        if(rtl_radio_model.fault==RTL_RADIO_RX_LINK_STOP || rtl_radio_model.fault==RTL_RADIO_RX_LINK_PENDING)
            target=attempt==14 || attempt==15;
        if(rtl_radio_model.fault==RTL_RADIO_RX_LATE_COMPLETE)target=attempt==14;
        rtl_radio_beacon(attempt<=13?attempt:target?14:8);
        rtl_radio_model.rx_index++;
        if(attempt==63 && rtl_radio_model.fault==RTL_RADIO_RX_STALE_WRAP)
            rtl_radio_transfer_event(1,rtl_passive.ep.ring_phys,13,4096);
        if(attempt==63 && rtl_radio_model.fault==RTL_RADIO_RX_LINK_STOP)
            test_time=rtl_passive.started_us+RTL_CU_RX_WINDOW_US;
        return;
    }
    if(value!=1 || offset<=xhci.db_base || offset>xhci.db_base+16)return;
    unsigned slot=(offset-xhci.db_base)/4;
    if(slot==1){rtl_firmware_model(offset,value);return;}
    assert(slot==2 && strict_control.device==d);
    const struct xhci_trb *setup=(const struct xhci_trb *)(uintptr_t)strict_control.setup;
    unsigned reg=setup->parameter_low>>16,length=setup->parameter_high>>16;
    if(!d->rtl8188cu_firmware_ready) {
        if(reg==0x80 && !strict_control.data_in && (d->descriptor_buffer[0]&1)) {
            assert(rtl_passive.buffer_ready && rtl_passive.linked==256 && rtl_radio_model.links==256);
            assert(rtl_passive.early_rx_us<rtl_passive.llt_started_us && rtl_radio_cr()==rtl_radio_startup_cr());
            if(rtl_station.queue_attempted)
                assert(rtl_station.queue_ready && rtl_radio_model.tx_queue_step==10 &&
                       rtl_station.early_queue.value[RTL_CU_TX_MAP_SAMPLE]==0xfaf7 &&
                       rtl_station.early_queue.value[RTL_CU_TX_PAUSE_SAMPLE]==0xff);
        }
        if(reg>=0x1000 && reg<0x2000) {
            assert(rtl_passive.llt_started_us<d->rtl8188cu_download_started_us);
            assert(rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff &&
                   !rtl_radio_model.reg[0x1f] && !rtl_radio_model.commands && !rtl_radio_model.posts);
        }
        if(!rtl_fw_model.mac_on_writes || reg==0x80 || reg==0x82 || (reg>=0x1000 && reg<0x2000) ||
           (reg==0x02 && length==2 && !strict_control.data_in)) {
            rtl_firmware_model(offset,value);
#ifdef SRVROS_RTL8188CU_STATION_TEST
            if(reg==0x80 && !strict_control.data_in && (d->descriptor_buffer[0]&2) &&
               rtl_station_fixture==RTL_STATION_DMA_FIRMWARE)
                rtl_radio_model.reg[0x100]&=~4u;
#endif
            if(reg==0x04 && !strict_control.data_in && rtl_radio_model.fault==RTL_RADIO_SILENT) {
                rtl_radio_model.reg[4]=0x12;
                rtl_radio_model.reg[5]=0x08;
            }
            return;
        }
    }
#ifdef SRVROS_RTL8188CU_STATION_TEST
    if((setup->parameter_low&0xffff)==0x0082) {
        assert(strict_control.data_in && !reg && length==2 && (setup->parameter_high&0xffff)==2);
        assert(rtl_radio_cr()==(rtl_radio_startup_cr()|0x40) && rtl_radio_model.reg[0x522]==0xff && !rtl_station.sends);
        rtl_radio_model.out_status_reads++;
        d->descriptor_buffer[0]=rtl_station_fixture==RTL_STATION_OUT_HALTED;
        d->descriptor_buffer[1]=0;
        rtl_firmware_completion(strict_control.status,slot,1,0);
        return;
    }
#endif
    assert((setup->parameter_low&0xffff)==(strict_control.data_in?0x05c0:0x0540));
    assert((setup->parameter_high&0xffff)==0 && reg+length<=sizeof rtl_radio_model.reg);
    uint8_t *bytes=rtl_radio_model.reg+reg;
    if(strict_control.data_in) {
        if(rtl_radio_model.posts &&
           ((reg==0x288 && rtl_radio_model.fault==RTL_RADIO_SAMPLE) ||
            (reg==0xda4 && rtl_radio_model.fault==RTL_RADIO_PHY_SAMPLE))) {
            assert(length==4 && rtl_radio_model.commands==1);
            rtl_firmware_completion(strict_control.status,slot,6,0);
            return;
        }
        if(reg==0xda0 || reg==0xda4 || reg==0xda8 || reg==0xcf0)
            assert(length==4 && rtl_radio_model.commands==1);
        if(reg==0x8a0 || reg==0x8b8) {
            assert(rtl_radio_model.rf_read_address==0 || rtl_radio_model.rf_read_address==0x18);
            if(rtl_radio_model.rf_read_address==0 && rtl_radio_model.post_lc_waits &&
               rtl_radio_model.fault==RTL_RADIO_RF0_READ) {
                assert(length==4 && !rtl_radio_model.commands);
                rtl_firmware_completion(strict_control.status,slot,6,0);
                return;
            }
            uint32_t rf=rtl_radio_model.rf_read_address==0?rtl_radio_model.rf0:rtl_radio_model.channel;
            if(rtl_radio_model.fault==RTL_RADIO_CHANNEL && rtl_radio_model.rf_read_address==0x18 &&
               (rf&0x3ff)==10)rf=0x7409;
            for(unsigned i=0;i<4;i++)bytes[i]=rf>>(8*i);
        }
        memcpy(d->descriptor_buffer,bytes,length);
#ifdef SRVROS_RTL8188CU_STATION_TEST
        if(rtl_station.auth_queue.reads==0 && rtl_radio_model.listen_writes && reg==0x200 &&
           rtl_station_fixture==RTL_STATION_QUEUE_DRIFT)d->descriptor_buffer[0]=8;
        if(rtl_radio_model.listen_writes && reg==0xfe66 && rtl_station_fixture==RTL_STATION_SIE_MAP)
            d->descriptor_buffer[0]=0x23;
#endif
        if(reg==0x100 && length==2 && rtl_radio_model.commands==1 &&
           rtl_radio_model.fault==RTL_RADIO_RX_GATE_DRIFT)d->descriptor_buffer[0]&=~(1u<<4);
        if(reg==0x100 && length==2 && rtl_radio_model.commands==1 &&
           rtl_radio_model.fault==RTL_RADIO_SCHEDULE_DRIFT)d->descriptor_buffer[0]&=~(1u<<5);
        if(reg==0x100 && length==2 && rtl_radio_model.commands==1 &&
           rtl_radio_model.fault==RTL_RADIO_SECURITY_DRIFT)d->descriptor_buffer[1]=0;
        if(reg==0x100 && length==1 && rtl_radio_model.commands==1 &&
           rtl_radio_model.fault==RTL_RADIO_TX_GATE_DRIFT)d->descriptor_buffer[0]|=1u<<6;
        if(reg==0x522 && rtl_radio_model.commands==1 && rtl_radio_model.fault==RTL_RADIO_TX_PAUSE_DRIFT)
            d->descriptor_buffer[0]=0;
        if(reg==0x522 && rtl_radio_model.commands==1 && rtl_radio_model.listen_writes &&
           rtl_radio_model.fault==RTL_RADIO_MAC_LISTEN_PAUSE)d->descriptor_buffer[0]=0;
        if(reg==0x15 && rtl_radio_model.commands==1 && rtl_radio_model.fault==RTL_RADIO_LOOPBACK_DRIFT)
            d->descriptor_buffer[0]=0xa9;
        if(reg==0xfe42 && bytes[0]==0x80 && ++rtl_radio_model.usb_if_busy_reads==2 &&
           rtl_radio_model.fault!=RTL_RADIO_USB_IF_STUCK)bytes[0]=d->descriptor_buffer[0]=0;
        if(reg==0xfe42 && rtl_radio_model.commands==1 && rtl_radio_model.fault==RTL_RADIO_USB_IF_DRIFT)
            d->descriptor_buffer[0]=1;
        if(reg==0x608 && rtl_radio_model.commands==1 && rtl_radio_model.fault==RTL_RADIO_RCR_DRIFT)
            d->descriptor_buffer[3]&=0x7f;
        if(reg==0x24 && rtl_radio_model.commands && rtl_radio_model.fault==RTL_RADIO_XTAL_DRIFT) {
            assert(length==4 && rtl_radio_model.commands==1 && !rtl_radio_model.posts);
            d->descriptor_buffer[3]=3;
        }
        if(reg==0x664) {
            assert(length==4 && rtl_radio_model.commands==1);
            unsigned selector=rtl_radio_model.report_selector;
            uint32_t report=selector<<28;
            if(rtl_radio_model.posts && selector==2)report|=42;
            if(rtl_radio_model.posts && selector==6)report|=3;
            if(rtl_radio_model.posts && selector==0)report|=0xabcde;
            if(rtl_radio_model.posts && selector==1)report|=0xfedcb;
            if(rtl_radio_model.posts && selector==12)report|=0x54321;
            if(rtl_radio_model.posts && selector==6 && rtl_radio_model.fault==RTL_RADIO_REPORT &&
               !rtl_radio_model.report_bad_echoes) {
                report=0x20000003;
                rtl_radio_model.report_bad_echoes++;
            }
            if(rtl_radio_model.posts && selector==10 && rtl_radio_model.fault==RTL_RADIO_DECODE_REPORT &&
               !rtl_radio_model.report_bad_echoes) {
                report=0xc0000002;
                rtl_radio_model.report_bad_echoes++;
            }
            for(unsigned i=0;i<4;i++)d->descriptor_buffer[i]=report>>(8*i);
        }
        if(reg==0xd03 && rtl_radio_model.fault==RTL_RADIO_POST_TEST_MODE)d->descriptor_buffer[0]=0x70;
        if(reg==0x04 && rtl_passive.aps_attempted && !rtl_passive.aps_reads &&
           rtl_radio_model.fault==RTL_RADIO_APS_BUSY)d->descriptor_buffer[1]|=1;
        if(reg==0x600 && bytes[0]==0x80 && ++rtl_radio_model.apsd_polls==2 &&
           rtl_radio_model.fault!=RTL_RADIO_APSD_STUCK)bytes[0]=d->descriptor_buffer[0]=0;
        if(reg==0xe28 && rtl_radio_model.fault==RTL_RADIO_IQ_MODE)d->descriptor_buffer[3]=0x80;
        if(reg==0xc04 && rtl_radio_model.fault==RTL_RADIO_BASEBAND) {
            assert(length==4);
            d->descriptor_buffer[0]=0;
        }
    } else {
        uint32_t val=0;
        for(unsigned i=0;i<length;i++)val|=(uint32_t)d->descriptor_buffer[i]<<(8*i);
        rtl_radio_model.writes++;
        bool after_profile=rtl_radio_model.profile_writes==RTL_CU_PROFILE_WRITES;
        if(after_profile)
            assert(reg!=0xe28 && reg!=0xe48 && reg!=0x429 && reg!=0x42b &&
                   (reg!=0x42a || (rtl_station.requested && rtl_radio_model.commands==1)));
        assert(reg!=0x10d);
        if(after_profile && reg==0x824 && !(bytes[3]&0x80) && (val&0x80000000u))
            rtl_radio_model.rf_read_address=(val>>23)&0xff;
        if(reg>=0x800 && reg<0x1000 &&
           (reg==0x800 || rtl_radio_model.profile_writes) && rtl_radio_model.profile_writes<RTL_CU_PROFILE_WRITES) {
            unsigned index=rtl_radio_model.profile_writes++;
            const uint8_t *row=rtl_radio_model.profile+6*index;
            assert(rtl_passive.xtal_ready && rtl_radio_model.xtal_writes==1);
            assert(rtl_passive.early_rx_us && rtl_radio_cr()==rtl_radio_startup_cr());
            assert(length==4 && reg==(row[0]|(unsigned)row[1]<<8) && val==rtl_cu_le32(row+2));
            if(index>=482 && index<=483)assert(rtl_radio_model.profile_waits==index-481);
            if(index>=488 && index<=493)assert(rtl_radio_model.profile_waits==index-485);
        }
        if(reg==0x04) {
            assert(length==2 && val==0x0812 && !rtl_radio_model.links && !rtl_fw_model.arm_writes &&
                   !rtl_radio_model.profile_writes && !rtl_radio_model.commands &&
                   !rtl_radio_model.reg[0x100] && !rtl_radio_model.reg[0x1f] &&
                   rtl_radio_model.reg[0x01]==0x82 && rtl_radio_model.reg[0x522]==0xff);
            rtl_radio_model.aps_writes++;
            if(rtl_radio_model.fault!=RTL_RADIO_APS_READBACK) {
                bytes[0]=0x12;
                bytes[1]=0x08;
            }
        } else if(reg==0x600 && !rtl_radio_model.profile_writes) {
            assert(length==1 && bytes[0]==0xc0 && val==0x80 && !rtl_radio_model.rx_gate_writes);
            bytes[0]=(uint8_t)val;
        } else if(reg==0x608) {
            assert(length==4 && rtl_radio_model.reg[0x522]==0xff);
            if(rtl_station.requested && rtl_radio_model.commands) {
                assert(val==0xf000690e && rtl_radio_cr()==(rtl_radio_startup_cr()|0x40));
                test_time_step=1;
            } else
                assert(val==0xf000790f && !rtl_radio_model.commands && rtl_radio_cr()==rtl_radio_startup_cr());
            memcpy(bytes,d->descriptor_buffer,length);
            if(rtl_radio_model.fault==RTL_RADIO_RCR_READBACK)bytes[3]&=0x7f;
        } else if(reg>=0xfe40 && reg<=0xfe42) {
            static const uint8_t expected[]={0xe0,0x8d,0x80};
            unsigned index=reg-0xfe40;
            assert(length==1 && val==expected[index] && index==rtl_radio_model.usb_if_writes++);
            assert(rtl_passive.loopback_after==0xe9 && rtl_radio_model.channel==0x7401 &&
                   rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff && !rtl_radio_model.commands &&
                   !rtl_radio_model.dma_writes && !rtl_radio_model.posts);
            if(index==1 && rtl_radio_model.fault==RTL_RADIO_USB_IF_SHORT) {
                rtl_firmware_completion(strict_control.data,slot,13,1);
                return;
            }
            if(index!=1 || rtl_radio_model.fault!=RTL_RADIO_USB_IF_READBACK)bytes[0]=(uint8_t)val;
        } else if(reg==0x15) {
            assert(length==1 && val==0xe9 && bytes[0]==0xa9 && ++rtl_radio_model.loopback_writes==1);
            assert(rtl_passive.post_lc_read_valid && rtl_radio_model.channel==0x7401 &&
                   rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff && !rtl_radio_model.commands);
            if(rtl_radio_model.fault!=RTL_RADIO_LOOPBACK_READBACK)bytes[0]=(uint8_t)val;
        } else if(reg==0x24) {
            assert(length==4 && val==0x0011800f && !rtl_radio_model.profile_writes &&
                   !rtl_radio_model.commands && rtl_passive.aps_ready &&
                   rtl_radio_model.reg[0x25]==0x80 && rtl_radio_model.reg[0x1f]==7 &&
                   rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff);
            rtl_radio_model.xtal_writes++;
            if(rtl_radio_model.fault!=RTL_RADIO_XTAL_READBACK)
                memcpy(bytes,d->descriptor_buffer,length);
        } else if(reg==0x101) {
            assert(length==1 && val==2 && !rtl_radio_cr() && ++rtl_radio_model.security_writes==1);
            assert(!rtl_radio_model.links && !rtl_radio_model.rx_gate_writes && !rtl_fw_model.arm_writes &&
                   rtl_radio_model.apsd_polls==2 && !rtl_radio_model.reg[0x1f] && rtl_radio_model.reg[0x522]==0xff);
            if(rtl_radio_model.fault!=RTL_RADIO_SECURITY_READBACK)bytes[0]=(uint8_t)val;
        } else if(reg==0x100) {
            if(length==1 && val==((rtl_radio_startup_cr()|0x40)&0xff)) {
                assert(rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.commands==1 &&
                       rtl_radio_model.reg[0x522]==0xff && !rtl_radio_model.posts);
                assert(++rtl_radio_model.listen_writes==1);
                if(rtl_radio_model.fault!=RTL_RADIO_MAC_LISTEN_READBACK)bytes[0]=(uint8_t)val;
            } else if(length==1) {
                assert(val==(rtl_radio_startup_cr()&0xff) && rtl_radio_model.security_writes==1);
                assert(rtl_radio_cr()==(rtl_radio_model.fault==RTL_RADIO_SECURITY_READBACK?0:0x0200));
                assert(++rtl_radio_model.rx_gate_writes==1 && !rtl_radio_model.links && !rtl_fw_model.arm_writes &&
                       !rtl_radio_model.commands && !rtl_radio_model.profile_writes && !rtl_radio_model.posts &&
                       rtl_passive.aps_ready && rtl_radio_model.reg[0x01]==0x80 &&
                       !rtl_radio_model.reg[0x1f] && !rtl_radio_model.reg[0x600] && rtl_radio_model.apsd_polls==2 &&
                       rtl_radio_model.reg[0x522]==0xff);
                if(rtl_radio_model.fault==RTL_RADIO_PROTOCOL)val&=~(1u<<4);
                if(rtl_radio_model.fault==RTL_RADIO_SCHEDULE_READBACK)val&=~(1u<<5);
#ifdef SRVROS_RTL8188CU_STATION_TEST
                if(rtl_station_fixture==RTL_STATION_DMA_READBACK)val&=~4u;
                if(rtl_station_fixture==RTL_STATION_DMA_PAUSE)rtl_radio_model.reg[0x522]=0x7f;
#endif
                bytes[0]=(uint8_t)val;
            } else {
                assert(length==2 && !val);
#ifdef SRVROS_RTL8188CU_STATION_TEST
                unsigned pause=rtl_station_fixture==RTL_STATION_DMA_PAUSE?0x7f:0xff;
#else
                unsigned pause=0xff;
#endif
                assert(rtl_radio_model.reg[0x522]==pause);
                bytes[0]=rtl_radio_model.fault==RTL_RADIO_SCHEDULE_PARK?0x20:0;
                if(rtl_radio_model.fault==RTL_RADIO_MAC_LISTEN_PARK)bytes[0]=0x40;
                bytes[1]=rtl_radio_model.fault==RTL_RADIO_SECURITY_PARK?2:0;
            }
        } else if(reg==0x01e0) {
            unsigned page=rtl_radio_model.links++;
            unsigned next=page==0xf8?0xff:page==0xff?0xf9:page+1;
            assert(length==4 && page<256 && val==(0x40000000u|(page<<8)|next));
            assert(rtl_passive.early_rx_us && rtl_radio_cr()==rtl_radio_startup_cr() &&
                   rtl_radio_model.reg[0x522]==0xff && !rtl_fw_model.arm_writes);
            if(rtl_radio_model.fault!=RTL_RADIO_LLT || page!=0xf9)val=page<<8;
            for(unsigned i=0;i<4;i++)bytes[i]=val>>(8*i);
        } else if(reg==0x664) {
            assert(length==4 && rtl_radio_model.commands==1 && !(val&0x0fffffffu));
            assert((val>>28)!=13 && (val>>28)!=14);
            rtl_radio_model.report_selector=val>>28;
            rtl_radio_model.report_writes++;
        } else {
            if(rtl_station.queue_attempted && !d->rtl8188cu_firmware_ready) {
                static const unsigned sequence[]={0x214,0x200,0x424,0x425,0x45d,0x114,0x209,0x116,0x104,0x10c};
                unsigned step=rtl_radio_model.tx_queue_step;
                for(unsigned i=0;i<sizeof sequence/sizeof sequence[0];i++) {
                    if(reg!=sequence[i])continue;
                    assert(rtl_radio_model.links==256 && !rtl_fw_model.arm_writes && !rtl_radio_model.commands &&
                           rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff);
                    assert(step==i);
                    rtl_radio_model.tx_queue_step++;
                    break;
                }
            }
            memcpy(bytes,d->descriptor_buffer,length);
            if(reg==0x200 && rtl_station.queue_attempted) {
                assert(rtl_radio_model.tx_queue_step==2 && val==0x80e70009);
#ifdef SRVROS_RTL8188CU_STATION_TEST
                if(rtl_station_fixture!=RTL_STATION_QUEUE_LOAD)
#endif
                    bytes[3]=0;
            }
            if(reg==0x522)assert(val==0xff || (rtl_station.requested && !val && rtl_radio_cr()==0x02ff));
            if(reg==0x00 && length==2)assert(rtl_passive.aps_ready && val==0x8000);
            if(reg==0x1f && val)assert(rtl_passive.early_rx_us && rtl_radio_cr()==rtl_radio_startup_cr());
            if(reg==0x6a0 && rtl_radio_model.fault==RTL_RADIO_FILTER) {
                assert(length==2 && val==0xffff);
                bytes[0]=0;bytes[1]=1;
            }
            if(after_profile && reg==0x60f) {
                assert(length==1 && val==4 && !rtl_radio_model.commands && rtl_radio_cr()==rtl_radio_startup_cr());
                if(rtl_radio_model.fault==RTL_RADIO_DRIVER_INFO)bytes[0]=0;
            }
            if(after_profile && !rtl_radio_model.commands && (reg==0x10c || reg==0xfe55)) {
                assert(length==1 && !rtl_radio_model.commands && rtl_radio_cr()==rtl_radio_startup_cr());
                rtl_radio_model.dma_writes++;
                if(reg==0x10c) {
                    assert(val==0xf0 && bytes[1]==(rtl_station.queue_ready?0xfa:0xab));
                    if(rtl_radio_model.fault==RTL_RADIO_DMA_CONTROL)bytes[0]|=2;
                } else {
                    assert(val==0x20);
                    if(rtl_radio_model.fault==RTL_RADIO_USB_AGG)bytes[0]|=8;
                }
            }
            if(after_profile && reg==0x878) {
                assert(length==4 && val==0x2808 && rtl_radio_model.rf0==0x132e15 &&
                       rtl_radio_model.ledcfg_writes==1);
                if(rtl_radio_model.fault==RTL_RADIO_PATH)bytes[1]&=~0x20u;
            }
            if(after_profile && reg==0x04c) {
                assert(length==4 && val==0x00828282 && !rtl_radio_model.commands &&
                       rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff);
                rtl_radio_model.ledcfg_writes++;
                if(rtl_radio_model.fault==RTL_RADIO_LED_MUX)bytes[2]&=0x7f;
            }
            if(after_profile && reg==0xb68) {
                assert(length==4 && val==0x00080000 && !rtl_radio_model.commands &&
                       rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff);
                rtl_radio_model.b68_writes++;
                if(rtl_radio_model.fault==RTL_RADIO_B68) {
                    bytes[2]=0;
                    bytes[3]=0x80;
                }
            }
            if(after_profile && reg==0x428) {
                assert(length==2 && val==0x0a10 && !rtl_radio_model.commands &&
                       rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff);
                rtl_radio_model.sifs_writes++;
                if(rtl_radio_model.fault==RTL_RADIO_SIFS) {
                    bytes[0]=0x16;
                    bytes[1]=0x16;
                }
                if(rtl_radio_model.fault==RTL_RADIO_SIFS_RETRY)bytes[2]=0;
            }
            if(after_profile && reg==0xe4c) {
                assert(length==4 && val==0x001028d1 && !rtl_radio_model.commands &&
                       rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff &&
                       !rtl_radio_model.reg[0xe2b]);
                rtl_radio_model.e4c_writes++;
                if(rtl_radio_model.fault==RTL_RADIO_E4C)bytes[2]&=~0x10u;
            }
            if(after_profile && (reg==0xc14 || reg==0xca0 || reg==0xc80 || reg==0xc94 || reg==0xc4c)) {
                assert(length==4 && !rtl_radio_model.commands &&
                       !rtl_radio_model.post_lc_triggers && rtl_radio_model.channel==0x7401 &&
                       rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff);
                rtl_radio_model.iq_writes++;
                if(reg==0xc14) {
                    assert(val==0x400004f7);
                    if(rtl_radio_model.fault==RTL_RADIO_RX_IQ)bytes[3]=0; /* Lost non-IQ bits. */
                } else if(reg==0xca0) {
                    assert(val==0x5a && rtl_radio_model.fault==RTL_RADIO_RX_IQ_EXT);
                    bytes[3]=0xa0; /* Dropped extension update. */
                } else {
                    assert(reg==0xc80 && val==0x400b0102);
                    if(rtl_radio_model.fault==RTL_RADIO_TX_IQ)bytes[2]=0; /* Lost TX coefficient. */
                }
            }
        }
        assert(reg!=0xda0 && reg!=0xda4 && reg!=0xda8 && reg!=0xcf0);
        if(reg==0x840 && val>>20==0) {
            if(after_profile) {
                assert(val==0x32ed3 && rtl_radio_model.rf0==0x132e15 &&
                    rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff);
                rtl_radio_model.rf0=0x132e14;
                if(rtl_radio_model.fault==RTL_RADIO_RX_IQ_EXT) {
                    rtl_radio_model.reg[0xca0]=0x5a;
                    rtl_radio_model.reg[0xca3]=0xa0;
                }
            } else rtl_radio_model.rf0=val==0x30159?0x132e15:val;
        }
        if(reg==0x840 && val>>20==0x18) {
            if(after_profile && (val&0x8000)) {
                assert(val==0x0180f401 && !rtl_radio_model.post_lc_triggers &&
                    rtl_passive.rf0_valid==3 && rtl_passive.rf0[RTL_CU_RF0_PRE_LC]==0x132e14 &&
                    rtl_passive.iq_ready && rtl_passive.iq_valid==0x3ff && rtl_radio_model.iq_writes==2 &&
                    rtl_passive.iq_verified_us<rtl_passive.post_lc_started_us &&
                    rtl_radio_cr()==rtl_radio_startup_cr() && rtl_radio_model.reg[0x522]==0xff);
                rtl_radio_model.post_lc_triggers++;
            }
            if(after_profile && (val&0x3ff)==10)
                rtl_radio_model.rf0=rtl_radio_model.fault==RTL_RADIO_RF0?0x110e14:0x130e14;
            if(after_profile && (val&0x3ff)==10 && rtl_radio_model.fault==RTL_RADIO_LED_MUX_DRIFT)
                rtl_radio_model.reg[0x04e]&=0x7f;
            if(after_profile && (val&0x3ff)==10 && rtl_radio_model.fault==RTL_RADIO_IQ_TUNE_DRIFT)
                rtl_radio_model.reg[0xc14]^=1;
            rtl_radio_model.channel=val&0xfffff;
        }
    }
    rtl_firmware_completion(strict_control.status,slot,1,0);
}

static void test_rtl8188cu_passive(const char *path,const char *firmware_path) {
    uint8_t blob[RTL_CU_PROFILE_BYTES];
    FILE *profile=fopen(path,"rb");
    assert(profile && fread(blob,1,sizeof blob,profile)==sizeof blob && fgetc(profile)==EOF);
    assert(fclose(profile)==0 && rtl_cu_profile_valid(blob,sizeof blob));
    uint8_t image[RTL8188CU_IMAGE_SIZE];
    FILE *firmware=fopen(firmware_path,"rb");
    assert(firmware && fread(image,1,sizeof image,firmware)==sizeof image && fgetc(firmware)==EOF);
    assert(fclose(firmware)==0 && rtl8188cu_image_matches(image,sizeof image));
    unsigned trials=RTL_RADIO_RX_BAD_CURSOR+1;
#ifdef SRVROS_RTL8188CU_STATION_TEST
    trials+=RTL_STATION_NO_SIBLING;
#endif
    for(unsigned trial=0;trial<trials;trial++) {
#ifdef SRVROS_RTL8188CU_IP_TEST
        if(rtl_station_ip_fixture && trial!=RTL_RADIO_RX_BAD_CURSOR+RTL_STATION_OK)continue;
#endif
        enum rtl_radio_fault fault=trial<=RTL_RADIO_RX_BAD_CURSOR?(enum rtl_radio_fault)trial:RTL_RADIO_OK;
        struct xhci_device *d=rtl_hub_fixture();
        uint8_t *command_memory;
        assert(alloc_frame_zero(&xhci.command_ring_phys,(void **)&command_memory));
        xhci.command_ring=(struct xhci_trb *)command_memory;xhci.command_cycle=true;
        test_time_step=1;
        rtl_probe_case=rtl_probe_hub_requests=rtl_probe_device_requests=0;
        native_boundary_mmio_hook=rtl_probe_model;
        assert(xhci_rtl8188cu_capture_identity());
        memset(&rtl_passive,0,sizeof rtl_passive);
        memset(&rtl_station,0,sizeof rtl_station);
#ifdef SRVROS_RTL8188CU_STATION_TEST
        rtl_station_fixture=trial<=RTL_RADIO_RX_BAD_CURSOR?RTL_STATION_OFF:
            (enum rtl_station_fixture)(trial-RTL_RADIO_RX_BAD_CURSOR);
        rtl_station_test_m1=false;
        if(rtl_station_fixture==RTL_STATION_NO_SIBLING)xhci.devices[2].present=false;
#endif
        memset(&rtl_radio_model,0,sizeof rtl_radio_model);
        memset(&rtl_fw_model,0,sizeof rtl_fw_model);
        rtl_fw_model.image=image;
        rtl_fw_model.shared_regs=rtl_radio_model.reg;
        rtl_fw_model.fault=fault==RTL_RADIO_FW_SHORT?RTL_FW_SHORT:
            fault==RTL_RADIO_FW_CHECKSUM?RTL_FW_CHECKSUM:RTL_FW_NORMAL;
        rtl_fw_model.rx_drift=fault==RTL_RADIO_FW_GATE_DRIFT;
        rtl_radio_model.reg[0]=0xf8;
        rtl_radio_model.reg[0x01]=0x82;
        rtl_radio_model.reg[0x04]=0x02;
        rtl_radio_model.reg[0x05]=0x48;
        rtl_radio_model.reg[0x0a]=0x20;
        rtl_radio_model.reg[0x15]=fault==RTL_RADIO_LOOPBACK_READY?0xe9:fault==RTL_RADIO_LOOPBACK_BASELINE?0xa8:0xa9;
        rtl_radio_model.reg[0x80]=5;
        rtl_radio_model.reg[0x82]=0x0b;
        rtl_radio_model.reg[0xf0]=0x35;rtl_radio_model.reg[0xf1]=7;
        rtl_radio_model.reg[0xf2]=0x40;rtl_radio_model.reg[0xf3]=4;
        rtl_radio_model.reg[0x24]=0x0f;
        rtl_radio_model.reg[0x26]=0x91;
        rtl_radio_model.reg[0x27]=0x03;
        rtl_radio_model.reg[0x2a]=0xff;
        rtl_radio_model.reg[0x66a]=0x30;
        rtl_radio_model.reg[0x66b]=0x0e;
        rtl_radio_model.reg[0x04c]=0x82;
        rtl_radio_model.reg[0x04d]=0x82;
        rtl_radio_model.reg[0x04e]=0x02;
        rtl_radio_model.reg[0x428]=0x16;
        rtl_radio_model.reg[0x429]=0x16;
        rtl_radio_model.reg[0x42a]=0x07;
        rtl_radio_model.reg[0x42b]=0x07;
        rtl_radio_model.reg[0x600]=0xc0;
        rtl_radio_model.reg[0x10c]=0xf7;
        rtl_radio_model.reg[0x10d]=0xab;
        rtl_radio_model.reg[0xfe55]=0x28;
        rtl_radio_model.reg[0xfe40]=fault==RTL_RADIO_USB_IF_READY?0xe0:0xe7;
        rtl_radio_model.reg[0xfe41]=fault==RTL_RADIO_USB_IF_READY?0x8d:fault==RTL_RADIO_USB_IF_BASELINE?0xac:0xad;
        rtl_radio_model.reg[0xfe42]=fault==RTL_RADIO_USB_IF_READY?0:1;
        rtl_radio_model.reg[0xfe66]=0x32;
        rtl_radio_model.reg[0xb6b]=0x80;
        rtl_radio_model.report_selector=1;
        rtl_radio_model.fault=fault;rtl_radio_model.profile=blob;
        test_time_step=1;rtl_test_clock=true;
        rtl_test_delay=rtl_radio_delay;
        native_boundary_mmio_hook=rtl_radio_transport;
#ifdef SRVROS_RTL8188CU_STATION_TEST
        if(rtl_station_fixture) {
            uint8_t credential[52]={'S','R','C','U','W','P','A',1};
            memcpy(credential+8,hs_spa,6);
            memcpy(credential+14,hs_aa,6);
            memcpy(credential+20,hs_pmk,32);
            bool ip=false;
            bool expect_success=rtl_station_fixture==RTL_STATION_OK;
#ifdef SRVROS_RTL8188CU_IP_TEST
            ip=rtl_station_ip_fixture;
            expect_success=expect_success && !rtl_station_no_offer;
            if(rtl_station_report_fixture==RTL_CU_CCX_UNAVAILABLE)
                rtl_radio_model.reg[RTL_CU_C2H_OWNER]=0xff;
#endif
            bool ok;
#ifdef SRVROS_RTL8188CU_IP_TEST
            if(rtl_station_desktop_fixture) {
                struct xhci_device *hub=&xhci.devices[0];
                native_boundary_mmio_hook=NULL;
                control_model=hub;hub_model_status=0x503;
                service_hub_changes();
                assert(hub->hub_status_pending && hub->control_pending && hub->hub_poll_port==1);
                control_model=NULL;
                native_boundary_mmio_hook=rtl_radio_transport;
                ok=xhci_rtl8188cu_run_desktop(image,sizeof image,blob,sizeof blob,credential,sizeof credential,
                    NULL,rtl_test_desktop_begin,rtl_test_desktop_running);
                assert(!hub->hub_status_pending && !hub->control_pending && hub->hub_poll_port==2);
            }
            else
#endif
                ok=rtl_cu_capture_station(image,sizeof image,blob,sizeof blob,credential,sizeof credential,ip);
            assert(ok==expect_success);
            if(rtl_station_fixture==RTL_STATION_QUEUE_LOAD || rtl_station_early_dma_failure()) {
                assert(rtl_passive.parked && !rtl_radio_cr() && rtl_radio_model.reg[0x522]==0xff &&
                       !rtl_radio_model.commands && !rtl_radio_model.posts && !d->rtl8188cu_firmware_ready &&
                       !xhci.devices[2].control_success && !xhci.devices[3].control_success && !network_count);
                rtl_radio_assert_auth_trace();
                continue;
            }
            assert(rtl_station.keys_erased && rtl_station.tx_stopped && rtl_passive.parked &&
                   !rtl_station.pending && !rtl_passive.pending && rtl_radio_model.commands==3 &&
                   !rtl_radio_cr() && rtl_radio_model.reg[0x522]==0xff && !network_count);
            assert(!xhci.devices[2].control_success && !xhci.devices[3].control_success);
            if(rtl_station_fixture==RTL_STATION_OK) {
                assert(rtl_station.auth_ok && rtl_station.assoc_ok && rtl_station.aid==23 && rtl_station.qos &&
                       rtl_station.m1 && rtl_station.m2 && rtl_station.m3 && rtl_station.m4 &&
                       rtl_station.leave && rtl_station.sends==rtl_station.completed);
                assert(rtl_station.sends==(ip?rtl_ip.completed+5u:5u));
            } else if(rtl_station_fixture==RTL_STATION_BAD_MIC) {
                assert(rtl_station.last_rx==WPA2_HS_RX_MIC && rtl_station.m1 && rtl_station.m2 &&
                       !rtl_station.m3 && !rtl_station.m4 && rtl_station.leave && rtl_station.sends==4);
            } else {
                assert(!rtl_station.leave);
            }
            rtl_radio_assert_auth_trace();
            continue;
        }
#endif
        if(fault==RTL_RADIO_PROFILE)blob[0]^=1;
        if(fault==RTL_RADIO_BAD_IMAGE)image[32]^=1;
        bool received=fault==RTL_RADIO_OK || fault==RTL_RADIO_LOOPBACK_READY || fault==RTL_RADIO_USB_IF_READY ||
            fault==RTL_RADIO_RX_LINK_STOP || fault==RTL_RADIO_RX_LINK_PENDING || fault==RTL_RADIO_RX_LATE_COMPLETE;
        assert(xhci_rtl8188cu_capture_passive(image,sizeof image,blob,sizeof blob)==received);
        if(fault==RTL_RADIO_PROFILE)blob[0]^=1;
        if(fault==RTL_RADIO_BAD_IMAGE)image[32]^=1;
        if(fault==RTL_RADIO_PROFILE || fault==RTL_RADIO_BAD_IMAGE) {
            assert(!rtl_fw_model.writes && !rtl_radio_model.writes && !rtl_radio_model.commands && !rtl_radio_model.posts);
        } else if(fault==RTL_RADIO_LLT) {
            assert(rtl_radio_model.links==250 && rtl_passive.linked==249 && !rtl_radio_model.profile_writes &&
                !rtl_fw_model.arm_writes && !d->rtl8188cu_download_started_us && rtl_passive.parked &&
                !rtl_radio_model.commands && !rtl_radio_model.posts);
        } else if(fault==RTL_RADIO_APS_BUSY || fault==RTL_RADIO_APS_READBACK) {
            assert(!rtl_radio_model.links && !rtl_radio_model.profile_writes && !rtl_fw_model.arm_writes &&
                !rtl_radio_model.commands && !rtl_radio_model.posts && rtl_radio_model.reg[0x01]==0x82);
            assert(rtl_passive.aps_attempted && !rtl_passive.aps_ready && !rtl_passive.enable_reads);
            if(fault==RTL_RADIO_APS_BUSY)
                assert(!rtl_radio_model.aps_writes && rtl_passive.aps_reads==1 && rtl_passive.aps_before==0x4902);
            else
                assert(rtl_radio_model.aps_writes==1 && rtl_passive.aps_reads==2 &&
                    rtl_passive.aps_before==0x4802 && rtl_passive.aps_after==0x4802);
        } else if(fault==RTL_RADIO_XTAL_READBACK) {
            assert(rtl_radio_model.links==256 && !rtl_radio_model.profile_writes &&
                   !rtl_radio_model.commands && !rtl_radio_model.posts && rtl_radio_model.xtal_writes==1);
            assert(rtl_passive.xtal_attempted && !rtl_passive.xtal_ready && rtl_passive.xtal_reads==2 &&
                   rtl_passive.xtal_before==0x0391800f && rtl_passive.xtal_after==0x0391800f);
        } else if(fault==RTL_RADIO_APSD_STUCK) {
            assert(rtl_radio_model.apsd_polls==32 && !rtl_radio_model.rx_gate_writes &&
                   !rtl_radio_model.links && !rtl_fw_model.arm_writes && !rtl_radio_model.profile_writes &&
                   !rtl_radio_model.commands && !rtl_radio_model.posts && rtl_passive.parked);
        } else if(fault==RTL_RADIO_PROTOCOL || fault==RTL_RADIO_SCHEDULE_READBACK || fault==RTL_RADIO_SECURITY_READBACK) {
            unsigned readback=fault==RTL_RADIO_PROTOCOL?0x02aa:fault==RTL_RADIO_SCHEDULE_READBACK?0x029a:0x00ba;
            assert(!rtl_radio_model.links && !rtl_radio_model.profile_writes && !rtl_fw_model.arm_writes &&
                   !rtl_radio_model.commands && !rtl_radio_model.posts && rtl_radio_model.rx_gate_writes==1 &&
                   rtl_passive.early_rx_reads==2 && !rtl_passive.early_rx_before &&
                   rtl_passive.early_rx_after==readback &&
                   !rtl_passive.early_rx_us && !rtl_passive.rx_cr_valid &&
                   rtl_passive.parked);
        } else if(fault==RTL_RADIO_FW_SHORT || fault==RTL_RADIO_FW_CHECKSUM || fault==RTL_RADIO_FW_GATE_DRIFT) {
            assert(rtl_passive.buffer_ready && rtl_fw_model.arm_writes==1 && !d->rtl8188cu_firmware_ready &&
                   !rtl_radio_model.profile_writes && !rtl_radio_model.commands && !rtl_radio_model.posts);
            if(fault==RTL_RADIO_FW_SHORT)
                assert(rtl_fw_model.bytes==4096 && d->ep0_quarantined && !rtl_passive.parked);
            else
                assert(rtl_fw_model.bytes==16094 && !(rtl_radio_model.reg[0x80]&3) && rtl_passive.parked);
        } else if(fault==RTL_RADIO_WAIT) {
            assert(rtl_radio_model.profile_writes==482 && rtl_radio_model.profile_waits==1 &&
                !rtl_passive.profile_waits && !rtl_passive.startup_rf_valid &&
                !rtl_radio_model.commands && !rtl_radio_model.posts);
        } else {
            assert(rtl_radio_model.links==256 && rtl_radio_model.profile_writes==495);
        }
        if(rtl_radio_model.profile_writes) {
            assert(rtl_passive.xtal_reads==2 && rtl_passive.xtal_ready && rtl_passive.xtal_before==0x0391800f &&
                   rtl_passive.xtal_after==0x0011800f);
            assert(rtl_passive.aps_reads==2 && rtl_passive.aps_ready && rtl_passive.aps_after==0x0812 &&
                   rtl_radio_model.aps_writes==(fault==RTL_RADIO_SILENT?0u:1u));
            assert(rtl_passive.aps_before==(fault==RTL_RADIO_SILENT?0x0812u:0x4802u));
            assert(d->rtl8188cu_power_valid==0xff && rtl_fw_model.bytes==16094);
            assert(d->rtl8188cu_power_samples[RTL8188CU_POWER_AFTER_ISO_CLEAR]==0x82004802);
            assert(d->rtl8188cu_power_samples[RTL8188CU_POWER_BEFORE_APS]==
                   (fault==RTL_RADIO_SILENT?0x82000812u:0x82004802u));
            assert(d->rtl8188cu_power_samples[RTL8188CU_POWER_BEFORE_RF_RELEASE]==0x82000812);
            assert(d->rtl8188cu_power_samples[RTL8188CU_POWER_AFTER_RF_RELEASE]==0x80000812);
            assert(d->rtl8188cu_power_samples[RTL8188CU_POWER_FIRMWARE_READY]==0x80000812);
        }
        if(fault==RTL_RADIO_CAL_BUSY)
            assert(rtl_passive.startup_rf_valid && rtl_passive.startup_rf_channel==0xf401 &&
                rtl_passive.profile_waits==8 && !rtl_radio_model.commands && !rtl_radio_model.posts);
        if(fault==RTL_RADIO_POST_TEST_MODE)
            assert(rtl_passive.post_lc_attempted && !rtl_passive.post_lc_triggered &&
                !rtl_radio_model.post_lc_triggers && !rtl_radio_model.commands && !rtl_radio_model.posts);
        if(fault==RTL_RADIO_POST_CAL_BUSY)
            assert(rtl_passive.post_lc_triggered && rtl_passive.post_lc_read_valid &&
                rtl_passive.post_lc_channel==0xf401 && !rtl_radio_model.commands && !rtl_radio_model.posts);
        if(fault==RTL_RADIO_CHANNEL)assert(!rtl_radio_model.commands && !rtl_radio_model.posts);
        if(fault==RTL_RADIO_LOOPBACK_BASELINE || fault==RTL_RADIO_LOOPBACK_READBACK) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && !rtl_passive.dma_attempted && rtl_passive.parked);
            if(fault==RTL_RADIO_LOOPBACK_BASELINE)
                assert(!rtl_radio_model.loopback_writes && rtl_passive.loopback_reads==1 && rtl_passive.loopback_before==0xa8);
            else
                assert(rtl_radio_model.loopback_writes==1 && rtl_passive.loopback_reads==2 && rtl_passive.loopback_after==0xa9);
        }
        if(fault>=RTL_RADIO_USB_IF_BASELINE && fault<=RTL_RADIO_USB_IF_SHORT) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && !rtl_passive.dma_attempted &&
                   !rtl_passive.usb_if_ready && rtl_passive.usb_if_before_reads==3);
            if(fault==RTL_RADIO_USB_IF_BASELINE)
                assert(!rtl_radio_model.usb_if_writes && !rtl_passive.usb_if_after_reads && rtl_passive.usb_if_before==0x01ace7);
            if(fault==RTL_RADIO_USB_IF_READBACK)
                assert(rtl_passive.usb_if_writes==3 && rtl_passive.usb_if_after_reads==3 && rtl_passive.usb_if_after==0x00ade0);
            if(fault==RTL_RADIO_USB_IF_STUCK)
                assert(rtl_passive.usb_if_writes==3 && rtl_radio_model.usb_if_busy_reads==17 && rtl_passive.usb_if_after==0x808de0);
            if(fault==RTL_RADIO_USB_IF_SHORT)
                assert(rtl_passive.usb_if_writes==1 && rtl_radio_model.usb_if_writes==2 && !rtl_passive.usb_if_after_reads);
        }
        if(fault==RTL_RADIO_DMA_CONTROL || fault==RTL_RADIO_USB_AGG) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && !rtl_passive.admission_attempted &&
                   !rtl_passive.dma_ready && rtl_passive.dma_reads==10 && rtl_radio_model.dma_writes==2);
            if(fault==RTL_RADIO_DMA_CONTROL)assert(rtl_passive.dma_regs[RTL_CU_DMA_TRXDMA]==0xabf2);
            else assert(rtl_passive.dma_regs[RTL_CU_DMA_USB_OPTION]==0x28);
        }
        if(fault==RTL_RADIO_FILTER || fault==RTL_RADIO_DRIVER_INFO || fault==RTL_RADIO_BASEBAND) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts &&
                !rtl_passive.admission_ok && rtl_passive.admission_valid==0x3ff);
            if(fault==RTL_RADIO_FILTER)assert(rtl_passive.admission[RTL_CU_FILTER_MGT]==0x100);
            if(fault==RTL_RADIO_DRIVER_INFO)assert(!rtl_passive.admission[RTL_CU_DRIVER_INFO]);
            if(fault==RTL_RADIO_BASEBAND)assert(rtl_passive.admission[RTL_CU_OFDM_TRX]==0x03a05600);
        }
        if(fault==RTL_RADIO_RCR_READBACK)
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && rtl_passive.admission_valid==0x3ff &&
                   !rtl_passive.admission_ok && rtl_passive.admission[RTL_CU_FILTER_RCR]==0x7000790f);
        if(fault==RTL_RADIO_RF0 || fault==RTL_RADIO_PATH) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && rtl_passive.admission_ok &&
                !rtl_passive.phy_radio_ready && rtl_passive.phy_radio_reads==28 && rtl_passive.rf0_valid==15);
            assert(rtl_passive.rf0[RTL_CU_RF0_TUNED]==(fault==RTL_RADIO_RF0?0x110e14u:0x130e14u));
        }
        if(fault==RTL_RADIO_RF0_READ)
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && d->ep0_quarantined &&
                rtl_passive.rf0_write_ok && rtl_passive.rf0_valid==3 && !rtl_passive.post_lc_read_valid);
        if(fault==RTL_RADIO_LED_MUX) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && !rtl_radio_model.b68_writes &&
                   rtl_radio_model.ledcfg_writes==1 && rtl_passive.ledcfg_valid==3 &&
                   !rtl_passive.iq_ready && !rtl_passive.iq_valid && rtl_passive.ledcfg_after==0x00028282 &&
                   !rtl_passive.post_lc_attempted && !rtl_passive.iq_attempted);
        }
        if(fault==RTL_RADIO_LED_MUX_DRIFT || fault==RTL_RADIO_IQ_TUNE_DRIFT) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && rtl_passive.iq_ready &&
                   rtl_passive.post_lc_read_valid && rtl_passive.phy_radio_ready && !rtl_passive.iq_retained);
            if(fault==RTL_RADIO_LED_MUX_DRIFT)assert(!(rtl_radio_model.reg[0x04e]&0x80));
            else assert(rtl_passive.phy_radio[RTL_CU_PHY_IQ_RX]==0x400004f6);
        }
        if(fault==RTL_RADIO_B68)
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && !rtl_radio_model.iq_writes &&
                   rtl_radio_model.b68_writes==1 && rtl_passive.b68_attempted && rtl_passive.b68_valid &&
                   rtl_passive.b68_readback==0x80000000 && !rtl_passive.iq_ready && !rtl_passive.iq_valid);
        if(fault==RTL_RADIO_SIFS || fault==RTL_RADIO_SIFS_RETRY) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && !rtl_radio_model.b68_writes &&
                   !rtl_radio_model.iq_writes && rtl_radio_model.sifs_writes==1 && rtl_passive.sifs_valid &&
                   !rtl_passive.iq_ready && !rtl_passive.iq_valid);
            assert(rtl_passive.sifs_readback==(fault==RTL_RADIO_SIFS?0x07071616u:0x07000a10u));
        }
        if(fault==RTL_RADIO_E4C || fault==RTL_RADIO_IQ_MODE) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && !rtl_radio_model.iq_writes &&
                   !rtl_passive.iq_ready && !rtl_passive.iq_valid && rtl_passive.iq_startup_reads==6);
            if(fault==RTL_RADIO_E4C)
                assert(rtl_radio_model.e4c_writes==1 && rtl_passive.e4c_valid &&
                       rtl_passive.e4c_readback==0x000028d1);
            else
                assert(!rtl_radio_model.e4c_writes && !rtl_radio_model.b68_writes && !rtl_radio_model.sifs_writes &&
                       !rtl_passive.e4c_valid && rtl_passive.iq_startup[3]==0x80000000);
        }
        if(fault==RTL_RADIO_RX_IQ || fault==RTL_RADIO_RX_IQ_EXT || fault==RTL_RADIO_TX_IQ) {
            assert(!rtl_radio_model.commands && !rtl_radio_model.posts && !rtl_passive.post_lc_attempted &&
                   rtl_passive.iq_attempted && !rtl_passive.iq_ready && rtl_passive.iq_startup_reads==6);
            if(fault==RTL_RADIO_RX_IQ)
                assert(rtl_radio_model.iq_writes==1 && rtl_passive.iq_valid==3 &&
                       rtl_passive.iq_after[RTL_CU_IQ_RX]==0x4f7);
            else if(fault==RTL_RADIO_RX_IQ_EXT)
                assert(rtl_radio_model.iq_writes==2 && rtl_passive.iq_valid==15 &&
                       rtl_passive.iq_before[RTL_CU_IQ_RX_EXT]==0xa000005a &&
                       rtl_passive.iq_after[RTL_CU_IQ_RX_EXT]==0xa000005a);
            else
                assert(rtl_radio_model.iq_writes==2 && rtl_passive.iq_valid==0x3f &&
                       rtl_passive.iq_after[RTL_CU_IQ_TX]==0x40000102);
        }
        if(fault==RTL_RADIO_RX_GATE_DRIFT || fault==RTL_RADIO_SCHEDULE_DRIFT || fault==RTL_RADIO_SECURITY_DRIFT) {
            unsigned readback=fault==RTL_RADIO_RX_GATE_DRIFT?0x02aa:fault==RTL_RADIO_SCHEDULE_DRIFT?0x029a:0x00ba;
            assert(rtl_radio_model.commands==2 && !rtl_radio_model.posts && !rtl_passive.events &&
                rtl_passive.early_rx_us && rtl_passive.rx_cr_valid &&
                rtl_passive.rx_cr==readback);
            assert(!rtl_passive.samples[RTL_CU_ARMED].present &&
                rtl_passive.samples[RTL_CU_AFTER_STOP].state==3 && !rtl_passive.pending);
        } else if(fault==RTL_RADIO_TX_GATE_DRIFT || fault==RTL_RADIO_TX_PAUSE_DRIFT) {
            assert(rtl_radio_model.commands==2 && !rtl_radio_model.posts && !rtl_passive.events &&
                   !rtl_passive.rx_cr_valid && !rtl_passive.samples[RTL_CU_ARMED].present &&
                   rtl_passive.samples[RTL_CU_AFTER_STOP].state==3 && rtl_passive.parked);
        } else if(fault==RTL_RADIO_MAC_LISTEN_READBACK || fault==RTL_RADIO_MAC_LISTEN_PAUSE) {
            assert(rtl_radio_model.commands==2 && !rtl_radio_model.posts && rtl_radio_model.listen_writes==1);
            assert(rtl_passive.listen_written && rtl_passive.rx_cr_valid && !rtl_passive.listen_pause &&
                   rtl_passive.rx_cr==(fault==RTL_RADIO_MAC_LISTEN_READBACK?0x02bau:0x02fau));
            assert(!rtl_passive.samples[RTL_CU_ARMED].present && rtl_passive.parked);
        } else if(fault==RTL_RADIO_XTAL_DRIFT || fault==RTL_RADIO_LOOPBACK_DRIFT || fault==RTL_RADIO_USB_IF_DRIFT ||
                  fault==RTL_RADIO_RCR_DRIFT) {
            assert(rtl_radio_model.commands==2 && !rtl_radio_model.posts && !rtl_passive.events &&
                   rtl_passive.enable_reads==24);
            if(fault==RTL_RADIO_XTAL_DRIFT)assert(rtl_passive.enable_regs[RTL_CU_ENABLE_XTAL]==0x0311800f);
            if(fault==RTL_RADIO_LOOPBACK_DRIFT)assert(rtl_passive.enable_regs[RTL_CU_ENABLE_LOOPBACK]==0xa9);
            if(fault==RTL_RADIO_USB_IF_DRIFT)assert(rtl_passive.enable_regs[RTL_CU_ENABLE_USB_IF+2]==1);
            if(fault==RTL_RADIO_RCR_DRIFT)assert(rtl_passive.enable_regs[RTL_CU_ENABLE_RCR]==0x7000790f);
            assert(!rtl_radio_model.listen_writes);
            assert(!rtl_passive.samples[RTL_CU_ARMED].present && rtl_passive.samples[RTL_CU_AFTER_STOP].state==3);
        } else if(rtl_radio_model.commands) {
            const struct rtl_cu_rx_sample *armed=&rtl_passive.samples[RTL_CU_ARMED];
            const struct rtl_cu_rx_sample *before=&rtl_passive.samples[RTL_CU_BEFORE_STOP];
            const struct rtl_cu_rx_sample *after=&rtl_passive.samples[RTL_CU_AFTER_STOP];
            assert(armed->present && armed->state==1 && armed->valid==31 && !armed->posted);
            assert(rtl_passive.listen_written && rtl_passive.rx_cr_valid &&
                   rtl_passive.rx_cr==0x02fa && rtl_passive.listen_pause==0xff);
            assert(rtl_passive.early_rx_reads==2 && !rtl_passive.early_rx_before &&
                   rtl_passive.early_rx_after==0x02ba && rtl_passive.early_rx_us<rtl_passive.llt_started_us &&
                   rtl_passive.llt_started_us<d->rtl8188cu_download_started_us &&
                   d->rtl8188cu_download_started_us<armed->start_us &&
                   armed->end_us<rtl_passive.started_us);
            assert(rtl_passive.enable_reads==24 && rtl_passive.enable_regs[2]==0x0812 &&
                   rtl_passive.enable_regs[9]==0x02ba && rtl_passive.enable_regs[12]==0xf000790f &&
                   rtl_passive.enable_regs[16]==0x0e300000);
            assert(rtl_passive.enable_regs[RTL_CU_ENABLE_XTAL]==0x0011800f &&
                   rtl_passive.enable_regs[RTL_CU_ENABLE_XTAL+1]==0x00ffdb83 &&
                   rtl_passive.enable_regs[RTL_CU_ENABLE_LOOPBACK]==0xe9);
            assert(armed->phy_valid==15 && !after->phy_valid);
            assert(armed->report_valid==0x3fff && armed->report_restored && !after->report_valid &&
                armed->report[RTL_CU_OFDM_OK]==0x20000000 && armed->report[RTL_CU_CCK_OK]==0x60000000);
            assert(armed->dequeue==(rtl_passive.ep.ring_phys|1) && !armed->trb &&
                armed->regs[RTL_CU_CR]==0x02fa && armed->regs[RTL_CU_RCR]==0xf000790f);
            assert(before->present && before->state==1 && before->trb==rtl_passive.trb);
            assert(after->present && !after->valid && after->dequeue==rtl_radio_model.stopped_dequeue &&
                after->state==(fault==RTL_RADIO_STOP?1u:3u));
            assert(before->end_us>=before->start_us && after->start_us>=before->end_us);
        }
        if(fault==RTL_RADIO_MAC_LISTEN_DRIFT) {
            assert(rtl_radio_model.posts==1 && !rtl_passive.completed && rtl_passive.parked);
            assert(rtl_passive.samples[RTL_CU_AFTER_STOP].state==3);
        }
        if(fault==RTL_RADIO_SILENT || fault==RTL_RADIO_SAMPLE || fault==RTL_RADIO_PHY_SAMPLE) {
            const struct rtl_cu_rx_sample *pending=&rtl_passive.samples[RTL_CU_PENDING];
            assert(rtl_radio_model.commands==2 && rtl_radio_model.posts==1 &&
                !rtl_passive.pending && !rtl_passive.beacons && !rtl_passive.events);
            assert(pending->present && pending->pending && pending->posted==1 && pending->state==1 &&
                pending->dequeue==(pending->trb|1) && !pending->completed_after &&
                pending->regs[RTL_CU_RXFF_PTR]==0x40 && pending->regs[RTL_CU_RXPKT_NUM]==1);
            assert(pending->valid==(fault==RTL_RADIO_SAMPLE?15u:31u));
            assert(pending->phy_valid==(fault==RTL_RADIO_SILENT?15u:fault==RTL_RADIO_PHY_SAMPLE?1u:0u));
            if(pending->phy_valid)assert(pending->phy[RTL_CU_OFDM1]==0x30000);
            if(pending->phy_valid==15)assert(pending->phy[RTL_CU_SYNC]==7);
            const struct rtl_cu_rx_sample *before=&rtl_passive.samples[RTL_CU_BEFORE_STOP];
            assert(before->valid==(fault==RTL_RADIO_SILENT?31u:0u));
            assert(before->phy_valid==(fault==RTL_RADIO_SILENT?15u:0u));
            if(fault==RTL_RADIO_SILENT)
                assert(pending->report_valid==0x3fff && pending->report_restored &&
                    pending->report[RTL_CU_OFDM_OK]==0x2000002a && pending->report[RTL_CU_CCK_OK]==0x60000003 &&
                    pending->report[RTL_CU_OFDM_PPDU]==0xabcde && pending->report[RTL_CU_OFDM_FALSE]==0x100fedcb &&
                    pending->report[RTL_CU_HT_FAIL]==0xc0054321 &&
                    before->report_valid==0x3fff && before->report_restored && rtl_radio_model.report_writes==45);
        }
        if(fault==RTL_RADIO_REPORT) {
            const struct rtl_cu_rx_sample *pending=&rtl_passive.samples[RTL_CU_PENDING];
            assert(pending->present && pending->report_valid==1 && pending->report_restored &&
                pending->report[RTL_CU_OFDM_OK]==0x2000002a && !pending->report[RTL_CU_CCK_OK]);
            assert(rtl_radio_model.posts==1 && rtl_radio_model.commands==2 &&
                rtl_radio_model.report_bad_echoes==1 && rtl_radio_model.report_writes==33 &&
                rtl_passive.samples[RTL_CU_AFTER_STOP].state==3);
        }
        if(fault==RTL_RADIO_DECODE_REPORT) {
            const struct rtl_cu_rx_sample *pending=&rtl_passive.samples[RTL_CU_PENDING];
            assert(pending->present && pending->report_valid==0xfff && pending->report_restored &&
                pending->report[RTL_CU_OFDM_PPDU]==0xabcde && !pending->report[RTL_CU_HT_TOTAL] &&
                !pending->report[RTL_CU_HT_FAIL]);
            assert(rtl_radio_model.posts==1 && rtl_radio_model.commands==2 &&
                rtl_radio_model.report_bad_echoes==1 && rtl_radio_model.report_writes==44 &&
                rtl_passive.samples[RTL_CU_AFTER_STOP].state==3);
        }
        assert(rtl_radio_model.report_selector==1);
        if(received || fault==RTL_RADIO_STOP || fault==RTL_RADIO_RX_BAD_CYCLE || fault==RTL_RADIO_RX_BAD_CURSOR) {
            bool stopped_at_link=fault==RTL_RADIO_RX_LINK_STOP || fault==RTL_RADIO_RX_LINK_PENDING;
            unsigned inspected=stopped_at_link?63:fault==RTL_RADIO_RX_LATE_COMPLETE?65:159;
            assert(rtl_passive.elapsed_us>=4000000 && rtl_passive.elapsed_us<4100000);
            assert(rtl_passive.inspected==inspected && rtl_passive.completed==inspected);
            assert(rtl_passive.matches==2 && rtl_passive.beacons==4 && rtl_passive.rejected==inspected-4);
            for(unsigned reason=RTL_CU_RX_SHORT_DESC;reason<RTL_CU_RX_TARGET;reason++)
                assert(rtl_passive.dispositions[reason]==1);
            assert(rtl_passive.dispositions[RTL_CU_RX_TARGET]==2);
            assert(rtl_passive.dispositions[RTL_CU_RX_EMPTY]==inspected-14);
            assert(!rtl_passive.unexpected_events && rtl_passive.samples[RTL_CU_BEFORE_STOP].valid==31);
            if(stopped_at_link) {
                assert(rtl_radio_model.posts==(fault==RTL_RADIO_RX_LINK_STOP?63u:64u) && !rtl_radio_model.rx_wraps &&
                       rtl_radio_model.stopped_dequeue==((rtl_passive.ep.ring_phys+63*16)|1));
            } else if(fault==RTL_RADIO_RX_LATE_COMPLETE) {
                assert(rtl_radio_model.posts==65 && rtl_radio_model.rx_wraps==1 &&
                       !(rtl_radio_model.stopped_dequeue&1));
                assert(rtl_passive.samples[RTL_CU_BEFORE_STOP].completed_before==64);
            } else {
                assert(rtl_radio_model.posts==160 && rtl_radio_model.rx_wraps==2 && rtl_radio_model.rx_cycle);
                assert(rtl_passive.events==160 && rtl_passive.event_code==26 &&
                       rtl_passive.event_trb==rtl_passive.trb && rtl_passive.event_residue==4096);
            }
            bool stop_proved=fault!=RTL_RADIO_STOP && fault!=RTL_RADIO_RX_BAD_CYCLE && fault!=RTL_RADIO_RX_BAD_CURSOR;
            assert(rtl_passive.pending==!stop_proved);
        }
        if(fault==RTL_RADIO_RX_STALE_WRAP) {
            assert(rtl_passive.unexpected_events==1 && rtl_passive.failed);
            assert(rtl_radio_model.posts==63 && rtl_passive.inspected==63 && !rtl_radio_model.rx_wraps);
            assert(!rtl_passive.pending && rtl_passive.parked && rtl_passive.elapsed_us<4000000);
        }
        if(fault==RTL_RADIO_OK) {
            unsigned control=d->control_success;
            assert(!xhci_rtl8188cu_capture_passive(image,sizeof image,blob,sizeof blob) &&
                   d->control_success==control);
        }
        assert(!(rtl_radio_cr()&0x0005));
        if(fault==RTL_RADIO_SCHEDULE_PARK || fault==RTL_RADIO_SECURITY_PARK || fault==RTL_RADIO_MAC_LISTEN_PARK) {
            unsigned uncleared=fault==RTL_RADIO_SCHEDULE_PARK?0x0020:
                fault==RTL_RADIO_SECURITY_PARK?0x0200:0x0040;
            assert(rtl_passive.parked_cr_valid && rtl_passive.parked_cr==uncleared && rtl_passive.parked_pause==0xff);
            assert(!rtl_passive.parked && rtl_radio_model.posts==160 && rtl_passive.matches==2);
        } else if(fault==RTL_RADIO_SAMPLE || fault==RTL_RADIO_PHY_SAMPLE || fault==RTL_RADIO_RF0_READ ||
                  fault==RTL_RADIO_FW_SHORT || fault==RTL_RADIO_USB_IF_SHORT) {
            assert(d->ep0_quarantined && !d->rtl8188cu_firmware_active && !rtl_passive.parked_cr_valid);
            assert(rtl_radio_cr()==(rtl_passive.listen_written?0x02fau:0x02bau));
        } else {
            assert(!rtl_radio_cr() && !(rtl_radio_model.reg[0x1f]&7));
            if(rtl_passive.owner)
                assert(rtl_passive.parked_cr_valid && !rtl_passive.parked_cr && rtl_passive.parked_pause==0xff);
        }
        assert(!xhci.devices[2].control_success && !xhci.devices[3].control_success && !network_count);
    }
    rtl_test_clock=false;test_time_step=1000;
    rtl_test_delay=NULL;
    native_boundary_mmio_hook=NULL;
    memset(&rtl_passive,0,sizeof rtl_passive);
    puts("rtl8188cu: PASS native four-second RX, ring reuse, dispositions, stale events and stop proof");
#ifdef SRVROS_RTL8188CU_STATION_TEST
    puts("rtl8188cu: PASS native Auth/Assoc/WPA2, bad MIC, uncertain OUT, missing sibling and teardown");
    puts("rtl8188cu: PASS native pre-firmware TX queue order, retained allocation and USB OUT admission");
    puts("rtl8188cu: PASS native early TX DMA with TX paused, firmware gate drift and rollback");
#endif
}
static struct xhci_device *tt_cleanup_fixture(void) {
    struct xhci_device *d=control_fixture();
    d->parent_slot_id=3;d->hub_port_id=4;d->addressed=true;
    context_write32(d->output_context,0,2,2u|(6u<<8));context_write32(d->output_context,0,3,(2u<<27)|37);
    d->control_failed=true;d->control_completion=6;context_write32(d->output_context,1,0,2);
    struct xhci_device *hub=&xhci.devices[1];
    *hub=(struct xhci_device){.present=true,.configured=true,.slot_id=2,.speed=3,.port_id=1,.hub_ports=8};
    assert(allocate_device_runtime(hub));context_write32(hub->output_context,0,0,1u<<26);
    context_write32(hub->output_context,0,3,(3u<<27)|9);
    xhci.devices[2]=(struct xhci_device){.present=true,.configured=true,.slot_id=3,.speed=1,.port_id=1,
        .hub_ports=8,.parent_slot_id=2,.hub_port_id=6,.control_pending=true};
    xhci.devices[3]=(struct xhci_device){.present=true,.configured=true,.slot_id=4,.speed=1,.port_id=1,.parent_slot_id=2,.hub_port_id=7};
    xhci.devices[4]=(struct xhci_device){.present=true,.configured=true,.slot_id=5,.speed=3,.port_id=1,.parent_slot_id=2,.hub_port_id=8};
    control_model=hub;recovery_auto=true;return d;
}
static void test_shared_tt_cleanup(void) {
    for(unsigned failure=0;failure<5;failure++) {
        struct xhci_device *d=tt_cleanup_fixture(),*hub=&xhci.devices[1];
        uint64_t allocated=pool_used,old=d->ep0_ring_phys;
        hub->control_pending=true;assert(!xhci_recover_control(1) && pool_used==allocated);hub->control_pending=false;
        hub->tt_cleanup_owner=7;assert(!xhci_recover_control(1) && pool_used==allocated);hub->tt_cleanup_owner=0;
        context_write32(d->output_context,0,3,(2u<<27)|128);assert(!xhci_recover_control(1) && pool_used==allocated);
        context_write32(d->output_context,0,3,37);assert(!xhci_recover_control(1) && pool_used==allocated);
        context_write32(d->output_context,0,3,0);assert(!xhci_recover_control(1) && pool_used==allocated);
        context_write32(d->output_context,0,3,(2u<<27)|37);
        context_write32(hub->output_context,0,0,(1u<<26)|(1u<<25));assert(!xhci_recover_control(1));
        context_write32(hub->output_context,0,0,1u<<26);
        if(failure==1 || failure==2)tt_fail_at=failure;
        if(failure==3)tt_change_address_at=1;
        if(failure==4)recovery_timeout_at=1;
        assert(xhci_recover_control(1)==(failure==0));
        assert(!hub->tt_cleanup_owner && !freed && d->control_recovery_attempted);
        if(!failure) {
            assert(tt_calls==2 && tt_values[0]==(37u<<4) && tt_values[1]==((37u<<4)|0x8000) &&
                tt_indices[0]==1 && tt_indices[1]==1);
            assert(recovery_trace_count==4 && recovery_trace[0]==14 && recovery_trace[1]==8 &&
                recovery_trace[2]==9 && recovery_trace[3]==16);
            assert(d->ep0_ring_phys!=old && d->retired_ep0_ring_phys==old && !d->control_failed);
            assert(!xhci.devices[3].removed && !xhci.devices[4].removed);
        } else {
            assert(hub->tt_cleanup_failed && d->removed && xhci.devices[3].removed);
            assert(d->ep0_ring_phys==old && d->retired_ep0_ring_phys);
            if(failure==1 || failure==2)assert(hub->removed && xhci.devices[4].removed);
            else assert(!hub->removed && xhci.devices[4].configured);
            assert(recovery_commands==1); /* No fresh dequeue after failed cleanup/proof. */
        }
    }
    struct xhci_device *d=tt_cleanup_fixture(),*hub=&xhci.devices[1];
    hub->tt_cleanup_owner=1;uint64_t before=hub->ep0_enqueue;
    test_time=0;test_time_step=0;service_hub_changes();
    assert(hub->ep0_enqueue==before && !hub->control_pending);hub->tt_cleanup_owner=0;
    /* A periodic endpoint never receives CLEAR_TT_BUFFER. */
    d->control_failed=false;d->control_completion=0;d->hid_mouse=true;context_write32(d->output_context,1,0,1);
    void *ring=NULL,*buffer=NULL;assert(alloc_frame_zero(&d->interrupt_ring_phys,&ring));d->interrupt_ring=ring;
    assert(alloc_frame_zero(&d->interrupt_buffer_phys,&buffer));d->interrupt_buffer=buffer;
    d->interrupt_dci=3;d->interrupt_max_packet=8;d->interrupt_failed=true;d->last_interrupt_completion=6;
    context_write32(d->output_context,3,0,2);control_model=d;
    assert(xhci_recover_endpoint(1,3) && !tt_calls);
    d=tt_cleanup_fixture();hub=&xhci.devices[1];
    d->control_failed=false;d->bulk_pending=true;d->bulk_failed=true;
    unsigned wake_before=bulk_wakes;quarantine_unsafe_tt(d);
    assert(hub->tt_cleanup_failed && d->removed && d->bulk_pending && bulk_wakes>wake_before &&
        xhci.devices[3].removed && !xhci.devices[4].removed && !freed);
    puts("xhci-shared-tt: PASS physical address/both directions/single-TT index, owner lease, periodic exclusion, failure domain and pinned DMA");
}
static void test_hid_cancellation(void) {
    struct xhci_device *d=control_fixture();static uint8_t report[8]={1,0,0};
    d->hid_mouse=true;d->interrupt_buffer=report;d->interrupt_max_packet=8;
    handle_hid_mouse_report(d,8);assert(last_usb_mouse==0 && usb_mouse_buttons==1);
    d->retiring=true;unsigned before=usb_mouse_cancels;
    assert(device_removed(d) && usb_mouse_cancels==before+1 && !usb_mouse_buttons && !d->hid_have_absolute);
    d=control_fixture();d->hid_mouse=true;d->interrupt_pending=true;d->interrupt_ready=true;
    d->interrupt_trb=0xa000;d->interrupt_dci=3;d->interrupt_max_packet=8;
    struct xhci_trb error={.parameter_low=0xa000,.status=6u<<24,.control=(32u<<10)|(1u<<24)|(3u<<16)};
    before=usb_mouse_cancels;dispatch_transfer_event(&error);
    assert(usb_mouse_cancels==before+1 && d->interrupt_failed && !d->interrupt_ready);
    puts("xhci-hid-cancel: PASS per-record pointer source cancellation on removal and endpoint failure");
}
static struct xhci_device *hid_report_fixture(unsigned kind) {
    struct xhci_device *d=control_fixture();void *ring=NULL,*buffer=NULL;
    assert(alloc_frame_zero(&d->interrupt_ring_phys,&ring));d->interrupt_ring=ring;
    assert(alloc_frame_zero(&d->interrupt_buffer_phys,&buffer));d->interrupt_buffer=buffer;
    d->interrupt_dci=3;d->interrupt_max_packet=8;d->interrupt_ready=d->interrupt_cycle=true;
    d->hid_keyboard=kind==0;d->hid_mouse=kind!=0;d->hid_absolute_pointer=kind==2;
    submit_interrupt_poll(d);return d;
}
static void complete_hid_report(struct xhci_device *d,unsigned actual) {
    struct xhci_trb event={.parameter_low=d->interrupt_trb,.parameter_high=d->interrupt_trb>>32,
        .status=((actual<8?13u:1u)<<24)|(8-actual),.control=(32u<<10)|(1u<<24)|(3u<<16)};
    dispatch_transfer_event(&event);
}
static void test_relative_mouse_layout(void) {
    /* Air7,2 external YSPRINGTECH 10c4:0005, interface 0. */
    static const uint8_t config[] = {
        9,2,34,0,1,1,0,0xa0,50, 9,4,0,0,1,3,1,2,0,
        9,0x21,0x11,1,0,1,0x22,64,0, 7,5,0x81,3,8,0,10
    };
    static const uint8_t descriptor[] = {
        0x05,1,0x09,2,0xa1,1,0x09,1,0xa1,0,0x05,9,0x19,1,0x29,5,
        0x15,0,0x25,1,0x95,5,0x75,1,0x81,2,0x95,1,0x75,3,0x81,1,
        0x05,1,0x09,0x30,0x09,0x31,0x16,1,0x80,0x26,0xff,0x7f,0x75,16,0x95,2,
        0x81,6,0x09,0x38,0x15,0x81,0x25,0x7f,0x75,8,0x95,1,0x81,6,0xc0,0xc0
    };
    struct xhci_device *d=hid_report_fixture(1);
    assert(hid_mouse_report_size(config,sizeof config,0)==sizeof descriptor);
    assert(!hid_mouse_report_size(config,sizeof config,1));
    assert(!hid_mouse_report_size(config,26,0));
    for(unsigned i=0;i<sizeof descriptor;i++)
        assert(!hid_mouse_parse(descriptor,i,8,&d->mouse_layout));
    assert(!hid_mouse_parse(descriptor,sizeof descriptor,5,&d->mouse_layout));
    uint8_t configuration=0;
    memcpy(d->descriptor_buffer,config,sizeof config);
    assert(parse_hid_input_config(d,sizeof config,&configuration) && d->hid_boot_mouse);
    control_model=d;
    mouse_descriptor=descriptor;
    mouse_protocol=99;
    assert(select_hid_protocol(d,sizeof config) && mouse_protocol==1);
    mouse_descriptor=NULL;
    control_model=NULL;
    assert(d->mouse_layout.width==16 && d->mouse_layout.bytes==6 &&
           d->mouse_layout.x==8 && d->mouse_layout.y==24);
    const int32_t moves[][2]={{-1,0},{-1,0},{320,0},{0,-513},{0,513},{-32767,32767},{0,0}};
    for(unsigned i=0;i<sizeof moves/sizeof moves[0];i++) {
        uint16_t x=moves[i][0],y=moves[i][1];
        uint8_t packet[6]={0x19,x,x>>8,y,y>>8,0xff};
        memcpy(d->interrupt_buffer,packet,sizeof packet);
        complete_hid_report(d,sizeof packet);
        assert(last_usb_dx==moves[i][0] && last_usb_dy==moves[i][1] && usb_mouse_buttons==1);
    }
    assert(d->mouse_directions==15 && d->mouse_reports==7);
    assert(d->mouse_layout.wheel.offset==40 && d->mouse_layout.wheel.width==8);
    assert(last_usb_wy==48 && !last_usb_wx);
    complete_hid_report(d,5);
    assert(!usb_mouse_buttons && d->mouse_reports==7 && d->interrupt_pending);
    /* Wheel-only input must scroll repeatedly without moving the cursor. */
    const int steps[]={1,1,-2,0,127,-127};
    for(unsigned i=0;i<sizeof steps/sizeof steps[0];i++) {
        d->interrupt_buffer[5]=(uint8_t)steps[i];
        complete_hid_report(d,6);
        assert(!last_usb_dx && !last_usb_dy && !usb_mouse_buttons && !last_usb_wx);
        assert(last_usb_wy==-48*steps[i]);
    }
    assert(d->wheel_directions==3);
    /* One report ID, packed 12-bit axes and a trailing wheel. */
    uint8_t packed[sizeof descriptor+2]={0x85,7};
    memcpy(packed+2,descriptor,sizeof descriptor);
    packed[2+45]=12;
    assert(hid_mouse_parse(packed,sizeof packed,8,&d->mouse_layout));
    uint8_t packet[]={7,2,0xff,0x1f,0x80,0};
    memcpy(d->interrupt_buffer,packet,sizeof packet);
    complete_hid_report(d,sizeof packet);
    assert(last_usb_dx==-1 && last_usb_dy==-2047 && usb_mouse_buttons==2);
    complete_hid_report(d,sizeof packet);
    assert(d->mouse_reports==14 && !last_usb_wy);
    /* A fourth byte can be an unrelated field. Decode only declared wheels. */
    uint8_t other[sizeof descriptor+2];
    memcpy(other,descriptor,50);
    other[50]=0x05;other[51]=0x0c;
    memcpy(other+52,descriptor+50,sizeof descriptor-50);
    assert(hid_mouse_parse(other,sizeof other,8,&d->mouse_layout));
    assert(!d->mouse_layout.wheel.width && !d->mouse_layout.pan.width);
    uint8_t pan[sizeof other+1];
    memcpy(pan,other,52);
    pan[52]=0x0a;pan[53]=0x38;pan[54]=2;
    memcpy(pan+55,other+54,sizeof other-54);
    assert(hid_mouse_parse(pan,sizeof pan,8,&d->mouse_layout));
    d->interrupt_buffer[5]=0xfe;
    complete_hid_report(d,6);
    assert(last_usb_wx==-96 && !last_usb_wy && !last_usb_dx && !last_usb_dy);
    packed[2+49]=2; /* Absolute fields cannot feed relative motion. */
    assert(!hid_mouse_parse(packed,sizeof packed,8,&d->mouse_layout));
    d=hid_report_fixture(1);
    memcpy(d->descriptor_buffer,config,sizeof config);
    assert(parse_hid_input_config(d,sizeof config,&configuration));
    control_model=d;
    mouse_descriptor=packed+2;
    assert(select_hid_protocol(d,sizeof config) && mouse_protocol==0 && !d->mouse_layout.bytes);
    mouse_descriptor=NULL;
    control_model=NULL;
    puts("xhci-relative: PASS 10c4:0005 signed 16-bit axes, vertical wheel, AC Pan, no drift, packed 12-bit, ID and short input");
}

static void test_short_hid_recovery(void) {
    test_relative_mouse_layout();
    for(unsigned kind=0;kind<3;kind++) {
        unsigned minimum=kind==0?8:kind==1?3:5;
        for(unsigned short_length=0;short_length<minimum;short_length++) {
            struct xhci_device *d=hid_report_fixture(kind);uint8_t *report=d->interrupt_buffer;
            report[0]=1;
            if(kind==0)report[2]=4;
            else if(kind==1) {report[1]=5;report[2]=2;}
            else {report[2]=0x40;report[4]=0x60;}
            complete_hid_report(d,minimum);
            uint64_t accepted=kind?d->mouse_reports:d->hid_reports;
            assert(accepted==1);
            if(kind==1) {
                unsigned events=usb_mouse_events;
                report[0]=1;report[1]=5;report[2]=2;
                complete_hid_report(d,minimum);
                assert(d->mouse_reports==2 && usb_mouse_events==events+1 && last_usb_dx==5 && last_usb_dy==2);
                accepted=2; /* Equal relative deltas describe additional motion. */
            }
            d->keyboard_state.repeat_usage=4;
            unsigned events=usb_mouse_events,cancels=usb_mouse_cancels,releases=keyboard_release_reports;
            uint64_t enqueue=d->interrupt_enqueue;
            /* The fresh DMA buffer is zeroed; missing bytes must not become coordinates. */
            report[0]=1;
            complete_hid_report(d,short_length);
            assert((kind?d->mouse_reports:d->hid_reports)==accepted && d->interrupt_errors==1);
            assert(d->interrupt_ready && !d->interrupt_failed && d->interrupt_pending && d->interrupt_enqueue==enqueue+1);
            if(kind)assert(usb_mouse_events==events && usb_mouse_cancels==cancels+1 && !d->hid_have_absolute);
            else assert(!d->keyboard_state.repeat_usage && keyboard_release_reports==releases+1);
            report[0]=1;
            if(kind==0)report[2]=4;
            else if(kind==1) {report[1]=7;report[2]=(uint8_t)-3;}
            else {report[2]=0x70;report[4]=0x20;}
            complete_hid_report(d,minimum);
            assert((kind?d->mouse_reports:d->hid_reports)==accepted+1 && d->interrupt_pending);
            if(kind==1)assert(last_usb_dx==7 && last_usb_dy==-3);
            if(kind==2)assert(last_usb_dx==0 && last_usb_dy==0);
        }
    }
    puts("xhci-hid-short: PASS keyboard/relative/absolute minima, no fabricated input, local cancel/rearm and valid-report recovery");
}
static void test_class_recovery_refusal(void) {
    struct xhci_device *d=hid_report_fixture(1);d->interrupt_pending=false;
    d->interrupt_failed=true;d->last_interrupt_completion=6;context_write32(d->output_context,3,0,2);
    for(unsigned kind=0;kind<4;kind++) {
        struct xhci_network network={.ready=true,.registered=true};
        d->storage.block=kind==0?(struct block_device *)1:NULL;d->network=kind==1?&network:NULL;
        d->bulk_failed=kind==2;
        if(kind==3) {d->hid_mouse=false;d->trackpad.dci=3;d->trackpad.ready=false;d->trackpad.last_completion=6;}
        static struct xhci_device saved;saved=*d;uint64_t allocated=pool_used;unsigned commands=recovery_commands;
        assert(!xhci_recover_endpoint(1,3) && !memcmp(d,&saved,sizeof(saved)) &&
            pool_used==allocated && recovery_commands==commands && !freed);
    }
    puts("xhci-class-policy: PASS published BOT/network/ambiguous bulk/trackpad refusal without mutation or allocation");
}
static void test_nested_tt(void) {
    for(unsigned size64=0;size64<2;size64++) {
        stop_fixture();xhci.port_count=2;xhci.hcc_params1=size64?1u<<2:0;
        static uint8_t input[4096],before[4096];
        for(unsigned i=0;i<3;i++)xhci.devices[i]=(struct xhci_device){.present=true,.configured=true,
            .slot_id=i+1,.port_id=1,.speed=i?1:3,.hub_ports=8,.parent_slot_id=i?i:0,.hub_port_id=i?i+3:0};
        struct xhci_device leaf={.port_id=1,.speed=2,.parent_slot_id=3,.hub_port_id=7,.input_context=input};
        uint32_t tt=99;assert(device_tt_context(&leaf,&tt) && tt==(1u|(4u<<8)));
        assert(setup_address_input_context(&leaf) && context_read32(input,1,2)==tt);
        xhci.devices[0].speed=1;assert(device_tt_context(&leaf,&tt) && tt==0);
        xhci.devices[0].speed=3;xhci.devices[1].speed=3;
        assert(device_tt_context(&leaf,&tt) && tt==(2u|(5u<<8)));
        leaf.speed=3;leaf.parent_slot_id=1;assert(device_tt_context(&leaf,&tt) && !tt);
        leaf.speed=2;leaf.parent_slot_id=3;
        memset(input,0xa5,sizeof(input));memcpy(before,input,sizeof(input));
#define BAD_TT(statement,restore) do {statement;tt=99;     assert(!device_tt_context(&leaf,&tt) && tt==99);assert(!setup_address_input_context(&leaf));     assert(!memcmp(input,before,sizeof(input)));restore;} while(0)
        BAD_TT(leaf.parent_slot_id=31,leaf.parent_slot_id=3);
        xhci.devices[1].speed=1; /* Exercise an otherwise-valid all-FS cycle. */
        BAD_TT(xhci.devices[1].parent_slot_id=3,xhci.devices[1].parent_slot_id=1);
        xhci.devices[1].speed=3;
        BAD_TT(xhci.devices[2].removed=true,xhci.devices[2].removed=false);
        BAD_TT(xhci.devices[2].slot_disabled=true,xhci.devices[2].slot_disabled=false);
        BAD_TT(xhci.devices[2].configured=false,xhci.devices[2].configured=true);
        BAD_TT(xhci.devices[2].port_id=2,xhci.devices[2].port_id=1);
        BAD_TT(leaf.hub_port_id=0,leaf.hub_port_id=7);
        BAD_TT(leaf.hub_port_id=9,leaf.hub_port_id=7);
        BAD_TT(leaf.speed=4,leaf.speed=2);
#undef BAD_TT
        uint64_t enqueued=xhci.command_enqueue;
        leaf.parent_slot_id=31;assert(!address_device(&leaf) && xhci.command_enqueue==enqueued && !freed);
        /* Configure hub metadata with the correct command and its own think time. */
        struct xhci_device *hub=&xhci.devices[0];static uint8_t output[4096];hub->input_context=input;hub->output_context=output;
        for(unsigned think=0;think<4;think++) {
            hub->hub_tt_think_time=think;memset(output,0,sizeof(output));
            context_write32(output,0,0,(1u<<27)|(1u<<25));context_write32(output,0,2,0x510000);
            uint64_t ptr=xhci.command_ring_phys+xhci.command_enqueue*sizeof(struct xhci_trb);
            unsigned cmd=xhci.command_enqueue;
            xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=ptr,.parameter_high=ptr>>32,
                .status=1u<<24,.control=(xhci.event_cycle?1u:0u)|(33u<<10)|(1u<<24)};
            assert(configure_hub_context(hub));
            assert(((xhci.command_ring[cmd].control>>10)&63)==12 &&
                ((context_read32(input,1,2)>>16)&3)==think && !(context_read32(input,1,0)&(1u<<25)));
        }
    }
    puts("xhci-tt: PASS HS boundary/port across FS hubs, no fictitious FS translator, full ancestry refusal and hub Configure/think time");
}
static void test_interrupt_recovery(void) {
    for(unsigned failure=0;failure<5;failure++) {
        struct xhci_device *d=control_fixture();
        d->hid_keyboard=true;d->interrupt_dci=3;d->interrupt_max_packet=8;
        void *ring=NULL,*buffer=NULL;
        assert(alloc_frame_zero(&d->interrupt_ring_phys,&ring));d->interrupt_ring=ring;
        assert(alloc_frame_zero(&d->interrupt_buffer_phys,&buffer));d->interrupt_buffer=buffer;
        d->interrupt_failed=true;d->last_interrupt_completion=6;
        context_write32(d->output_context,3,0,2);
        uint64_t old=d->interrupt_ring_phys,allocated=pool_used;
        d->last_interrupt_completion=0;assert(!xhci_recover_endpoint(1,3) && pool_used==allocated);d->last_interrupt_completion=6;
        d->interrupt_pending=true;assert(!xhci_recover_endpoint(1,3));d->interrupt_pending=false;
        d->parent_slot_id=2;assert(!xhci_recover_endpoint(1,3));d->parent_slot_id=0;
        d->storage.block=(struct block_device *)1;assert(!xhci_recover_endpoint(1,3));d->storage.block=NULL;
        assert(!xhci_recover_endpoint(1,4) && !xhci_recover_endpoint(1,0));
        recovery_auto=true;control_model=d;
        if(failure==1)control_fail_clear=true;
        if(failure==2)recovery_fail_at=2;
        if(failure==3)recovery_timeout_at=1;
        if(failure==4)recovery_bad_dequeue=true;
        assert(xhci_recover_endpoint(1,3)==(failure==0));
        assert(d->interrupt_recovery_attempted && !freed && pool_used==allocated+1);
        if(failure==1)assert(recovery_commands==1 && d->control_failed);
        if(failure)assert(d->interrupt_failed && !d->interrupt_ready && d->interrupt_ring_phys==old && d->retired_interrupt_ring_phys);
        else {
            assert(d->interrupt_pending && d->interrupt_ring_phys!=old && d->retired_interrupt_ring_phys==old);
            assert(recovery_trace_count==3 && recovery_trace[0]==14 && recovery_trace[1]==1 && recovery_trace[2]==16);
            struct xhci_trb *setup=(struct xhci_trb *)(uintptr_t)d->control_td[0];
            assert((setup->parameter_low&0xffffff)==0x000102 && (setup->parameter_high&0xffff)==0x81);
            uint64_t enqueue=d->interrupt_enqueue;
            struct xhci_trb late={.parameter_low=old,.parameter_high=old>>32,.status=1u<<24,
                .control=(32u<<10)|(1u<<24)|(3u<<16)};
            dispatch_transfer_event(&late);assert(d->interrupt_enqueue==enqueue);
        }
        assert(!xhci_recover_endpoint(1,3));
    }
    /* Stopped recovery must preserve USB/host toggles: no reset or clear-halt. */
    for(unsigned failure=0;failure<3;failure++) {
        struct xhci_device *d=control_fixture();void *ring=NULL,*buffer=NULL;
        assert(alloc_frame_zero(&d->interrupt_ring_phys,&ring));d->interrupt_ring=ring;
        assert(alloc_frame_zero(&d->interrupt_buffer_phys,&buffer));d->interrupt_buffer=buffer;
        d->hid_keyboard=true;d->interrupt_dci=3;d->interrupt_max_packet=8;
        d->interrupt_pending=d->interrupt_ready=true;d->interrupt_cycle=true;
        context_write32(d->output_context,3,0,1);recovery_auto=true;
        if(failure==1)recovery_timeout_at=1;
        if(failure==2)recovery_bad_dequeue=true;
        assert(xhci_test_endpoint_recovery(1)==(failure==0));
        assert(recovery_trace[0]==15 && !d->control_td_count && !freed);
        if(!failure)assert(recovery_trace_count==2 && recovery_trace[1]==16 && d->interrupt_ready && d->interrupt_pending);
        else assert(d->interrupt_failed && !d->interrupt_ready);
    }
    puts("xhci-interrupt-recovery: PASS shared reset/clear-halt/dequeue order, fresh poll, owner/storage/TT/refusal and retained failures");
}
static void test_hub_route_depth(void) {
    uint32_t route=0;
    for(unsigned depth=0;depth<5;depth++) {
        uint32_t next=child_route_string(route,depth+1);
        assert(next==(route|((depth+1)<<(4*depth))) && next!=route);route=next;
    }
    assert(child_route_string(route,1)==UINT32_MAX);
    assert(child_route_string(0,0)==UINT32_MAX && child_route_string(0,16)==UINT32_MAX);
    puts("xhci-hub: PASS five route nibbles and exhausted/invalid path refusal");
}
static void test_slot_retirement(void) {
    stop_fixture();
    static uint64_t dcbaa[256];memset(dcbaa,0,sizeof(dcbaa));xhci.dcbaa=dcbaa;
    for(unsigned i=0;i<3;i++) {
        xhci.devices[i]=(struct xhci_device){.present=true,.configured=true,.slot_id=i+1,
            .port_id=1,.parent_slot_id=i?i:0,.bulk_buffer_phys=0x9000+i*4096};
        dcbaa[i+1]=0xa000+i*4096;
    }
    xhci.devices[3]=(struct xhci_device){.present=true,.configured=true,.slot_id=4,.port_id=2};
    assert(!xhci_retire_slot(0) && !xhci_retire_slot(5) && !disabled_count);
    test_space=2;assert(!xhci_retire_slot(1) && !xhci.devices[0].removed);test_space=1;
    xhci.sync_users=1;assert(!xhci_retire_slot(1));xhci.sync_users=0;
    for(unsigned i=0;i<3;i++)assert(xhci.devices[i].removed && xhci.devices[i].retiring);
    xhci.diagnostic_users=1;assert(!xhci_retire_slot(1));xhci.diagnostic_users=0;
    xhci.poll_users=1;assert(!xhci_retire_slot(1));xhci.poll_users=0;
    storage_retire_ready=false;assert(!xhci_retire_slot(1));storage_retire_ready=true;
    struct xhci_network network={.registered=true};xhci.devices[2].network=&network;
    retire_ready=false;assert(!xhci_retire_slot(1) && !disabled_count);retire_ready=true;
    disable_auto=true;assert(!xhci_retire_slot(1) && disabled_count==1);
    assert(!xhci_retire_slot(1) && disabled_count==2);assert(xhci_retire_slot(1));
    assert(disabled_count==3 && disabled_order[0]==3 && disabled_order[1]==2 && disabled_order[2]==1);
    for(unsigned i=0;i<3;i++)assert(xhci.devices[i].slot_disabled && !device_by_slot(i+1) &&
        !dcbaa[i+1] && xhci.devices[i].bulk_buffer_phys==0x9000+i*4096);
    assert(xhci_retire_slot(1) && disabled_count==3 && !freed && xhci.operational);
    assert(xhci.devices[3].configured && !xhci.devices[3].removed && device_by_slot(4)==&xhci.devices[3]);
    assert(!enumerate_port(0)); /* Permanent records block accidental re-enumeration. */
    stop_fixture();xhci.devices[0]=(struct xhci_device){.present=true,.slot_id=1};
    disable_auto=true;disable_wrong_slot=true;
    assert(!xhci_retire_slot(1) && xhci.command_failed && !xhci.devices[0].slot_disabled && !freed);
    stop_fixture();xhci.devices[0]=(struct xhci_device){.present=true,.slot_id=1};
    assert(!xhci_retire_slot(1) && xhci.command_failed && !freed);
    disable_auto=true;assert(!xhci_retire_slot(1) && !disabled_count); /* Late completion cannot recover timeout. */
    stop_fixture();xhci.max_slots=8;xhci.port_count=1;xhci.dcbaa=dcbaa;dcbaa[1]=0xabcdef;
    xhci.devices[1]=(struct xhci_device){.present=true,.port_id=1,.speed=1};
    xhci.devices[0]=(struct xhci_device){.present=true,.slot_id=1};
    xhci.event_ring[0]=(struct xhci_trb){.parameter_low=(uint32_t)xhci.command_ring_phys,
        .parameter_high=xhci.command_ring_phys>>32,.status=1u<<24,.control=1|(33u<<10)|(1u<<24)};
    assert(!address_device(&xhci.devices[1]) && xhci.command_failed && dcbaa[1]==0xabcdef);
    puts("xhci-slot: PASS subtree admission, provider drain, leaf-first disable, timeout/identity refusal and retained tombstones");
}

static unsigned root_reattach_fault,root_reattach_controls,root_reattach_commands;
static void root_reattach_model(uint64_t offset,uint32_t value) {
    struct xhci_device *old=&xhci.devices[0],*d=&xhci.devices[2];
    unsigned at=xhci.event_dequeue,cycle=xhci.event_cycle;
    if(offset==xhci.db_base && !value) {
        uint64_t index=(xhci.command_enqueue+XHCI_TRB_COUNT-2)%(XHCI_TRB_COUNT-1);
        const struct xhci_trb *cmd=&xhci.command_ring[index];
        unsigned type=(cmd->control>>10)&63;
        unsigned slot=1;
        const unsigned order[]={XHCI_TRB_TYPE_DISABLE_SLOT,XHCI_TRB_TYPE_ENABLE_SLOT,
            XHCI_TRB_TYPE_ADDRESS_DEVICE,XHCI_TRB_TYPE_CONFIGURE_ENDPOINT};
        assert(test_io_active && root_reattach_commands<sizeof order/sizeof order[0]);
        assert(type==order[root_reattach_commands++]);
        if(type==XHCI_TRB_TYPE_DISABLE_SLOT && root_reattach_fault==1)slot=3;
        if(type==XHCI_TRB_TYPE_ENABLE_SLOT)assert(old->slot_disabled && !xhci.dcbaa[1] && d->present);
        if(type==XHCI_TRB_TYPE_ADDRESS_DEVICE)assert(xhci.dcbaa[1]==d->output_context_phys);
        uint64_t ptr=xhci.command_ring_phys+index*sizeof(*cmd);
        xhci.event_ring[at]=(struct xhci_trb){.parameter_low=ptr,.parameter_high=ptr>>32,
            .status=1u<<24,.control=cycle|(XHCI_TRB_TYPE_COMMAND_COMPLETION<<10)|(slot<<24)};
    }
    if(offset!=xhci.db_base+4 || value!=1)return;
    assert(d==device_by_slot(1) && d->control_pending && old->slot_disabled && test_io_active);
    bool strict=strict_control.device==d;
    struct xhci_trb *setup=(struct xhci_trb *)(uintptr_t)(strict?strict_control.setup:d->control_td[0]);
    unsigned request=(setup->parameter_low>>8)&255,length=setup->parameter_high>>16;
    uint64_t ptr=strict?strict_control.status:d->control_td[d->control_td_count-1];
    if(request==USB_REQ_GET_DESCRIPTOR) {
        unsigned descriptor=setup->parameter_low>>24;
        static const uint8_t device[]={18,1,0,2,0,0,0,64,0x92,0x73,0x11,0xa7,0,1,0,0,0,1};
        static const uint8_t config[]={9,2,74,0,1,1,0,0x80,100,9,4,0,0,8,255,2,255,0,
            7,5,0x84,2,0,2,1,7,5,0x85,2,0,2,1,7,5,8,2,0,2,1,7,5,4,2,0,2,1,
            7,5,5,2,0,2,1,7,5,6,2,0,2,1,7,5,7,2,0,2,1,7,5,9,2,0,2,1};
        assert((descriptor==1 && (length==8 || length==18)) ||
               (descriptor==2 && (length==9 || length==74)));
        memcpy(d->descriptor_buffer,descriptor==1?device:config,length);
        if(descriptor==1 && length==18 && root_reattach_fault==3)d->descriptor_buffer[10]++;
    }else if(request==7) {
        assert(length==4 && (setup->parameter_low&255)==0xc0);
        uint32_t identity=(setup->parameter_high&0xffff)?0x76502000:0x76100002;
        if(root_reattach_fault==2)identity++;
        for(unsigned i=0;i<4;i++)d->descriptor_buffer[i]=identity>>(i*8);
    }else assert(request==USB_REQ_SET_CONFIGURATION && !length);
    if(!root_reattach_controls++) {
        uint64_t stale=old->ep0_ring_phys+32;
        xhci.event_ring[at]=(struct xhci_trb){.parameter_low=stale,.parameter_high=stale>>32,
            .status=1u<<24,.control=cycle|(XHCI_TRB_TYPE_TRANSFER_EVENT<<10)|(1u<<16)|(1u<<24)};
        if(++at==XHCI_EVENT_TRB_COUNT){at=0;cycle=!cycle;}
    }
    xhci.event_ring[at]=(struct xhci_trb){.parameter_low=ptr,.parameter_high=ptr>>32,
        .status=1u<<24,.control=cycle|(XHCI_TRB_TYPE_TRANSFER_EVENT<<10)|(1u<<16)|(1u<<24)};
}

static void test_wifi_root_reattach(void) {
    for(unsigned fault=0;fault<8;fault++) {
        stop_fixture();
        static uint64_t dcbaa[256];memset(dcbaa,0,sizeof dcbaa);xhci.dcbaa=dcbaa;
        xhci.max_slots=8;xhci.port_count=2;
        struct xhci_device *old=&xhci.devices[0],*disk=&xhci.devices[1];
        *old=(struct xhci_device){.present=true,.addressed=true,.slot_id=1,.port_id=1,.speed=3,
            .wifi_probe_attempted=true,.wifi_probe_ok=true,.wifi_identity={0x76100002,0x76502000},
            .vendor_id=0x7392,.product_id=0xa711,.device_bcd=0x0100};
        assert(allocate_device_runtime(old));
        dcbaa[1]=old->output_context_phys;
        memset(old->ep0_ring,0x5a,PMM_FRAME_SIZE);
        *disk=(struct xhci_device){.present=true,.configured=true,.slot_id=2,.port_id=2};
        static struct block_device storage;
        disk->storage.block=&storage;dcbaa[2]=0x100000;
        port_model.active=port_model.connected=true;
        port_model.state=(3u<<10)|XHCI_PORTSC_PP|XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
        *(uint32_t *)(registers+port_offset(1))=(4u<<10)|XHCI_PORTSC_PP|XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
        root_reattach_fault=fault;root_reattach_controls=root_reattach_commands=0;
        native_boundary_mmio_hook=root_reattach_model;
        wifi_probe_enabled=wifi_firmware_enabled=test_io_gate_allowed=true;
        struct wifi_root_reattach trial={0};
        assert(!wifi_root_reattach_begin(&trial,disk));
        old->parent_slot_id=2;assert(!wifi_root_reattach_begin(&trial,old));old->parent_slot_id=0;
        assert(wifi_root_reattach_begin(&trial,old));
        assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_WAIT_REMOVAL && !root_reattach_commands);
        port_model.state&=~(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
        port_model.state|=XHCI_PORTSC_CSC;
        test_io_active=true;xhci.sync_users=1;xhci.storage_sync_owner=disk;
        assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_DISABLE_SLOT && old->removed && !root_reattach_commands);
        test_io_active=false;xhci.sync_users=0;xhci.storage_sync_owner=NULL;
        if(fault==1) {
            assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_FAILED && xhci.command_failed);
            assert(!old->slot_disabled && dcbaa[1]==old->output_context_phys && !trial.replacement);
        }else {
            assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_WAIT_INSERTION && old->slot_disabled && !dcbaa[1]);
            assert(!device_by_slot(1) && !enumerate_port(0));
            assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_WAIT_INSERTION); /* Ack unplug CSC. */
            port_model.state|=XHCI_PORTSC_CCS|XHCI_PORTSC_CSC;
            assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_WAIT_INSERTION && !trial.stable);
            assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_WAIT_INSERTION && trial.stable);
            assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_WAIT_INSERTION && !port_model.resets);
            test_time+=100000;
            if(fault==4)port_model.never_complete=true;
            if(fault==5)port_model.change_during_first_reset=true;
            if(fault==6)port_model.fs_during_first_reset=true;
            if(fault==7) {
                port_model.disabled=true;
                port_model.state&=~XHCI_PORTSC_PED;
            }
            if(fault>=5) {
                unsigned max_resets=fault==7?WIFI_ROOT_REATTACH_RESETS:2;
                for(unsigned attempt=1;attempt<max_resets;attempt++) {
                    assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_WAIT_INSERTION);
                    assert(trial.resets==attempt && port_model.resets==attempt && !port_model.reset_pending);
                    assert(!trial.replacement && !dcbaa[1] && root_reattach_commands==1);
                    if(fault==5)assert(xhci.ports[0].reset_portsc&XHCI_PORTSC_CSC);
                    if(fault==6)assert(port_speed(xhci.ports[0].portsc)==1);
                    assert(wifi_root_reattach_step(&trial)==WIFI_ROOT_WAIT_INSERTION && trial.stable);
                    test_time+=100000;
                }
            }
            bool success=!fault || fault==5 || fault==6;
            assert(wifi_root_reattach_step(&trial)==(success?WIFI_ROOT_READY:WIFI_ROOT_FAILED));
            if(fault==4 || fault==7) {
                assert(!trial.replacement && !dcbaa[1] && root_reattach_commands==1);
                assert(trial.resets==(fault==4?1u:WIFI_ROOT_REATTACH_RESETS));
            }
            else {
                struct xhci_device *fresh=trial.replacement;
                assert(fresh==&xhci.devices[2] && device_by_slot(1)==fresh && fresh->slot_id==old->slot_id);
                assert(dcbaa[1]==fresh->output_context_phys && fresh->output_context_phys!=old->output_context_phys);
                assert(fresh->ep0_ring_phys!=old->ep0_ring_phys && fresh->descriptor_buffer_phys!=old->descriptor_buffer_phys);
                assert(fresh->firmware.configured==success && fresh->wifi_probe_ok==success);
                assert(root_reattach_commands==(success?4u:3u) && root_reattach_controls==(fault==3?4u:fault==2?6u:7u));
                if(success) {
                    native_boundary_mmio_hook=NULL;disable_auto=true;
                    assert(xhci_retire_slot(1) && fresh->slot_disabled && !dcbaa[1]);
                }
            }
        }
        assert(!freed && !test_io_active && dcbaa[2]==0x100000 && !disk->removed && disk->storage.block==&storage);
        for(unsigned i=0;i<PMM_FRAME_SIZE;i++)assert(((uint8_t *)old->ep0_ring)[i]==0x5a);
    }
    wifi_probe_enabled=wifi_firmware_enabled=test_io_gate_allowed=false;
    puts("xhci Wi-Fi root reattach: PASS exact slot retirement, fresh DMA, stale completion exclusion, USB2 reset bounce, transient speed, bounded reset failure, and storage isolation");
}
static unsigned sleep_callbacks;
static bool sleep_disk_read(struct block_device *dev,uint64_t offset,void *data,uint64_t size) {
    assert(!offset && size==512 && !dev->write && xhci.operational && pci_command==0x406);
    assert(sleep_port_at(&xhci.devices[0],0));
    if(sleep_reads++) {
        assert(sleep_reads==2 && halt_writes==2 && sleep_bells==0x32 && sleep_callbacks==1);
        if(sleep_fault==READ_FAIL)return false;
    } else assert(!halt_writes && !sleep_bells && !sleep_callbacks);
    memset(data,0x59,size);
    if(sleep_fault==READ_CHANGED && sleep_reads==2)((uint8_t *)data)[511]++;
    return true;
}
static void sleep_check(void) {
    assert(!xhci.operational && pci_command==0x402 && op_read32(XHCI_OP_USBCMD)==0);
    assert(op_read32(XHCI_OP_USBSTS)==XHCI_USBSTS_HCH);
    if(sleep_air) {
        assert(sleep_stops==6u+(air_input.deferred_lan!=NULL) && sleep_saves==1 && !sleep_restores);
        assert(sleep_topology(&xhci.devices[0],XHCI_SLEEP_AIR72,XHCI_PORTSC_U3));
    } else assert(sleep_stops==3 && sleep_port_at(&xhci.devices[0],XHCI_PORTSC_U3));
    sleep_callbacks++;
}
static void sleep_lost_port(void) {
    sleep_check();
    op_write32(port_offset(0),XHCI_PORTSC_CSC);
}
static void sleep_new_reset(void) {
    sleep_check();
    op_write32(port_offset(0),op_read32(port_offset(0))|XHCI_PORTSC_PRC);
}
static void sleep_reject_restore(void) { sleep_check();reject_bus_master=true; }
static void sleep_lost_context(void) { sleep_check();op_write32(XHCI_OP_DCBAAP,0); }
static void sleep_missing_completion(void) { sleep_check();sleep_drop_completion=true; }

static struct block_device *sleep_fixture(void) {
    stop_fixture();halt_after=0;start_status_model=sleep_model=workspace_only=true;
    xhci_poll_worker_started=hotplug_enabled=test_io_active=false;
    sleep_air=false;
    reader_fault=READER_STABLE;
    reader_disabled=reader_tick=reader_requests=disk_lost_tick=0;
    sleep_saves=sleep_restores=sleep_peer_bells=sleep_disk_resume=0;
    sleep_callbacks=sleep_ticks=sleep_stops=sleep_bells=sleep_reads=0;
    sleep_fault=SLEEP_OK;
    static uint64_t dcbaa[256];static struct xhci_erst_entry erst;
    static struct block_device parent;
    parent=(struct block_device){.used=true,.block_size=512,.read=sleep_disk_read,
        .private_data=&xhci.devices[0].storage};
    pci_command=0x406;
    reclaim_pci=(struct pci_device){.vendor_id=0x8086,.device_id=0x9cb1,.device=20};
    xhci.pci=&reclaim_pci;xhci.dcbaa=dcbaa;xhci.erst=&erst;
    xhci.dcbaa_phys=0x100004000ull;xhci.erst_phys=0x100005000ull;
    xhci.port_count=xhci.max_slots=1;
    xhci.configured_devices=xhci.addressed_devices=xhci.enable_slot_completions=1;
    xhci.devices[0]=(struct xhci_device){.present=true,.addressed=true,.configured=true,
        .slot_id=1,.port_id=1,.output_context=pool,.output_context_phys=0x6000,
        .ep0_ring=(void *)(pool+4096),.storage.block=&parent,.speed=4,
        .bulk_ep={{.ring=(void *)(pool+8192),.dci=4},{.ring=(void *)(pool+12288),.dci=5}}};
    dcbaa[1]=0x6000;
    program_rings();op_write32(port_offset(0),XHCI_PORTSC_CCS|XHCI_PORTSC_PED|XHCI_PORTSC_PP|(4u<<10));
    return &parent;
}

static struct block_device *sleep_air_fixture(void) {
    struct block_device *disk=sleep_fixture();
    sleep_air=true;
    pool_used=9;
    struct xhci_device *reader=&xhci.devices[3];
    reader->descriptor_buffer=pool+8*4096;
    memcpy(reader->descriptor_buffer,reader_config,sizeof(reader_config));
    memcpy(reader->workspace_descriptor,reader_device,sizeof(reader_device));
    reader->workspace_config_length=sizeof(reader_config);
    xhci.port_count=15;xhci.max_slots=32;xhci.hci_version=0x100;
    xhci.scratchpad_count=xhci.scratchpads_allocated=16;
    xhci.dcbaa[0]=xhci.scratchpad_array_phys=0x100007000ull;
    xhci.event_ring_phys=0x100008000ull;
    xhci.erst->ring_segment_base=xhci.event_ring_phys;
    xhci.erst->ring_segment_size=XHCI_EVENT_TRB_COUNT;
    xhci.command_ring_phys=0x100009000ull;
    xhci.addressed_devices=xhci.enable_slot_completions=4;
    xhci.protocol_count=2;
    xhci.protocols[0]=(struct xhci_protocol){.present=true,.revision=0x200,.first_port=1,.port_count=11};
    xhci.protocols[1]=(struct xhci_protocol){.present=true,.revision=0x300,.first_port=12,.port_count=4};
    for(unsigned i=0;i<15;i++)xhci.ports[i].protocol_index=i<11?1:2;
    xhci.devices[0].bulk_ep[0].packet=xhci.devices[0].bulk_ep[1].packet=1024;
    op_write32(port_offset(0),0);
    uint8_t ports[]={13,3,5,14};
    uint16_t vendors[]={0x13fe,0x0a5c,0x05ac,0x05ac},products[]={0x6700,0x4500,0x0291,0x8406};
    for(unsigned i=0;i<4;i++) {
        struct xhci_device *d=&xhci.devices[i];
        d->present=d->addressed=true;
        d->port_id=ports[i];d->speed=ports[i]>11?4:1;d->slot_id=i+1;
        d->vendor_id=vendors[i];d->product_id=products[i];
        d->output_context=pool+i*8192;d->ep0_ring=(void *)(d->output_context+4096);
        xhci.dcbaa[i+1]=d->output_context_phys=0x6000+8192*i;
        op_write32(port_offset(ports[i]-1),XHCI_PORTSC_CCS|XHCI_PORTSC_PED|XHCI_PORTSC_PP|(d->speed<<10));
    }
    program_rings();
    return disk;
}

static void sleep_lost_erdp(void) {
    sleep_check();
    rt_write64(XHCI_INTR0+XHCI_INTR_ERDP,0);
}
static struct block_device *sleep_high_speed_fixture(uint8_t port) {
    struct block_device *disk=sleep_air_fixture();
    struct xhci_device *d=&xhci.devices[0];
    op_write32(port_offset(d->port_id-1),0);
    d->port_id=port;
    d->speed=3;
    d->bulk_ep[0].packet=d->bulk_ep[1].packet=512;
    struct xhci_port_state *p=&xhci.ports[port-1];
    p->reset_attempts=1;
    p->reset_portsc=XHCI_PORTSC_PRC|0xe03;
    p->portsc=0xe03;
    op_write32(port_offset(port-1),p->portsc);
    return disk;
}

static void sleep_companion_switch(void) {
    sleep_check();
    op_write32(port_offset(1),XHCI_PORTSC_PP|XHCI_PORTSC_CSC);
    op_write32(port_offset(12),0x1203);
}

static void test_high_speed_disk(void) {
    for(unsigned port=1;port<=2;port++) {
        struct block_device *disk=sleep_high_speed_fixture(port);
        if(port==2)reader_fault=READER_REJOIN;
        assert(xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
        assert(sleep_disk_resume==1 && sleep_reads==2 && sleep_bells==0x32 && sleep_stops==6);
        assert(sleep_callbacks==1 && sleep_saves==1 && sleep_restores==1 && xhci.operational);
        assert(reader_disabled==(port==2) && !freed);
    }
    for(unsigned fault=0;fault<10;fault++) {
        struct block_device *disk=sleep_high_speed_fixture(fault==0?6:2);
        struct xhci_device *d=&xhci.devices[0];
        switch(fault) {
        case 1: xhci.ports[1].protocol_index=2;break;
        case 2: xhci.ports[1].reset_attempts=0;break;
        case 3: xhci.ports[1].reset_portsc&=~XHCI_PORTSC_PRC;break;
        case 4: d->bulk_ep[1].packet=1024;break;
        case 5: d->speed=1;op_write32(port_offset(1),0x603);break;
        case 6: op_write32(port_offset(1),0x1203);break;
        case 7: d->product_id++;break;
        case 8: op_write32(port_offset(12),0x1203);break;
        case 9: op_write32(port_offset(1),0xe03|XHCI_PORTSC_PRC);break;
        }
        assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
        assert(!sleep_reads && !sleep_stops && !halt_writes && !xhci.operational);
    }
    struct block_device *disk=sleep_high_speed_fixture(2);
    assert(!xhci_sleep_rehearse(disk,sleep_companion_switch,XHCI_SLEEP_AIR72));
    assert(sleep_reads==1 && !sleep_bells && !sleep_restores && !xhci.operational);
    sleep_high_speed_fixture(2);sleep_fault=NO_USB2_RESUME;
    assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
    assert(sleep_reads==1 && !sleep_bells && !sleep_disk_resume && sleep_restores==1);
    sleep_high_speed_fixture(2);sleep_fault=READ_CHANGED;
    assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
    assert(sleep_reads==2 && sleep_disk_resume==1 && !xhci.operational);
    sleep_high_speed_fixture(2);
    assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_LINK) && !sleep_reads);
    puts("xhci-media: PASS Air USB2 ports 1/2, timed resume, reader recovery, speed and companion changes refused");
}

static void test_rebuild_reader(void) {
    /* Real Air post-reset observations include both PRC and CSC, with
     * either 0 or 1 prior software reset. Never start one on this port. */
    const uint32_t links[]={0x2202e0,0x2002e0,0x202e0,0x1203,0x221203,0x2a0,0};
    for(unsigned speed=3;speed<=4;speed++) {
        if(speed==4)sleep_air_fixture();else sleep_high_speed_fixture(2);
        struct xhci_device *reader=&xhci.devices[3],*disk=&xhci.devices[0];
        uint32_t *port=(uint32_t *)(registers+xhci.op_base+port_offset(13));
        assert(!sleep_inactive_reader(reader));
        reader->slot_disabled=true;
        assert(sleep_inactive_reader(reader));
        reader->configured=true;
        assert(!sleep_inactive_reader(reader));
        reader->configured=false;
        reader->product_id++;
        assert(!sleep_inactive_reader(reader));
        reader->product_id--;
        reader->control_pending=true;
        assert(!sleep_inactive_reader(reader));
        reader->control_pending=false;
        reader->present=false;
        xhci.addressed_devices=xhci.enable_slot_completions=3;
        /* Exercise the whole port sweep, with other links temporarily
         * absent so the controller model needs no unrelated reset TDs. */
        uint32_t saved[15];
        for(unsigned i=0;i<15;i++) {
            saved[i]=op_read32(port_offset(i));
            *(uint32_t *)(registers+xhci.op_base+port_offset(i))=0;
        }
        forbid_reader_writes=true;
        for(unsigned i=0;i<sizeof links/sizeof *links;i++) {
            *port=links[i];
            reset_connected_ports_except(reader);
            assert(!xhci.ports[13].reset_attempts && *port==links[i]);
            assert(xhci.ports[13].initial_portsc==links[i]);
        }
        for(unsigned i=0;i<15;i++)if(i!=13)
            *(uint32_t *)(registers+xhci.op_base+port_offset(i))=xhci.ports[i].portsc=saved[i];
        for(unsigned i=0;i<sizeof links/sizeof *links;i++) {
            *port=links[i];
            assert(sleep_topology_except(disk,XHCI_SLEEP_AIR72,0,NULL,reader));
            assert(!sleep_topology(disk,XHCI_SLEEP_AIR72,0));
        }
        assert(xhci.operational);
        assert(!strcmp(sleep_rebuild_links(NULL,"address"),"reset-disk-record"));
        disk->configured=false;
        *port=0x201203;
        assert(!sleep_rebuild_links(disk,"address"));
        disk->configured=true;
        *port=0x12f1;
        reader_tick=sleep_ticks+45;
        assert(!sleep_rebuild_links(disk,"read") && !reader_tick);
        *port=0x201;
        reader_tick=sleep_ticks+90;
        assert(!sleep_rebuild_links(disk,"read") && !reader_tick);
        *port=0x201;
        assert(!strcmp(sleep_rebuild_links(disk,"read"),"reset-reader-timeout"));
        /* The host model advances nine ticks per eight-frame wait.
         * The reader can train past 250 waits, but cannot hold up the
         * disk forever or mask a media disconnect in the extension. */
        *port=0x12f1;
        reader_tick=sleep_ticks+9*996;
        assert(!sleep_rebuild_links(disk,"address") && !reader_tick);
        *port=0x1211;
        unsigned start=sleep_ticks;
        assert(!strcmp(sleep_rebuild_links(disk,"read"),"reset-reader-timeout"));
        assert(sleep_ticks-start==9*1000);
        *port=0x12f1;
        disk_lost_tick=sleep_ticks+9*275;
        reader_tick=sleep_ticks+9*290;
        assert(!strcmp(sleep_rebuild_links(disk,"address"),"reset-disk-link") && !disk_lost_tick && reader_tick);
        reader_tick=0;
        *(uint32_t *)(registers+xhci.op_base+port_offset(disk->port_id-1))=saved[disk->port_id-1];
        *port=0x801203;
        assert(!strcmp(sleep_rebuild_links(disk,"read"),"reset-reader-fault"));
        *port=0xe03;
        assert(!strcmp(sleep_rebuild_links(disk,"read"),"reset-reader-speed"));
        *port=0x12f1;
        disk_lost_tick=sleep_ticks+18;
        reader_tick=sleep_ticks+54;
        assert(!strcmp(sleep_rebuild_links(disk,"read"),"reset-disk-link") && !disk_lost_tick && reader_tick);
        reader_tick=0;
        *(uint32_t *)(registers+xhci.op_base+port_offset(disk->port_id-1))=saved[disk->port_id-1];
        const uint32_t bad[]={UINT32_MAX,0x12f1,0xe03,0x120b,0x101203,0x801203,0x1202,0x1003};
        for(unsigned i=0;i<sizeof bad/sizeof *bad;i++) {
            *port=bad[i];
            assert(!sleep_topology_except(disk,XHCI_SLEEP_AIR72,0,NULL,reader));
        }
        *port=0x1203;
        xhci.ports[13].reset_attempts=1;
        assert(!strcmp(sleep_rebuild_links(disk,"read"),"reset-reader-write"));
        assert(!sleep_topology_except(disk,XHCI_SLEEP_AIR72,0,NULL,reader));
        xhci.ports[13].reset_attempts=0;
        reader->present=true;
        assert(!sleep_topology_except(disk,XHCI_SLEEP_AIR72,0,NULL,reader));
        reader->present=false;
        xhci.devices[1].present=false;
        assert(!sleep_topology_except(disk,XHCI_SLEEP_AIR72,0,NULL,reader));
        assert(!reader_requests && !sleep_reads && !freed);
        forbid_reader_writes=false;
    }
    puts("xhci-links: PASS delayed reader, bounded training extension, timeout and disk loss at both disk speeds");
    puts("xhci-rebuild: PASS Air 0x2202e0, untouched reader, both disk speeds, missing peers and faults");
}

static void test_deferred_lan(void) {
    struct block_device *disk=sleep_air_fixture();
    struct xhci_device *d=&xhci.devices[4],*storage=&xhci.devices[0];
    uint8_t cfg[70]={9,2,70,0,1,1,0,0xa0,23,9,4,0,0,4,0xff,0xff,0,4};
    *d=(struct xhci_device){.present=true,.addressed=true,.port_id=12,.speed=4,.slot_id=5,
        .vendor_id=0x0b95,.product_id=0x1790,.device_bcd=0x0200,.configuration_count=3,
        .workspace_config_length=sizeof cfg,.descriptor_buffer=cfg,
        .output_context=pool+9*4096,.ep0_ring=(void *)(pool+10*4096)};
    xhci.dcbaa[5]=d->output_context_phys=0x10012000;
    xhci.addressed_devices=xhci.enable_slot_completions=5;
    uint32_t port=XHCI_PORTSC_CCS|XHCI_PORTSC_PED|XHCI_PORTSC_PP|(4u<<10);
    op_write32(port_offset(11),port);
    assert(sleep_idle(disk) && !sleep_topology(storage,XHCI_SLEEP_AIR72,0));
    assert(sleep_deferred_lan(d,storage));
    air_input.deferred_lan=d;
    assert(sleep_topology(storage,XHCI_SLEEP_AIR72,0));
    for(unsigned fault=0;fault<12;fault++) {
        switch(fault) {
        case 0: d->product_id++; break;
        case 1: d->configured=true; break;
        case 2: d->parent_slot_id=1; break;
        case 3: d->bulk_ep[0].ring=d->ep0_ring; break;
        case 4: d->control_pending=true; break;
        case 5: d->speed=3; break;
        case 6: cfg[14]=8; break;
        case 7: xhci.devices[3].present=false; break;
        case 8: d->workspace_config_length=9; break;
        case 9: op_write32(port_offset(11),port|XHCI_PORTSC_CSC); break;
        case 10: d->storage.block=disk; break;
        default: d->interrupt_ring=d->ep0_ring; break;
        }
        assert(!sleep_topology(storage,XHCI_SLEEP_AIR72,0));
        d->product_id=0x1790;d->configured=false;d->parent_slot_id=0;d->bulk_ep[0].ring=NULL;
        d->control_pending=false;d->speed=4;cfg[14]=0xff;xhci.devices[3].present=true;
        d->workspace_config_length=sizeof cfg;d->storage.block=NULL;d->interrupt_ring=NULL;
        op_write32(port_offset(11),port);
    }
    assert(xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
    assert(sleep_stops==7 && sleep_saves==1 && sleep_restores==1 && sleep_peer_bells==4 &&
           sleep_reads==2 && !d->configured && !d->network && !d->storage.block);
    air_input.deferred_lan=NULL;
    puts("xhci Air7,2: PASS deferred AX88179, five suspended links, seven stops, changed or active peer refusals");
}

static void test_controller_image(void) {
    test_deferred_lan();
    test_rebuild_reader();
    test_high_speed_disk();
    struct block_device *disk=sleep_air_fixture();
    assert(xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
    assert(sleep_saves==1 && sleep_restores==1 && sleep_peer_bells==3 && sleep_reads==2);
    assert(xhci.command_enqueue==1 && xhci.command_events==8 && xhci.operational && !freed);
    sleep_air_fixture();reader_fault=READER_REJOIN;
    assert(xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
    assert(reader_disabled==1 && reader_requests==4 && sleep_peer_bells==2 && sleep_reads==2);
    assert(xhci.devices[3].slot_disabled && xhci.devices[3].removed && !freed);
    assert(device_by_slot(4)==&xhci.devices[4] && !xhci.devices[4].configured &&
           !xhci.devices[4].storage.block && xhci.addressed_devices==5 && xhci.configured_devices==1);
    for(unsigned f=READER_GONE;f<=READER_OTHER;f++) {
        sleep_air_fixture();reader_fault=f;
        assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
        assert(!xhci.operational && !freed && sleep_reads==1 && !sleep_bells);
        assert(reader_disabled==(f!=READER_OTHER && f!=READER_RESET));
        assert(reader_requests==((f==READER_CHANGED || f==READER_CONFIG || f==READER_CSC || f==READER_DISK)?4u:0u));
    }
    puts("xhci-reader: PASS Air 0x202e0, fresh slot and descriptors, absent, changed and wrong-port refusal");
    for(unsigned f=SAVE_ERROR;f<=NO_USB2_RESUME;f++) {
        sleep_air_fixture();sleep_fault=f;
        assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72));
        assert(!xhci.operational && !freed && sleep_reads==1 && !sleep_bells && sleep_saves==1);
        assert(sleep_restores==(f>=RESTORE_ERROR) && sleep_callbacks==(f>=RESTORE_ERROR));
    }
    sleep_air_fixture();
    assert(!xhci_sleep_rehearse(disk,sleep_lost_erdp,XHCI_SLEEP_AIR72) && !sleep_restores);
    sleep_air_fixture();xhci.devices[3].product_id++;
    assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72) && !sleep_reads);
    sleep_air_fixture();xhci.scratchpads_allocated--;
    assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_AIR72) && !sleep_reads);
    sleep_air_fixture();
    assert(!xhci_sleep_rehearse(disk,sleep_check,XHCI_SLEEP_Q35) && !sleep_reads);
    sleep_air=sleep_model=workspace_only=false;
    puts("xhci-state: PASS six endpoint stops, USB2 timing, CSS/CRS errors and timeouts, ring restart and stale image refusal");
}

static void test_workspace_port(void) {
    /* Air7,2 port 13 was connected and enabled at U0 with both warm
     * reset completion flags latched. Replay that exact register. */
    const uint32_t air=0x281203,clean=0x1203;
    assert((air&~XHCI_PORTSC_RESET_CHANGES)==clean && !sleep_port_valid(air));
    for(unsigned mode=0;mode<10;mode++) {
        setup_port_model(0);
        workspace_only=mode!=1;
        port_model.connected=true;
        port_model.state=mode==2?clean:air;
        if(mode==3)port_model.state|=XHCI_PORTSC_PLC|(1u<<26);
        if(mode==4)port_model.state&=~XHCI_PORTSC_WRC;
        reset_connected_ports();
        assert(!port_model.resets && !port_model.reset_acks && xhci.ports_enabled==1);
        if(mode==5)port_model.after_ack=XHCI_PORTSC_PRC;
        if(mode==6)port_model.after_ack=XHCI_PORTSC_CSC;
        if(mode==7)port_model.state|=XHCI_PORTSC_PR;
        if(mode==8)port_model.state|=XHCI_PORTSC_CSC;
        if(mode==9)port_model.state&=~XHCI_PORTSC_WRC;
        assert(workspace_port_prepare(0)==(mode<5));
        bool ack=mode==0 || (mode>=3 && mode<=6);
        assert(port_model.reset_acks==(unsigned)ack && !port_model.resets);
        if(ack) {
            uint32_t v=port_model.reset_ack_value;
            assert((v&XHCI_PORTSC_CHANGE_MASK)==(mode==4?XHCI_PORTSC_PRC:XHCI_PORTSC_RESET_CHANGES));
            assert(!(v&(XHCI_PORTSC_PED|XHCI_PORTSC_PR|XHCI_PORTSC_LWS|(1u<<31))));
        }
        if(mode<5) {
            uint32_t expected=mode==1?air:mode==3?clean|XHCI_PORTSC_PLC|(1u<<26):clean;
            assert(port_model.state==expected && xhci.ports[0].portsc==expected);
        } else assert(!(xhci.ports[0].portsc&XHCI_PORTSC_PED));
    }
    workspace_only=false;
    for(unsigned i=0;i<3;i++) {
        setup_port_model(0);
        workspace_only=true;
        port_model.state=0xe03;
        port_model.connected=true;
        reset_connected_ports();
        assert(port_model.resets==1 && xhci.ports[0].portsc==0xe03);
        unsigned acks=port_model.reset_acks;
        if(i==1)port_model.state|=XHCI_PORTSC_PRC;
        if(i==2)port_model.state=0x1203;
        assert(workspace_port_prepare(0)==(i==0) && port_model.reset_acks==acks);
    }
    workspace_only=false;
    puts("xhci-workspace: PASS Air 0x281203, exact acknowledgements, failed readback and changes during discovery");
}

static uint32_t *air72_fixture(void) {
    reset_test();
    workspace_only=xhci.present=xhci.controller_owned=true;
    reclaim_pci=(struct pci_device){.vendor_id=0x8086,.device_id=0x9cb1,.device=20};
    xhci.pci=&reclaim_pci;
    resume_pci_id=0x9cb18086;
    resume_pci_bar[0]=0xc1600004; resume_pci_bar[1]=0;
    xhci.mmio_phys=0xc1600000;
    pci_command=2;
    memset(registers,0,sizeof(registers));
    xhci.hci_version=0x100;
    xhci.op_base=xhci.cap_length=0x80;
    xhci.port_count=15; xhci.max_slots=32;
    *(uint32_t *)registers=0x1000080;
    *(uint32_t *)(registers+4)=xhci.hcs_params1=0x0f000820;
    uint32_t *status=(void *)(registers+xhci.op_base+XHCI_OP_USBSTS);
    *status=XHCI_USBSTS_HCH;
    pci_command=6;
    xhci.operational=true;
    xhci.hcs_params2=*(uint32_t *)(registers+8)=0x84000054;
    xhci.hcc_params1=*(uint32_t *)(registers+16)=0x200077c1;
    xhci.db_off=*(uint32_t *)(registers+20)=0x3000;
    xhci.rt_base=xhci.rts_off=*(uint32_t *)(registers+24)=0x2000;
    xhci.page_size=*(uint32_t *)(registers+xhci.op_base+XHCI_OP_PAGESIZE)=1;
    *(uint32_t *)(registers+0x8000)=0x401|XHCI_LEGACY_OS_OWNED;
    air72_reset_attempted=false;
    assert(xhci_air72_baseline());
    registers[12]=1;
    assert(!xhci_air72_baseline());
    registers[12]=0;
    pci_command=2;
    assert(!xhci_air72_baseline());
    pci_command=6;
    registers[0x8004]=1;
    assert(!xhci_air72_baseline() && !air72_reset_armed);
    registers[0x8004]=0;
    assert(xhci_air72_baseline());
    pci_command=2;
    xhci.operational=false;
    return status;
}

static bool sleep_never_write(struct block_device *,uint64_t,const void *,uint64_t);
static bool sleep_never_flush(struct block_device *);

/* Start with the real parked HID pair. Use the Air operational offset
 * and model the reader PORTSC write-one-to-clear fields independently. */
static void test_air72_reader_prepare(struct xhci_device *drive) {
    struct block_device *parent=drive->storage.block;
    parent->write=sleep_never_write;
    parent->flush=sleep_never_flush;
    assert(xhci.op_base==0x100);
    memmove(registers+0x80,registers+xhci.op_base,0x500);
    xhci.op_base=xhci.cap_length=0x80;
    xhci.mmio_phys=0xc1600000;
    resume_pci_id=0x9cb18086;
    resume_pci_bar[0]=0xc1600004;
    resume_pci_bar[1]=0;
    air72_legacy_offset=0x8000;
    air72_legacy_id=0x401;
    *(uint32_t *)(registers+0x8000)=0x401|XHCI_LEGACY_OS_OWNED;
    *(uint32_t *)(registers+0x8004)=0;
    sleep_input.attempted=air72_reset_attempted=air72_reset_armed=true;
    sleep_input.disk=drive;
    air72_reset_clean=false;
    air_arena=xhci.dcbaa_phys;
    assert(air72_parked_pair(drive));
    uint32_t *port=(void *)(registers+0x550);
    air_reader_model=true;
    for (unsigned i=0;i<2;i++) {
        *port=i ? 0x220340 : 0x201343;
        air_reader_reads=air_reader_writes=0;
        assert(air72_prepare_reader(drive) && air_reader_writes==1);
        assert(*port==(i ? 0x340u : 0x1343u));
    }
    /* No other image, including a one-bit deviation, gets a write. */
    air_reader_writes=0;
    for (unsigned i=0;i<32;i++) {
        *port=0x201343u^(1u<<i);
        (void)air72_prepare_reader(drive);
        *port=0x220340u^(1u<<i);
        (void)air72_prepare_reader(drive);
    }
    *port=0x201203;
    assert(air72_prepare_reader(drive));
    *port=0x220340;
    air_had_lan=true;
    assert(air72_prepare_reader(drive));
    air_had_lan=false;
    xhci.dcbaa[4]=4096;
    assert(!air72_prepare_reader(drive));
    xhci.dcbaa[4]=0;
    xhci_poll_worker_started=true;
    assert(!air72_prepare_reader(drive));
    xhci_poll_worker_started=false;
    air_recovered=false;
    assert(!air72_prepare_reader(drive));
    air_recovered=true;
    pci_command=2;
    assert(!air72_prepare_reader(drive) && !air_reader_writes);
    pci_command=0x406;
    for (air_reader_fault=1;air_reader_fault<=5;air_reader_fault++) {
        *port=0x220340;
        air_reader_reads=air_reader_writes=0;
        assert(!air72_prepare_reader(drive));
        assert(air_reader_writes==(air_reader_fault!=1));
        pci_command=0x406;
    }
    air_reader_model=false;
    air_reader_fault=0;
    *port=0x201343;
    air_arena=0;
    memset(&sleep_input,0,sizeof sleep_input);
    parent->write=NULL;
    parent->flush=NULL;
    puts("xhci-air-reader: PASS Compliance images, CSC and PRC only, drift, ownership, slot and readback refusals");
}

static void test_sleep_active_input(void) {
    for(unsigned fault=0;fault<5;fault++) {
        struct block_device *disk=sleep_air_fixture();
        struct xhci_device *d=&xhci.devices[2];
        d->configured=d->hid_keyboard=d->interrupt_ready=d->interrupt_pending=true;
        d->trackpad.candidate=d->trackpad.ready=d->trackpad.pending=true;
        d->interrupt_dci=5;d->trackpad.dci=7;
        xhci.configured_devices=2;xhci.hid_keyboards=1;
        if(!fault) {
            sleep_input.disk=&xhci.devices[0];
            sleep_input.attempted=true;
            assert(!air_adopt_input(d));
            xhci.devices[1].present=xhci.devices[3].present=false;
            xhci.addressed_devices=xhci.enable_slot_completions=2;
            xhci.dcbaa[d->slot_id]=0;
            assert(!air_adopt_input(d));
            xhci.dcbaa[d->slot_id]=d->output_context_phys;
            xhci.devices[3].present=true;
            assert(!air_adopt_input(d));
            xhci.devices[3].present=false;
            assert(air_adopt_input(d) && !air_adopt_input(d));
            memset(&sleep_input,0,sizeof sleep_input);
        } else air_input.device=d;
        sleep_hid_stops=0;
        xhci_poll_worker_started=true;
        assert(!retire_poll_worker() && !sleep_idle(disk));
        air_input.retire=true;
        assert(!air_input_stop(d) && !sleep_hid_stops);
        assert(retire_poll_worker() && !xhci_poll_worker_started && !xhci.worker_retired);
        xhci.poll_users=1;
        assert(!air_input_stop(d) && !sleep_hid_stops);
        xhci.poll_users=0;
        if(fault==1)sleep_fault=STOP_SLOT;
        if(fault==2)sleep_fault=STOP_STATE;
        if(fault==3)d->trackpad.errors=1;
        if(fault==4)sleep_fault=STOP_KEYBOARD;
        if(fault) {
            assert(!air_input_stop(d) && !air_input.parked && !sleep_idle(disk));
            assert(sleep_hid_stops==(fault==3?0u:fault==4?2u:1u));
        } else {
            assert(air_input_stop(d) && sleep_hid_stops==2 && !air_input_stop(d));
            assert(!d->interrupt_errors && !d->trackpad.errors && sleep_idle(disk));
            struct xhci_device *drive=&xhci.devices[0];
            assert(air_recovered && !sleep_topology(drive,XHCI_SLEEP_AIR72,0));
            xhci.dcbaa[2]=xhci.dcbaa[4]=0;
            op_write32(port_offset(2),0x206e1);
            op_write32(port_offset(13),0x201343);
            assert(sleep_topology(drive,XHCI_SLEEP_AIR72,0));
            test_air72_reader_prepare(drive);
            op_write32(port_offset(11),0x201203);
            assert(!sleep_topology(drive,XHCI_SLEEP_AIR72,0));
            air_had_lan=true;
            assert(sleep_topology(drive,XHCI_SLEEP_AIR72,0));
            op_write32(port_offset(14),0x1203);
            assert(!sleep_topology(drive,XHCI_SLEEP_AIR72,0));
            air_recovered=air_had_lan=false;
            d->trackpad.pending=true;
            assert(!sleep_idle(disk));
            d->trackpad.pending=false;
            d->product_id++;
            assert(!sleep_idle(disk));
            d->product_id--;
            context_write32(d->output_context,5,0,1);
            assert(!sleep_idle(disk));
        }
        memset(&air_input,0,sizeof air_input);
        workspace_only=sleep_air=sleep_model=false;
    }
    puts("xhci-sleep: PASS Air HID retirement, late transfers, stopped contexts and failure isolation");
}

static void test_sleep_input_identity(void) {
    sleep_air_fixture();
    struct xhci_device *input=&xhci.devices[2];
    uint8_t config[9]={9,2,9,0,1,1,0,0x80,20};
    input->workspace_descriptor[0]=18;
    input->descriptor_buffer=config;
    input->workspace_config_length=sizeof config;
    assert(sleep_capture_input() && sleep_input_identity(input,sizeof config,true));
    for(unsigned i=0;i<sizeof config;i++) {
        config[i]^=1;
        assert(!sleep_input_identity(input,sizeof config,true));
        config[i]^=1;
    }
    for(unsigned i=0;i<18;i++) {
        input->workspace_descriptor[i]^=1;
        assert(!sleep_input_identity(input,sizeof config,true));
        input->workspace_descriptor[i]^=1;
    }
    input->port_id=3;
    assert(!sleep_capture_input() && !sleep_input_identity(input,sizeof config,true));
    input->port_id=5;
    input->parent_slot_id=1;
    assert(!sleep_capture_input() && !sleep_input_identity(input,sizeof config,true));
    input->parent_slot_id=0;
    input->slot_disabled=true;
    assert(!sleep_input_identity(input,sizeof config,true));
    input->slot_disabled=false;
    input->product_id++;
    assert(!sleep_capture_input() && !sleep_input_identity(input,sizeof config,true));
    memset(&sleep_input,0,sizeof sleep_input);
    workspace_only=sleep_air=sleep_model=false;
    puts("xhci-resume-input: PASS Air port, device, configuration, topology and disabled slot checks");
}

static void test_sleep_disk_private(void) {
    for(unsigned f=0;f<4;f++) {
        setup_port_model(0);
        workspace_only=true;
        port_model.connected=true;
        port_model.state=0x281203;
        if(f==1)port_model.frozen=true;
        if(f==2)port_model.after_ack=XHCI_PORTSC_CSC;
        if(f==3)port_model.state=0xe03;
        assert(!sleep_select_disk_port(0,4) && !sleep_select_disk_port(2,4));
        assert(sleep_select_disk_port(1,4)==!f);
    }
    struct block_device *parent=sleep_air_fixture();
    struct xhci_device *old=&xhci.devices[0],*fresh=&xhci.devices[4];
    uint8_t config[9]={9,2,9},sector[512]={1};
    struct sleep_serial serial={{4,3,65,0}};
    old->descriptor_buffer=config;
    old->workspace_config_length=sizeof config;
    assert(sleep_capture_disk(old,&serial,sector) && !sleep_capture_disk(old,&serial,sector));
    config[2]=sector[0]=serial.data[2]=0;
    assert(sleep_source.config[2]==9 && sleep_source.sector[0]==1 && sleep_source.serial.data[2]==65);
    xhci.operational=false;
    sleep_source.ops=(struct xhci_sleep_ops){inspect_stub,inspect_stub};
    sleep_source.port=12;
    assert(sleep_recover_disk(&sleep_source,(uintptr_t)pool,NULL)==XHCI_AIR_LINK);
    assert(!old->slot_disabled && parent->private_data==&old->storage);
    sleep_source.old=NULL;
    sleep_private=fresh;
    sleep_pool=(uintptr_t)pool+10*4096;
    sleep_used=0;
    uint64_t physical;
    void *virt;
    for(unsigned i=0;i<7;i++) {
        assert(alloc_frame_zero(&physical,&virt) && physical==sleep_pool+i*4096 &&
            virt==(void *)(uintptr_t)physical && !*(uint8_t *)virt);
    }
    assert(!alloc_frame_zero(&physical,&virt));
    fresh->slot_id=1;
    fresh->bulk_dci=5;
    fresh->bulk_trb=0x100000010ull;
    fresh->bulk_pending=true;
    struct xhci_trb event={16,1,1u<<24,(32u<<10)|(5u<<16)|(1u<<24)|1};
    for(unsigned i=0;i<5;i++) {
        struct xhci_trb bad=event;
        if(i==0)bad.parameter_low+=16;
        if(i==1)bad.parameter_high=0;
        if(i==2)bad.control|=4;
        if(i==3)bad.control^=1u<<16;
        if(i==4)bad.control^=1u<<24;
        assert(!sleep_bulk_event(fresh,&bad) && fresh->bulk_pending);
    }
    assert(sleep_bulk_event(fresh,&event) && fresh->bulk_done && !fresh->bulk_pending);
    assert(!sleep_bulk_event(fresh,&event));
    sleep_private=NULL;
    sleep_pool=sleep_used=0;
    workspace_only=sleep_air=sleep_model=false;
    puts("xhci-private-read: PASS port, identity copy, bounded arena, exact completion and stale event refusal");
}

static void test_air72_command(void) {
    for (unsigned f=0;f<=17;f++) {
        air72_fixture();
        air_arena=air_bells=air_checks=0;
        air72_reset_clean=false;
        xhci.db_base=0x3000;
        pci_command=6;
        xhci.operational=true;
        if (f==14) fail_after=20;
        struct xhci_sleep_ops ops={inspect_stub,inspect_stub};
        assert(!xhci_air72_reserve((struct xhci_sleep_ops){.inspect=inspect_stub}));
        assert(!xhci_air72_reserve((struct xhci_sleep_ops){.record=inspect_stub}));
        assert(xhci_air72_reserve(ops)==(f!=14));
        assert(!xhci_air72_reserve(ops));
        pci_command=2;
        xhci.operational=false;
        assert(xhci_air72_command(xhci.pci,air_test_translation)==XHCI_AIR_BIND);
        air_reset_active=true;
        air_reset_fault=air_reset_count=air_reset_delay=0;
        assert(xhci_air72_reset(xhci.pci,false,NULL)==XHCI_AIR_RESET_OK);
        air_reset_active=false;
        air_command_active=true;
        air_command_fault=f;
        if (f==2) reject_bus_master=true;
        if (f==15) registers[xhci.op_base+XHCI_OP_DCBAAP]=64;
        if (f==16) xhci.command_pending=true;
        if (f==17) xhci.stopping=true;
        enum xhci_air72_command_result result=xhci_air72_command(xhci.pci,air_test_translation);
        assert(result==(!f?XHCI_AIR_LINK:f<=3 || f>=14?XHCI_AIR_BIND:f==4?XHCI_AIR_RUN:
                        f<=10?XHCI_AIR_COMPLETION:XHCI_AIR_STOP));
        assert(!xhci.operational && !freed && pci_command==(f==13?6:2));
        assert(xhci_air72_command(xhci.pci,air_test_translation)==XHCI_AIR_BIND);
        assert(air_bells==(!f || (f>=5 && f<=13)));
        air_command_active=false;
    }
    workspace_only=false;
    air_arena=0;
    puts("xhci-air-command: PASS fresh rings, exact completion, port events, faults, halt and DMA withdrawal");
}

static void test_air72_reset_wait(void) {
    static const struct {
        bool retained;
        unsigned fault, change_at, polls;
        enum xhci_air72_reset_result result;
    } cases[]={
        {false,22,100,100,XHCI_AIR_RESET_OK},
        {false,22,101,100,XHCI_AIR_TIMEOUT},
        {true,22,101,101,XHCI_AIR_RESET_OK},
        {true,22,1000,1000,XHCI_AIR_RESET_OK},
        {true,22,1001,1000,XHCI_AIR_TIMEOUT},
        {true,23,1,1,XHCI_AIR_POLL_DELAY},
        {true,23,1000,1000,XHCI_AIR_POLL_DELAY},
        {true,24,1,1,XHCI_AIR_CMD_ABSENT},
        {true,24,1000,1000,XHCI_AIR_CMD_ABSENT},
        {true,25,101,101,XHCI_AIR_CMD_CHANGED},
        {true,25,1000,1000,XHCI_AIR_CMD_CHANGED},
        {true,26,101,101,XHCI_AIR_POST_RESET},
        {true,27,999,999,XHCI_AIR_STALE},
    };
    for (unsigned n=0;n<sizeof cases/sizeof *cases;n++) {
        air72_fixture();
        air72_reset_clean=false;
        air_reset_fault=cases[n].fault;
        air_reset_change_at=cases[n].change_at;
        air_reset_count=air_reset_delay=air_reset_polls=0;
        air_reset_active=true;
        struct xhci_air72_reset_report report={.waits=UINT32_MAX};
        assert(xhci_air72_reset(xhci.pci,cases[n].retained,&report)==cases[n].result);
        assert(air72_reset_clean==(cases[n].result==XHCI_AIR_RESET_OK));
        assert(report.waits==(air72_reset_clean ? cases[n].polls : UINT32_MAX));
        assert(report.stable && report.reader==0x201343);
        assert(xhci_air72_reset(xhci.pci,true,NULL)==XHCI_AIR_RESET_REFUSED);
        assert(air_reset_count==1 && air_reset_delay==1 && air_reset_polls==cases[n].polls);
        air_reset_active=false;
    }
    air_reset_change_at=0;
    puts("xhci-air-wait: PASS first and retained limits, late completion, delay faults, command drift, DMA and stale state");
}

static void test_air72_reset_sample(void) {
    for (unsigned n=0;n<44;n++) {
        air72_fixture();
        air_reset_active=true;
        air_reset_count=air_reset_delay=air_reset_fault=air_sample_reads=0;
        air_sample_fault=n<32 ? 0 : n-31;
        air_sample_power=n&31;
        struct xhci_air72_reset_report report={.waits=UINT32_MAX};
        bool rollback=n==43;
        enum xhci_air72_reset_result result=xhci_air72_reset(xhci.pci,false,rollback ? NULL : &report);
        if (rollback) {
            assert(!air_sample_reads && result==XHCI_AIR_RESET_OK && air_reset_count==1);
        } else if (air_sample_fault==11) {
            assert(air_sample_reads==5 && result==XHCI_AIR_SMI && !air_reset_count);
        } else {
            assert(result==XHCI_AIR_RESET_OK && air_reset_count==1 && !report.waits);
            assert(air_sample_reads==10 && report.stable==!air_sample_fault);
            if (!air_sample_fault) assert(report.power==n && report.reader==0x201343);
        }
        air_reset_active=false;
    }
    air_sample_reads=air_sample_power=air_sample_fault=0;
    puts("xhci-air-sample: PASS all 32 power images, unstable samples, ownership loss and rollback exclusion");
}

static void test_air72_reset(void) {
    static const enum xhci_air72_reset_result expected[]={
        XHCI_AIR_RESET_OK, XHCI_AIR_RESET_OK, XHCI_AIR_LEGACY, XHCI_AIR_BIOS, XHCI_AIR_SMI,
        XHCI_AIR_TIMEOUT, XHCI_AIR_QUIET_DELAY, XHCI_AIR_POST_RESET, XHCI_AIR_POST_RESET,
        XHCI_AIR_STALE, XHCI_AIR_STALE, XHCI_AIR_STALE, XHCI_AIR_STALE, XHCI_AIR_STALE,
        XHCI_AIR_STALE, XHCI_AIR_STALE, XHCI_AIR_RESET_REFUSED, XHCI_AIR_RESET_REFUSED,
        XHCI_AIR_LEGACY, XHCI_AIR_SMI, XHCI_AIR_RESET_OK, XHCI_AIR_POST_RESET
    };
    for (unsigned f=0;f<sizeof expected/sizeof *expected;f++) {
        air72_fixture();
        uint32_t *legacy=(void *)(registers+0x8000);
        uint8_t *op=registers+xhci.op_base,*intr=registers+xhci.rt_base+XHCI_INTR0;
        switch(f) {
        case 1: case 3: *legacy=0x401|XHCI_LEGACY_BIOS_OWNED; legacy[1]=3; break;
        case 2: *legacy^=0x200; break;
        case 4: legacy[1]=3; break;
        case 8: *(uint32_t *)(op+XHCI_OP_PAGESIZE)=UINT32_MAX; break;
        case 9: op[XHCI_OP_CONFIG]=1; break;
        case 10: op[XHCI_OP_CRCR+4]=1; break;
        case 11: op[XHCI_OP_DCBAAP]=64; break;
        case 12: intr[XHCI_INTR_IMAN]=2; break;
        case 13: intr[XHCI_INTR_ERSTSZ]=1; break;
        case 14: intr[XHCI_INTR_ERSTBA+4]=1; break;
        case 15: intr[XHCI_INTR_ERDP]=16; break;
        case 16: pci_command=6; break;
        case 17: op[XHCI_OP_USBCMD]=1; break;
        case 18: *legacy=0xff02; break;
        case 19: legacy[1]=UINT32_MAX; break;
        }
        air_reset_fault=f;
        air_reset_active=true;
        air_reset_count=air_os_requests=air_smi_writes=air_reset_delay=0;
        struct xhci_air72_reset_report report={.waits=UINT32_MAX};
        assert(xhci_air72_reset(xhci.pci,false,&report)==expected[f]);
        assert(report.waits==(expected[f]==XHCI_AIR_RESET_OK ? (unsigned)(f==20) : UINT32_MAX));
        assert(xhci_air72_reset(xhci.pci,false,NULL)==XHCI_AIR_RESET_REFUSED);
        assert(air_os_requests==(f==1 || f==3));
        assert(air_smi_writes==(f==1 || f==4));
        assert(air_reset_count==(f<=1 || (f>=5 && f<=15) || f>=20));
        assert(air_reset_delay==air_reset_count);
        air_reset_active=false;
    }
    test_air72_reset_wait();
    test_air72_reset_sample();
    workspace_only=false;
    puts("xhci-air-reset: PASS handoff, bounded waits, SMI, halted reset, DMA fence and stale bindings");
}

static void test_sleep_decode(void) {
    for(unsigned fault=0;fault<12;fault++) {
        reset_test();
        xhci.rt_base=0x2000;
        reclaim_pci=(struct pci_device){.vendor_id=0x1b36,.device_id=0xd,.device=2,.bar={0xf0000004,1}};
        xhci.pci=&reclaim_pci;
        resume_pci_id=0xd1b36;
        memcpy(resume_pci_bar,reclaim_pci.bar,sizeof(resume_pci_bar));
        xhci.mmio_phys=bar_mmio_base(&reclaim_pci);
        pci_command=0;
        memset(registers,0,sizeof(registers));
        xhci.hci_version=0x100;
        xhci.cap_length=0x40;
        xhci.op_base=0x40;
        *(uint32_t *)registers=0x1000040;
        *(uint32_t *)(registers+0x14)=xhci.db_off;
        *(uint32_t *)(registers+0x18)=xhci.rts_off;
        *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBSTS)=XHCI_USBSTS_HCH;
        switch(fault) {
        case 1: resume_pci_id++;break;
        case 2: resume_pci_bar[1]++;break;
        case 3: resume_pci_bar[0]^=0x10000;break;
        case 4: pci_command=4;break;
        case 5: reject_bus_master=true;break;
        case 6: registers[4]++;break;
        case 7: registers[xhci.op_base+XHCI_OP_USBSTS]=0;break;
        case 8: registers[xhci.op_base+XHCI_OP_DCBAAP+4]=1;break;
        case 9: registers[xhci.rt_base+XHCI_INTR0+XHCI_INTR_ERSTBA]=64;break;
        case 10: registers[xhci.op_base+XHCI_OP_USBCMD]=1;break;
        case 11: registers[0x18]=32;break;
        }
        assert(sleep_q35_decode(0x402)==!fault);
        assert(pci_command==(fault==4?4:(fault && fault<=5?0:0x402)));
        reject_bus_master=false;
    }
    puts("xhci-wake: PASS fenced PCI restore, BAR, capability, halt and stale DMA table refusals");
    static const enum xhci_air72_result expected[]={
        XHCI_AIR_MATCH, XHCI_AIR_OWNER, XHCI_AIR_OWNER, XHCI_AIR_OWNER, XHCI_AIR_OWNER,
        XHCI_AIR_HEADER, XHCI_AIR_CHANGED, XHCI_AIR_STATUS, XHCI_AIR_ABSENT, XHCI_AIR_COMMAND,
        XHCI_AIR_STATUS, XHCI_AIR_LATENCY, XHCI_AIR_CHANGED, XHCI_AIR_CHANGED, XHCI_AIR_ABSENT,
        XHCI_AIR_HEADER, XHCI_AIR_NOT_READY, XHCI_AIR_MATCH, XHCI_AIR_MATCH, XHCI_AIR_STATUS,
        XHCI_AIR_STATUS, XHCI_AIR_ABSENT, XHCI_AIR_CHANGED, XHCI_AIR_OWNER, XHCI_AIR_ABSENT
    };
    for (unsigned fault=0;fault<sizeof expected/sizeof *expected;fault++) {
        uint32_t *status=air72_fixture();
        switch(fault) {
        case 1: resume_pci_id++; break;
        case 2: resume_pci_bar[0]^=0x10000; break;
        case 3: pci_command=6; break;
        case 4: workspace_only=false; break;
        case 5: registers[4]++; break;
        case 6: registers[0x18]^=32; break;
        case 7: *status=0; break;
        case 8: *status=UINT32_MAX; break;
        case 9: registers[xhci.op_base]=1; break;
        case 10: *status|=4; break;
        case 11: registers[12]=1; break;
        case 12: registers[8]=1; break;
        case 13: registers[16]^=4; break;
        case 14: *(uint32_t *)registers=UINT32_MAX; break;
        case 15: registers[0]=0x40; break;
        case 16: *status|=XHCI_USBSTS_CNR; break;
        case 21: *(uint32_t *)(registers+12)=UINT32_MAX; break;
        case 22: registers[20]=4; break;
        case 23: xhci.operational=true; break;
        case 24: *(uint32_t *)registers=0; break;
        }
        air_wake_headers=air_wake_features=air_wake_status=0;
        air_wake_fault=fault;
        air_wake_active=true;
        assert(xhci_air72_wake(xhci.pci)==expected[fault]);
        air_wake_active=false;
        assert(pci_command==(fault==3?6:2));
        if (expected[fault]==XHCI_AIR_OWNER) assert(!air_wake_headers);
        if (fault==5 || fault==14 || fault==15 || fault==24) assert(!air_wake_status);
        if (fault==16 || fault==8) assert(air_wake_status==11 && !air_wake_features);
        if (fault==18) assert(air_wake_headers==6 && air_wake_status==3);
        if (fault==17) assert(air_wake_status==6);
    }
    workspace_only=false;
    puts("xhci-air-wake: PASS baseline, delayed decode, CNR, register drift, torn reads, DMA fence and halt");
}

static void test_sleep_identity(void) {
    struct sleep_serial a={{4,3,'A',0}},b=a;
    assert(sleep_serial_equal(&a,&b));
    b.data[3]=1;
    assert(!sleep_serial_equal(&a,&b));
    a.data[0]=3;
    assert(!sleep_serial_equal(&a,&a));
    uint8_t cfg[9]={9,2,9},copy[9]={9,2,9};
    static struct xhci_device old,fresh;
    old.workspace_config_length=9;
    old.port_id=2;
    old.speed=3;
    old.descriptor_buffer=cfg;
    fresh=old;
    fresh.descriptor_buffer=copy;
    assert(sleep_same_device(&old,&fresh));
    copy[8]=1;
    assert(!sleep_same_device(&old,&fresh));
    copy[8]=0;
    fresh.workspace_descriptor[17]=1;
    assert(!sleep_same_device(&old,&fresh));
    fresh.workspace_descriptor[17]=0;
    fresh.port_id=13;
    assert(!sleep_same_device(&old,&fresh));
    puts("xhci-reset: PASS serial, configuration, descriptor and original port binding");
}

static bool sleep_never_write(struct block_device *disk,uint64_t off,const void *data,uint64_t n) {
    (void)disk;(void)off;(void)data;(void)n;assert(false);return false;
}
static bool sleep_never_flush(struct block_device *disk) {
    (void)disk;assert(false);return false;
}
static void test_sleep_rehearsal(void) {
    test_sleep_decode();
    test_air72_reset();
    test_air72_command();
    test_sleep_input_identity();
    test_sleep_active_input();
    test_sleep_disk_private();
    test_sleep_identity();
    test_workspace_port();
    test_controller_image();
    struct block_device *parent=sleep_fixture(),other={0};
    struct xhci_device *d=&xhci.devices[0];
    assert(sleep_idle(parent) && !sleep_idle_check(parent,NULL,parent));
    parent->write=sleep_never_write;
    assert(!sleep_idle(parent) && !sleep_idle_check(parent,NULL,parent));
    parent->flush=sleep_never_flush;
    assert(!sleep_idle(parent) && sleep_idle_check(parent,NULL,parent));
    assert(!sleep_idle_check(parent,NULL,&other) && !sleep_idle_check(parent,d,parent));
    parent->private_data=NULL;
    assert(!sleep_idle_check(parent,NULL,parent));
    parent->private_data=&d->storage;
    d->storage.busy=true;
    assert(!sleep_idle_check(parent,NULL,parent));
    d->storage.busy=false;
    parent->write=NULL;parent->flush=NULL;
    assert(!xhci_sleep_rehearse(&other,sleep_check,XHCI_SLEEP_LINK) && !xhci.operational);
    bool *busy[]={&parent->offline,&xhci_poll_worker_started,&hotplug_enabled,&test_io_active,&xhci.command_pending,
        &d->storage.busy,&d->control_pending,&d->interrupt_pending,&d->bulk_pending,&d->trackpad.pending,
        &d->ep0_quarantined,&d->hub_status_pending};
    for(unsigned i=0;i<sizeof(busy)/sizeof(*busy);i++) {
        sleep_fixture();
        *busy[i]=true;
        assert(!xhci_sleep_rehearse(parent,sleep_check,XHCI_SLEEP_LINK) && !xhci.operational &&
               !halt_writes && !sleep_callbacks && !xhci.command_enqueue);
        *busy[i]=false;
    }
    sleep_fixture();workspace_only=false;
    assert(!xhci_sleep_rehearse(parent,sleep_check,XHCI_SLEEP_LINK) && !halt_writes && !sleep_callbacks &&
           !xhci.command_enqueue && pci_command==0x406);
    workspace_only=true;
    assert(xhci_sleep_rehearse(parent,sleep_check,XHCI_SLEEP_LINK) && sleep_callbacks==1 && xhci.operational);
    assert(pci_command==0x406 && xhci.command_events==5 && halt_writes==2 && !freed && sleep_reads==2);
    sleep_fixture();
    op_write32(port_offset(0),0x281203);
    assert(!xhci_sleep_rehearse(parent,sleep_check,XHCI_SLEEP_LINK) && !sleep_reads && !sleep_stops);
    assert(op_read32(port_offset(0))==0x281203 && device_removed(d) && d->storage.failed);
    sleep_fixture();d->speed=3;
    assert(!xhci_sleep_rehearse(parent,sleep_check,XHCI_SLEEP_LINK) && !sleep_stops && !sleep_reads);
    for(unsigned fault=STOP_SLOT;fault<=READ_CHANGED;fault++) {
        sleep_fixture();sleep_fault=fault;
        assert(!xhci_sleep_rehearse(parent,sleep_check,XHCI_SLEEP_LINK) && !xhci.operational && !freed);
        assert(pci_command==0x406 && sleep_callbacks==(fault>=REJECT_U0));
        assert(sleep_reads==(fault>=READ_FAIL?2:1));
        if(fault<=REJECT_U3)assert(!halt_writes);
        if(fault<READ_FAIL)assert(!sleep_bells);
    }
    sleep_fixture();reject_halt=true;
    assert(!xhci_sleep_rehearse(parent,sleep_check,XHCI_SLEEP_LINK) && pci_command==0x406 && !sleep_callbacks);
    sleep_fixture();reject_bus_master=true;
    assert(!xhci_sleep_rehearse(parent,sleep_check,XHCI_SLEEP_LINK) && !sleep_callbacks && !xhci.operational);
    void (*faults[])(void)={sleep_lost_port,sleep_lost_context,sleep_reject_restore,sleep_new_reset};
    for(unsigned i=0;i<sizeof(faults)/sizeof(*faults);i++) {
        sleep_fixture();
        assert(!xhci_sleep_rehearse(parent,faults[i],XHCI_SLEEP_LINK) && pci_command==0x402 && sleep_callbacks==1);
        assert(!xhci.operational && !freed && halt_writes==1);
    }
    sleep_fixture();
    assert(!xhci_sleep_rehearse(parent,sleep_missing_completion,XHCI_SLEEP_LINK) && sleep_callbacks==1 && !xhci.operational);
    assert(xhci.command_failed && xhci.command_pending && !freed && halt_writes==2);
    workspace_only=sleep_model=sleep_drop_completion=false;
    reclaim_pci=(struct pci_device){0};
    puts("xhci-sleep: PASS idle, Stop Endpoint, U3, halt, PCI, U0, PLC, missing completion and sector comparison");
}

static void test_start_reset_boundaries(void) {
    test_sleep_rehearsal();
    stop_fixture();halt_after=0;start_status_model=true;
    static uint64_t dcbaa[256];static struct xhci_erst_entry erst;
    xhci.dcbaa=dcbaa;xhci.erst=&erst;
    /* Already-clear HCH plus a rejected Run write used to falsely pass. */
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBCMD)=0;
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBSTS)=0;
    reject_halt=true;assert(!start_controller());reject_halt=false;
    assert(start_controller());
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBSTS)=UINT32_MAX;
    assert(!wait_status_set(XHCI_USBSTS_HCH,true,1) && !start_controller());
    *(uint32_t *)(registers+xhci.op_base+XHCI_OP_USBSTS)=XHCI_USBSTS_CNR;
    assert(!start_controller());
    unsigned writes=halt_writes;assert(!reset_controller() && halt_writes==writes);
    xhci.stopping=true;assert(!start_controller() && !reset_controller() && halt_writes==writes);
    xhci.stopping=false;xhci.reclaimed=true;assert(!start_controller());
    puts("xhci-start: PASS Run readback, CNR/inaccessible refusal and no reset/restart over retained DMA");
}
static void test_backing_reclaim(void) {
    stop_fixture();xhci.pci=&reclaim_pci;
    /* Real allocator paths, including multi-page scratchpad metadata. */
    xhci.hcs_params2=(16u<<21)|(1u<<27); /* 513 scratchpads, two metadata pages. */
    assert(allocate_runtime_structures());
    struct xhci_device *d=&xhci.devices[0];
    *d=(struct xhci_device){.present=true,.slot_id=1};assert(allocate_device_runtime(d));
    d->retired_ep0_ring_phys=pmm_alloc_frame_tagged(PMM_FRAME_DMA);assert(d->retired_ep0_ring_phys);
    d->retired_interrupt_ring_phys=pmm_alloc_frame_tagged(PMM_FRAME_DMA);assert(d->retired_interrupt_ring_phys);
    void *memory;assert(alloc_frame_zero(&d->interrupt_ring_phys,&memory));d->interrupt_ring=memory;
    assert(alloc_frame_zero(&d->interrupt_buffer_phys,&memory));d->interrupt_buffer=memory;
    assert(alloc_frame_zero(&d->bulk_buffer_phys,&memory));d->bulk_buffer=memory;
    for(unsigned ep=0;ep<2;ep++) {assert(alloc_frame_zero(&d->bulk_ep[ep].ring_phys,&memory));d->bulk_ep[ep].ring=memory;}
    assert(alloc_frame_zero(&d->trackpad.ring_phys,&memory));d->trackpad.ring=memory;
    assert(alloc_frame_zero(&d->trackpad.buffer_phys,&memory));d->trackpad.buffer=memory;
    static struct xhci_network network;memset(&network,0,sizeof(network));d->network=&network;
    for(unsigned ep=0;ep<3;ep++) {
        assert(alloc_frame_zero(&network.ep[ep].hw.ring_phys,&memory));network.ep[ep].hw.ring=memory;
        assert(alloc_frame_zero(&network.ep[ep].buffer_phys,&memory));network.ep[ep].buffer=memory;
    }
    uint64_t expected=pool_used;reclaim_check=true;xhci_poll_worker_started=true;
    d->firmware.attempted=true;assert(!xhci_reclaim() && !freed);
    assert(!strcmp(xhci.stage,"reclaim-wait-wifi-diagnostic"));
    d->firmware.attempted=false; /* Host model only;production never drops this lease. */
    assert(!xhci_reclaim() && !freed); /* Worker has not acknowledged retirement. */
    assert_restart_refused(true);
    assert(xhci_io_service_ready(NULL) && retire_poll_worker());
    xhci.poll_users=1;assert(!xhci_reclaim() && !freed);xhci.poll_users=0;
    xhci.diagnostic_users=1;assert(!xhci_reclaim() && !freed);xhci.diagnostic_users=0;
    storage_retire_ready=false;assert(!xhci_reclaim() && !freed);storage_retire_ready=true;
    reject_bus_master=true;assert(!xhci_reclaim() && !freed);reject_bus_master=false;
    for(unsigned i=0;i<128 && !xhci.reclaimed;i++) {
        uint64_t before=freed;bool done=xhci_reclaim();
        assert(freed-before<=16 && done==xhci.reclaimed);
        assert_restart_refused(true);
    }
    assert(xhci.reclaimed && freed==expected && xhci.reclaimed_frames==expected);
    assert_restart_refused(true);
    assert(!d->input_context && !d->output_context && !d->descriptor_buffer && !d->ep0_ring);
    assert(!d->interrupt_buffer && !d->bulk_buffer && !d->trackpad.buffer && !network.ep[0].buffer);
    assert(!xhci.dcbaa && !xhci.event_ring && !xhci.command_ring && !xhci.erst);
    struct srv_device_info info;assert(xhci_device_snapshot(0,&info)>0 && (info.flags&SRV_DEVICE_FAILED));
    uint64_t before=freed;assert(xhci_reclaim() && xhci_stop() && freed==before);
    poll_hid_events_once();assert(freed==before); /* Freed-ring poison must not be read. */
    reclaim_check=false;
    puts("xhci-reclaim: PASS worker/poll/diagnostic/storage/PCI gates, bounded exact-once DMA free and tombstones");
}
static void test_retired_event_drain(void) {
    reset_test();
    static struct xhci_trb events[XHCI_EVENT_TRB_COUNT];memset(events,0,sizeof(events));
    xhci.event_ring=events;xhci.event_cycle=true;xhci.rt_base=0x2000;
    xhci.devices[0]=(struct xhci_device){.present=true,.slot_id=1,.hid_keyboard=true,
        .interrupt_failed=true,.interrupt_trb=0xa000,.interrupt_dci=3};
    events[0]=(struct xhci_trb){.parameter_low=0xa000,.status=1u<<24,
        .control=1|(32u<<10)|(1u<<24)|(3u<<16)};
    unsigned before=injected;
    xhci_pro121_poll_audit(true);
    flood_dequeues=0;event_flood=true;
    poll_hid_events_once();
    assert(flood_dequeues==XHCI_EVENT_TRB_COUNT && !xhci.event_dequeue && !xhci.event_cycle);
    poll_hid_events_once();event_flood=false;
    assert(flood_dequeues==2*XHCI_EVENT_TRB_COUNT && xhci.event_cycle);
    assert(poll_audit.passes==2 && poll_audit.events==2*XHCI_EVENT_TRB_COUNT &&
           poll_audit.events==poll_audit.transfers && !poll_audit.empty);
    xhci_pro121_poll_audit(false);assert(!poll_audit.active);
    assert(xhci.transfer_events==2*XHCI_EVENT_TRB_COUNT && injected==before && !freed);
    assert(!xhci.devices[0].interrupt_enqueue && !xhci.devices[0].interrupt_pending);
    puts("xhci-event-retire: PASS bounded continuous stale-event drain across event-ring cycles");
}
static void test_interrupt_retirement(void) {
    for(unsigned residue=0;residue<2;residue++) {
        reset_test();
        static struct xhci_trb ring[XHCI_TRB_COUNT],events[XHCI_EVENT_TRB_COUNT];
        static uint8_t report[64];
        memset(ring,0,sizeof(ring));memset(events,0,sizeof(events));
        xhci.event_ring=events;xhci.event_cycle=true;xhci.db_base=0x1000;xhci.rt_base=0x2000;
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.slot_id=1,.hid_keyboard=true,
            .interrupt_ready=true,.interrupt_pending=true,.interrupt_dci=3,.interrupt_trb=0xa000,
            .interrupt_max_packet=8,.interrupt_ring=ring,.interrupt_ring_phys=(uint64_t)ring,
            .interrupt_buffer=report,.interrupt_cycle=true};
        d->keyboard_state.repeat_usage=4;
        struct xhci_trb error={.parameter_low=0xa000,.status=residue?((1u<<24)|9):(6u<<24),
            .control=(32u<<10)|(1u<<24)|(3u<<16)};
        dispatch_transfer_event(&error);
        assert(!d->interrupt_ready && !d->keyboard_state.repeat_usage);
        unsigned before=injected;
        poll_hid_events_once();
        error.status=1u<<24;report[2]=4;dispatch_transfer_event(&error);
        assert(d->interrupt_errors==1 && !d->interrupt_enqueue && !d->interrupt_pending && injected==before && !freed);
    }
    puts("xhci-interrupt-retire: PASS fatal completion/residue do not rearm or deliver late reports");
}
static void test_network_retirement(void) {
    for(unsigned callback=0;callback<3;callback++) {
        reset_test();test_time=0;test_time_step=0;
        static struct xhci_trb events[XHCI_EVENT_TRB_COUNT];memset(events,0,sizeof(events));
        xhci.event_ring=events;xhci.event_cycle=true;xhci.db_base=0x1000;xhci.rt_base=0x2000;
        xhci.port_count=1;xhci.op_base=0x100;
        *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS)=XHCI_PORTSC_CCS|XHCI_PORTSC_CSC;
        struct xhci_network n={.ready=true,.link={.known=true,.up=true}};
        struct xhci_device d={.present=true,.slot_id=1,.port_id=1,.network=&n};
        for(unsigned i=0;i<3;i++)n.ep[i].pending=true;
        uint8_t frame[64]={0};
        if(callback==0)assert(!network_send(&d,frame,sizeof(frame)));
        else if(callback==1)network_service(&d);
        else assert(!network_poll(&d,1,false));
        assert(n.failed && !n.ready && !n.count && !freed);
        for(unsigned i=0;i<3;i++)assert(n.ep[i].pending && !n.ep[i].hw.enqueue);
    }
    test_time_step=1000;
    puts("xhci-network-retire: PASS provider callbacks observe replacement before admitting work");
}
static unsigned retirement_reads;
static bool retirement_read(struct block_device *d,uint64_t offset,void *data,uint64_t length) {
    (void)d;(void)offset;retirement_reads++;memset(data,0x5a,length);return true;
}
static void test_storage_retirement(void) {
    reset_test();block_init();retirement_reads=0;
    struct block_device *disk=block_register("usb-retirement",512,16,retirement_read,NULL,NULL);
    assert(disk);
    struct block_device alias={.used=true,.backing=disk,.block_size=512,.block_count=16,.read=retirement_read};
    struct block_device *healthy=block_register("healthy",512,16,retirement_read,NULL,NULL);
    assert(healthy);
    uint64_t claim=block_claim_mount(disk);assert(claim);
    uint8_t data[512];
    assert(block_read(&alias,0,data,sizeof(data)) && retirement_reads==1);
    assert(block_read(healthy,0,data,sizeof(data)) && retirement_reads==2);
    assert(block_read(disk,0,data,sizeof(data)) && retirement_reads==3);
    assert(block_read(disk,0,data,sizeof(data)) && retirement_reads==3); /* Cached. */
    struct xhci_device *d=&xhci.devices[0];
    *d=(struct xhci_device){.present=true,.slot_id=1,.port_id=1};
    d->storage.block=disk;xhci.port_count=1;xhci.op_base=0x100;
    assert(device_removed(d) && d->storage.failed);
    memset(data,0xcc,sizeof(data));
    assert(!block_read(disk,0,data,sizeof(data)) && !block_device_online(disk));
    for(unsigned i=0;i<sizeof(data);i++)assert(data[i]==0xcc);
    assert(!block_read(&alias,0,data,sizeof(data)) && !block_device_online(&alias));
    assert(block_read(healthy,0,data,sizeof(data)) && retirement_reads==3);
    assert(block_claim_release(claim) && !block_claim_release(claim));
    assert(disk->used && d->storage.block==disk && !freed);
    puts("xhci-storage-retire: PASS cached provider refuses reads after root removal, identity retained");
}
static void test_device_record_lifetime(void) {
    reset_test();
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=allocate_device_record();
        assert(d==&xhci.devices[i]);
        /* A failed address/configure may still own this slot and DMA. */
        *d=(struct xhci_device){.present=true,.slot_id=(uint8_t)(i+1),
            .input_context_phys=0x10000+i*PMM_FRAME_SIZE};
    }
    assert(!xhci.addressed_devices && !allocate_device_record() && xhci.device_record_full==1);
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++)assert(xhci.devices[i].slot_id==i+1 &&
        xhci.devices[i].input_context_phys==0x10000+i*PMM_FRAME_SIZE);
    puts("xhci-record: PASS failed enumeration retains identities through table exhaustion");
}
static void test_removal_lifetime(void) {
    for(unsigned changed=0;changed<3;changed++) {
        reset_test();
        static struct xhci_trb ring[XHCI_TRB_COUNT],events[XHCI_EVENT_TRB_COUNT];
        static uint8_t report[64];
        memset(ring,0,sizeof(ring));memset(events,0,sizeof(events));
        xhci.port_count=1;xhci.op_base=0x100;xhci.rt_base=0x2000;xhci.db_base=0x1000;
        xhci.event_ring=events;xhci.event_cycle=true;
        struct xhci_device *d=&xhci.devices[0];
        *d=(struct xhci_device){.present=true,.configured=true,.slot_id=1,.port_id=1,
            .hid_keyboard=true,.interrupt_ready=true,.interrupt_pending=true,
            .interrupt_trb=0xa000,.interrupt_dci=3,.interrupt_max_packet=8,
            .interrupt_ring=ring,.interrupt_ring_phys=(uint64_t)ring,.interrupt_cycle=true,
            .interrupt_buffer=report};
        if(changed==1) *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS)=XHCI_PORTSC_CCS|XHCI_PORTSC_CSC;
        if(changed==2)d->parent_slot_id=2; /* Child behind a removed root hub. */
        d->keyboard_state.repeat_usage=4;
        d->trackpad.ready=d->trackpad.pending=true;
        d->trackpad.pointer.buttons=1;trackpad_pointer_enabled=true;
        unsigned canceled=pointer_canceled;
        unsigned before=injected;
        poll_hid_events_once(); /* Root CCS is clear: removal before any rearm. */
        assert(!d->interrupt_ready && !d->keyboard_state.repeat_usage && !d->bulk_failed);
        assert(!d->trackpad.ready && d->trackpad.pending && pointer_canceled==canceled+1);
        assert(d->interrupt_pending && !d->interrupt_enqueue && !freed);
        *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS)=XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
        report[2]=4;
        struct xhci_trb late={.parameter_low=0xa000,.status=1u<<24,
            .control=(32u<<10)|(1u<<24)|(3u<<16)};
        dispatch_transfer_event(&late);poll_hid_events_once();
        assert(!d->interrupt_ready && !d->interrupt_enqueue && injected==before && !freed);
        /* Reconnection cannot allocate another slot or overwrite this identity. */
        xhci.ports[0].portsc=XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
        uint64_t allocations=pool_used;
        assert(!enumerate_port(0) && pool_used==allocations && d->slot_id==1);
    }
    trackpad_pointer_enabled=false;
    puts("xhci-removal: PASS no rearm, late reports, missed disconnect/change, root-hub loss and reconnect refusal");
}
static void test_control_failure(void) {
    reset_test();
    static struct xhci_trb ring[XHCI_TRB_COUNT],events[XHCI_EVENT_TRB_COUNT],saved[XHCI_TRB_COUNT];
    memset(ring,0,sizeof(ring));memset(events,0,sizeof(events));
    xhci.event_ring=events;xhci.event_cycle=true;xhci.rt_base=0x2000;xhci.db_base=0x1000;
    for(unsigned error=0;error<2;error++) {
        memset(ring,0,sizeof(ring));memset(events,0,sizeof(events));
        xhci.event_dequeue=0;xhci.event_cycle=true;
        struct xhci_device d={.slot_id=1,.ep0_ring=ring,.ep0_ring_phys=(uint64_t)ring,.ep0_cycle=true};
        uint64_t pointer=(uint64_t)ring+32;
        if(error)events[0]=(struct xhci_trb){.parameter_low=(uint32_t)pointer,
            .parameter_high=(uint32_t)(pointer>>32),.status=6u<<24,.control=1|(32u<<10)|(1u<<24)|(1u<<16)};
        struct usb_setup_packet setup={.request=USB_REQ_GET_STATUS,.length=4};
        assert(!control_transfer(&d,&setup,0x10000,4,true));
        uint64_t enqueue=d.ep0_enqueue;memcpy(saved,ring,sizeof(saved));
        for(unsigned i=0;i<XHCI_TRB_COUNT;i++) {
            assert(!control_transfer(&d,&setup,0x10000,4,true));
            assert(d.ep0_enqueue==enqueue && !memcmp(saved,ring,sizeof(saved)));
        }
        assert(d.ep0_enqueue==enqueue && !memcmp(saved,ring,sizeof(saved)) && !freed);
    }
    puts("xhci-control: PASS timeout and failed EP0 cannot reuse ring without endpoint recovery");
}
static unsigned init_discoveries;
uint64_t pci_device_count(void) { init_discoveries++;return 0; }
const struct pci_device *pci_device_at(uint64_t i) { (void)i;return NULL; }
static void assert_restart_refused(bool terminal) {
    static struct xhci_state saved;saved=xhci;
    unsigned discoveries=init_discoveries,writes=halt_writes;
    uint64_t allocated=pool_used,released=freed,providers=network_count;
    bool worker=xhci_poll_worker_started,probe=xhci_input_probe_active;
    xhci_init();
    if(terminal)assert(!start_controller() && !reset_controller());
    assert(!memcmp(&saved,&xhci,sizeof(saved)) && discoveries==init_discoveries && halt_writes==writes &&
        pool_used==allocated && freed==released && network_count==providers &&
        xhci_poll_worker_started==worker && xhci_input_probe_active==probe);
}
static void test_failed_init_restart(void) {
    reset_test();xhci.present=true;xhci.stage="firmware-handoff-failed";
    assert_restart_refused(false);
    xhci.controller_owned=true;xhci.stage="partial-runtime-allocation";
    void *frame=NULL;assert(alloc_frame_zero(&xhci.command_ring_phys,&frame));xhci.command_ring=frame;
    assert_restart_refused(false);
    puts("xhci-restart: PASS failed handoff/partial allocation preserve one-attempt identity and backing");
}
static void test_repeated_init(void) {
    xhci_init();assert(init_discoveries==1);
    xhci.present=xhci.operational=true;xhci.command_ring_phys=0xa000;
    xhci.command_enqueue=7;xhci.event_dequeue=9;
    xhci.devices[0].present=true;xhci.devices[0].bulk_failed=true;
    xhci_poll_worker_started=true;
    static struct xhci_state saved;saved=xhci;
    uint64_t allocations=pool_used,releases=freed;
    xhci_init();
    assert(init_discoveries==1 && !memcmp(&saved,&xhci,sizeof(saved)));
    assert(pool_used==allocations && freed==releases && xhci_poll_worker_started);
    xhci_poll_worker_started=false; /* Restore only the host model. */
    puts("xhci-init: PASS repeated entry preserves modeled controller/DMA/quarantine/worker state");
}
#include "test_xhci_uvc.inc"
int main(int argc, char **argv) {
    if(argc==3 && !strcmp(argv[1],"--air61-delivery")) {
        test_trackpad(argv[2],false,false,0x0291);
        test_trackpad(argv[2],true,false,0x0291);
        test_trackpad(argv[2],true,true,0x0291);
        puts("Air6,1 trackpad dispatch: PASS");
        return 0;
    }
    if(argc==3 && !strcmp(argv[1],"--rtl8822bu-firmware")){test_rtl8822bu_firmware(argv[2],NULL,false);return 0;}
    if(argc==4 && !strcmp(argv[1],"--rtl8822bu-phy")){test_rtl8822bu_firmware(argv[2],argv[3],false);return 0;}
    if(argc==4 && !strcmp(argv[1],"--rtl8822bu-passive")){test_rtl8822bu_firmware(argv[2],argv[3],true);return 0;}
    if(argc==2 && !strcmp(argv[1],"--rtl8822bu-identity")){test_rtl8822bu_probe();return 0;}
    if(argc==2 && !strcmp(argv[1],"--rtl8188cu-identity")){test_rtl8188cu_probe();return 0;}
    if(argc==3 && !strcmp(argv[1],"--rtl8188cu-firmware")){test_rtl8188cu_firmware(argv[2]);return 0;}
    if(argc==4 && !strcmp(argv[1],"--rtl8188cu-passive")){test_rtl8188cu_passive(argv[2],argv[3]);return 0;}
    if(argc==2 && !strcmp(argv[1],"--pro121-trackpad")){test_pro121_trackpad();return 0;}
    if(argc==2 && !strcmp(argv[1],"--uvc-adapter")){test_uvc_adapter();return 0;}
#ifdef SRVROS_UVC_CAPTURE_HOST_TEST
    if(argc==4 && !strcmp(argv[1],"--uvc-capture")){test_uvc_capture(argv[2],argv[3]);return 0;}
#endif
    if(argc==2 && !strcmp(argv[1],"--wifi-root-reattach")){test_wifi_root_reattach();return 0;}
    if(argc==2 && !strcmp(argv[1],"--integration-lifecycle")){
        test_repeated_init();test_failed_init_restart();test_terminal_stop();test_slot_retirement();test_wifi_root_reattach();
        test_hub_route_depth();test_nested_tt();test_shared_tt_cleanup();test_hid_cancellation();
        test_short_hid_recovery();test_class_recovery_refusal();test_interrupt_recovery();test_ep0_recovery();
        test_usb_tree();test_hub_changes();test_wifi_hub_path();test_start_reset_boundaries();test_backing_reclaim();test_retired_event_drain();
        test_network_retirement();test_interrupt_retirement();test_storage_retirement();test_device_record_lifetime();
        test_command_identity();test_removal_lifetime();test_control_failure();test_strict_control();test_strict_no_data();test_wifi_recovery();test_pa5_refusal();return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--wifi-air-warm")){
        test_wifi_firmware_control_guards();
        test_wifi_mac_route();test_wifi_mac_policy();
        test_wifi_ant_init();test_wifi_rf_bank5();test_wifi_home_channel();
        return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--wifi-trim5-refusal")){test_pa5_refusal();return 0;}
    if(argc==3 && !strcmp(argv[1],"--wifi-scan-batch-group")){batch_test_enabled=batch_test_group=true;batch_case=(unsigned)strtoul(argv[2],0,10);assert(batch_case<6);receive_test_only=scan_test_only=true;test_wifi_window();return 0;}
    if(argc==4 && (!strcmp(argv[1],"--wifi-scan-batch-case") || !strcmp(argv[1],"--wifi-scan-batch-trace"))){batch_trace=!strcmp(argv[1],"--wifi-scan-batch-trace");batch_test_enabled=true;batch_case=(unsigned)strtoul(argv[2],0,10);batch_fault_visit=(unsigned)strtoul(argv[3],0,10);assert(batch_case<=35 && batch_fault_visit<3);receive_test_only=scan_test_only=true;test_wifi_window();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-agc-timing")){test_wifi_agc_scan_timing();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-scan-retry-cases")){receive_test_only=true;scan_test_only=true;scan_retry_test=scan_retry_case_test=true;test_wifi_window();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-scan-retry-layout")){receive_test_only=true;scan_test_only=true;scan_retry_test=scan_retry_layout_test=true;test_wifi_window();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-scan-retry")){receive_test_only=true;scan_test_only=true;scan_retry_test=true;test_wifi_window();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-scan-early")){receive_test_only=true;scan_test_only=true;scan_early_timing=true;test_wifi_window();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-scan")){receive_test_only=true;scan_test_only=true;test_wifi_window();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-channel-receive")){receive_test_only=true;test_wifi_window();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-window")){test_wifi_window();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-passive")){test_wifi_passive();return 0;}
#ifdef SRVROS_XHCI_CAL5_MCU_TEST
    if(argc==2 && !strcmp(argv[1],"--wifi-survey5")){test_wifi_survey5();return 0;}
    if(argc==3 && !strcmp(argv[1],"--trace-survey5")){batch_trace=true;survey5_whole_native((unsigned)strtoul(argv[2],NULL,0),0);return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-prime5")){test_wifi_prime5();return 0;}
    if(argc==2 && !strcmp(argv[1],"--trace-prime5")){batch_trace=true;prime5_whole_native(0,50);return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-early5")){test_wifi_early5();return 0;}
    if(argc==3 && !strcmp(argv[1],"--trace-early5")){batch_trace=true;trace_wifi_early5((unsigned)strtoul(argv[2],NULL,0));return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-cal5-mcu")){test_wifi_cal5_mcu();return 0;}
    if(argc==2 && !strcmp(argv[1],"--trace-cal5-mcu")){batch_trace=true;test_wifi_cal5_mcu();return 0;}
    if(argc==4 && !strcmp(argv[1],"--trace-cal5-mcu")){batch_trace=true;trace_wifi_cal5_mcu((unsigned)strtoul(argv[2],NULL,0),(unsigned)strtoul(argv[3],NULL,0));return 0;}
#endif
    if(argc==2 && !strcmp(argv[1],"--wifi-poweron")){test_wifi_poweron();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-cal-probe")){test_wifi_cal_probe();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-mac-cycle")){test_wifi_mac_cycle();return 0;}
    if(argc==2 && !strcmp(argv[1],"--wifi-rx-lifecycle")){test_wifi_rx_lifecycle();return 0;}
    assert(argc == 4);
    test_wifi_radio_binding();
    test_wifi_mcu_queue_order();
    test_wifi_mcu_write_probe();
    test_wifi_mcu_pair_probe();
    test_wifi_mcu_timing_probe();
    test_wifi_timing_reads();
    test_wifi_timing_exchange_refusal();
    test_wifi_mac_binding();
    test_wifi_mac_reads();
    test_wifi_format_binding();
    test_wifi_format_reads();
    test_wifi_bbp_setup_binding();
    test_wifi_bbp_setup_reads();
    test_wifi_bbp_front_binding();
    test_wifi_bbp_front_reads();
    test_wifi_bbp_agc_binding();
    test_wifi_bbp_agc_reads();
    test_wifi_bbp_batch_binding();
    test_wifi_bbp_batch_reads();
    test_wifi_compact_binding();
    test_wifi_compact_reads();
    test_wifi_txbe_observe();
    test_wifi_mac_ampdu();
    test_wifi_mac_fce();
    test_wifi_mac_buffer();
    test_wifi_mac_vht();
    test_wifi_mac_beacon();
    test_wifi_mac_txsw();
    test_wifi_mac_contention();
    test_wifi_mac_protect();
    test_wifi_mac_policy();
    test_wifi_mac_route();
    test_wifi_full_table();
    test_wifi_bbp_after_mac();
    test_wifi_bbp_switch();
    test_wifi_dcoc();
    test_wifi_mac_board();
    test_wifi_ant_snapshot();
    test_wifi_rf_probe();
    test_wifi_rf_central();
    test_wifi_rf_six();
    test_wifi_rf_csr();
    test_wifi_rf_write();
    test_wifi_rf_state();
    test_wifi_rf_table();
    test_wifi_rf_bank5();
    test_wifi_rf_bank6();
    test_wifi_rf_vga();
    test_wifi_home_channel();
    test_wifi_rf_g20();
    test_wifi_rf_trim();
    test_wifi_rf_cal();
    test_wifi_rf_wait();
    test_wifi_vco_ready();
    test_wifi_rf_wait_delays();
    test_wifi_vco_ready_delays();
    test_wifi_path();
    test_wifi_channel_state();
    test_wifi_channel_observe();
    test_wifi_usb_cycle();
    test_wifi_bw_observe();
    test_wifi_bbp20();
    test_wifi_channel_probe();
    test_wifi_band2g();
    test_wifi_synth1();
    test_wifi_post();
    test_wifi_gain();
    test_wifi_channel_bbp();
    test_wifi_post_vco();
    test_wifi_post_vco_delays();
    test_wifi_agc_state();
    test_wifi_agc_scan_timing();
    test_wifi_cal_probe();
    test_wifi_poweron();
    test_wifi_passive();
    test_wifi_window();
    test_wifi_mac_cycle();
    test_wifi_rx_lifecycle();
    test_wifi_vco_ready_inventory_ownership();
    test_wifi_trim_fields();
    test_wifi_ant_init();
    test_wifi_mac_private();
    test_wifi_efuse_map();
    test_wifi_mac_fixed();
    test_wifi_mac_tail();
    test_wifi_wcid();
    test_wifi_skey();
    test_wifi_clock();
    test_wifi_txbe_direct();
    test_wifi_txbe_access_reads();
    test_wifi_txbe_access_binding();
    test_wifi_txbe_first_reads();
    test_wifi_txbe_first_binding();
    test_wifi_bbp_reads();
    test_wifi_mcu_transport();
    test_wifi_recovery();
    test_firmware_immediate_data();
    test_control_publication();
    test_wifi_firmware_stop();
    test_wifi_firmware_control_guards();
    test_wifi_firmware_configuration();
    test_repeated_init();
    test_wifi_firmware_transport();
    test_control_worker_completion();
    test_strict_control();
    test_pa5_refusal();
    test_strict_no_data();
    test_wifi_write_guard();
    test_wifi_probe();
    test_failed_init_restart();
    test_terminal_stop();
    test_slot_retirement();
    test_wifi_root_reattach();
    test_hub_route_depth();
    test_nested_tt();
    test_shared_tt_cleanup();
    test_hid_cancellation();
    test_short_hid_recovery();
    test_class_recovery_refusal();
    test_interrupt_recovery();
    test_ep0_recovery();
    test_usb_tree();test_hub_changes();
    test_wifi_hub_path();
    test_start_reset_boundaries();
    test_backing_reclaim();
    test_retired_event_drain();
    test_network_retirement();
    test_interrupt_retirement();
    test_storage_retirement();
    test_device_record_lifetime();
    test_command_identity();
    test_removal_lifetime();
    test_control_failure();
    test_ep0_packet();
    test_network_transport();
    test_device_inventory();
    test_storage();
    test_service_gap_edges();
    test_service_ring_results();
    test_storage_wait();
    test_root_ports();
    test_address_recovery();
    test_scratchpads();
    test_handoff();
    test_keyboard_context(argv[1], 1, 5, 64);
    test_keyboard_context(argv[2], 0, 7, 10);
    test_pro_trackpad(argv[2]);
    test_pro121_trackpad();
    test_trackpad(argv[1],false,false,0x0291);
    test_keyboard_context(argv[3],1,5,64);
    test_trackpad(argv[3],false,false,0x0290);
    test_trackpad(argv[3],true,false,0x0290);
    test_trackpad(argv[3],true,true,0x0290);
    test_trackpad(argv[1],true,false,0x0291);
    test_trackpad(argv[1],true,true,0x0291);
    puts("xhci-host-test: PASS (delayed root ports, reset handshake/timeouts, scratchpads, ownership, Apple HID, BOT descriptors/contexts, HID/bulk demultiplexing, quarantine, short packets)");
    return 0;
}
