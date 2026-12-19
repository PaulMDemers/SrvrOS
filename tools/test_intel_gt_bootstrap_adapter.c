#include "intel_air_scanout_fixture.inc"
/* Actual original native owner with independent PCI/MMIO/alias/cache models. */
#include <stdint.h>
#include <stdbool.h>
#include <srvros/x86_cache.h>
#include <srvros/vmm.h>
#include <srvros/intel_gt_access.h>
#include <srvros/intel_gt_boot.h>
static void intel_display_test_bootstrap_boundary(void);
static bool intel_display_test_bootstrap_cache(struct x86_cache_snapshot *);
static bool intel_display_test_bootstrap_alias(unsigned,uint64_t,struct vmm_alias_observation *,struct vmm_range_observation *);
static uint32_t intel_display_test_bootstrap_config(unsigned);
static uint32_t intel_display_test_bootstrap_legacy_config(unsigned);
static bool intel_display_test_bootstrap_command(unsigned);
static bool intel_display_test_bootstrap_read(uint32_t,uint32_t *);
static enum intel_gt_write intel_display_test_bootstrap_write(uint32_t,uint32_t);
static bool intel_display_test_bootstrap_expected(void);
static bool intel_display_test_bootstrap_display(unsigned,unsigned,uint32_t *);
static bool intel_display_test_bootstrap_clock(uint64_t *);
static void intel_display_test_bootstrap_final_boundary(void);
static void intel_display_test_bootstrap_receipt_boundary(void);
static void intel_display_test_bootstrap_cost_boundary(unsigned);
static void intel_display_test_bootstrap_maintain_boundary(unsigned);
#ifdef SRVROS_INTEL_GT_FLUSH
static uint32_t intel_display_test_idle_load(unsigned);
static void intel_display_test_idle_store(unsigned,uint32_t);
static uint32_t intel_display_test_park_read(unsigned);
static void intel_display_test_park_store(unsigned,uint32_t);
static bool intel_display_test_park_rc1e_trial(void);
static bool intel_display_test_park_cold_trial(void);
static bool intel_display_test_park_vcs1_trial(void);
static bool intel_display_test_park_edge_trial(void);
static bool intel_display_test_park_wake_step(uint32_t);
static void intel_display_test_park_cold_read(unsigned,uint32_t *,uint32_t *);
static enum intel_gt_park_mode intel_display_test_park_mode(void);
static bool intel_display_test_park_upper_translation(uint64_t *);
static bool intel_display_test_park_upper_map(uint64_t);
static bool intel_display_test_park_upper_alias(struct vmm_alias_observation *);
static bool intel_display_test_park_upper_unmap(uint64_t *);
static void intel_display_test_park_upper_read(unsigned,uint32_t *,uint32_t *,uint32_t *,uint32_t *);
static bool intel_display_test_park_drain_translation(uint64_t *);
static bool intel_display_test_park_drain_map(uint64_t);
static bool intel_display_test_park_drain_unmap(uint64_t *);
static bool intel_display_test_park_drain_read(uint32_t,uint32_t *);
static enum intel_gt_write intel_display_test_park_drain_write(uint32_t,uint32_t);
static uint32_t intel_display_test_park_drain_core(void);
static void intel_display_test_park_census(unsigned);
static bool test_park_census_drift;
static unsigned model_engine_ro;
static void intel_display_test_cold_sample(unsigned, uint32_t *, uint32_t *, uint32_t *, uint32_t *, uint32_t *);
static uint32_t intel_display_test_bcs_stop_read(uint32_t);
static void intel_display_test_bcs_stop_write(uint32_t);
static uint32_t intel_display_test_peer_stop_read(unsigned,uint32_t);
static void intel_display_test_peer_stop_write(unsigned,uint32_t);
static void intel_display_test_slot_writer_sample(uint32_t *,uint32_t *);
static bool intel_display_test_pipe_writer_trial(void);
static uint32_t intel_display_test_pipe_writer_read(uint32_t);
static bool intel_display_test_pipe_writer_blocks_map(uint64_t);
static bool intel_display_test_context_wp(void);
static bool intel_display_test_context_protect(unsigned,bool);
static void intel_display_test_backing_access(void);
static void intel_display_test_bootstrap_smi_cpuid(uint32_t,uint32_t *,uint32_t *,uint32_t *,uint32_t *);
static uint32_t intel_display_test_bootstrap_smi_count(unsigned);
#endif
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
static void intel_display_test_memory_boundary(void);
static bool intel_display_test_memory_translate(unsigned,uint64_t *);
static bool intel_display_test_memory_alias(unsigned,struct vmm_alias_observation *);
static bool intel_display_test_memory_resource(unsigned *);
static bool intel_display_test_memory_read(unsigned,uint32_t,uint32_t *);
static enum intel_gt_write intel_display_test_memory_write(unsigned,uint32_t,uint32_t);
static bool intel_display_test_memory_map(unsigned,uint64_t);
static bool intel_display_test_memory_unmap(unsigned,uint64_t *);
#endif
#ifdef SRVROS_INTEL_GT_ARENA
static uint64_t intel_display_test_command_alloc(void);
static bool intel_display_test_command_backing(uint64_t,uint32_t);
static bool intel_display_test_command_free(uint64_t);
static bool intel_display_test_command_map(uint64_t,uint64_t,uint64_t);
static bool intel_display_test_command_unmap(uint64_t,uint64_t,uint64_t *);
static bool intel_display_test_command_cache(struct x86_cache_snapshot *);
static bool intel_display_test_command_alias(uint64_t,uint64_t,uint64_t,struct vmm_alias_observation *);
static volatile uint64_t *intel_display_test_command_pointer(void);
static void intel_display_test_command_preserved(void);
#ifdef SRVROS_INTEL_BCS_CONTEXT
static unsigned model_engine_ro;
struct vmm_alias_span;
static bool intel_display_test_context_aliases(const struct vmm_alias_span *,unsigned);
static bool intel_display_test_context_protect(unsigned,bool);
static bool intel_display_test_context_widi_absent(uint64_t);
static bool intel_display_test_context_wp(void);
static uint32_t intel_display_test_context_traffic(unsigned);
static void intel_display_test_context_boundary(void);
static bool intel_display_test_context_pte(uint32_t,uint32_t *);
#endif

static uint64_t intel_display_test_command_clock(void);
static void intel_display_test_command_guard(void);
static void intel_display_test_command_return(void);
static bool intel_display_test_command_retire(void);
static uint64_t intel_display_test_command_dma(void);
#endif
#ifdef SRVROS_INTEL_GT_RANGE
static bool intel_display_test_range_translate(uint64_t *);
static bool intel_display_test_range_alias(struct vmm_alias_observation *);
#ifdef SRVROS_INTEL_GT_FLUSH
#ifdef SRVROS_INTEL_GT_PAGE
#include <srvros/intel_peer_pci_hold.h>
#include "intel_air_pci_fixture.inc"
#ifdef SRVROS_INTEL_GT_SEED_DMA
#ifdef SRVROS_INTEL_GT_EARLY
static uint32_t dn_mask;
static void intel_display_test_fresh(unsigned,volatile uint64_t *);
static uint32_t intel_display_test_downstream_read(unsigned,unsigned);
static bool intel_display_test_downstream_write(unsigned,uint16_t);
#endif
static uint32_t intel_display_test_me(unsigned,unsigned);
static uint64_t *intel_display_test_dma_alloc(uint64_t *);
static void intel_display_test_dma_tree(unsigned,uint64_t *);
static bool intel_display_test_dma_read(uint32_t,uint32_t *);
static bool intel_display_test_dma_write(unsigned,uint32_t,uint32_t);
#endif
static void intel_display_test_seed(unsigned);
static bool intel_display_test_render_alias(bool);
static void intel_display_test_render_decode(unsigned,uint32_t *);
static bool intel_display_test_firmware_route(unsigned,uint32_t *,uint32_t *,uint32_t *,uint32_t *,uint32_t *);
static bool intel_display_test_render_peer(unsigned,struct intel_peer_pci_function *);
static void intel_display_test_device_queue(unsigned,uint32_t (*)[8],uint32_t *);
static bool intel_display_test_device_alias(uint64_t,bool);
static bool intel_display_test_device_write(uint32_t,uint32_t);
static bool intel_display_test_device_read(uint32_t,uint32_t *);
static bool intel_display_test_page_pci(unsigned,struct intel_peer_pci_function *);
static bool intel_display_test_page_alias(unsigned,uint64_t,uint64_t,bool);
#ifndef SRVROS_INTEL_GT_SCANOUT
static bool intel_display_test_page_pair(unsigned,uint64_t *,uint32_t *);
#endif
static bool intel_display_test_page_witness(unsigned,uint64_t *);
#endif
static bool intel_display_test_command_ram(uint64_t,volatile const uint32_t *);
static bool intel_display_test_command_aperture_map(unsigned,uint64_t,uint64_t);
static bool intel_display_test_command_aperture_unmap(unsigned,uint64_t,uint64_t);
static uint32_t intel_display_test_command_aperture_read(unsigned);
#endif
static bool intel_display_test_range_map(uint64_t);
static bool intel_display_test_range_read(uint32_t,uint32_t *);
static bool intel_display_test_range_unmap(uint64_t *);
#endif
#ifdef SRVROS_INTEL_GT_PRIMARY
static bool intel_display_test_primary_read(uint32_t, uint32_t *);
#ifdef SRVROS_INTEL_GT_FLUSH
static uint32_t intel_display_test_gam_request(void);
static bool intel_display_test_bank_map(unsigned, bool);
static bool intel_display_test_bank_aliases(void);
static uint32_t intel_display_test_bank_read(unsigned);
static void intel_display_test_bank_write(uint32_t);
#endif
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
static void test_queue_handoff_word(unsigned, unsigned, uint32_t *);
#endif
#ifdef SRVROS_INTEL_GT_PRESENT
static void model_bank_backing(uint32_t,uint32_t *);
static void model_bank_power(uint32_t,uint32_t *);
#endif
#include "test_intel_ring_transition_adapter.c"
static const char *bootstrap_mode="pass";
static unsigned boundaries,bcache,balias,breads,bwrites,bcommands,bpci,pulses,restore_step,bdisplay;
#ifdef SRVROS_INTEL_GT_FLUSH
static unsigned host_port_pins;
#endif
static unsigned fault_at,first_native_pci,receipt_calls,cost_calls;
static bool hit,preserve_fences;
static unsigned fault_writes,fault_commands;
static uint32_t control[5];
static uint64_t fences[32]={FIX_FENCE};
static uint32_t gpu_command=7;
static unsigned phase_points[BDW_BOOT_FAULT+1];
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
static unsigned memory_writes,memory_unmaps,memory_fault_writes,memory_fault_unmaps,memory_fault_reads,memory_late_boundaries,memory_reads;
static bool memory_fault_returned;
#endif
#ifdef SRVROS_INTEL_GT_PRESENT
static bool model_crc_refusal(void) {
 return !strcmp(bootstrap_mode,"device-scanout-unchanged") || !strcmp(bootstrap_mode,"device-scanout-return");
}
#endif
static bool bf(const char *mode,unsigned n) {
 bool yes=!strcmp(mode,bootstrap_mode) && n==fault_at;if(yes && !hit){hit=true;fault_writes=bwrites;fault_commands=bcommands;
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
 memory_fault_writes=memory_writes;memory_fault_unmaps=memory_unmaps;memory_fault_reads=memory_reads;memory_fault_returned=gt_bootstrap_native.returned;
#endif
 }return yes;
}
#ifdef SRVROS_INTEL_GT_FLUSH
#if defined(SRVROS_AIR72_RC6) || defined(SRVROS_AIR72_HOME_RC6) || defined(SRVROS_AIR71_VCS1)
static uint32_t model_max_idle[5]={10,10,10,64,10};
#else
static uint32_t model_max_idle[5]={14,15,16,17,18};
#endif
static unsigned model_idle_stores;
#if defined(SRVROS_AIR72_RC6) || defined(SRVROS_AIR72_HOME_RC6)
static bool model_timer_drift;
#endif
static uint32_t model_park_vcs1 = PARK_VCS1_INHERITED;
static unsigned model_park_vcs1_stores;
static unsigned model_edge_reads;
static uint32_t park_model[2] = {PARK_AUTO,PARK_RC6};
static uint64_t model_park_upper_pa;
static uint64_t model_park_drain_pa;
static unsigned model_park_drain_writes, model_park_drain_post_store_checks;
static enum intel_gt_park_mode intel_display_test_park_mode(void) {
    const char drain[] = "park-cold-vcs1-upper-drain";
    const char upper[] = "park-cold-vcs1-upper";
    if (!strncmp(bootstrap_mode, drain, sizeof(drain)-1)) return INTEL_GT_PARK_DRAIN;
    if (!strncmp(bootstrap_mode, upper, sizeof(upper)-1)) return INTEL_GT_PARK_UPPER;
    return INTEL_GT_PARK_DEFAULT;
}
static bool intel_display_test_park_drain_translation(uint64_t *physical) {
    if (!model_park_drain_pa) return false;
    *physical = model_park_drain_pa;
    return true;
}
static bool intel_display_test_park_drain_map(uint64_t physical) {
    assert(physical == INTEL_VTD_DRAIN_UNIT && !model_park_drain_pa && wake_irq && wake_ack &&
           gpu_command == 3 && !bcs_stop.writes && !pulses);
    model_park_drain_pa = physical;
    return true;
}
static bool intel_display_test_park_drain_unmap(uint64_t *physical) {
    assert(model_park_drain_pa && wake_irq && wake_ack && gpu_command == 3 && !pulses);
    *physical = model_park_drain_pa;
    model_park_drain_pa = 0;
    return true;
}
static bool intel_display_test_park_drain_read(uint32_t offset, uint32_t *out) {
    assert(model_park_drain_pa && !wake_ack && !(wake_request & 0xffffu) && wake_irq &&
           gpu_command == 3 && air_park.cold_count == 1 && !pulses);
    switch (offset) {
        case 0: *out = bf("park-cold-vcs1-upper-drain-cap", 1) ? 0 : 0x10; break;
        case 8: *out = (uint32_t)INTEL_VTD_DRAIN_CAP; break;
        case 12: *out = INTEL_VTD_DRAIN_CAP >> 32; break;
        case 16: *out = (uint32_t)INTEL_VTD_DRAIN_ECAP; break;
        case 20: *out = INTEL_VTD_DRAIN_ECAP >> 32; break;
        case 44: *out = 0x08000000; break;
        case 0x50c:
            if (model_park_drain_writes && bf("park-cold-vcs1-upper-drain-ack", 1)) return false;
            *out = model_park_drain_writes || bf("park-cold-vcs1-upper-drain-stale", 1) ?
                0x12030000 : 0x02000000;
            break;
        default: *out = 0; break;
    }
    return true;
}
static enum intel_gt_write intel_display_test_park_drain_write(uint32_t offset, uint32_t value) {
    assert(offset == 0x50c && value == INTEL_VTD_DRAIN_REQUEST && !model_park_drain_writes &&
           model_park_drain_pa && wake_irq && !wake_ack && gpu_command == 3 &&
           air_park.cold_count == 1 && !pulses);
    ++model_park_drain_writes;
    if (bf("park-cold-vcs1-upper-drain-late", 1)) ticks += BDW_TRAFFIC_BLOCK_US;
    return GT_WRITE_DONE;
}
static uint32_t intel_display_test_park_drain_core(void) {
    if (!model_park_drain_writes && park_drain.drain.p.attempts &&
        bf("park-cold-vcs1-upper-drain-before", 1))
        return 0x40800300;
    if (model_park_drain_writes && ++model_park_drain_post_store_checks >= 2) {
        if (bf("park-cold-vcs1-upper-drain-awake", 1)) {
            if (model_park_drain_post_store_checks == 2) return 0x40800300;
            if (model_park_drain_post_store_checks == 3) return 0xc0800300;
            return 0x80800000;
        }
        if (bf("park-cold-vcs1-upper-drain-unknown", 1)) return UINT32_MAX;
        if (bf("park-cold-vcs1-upper-drain-cpd", 1)) return 0xc0800310;
    }
    return 0x10800303;
}
static bool intel_display_test_park_upper_translation(uint64_t *physical) {
    if (!model_park_upper_pa) return false;
    *physical = model_park_upper_pa;
    return true;
}
static bool intel_display_test_park_upper_map(uint64_t physical) {
    assert(physical == 0xc0ffd000 && !model_park_upper_pa && wake_irq && wake_ack &&
           gpu_command == 3 && !bcs_stop.writes);
    model_park_upper_pa = physical;
    return true;
}
static bool intel_display_test_park_upper_alias(struct vmm_alias_observation *alias) {
    assert(model_park_upper_pa && wake_ack);
    *alias = (struct vmm_alias_observation){.pages=1,.leaves=1,.pat_index=3,
        .no_execute=1,.leaf_sizes=1,.writable=bf("park-cold-vcs1-upper-writable",1)};
    return true;
}
static bool intel_display_test_park_upper_unmap(uint64_t *physical) {
    assert(model_park_upper_pa && wake_irq && wake_ack && gpu_command == 3 && !bcs_stop.writes);
    if (bf("park-cold-vcs1-upper-retire",1)) return false;
    *physical = model_park_upper_pa;
    model_park_upper_pa = 0;
    return true;
}
static void intel_display_test_park_upper_read(unsigned n,uint32_t *high,uint32_t *low,
                                               uint32_t *again,uint32_t *after) {
    assert(n < 2 && model_park_upper_pa && wake_irq && !wake_ack && gpu_command == 3 &&
           !bcs_stop.writes && !pulses && !display_access_allowed());
    *high = (uint32_t)(backing.pte[0] >> 32);
    *low = (uint32_t)backing.pte[0];
    *again = *high ^ (uint32_t)bf("park-cold-vcs1-upper-drift",1);
    *after = n && !strcmp(bootstrap_mode, "park-cold-vcs1-upper-drain-awake") ? 0x40800300u :
        bf("park-cold-vcs1-upper-wake",n+1) ? 0u : 3u;
}
static bool intel_display_test_park_rc1e_trial(void) {
    return !strncmp(bootstrap_mode,"park-rc1e",9);
}
static bool intel_display_test_park_cold_trial(void) {
    return !strncmp(bootstrap_mode,"park-cold",9);
}
static bool intel_display_test_park_vcs1_trial(void) {
    return !strncmp(bootstrap_mode,"park-cold-vcs1",14);
}
static bool intel_display_test_park_edge_trial(void) {
    return !strncmp(bootstrap_mode,"park-cold-vcs1-edge",19);
}
static void intel_display_test_park_census(unsigned phase) {
    assert(phase<4 && air_park.active && wake_irq && gpu_command==3 && hda_command==2);
    if(!strcmp(bootstrap_mode,"park-cold-cost") || intel_display_test_park_vcs1_trial())ticks+=1361;
    if(phase==2 && !strcmp(bootstrap_mode,"park-cold-exit-pte"))test_park_census_drift=true;
}
static bool intel_display_test_park_wake_step(uint32_t value) {
    if (!intel_display_test_park_cold_trial() || !air_park.active || !air_park.owner ||
        air_park.owner->state!=GT_ACCESS_OPENING) return false;
    assert(air_park.owner->idle_attempts==1 || air_park.owner->idle_attempts==2);
    assert(value==(air_park.owner->idle_attempts==1 ? 0x10000u : 0x10001u));
    if (value==0x10001u && !strcmp(bootstrap_mode,"park-cold-rewake")) wake_no_ack=true;
    return true;
}
static void intel_display_test_park_cold_read(unsigned n,uint32_t *core,uint32_t *residency) {
    assert(n<2 && !wake_ack && !(wake_request&0xffff) && wake_irq && gpu_command==3 &&
           !pulses && !bcs_stop.writes && park_model[0]==PARK_RC6 && !display_access_allowed());
    if (intel_display_test_park_vcs1_trial()) assert(model_park_vcs1 == PARK_MAX_IDLE);
    *core = n && !strcmp(bootstrap_mode, "park-cold-vcs1-upper-drain-awake") ? 0x40800300u : 3u;
    *residency=!strcmp(bootstrap_mode,"park-cold-float") && n ? UINT32_MAX : 0xffffff00u+4000u*n;
}
static void intel_display_test_park_store(unsigned reg,uint32_t value) {
    assert(wake_irq && wake_ack == 1 && !display_access_allowed() && air_park.active && !model_engine_ro);
    assert(bootstrap_parent() && gpu_command == 3 && !pulses && !bwrites && !bcs_stop.writes);
    assert((reg == PARK_CTL && (value == PARK_AUTO || value == PARK_RC6)) ||
           (reg == PARK_STATE && (value == PARK_RC6 ||
                                  (intel_display_test_park_rc1e_trial() && value == PARK_RC1E))));
    park_model[reg == PARK_STATE] = value;
}
static uint32_t intel_display_test_park_read(unsigned reg) {
    assert(wake_irq && (wake_ack == 1 ||
           (intel_display_test_park_cold_trial() && reg>=0x70180 && reg<=0x701ac)) &&
           !display_access_allowed() && air_park.active);
    if (reg == PARK_CTL || reg == PARK_STATE) return park_model[reg == PARK_STATE];
    if (reg == PARK_CPD) return 0xc5280000u ^
        ((air_park.cpd_reads && !strcmp(bootstrap_mode,"park-rc1e-cpd-drift")) ? 1u << 25 : 0);
    if (air_park.edge.begin && air_park.owner->state == GT_ACCESS_OPENING && reg < 0x70000) {
        static const uint32_t regs[] = {0x40d0,0x8028,0x8108,0x8014,0x8038,0x8014,
                                        0x8000,0x8004,0x8008,0x800c,0x8010,0x8028,0x40d0};
        assert(model_edge_reads < sizeof(regs)/sizeof(regs[0]) && regs[model_edge_reads++] == reg);
        assert(wake_ack == 1 && air_park.owner->idle_rewake.ack_us && !air_park.guard_rewake_us &&
               air_park.cold_count == 2 && !bcs_stop.writes && !pulses && gpu_command == 3);
        if (!strcmp(bootstrap_mode,"park-cold-vcs1-edge-float")) return UINT32_MAX;
        if (!strcmp(bootstrap_mode,"park-cold-vcs1-edge-late")) ticks += PARK_EDGE_US;
        if (reg == 0x8038) return 1;
        if (reg >= 0x8000 && reg <= 0x8010) return 0x20;
        return 0;
    }
    const struct park_frame *frame = &air_park.frames[air_park.frames_used-1];
    bool late = !strcmp(bootstrap_mode,"park-late-ack");
    bool stuck_high = !strcmp(bootstrap_mode,"park-rc1e-stale-closed");
    bool early = !strcmp(bootstrap_mode,"park-rc1e-l3-before-engines");
    bool blocked = park_model[0] == PARK_RC6 && (!strcmp(bootstrap_mode,"park-ack") ||
        ((!strcmp(bootstrap_mode,"park-rc1e-ack") || stuck_high || early) && park_model[1] == PARK_RC1E) ||
        (late && frame->begin >= air_park.poll_origin_us + 7500));
    bool stale = (!strcmp(bootstrap_mode,"park-early-l3") || !strcmp(bootstrap_mode,"park-rc1e-stale")) &&
        frame->op == PARK_POLL;
    switch (reg) {
    case 0x70040: return 0x370 + (air_park.frames_used / 4);
    case 0x70180: return FIX_PLANE;
    case 0x7019c: return 0;
    case 0x701ac: return !strcmp(bootstrap_mode,"park-panel-drift") && frame->op==PARK_POLL ? 0x1000 : 0;
    case 0x40d0:
        if (!strcmp(bootstrap_mode,"park-reset-reasons")) return 0x7fff;
        return blocked ? 0 : 0xff;
    case 0x8028: return blocked ? 0 : 0x7f;
    case 0x8108: return 0;
    case 0x8014: return blocked ? 0 : 0x1f;
    case 0x8038: if (early) return blocked && air_park.frames_used == 3;
        return (blocked && (stuck_high || (late ? frame->begin >= air_park.poll_origin_us + 8750 :
                                           air_park.frames_used >= 3))) || stale;
    case 0x8040: return 1;
    case 0x12870: case 0x12878: case 0x1c870: case 0x1c878: return 0;
    case 0x8010: if (early && air_park.frames_used < 4) return 0x1f;
        /* fall through */
    case 0x8000: case 0x8004: case 0x8008: case 0x800c: return blocked ? 0x20 : 0x1f;
    default: assert(0); return UINT32_MAX;
    }
}
static uint32_t intel_display_test_idle_load(unsigned i) {
    assert(i<5 && wake_ack==1 && wake_irq && !display_access_allowed() && !model_engine_ro);
    if (air_park.active && intel_display_test_park_vcs1_trial()) {
        assert(i == PARK_VCS1 && gpu_command == 3 && !pulses && !bcs_stop.writes);
        if (model_park_vcs1_stores == 1 &&
            (!strcmp(bootstrap_mode,"park-cold-vcs1-apply") ||
             (!strcmp(bootstrap_mode,"park-cold-vcs1-drift") && air_park.cold_count == 2))) return 11;
        return model_park_vcs1;
    }
#ifdef SRVROS_AIR71_VCS1
    if (i==3 && !model_idle_stores && !strcmp(bootstrap_mode,"timer-original")) return 11;
    if (i==3 && model_idle_stores==1 && !vcs1.applied && !strcmp(bootstrap_mode,"timer-apply")) return 11;
    if (i==3 && model_idle_stores==2 && !strcmp(bootstrap_mode,"timer-restore")) return 10;
#endif
#if defined(SRVROS_AIR72_RC6) || defined(SRVROS_AIR72_HOME_RC6)
    if(air_idle.verified==31 && !air_idle.restore_begin &&
       (bf("rc6-drift",i+1) || bf("rc6-lost",i+1)))return 64;
#endif
    if (air_idle.restore_owner.state==GT_ACCESS_AWAKE && model_max_idle[i]==10 && bf("idle-drift",i+1)) return 64;
    if (!model_idle_stores && bf("idle-capture-mismatch",i+1)) return UINT32_MAX;
    if (model_idle_stores && model_idle_stores<=5 && bf("idle-apply-mismatch",model_idle_stores)) return 11;
    if (model_idle_stores>5 && model_max_idle[i]!=10 && bf("idle-restore-mismatch",model_idle_stores-5)) return 11;
    return model_max_idle[i];
}
static void intel_display_test_idle_store(unsigned i,uint32_t value) {
    assert(i<5 && joint.scope.state==IHG_ACTIVE && wake_irq && wake_ack==1 && !display_access_allowed());
    if (air_park.active && intel_display_test_park_vcs1_trial()) {
        assert(i == PARK_VCS1 && gpu_command == 3 && !pulses && !bcs_stop.writes && park_model[0] == PARK_AUTO);
        assert(++model_park_vcs1_stores <= 2 && value == (model_park_vcs1_stores == 1 ? PARK_MAX_IDLE : PARK_VCS1_INHERITED));
        if (value == PARK_VCS1_INHERITED && !strcmp(bootstrap_mode,"park-cold-vcs1-restore")) return;
        model_park_vcs1 = value;
        return;
    }
#ifdef SRVROS_AIR71_VCS1
    assert(i==3 && model_idle_stores<2 && value==(model_idle_stores?64:10));
#else
#if defined(SRVROS_AIR72_RC6) || defined(SRVROS_AIR72_HOME_RC6)
    assert(value==10 || value==64);
    if(value==10)assert(i==model_idle_stores);
    else {
        unsigned prefix=__builtin_popcount(air_idle.attempted);
        assert(i+1==2*prefix-model_idle_stores);
        if(!strcmp(bootstrap_mode,"rc6-lost") && fault_at==i+1) {
            model_idle_stores++;
            return;
        }
    }
#else
    assert(value==10 || value==i+14);
#endif
#endif
    model_max_idle[i]=value;
    ++model_idle_stores;
}
bool timer_delay_us(uint64_t us) {
    if (air_park.active) {
        assert(us && wake_irq);
        if (wake_ack && air_park.cold_count == 2 && air_park.frames_used == 1)
            assert(ticks + us == air_park.poll_origin_us + PARK_COLD_FIRST_POLL * PARK_INTERVAL_US);
        else
            assert(us <= (wake_ack ? PARK_INTERVAL_US : PARK_COLD_END_US));
        assert(park_model[0] == PARK_RC6 && gpu_command == 3 && !pulses && !bcs_stop.writes);
        if (!strcmp(bootstrap_mode,"park-wait-failed")) return false;
        ticks += us + (!strcmp(bootstrap_mode,"park-missed-slot") ? PARK_INTERVAL_US : 0);
        return true;
    }
    if (us == 20000 || (us == 80000 && !wake_irq)) {
        assert(!wake_irq && joint.scope.state == IHG_CLOSED && !joint_terminal());
    } else {
        assert((us == BDW_PCI_RC6_INTERVAL_US || us == 18000 || us == 80000) && wake_irq);
    }
    ticks += us;
    return true;
}
static void intel_display_test_cold_sample(unsigned n, uint32_t *core, uint32_t *residency,
                                          uint32_t *plane, uint32_t *programmed, uint32_t *live) {
#ifdef SRVROS_AIR71_VCS1
    if (n>=2) assert(joint.scope.state==IHG_ACTIVE && joint.h.initial.command==2);
    assert(model_max_idle[3]==(n==4 || n==5 ? 10 : 64));
#else
    if (n >= 6) assert(joint.scope.state == IHG_CLOSED && joint.h.initial.command == 6 && !joint_terminal());
    assert(park_model[0] == PARK_AUTO && !air_park.active);
    if (n >= 2 && n <= 5) assert(joint.scope.state == IHG_ACTIVE && joint.h.initial.command == 2);
#if defined(SRVROS_AIR72_RC6) || defined(SRVROS_AIR72_HOME_RC6)
    assert(n<2);
    for(unsigned i=0;i<5;i++)assert(model_max_idle[i]==(i==3?64u:10u));
#else
    for (unsigned i=0; i<5; ++i) assert(model_max_idle[i] == (n>=2 && n<=5 ? 10 : 14+i));
#endif
#endif
    *plane = FIX_PLANE;
    *programmed = 0;
    *live = bf("cold-surface", n + 1) ? 0x1000 : 0;
    assert(!wake_ack && !(wake_request & 0xffff) && wake_irq && !display_access_allowed());
    *core = bf("cold-float", n + 1) ? UINT32_MAX : (n == 2 ? 0 : 3);
#ifdef SRVROS_AIR71_VCS1
    *residency = n<5?0xffffff00u:744;
    if(n==5 && !strcmp(bootstrap_mode,"timer-sample")) *core=UINT32_MAX;
#else
    *residency = n == 0 ? 0xffffff00u : 1000 * n;
#endif
}
static bool parser_stopped;
static uint32_t intel_display_test_bcs_stop_read(uint32_t offset) {
 assert(gpu_command==3 && bcs_stop_owned());
 if(offset==0x3c)return ring_ctl | (bf("stop-ring-active",1)?1:0);
 assert(offset==0x9c);
 if(!parser_stopped && !pulses && bf("stop-parser-busy",1))return 0;
 if(parser_stopped && !pulses && gt_bootstrap_native.reset.reset_attempts && bf("stop-lost-at-reset",1))return 0x200;
 if(parser_stopped && !pulses && bf("stop-readback",gt_bootstrap_native.prepared+1))return 0x200;
 if(pulses && bf("stop-reset-sticky",1))return 0x300;
 return parser_stopped && !pulses ? 0x300 : 0x200;
}
static void intel_display_test_bcs_stop_write(uint32_t value) {
 assert(value==0x01000100 && !parser_stopped && !pulses && (ring_ctl&1)==0 &&
        !gt_bootstrap_native.issued && !display_access_allowed() && bcs_stop_owned());
 parser_stopped=true;
}
static unsigned model_peer_stop;
static uint32_t intel_display_test_peer_stop_read(unsigned engine,uint32_t offset) {
 assert(engine<4 && gpu_command==3 && peer_stop_alias(engine));
 unsigned bit=1u<<engine;
 if(offset==0x3c)return bf("peer-stop-enabled",engine+1)?1:0;
 if(offset==0x30 || offset==0x34)return 0;
 if(offset==0x234)return bf("peer-stop-pending",engine+1)?0x10:0;
 assert(offset==0x9c);
 if(pulses)return bf("peer-stop-sticky",engine+1)?0x300:0x200;
 if(!(model_peer_stop&bit) && bf("peer-stop-busy",engine+1))return 0;
 if((model_peer_stop&bit) && (bf("peer-stop-unposted",engine+1) ||
    (gt_bootstrap_native.reset.reset_attempts && bf("peer-stop-lost",engine+1))))return 0x200;
 return (model_peer_stop&bit)?0x300:0x200;
}
static void intel_display_test_peer_stop_write(unsigned engine,uint32_t value) {
 assert(engine<4 && value==0x01000100 && !pulses && !gt_bootstrap_native.issued &&
        parser_stopped && peer_stop_alias(engine) && model_peer_stop==(1u<<engine)-1);
 model_peer_stop|=1u<<engine;
}
static bool intel_display_test_command_ram(uint64_t base,volatile const uint32_t *ram) {
 return base==TEST_COMMAND_PA && ram==test_command_ram && air_boot_buffer &&
        !bf("command-ram-alias",command_slots.samples+1);
}
static const uint64_t host_widi_pages[]={0xc0014000,0xc006e000,0xc0065000};
static bool host_widi_held;
static bool host_command_backing_held;
static unsigned host_driver_exclusions;
static unsigned host_widi_count;
static bool host_aperture[GT_COMMAND_PAGES];
#ifdef SRVROS_INTEL_GT_PAGE
static void intel_display_test_seed(unsigned phase) {
 assert(phase<3 && gt_seed_live() && gt_seed.config.pdp0==TEST_COMMAND_PA+15*4096);
 struct scanout_interval other={0};
 assert(!scanout_interval_borrow_driver(&other,&boot_surface.interval,&gt_bootstrap_native,gt_seed_span));
 if(bf("device-seed-loan",phase+1))gt_seed.serial++;
 if(bf("device-seed-pdp",phase+1))gt_seed.config.pdp0+=4096;
 if(bf("device-seed-desc",phase+1))gt_seed.descriptor^=4096;
 for(unsigned i=0;i<BDW_SEED_SPAN;++i)
  if(bf("device-seed-page",phase*BDW_SEED_SPAN+i+1))gt_seed.image.page[i][0]^=1;
}
static bool render_leaf, render_table, render_smi;
#ifdef SRVROS_INTEL_GT_SEED_DMA
static unsigned me_reads;
static uint32_t intel_display_test_me(unsigned i,unsigned off) {
 static const uint32_t air72[]={0xff000000,1,0xff000c00,0x7f,1,0x1,0,0,0xff000001,1,0x6ef00001,2};
#ifdef SRVROS_AIR71_SCANOUT
 /* Host bridge dwords from 5001a34d9a098a77 return, in PCI offset order. */
 static const uint32_t air71[]={0xff000000,0,0xff000c00,0x7f,0,0,0,0,1,1,0x6ef00001,1};
 const uint32_t *regs=bf("device-me-air72",1)?air72:air71;
#else
 const uint32_t *regs=air72;
#endif
 assert(i==me_reads%12 && off>=0x70 && off<=0x9c && !(off&3) && wake_irq && host_widi_held);
 return regs[(off-0x70)/4]^bf("device-me",++me_reads);
}
#endif
static bool model_peer_phase(void) {
 if(GT_EXTRA_INVENTORY && gt_device.stage==DEVICE_CLAIMED)
  return model_engine_ro==0 && pulses<=2 && gpu_command==3 && gt_bootstrap_native.prepared==5;
 return model_engine_ro==31 && pulses==2;
}
static void intel_display_test_render_decode(unsigned n,uint32_t *words) {
 static const uint32_t baseline[]={0x16048086,0x2c1,0x8c000001,0x8b800001,0x90000001,
                                   0x2c1,0x8c000001,0xc0000004,0,0xb000000c,0,1};
 assert(n<9+2*GT_EXTRA_INVENTORY && render_leaf && render_table && host_widi_held && wake_irq);
 for(unsigned i=0;i<12;++i)words[i]=baseline[i]^bf("device-decode",12*n+i+1);
 render_smi=bf("device-firmware-smi",n+1);
}
static bool intel_display_test_render_alias(bool open) {
 assert(gpu_command==7 && open==host_widi_held && render_leaf!=open);
 if(bf("page-render-map",open?1:2))return false;
 render_leaf=open;
 return true;
}
static bool intel_display_test_firmware_route(unsigned n,uint32_t *asls,uint32_t *swsci,
                                              uint32_t *pmcon,uint32_t *enable,uint32_t *status) {
 assert(n<9+2*GT_EXTRA_INVENTORY && render_leaf && render_table && host_widi_held && wake_irq);
 *asls=0x8ad03190u ^ bf("device-asls",n+1);
 *swsci=0x8000 ^ bf("device-swsci",n+1);
 *pmcon=0x12e4 ^ bf("device-pmcon",n+1);
 *enable=0x33 ^ bf("device-enable",n+1);
 *status=bf("device-status",n+1) ? (n?0x4900:UINT32_MAX) : 0x100;
 return !bf("device-route",n+1);
}
static bool intel_display_test_render_peer(unsigned i,struct intel_peer_pci_function *p) {
 static unsigned calls;
 assert(i<26 && model_peer_phase() && render_leaf && render_table && gt_retirement.sampling);
 *p=captured[i];
#ifdef SRVROS_INTEL_GT_EARLY
 if(dn_mask&(1u<<i))p->command&=~4u;
#endif
 if(i==1)p->command=gpu_command;
 if(gt_retirement.inventories && bf("device-requester",i+1+26*(gt_retirement.inventories-1)))p->command^=4;
 return !bf("device-inventory",++calls);
}
static unsigned page_maps;
static bool page_selector;
#ifdef SRVROS_INTEL_GT_PRESENT
static unsigned bank_slot_checks,bank_audits,bank_backing_words,bank_fence_words;
static unsigned bank_power_reads;
static void model_bank_power(uint32_t reg,uint32_t *value) {
 unsigned i=page_traffic.power_samples;
 if(!i || i>6)return;
 uint32_t *v=page_traffic.power[i-1];
 if(value!=v && value!=v+1 && value!=v+2)return;
 assert(page_selector && gpu_command==3 && model_engine_ro==31 && page_maps==1 && !gt_page.paired);
 assert(bank_power_reads==3*(i-1)+(value-v));
 ++bank_power_reads;
 if(value==v) {
  assert(reg==INTEL_GT_REQUEST);
  if(bf("page-power-request",i))*value=0;
 } else if(value==v+1) {
  assert(reg==INTEL_GT_ACK);
  if(bf("page-power-ack",i))*value=0;
 } else {
  assert(reg==INTEL_GT_THREAD && (v[0]&65535)==1 && v[1]==1);
  if(bf("page-power-thread",i))*value=7;
  if(bf("page-power-loss",i))page_selector=false;
  if(bf("page-power-late",i))ticks+=BDW_BOOT_PHASE_US;
 }
}
static void model_bank_backing(uint32_t offset,uint32_t *value) {
 if(!page_control.start || page_control.rounds==2)return;
 if(offset>=0x100000 && offset<0x100100) {
  ++bank_fence_words;
  if(bf("page-census-fence",bank_fence_words))*value^=1;
 }
 if(offset<0x800000 || offset>=0x800000+8*backing.count)return;
 ++bank_backing_words;
 if(!strcmp(bootstrap_mode,"bank-census-cost") && !(bank_backing_words%100))ticks+=fault_at;
 if(bf("page-census-drift",bank_backing_words))*value^=4096;
}

static void model_bank_audit(void) {
 ++bank_audits;
 if(!strcmp(bootstrap_mode,"bank-cost"))ticks+=500;
}
#endif
static bool device_alias,device_writer,device_issued,device_memory;
static void intel_display_test_device_queue(unsigned n,uint32_t (*words)[8],uint32_t *context) {
 assert(n<6 && model_engine_ro==31 && host_widi_held && gpu_command==(n==5?7u:3u));
 for(unsigned i=0;i<5;i++)if(bf("device-engine",n*5+i+1))words[i][0]^=1;
 if(bf("device-context",n+1))context[0]^=1;
 if(bf("device-leaf-loss",n+1))render_leaf=false;
 if(bf("device-table-loss",n+1))render_table=false;
 if(bf("device-serial",n+1))gt_device.serial++;
 if(bf("device-epoch",n+1))gt_device.epoch++;
}
static unsigned device_reads,device_guards;
#ifdef SRVROS_INTEL_GT_PRESENT
static unsigned peer_audits, last_store_audit;
#endif
static bool intel_display_test_device_alias(uint64_t page,bool open) {
 assert(page==0xfed91000 && !device_writer && open!=device_alias && model_peer_phase() && gpu_command==(independent_reopened?7u:3u));
 if(bf("device-map",open?1:2))return false;
 device_alias=open;return true;
}
static bool intel_display_test_device_write(uint32_t off,uint32_t value) {
 assert(device_alias && device_writer && !device_issued && gpu_command==3 && model_peer_phase() &&
        off==0x10c && value==0x90030000 && !gt_memory.vtd.p.writes);
 device_issued=true;
#ifdef SRVROS_INTEL_GT_PRESENT
 assert(peer_audits>=2);
 last_store_audit=peer_audits;
#endif
 return !bf("device-write",1);
}
static bool intel_display_test_device_read(uint32_t off,uint32_t *out) {
 assert(device_alias && device_writer && model_peer_phase() && gpu_command==(independent_reopened?7u:3u));
 switch(off) {
 case 0:*out=0x10;break;
 case 8:*out=0x20660462;break;
 case 12:*out=0xd2008c;break;
 case 16:*out=0xf010da;break;
 case 28:*out=0x41000000;break;
 case 32:*out=0x8afa8000;break;
 case 0xb8:*out=0x8afa7007;break;
 case 0x10c:*out=device_issued?0x12030000:0x02000000;break;
 case 20:case 36:case 44:case 52:case 0x64:case 0xbc:*out=0;break;
 default:assert(false);
 }
 return !bf("device-read",++device_reads);
}
#ifdef SRVROS_INTEL_GT_SEED_DMA
static bool model_dma_write_allowed(bool restoring) {
#ifdef SRVROS_INTEL_GT_PRESENT
 if(restoring && model_crc_refusal() && native.restored && !native.measured)return true;
#else
 (void)restoring;
#endif
 return !hit;
}
static _Alignas(4096) uint64_t dma_arena[SEED_ALLOCATION_PAGES*512];
static uint32_t dma_root=0x8afa8000;
static bool dma_enabled;
static unsigned dma_writes,dma_reads;
#ifdef SRVROS_INTEL_GT_EARLY
static unsigned dn_reads,dn_writes,dn_status;
static void intel_display_test_fresh(unsigned phase,volatile uint64_t *ram) {
 assert(dma_enabled && dma_root==0x410000 && device_writer && wake_irq);
 assert(ram==(volatile uint64_t *)(test_command_ram+AIR_BOOT_FRAMES*1024));
 if(phase>=2 && phase<=4) {
  assert(fresh.planned==24);
  for(unsigned i=0;i<24;i++) {
   unsigned slot=i<2?i:i+2;
   assert(fresh.entries[i].index==65536+slot);
   assert(fresh.entries[i].replacement==(TEST_COMMAND_PA+(AIR_BOOT_FRAMES+slot)*4096+1));
   if(bf("device-fresh-plan",(phase-2)*24+i+1))fresh.entries[i].replacement^=4096;
  }
 }
 for(unsigned i=0;i<32;i++)
  if(bf("device-fresh-page",phase*32+i+1))ram[i*512+7]^=1;
}
static uint32_t intel_display_test_downstream_read(unsigned i,unsigned reg) {
 assert(i>=16 && i<26 && dma_enabled && dma_root==0x410000 && device_writer && wake_irq);
 if(bf("device-down-read",++dn_reads))return UINT32_MAX;
 switch(reg) {
 case 0:return captured[i].identity;
 case 4:return (1u<<20)|(captured[i].command&~((dn_mask>>i&1)*4u));
 case 12:return (uint32_t)captured[i].header<<16;
 case 0x34:return 0x40;
#ifdef SRVROS_AIR71_SCANOUT
 case 0x40:return bf("device-down-cycle",dn_status+1)?0x4001:(i==18?0x7001:0x6001);
 case 0x70:assert(i==18);return 0x20010;
 case 0x78:assert(i==18);return bf("device-down-pending",++dn_status)?0x202810:0x2810;
 case 0x98:assert(i==18);return bf("device-down-ido",dn_status)?0x100:0x400;
#else
 case 0x40:return bf("device-down-cycle",dn_status+1)?0x4001:0x6001;
#endif
 case 0x60:return 0x20010;
 case 0x68:
  if(bf("device-down-pending",++dn_status))return 0x200810;
  return 0x810;
 case 0x88:return bf("device-down-ido",dn_status)?0x100:0;
 default:assert(false);return 0;
 }
}
static bool intel_display_test_downstream_write(unsigned i,uint16_t v) {
 assert(model_dma_write_allowed(dn_writes>=10) && device_writer && dma_enabled && dma_root==0x410000 && wake_irq);
 bool restore=dn_writes>=10;
 assert(dma_writes==(restore?9u:7u) && gpu_command==(restore?7u:3u));
 assert(i==(restore?16+dn_writes-10:25-dn_writes) && !!(dn_mask&(1u<<i))==restore);
 assert(v==(restore?captured[i].command:captured[i].command&~4u));
 if(!bf("device-down-lost",++dn_writes))dn_mask^=1u<<i;
 return !bf("device-down-write",dn_writes);
}
#endif
static uint64_t *intel_display_test_dma_alloc(uint64_t *pa) {
 *pa=bf("device-dma-high",1)?INTEL_DMA_RMRR_BEGIN:0x410000;
 return bf("device-dma-alloc",1)?NULL:dma_arena;
}
static void intel_display_test_dma_tree(unsigned phase,uint64_t *arena) {
 assert(arena==dma_arena && dma_enabled==(phase>2 && phase<12));
 if(bf("device-dma-tree",phase))arena[0]^=1;
 if(bf("device-dma-image",phase))test_command_ram[0]^=1;
}
static bool intel_display_test_dma_read(uint32_t off,uint32_t *v) {
 if(!intel_display_test_device_read(off,v) || bf("device-dma-read",++dma_reads))return false;
 if(off==28 && dma_enabled)*v|=0x80000000;
 if(off==32)*v=dma_root;
 if(gt_device.stage==DEVICE_CLAIMED && gt_bootstrap_native.epoch_calls) {
  unsigned phase=seed_dma.reset_checks+1;
  if(off==28 && bf("device-reset-tes",phase))*v^=0x80000000;
  if(off==32 && bf("device-reset-root",phase))*v^=4096;
  if(off==0xb8 && bf("device-reset-irq",phase))*v^=4096;
  if(off==52 && bf("device-reset-fault",phase))*v=1;
 }
 if(off==44 && dma_writes>=4)*v=0x28000000;
 if(off==0xb8 && bf("device-dma-irq",dma_writes+1))*v^=4096;
 if(off==52 && bf("device-dma-fault",dma_writes+1))*v=1;
 return true;
}
static bool intel_display_test_dma_write(unsigned n,uint32_t off,uint32_t value) {
 assert(model_dma_write_allowed(n>=10) && device_alias && device_writer && n==dma_writes+1 && device_issued);
 assert(gpu_command==(n>=10?7u:3u) && dma_enabled==(n>=7 && n<=11));
 ++dma_writes;
 switch(off) {
 case 32:assert(!dma_enabled && value==(n==1?0x410000u:0x8afa8000u));dma_root=value;break;
 case 36:assert(!value && !dma_enabled);break;
 case 24:
  if(value==0x80000000) {assert(n==6 && dma_root==0x410000);dma_enabled=true;}
  else if(!value) {assert(n==11);dma_enabled=false;}
  else assert(value==0x40000000 && (n==3 || n==14));
  break;
 case 44:assert(value==0xa0000000 && (n==4 || n==15));break;
 case 0x10c:assert(value==0x90030000);break;
 default:assert(false);
 }
#ifdef SRVROS_INTEL_GT_PRESENT
 assert(peer_audits>last_store_audit);
 last_store_audit=peer_audits;
 if(bf("peer-late",n))ticks+=BDW_BOOT_PHASE_US+1;
#endif
 return !bf("device-dma-write",n);
}
#endif
static bool intel_display_test_page_pci(unsigned i,struct intel_peer_pci_function *p) {
 static unsigned calls;
 assert(i<26 && page_control_live() && gpu_command==3 && model_engine_ro==31);
 *p=captured[i];
#ifdef SRVROS_INTEL_GT_EARLY
 if(dn_mask&(1u<<i))p->command&=~4u;
#endif
 if(i==1)p->command=gpu_command;
 if(page_control.phase && bf("page-peer-drift",i+1))p->command^=4;
 return !bf("page-peer-read",++calls);
}
static bool page_ro, page_pair;
static struct vmm_alias_span model_engine_pins[INTEL_ENGINE_COUNT];
static unsigned video_alias_checks,video_reads;
static bool intel_display_test_page_alias(unsigned i,uint64_t va,uint64_t pa,bool open) {
 assert(i<3 && va==GT_PAGE_VA+i*4096 && pa==gt_page_pa[i] && !page_pair && wake_irq);
 assert(gpu_command==(i?3u:7u) && host_widi_held==(i || open));
 assert(!!(page_maps&(1u<<i))!=open);
 if(bf(open?"page-map":"page-retire",i+1))return false;
 page_maps^=1u<<i;
 return true;
}
bool vmm_reserved_guard_readonly_alias_held(const struct vmm_reserved_guard *g,uint64_t root,
 uint64_t page,uint64_t alias) {
 for(unsigned i=0;i<host_port_pins;i++)if(page==model_engine_pins[i].physical) {
  assert((i==1 || i==3) && gt_flush.samples==3 && !gt_flush.access.mapped && gpu_command==3);
  return model_engine_ro==31 && host_port_pins==5 && alias==model_engine_pins[i].virtual_base &&
         vmm_reserved_guard_io_page_held(g,root,0xb3003000) && !bf("flush-pin",++video_alias_checks);
 }
 if(page==GT_RENDER_BAR)return render_leaf && page_ro && alias==GT_RENDER_VA &&
    vmm_reserved_guard_io_page_held(g,root,0xb3003000);
 return page_ro && (page_maps&1) && page==0xb4001000ull && alias==GT_PAGE_VA &&
        vmm_reserved_guard_io_page_held(g,root,0xb3003000);
}
static bool intel_display_test_page_witness(unsigned phase,uint64_t *words) {
 assert(gpu_command==7 && page_ro && page_maps==1 && !page_pair && bcommands==2*phase);
 words[0]=0x1234;
 words[1]=0x5678+(phase && bf("page-witness-drift",1));
 return !bf("page-witness",phase+1);
}
bool vmm_reserved_guard_pin_writer_pair(const struct vmm_reserved_guard *g,uint64_t root,
 uint64_t page,uint64_t alias,uint64_t second,uint64_t second_alias,const void *owner) {
 if(owner==&gt_device) {
  assert(page==0xfed90000 && second==0xc0101000 && alias==GT_MEMORY_VA &&
         second_alias==GT_MEMORY_VA+4096 && !device_alias && !device_writer && !device_memory &&
         model_engine_ro==31 && gpu_command==3 && device_issued);
  if(bf("device-pair",1))return false;
  return device_memory=true;
 }
 assert(g==&slot_widi.guard && root==gt_bootstrap_native.root && owner==&gt_page.bind.page &&
        page_maps==7 && page_ro && !page_pair && model_engine_ro==31 && gpu_command==3 &&
        page==0xc0820000 && second==0xc0101000 && alias==GT_PAGE_VA+4096 &&
        second_alias==GT_PAGE_VA+8192 && gt_bootstrap_native.reset.complete);
 if(bf("page-pin",1))return false;
 return page_pair=true;
}
#ifndef SRVROS_INTEL_GT_SCANOUT
static bool intel_display_test_page_pair(unsigned pass,uint64_t *pte,uint32_t *inv) {
 assert(page_pair && gpu_command==3 && page_maps==7 && model_engine_ro==31);
 *pte=0x8c001001ull ^ (bf("page-drift",pass+1)?4096:0);
 *inv=bf("page-busy",pass+1);
 return !bf("page-read",pass+1);
}
#endif
#endif
static bool intel_display_test_command_aperture_map(unsigned i,uint64_t va,uint64_t pa) {
 assert(i<GT_COMMAND_PAGES && !host_aperture[i] && va==COMMAND_APERTURE_VA+i*4096 &&
        pa==0xb2de0000ull+i*4096 && gpu_command==7 && slot_widi_live());
 if(bf("command-aperture-map",i+1))return false;
 return host_aperture[i]=true;
}
static bool intel_display_test_command_aperture_unmap(unsigned i,uint64_t va,uint64_t pa) {
 assert(i<GT_COMMAND_PAGES && host_aperture[i] && va==COMMAND_APERTURE_VA+i*4096 &&
        pa==0xb2de0000ull+i*4096 && gpu_command==7 && slot_widi.closed);
 if(bf("command-aperture-unmap",GT_COMMAND_PAGES-i))return false;
 host_aperture[i]=false;return true;
}
static uint32_t intel_display_test_command_aperture_read(unsigned i) {
 assert(i<GT_COMMAND_PAGES && host_aperture[i] && slot_widi_live() && gpu_command==7);
 return 0xabcdef00u+i+(command_aperture.samples && bf("command-aperture-drift",i+1));
}
static const void *host_bcs_writer;
static const void *host_pipe_writer;
static const void *host_park_drain_writer;
static bool model_pipe_writable;
static bool intel_display_test_pipe_writer_trial(void) {
#ifdef SRVROS_INTEL_GT_SCANOUT
 return true;
#else
 return !strncmp(bootstrap_mode,"pipe-writer",11);
#endif
}
static bool intel_display_test_pipe_writer_blocks_map(uint64_t physical) {
 return host_pipe_writer && physical==result.mmio_base+PIPE_WRITER_PAGE;
}
bool vmm_reserved_guard_pin_writer(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,uint64_t alias,const void *owner) {
 assert(g==&slot_widi.guard && g->object==g && root==gt_bootstrap_native.root && host_widi_held && wake_irq);
#ifdef SRVROS_INTEL_GT_PAGE
 if(owner==&gt_device) {
  assert(page==0xfed91000 && alias==GT_MEMORY_VA && device_alias && !device_writer);
  if(bf("device-pin",1))return false;
  return device_writer=true;
 }
 if(owner==&page_control) {
  assert(page==result.mmio_base && alias==GT_MEMORY_VA && !page_selector && !page_pair && page_steering);
  if(bf("page-selector",page_control.phase+1))return false;
#ifdef SRVROS_INTEL_GT_PRESENT
  model_bank_audit();
#endif
  return page_selector=true;
 }
#endif
 if(owner==&park_drain) {
  assert(page==INTEL_VTD_DRAIN_UNIT && alias==GT_MEMORY_VA && model_park_drain_pa==page &&
         wake_ack && gpu_command==3 && !host_park_drain_writer && !host_pipe_writer && !host_bcs_writer);
  host_park_drain_writer=owner;return true;
 }
 if(owner==&pipe_writer) {
  assert(page==result.mmio_base+PIPE_WRITER_PAGE && alias==WAKE_VA+4096*PIPE_WRITER_SLOT &&
         model_pipe_writable && !host_pipe_writer && !host_bcs_writer && model_engine_ro==31 && gpu_command==3);
  if(bf("pipe-writer-admit",1))return false;
  host_pipe_writer=owner;return true;
 }
 assert(page==result.mmio_base+0x22000 && alias==WAKE_VA+7*4096 && host_port_pins==4 &&
        model_engine_ro==15 && gpu_command==3 && owner && !host_bcs_writer);
 if(bf("writer-admit",1))return false;
 host_bcs_writer=owner;return true;
}
bool vmm_reserved_guard_writer_held(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,uint64_t alias,const void *owner) {
#ifdef SRVROS_INTEL_GT_PAGE
 if(owner==&gt_device && device_memory)
  return model_engine_ro==31 && gpu_command==3 && !device_alias && !device_writer &&
   ((page==0xfed90000 && alias==GT_MEMORY_VA && !bf("device-memory",1)) ||
    (page==0xc0101000 && alias==GT_MEMORY_VA+4096 && !bf("device-memory",2)));
 if(owner==&gt_device)
  return device_writer && device_alias && page==0xfed91000 && alias==GT_MEMORY_VA &&
    gpu_command==(independent_reopened?7u:3u) && model_peer_phase() && !bf("device-guard",++device_guards);
 if(owner==&page_control) {
#ifdef SRVROS_INTEL_GT_PRESENT
  if(!page_steering && present_step==93 && bf("page-gap-loss",traffic_part))return false;
  if(page_steering && page_control.phase && bf("page-recheck-loss",1))return false;
#endif
  return page_selector && (page_steering || page_control.rounds==1) &&
   page==result.mmio_base && alias==GT_MEMORY_VA &&
   !page_pair && gpu_command==3 && model_engine_ro==31;
 }
 if(owner==&gt_page.bind.page)
  return page_pair && page_maps==7 && page_ro && gpu_command==3 && model_engine_ro==31 &&
   ((page==0xc0820000 && alias==GT_PAGE_VA+4096) || (page==0xc0101000 && alias==GT_PAGE_VA+8192)) &&
   vmm_reserved_guard_io_page_held(g,root,0xb3003000) && !bf("page-lost",gt_page.checks+1);
#endif
 if(owner==&park_drain)
  return host_park_drain_writer==owner && page==INTEL_VTD_DRAIN_UNIT && alias==GT_MEMORY_VA &&
         model_park_drain_pa==page && vmm_reserved_guard_io_page_held(g,root,0xb3003000);
#ifdef SRVROS_INTEL_GT_SCANOUT
 if(owner==&pipe_writer && alias>=NATIVE_VA && alias<NATIVE_VA+6*4096)
  return host_pipe_writer==owner && native.maps==6 && page==native_mmio[(alias-NATIVE_VA)/4096] &&
      !(gpu_command==3 && bf(gt_device.stage==DEVICE_REOPENING ?
          "device-scanout-reopen" : "device-scanout-lost",1+(alias-NATIVE_VA)/4096));
#endif
 if(owner==&pipe_writer)
  return owner==host_pipe_writer && model_pipe_writable && model_engine_ro==31 &&
         page==result.mmio_base+PIPE_WRITER_PAGE && alias==WAKE_VA+4096*PIPE_WRITER_SLOT &&
         vmm_reserved_guard_io_page_held(g,root,0xb3003000);
 return owner && owner==host_bcs_writer && vmm_reserved_guard_io_page_held(g,root,0xb3003000) &&
        page==result.mmio_base+0x22000 && alias==WAKE_VA+7*4096 && !bf("writer-lost",1);
}
static void intel_display_test_slot_writer_sample(uint32_t *hwsp,uint32_t *mask) {
 assert(host_bcs_writer && gpu_command==3 && model_engine_ro==15);
 *hwsp=0;*mask=UINT32_MAX;
}
bool vmm_reserved_guard_unpin_writer(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,uint64_t alias,const void *owner) {
#ifdef SRVROS_INTEL_GT_PAGE
 if(owner==&gt_device && !vmm_reserved_guard_writer_held(g,root,page,alias,owner))return false;
 if(owner==&gt_device && device_memory) {
  if(bf("device-pair",2))return false;
  device_memory=false;return true;
 }
 if(owner!=&gt_device)
#endif
 assert(vmm_reserved_guard_writer_held(g,root,page,alias,owner));
#ifdef SRVROS_INTEL_GT_PAGE
 if(owner==&gt_device) {
  if(bf("device-unpin",1))return false;
  device_writer=false;return true;
 }
 if(owner==&page_control) {
  if(bf("page-selector-release",page_control.phase+1))return false;
#ifdef SRVROS_INTEL_GT_PRESENT
  model_bank_audit();
  if(bf("page-release-late",1))ticks+=BDW_BOOT_PHASE_US+1;
#endif
  page_selector=false;return true;
 }
 if(owner==&gt_page.bind.page) {
  if(bf("page-unpin",1))return false;
  page_pair=false;return true;
 }
#endif
 if(owner==&park_drain) {
  assert(gpu_command==3 && wake_ack);
  host_park_drain_writer=NULL;return true;
 }
 if(owner==&pipe_writer) {
  assert(gpu_command==7);
  if(bf("pipe-writer-return",1))return false;
  host_pipe_writer=NULL;return true;
 }
 if(bf("writer-return",1))return false;
 host_bcs_writer=NULL;return true;
}
static bool intel_display_test_context_wp(void) {
 return !bf("slot-wp",1);
}
static bool intel_display_test_context_protect(unsigned slot,bool writable) {
 if(slot==PIPE_WRITER_SLOT) {
  assert(intel_display_test_pipe_writer_trial() && wake_irq && !host_pipe_writer && model_pipe_writable!=writable &&
         host_widi_held && model_engine_ro==31 && gpu_command==(writable?3u:7u));
  if(!writable && bf("pipe-writer-protect",1))return false;
  model_pipe_writable=writable;
  return true;
 }
 assert(slot>=3 && slot<8 && wake_irq && gpu_command==(writable?7u:3u));
 assert(host_widi_held!=writable);
 unsigned bit=1u<<(slot-3);
 assert(((model_engine_ro & bit)!=0)==writable);
 if(bf(writable?"slot-restore":"slot-protect",slot-2))return false;
 if(writable)model_engine_ro &= ~bit;
 else model_engine_ro |= bit;
 return true;
}
static uint32_t intel_display_test_pipe_writer_read(uint32_t reg) {
 assert(host_pipe_writer==&pipe_writer && wake_irq && vmm_reserved_guard_writer_held(&slot_widi.guard,
        gt_bootstrap_native.root,result.mmio_base+PIPE_WRITER_PAGE,WAKE_VA+4096*PIPE_WRITER_SLOT,&pipe_writer));
 switch(reg) {
#ifdef SRVROS_INTEL_GT_SCANOUT
 case 0x40: return model_frame;
#else
 case 0x40: return gpu_command==3 ? UINT32_MAX : 0;
#endif /* One frame across wrap. */
 case 0x180: return FIX_PLANE;
 case 0x188: return FIX_STRIDE;
 case 0x19c: return 0;
 case 0x1ac: return gpu_command==7 && bf("pipe-writer-drift",1) ? 0x1000 : 0;
 default: assert(false); return UINT32_MAX;
 }
}
bool vmm_reserved_guard_hold_readonly_registers(const struct vmm_reserved_guard *g,uint64_t root,
                                                const struct vmm_alias_span *spans,unsigned count) {
#ifdef SRVROS_INTEL_GT_PAGE
 if(spans[0].virtual_base==GT_PAGE_VA) {
  assert(count==2 && render_leaf && render_table && spans[1].physical==GT_RENDER_BAR &&
         spans[1].virtual_base==GT_RENDER_VA && spans[1].pages==1 && page_maps==1 && !page_ro && spans[0].physical==0xb4001000 && spans[0].pages==1);
  if(bf("page-ro",1))return false;
  ++host_driver_exclusions;
  return page_ro=true;
 }
#endif
 if(spans[0].virtual_base>=COMMAND_APERTURE_VA && spans[0].virtual_base<COMMAND_APERTURE_VA+GT_COMMAND_PAGES*4096) {
  assert(g==&slot_widi.guard && host_widi_held && wake_irq && gpu_command==7 && root==gt_bootstrap_native.root);
  for(unsigned i=0;i<count;i++) {
   unsigned page=command_aperture.pinned+i;
   assert(page<GT_COMMAND_PAGES && host_aperture[page] && spans[i].pages==1 &&
          spans[i].virtual_base==COMMAND_APERTURE_VA+page*4096 && spans[i].physical==0xb2de0000ull+page*4096);
  }
  return !bf("command-aperture-pin",1+command_aperture.pinned);
 }
 assert(g==&slot_widi.guard && g->object==g && host_widi_held && wake_irq && gpu_command==3);
 assert(root==gt_bootstrap_native.root && count==(host_port_pins==4?1u:2u));
 for(unsigned i=0;i<count;i++) {
  unsigned e=host_port_pins+i;
  assert(e<5 && (model_engine_ro & (1u<<e)) && spans[i].pages==1 &&
         spans[i].virtual_base==WAKE_VA+4096*(3+e) && spans[i].physical==result.mmio_base+wake_pages[3+e]);
 }
 if(bf("slot-foreign",1+host_port_pins))return false;
#ifdef SRVROS_INTEL_GT_PAGE
 for(unsigned i=0;i<count;i++)model_engine_pins[host_port_pins+i]=spans[i];
#endif
 host_port_pins+=count;return true;
}
bool vmm_reserved_guard_begin_io_page_and_aperture(struct vmm_reserved_guard *g,uint64_t root,
 const struct vmm_physical_span *spans,unsigned count,unsigned bits,const struct vmm_alias_ram *ram,
 unsigned ranges,uint64_t aperture,struct vmm_physical_span alternate,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *detail) {
 assert(!host_widi_held && !g->object && root==gt_bootstrap_native.root && wake_irq && gpu_command==7);
 assert(count==4 && spans[1].physical==0x8c001000 && spans[1].pages==FIX_PAGES && spans[0].physical==0x8f004000 && spans[0].pages==1 && bits>=36 &&
        ranges && ram && out && aperture==0xb3003000);
 assert(spans[2].physical==0x8f041000 && spans[2].pages==1536 &&
        spans[3].physical==0x8b818000 && spans[3].pages==4 &&
        alternate.physical==0xb3040000 && alternate.pages==1536 && boot_surface_reserved());
 struct scanout_interval competitor={0};
 assert(!scanout_interval_claim(&competitor,result.mmio_base,window_result.aperture_base,window_result.aperture_bytes,
         window_result.endpoint.fence_end,(struct scanout_space_range){BDW_EXISTING_SLOT+BDW_EXISTING_PAGES-1,1}));
 if(bf("widi-begin",1))return false;
 if(bf("inherited-physical-alias",1) || bf("boot-surface-alias",1)) {
  assert(detail);
  detail->walk.reason=VMM_ALIAS_PRESENT;
  return false;
 }
 g->object=g;g->epoch=1;host_widi_held=true;return true;
}
bool vmm_reserved_guard_io_page_held(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page) {
 return g->object==g && wake_irq && root==gt_bootstrap_native.root && page==0xb3003000 && host_widi_held;
}
bool vmm_reserved_guard_aperture_held(const struct vmm_reserved_guard *g,uint64_t root,struct vmm_physical_span aperture) {
#ifdef SRVROS_INTEL_GT_PRESENT
 if(page_control.start && page_control.rounds<2) {
  ++bank_slot_checks;
  if(!strcmp(bootstrap_mode,"bank-cost"))ticks+=fault_at;
 }
#endif
 return vmm_reserved_guard_io_page_held(g,root,0xb3003000) && aperture.physical==0xb3040000 && aperture.pages==1536 &&
   !(gpu_command==7 && bcommands==2 && bf("boot-surface-reopen",1));
}
bool vmm_reserved_guard_exclude_io_range(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,unsigned n) {
#ifdef SRVROS_INTEL_GT_PAGE
#ifdef SRVROS_INTEL_GT_SCANOUT
 if(page==NATIVE_TABLE) {
  assert(n==3 && !model_excluded && host_widi_held);
  return model_excluded=true;
 }
#endif
 if(page==GT_RENDER_TABLE) {
  assert(n==1 && !render_table && render_leaf && host_widi_held && gpu_command==7);
  if(bf("page-render-table",1))return false;
  return render_table=true;
 }
#endif
 if(page==0xb4001000ull || page==0x8b820000ull) {
  assert(vmm_reserved_guard_io_page_held(g,root,0xb3003000) && host_command_backing_held &&
         gpu_command==7 && n==1 && host_driver_exclusions==(unsigned)(page==0x8b820000ull));
  if(bf("driver-aperture-alias",1+host_driver_exclusions))return false;
  ++host_driver_exclusions;return true;
 }
 if(page==GT_FIRMWARE_COMMAND_PHYS) {
  assert(vmm_reserved_guard_io_page_held(g,root,0xb3003000) && host_widi_count==3 &&
         !host_command_backing_held && n==GT_COMMAND_PAGES && gpu_command==7);
  if(bf("firmware-command-alias",1))return false;
  host_command_backing_held=true;return true;
 }
 assert(vmm_reserved_guard_io_page_held(g,root,0xb3003000) && host_widi_count<3 &&
        n==1 && page==host_widi_pages[host_widi_count] && gpu_command==7);
 if(bf("widi-alias",1+host_widi_count))return false;
 ++host_widi_count;return true;
}
static bool peer_protected(uint64_t page) {
 for(unsigned i=0;i<host_port_pins;i++)
  if(page==result.mmio_base+wake_pages[3+i])
   return (model_engine_ro&(1u<<i)) && !bf("peer-port",i+1) && !(gpu_command==7 && bf("peer-reopened",i+1));
 return false;
}
bool vmm_reserved_guard_readonly_registers_held(const struct vmm_reserved_guard *g,uint64_t root,const uint64_t *pages,unsigned count) {
 if(!vmm_reserved_guard_io_page_held(g,root,0xb3003000) || !intel_display_test_context_wp() || (count!=4 && count!=5))return false;
 for(unsigned i=0;i<count;i++)if(!peer_protected(pages[i]))return false;
 return true;
}
bool vmm_reserved_guard_excludes_io_page(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page) {
 if(!vmm_reserved_guard_io_page_held(g,root,0xb3003000))return false;
#ifdef SRVROS_INTEL_GT_PAGE
#ifdef SRVROS_INTEL_GT_SCANOUT
 if(page>=NATIVE_TABLE && page<NATIVE_TABLE+3*4096)return model_excluded;
#endif
 if(page==GT_RENDER_TABLE)return render_table;
#endif
 if(page==0xb4001000ull || page==0x8b820000ull)
  return host_driver_exclusions>(unsigned)(page==0x8b820000ull);
 for(unsigned i=0;i<host_widi_count;i++)
  if(page==host_widi_pages[i])return true;
 return false;
}
bool vmm_reserved_guard_close(struct vmm_reserved_guard *g,struct vmm_alias_inventory *out,
                             struct vmm_unmapped_detail *detail) {
 (void)detail;
 assert(g->object==g && host_widi_held && host_widi_count==3 && host_command_backing_held && out && independent_reopened &&
        host_driver_exclusions==2 &&
        gpu_command==7 && bcommands==2 && gt_bootstrap_native.pci_samples==4);
 if(bf("widi-retire",1))return false;
 host_widi_held=false;host_command_backing_held=false;return true;
}
static void intel_display_test_backing_access(void) {
 if(slot_backing.checks && bf("backing-content",slot_backing.checks))test_backing_page[511]^=1;
}
static void intel_display_test_bootstrap_smi_cpuid(uint32_t leaf,uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d) {
#ifdef SRVROS_INTEL_GT_PRESENT
 if(!wake_irq) {
  assert(display_access_allowed() && !wake_writes);
 } else
#endif
 assert(wake_irq && !display_access_allowed());
 if(!leaf) {
  *a=bf("smi-no-leaf",1)?0:1;*b=bf("smi-vendor",1)?0:0x756e6547;
  *c=0x6c65746e;*d=0x49656e69;
 } else {
  assert(leaf==1);
  *a=bf("smi-model",1)?0x406e3:0x306d4;*b=bf("smi-cpu",1)?1u<<24:0;
  *c=bf("smi-hypervisor",1)?1u<<31:0;*d=bf("smi-no-msr",1)?0:1u<<5;
 }
}
static uint32_t intel_display_test_bootstrap_smi_count(unsigned point) {
#ifdef SRVROS_AIR71_BCS_IDLE
 if(point==BOOT_SMI_START && ring_native.result.store_calls && !strcmp(bootstrap_mode,"ring-smi"))
  return air_boot.seed_smi+1;
#endif
#ifdef SRVROS_INTEL_GT_RING_CHECK
 if(point==BOOT_SMI_START && !strcmp(bootstrap_mode,"ring-smi"))return air_boot.seed_smi+1;
#endif
#ifdef SRVROS_INTEL_GT_PRESENT
 if(point==BOOT_SMI_TRANSLATION && dma_writes && bf("peer-smi",dma_writes))
  return bootstrap_smi.first+1;
 if(!wake_irq) {
  assert(display_access_allowed() && !wake_writes);
  assert(point==BOOT_SMI_START);return air_boot.seed_smi;
 } else
#endif
 assert(wake_irq && !display_access_allowed());
#ifdef SRVROS_INTEL_GT_PAGE
 if(render_smi)return bootstrap_smi.first+1;
#endif
 if(point==BOOT_SMI_PIPE && boot_page_preflight.sampling)
  return bootstrap_smi.first+bf("boot-page-smi",boot_page_preflight.stage);
 if(point==BOOT_SMI_PIPE)return bootstrap_smi.first+(gpu_command==7 && bf("pipe-writer-smi",1));
 if(point==BOOT_SMI_PARK)
  return bootstrap_smi.first + (bf("park-smi",air_park.smi_checks) ||
   (!strcmp(bootstrap_mode,"park-cold-vcs1-edge-smi") && model_edge_reads) ||
   (!strcmp(bootstrap_mode,"park-cold-window-smi") && air_park.cold_attempts==2) ||
   (model_park_drain_writes && park_drain.drain.p.state==VTD_DRAIN_POLLING &&
    bf("park-cold-vcs1-upper-drain-smi", 1)));
 assert(point>=BOOT_SMI_START && point<=BOOT_SMI_END);
 unsigned sample=bootstrap_smi.reads+1;
 if(!strcmp(bootstrap_mode,"smi-wrap"))return bf("smi-wrap",sample)?0:UINT32_MAX;
 return bf("smi-count",sample)?14:13;
}
#endif
static void intel_display_test_bootstrap_boundary(void) {
 ++boundaries;
#ifdef SRVROS_INTEL_GT_PRESENT
 if(gt_device.peer.state==INTEL_PEER_DMA_TRANSITION ||
    seed_dma.control.state==INTEL_PEER_DMA_TRANSITION) {
  ++peer_audits;
  if(!strcmp(bootstrap_mode,"peer-cost"))ticks+=fault_at;
  if(!strcmp(bootstrap_mode,"peer-expire"))ticks+=BDW_BOOT_PHASE_US+1;
 }
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
 if(boot_driver_slot_serial && gt_bootstrap_native.command_writes==1 &&
    !gt_bootstrap_native.reset.object && bf("driver-reservation-lost",1)) ++boot_driver_slot.serial;
#endif
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
 if(gt_memory.d.state==2) {
  ++memory_late_boundaries;
  if(bf("memory-late-child",memory_late_boundaries))gt_bootstrap_native.memory_child=&gt_memory;
  if(bf("memory-late-core",memory_late_boundaries))gt_memory.vtd.p.reads++;
  if(bf("memory-late-alias",memory_late_boundaries))gt_memory.d.alias[0].pat_index++;
  if(bf("memory-late-post",memory_late_boundaries))gt_memory.post.words[0][0][0]^=8;
 }
#endif
 if(gt_bootstrap_native.reset.stage<=BDW_BOOT_FAULT && !phase_points[gt_bootstrap_native.reset.stage])
  phase_points[gt_bootstrap_native.reset.stage]=boundaries;
 assert(wake_irq && !display_access_allowed());
#ifdef SRVROS_INTEL_GT_ARENA
 assert(hda_command==2 || (hit && !strcmp(bootstrap_mode,"command-hda")));
#else
 assert(hda_command==2);
#endif
 if(!strcmp(bootstrap_mode,"maintain-slow"))ticks+=130;
 if(!strcmp(bootstrap_mode,"seconds-slow"))ticks+=1000;
 if(!strcmp(bootstrap_mode,"practical-slow"))ticks+=175;
 if(bf("zero",boundaries))ticks=UINT64_MAX;
 if(bf("back",boundaries))ticks=gt_bootstrap_native.last-2;
 if(bf("over",boundaries))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US;
 if(bf("root",boundaries))gt_bootstrap_native.root^=4096;
 if(bf("epoch",boundaries))gt_bootstrap_native.g->engine_epoch++;
 if(bf("borrow",boundaries))gt_bootstrap_native.g->dependents=NULL;
 if(bf("source",boundaries))gt_bootstrap_native.source.binding.sequence++;
 if(bf("registration",boundaries))gt_bootstrap_native.reset.registered=false;
 if(bf("request",boundaries))wake_request|=2;
 if(bf("hda",boundaries))hda_command=6;
 if(bf("alias",boundaries))pa[index_of(WAKE_VA+14*4096)]^=4096;
 if(bf("final-fence",boundaries))gt_bootstrap_native.reset.fence_final[0]^=1;
 if(bootstrap_parent()) {
  unsigned attempts=gt_bootstrap_native.g->write_attempts;
  assert(!intel_gt_access_close(gt_bootstrap_native.g));
  assert(attempts==gt_bootstrap_native.g->write_attempts);
 }
}
static bool intel_display_test_bootstrap_cache(struct x86_cache_snapshot *out) {
 assert(wake_irq);++bcache;
 *out=(struct x86_cache_snapshot){.cpu={{0x756e6547,0x49656e69,0x6c65746e},0x306d4,0x91000,39,0x80050033},
 .pat=0x0007040600070406ull,.cap=0x400,.def_type=0x800,.status=CACHE_OBSERVED,.reads=6,
 .begin_us=ticks,.end_us=ticks+1};ticks++;
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
 if(!strcmp(bootstrap_mode,"memory-cache-layout")
#ifdef SRVROS_INTEL_GT_ARENA
 || true
#endif
 ) {
  out->cap=0x501;out->count=1;out->fixed_count=11;out->reads=19;
  out->base[0]=6;out->mask[0]=0x7fc0000800ull;
  for(unsigned i=0;i<11;i++)out->fixed[i]=0x0606060606060606ull;
 }
#endif
 if(bf("cache-change",bcache))out->pat^=1;
 return !bf("cache",bcache);
}
static bool intel_display_test_bootstrap_alias(unsigned i,uint64_t physical,struct vmm_alias_observation *out,struct vmm_range_observation *range) {
 ++balias;uint64_t actual=0;
 if(gt_bootstrap_native.root!=0x1000)return false;
 if(!vmm_virt_to_phys_in_space(0x1000,WAKE_VA+4096*i,&actual) || actual!=physical || bf("walk",balias))return false;
 bool writable=i==0 || (i>=3 && i<=7) || i==9 || i==14;
#ifdef SRVROS_INTEL_GT_RING_CHECK
 writable=i==0 || i==7;
#elif defined(SRVROS_INTEL_GT_ENTRY_CHECK)
 writable=i==0;
#endif
#if defined(SRVROS_INTEL_BCS_CONTEXT) || defined(SRVROS_INTEL_GT_FLUSH)
 if(i>=3 && i<=7 && (model_engine_ro & (1u<<(i-3))))writable=false;
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
 if(i==PIPE_WRITER_SLOT)writable=model_pipe_writable;
#endif
 *out=(struct vmm_alias_observation){1,1,2,writable,0,1,1};*range=(struct vmm_range_observation){0};
 if(bf("user-alias",balias))out->user=1;
 if(bf("exec-alias",balias))out->no_execute=0;
 if(bf("wc-alias",balias))out->pat_index=1;
 if(bf("read-only",balias))out->writable^=1;
 return true;
}
static uint32_t bootstrap_model_config(unsigned off) {
 switch(off) {
 case 0:return 0x16268086;case 4:return 0x00900000|gpu_command;case 8:return 0x03000009;
 case 0x2c:return FIX_SUBSYSTEM;case 0x34:return 0x90;case 0x90:return 0xd005;
 case 0xd0:return 0x0022a401;case 0xa4:return 0x03060013;
 case 0xa8:return 0;
 default:assert(false);return UINT32_MAX;
 }
}
/* Fault only authoritative native reads; legacy optional capability traversal
 * has its own existing regression coverage. */
static uint32_t intel_display_test_bootstrap_config(unsigned off) {
 ++bpci;
 if(!first_native_pci)first_native_pci=bpci;
 if(bf("pci-float",bpci))return UINT32_MAX;
 if(off==0xa8 && bf("pending",bpci))return 256;
 return bootstrap_model_config(off);
}
static uint32_t intel_display_test_bootstrap_legacy_config(unsigned off) {
 if(gt_bootstrap_native.complete && off==4 && bf("outer-pci",1))return UINT32_MAX;
 return bootstrap_model_config(off);
}
static bool intel_display_test_bootstrap_command(unsigned value) {
 ++bcommands;assert(bcommands<=2 && value==(bcommands==1?3u:7u));
 assert(bootstrap_parent() && hda_command==2 && wake_irq && !display_access_allowed());
#ifdef SRVROS_INTEL_GT_FLUSH
 assert(gt_slot_live() && !independent_returned && test_backing_allocated);
 if(value==7) {
#ifdef SRVROS_INTEL_GT_SCANOUT
  assert(native.preflight_pages==FIX_PAGES && !page_pair && gt_page.retired==0 &&
         page_maps==1 && page_traffic.count==2 && page_control.rounds==2 && !native.stores);
#endif
  if(intel_display_test_pipe_writer_trial())assert(host_pipe_writer==&pipe_writer && pipe_writer.stage==3);
  const struct intel_bdw_gt_bootstrap *reset=&gt_bootstrap_native.reset;
  assert(reset->binding.blitter_port_owner==&slot_backing);
  assert(intel_bdw_bcs_port_held(reset->binding.blitter_port_owner));
  assert(intel_bdw_reset_epoch_live(reset,&gt_bootstrap_native.post));
 }
 assert(!intel_bdw_bcs_port_claim(&gpu_command) && !intel_bdw_bcs_port_release(&gpu_command));
 struct scanout_interval competing={0};
 assert(!scanout_interval_claim(&competing,result.mmio_base,window_result.aperture_base,
   window_result.aperture_bytes,window_result.endpoint.fence_end,(struct scanout_space_range){GT_SECOND_SLOT,1}));
#endif
 if(value==7)assert(gt_bootstrap_native.reset.complete && gt_bootstrap_native.post_bound && !gt_bootstrap_native.reset.registered);
 if(bf("command-none",bcommands))return false;
 gpu_command=value;
 return !bf("command-unknown",bcommands);
}
static bool intel_display_test_bootstrap_read(uint32_t offset,uint32_t *out) {
 ++breads;assert(gpu_command==3 && bootstrap_parent());
 if(bf("read",breads))return false;
 if(offset==BDW_BOOT_GDRST)*out=bf("reset-stuck",breads)?1:0;
 else if(offset>=BDW_BOOT_FENCE_BASE) {
  unsigned n=(offset-BDW_BOOT_FENCE_BASE)/8;
  *out=(uint32_t)(fences[n]>>((offset&4)?32:0));
  if(n==0 && !(offset&4) && restore_step==1){assert(!*out);restore_step=2;}
  else if(n==0 && !(offset&4) && restore_step==4){assert(*out==1);restore_step=5;}
 } else {
  unsigned n=0;while(n<5 && bootstrap_controls[n]!=offset)n++;assert(n<5);*out=control[n];
 }
 if(bf("float",breads))*out=UINT32_MAX;
 if(bf("foreign",breads))*out^=16;
 if(bf("read-over",breads))ticks+=INTEL_DIAGNOSTIC_PREPARE_US+1;
 return true;
}
static enum intel_gt_write intel_display_test_bootstrap_write(uint32_t offset,uint32_t value) {
 ++bwrites;assert(gpu_command==3 && bootstrap_parent() && wake_irq && hda_command==2 && !display_access_allowed());
 if(bf("write-none",bwrites))return GT_WRITE_NONE;
 if(offset==BDW_BOOT_GDRST) {
#ifdef SRVROS_INTEL_GT_SEED_DMA
  assert(dma_enabled && dma_root==0x410000 && dma_writes==7 && device_issued && device_alias && device_writer);
#endif
  assert(value==1 && ++pulses<=2 && gt_bootstrap_native.epoch_calls==1);
  assert(gt_bootstrap_native.g->engine_epoch==gt_bootstrap_native.epoch+1);
  if(pulses==1)for(unsigned i=0;i<5;i++)assert(control[i]==3);
#ifdef SRVROS_INTEL_GT_FLUSH
  assert(parser_stopped && bcs_stop.at_reset==0x300);
#endif
  for(unsigned i=0;i<5;i++)control[i]=0;
  ring_ctl=0;
  if(!preserve_fences)for(unsigned i=0;i<32;i++)fences[i]=0;
 } else if(offset>=BDW_BOOT_FENCE_BASE) {
  assert(!preserve_fences && pulses==2);
  unsigned n=(offset-BDW_BOOT_FENCE_BASE)/8;assert(n==0);
  if(!(offset&4) && !restore_step){assert(!value);restore_step=1;}
  else if(offset&4){assert(restore_step==2 && value==(FIX_FENCE>>32));restore_step=3;}
  else {assert(restore_step==3 && value==1);restore_step=4;}
  if(offset&4)fences[n]=(fences[n]&UINT32_MAX)|((uint64_t)value<<32);
  else fences[n]=(fences[n]&0xffffffff00000000ull)|value;
 } else {
  unsigned n=0;while(n<5 && bootstrap_controls[n]!=offset)n++;assert(n<5);
  if(value==0x10001){assert(!pulses && !control[n] && n==gt_bootstrap_native.issued);control[n]=3;}
  else {assert(value==0x10000 && pulses==2 && n==4-gt_bootstrap_native.reset.cancelled);control[n]=0;}
 }
 if(bf("write-unknown",bwrites))return GT_WRITE_UNCERTAIN;
 if(bf("write-over",bwrites))ticks+=INTEL_DIAGNOSTIC_PREPARE_US+1;
 return GT_WRITE_DONE;
}
static bool intel_display_test_bootstrap_display(unsigned p,unsigned i,uint32_t *out) {
 ++bdisplay;assert(p<3 && i<13 && bootstrap_parent());
 *out=(!p && !i)?FIX_PLANE:0;
#ifdef SRVROS_INTEL_GT_PRESENT
 if(!p && i==3 && !strcmp(bootstrap_mode,"primary-stereo"))*out=4096;
#endif
 if(bf("display-change",bdisplay))*out^=1;
 if(bf("display-float",bdisplay))*out=UINT32_MAX;
 return !bf("display-read",bdisplay);
}
static bool intel_display_test_bootstrap_expected(void) {
#ifdef SRVROS_AIR72_HOME_RC6
 bool control=!strcmp(bootstrap_mode,"power-control");
 wake_cmd.cmdline=control
   ? "srvros.storage=ram srvros.workspace-volume=37d8c5d0 srvros.desktop-release=0123456789abcdef "
     "srvros.desktop=session srvros.trackpad=gestures srvros.laptop-services=brightness srvros.audio=hda "
     "srvros.sensors=cpu srvros.smc=read-only srvros.bcm4360=power"
   : "srvros.storage=ram srvros.workspace-volume=37d8c5d0 srvros.desktop-release=0123456789abcdef "
     "srvros.desktop=session srvros.trackpad=gestures srvros.laptop-services=brightness srvros.audio=hda "
     "srvros.sensors=cpu srvros.smc=read-only srvros.bcm4360=desktop";
 return strcmp(bootstrap_mode,"rc6-lost")!=0;
#endif
#ifdef SRVROS_INTEL_GT_PRESENT
 if(!strncmp(bootstrap_mode,"aux-",4))return false;
 if(!strcmp(bootstrap_mode,"peer-cost") || !strcmp(bootstrap_mode,"bank-cost") ||
    !strcmp(bootstrap_mode,"bank-census-cost"))return true;
 if(model_crc_refusal())return true;
#endif
#ifdef SRVROS_INTEL_GT_WAKE_ONLY
#ifdef SRVROS_INTEL_GT_ENTRY_CHECK
#ifdef SRVROS_INTEL_GT_RING_CHECK
 if(!strncmp(bootstrap_mode,"ring-",5)) {
  engine_mode=bootstrap_mode;
  return !strcmp(bootstrap_mode,"ring-zero") || !strcmp(bootstrap_mode,"ring-busy:1") ||
         !strcmp(bootstrap_mode,"ring-store-none") || !strcmp(bootstrap_mode,"ring-smi");
 }
#endif
 if(!strcmp(bootstrap_mode,"display-change"))return true;
 if(!strncmp(bootstrap_mode,"range-",6))
  return strcmp(bootstrap_mode,"range-map-retained") && strcmp(bootstrap_mode,"range-unmap") &&
   strcmp(bootstrap_mode,"range-clock");
#endif
#ifdef AIR71_IDLE_CENSUS
 traffic_fault=!strcmp(bootstrap_mode,"traffic-fault");
#ifdef SRVROS_AIR71_VCS1
#ifdef SRVROS_AIR71_BCS_IDLE
 if(!ring_fixture_air)ring_ctl=0;
 if(!strncmp(bootstrap_mode,"ring-",5))engine_mode=bootstrap_mode;
#else
 if(strcmp(bootstrap_mode,"timer-engine")) ring_ctl=0;
#endif
#ifdef SRVROS_AIR71_PCH
 if(!strncmp(bootstrap_mode,"origin-",7))engine_mode=bootstrap_mode;
#endif
#endif
#ifndef SRVROS_AIR71_VCS1
 if(traffic_fault)return true;
#endif
#endif
 wake_cache_fail=!strcmp(bootstrap_mode,"wake-cache");
 wake_map_fail=!strcmp(bootstrap_mode,"wake-map");
 wake_retire_fail=!strcmp(bootstrap_mode,"wake-retire");
 wake_uncertain=!strcmp(bootstrap_mode,"wake-uncertain");
 wake_no_ack=!strcmp(bootstrap_mode,"wake-no-ack");
 wake_fw_after=!strcmp(bootstrap_mode,"wake-fw-after");
 if(!strcmp(bootstrap_mode,"wake-recipe"))wake_cmd.cmdline="srvros.intel-wake=trial";
 if(!strcmp(bootstrap_mode,"wake-loader"))wake_loader.version="unknown";
 if(!strcmp(bootstrap_mode,"wake-efi"))wake_firmware.firmware_type=1;
 return !strcmp(bootstrap_mode,"pass");
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
 if(!strcmp(bootstrap_mode,"pipe-writer") || !strcmp(bootstrap_mode,"boot-page-valid") ||
    !strcmp(bootstrap_mode,"driver-page-occupied") || !strcmp(bootstrap_mode,"driver-traffic-read") ||
    !strcmp(bootstrap_mode,"driver-traffic-vecs-ack") || !strcmp(bootstrap_mode,"driver-page-framebuffer") ||
    !strcmp(bootstrap_mode,"driver-reopen-pte") || !strcmp(bootstrap_mode,"boot-command-reopen-drift") ||
    !strcmp(bootstrap_mode,"driver-before-reset-mismatch") ||
    !strcmp(bootstrap_mode,"driver-traffic-unowned-block") ||
    !strcmp(bootstrap_mode,"arbiter-busy") || !strcmp(bootstrap_mode,"arbiter-unavailable") ||
    !strncmp(bootstrap_mode,"reader-reopen-",14))return true;
 if(!strcmp(bootstrap_mode,"park-ack") || !strcmp(bootstrap_mode,"park-late-ack") ||
    !strcmp(bootstrap_mode,"park-rc1e") || !strcmp(bootstrap_mode,"park-rc1e-ack") ||
    !strcmp(bootstrap_mode,"park-rc1e-stale-closed") || !strcmp(bootstrap_mode,"park-rc1e-l3-before-engines") ||
    !strcmp(bootstrap_mode,"park-cold") || !strcmp(bootstrap_mode,"park-cold-cost") ||
    !strcmp(bootstrap_mode,"park-cold-vcs1") || !strcmp(bootstrap_mode,"park-cold-vcs1-edge") ||
    !strcmp(bootstrap_mode,"park-cold-vcs1-upper") || !strcmp(bootstrap_mode,"park-cold-vcs1-upper-wake") ||
    !strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain") ||
    !strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-awake") ||
    !strcmp(bootstrap_mode,"flush-quiet") || !strcmp(bootstrap_mode,"flush-stale") ||
    !strcmp(bootstrap_mode,"flush-chatter") || !strcmp(bootstrap_mode,"flush-latched"))return true;
#endif
#ifdef SRVROS_INTEL_GT_AUX
 if(!strcmp(bootstrap_mode,"aux-vga-active") || !strcmp(bootstrap_mode,"aux-fbc-active") ||
    !strcmp(bootstrap_mode,"aux-fbc-segment") || !strcmp(bootstrap_mode,"aux-psr-enable") ||
    !strcmp(bootstrap_mode,"aux-psr-state") || !strcmp(bootstrap_mode,"aux-route") ||
    !strcmp(bootstrap_mode,"aux-drift"))return true;
#endif
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
 if(!strcmp(bootstrap_mode,"memory-cache-layout"))return true;
#endif
 return !strcmp(bootstrap_mode,"pass") || !strcmp(bootstrap_mode,"preserved") || !strcmp(bootstrap_mode,"maintain-slow") || !strcmp(bootstrap_mode,"seconds-slow") || !strcmp(bootstrap_mode,"practical-slow");}
static bool intel_display_test_bootstrap_clock(uint64_t *out) {
#ifdef SRVROS_INTEL_GT_FLUSH
 if(!strcmp(bootstrap_mode,"park-cold-sample-over") && air_park.cold_attempts==1 &&
    air_park.cold_timing[0].failure==PARK_RC6_CLOSE &&
    ticks<=air_park.poll_origin_us+BDW_TRAFFIC_BLOCK_US) {
  *out=(ticks=air_park.poll_origin_us+BDW_TRAFFIC_BLOCK_US+1);
  return true;
 }
 if(!strcmp(bootstrap_mode,"park-cold-release-late") && air_park.owner && air_park.adapter->park_releasing &&
    air_park.owner->idle_release.ack_us && !air_park.owner->idle_release.guard_exit_us &&
    ticks-air_park.owner->idle_release.ack_us<BDW_TRAFFIC_BLOCK_US) {
  *out=(ticks+=BDW_TRAFFIC_BLOCK_US);
  return true;
 }
#endif
 if(!gt_bootstrap_native.returned || gt_bootstrap_native.complete || hit)return false;
 if(bf("return-zero",1))*out=0;
 else if(bf("return-back",1))*out=gt_bootstrap_native.last-1;
 else if(bf("return-over",1))*out=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US+1;
 else return false;
 return true;
}
static void intel_display_test_bootstrap_final_boundary(void) {
 assert(gt_bootstrap_native.returned && !gt_bootstrap_native.borrow.active && gt_bootstrap_native.g->pinned);
 if(bf("final-zero",1))ticks=UINT64_MAX;
 if(bf("final-back",1))ticks=gt_bootstrap_native.last-2;
 if(bf("final-over",1))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US;
 if(bf("final-epoch",1))gt_bootstrap_native.g->engine_epoch++;
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
 if(bf("final-memory-child",1))gt_bootstrap_native.memory_child=&gt_memory;
 if(bf("final-memory-core",1))gt_memory.vtd.p.reads++;
#endif
}
static void intel_display_test_bootstrap_maintain_boundary(unsigned phase) {
 struct intel_gt_access *g=gt_bootstrap_native.g;
 assert(phase<2 && g==joint.scope.gpu && g->engine_epoch==gt_bootstrap_native.epoch);
 if(!phase)assert(bootstrap_parent());
 assert(gt_bootstrap_native.reset.stage==BDW_BOOT_EPOCH && !gt_bootstrap_native.reset.write_attempts && !pulses);
 for(unsigned i=0;i<32;i++)assert(fences[i]==gt_bootstrap_native.reset.fence_before[i]);
 if(!phase) {
  if(bf("maintain-zero",1))ticks=UINT64_MAX;
  if(bf("maintain-back",1))ticks=g->last-2;
  if(bf("maintain-phase",1))ticks=g->last+GT_ACCESS_PHASE_US+1;
  if(bf("maintain-total",1))ticks=g->begin+GT_ACCESS_TOTAL_US+1;
  if(bf("maintain-request",1))wake_request|=2;
  if(bf("maintain-root",1))gt_bootstrap_native.root^=4096;
 } else {
  if(bf("maintain-after-clock",1))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US+1;
  if(bf("maintain-after-epoch",1))g->engine_epoch++;
  if(bf("maintain-after-borrow",1))g->dependents=NULL;
  if(bf("maintain-after-table",1))g->io.snapshot=NULL;
 }
}
static void intel_display_test_bootstrap_cost_boundary(unsigned phase) {
 assert(phase<5);++cost_calls;
 if(bf("cost-zero",cost_calls))ticks=UINT64_MAX;
 if(bf("cost-back",cost_calls))ticks=gt_bootstrap_native.last-2;
 if(bf("cost-over",cost_calls))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US;
}
static void intel_display_test_bootstrap_receipt_boundary(void) {
 ++receipt_calls;
 if(bf("ticket-empty",receipt_calls))bootstrap_admission.active=false;
 if(bf("ticket-samples",receipt_calls))bootstrap_admission.samples++;
 if(bf("ticket-clock",receipt_calls))bootstrap_admission.clock++;
 if(bf("ticket-proof",receipt_calls))bootstrap_admission.proofs++;
 if(bf("ticket-attempt",receipt_calls))bootstrap_admission.attempts++;
 if(bf("ticket-state",receipt_calls))gt_bootstrap_native.reset.index++;
 if(bf("ticket-zero",receipt_calls))ticks=UINT64_MAX;
 if(bf("ticket-back",receipt_calls))ticks=gt_bootstrap_native.last-2;
 if(bf("ticket-over",receipt_calls))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US;
 if(receipt_calls==1 && bf("ticket-byte",fault_at)) {
  assert(fault_at<sizeof(bootstrap_admission.bytes));bootstrap_admission.bytes[fault_at]^=1;
 }
}
static __attribute__((noinline)) void bootstrap_churn_stack(void) {
 volatile unsigned char bytes[65536];
 for(unsigned i=0;i<sizeof(bytes);i++)bytes[i]=(unsigned char)(i*19+7);
}
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
#include "test_intel_gt_memory_model.inc"
#endif
#ifdef SRVROS_INTEL_GT_ARENA
#include "test_intel_gt_arena_model.inc"
#ifdef SRVROS_INTEL_BCS_CONTEXT
static uint32_t intel_display_test_context_traffic(unsigned reg){
 static unsigned calls;
 static const unsigned offsets[]={0x40d0,0x12870,0x12878,0x1c870,0x1c878,0xa180};
 assert(model_engine_ro==31 && wake_irq && gpu_command==3 && calls<12);
 unsigned i=calls%6;assert(reg==offsets[i]);
 assert(bcs_context_native.pte_reads==(calls<6?0u:30u));
 if(cf("context-traffic",++calls))return UINT32_MAX;
 if(reg==0xa180)return 0xc5280000;
 return i?(0x01000000u*i+0x00010000u*((calls-1)/6)):0x805fu;
}
static bool intel_display_test_context_wp(void){
 static unsigned calls;
 return !cf("context-wp",++calls);
}
static bool intel_display_test_context_protect(unsigned slot,bool writable){
 static unsigned calls;
 assert(slot>=3 && slot<=7 && wake_irq && gpu_command==3);
 unsigned bit=1u<<(slot-3);
 assert(((model_engine_ro&bit)!=0)==writable);
 ++calls;
 if(cf("context-protect",calls))return false;
 if(cf("context-protect-noop",calls))return true;
 if(writable)model_engine_ro &= ~bit;else model_engine_ro |= bit;
 return true;
}
static bool intel_display_test_context_aliases(const struct vmm_alias_span *spans,unsigned count){
 unsigned n=bcs_context_native.alias_checks,first=(n%3)*2;
 assert(model_engine_ro==31 && count==(first==4?1u:2u));
 for(unsigned i=0;i<count;++i){
  unsigned slot=3+first+i;
  assert(spans[i].pages==1 && spans[i].physical==result.mmio_base+wake_pages[slot] &&
         spans[i].virtual_base==WAKE_VA+4096*slot);
 }
 return !cf("context-foreign-alias",n+1);
}
static bool intel_display_test_context_widi_absent(uint64_t physical){
 unsigned pass=bcs_context_native.widi_unmapped;
 assert(pass<2 && physical==result.mmio_base+0x14000 && wake_irq && model_engine_ro==31);
 assert(bcs_context_native.alias_checks==3*(pass+1) && bcs_context_native.pte_reads==15*pass);
 return !cf("context-widi-alias",pass+1);
}
static bool intel_display_test_context_pte(uint32_t offset,uint32_t *value){
 assert(offset<40 && !(offset&3) && wake_irq && gpu_command==3 && model_engine_ro==31);
 uint64_t entry=0x180000001ull+(offset/8)*4096;
 *value=(uint32_t)(entry>>((offset&4)*8));
 unsigned n=bcs_context_native.pte_reads+1;
 if(cf("context-live-drift",n))*value^=1;
 return !cf("context-live-read",n);
}
static unsigned context_boundaries;
static void intel_display_test_context_boundary(void) {
 ++context_boundaries;
 if(cf("context-content",context_boundaries))command_ram[1024]^=1;
 if(cf("context-ring",context_boundaries))command_ram[0]^=1;
 if(cf("context-hwsp",context_boundaries))command_ram[512]^=1;
 if(cf("context-completion",context_boundaries))command_ram[1536]^=1;
 if(cf("context-config",context_boundaries))bcs_context_native.config.nonce++;
 if(cf("context-physical",context_boundaries))bcs_context_native.physical+=4096;
 if(cf("context-root",context_boundaries))bcs_context_native.root+=4096;
 if(cf("context-descriptor",context_boundaries))bcs_context_native.descriptor^=1;
 struct scanout_interval competing;
 assert(!scanout_interval_claim(&competing,result.mmio_base,window_result.aperture_base,
  window_result.aperture_bytes,window_result.endpoint.fence_end,command_slots));
 assert(scanout_interval_claim(&competing,result.mmio_base,window_result.aperture_base,
  window_result.aperture_bytes,window_result.endpoint.fence_end,(struct scanout_space_range){INTEL_WINDOW_FIRST,1}));
 scanout_interval_release(&competing);
 if(cf("context-target-alias",context_boundaries))
  window_result.sample[0].entry[4]=window_result.sample[1].entry[4]=window_result.sample[0].entry[0];
 if(cf("context-pte-drift",context_boundaries))window_result.sample[1].entry[2]^=4096;
 if(cf("context-cpu-alias",context_boundaries))
  window_result.sample[0].entry[3]=window_result.sample[1].entry[3]=command_native.owner.physical|1;
 if(cf("context-lost-slots",context_boundaries))scanout_interval_release(&bcs_context_native.slots);
 if(cf("context-count",context_boundaries))bcs_context_native.verified++;
}
#endif

#endif
#ifdef SRVROS_INTEL_GT_RANGE
static uint64_t range_pa;
static unsigned range_maps,range_reads,range_unmaps,range_aliases;
#ifdef SRVROS_INTEL_GT_PRIMARY
static unsigned primary_reads,primary_maps,primary_unmaps,primary_aliases;
#endif
#ifdef SRVROS_INTEL_GT_AUX
static unsigned aux_reads,aux_maps,aux_unmaps,aux_aliases;
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
static unsigned model_bank_maps;
static uint32_t model_selector = 0x10000008;
static bool intel_display_test_bank_map(unsigned i, bool create) {
 assert(gt_bank_live() && i < 2 && !!(model_bank_maps & (1u<<i)) != create);
 if(bf("bank-map", create ? i+1 : 4-i)) return false;
 model_bank_maps ^= 1u << i;
 return true;
}
static bool intel_display_test_bank_aliases(void) {
 static unsigned calls;
 return model_bank_maps == 3 && !bf("bank-alias", ++calls);
}
static void intel_display_test_bank_write(uint32_t target) {
 assert(model_bank_maps==3 && gt_bank_live() && !((target ^ model_selector) & ~(15u<<24)));
#ifdef SRVROS_INTEL_GT_PAGE
 if(page_steering) {
  assert(page_selector);
  if(!bf("page-steer",page_control.writes))model_selector=target;
  return;
 }
#endif
 if(!bf("bank-post",gt_banks.writes)) model_selector=target;
}
static uint32_t intel_display_test_bank_read(unsigned offset) {
 assert(model_bank_maps==3 && gt_bank_live());
 unsigned i=(model_selector>>24)&15u;
 if(offset==GT_L3_SELECTOR) {
#ifdef SRVROS_INTEL_GT_PRESENT
  if(page_steering && page_control.phase && bf("page-selector-drift",1)) return model_selector^0x1000000;
#endif
  if(gt_banks.banks==7 && i==7 && bf("bank-foreign",1)) model_selector ^= 1u<<28;
  return model_selector;
 }
#ifdef SRVROS_INTEL_GT_SEED_DMA
 if(offset==0xb128) {
  assert(i<8);
  unsigned phase=page_steering?1+page_control.phase:0;
  if(bf("device-fill-invalid",8*phase+i+1))return UINT32_MAX;
  if(!phase)return (i&1)?0x80000000:0;
  return bf("device-fill-new",8*(phase-1)+i+1)?0x80000000:0;
 }
#endif
 assert(i<8 && (offset==GT_L3_PIPE || offset==GT_L3_PM));
#ifdef SRVROS_INTEL_GT_PAGE
 if(page_steering) {
  if(offset==GT_L3_PM)return bf("page-narrow",1+8*page_control.phase+i) ? 16 : 1;
  if(bf("page-pipe-config",i+1))return 0x40600000;
  return 0x40400000u ^ (page_control.phase && bf("page-policy",i+1));
 }
 if(offset==GT_L3_PM)return bf("page-pm-before",i+1)?0:1;
 return bf("page-pipe-before",i+1)?0x40600000:0x40400000;
#endif
 if(offset==GT_L3_PM && bf("bank-float",i+1)) return UINT32_MAX;
 return offset==GT_L3_PIPE ? (0x40400000u|i) : (1u|(i==7 ? 16u : 0));
}
static unsigned flush_reads,flush_maps,flush_unmaps,flush_aliases;
static uint32_t intel_display_test_gam_request(void) {
 assert(bootstrap_parent() && wake_irq && gpu_command==3 &&
        gt_bootstrap_native.reset.reset_attempts==gt_bootstrap_native.reset.reset_completed);
 if(!strcmp(bootstrap_mode,"flush-chatter"))return 0x5f | ((gt_request_trace.reads & 1u)<<8);
 if(gt_bootstrap_native.reset.reset_completed && !strcmp(bootstrap_mode,"flush-latched"))return 0x7fff;
 if(gt_bootstrap_native.reset.reset_completed)
  return gt_bootstrap_native.post_bound ? 0x5f : 0x7f5f;
 return gt_bootstrap_native.prepared==5 && strcmp(bootstrap_mode,"flush-quiet") ? 0 : 0x5f;
}
static bool flush_page(uint64_t pa) {
 return pa==0xc0008000 || pa==0xc0012000 || pa==0xc001c000 || pa==0xc0004000 || pa==0xc000a000;
}
#endif
static bool intel_display_test_range_translate(uint64_t *physical) {
 if(!range_pa)return false;
 *physical=range_pa;return true;
}
static bool intel_display_test_range_alias(struct vmm_alias_observation *out) {
#ifdef SRVROS_INTEL_GT_FLUSH
 if (air_park.active) {
  assert(range_pa==0xc0008000 && wake_ack && wake_irq);
  *out=(struct vmm_alias_observation){1,1,3,0,0,1,1};
  return true;
 }
#endif
 assert(bootstrap_parent() && range_pa && wake_irq && !display_access_allowed());
 *out=(struct vmm_alias_observation){1,1,3,0,0,1,1};
#ifdef SRVROS_INTEL_GT_FLUSH
 if(boot_surface_scan.reading)return true;
 if(boot_gpu_commands.reading)return true;
 if(boot_driver_initial.reading)return true;
 if(boot_driver_reopen.reading)return true;
 if(boot_page_preflight.sampling) {
  if(boot_driver_page.active ? (range_pa==0xc0820000 && bf("driver-page-alias",boot_driver_page.access.maps)) :
                              bf("boot-page-alias",boot_page_preflight.access.maps))out->writable=1;
  return true;
 }
 if(sampling_command_slots || gt_reopened.reading || gt_widi.reading || gt_widi.sampling || gt_prepare_trace.reading)return true;
 if(flush_page(range_pa)) {
  if(bf("flush-alias",++flush_aliases))out->writable=1;
  return true;
 }
#endif
#ifdef SRVROS_INTEL_GT_AUX
 if(gt_aux.active) {
  if(bf("aux-alias",++aux_aliases))out->writable=1;
  return true;
 }
#endif
#ifdef SRVROS_INTEL_GT_PRIMARY
 if(gt_range.completed==2) {
  if(bf("primary-alias",++primary_aliases))out->writable=1;
  return true;
 }
#endif
 if(bf("range-alias",++range_aliases))out->writable=1;
 return true;
}
static bool intel_display_test_range_map(uint64_t physical) {
#ifdef SRVROS_INTEL_GT_PAGE
 /* Mirror the kernel VMM's refusal of any second alias, including UC/RO. */
 if(host_widi_held)for(unsigned i=0;i<host_port_pins;i++)
  if(model_engine_pins[i].physical==physical) {
   fprintf(stderr,"duplicate pinned engine page %#llx at traffic sample %u, read %u\n",
           (unsigned long long)physical,gt_flush.samples+1,flush_reads+1);
   return false;
  }
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
 if(boot_surface_scan.reading) {
  assert(boot_surface_scan_live() && !range_pa && host_widi_held &&
         physical>=0xc0818000 && physical<0xc081c000);
  assert(gpu_command==(boot_surface_scan.phase==1?3u:7u));
  range_pa=physical;return true;
 }
 if(boot_driver_initial.reading) {
  assert(boot_driver_initial_live() && !range_pa && physical==0xc0820000 && gpu_command==7);
  struct scanout_interval competing={0};
  assert(!scanout_interval_claim(&competing,result.mmio_base,window_result.aperture_base,
      window_result.aperture_bytes,window_result.endpoint.fence_end,(struct scanout_space_range){BOOT_DRIVER_SLOT,1}));
  range_pa=physical;return true;
 }
 if(boot_gpu_commands.reading) {
  assert(boot_gpu_commands_live() && !range_pa && physical==0xc0880000 &&
     gpu_command==(boot_gpu_commands.phase?7:3) && model_engine_ro==(boot_gpu_commands.phase==2?0u:31u) && host_widi_held);
  range_pa=physical;return true;
 }
 if(boot_reader_reopen.active) {
  assert(boot_reader_reopen_live() && !range_pa && (physical==0xc0041000 ||
         physical==0xc0043000 || physical==0xc006f000 || physical==0xc007f000 ||
         physical==0xc0008000 || physical==0xc0004000));
  range_pa=physical;return true;
 }
 if(boot_driver_reopen.reading) {
  assert(boot_driver_reopen_live() && !range_pa && (physical==0xc0004000 || physical==0xc0008000 ||
         physical==0xc0820000 || physical==0xc0070000));
  range_pa=physical;return true;
 }
 if(boot_page_preflight.sampling) {
  assert(boot_page_preflight_live() && !range_pa && gpu_command==3 && model_engine_ro==31 && host_widi_held);
  if(boot_driver_page.active) {
   assert(physical==0xc0820000 || physical==0xc0004000 || physical==0xc0008000);
   if(physical==0xc0820000 && bf("driver-page-map",boot_driver_page.access.maps+1))return false;
   range_pa=physical;return true;
  }
  assert(physical==0xc0004000 || physical==0xc0008000 || physical==0xc0818000);
  if(bf("boot-page-map",boot_page_preflight.access.maps+1))return false;
  range_pa=physical;return true;
 }
 if (air_park.active) { assert(!range_pa && physical==0xc0008000 && wake_ack); range_pa=physical; return true; }
 if(sampling_command_slots) {
  assert(command_sampling_live() && physical==0xc0816000 && !range_pa);
  range_pa=physical;return true;
 }
 if(gt_reopened.reading) {
  assert(physical==0xc0818000 && !range_pa && gpu_command==7 && slot_reopened_live());
  range_pa=physical;return true;
 }
#endif
#ifdef SRVROS_INTEL_GT_SLOT
 if(gt_range.completed) {
  assert(gpu_command==3 && gt_slot_live());
  struct scanout_interval competing={0};
  assert(!scanout_interval_claim(&competing,result.mmio_base,window_result.aperture_base,
    window_result.aperture_bytes,window_result.endpoint.fence_end,(struct scanout_space_range){GT_RANGE_CANDIDATE,1}));
 }
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
 if(gt_widi.reading) {
  assert(!host_widi_held && slot_widi_preflight_live() && !range_pa && gpu_command==7 &&
         (physical==0xc0042000 || physical==0xc006e000 || physical==0xc0065000 || physical==0xc0045000));
  range_pa=physical;return true;
 }
 if(gt_widi.sampling){assert(gt_flush_live() && !range_pa && physical==0xc0008000);range_pa=physical;return true;}
 if(gt_prepare_trace.reading) {
  assert(gt_prepare_message_live() && !range_pa && (physical==0xc0004000 || physical==0xc0008000));
  range_pa=physical;return true;
 }
 if(flush_page(physical)) {
  assert(gt_flush_live() && !range_pa && wake_irq && gpu_command==3);
  if(bf("flush-map",++flush_maps))return false;
  range_pa=physical;
  return !bf("flush-map-retained",flush_maps);
 }
#endif
#ifdef SRVROS_INTEL_GT_AUX
 if(gt_aux.active) {
  assert(bootstrap_parent() && !range_pa && wake_irq && gpu_command==3);
  assert(physical==0xc0041000 || physical==0xc0043000 || physical==0xc006f000 || physical==0xc007f000);
  if(bf("aux-map",++aux_maps))return false;
  range_pa=physical;
  return !bf("aux-map-retained",aux_maps);
 }
#endif
#ifdef SRVROS_INTEL_GT_PRIMARY
 if(gt_range.completed==2) {
  assert(bootstrap_parent() && !range_pa && wake_irq && gpu_command==3);
  assert(physical==0xc0045000 || physical==0xc0060000 || physical==0xc0061000 || physical==0xc0062000);
  if(bf("primary-map",++primary_maps))return false;
  range_pa=physical;
  return !bf("primary-map-retained",primary_maps);
 }
#endif
 assert(bootstrap_parent() && !range_pa && wake_irq && (physical==0xc0802000 || physical==0xc0811000
#ifdef SRVROS_INTEL_GT_FLUSH
  || physical==0xc0818000
#if defined(SRVROS_INTEL_GT_ENTRY_CHECK) || defined(SRVROS_INTEL_GT_PRESENT)
  || physical==0xc0816000 || physical==0xc0820000 || (physical>=0xc0880000 && physical<=0xc0883000)
#endif
#endif
  ));
 if(bf("range-map",++range_maps))return false;
 range_pa=physical;return !bf("range-map-retained",range_maps);
}
static bool intel_display_test_range_read(uint32_t offset,uint32_t *out) {
 assert(bootstrap_parent() && range_pa==0xc0000000ull+(offset&~4095u));
 assert(gpu_command==(gt_range.completed?3:7));
 if(bf("range-read",++range_reads))return false;
 if(bf("range-clock",range_reads))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US+1;
 unsigned slot=(offset-0x800000)/8;
 assert((slot>=FIX_FIRST && slot<FIX_PAGES) || slot==8704
#ifdef SRVROS_INTEL_GT_FLUSH
  || (slot>=GT_SECOND_SLOT-1 && slot<=GT_SECOND_SLOT+1)
#if defined(SRVROS_INTEL_GT_ENTRY_CHECK) || defined(SRVROS_INTEL_GT_PRESENT)
  || (slot>=GT_COMMAND_FIRST && slot<GT_COMMAND_FIRST+GT_COMMAND_PAGES)
  || (slot>=BOOT_GPU_COMMAND_FIRST && slot<BOOT_GPU_COMMAND_FIRST+BOOT_RENDER_COUNT)
  || slot==BOOT_DRIVER_SLOT || (slot>=NATIVE_FIRST && slot<NATIVE_FIRST+FIX_PAGES)
#endif
#endif
 );
 uint64_t value=0x200000001ull+(uint64_t)slot*4096;
#ifdef SRVROS_INTEL_GT_PRIMARY
 value=0x8c001001ull+(uint64_t)slot*4096;
#ifdef SRVROS_INTEL_GT_FLUSH
 if(slot==(FIX_PAGES-1) && !(offset&4) && bf("inherited-tail-gap",1))value^=4096;
#endif
 if(slot==8704 && !strcmp(bootstrap_mode,"primary-physical-overlap")) {
  value=0x8c54d001;
  if(gt_range.completed)bf("primary-physical-overlap",1);
 }
#endif
#if defined(SRVROS_INTEL_GT_ENTRY_CHECK) || defined(SRVROS_INTEL_GT_PRESENT)
 if(slot>=BOOT_DRIVER_SLOT)value=NATIVE_DUMMY;
#endif
 /* Mutate the sampled DWORD, including either high read. */
 if(bf("range-drift",range_reads))value^=0x1000ull<<((offset&4)?32:0);
 if(bf("range-high",range_reads))value^=1ull<<44;
 *out=(uint32_t)(value>>((offset&4)?32:0));
 return true;
}
static bool intel_display_test_range_unmap(uint64_t *physical) {
#ifdef SRVROS_INTEL_GT_FLUSH
 if (air_park.active) { assert(range_pa==0xc0008000 && wake_ack); *physical=range_pa; range_pa=0; return true; }
#endif
 assert(bootstrap_parent() && range_pa);
#ifdef SRVROS_INTEL_GT_FLUSH
 if(boot_surface_scan.reading) {
  if(bf("boot-surface-pte-unmap",boot_surface_scan.phase+1))return false;
  *physical=range_pa;range_pa=0;return true;
 }
 if(boot_gpu_commands.reading){*physical=range_pa;range_pa=0;return true;}
 if(boot_driver_initial.reading){*physical=range_pa;range_pa=0;return true;}
 if(boot_page_preflight.sampling) {
  if(boot_driver_page.active ? (range_pa==0xc0820000 && bf("driver-page-unmap",boot_driver_page.access.maps)) :
                              bf("boot-page-unmap",boot_page_preflight.access.maps))return false;
  *physical=range_pa;range_pa=0;return true;
 }
 if(boot_driver_reopen.reading || sampling_command_slots || gt_reopened.reading || gt_widi.reading ||
    gt_widi.sampling || gt_prepare_trace.reading){*physical=range_pa;range_pa=0;return true;}
 if(flush_page(range_pa)) {
  if(bf("flush-unmap",++flush_unmaps))return false;
  *physical=range_pa;range_pa=0;return true;
 }
#endif
#ifdef SRVROS_INTEL_GT_AUX
 if(gt_aux.active) {
  if(bf("aux-unmap",++aux_unmaps))return false;
  *physical=range_pa;range_pa=0;return true;
 }
#endif
#ifdef SRVROS_INTEL_GT_PRIMARY
 if(gt_range.completed==2) {
  if(bf("primary-unmap",++primary_unmaps))return false;
  *physical=range_pa;range_pa=0;return true;
 }
#endif
 if(bf("range-unmap",++range_unmaps))return false;
 *physical=range_pa;range_pa=0;return true;
}
#endif
#ifdef SRVROS_INTEL_GT_PRIMARY
#ifdef SRVROS_INTEL_GT_FLUSH
static void test_queue_handoff_word(unsigned e, unsigned i, uint32_t *word) {
 if (!gt_bootstrap_native.post_bound || gt_bootstrap_native.pci_samples < 3) return;
 unsigned phase = gt_bootstrap_native.pci_samples - 3;
 if (i == 4 && bf(phase ? "queue-after" : "queue-before", e + 1)) *word ^= 1u << 4;
 if (i == 4 && !phase && boot_surface_scan.sample[1].complete &&
     bf("queue-before-store", e + 1)) *word ^= 1u << 4;
}
#endif
static bool intel_display_test_primary_read(uint32_t offset,uint32_t *out) {
 static const uint32_t reader_offsets[13]={0x180,0x19c,0x1ac,0x1b0,0x1bc,0x80,0x84,0xac,0x280,0x29c,0x2ac,0x2b0,0x2bc};
#ifdef SRVROS_INTEL_GT_FLUSH
 if(offset==0x40b0 || offset==0x4ac0) {
  assert(!range_pa && gt_flush_live() && (gt_flush.samples==1 || gt_flush.samples==2));
  *out=offset==0x40b0 ? 0xffffffefu : UINT32_MAX;
  if(offset==0x40b0 && bf("arbiter-busy",gt_flush.samples))*out&=~(1u<<8);
  if(bf("arbiter-unavailable",gt_flush.samples))*out=UINT32_MAX;
  return !bf("arbiter-read",gt_flush.samples);
 }
 if(boot_surface_scan.reading) {
  assert(range_pa==result.mmio_base+(offset&~4095u));
  unsigned index=(offset-0x800000u)/8;
  assert(index>=BDW_EXISTING_SLOT && index<BDW_EXISTING_SLOT+BDW_EXISTING_PAGES);
  *out=(offset&4u)?0:(uint32_t)((BDW_EXISTING_PHYSICAL+4096ull*(index-BDW_EXISTING_SLOT))|1);
  if(!(offset&4u) && index==BDW_EXISTING_SLOT+BDW_EXISTING_PAGES-1 &&
     bf("boot-surface-pte-tail",boot_surface_scan.phase+1))*out^=4096;
  return true;
 }
 if(boot_driver_initial.reading) {
  assert(boot_driver_initial_live() && boot_driver_register(offset) && range_pa==0xc0820000);
  *out=0;
  if(offset==BOOT_DRIVER_PTE) {
#ifdef SRVROS_INTEL_GT_PAGE
   *out=(uint32_t)backing.pte[0];
#endif
   if(bf("driver-page-framebuffer",1) || bf("driver-before-reset-mismatch",1)) *out=(uint32_t)backing.pte[0];
   if(bf("driver-page-occupied",1)) *out=0x8f107001;
  }
  return !bf("driver-before-reset-read",boot_driver_initial.access.reads+1);
 }
 if(boot_gpu_commands.reading) {
  assert(boot_gpu_commands_live() && boot_gpu_command_register(offset));
#ifdef SRVROS_INTEL_GT_SCANOUT
  if(!boot_gpu_commands.phase) {
   assert(page_selector && !page_steering && page_control.rounds==1 && gpu_command==3);
   unsigned word=1+boot_gpu_commands.access[0].reads;
   if(bf("page-vector-late",word))ticks+=BDW_BOOT_PHASE_US;
   if(bf("page-vector-loss",word))page_selector=false;
  }
#endif
#ifdef SRVROS_INTEL_GT_PAGE
  assert(!range_pa && render_leaf && render_table);
#else
  assert(range_pa==0xc0880000);
#endif
  *out=(offset&4u)?0:0x8c001001;
#ifdef SRVROS_INTEL_GT_PAGE
  if (!(offset&4) && bf("device-pte",1+(offset-BOOT_GPU_COMMAND_PTE)/8+32*boot_gpu_commands.phase))*out^=4096;
#endif
  if(offset==BOOT_GPU_COMMAND_PTE+8 && boot_gpu_commands.phase==1 && bf("boot-command-reopen-drift",1)) *out^=4096;
  return true;
 }
 if(boot_reader_reopen.active) {
  assert(boot_reader_reopen_live() && gpu_command==7 && model_engine_ro==31 && host_widi_held);
  *out=0;
  if(!range_pa) {
   unsigned pipe=(offset-0x70000)/4096;
   assert(pipe<3);
   for(unsigned i=0;i<13;i++)
    if((offset&4095u)==reader_offsets[i])*out=gt_primary.input.sample[1].reader[pipe][i];
   if(offset==0x72080 && bf("reader-reopen-cursor",1))*out^=7;
  } else {
   assert(boot_reader_reopen_register(offset) && range_pa==result.mmio_base+(offset&~4095u));
   for(unsigned i=0;i<AUX_WORDS;i++)
    if(offset==gt_aux_registers[i])*out=gt_aux.raw[1][i];
   for(unsigned i=0;i<5;i++)
    if(offset==boot_page_widi_regs[i])*out=boot_page_preflight.widi[1][i];
   if(offset==0x6f800 && bf("reader-reopen-psr",1))*out^=1u<<31;
   if(offset==0x4dc0 && bf("reader-reopen-translation",1))*out^=1;
  }
  return !bf("reader-reopen-read",boot_reader_reopen.access.reads+1);
 }
 if(boot_driver_reopen.reading) {
  assert(boot_driver_reopen_live() && gpu_command==7 && model_engine_ro==31 && host_widi_held);
  assert(range_pa==result.mmio_base+(offset&~4095u));
  switch(offset) {
  case 0x40d0: *out=0x7fff; break;
  case 0x8028: *out=0x7f; break;
  case 0x8014: *out=0x1f; break;
  case BOOT_DRIVER_PTE:
   *out=boot_driver_page.words[1][1] ^ (bf("driver-reopen-pte",1) ? 4096u : 0u);
   break;
  case BOOT_DRIVER_PTE + 4: *out=boot_driver_page.words[1][0]; break;
  case 0x70180: *out=gt_primary.input.sample[1].reader[0][0]; break;
  case 0x7019c: *out=gt_primary.input.sample[1].reader[0][1]; break;
  case 0x701ac: *out=gt_primary.input.sample[1].reader[0][2]; break;
  default: *out=0; break;
  }
  return true;
 }
 if(boot_page_preflight.sampling) {
  assert(boot_page_preflight_live() && gpu_command==3 && model_engine_ro==31 && host_widi_held);
#ifdef SRVROS_INTEL_GT_PAGE
  if(page_steering && (offset==0x138064 || offset==0x9120)) {
   assert(page_selector && page_bank_owner());
   *out=offset==0x9120 ? 3u<<25 : bf("page-power",page_control.phase+1) ? 1u : 3u;
   return true;
  }
#endif
#ifdef SRVROS_INTEL_GT_PAGE
#ifdef SRVROS_INTEL_GT_SCANOUT
  if(page_traffic.access.mapped || (offset==0x40d0 && page_control.rounds==1 && !page_steering)) {
   assert(page_selector && page_traffic_live());
   if(offset==0x40d0) {
    assert(!range_pa && !page_traffic.access.mapped && completion_mapping(gt_bootstrap_native.a,8));
    if(bf("page-request-loss",1+page_traffic.access.reads))page_selector=false;
   } else assert(range_pa==result.mmio_base+0x8000);
#else
  if(page_traffic.access.mapped) {
   assert(page_traffic_live() && range_pa==result.mmio_base+(offset&~4095u));
#endif
   unsigned i=page_traffic.access.reads+1;
   if(bf("page-message",i))return false;
   *out=offset==0x40d0 ? 0x7fff : offset==0x8028 ? 0x7f :
        offset==0x8014 ? 0x1f : offset==0x8040 ? 1 : 0;
   if(offset>=0x8000 && offset<=0x8010 && bf("page-engine-ack",1+5*page_traffic.count+(offset-0x8000)/4))*out|=32;
   if(offset==0x8108 && bf("page-reset-ack",page_traffic.count+1))*out|=1u<<10;
   if(offset==0x8038 && bf("page-pulse",page_traffic.count+1))*out=1;
   if(i%14==0 && bf("page-reopen",page_traffic.count+1))*out^=1;
   return true;
  }
#endif
  if(!range_pa) {
   switch(offset) {
   case BOOT_PAGE_MISC_CTRL0:
    *out=0xc5280000u;
    if (bf("boot-page-policy-float",boot_page_preflight.policy_samples+1)) *out=UINT32_MAX;
    if (bf("boot-page-policy-drift",boot_page_preflight.policy_samples+1)) *out^=1u<<25;
    return true;
   case 0x70040:
    if (bf("driver-close-phase",boot_page_preflight.stage))
        ticks += BDW_BOOT_PHASE_US;
    *out=boot_page_preflight.stage==1 ? UINT32_MAX : bf("driver-close-frame",boot_page_preflight.stage) ? 8 : 0;
    return true;
   case 0x70180:
    *out=bf("driver-close-control",boot_page_preflight.stage) ? 0x58000400 : FIX_PLANE;
    return !bf("driver-close-panel-read",boot_page_preflight.stage);
   case 0x7019c: *out=bf("driver-close-programmed",boot_page_preflight.stage) ? 4096 : 0; return true;
   case 0x701ac: *out=bf("boot-page-plane",boot_page_preflight.stage) ? 4096 : 0; return true;
   default: assert(false); return false;
   }
  }
  if(boot_driver_page.active) {
   assert(range_pa==result.mmio_base+(offset&~4095u));
   if(boot_driver_message_register(offset)) {
    if(bf("driver-traffic-read",boot_driver_page.traffic.reads+1))return false;
    if(bf("driver-traffic-unowned-block",1)) *out=offset==0x8038 ? 1 :
        (offset>=0x8000 && offset<=0x8010 ? 0x20 : 0);
    else if(offset==0x40d0) *out=0x7fff;
    else if(offset==0x8028) *out=0x7f;
    else if(offset==0x8014) *out=0x1f;
    else if(offset==0x8010 && bf("driver-traffic-vecs-ack",1)) *out=0x20;
    else *out=0;
    return true;
   }
   assert(boot_driver_register(offset));
#ifdef SRVROS_INTEL_GT_PAGE
   if(offset==BOOT_DRIVER_PTE) { *out=(uint32_t)backing.pte[0];return true; }
#endif
   if(offset==BOOT_DRIVER_PTE && bf("driver-page-framebuffer",1)) {
    *out=(uint32_t)backing.pte[0];
    return true;
   }
   *out=offset==BOOT_DRIVER_PTE && (bf("driver-page-occupied",1) ||
      bf("driver-page-drift",boot_driver_page.samples+1)) ? 0x8f107001 : 0;
   return true;
  }
  assert(boot_page_preflight_register(offset) && range_pa==result.mmio_base+(offset&~4095u));
  *out=0;
  if(offset==BOOT_PAGE_PTE)*out=bf("boot-page-pte-drift",1) ? 0x8f006001 : 0x8f005001;
  if(offset==0x8104 || offset==0x802c)*out=0x7f;
  if(offset==0x40d0 || offset==0x8028)*out=0x5f;
  if(offset==0x8014)*out=0x1f;
  if((offset==0x4dc0 || offset==0x4dc4) && bf("boot-page-valid",offset==0x4dc0?1:2))*out=1;
  return !bf("boot-page-read",boot_page_preflight.access.reads+1);
 }
 static const unsigned idle_offsets[] = {0xa09c, 0xa0a8, 0xa0ac, 0xa0b0, 0x2054, 0x12054, 0x1a054, 0x1c054, 0x22054};
 static unsigned idle_reads;
 if (idle_reads < 18 && offset == idle_offsets[idle_reads % 9]) {
  assert(!range_pa && gt_flush_live() && gt_flush.samples == 2 * (idle_reads / 9));
  *out = ++idle_reads;
#if defined(SRVROS_AIR72_RC6) || defined(SRVROS_AIR72_HOME_RC6)
  static const uint32_t timers[]={0x280000,125000,25,0,10,10,10,64,10,
                                  0x280000,125000,25,0,64,64,64,64,64};
  if(idle_reads==10) {
   assert(pulses==2);
   for(unsigned i=0;i<5;i++)model_max_idle[i]=64;
  }
  *out=timers[idle_reads-1];
  /* These are legal inherited values until the post-reset policy gate,
   * independent of the fixture's generic DMA failure injection. */
  if(!strcmp(bootstrap_mode,"rc6-profile") && idle_reads==fault_at) {
   *out^=1;
   model_timer_drift=true;
  }
#endif
  if (intel_display_test_park_vcs1_trial() && idle_reads >= 5 && idle_reads <= 9) {
   *out = (offset == 0x1c054) ? model_park_vcs1 : PARK_MAX_IDLE;
   if (offset == 0x1c054 && !strcmp(bootstrap_mode,"park-cold-vcs1-baseline")) *out = 30;
  }
  if (bf("idle-float", idle_reads)) *out = UINT32_MAX;
  return !bf("idle-read", idle_reads);
 }
 if(sampling_command_slots) {
  assert(command_sampling_live() && command_pte_register(offset));
  unsigned i=(offset-0x800000)/8-GT_COMMAND_FIRST;
  *out=(offset&4)?0:0x8ede1001+i*4096;
  if(bf("command-slot-drift",command_slot_access.reads+1))*out^=0x1000;
  return true;
 }
 if(gt_reopened.reading) {
  assert(slot_reopened_live() && slot_pte_register(offset) && host_widi_count==3);
  *out=offset==GT_SECOND_PTE_OFFSET ? 0x8f004001 : 0;
  if(bf("widi-reopened-pte",1+gt_reopened.access.reads))*out^=0x1000;
  return true;
 }
 if(gt_widi.sampling) {
  assert(host_widi_held && host_widi_count==3 && gt_flush_live() && slot_widi_message(offset));
  *out=offset==0x8014 && (gt_flush.samples!=1 || !strcmp(bootstrap_mode,"flush-quiet")) ? 0x1f : 0;
  if(offset==0x8104 || offset==0x802c)*out=0x7f;
  return !bf("widi-message",1+gt_widi.messages.reads);
 }
 if(gt_widi.reading) {
  assert(slot_widi_preflight_live() && range_pa==result.mmio_base+(offset&~4095u));
  if(offset==0x42014)*out=bf("widi-video",1)?0:0x20100042;
  else if(offset==0x6e400)*out=0;
  else if(offset==0x45404)*out=bf("widi-power",gt_widi.access.reads)?0:result.sample[1].well_after[1];
  else if(offset==0x65020)*out=bf("widi-codec",gt_widi.access.reads)?0:0x80862808;
  else {assert(offset==0x65800);*out=bf("widi-audio",1)?1u<<30:0x540;}
  return true;
 }

 if(offset==0x138064 || offset==0x9120) {
  assert(!range_pa && gt_flush_live());
  *out=offset==0x9120 ? 3u<<25 : (gt_flush.samples==1 ? 3u : 0u);
  if(offset==0x138064 && model_bank_maps==3 && gt_banks.captured && bf("bank-power",gt_banks.banks+1)) *out=1;
  static unsigned slice_reads;
  return !bf("slice-read", ++slice_reads);
 }
 if(gt_prepare_trace.reading) {
  assert(gt_prepare_message_live() && range_pa==0xc0000000ull+(offset&~4095u));
  bool closed=gt_bootstrap_native.prepared==5 && strcmp(bootstrap_mode,"flush-quiet");
  if(offset==0x40d0)*out=intel_display_test_gam_request();
  else if(offset==0x8028)*out=closed?0:0x5f;
  else if(offset==0x8014)*out=closed?0:0x1f;
  else if(offset==0x8038)*out=closed?1:0;
  else *out=closed?0x20:0x10;
  return true;
 }
 bool pinned_video=false;
#ifdef SRVROS_INTEL_GT_PAGE
 if(!range_pa && gt_flush.samples==3 &&
    (offset==0x12870 || offset==0x12878 || offset==0x1c870 || offset==0x1c878)) {
  assert(host_widi_held && host_port_pins==5 && model_engine_ro==31 &&
         video_alias_checks==2*video_reads+1 && gt_flush.pinned_reads==video_reads);
  pinned_video=true;
  ++video_reads;
 }
#endif
 if(pinned_video || flush_page(range_pa)) {
  static const uint32_t expected[]={0x40d0,0x8028,0x8000,0x8004,0x8010,0x8008,0x800c,0x8038,0x8040,
    0x12870,0x12878,0x1c870,0x1c878,0xa090,0xa094,0xa0b8,0x8038,0x8028,0x8000,0x8004,0x8010,0x8008,0x800c,0x8040,0x40d0};
  unsigned i=flush_reads%(sizeof(expected)/sizeof(expected[0])), n=gt_flush.samples;
  assert(gt_flush_live() && offset==expected[i] && gpu_command==3);
  assert(pinned_video || range_pa==0xc0000000ull+(offset&~4095u));
  assert((n==0 && bwrites==0 && !pulses) || (n==1 && bwrites==5 && !pulses) ||
         (n==2 && pulses==2 && !gt_bootstrap_native.post_bound) ||
         (n==3 && pulses==2 && gt_memory.d.state==2 && gt_primary.complete));
  if(bf("flush-read",++flush_reads))return false;
  bool blocked=n==1 && strcmp(bootstrap_mode,"flush-quiet");
  bool ack=blocked || !strcmp(bootstrap_mode,"flush-stale");
  if(i==0 || i==24)*out=intel_display_test_gam_request();
  else if(i==1 || i==17)*out=blocked?0x20:0x7f;
  else if((i>=2 && i<=6) || (i>=18 && i<=22))*out=ack?32:16;
  else if(i==7 || i==16)*out=ack?1:0;
  else if(i==8 || i==23)*out=blocked?0x201:0x200;
  else if(i<=12) {
    *out=0x40004321u;
    if(bf("flush-busy",4*n+i-8))*out|=(i-8)<<16;
  } else if(i==13)*out=PARK_AUTO;
  else if(i==14)*out=PARK_RC6;
  else *out=625;
  if(bf("flush-float",flush_reads))*out=UINT32_MAX;
  if(bf("flush-clock",flush_reads))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US+1;
  if(bf("flush-window",flush_reads))ticks=gt_flush.begin[n]+BDW_BOOT_PHASE_US+1;
  return true;
 }
#endif
 assert(gt_primary_live() && gpu_command==3);
 unsigned page=offset&~4095u;
#ifdef SRVROS_INTEL_GT_AUX
 if(gt_aux.active) {
  assert(range_pa==0xc0000000ull+page && gt_aux_offset_allowed(offset));
  unsigned n=0;
  while(gt_aux_registers[n]!=offset)++n;
  static const uint32_t sample[AUX_WORDS]={0x80000000,0,0,0x82200000,0,0,0xc0000000};
  *out=sample[n];
#ifdef SRVROS_INTEL_GT_PRESENT
  /* Air wire11 capture 19e263fec39500ce, including disabled PSR status. */
  static const uint32_t air[AUX_WORDS]={0x80002900,0,0,0x82200000,0x00100001,0x04000000,0xc0000000};
  if(ring_fixture_air)*out=air[n];
#endif
  bool fault=bf("aux-read",++aux_reads);
  if(bf("aux-float",aux_reads))*out=UINT32_MAX;
  if(bf("aux-clock",aux_reads))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US+1;
  if(n==AUX_VGA_CONTROL && !strcmp(bootstrap_mode,"aux-vga-active"))*out=0;
  if(n==AUX_FBC_CONTROL && !strcmp(bootstrap_mode,"aux-fbc-active"))*out=1u<<31;
  if(n==AUX_FBC_STATUS2 && !strcmp(bootstrap_mode,"aux-fbc-segment"))*out=1;
  if(n==AUX_PSR_CONTROL && !strcmp(bootstrap_mode,"aux-psr-enable"))*out=1u<<31;
  if(n==AUX_PSR_STATUS && !strcmp(bootstrap_mode,"aux-psr-state"))*out=1u<<29;
  if(n==AUX_EDP_CONFIG && !strcmp(bootstrap_mode,"aux-route"))*out=0;
  if(n==AUX_PSR_STATUS && gt_aux.samples==1 && !strcmp(bootstrap_mode,"aux-drift"))*out^=1;
  return !fault;
 }
#endif
 if(page>=0x70000 && page<=0x72000) {
  assert(!range_pa);
  unsigned pipe=(page-0x70000)/4096,i=0;
  while(i<13 && reader_offsets[i]!=(offset&4095))++i;
  if(i<13)*out=gt_bootstrap_native.display[1][pipe][i];
  else {
   assert((offset&4095)==0x188 || (offset&4095)==0x1a4);
   *out=result.sample[1].pipe[pipe][(offset&4095)==0x188?3:5];
  }
 } else {
  assert(range_pa==0xc0000000ull+page && intel_capture_offset_allowed(offset));
  if(page==0x45000) {
   *out=result.sample[1].well_after[(offset-0x45400)/4];
#ifdef SRVROS_INTEL_GT_PRESENT
   if(ring_fixture_air)*out=offset==0x45400?0xc0000000:0x40000000;
#endif
  }
  else {
   assert(page>=0x60000 && page<=0x62000);
   *out=result.sample[1].source[(page-0x60000)/4096];
  }
 }
 if(bf("primary-read",++primary_reads))return false;
#ifdef SRVROS_INTEL_GT_PRESENT
 if(primary_reads==112) {
  if(bf("primary-efi",1))++air_boot.scanout.pages;
  if(bf("primary-backing",1))backing.pte[1]^=4096;
  if(!strcmp(bootstrap_mode,"primary-stereo"))assert(bf("primary-stereo",1));
 }
#endif
 if(bf("primary-drift",primary_reads))*out^=1;
 if(bf("primary-float",primary_reads))*out=UINT32_MAX;
 if(bf("primary-clock",primary_reads))ticks=gt_bootstrap_native.begin+INTEL_DIAGNOSTIC_PREPARE_US+1;
 return true;
}
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
static void test_efi_checksum(struct air_gpu_boot *record) {
 uint8_t sum=0;
 record->checksum=0;
 for(unsigned i=0;i<record->length;i++)sum+=((uint8_t *)record)[i];
 record->checksum=0-sum;
}

static int test_efi_import(void) {
 reset();
 test_prepare_boot();
#ifdef SRVROS_INTEL_GT_EARLY
 assert(air_valid_record(&test_boot_record));
 assert(air_exit_matches(&test_boot_record));
 for(unsigned i=0;i<16+sizeof(test_boot_record);i++) {
  ((uint8_t *)test_command_ram)[i]^=1;
  assert(!air_exit_matches(&test_boot_record));
  ((uint8_t *)test_command_ram)[i]^=1;
 }
 ((uint64_t *)test_command_ram)[1]=0;
 air_boot_import();
 assert(!air_boot_buffer && !strcmp(air_import_status,"invalid"));
 ((uint64_t *)test_command_ram)[1]=AIR_BOOT_EXIT^TEST_COMMAND_PA;
 for(unsigned i=0;i<32;i++) {
  struct air_gpu_boot bad=test_boot_record;
  if(i<26)bad.seed_entries[i]^=4096;
  else if(i==26)bad.seed_command=3;
  else if(i==27)bad.seed_passes=1;
  else if(i==28)bad.oem_revision=9;
  else if(i==29)bad.render_frames--;
  else if(i==30)bad.ggtt_surveys--;
  else bad.length=__builtin_offsetof(struct air_gpu_boot,seed_passes);
  test_efi_checksum(&bad);
  assert(!air_valid_record(&bad));
 }
#else
 struct air_gpu_boot older=test_boot_record;
 older.oem_revision=5;
 older.length=__builtin_offsetof(struct air_gpu_boot,scanout);
 test_efi_checksum(&older);
 assert(air_valid_record(&older));
 older.oem_revision=4;
 older.length=__builtin_offsetof(struct air_gpu_boot,layout);
 test_efi_checksum(&older);
 assert(air_valid_record(&older));
 older.oem_revision=3;
 older.length=__builtin_offsetof(struct air_gpu_boot,bcs);
 test_efi_checksum(&older);
 assert(air_valid_record(&older));
 older.oem_revision=2;
 older.length=__builtin_offsetof(struct air_gpu_boot,protocol_counts);
 test_efi_checksum(&older);
 assert(air_valid_record(&older));
#endif
 struct air_gpu_boot marked=test_boot_record;
 const uint8_t eg2_file[16]={0x1b,0xe5,0xb4,0x0c,0xca,0xa3,0xfe,0x4a,0xb5,0xb6,0xcb,0x38,0x7e,0xd1,0xae,0xe3};
 marked.bcs=(struct air_boot_bcs){.pte=AIR_BOOT_BCS_MARKER_PTE,.expected=0x1007,.first=0x1007,.second=0x1007,
                                  .status=AIR_BOOT_BCS_OBSERVED};
 marked.driver_opens=1;
 marked.firmware_files=1;
 memcpy(marked.driver_file_ids[0],eg2_file,sizeof(eg2_file));
 test_efi_checksum(&marked);
 assert(air_valid_record(&marked));
 marked.bcs.pte=0;
 test_efi_checksum(&marked);
 assert(!air_valid_record(&marked));
 marked.bcs.pte=AIR_BOOT_BCS_MARKER_PTE;
 marked.driver_file_ids[0][0]^=1;
 test_efi_checksum(&marked);
 assert(!air_valid_record(&marked));
 marked.driver_file_ids[0][0]^=1;
 marked.bcs=(struct air_boot_bcs){.status=AIR_BOOT_BCS_MAPPING};
 test_efi_checksum(&marked);
 assert(air_valid_record(&marked));
 marked.bcs.first=1;
 test_efi_checksum(&marked);
 assert(!air_valid_record(&marked));
 struct air_gpu_boot bad_layout=test_boot_record;
 bad_layout.layout.stride=0;
 test_efi_checksum(&bad_layout);
 assert(!air_valid_record(&bad_layout));
 air_boot_import();
 assert(!strcmp(air_import_status,"ready") && air_boot_buffer && air_boot.ram==TEST_COMMAND_PA);
 assert(air_boot_scanout_matches(0x8c001001,FIX_PAGES));
 assert(!air_boot_scanout_matches(0x8c002001,FIX_PAGES));
 assert(!air_boot_scanout_matches(0x8c001001,(FIX_PAGES-1)));
 assert(air_boot.protocol_counts[AIR_BOOT_GOP]==1 &&
        !memcmp(air_boot.handle_protocol_ids,test_boot_record.handle_protocol_ids,
                sizeof(air_boot.handle_protocol_ids)));
 test_command_ram[GT_COMMAND_FRAMES*1024-1]=1;
 assert(!air_boot_pristine());
 air_boot_buffer=false;
 air_boot_import();
 assert(!air_boot_buffer && !strcmp(air_import_status,"contents"));
 test_command_ram[GT_COMMAND_FRAMES*1024-1]=0;
 test_nvs.type=LIMINE_MEMMAP_USABLE;
 air_boot_import();
#ifdef SRVROS_INTEL_GT_EARLY
 assert(!air_boot_buffer && !strcmp(air_import_status,"invalid"));
#else
 assert(!air_boot_buffer && !strcmp(air_import_status,"reservation"));
#endif
 test_nvs.type=LIMINE_MEMMAP_ACPI_NVS;
 test_boot_record.entries[6]^=4096;
 air_boot_import();
 assert(!air_boot_buffer);
 test_boot_record.entries[6]^=4096;
 air_boot_import();
 assert(air_boot_buffer);
 result.status=INTEL_CAPTURE_OBSERVED;
 result.after.id=0x16268086; result.after.subsystem=FIX_SUBSYSTEM;
 result.fb.physical=test_boot_record.framebuffer; result.fb.width=FIX_WIDTH; result.fb.height=FIX_HEIGHT; result.fb.pitch=FIX_STRIDE;
 for(unsigned n=0;n<2;n++) {
  result.sample[n].source[0]=test_boot_record.layout.source;
  result.sample[n].pipe[0][2]=test_boot_record.plane;
  result.sample[n].pipe[0][3]=test_boot_record.layout.stride;
 }
 assert(air_boot_matches(test_boot_record.mmio,test_boot_record.aperture,test_boot_record.entries));
 air_boot.oem_revision=4;
 assert(!air_boot_display(test_boot_record.mmio,test_boot_record.aperture));
 air_boot.oem_revision=6;
 result.fb.pitch-=512;
 assert(!air_boot_display(test_boot_record.mmio,test_boot_record.aperture));
 result.fb.pitch+=512;
 result.sample[0].source[0]^=1;
 assert(!air_boot_display(test_boot_record.mmio,test_boot_record.aperture));
 result.sample[0].source[0]^=1;
 result.sample[1].pipe[0][3]^=512;
 assert(!air_boot_display(test_boot_record.mmio,test_boot_record.aperture));
 result.sample[1].pipe[0][3]^=512;
 result.sample[1].pipe[0][5]=512;
 assert(!air_boot_display(test_boot_record.mmio,test_boot_record.aperture));
 result.sample[1].pipe[0][5]=0;
 assert(air_boot_matches(test_boot_record.mmio,test_boot_record.aperture,test_boot_record.entries));
 air_boot.display_branch=0;
 assert(!air_boot_display(test_boot_record.mmio,test_boot_record.aperture));
 air_boot.display_branch=test_boot_record.display_branch;
 test_boot_record.entries[6]^=4096;
 assert(!air_boot_matches(test_boot_record.mmio,test_boot_record.aperture,test_boot_record.entries));
 test_boot_record.entries[6]^=4096;
 result.sample[1].pipe[0][4]+=4096;
 assert(!air_boot_display(test_boot_record.mmio,test_boot_record.aperture));
 struct air_efi_system *st=(void *)test_efi_directory;
 struct air_efi_entry *entries=(void *)(test_efi_directory+sizeof(*st));
 struct limine_efi_system_table_response response={.address=st};
#ifndef SRVROS_INTEL_GT_EARLY
 struct limine_memmap_entry directory={.type=LIMINE_MEMMAP_RESERVED_MAPPED,
    .base=(uintptr_t)st,.length=sizeof(test_efi_directory)};
 assert(memory.entry_count<16);
 test_boot_ranges[memory.entry_count++]=&directory;
#else
 struct limine_memmap_entry *directory_entry=test_boot_ranges[memory.entry_count-1];
 assert(directory_entry->base==(uintptr_t)st);
#endif
 test_nvs.length+=4096;
 memcpy(test_metadata,&test_boot_record,sizeof(test_boot_record));
 *st=(struct air_efi_system){.signature=0x5453595320494249ull,.header_size=sizeof(*st),.count=1,.entries=(uintptr_t)entries};
 entries[0]=(struct air_efi_entry){AIR_BOOT_GUID_LO,AIR_BOOT_GUID_HI,TEST_METADATA_PA};
 air_efi_request.response=&response;
#ifdef SRVROS_INTEL_GT_EARLY
 for(unsigned i=0;i<7;i++) {
  uint64_t *field=i<6?&st->console[i]:&st->boot;
  *field=1;
  st->crc=air_system_crc(st);
  air_boot_import();
  assert(!air_boot_buffer && !strcmp(air_import_status,"configuration-directory"));
  *field=0;
 }
 st->crc=air_system_crc(st)^1;
 air_boot_import();
 assert(!air_boot_buffer && !strcmp(air_import_status,"configuration-directory"));
 st->crc=air_system_crc(st);
#endif
 air_boot_import();
 assert(!strcmp(air_import_status,"duplicate") && !air_boot_buffer);
 test_boot_table.length=0;
 air_boot_import();
 assert(!strcmp(air_transport,"uefi") && air_boot_buffer);
 assert(!memcmp(air_boot.entries,test_boot_record.entries,sizeof(air_boot.entries)));
 st->count=2;
#ifdef SRVROS_INTEL_GT_EARLY
 st->crc=air_system_crc(st);
#endif
 entries[1]=entries[0];
 air_boot_import();
 assert(!strcmp(air_import_status,"configuration-directory") && !air_boot_buffer);
 st->count=1;
#ifdef SRVROS_INTEL_GT_EARLY
 st->crc=air_system_crc(st);
#endif
 test_metadata[sizeof(test_boot_record)-1]^=1;
 air_boot_import();
 assert(!strcmp(air_import_status,"configuration-record") && !air_boot_buffer);
 test_metadata[sizeof(test_boot_record)-1]^=1;
 test_nvs.length-=4096;
 air_boot_import();
 assert(!strcmp(air_import_status,"configuration-record") && !air_boot_buffer);
#ifdef SRVROS_INTEL_GT_EARLY
 directory_entry->type=LIMINE_MEMMAP_USABLE;
#else
 directory.type=LIMINE_MEMMAP_USABLE;
#endif
 air_boot_import();
 assert(!strcmp(air_import_status,"configuration-directory") && !air_boot_buffer);
 puts("EFI staged memory, display and seven-entry handoff: PASS");
 return 0;
}
#endif
int main(int argc,char **argv) {
#ifdef SRVROS_INTEL_GT_FLUSH
 if(argc==2 && !strcmp(argv[1],"efi-import"))return test_efi_import();
#endif
#ifdef SRVROS_INTEL_GT_ARENA
 if(argc>1 && !strncmp(argv[1],"arena-core-",11))return arena_core_case(argv[1]);
#endif
 if(argc>1)bootstrap_mode=argv[1];
 if(argc>2)fault_at=(unsigned)atoi(argv[2]);
 if(argc>3) {
  if(!strcmp(argv[3],"air-enabled"))ring_fixture_air=true;
  else {assert(!strcmp(argv[3],"disabled"));ring_fixture_disabled=true;ring_ctl=0;}
 }
 preserve_fences=!strcmp(bootstrap_mode,"preserved");
#ifdef SRVROS_INTEL_GT_FLUSH
 if(!strcmp(bootstrap_mode,"efi-scanout-drift"))test_efi_scanout_delta=4096;
#endif
#if defined(SRVROS_AIR71_EFI_WAKE) && defined(SRVROS_INTEL_GT_RING_CHECK)
 /* Bind the PCI prefix to the measured subsystem and the exact early recipe. */
 uint32_t pci_words[9];
 for(unsigned i=0;i<9;i++)pci_words[i]=bootstrap_model_config(intel_pci_requester_offsets[i]);
 result.after.subsystem=0x011a106b;
 result.air71_recipe=AIR71_EFI_RING;
 assert(air71_wake_recipe() && !bootstrap_requester_prefix(pci_words,4));
#ifdef AIR71_PANEL_CHECK
 if(!strcmp(bootstrap_mode,"panel71")) {
  current=0x1000;wake_irq=true;
  trial_framebuffer=(struct limine_framebuffer){.width=1366,.height=768,.pitch=5632,.bpp=32};
  result.status=INTEL_CAPTURE_OBSERVED;result.fb.physical=0xb0000000;
  result.sample[1].pipe[0][2]=0x98000400;result.sample[1].pipe[0][3]=5632;
  backing.count=1056;backing.status=1;backing.tiled=true;
  backing.pte[0]=0x8c001001;backing.sample[1].fence[0]=0x021ff02b00000001ull;
  assert(PROGRESS_PAGES==44 && PROGRESS_PITCH==1408);
  assert(!progress_pixels(current+4096));
  trial_framebuffer.pitch=FIX_STRIDE;assert(!progress_pixels(current));trial_framebuffer.pitch=5632;
  backing.sample[1].fence[0]^=0x400000000ull;assert(!progress_pixels(current));
  backing.sample[1].fence[0]^=0x400000000ull;
  result.air71_recipe=AIR71_EFI_WAKE;assert(!progress_pixels(current));result.air71_recipe=AIR71_EFI_RING;
  assert(progress_pixels(current)==progress_model);
  assert(progress_paint(progress_model,1,"Checking GPU handoff",0));
  assert(progress_paint(progress_model,10,"Checking GPU mappings",0));
  assert(!memcmp(progress_line,"SrvrOS   10   Checking GPU mappings",35));
  for(unsigned y=0;y<32;y++)for(unsigned x=0;x<1408;x++)
   assert((progress_model[y*1408+x]!=0)==(x<960));
  return 0;
 }
#endif
 pci_words[3]=result.after.subsystem;
 for(unsigned n=0;n<=9;n++)assert(bootstrap_requester_prefix(pci_words,n));
 result.air71_recipe=AIR71_EFI_WAKE;
 assert(!air71_wake_recipe() && !bootstrap_requester_prefix(pci_words,4));
 result=(struct intel_capture_result){0};
 assert(!bootstrap_requester_prefix(pci_words,4));
#endif
 char *args[]={argv[0],"--wake-engine-report",NULL};
 int code=original_display_fixture_main(2,args);
#ifdef SRVROS_INTEL_GT_ENTRY_CHECK
 wake_census_report();
#ifdef SRVROS_INTEL_GT_RING_CHECK
 assert(ring_writes<=1 && (!ring_writes || ring_ctl==INTEL_BCS_DISABLED));
#else
 assert(!ring_writes);
#endif
 assert(!bcommands && !bwrites && !pulses && !model_arms && !native.stores &&
        !native.stage && !air_idle.attempted && gpu_command==7 && !gt_bootstrap_native.reset.object);
 if(!strcmp(bootstrap_mode,"pass")) {
  assert(wake_census.complete && wake_census.restored && wake_census.engines.reads==92);
  assert(wake_writes==3 && !intel_gt_wake_retained() && display_access_allowed());
#ifdef SRVROS_INTEL_GT_RING_CHECK
  assert(ring_writes==!ring_fixture_disabled && ring_native.result.epoch_after==ring_writes);
#else
  if(!ring_fixture_disabled) {
   assert(!entry_check.complete && !ring_native.result.object && !gt_bootstrap_native.object);
   return code;
  }
#endif
  assert(entry_check.complete && entry_check.returned && entry_check.verified==2*(FIX_PAGES+172) &&
         gt_range.maps==18 && gt_range.retired==18 && gt_range.reads==9936 && !range_pa);
 } else {
#ifdef SRVROS_INTEL_GT_RING_CHECK
  if(!strncmp(bootstrap_mode,"ring-",5)) {
   assert(!entry_check.complete && !gt_bootstrap_native.object && !gt_range.maps);
   if(!strcmp(bootstrap_mode,"ring-smi"))assert(!ring_native.store_checks && !ring_writes);
   if(!strcmp(bootstrap_mode,"ring-store-uncertain"))assert(ring_writes==1 && ring_native.result.uncertain);
   assert(intel_gt_wake_retained()==!intel_display_test_bootstrap_expected());
   return code;
  }
#endif
  assert(hit && !entry_check.complete);
  assert(intel_gt_wake_retained()==!intel_display_test_bootstrap_expected());
  if(!intel_gt_wake_retained())assert(entry_check.returned && !range_pa && wake_census.restored);
 }
 return code;
#endif
#ifdef SRVROS_INTEL_GT_WAKE_ONLY
 wake_census_report();
#ifdef SRVROS_AIR71_BCS_IDLE
 assert(ring_writes<=1 && (!ring_writes || (ring_fixture_air && ring_ctl==INTEL_BCS_DISABLED)));
 if(!strcmp(bootstrap_mode,"pass") || model_idle_stores) {
  const struct intel_ring_transition *r=&ring_native.result;
  assert(r->complete && r->returned && !r->uncertain && r->readers_bound && r->post_bound);
  assert(r->post.complete && !r->post.enabled && r->post.reads==92 && ring_reads==4);
  assert(ring_writes==(unsigned)ring_fixture_air && r->epoch_after==ring_writes);
 }
 if(!strncmp(bootstrap_mode,"ring-",5)) {
  assert(!model_idle_stores && !vcs1.complete);
  if(!strcmp(bootstrap_mode,"ring-store-uncertain") || !strcmp(bootstrap_mode,"ring-census-drift:109"))
   assert(ring_writes==1 && intel_gt_wake_retained() && !display_access_allowed());
 }
#else
 assert(!ring_native.result.object);
#endif
 assert(!gt_bootstrap_native.object && !native.stage && !native.stores &&
        !bcommands && !bwrites && !pulses && !model_arms && !air_idle.attempted && gpu_command==7);
#ifdef AIR71_IDLE_CENSUS
#ifdef SRVROS_AIR71_VCS1
 if(!strcmp(bootstrap_mode,"pass")) {
  assert(vcs1.complete && wake_census.complete && model_idle_stores==2 && wake_writes==9);
  assert(display_access_allowed() && model_max_idle[3]==64 && !intel_gt_wake_retained());
 } else {
  assert(!wake_census.complete);
  if(wake_retire_fail || wake_fw_after)
   assert(vcs1.complete && vcs1.restored==64 && intel_gt_wake_retained());
  else assert(!vcs1.complete);
  if(!strcmp(bootstrap_mode,"timer-original") || traffic_fault)assert(!model_idle_stores);
  if(!strcmp(bootstrap_mode,"timer-sample") || !strcmp(bootstrap_mode,"timer-apply"))
   assert(vcs1.restored==64 && model_idle_stores==2 && display_access_allowed());
  if(!strcmp(bootstrap_mode,"timer-restore"))assert(intel_gt_wake_retained() && !display_access_allowed());
 }
 return code;
#endif
#ifdef SRVROS_AIR71_RC6_IDLE
 if(!strcmp(bootstrap_mode,"pass")) {
  assert(intel_rc6_baseline_ready());
  for(unsigned i=0;i<2;i++) {
   traffic_samples[i].words[8]=10;
   assert(!intel_rc6_baseline_ready());
   traffic_samples[i].words[8]=64;
  }
  idle_config.final_ack=1;
  assert(!intel_rc6_baseline_ready());
  idle_config.final_ack=0;
 } else assert(!intel_rc6_baseline_ready());
#endif
 if(traffic_fault) {
  assert(traffic_calls==36 && !traffic_samples[1].valid && traffic_samples[1].count==17);
  assert(wake_census.restored && wake_writes==3 && display_access_allowed());
  return code;
 }
#endif
 if(!strcmp(bootstrap_mode,"pass")) {
  assert(wake_census.complete && wake_census.restored && wake_census.engines.reads==92);
  assert(wake_writes==3 && !intel_gt_wake_retained() && display_access_allowed());
 } else {
  /* The mapping fixture fails after publishing its PTE. */
  if(wake_map_fail)assert(pa[INTEL_CAPTURE_PAGES+1] && !wake_writes);
  bool retained=wake_map_fail || wake_retire_fail || wake_uncertain || wake_no_ack || wake_fw_after;
  assert(!wake_census.complete && intel_gt_wake_retained()==retained);
  if(!retained)assert(!wake_writes && !joint_terminal() && display_access_allowed());
 }
 return code;
#endif
 bootstrap_churn_stack();
#ifdef SRVROS_INTEL_GT_FLUSH
 if(test_efi_scanout_delta) {
  assert(!air_boot_scanout_checks && !slot_widi.acquired && !bcommands && !pulses && gpu_command==7);
  assert(intel_gt_wake_retained() && !display_access_allowed());
  return code;
 }
#ifdef SRVROS_INTEL_GT_SCANOUT
#ifdef SRVROS_INTEL_GT_PRESENT
#if defined(SRVROS_AIR72_RC6) || defined(SRVROS_AIR72_HOME_RC6)
 if(!strcmp(bootstrap_mode,"power-control")) {
  assert(!air72_idle_installed && !model_idle_stores && !air_idle.attempted);
  assert(!wake_ack && !intel_gt_wake_retained());
  return code;
 }
 if(!strcmp(bootstrap_mode,"pass")) {
  assert(air72_idle_installed && air_idle.verified==31 && air_idle.attempted==31);
  assert(model_idle_stores==5 && !air_idle.returned && !wake_ack && !intel_gt_wake_retained());
  for(unsigned i=0;i<5;i++) assert(model_max_idle[i]==10);
 } else {
  assert((hit || model_timer_drift) && !air72_idle_installed);
  if(!strcmp(bootstrap_mode,"rc6-lost")) {
   assert(model_idle_stores==10 && air_idle.returned==(31u^(1u<<(fault_at-1))));
   assert(intel_gt_wake_retained() && !display_access_allowed());
   return code;
  }
  assert(!wake_ack && !intel_gt_wake_retained());
  if(!strcmp(bootstrap_mode,"rc6-drift")) {
   assert(model_idle_stores==10 && air_idle.returned==31);
  } else if(!strcmp(bootstrap_mode,"idle-apply-mismatch")) {
   assert(model_idle_stores==2*fault_at && air_idle.returned==((1u<<fault_at)-1));
  } else assert(!model_idle_stores);
  for(unsigned i=0;i<5;i++) assert(model_max_idle[i]==64);
  return code;
 }
#else
 assert(!air_idle.attempted && !model_idle_stores);
#endif
 if(native.stage==9)assert(video_reads==4 && video_alias_checks==8 && flush_reads==100 &&
                          flush_maps==26 && flush_aliases==26 && flush_unmaps==26);
 printf("bank-backing words=%u fences=%u samples=%u inner=%u\n",
        bank_backing_words,bank_fence_words,page_traffic.power_samples,bank_power_reads);
 if(present_step==93 || present_step==94) {
  assert((progress_line[34]==' ' || progress_line[34]=='1') && progress_line[36]=='.' &&
         progress_line[35]>='0' && progress_line[35]<='9' && progress_line[37]>='0' &&
         progress_line[37]<='9' && progress_line[38]=='m' && progress_line[39]=='s');
  unsigned t=100*(progress_line[34]=='1')+10*(progress_line[35]-'0')+progress_line[37]-'0';
  assert(t<=100 && t*100<=gt_bootstrap_native.last-page_control.start);
  printf("bank-time tenths=%u\n",t);
 }
 printf("bank-fixture audits=%u slots=%u rounds=%u phase=%u banks=%u step=%u\n",
        bank_audits,bank_slot_checks,page_control.rounds,page_control.phase,page_control.banks,present_step);
 printf("bank-part=%u writes=%u elapsed=%llu\n",bank_part,page_control.writes,(unsigned long long)page_control.elapsed);
 printf("traffic-part=%u reads=%u maps=%u retired=%u vector=%u\n",traffic_part,page_traffic.access.reads,
        page_traffic.access.maps,page_traffic.access.retired,boot_gpu_commands.access[0].reads);
 if(native.stage==9) assert(page_traffic.power_samples==8 && bank_power_reads==18 &&
                          bank_backing_words==2*2*FIX_FIRST*3 && bank_fence_words==2*2*2*32*3 &&
                          traffic_part==4 && page_traffic.access.reads==28 && page_traffic.access.maps==2 &&
                          page_traffic.access.retired==2 && boot_gpu_commands.access[0].reads==96 &&
                          bank_audits==2 && page_control.pins==1 && page_control.releases==1 &&
                          !page_selector && !model_bank_maps && page_control.elapsed<=BDW_BOOT_PHASE_US);
 if(!strcmp(bootstrap_mode,"peer-cost"))assert(peer_audits>=17);
 if(!strcmp(bootstrap_mode,"peer-late") || !strcmp(bootstrap_mode,"peer-smi")) {
  assert(hit && present_step==57 && dma_writes==fault_at && !seed_dma.released &&
         seed_dma.control.state==INTEL_PEER_DMA_RETAINED && device_writer &&
         intel_gt_wake_retained() && !display_access_allowed() && !pulses && !model_arms && !native.stores);
  printf("peer-retained step=%u writes=%u\n",present_step,dma_writes);
  return code;
 }
 if(!strcmp(bootstrap_mode,"peer-expire")) {
  assert(peer_audits==1 && present_step==53 && !gt_device.peer.writes && !device_issued && !dma_writes);
  printf("peer-timeout step=%u peer=%u dma=%u state=%u\n",present_step,gt_device.peer.writes,dma_writes,seed_dma.control.state);
  assert(intel_gt_wake_retained() && !display_access_allowed() && !pulses && !model_arms && !native.stores);
  return code;
 }
#ifdef SRVROS_AIR71_SCANOUT
 if(present_step==72 && memory_part==3)printf("drain-label=%.26s\n",progress_line+14);
 if(present_step==99)printf("flip-label=%.29s\n",progress_line+11);
 if(present_step==94)printf("release-label=%.29s\n",progress_line+11);
 printf("bank-paint frames=%u words=%u cells=%u\n",bank_paints,bank_paint_words,bank_cell_words);
 printf("memory-progress part=%u suffix=%c\n",memory_part,progress_line[11]);
#endif
 printf("progress-fixture step=%u updates=%u commands=%u pulses=%u arms=%u\n",present_step,present_updates,bcommands,pulses,model_arms);
 /* Check the code including the suffix. The following step must erase it. */
 for(unsigned y=0;y<PROGRESS_ROWS;y++) {
  for(unsigned x=PROGRESS_WIDTH;x<PROGRESS_PITCH;x++)assert(!progress_model[y*PROGRESS_PITCH+x]);
  if(y<2 || y>=30)continue;
  for(unsigned cell=9;cell<PROGRESS_COLS;cell++) {
   if(cell>11 && (cell<34 || (present_step!=93 && present_step!=94)))continue;
   unsigned glyph=cell>=34 ? (unsigned)progress_line[cell] : cell==11 ? (present_step==93 ? 'A'+traffic_part-1 : present_step==94 ? 'A'+bank_part-1 : ' ') :
      '0'+(cell==9 ? present_step/10 : present_step%10);
#ifdef SRVROS_AIR71_SCANOUT
   if(cell==11 && present_step==99 && flip_part)glyph='A'+flip_part-1;
   if(cell==11 && present_step==94 && page_traffic.closing)glyph='D';
   if(cell==11 && present_step==72 && memory_part)glyph='A'+memory_part-1;
#endif
   unsigned mask=srv_font5x7[glyph-SRV_FONT_FIRST][(y-2)/4];
   for(unsigned x=0;x<5;x++) {
    unsigned pixel=progress_model[y*PROGRESS_PITCH+24*cell+4*(x+1)];
    assert(pixel==((mask&(16>>x))?0xffffffu:cell>=34?0x15325au:0x00665cu));
   }
  }
 }
 if(!strncmp(bootstrap_mode,"primary-",8) || !strncmp(bootstrap_mode,"aux-",4) ||
    !strncmp(bootstrap_mode,"flush-",6)) {
  if(!strcmp(bootstrap_mode,"flush-pin"))
   assert(video_alias_checks==fault_at && video_reads==fault_at/2 && flush_maps==23 && !range_pa);
  assert((hit || gt_aux.blockers[0] || gt_aux.blockers[1] || !gt_aux_stable()) && entry_check.complete &&
         pulses==2 && gpu_command==3 && !native.stage && !model_arms && !native.stores &&
         !seed_dma.released && intel_gt_wake_retained() && !display_access_allowed());
  return code;
 }
#ifdef SRVROS_AIR71_SCANOUT
 if(!strcmp(bootstrap_mode,"device-fresh-page") ||
    (!strcmp(bootstrap_mode,"device-down-lost") && fault_at>10) ||
    (!strcmp(bootstrap_mode,"device-dma-write") && fault_at>=10)) {
  assert(hit && native.measured && model_arms==2 && !seed_dma.released && device_writer &&
         !gt_bootstrap_native.returned && intel_gt_wake_retained() && !display_access_allowed());
  return code;
 }
#endif
 if(!strcmp(bootstrap_mode,"command-ram-alias") || !strcmp(bootstrap_mode,"device-me") ||
    !strcmp(bootstrap_mode,"device-me-air72") ||
    !strcmp(bootstrap_mode,"device-inventory") || !strcmp(bootstrap_mode,"device-map") ||
    !strcmp(bootstrap_mode,"device-read") || !strcmp(bootstrap_mode,"device-guard") ||
    !strcmp(bootstrap_mode,"device-write") || !strcmp(bootstrap_mode,"device-dma-alloc") ||
    !strcmp(bootstrap_mode,"device-dma-high") || !strcmp(bootstrap_mode,"device-dma-tree") ||
    !strcmp(bootstrap_mode,"device-dma-write") || !strcmp(bootstrap_mode,"device-down-pending") ||
    !strcmp(bootstrap_mode,"device-down-lost") || !strcmp(bootstrap_mode,"write-none") ||
#ifdef SRVROS_AIR71_SCANOUT
    !strcmp(bootstrap_mode,"memory-float") || !strcmp(bootstrap_mode,"memory-map") || !strcmp(bootstrap_mode,"memory-read") ||
    !strcmp(bootstrap_mode,"memory-write-unknown") || !strcmp(bootstrap_mode,"memory-unmap") ||
#endif
    !strcmp(bootstrap_mode,"device-memory")) {
  assert(hit && intel_gt_wake_retained() && !display_access_allowed() && !model_arms && !native.stores);
  return code;
 }
 if(!strncmp(bootstrap_mode,"range-",6)) {
  assert(hit && !entry_check.complete && !gt_slot_reserved && !bcommands && !pulses && !native.stores);
  assert(intel_gt_wake_retained()==!entry_check.returned);
  if(entry_check.returned){assert(!range_pa);assert(display_access_allowed());assert(!wake_ack);}

  return code;
 }
 assert(entry_check.complete && entry_check.verified==2*(FIX_PAGES+172) && entry_check.passes==2);
#ifdef SRVROS_AIR71_SCANOUT
 if(!strcmp(bootstrap_mode,"pipe-writer-drift") || !strcmp(bootstrap_mode,"queue-after")) {
  assert(hit && native.measured && native.restored && !native.published && !seed_dma.released &&
         !gt_bootstrap_native.returned && intel_gt_wake_retained() && !display_access_allowed());
  return code;
 }
#endif
 if(model_crc_refusal()) {
  assert(hit && native.restored && !native.measured && native.stage==9 && !native.maps &&
         !native.published && native.stores==2*FIX_PAGES && !model_live && !model_pending &&
         intel_early_seed_returned() && !intel_gt_wake_retained() && display_access_allowed());

  return code;
 }
#endif
 if(!strncmp(bootstrap_mode,"device-scanout-",15) || !strncmp(bootstrap_mode,"boot-page-",10) ||
    !strncmp(bootstrap_mode,"page-",5) || !strcmp(bootstrap_mode,"pipe-writer-admit") ||
    !strcmp(bootstrap_mode,"device-pte") || !strcmp(bootstrap_mode,"queue-before") ||
    !strcmp(bootstrap_mode,"boot-surface-pte-tail") || !strcmp(bootstrap_mode,"device-seed-desc")) {
  if(!independent_reopened) assert(!native.stores && !model_arms && bcommands==1 && gpu_command==3);
  assert(hit && !gt_bootstrap_native.returned && !seed_dma.released &&
         intel_gt_wake_retained() && !display_access_allowed() && dma_enabled && native.range.serial &&
         !downstream.returned && boot_gpu_commands_held());
  printf("scanout retained arms=%u stores=%u\n",model_arms,native.stores);
  return code;
 }
#ifdef SRVROS_INTEL_GT_PRESENT
 assert(native.measured);

#else
 intel_native_scanout_receipt();
#endif
 assert(native.stage==9 && native.restored && !native.maps && !native.published &&
        native_frames==24 && model_arms==2 && !model_live && !model_pending);
#else
 if(intel_display_test_pipe_writer_trial() && strcmp(bootstrap_mode,"pipe-writer")) {
  assert(hit && bcommands==(!strcmp(bootstrap_mode,"pipe-writer-admit") ? 1u : 2u));
  assert(intel_gt_wake_retained() && model_pipe_writable && !pipe_writer.return_us && !display_access_allowed());
  return code;
 }
#endif
 if(intel_display_test_pipe_writer_trial()) {
  assert(!host_pipe_writer && !model_pipe_writable && pipe_writer.stage==6);
 }
 if (park_drain_trial) {
  if (!strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-ack") ||
      !strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-late") ||
      !strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-unknown") ||
      !strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-cpd") ||
      !strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-smi")) {
   assert(model_park_drain_writes == 1 && !park_drain.drain.complete &&
          host_park_drain_writer && !air_park.returned && !pulses && intel_gt_wake_retained());
   return code;
  }
  assert(!model_park_drain_pa && !host_park_drain_writer && park_drain.retired && air_park.returned);
  if (!strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-cap") ||
      !strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-before") ||
      !strcmp(bootstrap_mode,"park-cold-vcs1-upper-drain-stale")) {
   assert(!model_park_drain_writes && !air_park.sampled && air_park.cold_count == 1);
   return code;
  }
  assert(model_park_drain_writes == 1 && park_drain.drain.complete && air_park.sampled);
 }
 if (intel_display_test_park_mode() != INTEL_GT_PARK_DEFAULT) {
  assert(air_park.upper_mapped);
  if (!strcmp(bootstrap_mode,"park-cold-vcs1-upper-retire")) {
   assert(!air_park.upper_retired && model_park_upper_pa && !air_park.returned &&
          !bcs_stop.writes && !pulses && intel_gt_wake_retained());
   return code;
  }
  assert(air_park.upper_retired && !model_park_upper_pa && air_park.returned &&
         model_park_vcs1 == PARK_VCS1_INHERITED);
  if (!strcmp(bootstrap_mode,"park-cold-vcs1-upper-writable")) {
   assert(!air_park.cold_count && !air_park.attempts && !air_park.sampled);
   return code;
  }
  if (!strcmp(bootstrap_mode,"park-cold-vcs1-upper-drift")) {
   assert(air_park.cold_count == 1 && air_park.reopened && !air_park.sampled);
   return code;
  }
  assert(air_park.cold_count == 2 && air_park.sampled);
 }
 if (intel_display_test_park_edge_trial()) {
  if (!strcmp(bootstrap_mode,"park-cold-vcs1-edge-smi")) {
   assert(model_edge_reads == 13 && !air_park.guard_rewake_us && !air_park.returned &&
          !bcs_stop.writes && !pulses && intel_gt_wake_retained());
   return code;
  }
  if (strcmp(bootstrap_mode,"park-cold-vcs1-edge")) {
   assert(model_edge_reads == 1 && !air_park.edge.end && !air_park.sampled &&
          air_park.guard_rewake_us && air_park.returned && air_park.vcs1.restore_us);
   return code;
  }
  assert(model_edge_reads == 13 && air_park.edge.end <= air_park.guard_rewake_us);
 }
 if (intel_display_test_park_vcs1_trial()) {
  bool restore_failed = !strcmp(bootstrap_mode,"park-cold-vcs1-restore");
  bool baseline_failed = !strcmp(bootstrap_mode,"park-cold-vcs1-baseline");
  assert(model_park_vcs1_stores == (baseline_failed ? 0 : 2));
  assert(model_park_vcs1 == (restore_failed ? PARK_MAX_IDLE : PARK_VCS1_INHERITED));
  if (restore_failed) {
   assert(!air_park.returned && !air_park.vcs1.restore_us && !bcs_stop.writes && !pulses &&
          intel_gt_wake_retained() && !display_access_allowed());
   return code;
  }
  if (baseline_failed || !strcmp(bootstrap_mode,"park-cold-vcs1-apply")) {
   assert(air_park.returned && !air_park.attempts && !air_park.sampled && !wake_ack && display_access_allowed());
   return code;
  }
  if (!strcmp(bootstrap_mode,"park-cold-vcs1-drift")) {
   assert(air_park.returned && air_park.cold_count == 2 && !air_park.sampled &&
          !air_park.held && air_park.reopened && air_park.vcs1.at_return == 11);
   return code;
  }
 }
 if(!strcmp(bootstrap_mode,"park-smi")) {
  assert(!gt_bootstrap_native.complete && !pulses && !bcs_stop.writes && !air_park.returned);
  assert(air_park.smi_checks==fault_at && !air_park.prepare_us);
  return code;
 }
 if(!strcmp(bootstrap_mode,"park-reset-reasons")) {
  assert(air_park.attempts==0 && air_park.returns==0 && !air_park.sampled && !air_park.held);
  assert(air_park.mapped && air_park.unmapped && air_park.returned && model_idle_stores==10 &&
         air_idle.returned==31 && !wake_ack && display_access_allowed());
  return code;
 }
 if(!strcmp(bootstrap_mode,"park-early-l3") || !strcmp(bootstrap_mode,"park-panel-drift") ||
    !strcmp(bootstrap_mode,"park-rc1e-stale") || !strcmp(bootstrap_mode,"park-rc1e-cpd-drift") ||
    !strcmp(bootstrap_mode,"park-missed-slot") || !strcmp(bootstrap_mode,"park-wait-failed") ||
    !strcmp(bootstrap_mode,"park-cold-float") || !strcmp(bootstrap_mode,"park-cold-sample-over")) {
  assert(air_park.returned && !air_park.sampled && !air_park.held && air_park.reopened &&
         air_park.returns==2 && park_model[0]==PARK_AUTO && !wake_ack && display_access_allowed());
  return code;
 }
 if(!strcmp(bootstrap_mode,"park-cold-rewake")) {
  assert(air_park.cold_count==2 && air_park.owner->idle_writes==2 && !air_park.rewake_us &&
         !air_park.returned && !air_park.returns && !pulses && !bcs_stop.writes &&
         intel_gt_wake_retained() && !display_access_allowed());
  return code;
 }
 if(!strcmp(bootstrap_mode,"park-cold-release-late")) {
  assert(!air_park.cold_count && air_park.owner->idle_writes==1 && !air_park.rewake_us &&
         air_park.owner->reason==GT_ACCESS_TIMEOUT && !air_park.returns && !pulses &&
         !bcs_stop.writes && intel_gt_wake_retained() && !display_access_allowed());
  return code;
 }
 if(!strcmp(bootstrap_mode,"park-cold-exit-pte") || !strcmp(bootstrap_mode,"park-cold-window-smi")) {
  assert(!air_park.returned && !pulses && !bcs_stop.writes && !air_park.guard_rewake_us &&
         intel_gt_wake_retained() && !display_access_allowed());
  return code;
 }
 if(!strcmp(bootstrap_mode,"idle-drift") || !strcmp(bootstrap_mode,"idle-capture-mismatch") || !strcmp(bootstrap_mode,"idle-apply-mismatch") ||
    !strcmp(bootstrap_mode,"idle-restore-mismatch")) {
  assert(hit && fault_at>=1 && fault_at<=5 && pulses==2 && !wake_irq);
  if (!strcmp(bootstrap_mode,"idle-drift")) {
   assert(model_idle_stores==10 && air_idle.returned==31 && air_idle.persisted==(31u ^ (1u<<(fault_at-1))));
   assert(display_access_allowed() && !wake_ack);
  } else if (!strcmp(bootstrap_mode,"idle-capture-mismatch")) {
   assert(!model_idle_stores && !air_idle.attempted && display_access_allowed());
  } else if (!strcmp(bootstrap_mode,"idle-apply-mismatch")) {
   assert(model_idle_stores==2*fault_at && air_idle.attempted==(1u<<fault_at)-1);
   assert(air_idle.returned==air_idle.attempted && display_access_allowed() && !wake_ack);
  } else {
   assert(model_idle_stores==10 && air_idle.returned==(31u ^ (1u<<(5-fault_at))));
   assert(air_idle.restore_owner.pinned && intel_gt_wake_retained() && !display_access_allowed());
  }
  for(unsigned i=0;i<5;i++) assert(model_max_idle[i]==14+i);
  return code;
 }
 if(!strcmp(bootstrap_mode, "cold-float") || !strcmp(bootstrap_mode, "cold-surface")) {
  assert(fault_at >= 1 && fault_at <= 9 && hit && air_rc6_count == fault_at - 1);
  assert(pulses == (fault_at <= 2 ? 0u : 2u));
  assert(!wake_ack && !(wake_request & 0xffff) && display_access_allowed() && !joint_terminal());
  return code;
 }
#endif
#ifdef SRVROS_INTEL_GT_ARENA
 return arena_fixture_verify(code);
#endif
 assert(gt_bootstrap_native.a==joint.wake && gt_bootstrap_native.g==joint.scope.gpu);
 assert(gt_bootstrap_native.a->fw.gt.a.common.cr3==0x1000 && gt_bootstrap_native.a->maps<=15);
 assert(gt_bootstrap_native.g->io.context==gt_bootstrap_native.a);
 const struct intel_bdw_gt_bootstrap *r=&gt_bootstrap_native.reset;
 if(intel_display_test_bootstrap_expected()) {
#ifdef SRVROS_INTEL_GT_PAGE
  assert(gt_device.stage==DEVICE_RETURNED && gt_device.queues==6 && gt_device.peer.writes==1 &&
         !device_writer && !device_memory && !device_alias && device_issued && gt_device.peer.last<=gt_memory.vtd.p.begin);
#ifdef SRVROS_INTEL_GT_SEED_DMA
  assert(dma_writes==16 && !dma_enabled && dma_root==0x8afa8000 && seed_dma.released && seed_dma.checks==12);
  for(unsigned i=0;i<SEED_TABLE_PAGES*512;i++)assert(!dma_arena[i]);
#ifdef SRVROS_INTEL_GT_EARLY
  assert(intel_early_seed_returned() && !dn_mask && dn_writes==20 && dn_status==110);
  printf("downstream reads=%u writes=%u statuses=%u\n",dn_reads,dn_writes,dn_status);
#endif
  assert(me_reads==168 && gt_retirement.inventories==4 && seed_dma.reset_checks==3);
  printf("seed-dma reads=%u writes=%u checks=%u\n",dma_reads,dma_writes,seed_dma.checks);
#endif
  printf("device-fixture reads=%u guards=%u\n",device_reads,device_guards);
  assert(page_control.rounds==2 && !page_selector && !model_bank_maps && model_selector==0x10000008);
  assert(gt_page.returned && gt_page.retired==(GT_PAGE_WRITER_MASK|1u) && gt_page.samples==2 && !page_pair &&
         !page_maps && !render_leaf && !gt_page.bind.page.stores && gt_page.epoch==gt_bootstrap_native.post.engine_epoch);
#endif
  assert(gt_bootstrap_native.complete && gt_bootstrap_native.returned && !gt_bootstrap_native.failed);
  assert(!gt_bootstrap_native.borrow.active && !r->registered && !r->retained && r->complete);
  assert(!intel_bdw_reset_epoch_live(r,&gt_bootstrap_native.post));
  assert(gt_bootstrap_native.epoch_calls==1 && gt_bootstrap_native.epoch==(ring_fixture_disabled?0u:1u) &&
   gt_bootstrap_native.post.engine_epoch==gt_bootstrap_native.epoch+1);
  assert(gt_bootstrap_native.maintained==1 && gt_bootstrap_native.maintain_after==gt_bootstrap_native.maintain_before+1);
  if(!strcmp(bootstrap_mode,"maintain-slow"))assert(gt_bootstrap_native.end-gt_bootstrap_native.begin>100000);
  assert(pulses==2 && bwrites==(preserve_fences?12u:15u) && bcommands==2 && gpu_command==7);
  assert(gt_bootstrap_native.pci_samples==4 && gt_bootstrap_native.pci_reads==36);
  assert(gt_bootstrap_native.full_before && gt_bootstrap_native.full_after && gt_bootstrap_native.post_bound);
  assert(display_access_allowed() && !joint_terminal());
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
  assert(bootstrap_memory_returned() && memory_writes==2 && memory_maps==2 && memory_unmaps==2);
#endif
#ifdef SRVROS_INTEL_GT_RANGE
#ifdef SRVROS_INTEL_GT_SLOT
  assert(gt_slot_reserved && gt_slot_checked && gt_slot_returned && !gt_slot_live());
#ifdef SRVROS_INTEL_GT_FLUSH
  struct scanout_interval competitor={0};
  assert(command_slots.returned && command_slots.samples==3);
  for(unsigned i=0;i<GT_COMMAND_PAGES;i++)
   assert(!scanout_interval_claim(&competitor,result.mmio_base,window_result.aperture_base,
       window_result.aperture_bytes,window_result.endpoint.fence_end,
       (struct scanout_space_range){GT_COMMAND_FIRST+i,1}));
#endif
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
  assert(slot_backing.checks==3 && slot_backing.freed && !test_backing_allocated && !intel_bdw_bcs_port_held(&slot_backing));
#ifdef SRVROS_INTEL_GT_PRESENT
  assert(independent_returned && gt_range.completed==2 && gt_range.maps==24 && gt_range.retired==24 && !gt_range.mapped && !range_pa);
  assert(gt_range.reads==6*(FIX_PAGES+172)+792 && range_reads==gt_range.reads && range_maps==24 && range_unmaps==24);
#else
  assert(independent_returned && gt_range.completed==2 && gt_range.maps==6 && gt_range.retired==6 && !gt_range.mapped && !range_pa);
  assert(gt_range.reads==792 && range_reads==792 && range_maps==6 && range_unmaps==6);
#endif
#else
  assert(gt_range.completed==2 && gt_range.maps==4 && gt_range.retired==4 && !gt_range.mapped && !range_pa);
  assert(gt_range.reads==774 && range_reads==774 && range_maps==4 && range_unmaps==4);
#endif
  assert(gt_range.begin[0]<gt_range.end[0] && gt_range.end[0]<r->begin &&
   gt_range.begin[1]>=gt_memory.d.end && gt_range.end[1]>gt_range.begin[1]);
  assert(!memcmp(gt_range.words[0],gt_range.words[1],sizeof(gt_range.words[0])));
#endif
#ifdef SRVROS_INTEL_GT_PRIMARY
  assert(gt_primary.complete && gt_primary.input.samples==2 && gt_primary.access.reads==112 && primary_reads==112);
  assert(gt_primary.access.maps==10 && gt_primary.access.retired==10 && primary_maps==10 && primary_unmaps==10 && !gt_primary.access.mapped);
  assert(gt_primary.begin[0]>=gt_range.end[1] && gt_primary.end[0]<=gt_primary.begin[1] &&
   gt_primary.end[1]<gt_bootstrap_native.guard_begin);
  assert(gt_primary.result.end==FIX_FIRST*4096u && gt_primary.result.pte_end==FIX_PAGES*4096u &&
   gt_primary.result.candidate_begin==0x2200000);
#endif
#ifdef SRVROS_INTEL_GT_AUX
  assert(gt_aux.samples==2 && aux_reads==14 && aux_maps==8 && aux_unmaps==8 && !gt_aux.access.mapped);
  assert(gt_primary.begin[0]<=gt_aux.begin[0] && gt_aux.end[0]<=gt_primary.end[0]);
  assert(gt_primary.begin[1]<=gt_aux.begin[1] && gt_aux.end[1]<=gt_primary.end[1]);
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
#ifdef SRVROS_INTEL_GT_PAGE
  assert(video_reads==4 && video_alias_checks==8 && gt_flush.pinned_reads==4);
  const unsigned expected_maps=26;
#else
  const unsigned expected_maps=28;
#endif
  assert(gt_flush.samples==4 && flush_reads==100 && flush_maps==expected_maps &&
         flush_aliases==expected_maps && flush_unmaps==expected_maps);
  assert(!gt_flush.access.mapped && gt_flush.end[0]<gt_flush.begin[1] && gt_flush.end[1]<=r->begin);
  assert(r->end<gt_flush.begin[2] && gt_flush.end[2]<=gt_memory.d.begin &&
         gt_primary.end[1]<gt_flush.begin[3] && gt_flush.end[3]<gt_bootstrap_native.guard_begin);
#endif
 } else {
  if(!strcmp(bootstrap_mode,"maintain-phase"))assert(gt_bootstrap_native.g->clock_cause & GT_CLOCK_PHASE);
  assert(hit && intel_gt_wake_retained() && !display_access_allowed());
#ifdef SRVROS_INTEL_GT_PAGE
  if(!strncmp(bootstrap_mode,"device-",7)) {
   assert(!gt_bootstrap_native.returned && boot_gpu_commands_held() && gt_device.stage!=DEVICE_RETURNED);
#ifdef SRVROS_INTEL_GT_SEED_DMA
   if(!strncmp(bootstrap_mode,"device-dma-",11))assert(!seed_dma.released && !gt_seed.released);
#ifdef SRVROS_INTEL_GT_EARLY
   if(!strncmp(bootstrap_mode,"device-down-",12) || !strncmp(bootstrap_mode,"device-fresh-",13)) {
    assert(!seed_dma.released && !gt_seed.released && dma_enabled && dma_root==0x410000);
    assert(!downstream.returned && downstream.writes==dn_writes && downstream.verified<=dn_writes);
   }
#endif
#endif
   if(device_issued)assert(gt_device.peer.writes==1);
   if(gt_device.stage>=DEVICE_SEALED)assert(model_engine_ro==31 && host_widi_held);
  }
#endif
  assert(bwrites==fault_writes && bcommands==fault_commands);
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
  assert(memory_writes==memory_fault_writes && memory_unmaps==memory_fault_unmaps && memory_reads==memory_fault_reads);
#endif
  if(gt_bootstrap_native.complete) {
   /* A later outer-parent failure cannot undo the completed local child or
    * become a whole hardware pass. The remaining original root stays held. */
   assert(!strcmp(bootstrap_mode,"outer-pci") && !gt_bootstrap_native.failed && gt_bootstrap_native.returned);
   assert(gt_bootstrap_native.g->pinned || joint_terminal());
  } else {
   assert(gt_bootstrap_native.failed && gt_bootstrap_native.g->pinned);
#ifdef SRVROS_INTEL_GT_RANGE
   if(!strncmp(bootstrap_mode,"range-",6)) {
    assert(gt_range.completed<2 && !gt_bootstrap_native.returned);
    bool retained=!strcmp(bootstrap_mode,"range-unmap") || !strcmp(bootstrap_mode,"range-map-retained") ||
     !strcmp(bootstrap_mode,"range-clock");
    assert((gt_range.mapped!=0)==retained);
   }
#endif
#ifdef SRVROS_INTEL_GT_PRIMARY
   if(!strncmp(bootstrap_mode,"primary-",8)) {
    assert(gt_range.completed==2 && gt_memory.d.state==2 && bcommands==1 && gpu_command==3);
    assert(!gt_primary.complete && !gt_bootstrap_native.returned);
    assert((range_pa!=0)==(gt_primary.access.mapped!=0));
    assert(gt_primary.access.mapped || gt_primary.access.maps==gt_primary.access.retired);
   }
#endif
#ifdef SRVROS_INTEL_GT_AUX
   if(!strncmp(bootstrap_mode,"aux-",4)) {
    assert(gt_range.completed==2 && gt_memory.d.state==2 && bcommands==1 && gpu_command==3);
    assert(!gt_primary.complete && !gt_bootstrap_native.returned);
    assert((range_pa!=0)==(gt_aux.access.mapped!=0));
   }
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
   if(!strncmp(bootstrap_mode,"flush-",6)) {
    assert(!gt_bootstrap_native.returned && gpu_command==3);
    assert((range_pa!=0)==(gt_flush.access.mapped!=0));
    assert(gt_flush.access.mapped || gt_flush.access.maps==gt_flush.access.retired);
    assert(gt_flush.samples>=2 || !pulses);
   }
#endif
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
   if(!strncmp(bootstrap_mode,"memory-late-",12))assert(gt_bootstrap_native.returned==memory_fault_returned);
   else
#endif
#ifdef SRVROS_INTEL_GT_FLUSH
   if(!strncmp(bootstrap_mode,"smi-",4))
    assert(gt_bootstrap_native.returned==(bootstrap_smi.point==BOOT_SMI_END));
   else
#endif
   assert(gt_bootstrap_native.returned==(!strncmp(bootstrap_mode,"return-",7) || (!strncmp(bootstrap_mode,"final-",6) && strcmp(bootstrap_mode,"final-fence"))));
   if(r->object && !r->complete)assert(r->registered && r->retained);
  }
 }
 printf("native-bootstrap-fixture: boundaries=%u cache=%u aliases=%u reads=%u writes=%u commands=%u pci=%u pulses=%u hit=%u complete=%u first_pci=%u tickets=%u seal_bytes=%u cost_clocks=%u\n",
  boundaries,bcache,balias,breads,bwrites,bcommands,bpci,pulses,hit,gt_bootstrap_native.complete,first_native_pci,receipt_calls,(unsigned)sizeof(bootstrap_admission.bytes),cost_calls);
#ifdef SRVROS_INTEL_GT_MEMORY_PREPARE
 printf("native-memory-fixture: boundaries=%u aliases=%u resources=%u reads=%u writes=%u maps=%u unmaps=%u complete=%u reason=%u late=%u\n",memory_boundaries,memory_aliases,memory_resources,memory_reads,memory_writes,memory_maps,memory_unmaps,gt_memory.d.state==2,gt_memory.d.reason,memory_late_boundaries);
#endif
 printf("native-bootstrap-phases:");for(unsigned i=0;i<=BDW_BOOT_FAULT;i++)printf(" %u=%u",i,phase_points[i]);puts("");
 return code;
}

#ifdef SRVROS_AIR71_JOINT_IDLE
bool air_joint_start(const char *line) {
    (void)line;
    assert(!wake_ack && wake_irq && !model_idle_stores);
    return strcmp(bootstrap_mode,"joint-start")!=0;
}
bool air_joint_window(unsigned phase,uint64_t *v) {
    assert(!wake_ack && wake_irq && phase==model_idle_stores && phase<3);
    v[0]=ticks;ticks+=100000;v[1]=ticks;
    v[2]=160000000;v[3]=phase==1?40000000:0;v[4]=phase==1?80000000:0;
    v[5]=155000000;v[6]=160000000;v[7]=152000000;
    return phase!=1 || strcmp(bootstrap_mode,"joint-wait");
}
bool air_joint_stop(uint64_t *out) {
    out[0]=32;out[1]=3;out[2]=33;out[3]=62500;
    return strcmp(bootstrap_mode,"joint-stop")!=0;
}
#endif

#ifdef SRVROS_AIR71_VCS1_RTC
bool air_vcs1_ready(void) {
    assert(!model_idle_stores && wake_ack && wake_irq);
    return strcmp(bootstrap_mode,"rtc-missing")!=0;
}
bool air_vcs1_waits(uint64_t page) {
    assert(page==WAKE_VA+8192 && !wake_ack && !(wake_request&0xffff) && wake_irq);
    assert(model_idle_stores==1 && model_max_idle[3]==10 && !display_access_allowed());
    ticks+=322000;
    return strcmp(bootstrap_mode,"rtc-wait")!=0;
}
#endif
