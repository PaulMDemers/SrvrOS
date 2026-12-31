#include <srvros/smc.h>
#include "smc_air72_sleep.h"
#include <srvros/power.h>
#include <srvros/smc_transport.h>
#include <srvros/laptop_probe.h>
#include <srvros/acpi.h>
#include <srvros/battery_cache.h>
#include <srvros/pmm.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include <srvros/scheduler.h>
#include <srvros/console.h>
#include <srvros/display_profile.h>
#include <stddef.h>
#if (defined(SRVROS_SMC_KEYBOARD_VM_FIXTURE) || defined(SRVROS_SMC_FAN_VM_FIXTURE)) && !defined(SRVROS_SMC_VM_FIXTURE)
#error "SMC write trials require the synthetic VM transport"
#endif
static struct srv_smc_status snapshot={.version=SRV_SMC_VERSION};
static struct smc_transport transport;
static struct scheduler_wait_queue wake;
static uint64_t due;
static unsigned stage,expected_fans;
static bool air61_target,air61_keys,air71_target,air71_keys,light_closing;
static bool fan_keys(void) {
    return (air61_keys && air61_target) || (air71_keys && air71_target);
}
static uint32_t pending_fan0;
static bool initialized,working,stopping,battery_mode,pro81,pro121,combined;
static bool desktop_held;
enum battery_key { AC_BEGIN, PRESENT, CURRENT, VOLTAGE, REMAINING, FULL, SOC, AC_END };
static const struct { char name[5],type[5]; uint8_t size; } battery_keys[]={
    {"ACIN","flag",1},{"BBIN","flag",1},{"B0AC","si16",2},{"B0AV","ui16",2},
    {"B0RM","ui16",2},{"B0FC","ui16",2},{"BRSC","ui16",2},{"ACIN","flag",1},
};
static struct battery_cache battery;
#ifdef SRVROS_PRO112_BATTERY_INFO
/* Pro11,2 Home and its diagnostics inspect keys between paired fan reads.
 * AC_END repeats ACIN for value sampling and has no separate descriptor. */
enum { PRO112_KEY_INFO = 6 };
static unsigned info_index,info_matches;
static bool info_target;
#ifdef SRVROS_PRO112_BATTERY_VALUES
enum { PRO112_VALUES = 7, PRO112_SAMPLE_LIMIT = 3 };
static struct battery_cache trial_power;
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
static unsigned source_phase;

/* Bound the diagnostic log. Sample the existing caches only, with
 * separate timestamps for battery current and package energy. */
static void discharge112(const struct sbs_snapshot *sample) {
    static unsigned records;
    static uint64_t last;
    if(records>=120 || sample->current_ua>=0 ||
       (last && sample->completed_us-last<2000000))return;
    last=sample->completed_us;
    records++;
    struct power_snapshot cpu;
    power_status(&cpu);
    console_printf("pro112-drain: us=%u ua=%d uv=%u uah=%u soc=%u cpu_us=%u flags=%u energy=%u shift=%u mhz=%u mperf=%u nominal=%u\n",
        last,sample->current_ua,sample->voltage_uv,sample->remaining_capacity,(uint64_t)sample->relative_soc,
        cpu.sampled_us,(uint64_t)cpu.flags,cpu.raw.energy,(uint64_t)cpu.energy_shift,cpu.active_mhz,
        cpu.raw.mperf,(uint64_t)cpu.nominal_mhz);
}
static uint64_t fresh_reads,ac_reads,dc_reads;
static bool monitor112(void) { return info_target && expected_fans==2; }
#endif
static bool sample_due112(void) {
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
    return true;
#else
    return trial_power.value.attempts<PRO112_SAMPLE_LIMIT;
#endif
}
#endif
#endif
static bool battery_metadata,air62_power,air72_power;
static struct smc_power_trace power_trace;
/* Insert a short read sequence only between complete AC-bracketed battery
 * samples. The same worker retains ownership of every SMC transaction. */
enum air_sensor_phase { AIR_BATTERY, AIR_COUNT_INFO, AIR_COUNT, AIR_FAN_INFO, AIR_FAN, AIR_LIGHT_INFO, AIR_LID_INFO, AIR_LID };
static bool air_lid_requested,air_lid_ready;
static uint64_t air_battery_due;
static struct air72_lid_status air_lid;
static enum air_sensor_phase sensor_phase;
static bool air_sensors,fan_ready;
static bool light_enabled,light_pending,light_busy,pro112_keys;
static unsigned light_target;
static bool full_range,require_off;
static bool light_ready(void) {
    return light_enabled && working && !stopping && !desktop_held && power_trace.keyboard_match &&
        power_trace.keyboard_attributes==0x50 && snapshot.state==SRV_SMC_ACTIVE &&
        snapshot.fan_count==(pro112_keys?2u:1u) && !power_trace.light_errors;
}
static const char *sensor_key(void) {
    if(sensor_phase==AIR_LID_INFO || sensor_phase==AIR_LID) return "MSLD";
    if(sensor_phase==AIR_LIGHT_INFO) return "LKSB";
    if(sensor_phase==AIR_COUNT_INFO || sensor_phase==AIR_COUNT) return "FNum";
    return "F0Ac";
}
static unsigned battery_key;
static uint16_t battery_words[AC_END+1];
static uint64_t battery_began,battery_generation;
#ifdef SRVROS_SMC_VM_FIXTURE
/* Linked only into a separately built disposable VM kernel. */
extern bool smc_vm_fixture_io(struct smc_io *io,unsigned *fans);
#endif
static struct smc_probe_result probe;
static unsigned probe_stage;
static bool illumination,probe_inflight;
static uint64_t ambient_us,fan_deadline;
static uint32_t ambient_raw;
static uint64_t resume_due;
static char probe_key[4];
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
#define SMC_FAN_TRIAL_UNCONFIRMED 0x106u
extern bool smc_vm_fan_binding(struct smc_fan_trial_binding *);
static struct smc_fan_trial_status fan_trial;
static unsigned fan_selected,fan_target;
static bool fan_unconfirmed;
#endif
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
#define SMC_KEYBOARD_RESTORE_UNCONFIRMED 0x105u
extern bool smc_vm_keyboard_binding(struct smc_keyboard_trial_binding *,struct smc_keyboard_trial_original *);
static struct smc_keyboard_trial_status keyboard_trial;
static unsigned keyboard_level;
#endif
static uint64_t lock(void) {
#ifdef SRVROS_SMC_HOST_TEST
    return 0;
#else
    uint64_t f;__asm__ volatile("pushfq;popq %0;cli":"=r"(f)::"memory");return f;
#endif
}
static void unlock(uint64_t f) {
#ifdef SRVROS_SMC_HOST_TEST
    (void)f;
#else
    if(f&(1ull<<9))__asm__ volatile("sti":::"memory");
#endif
}
#ifndef SRVROS_SMC_VM_FIXTURE
static uint8_t read_port(uint16_t port) {
#ifdef SRVROS_SMC_HOST_TEST
    (void)port;return 0;
#else
    uint8_t b;__asm__ volatile("inb %1,%0":"=a"(b):"Nd"(port));return b;
#endif
}
static void write_port(uint16_t port,uint8_t b) {
#ifdef SRVROS_SMC_HOST_TEST
    (void)port;(void)b;
#else
    __asm__ volatile("outb %0,%1"::"a"(b),"Nd"(port));
#endif
}
static uint8_t status(void *ctx) { (void)ctx;return read_port(0x304); }
static uint8_t data(void *ctx) { (void)ctx;return read_port(0x300); }
static void command(void *ctx,uint8_t b) { (void)ctx;write_port(0x304,b); }
static void argument(void *ctx,uint8_t b) { (void)ctx;write_port(0x300,b); }
/* The matched DSDT identifies APP0001 at 0x300. Optional sensors
 * share the battery worker and still require the key and count checks. */
static bool air_battery_target(void) {
    if(air72_power ? !display_profile_is_air72_board() : !display_profile_is_air62_board()) return false;
    const struct pci_device *gpu=NULL;
    uint16_t pch=0;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        if(d->vendor_id!=0x8086 || d->bus || d->function) continue;
        if(d->device==2 && d->class_code==3) gpu=d;
        if(d->device==31 && d->class_code==6 && d->subclass==1) pch=d->device_id;
    }
    if(!gpu) return false;
    for(uint64_t i=0;i<acpi_table_count();i++) {
        const struct acpi_table_info *t=acpi_table_at(i);
        const char *s=t->signature;
        if(s[0]!='D' || s[1]!='S' || s[2]!='D' || s[3]!='T') continue;
        if(air72_power)
            return gpu->device_id==0x1626 && pch==0x9cc3 && pci_read_config32(gpu,0x2c)==0x011b106b &&
                laptop_firmware_match(pmm_phys_to_virt(t->physical_address),t->length);
        return laptop_air62_probe_match(gpu->device_id,pch,pci_read_config32(gpu,0x2c),
                                         pmm_phys_to_virt(t->physical_address),t->length);
    }
    return false;
}
static bool target(void) {
    bool air71_gpu=false,air71_pch=false;
    air71_target=false;
    uint16_t gpu=0,pch=0;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        if(air71_keys && d->vendor_id==0x8086 && !d->bus && !d->function) {
            if(d->device==2 && d->class_code==3 && d->device_id==0x1626)
                air71_gpu=pci_read_config32(d,0x2c)==0x011a106b;
            if(d->device==31 && d->class_code==6 && d->subclass==1 && d->device_id==0x9cc3)
                air71_pch=true;
        }
        if(d->vendor_id==0x8086 && d->class_code==3)gpu=d->device_id;
        if(d->vendor_id==0x8086 && d->class_code==6 &&
           (d->device_id==0x9cc3 || d->device_id==0x8c4b || d->device_id==0x9c43 || d->device_id==0x1c49))pch=d->device_id;
    }
#ifdef SRVROS_PRO112_BATTERY_INFO
    info_target=false;
#endif
    expected_fans=0;pro81=false;pro121=false;air61_target=false;
    for(uint64_t i=0;i<acpi_table_count();i++) {
        const struct acpi_table_info *t=acpi_table_at(i);
        if(t->signature[0]!='D' || t->signature[1]!='S' || t->signature[2]!='D' || t->signature[3]!='T')continue;
        const uint8_t *data=pmm_phys_to_virt(t->physical_address);
        if(gpu==0x1626 && pch==0x9cc3 && laptop_firmware_match(data,t->length)) {
            expected_fans=1;
            air71_target=air71_gpu && air71_pch;
        }
        else if(laptop_pro121_firmware_match(gpu,pch,data,t->length)) { expected_fans=1;pro121=true; }
        else if(laptop_air61_display_match(gpu,pch,data,t->length)) {expected_fans=1;air61_target=true;}
        else if(laptop_pro_display_match(gpu,pch,data,t->length)) {
            expected_fans=2;
#ifdef SRVROS_PRO112_BATTERY_INFO
            info_target=true;
#endif
        }
        else if(laptop_pro81_firmware_match(gpu,pch,data,t->length)) { expected_fans=1;pro81=true; }
    }
    /* Matched APP0001 I/O 0x300..0x31f. Keyboard commands require a separate opt-in
     * and matching metadata. No MMIO or IRQ6 ownership. */
    return expected_fans!=0;
}
#endif
static bool metadata(const uint8_t *p,unsigned length,const char type[4]) {
    if(p[0]!=length || !(p[5]&0x80))return false;
    for(unsigned i=0;i<4;i++)if(p[i+1]!=(uint8_t)type[i])return false;
    return true;
}
static bool lid_probe, desktop_shared, servicing;
static bool transaction_boundary(void);
static bool boot_transaction(bool info, const char key[4]) {
    if (!smc_transport_begin(&transport, info, key, info ? 6 : 1, timer_monotonic_us())) return false;
    int result;
    do {
        result = smc_transport_poll(&transport, timer_monotonic_us());
        if (!result && !timer_delay_us(8)) {
            smc_transport_cancel(&transport);
            return false;
        }
    } while (!result);
    return result > 0;
}

bool smc_lid_probe_start(void) {
#ifdef SRVROS_SMC_VM_FIXTURE
    return false;
#else
    if (initialized || !display_profile_is_pro81() || !timer_reference_ready() || !target() || !pro81) return false;
    initialized = true;
    smc_transport_init(&transport, (struct smc_io){0, status, data, command, argument});
    lid_probe = boot_transaction(true, "MSLD") && metadata(transport.result, 1, "ui8 ");
    return lid_probe;
#endif
}

bool smc_lid_probe_read(uint8_t *closed) {
    if (!lid_probe || !closed || (desktop_shared && !desktop_held)) return false;
    if (!boot_transaction(false, "MSLD") || transport.result[0] > 1) {
        lid_probe = false;
        return false;
    }
    *closed = transport.result[0];
    return true;
}

static bool transaction_boundary(void) { return transport.phase==SMC_IDLE || transport.phase==SMC_DONE; }
static bool ready(void *arg) {
    (void)arg;
    /* A final battery or light reply may restore the normal polling
     * deadline. Drain at its boundary before the quiesce timeout. */
    return working && !desktop_held && ((stopping && transaction_boundary()) || timer_ticks()>=due);
}
static void fault(unsigned error) {
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
    if(monitor112()) {
        uint64_t irq=lock();
        trial_power.value.state=BATTERY_SERVICE_FAULTED;
        trial_power.value.error=BATTERY_SERVICE_CONTAINMENT;
        unlock(irq);
    }
#endif
    if (desktop_shared) {
        /* A failed transaction cannot be handed to a different client. */
        lid_probe = false;
        snapshot.state = SRV_SMC_FAULT;
        snapshot.flags = 0;
        battery.value.state = BATTERY_SERVICE_FAULTED;
        battery.value.error = BATTERY_SERVICE_CONTAINMENT;
    }
    if(battery_mode || combined) {
        uint64_t f=lock();
        if(air_sensors) {
            snapshot.state=SRV_SMC_FAULT;snapshot.flags=0;snapshot.error=error;snapshot.failures++;
        }
        power_trace.fault_key=error==0x107?16:sensor_phase?AC_END+1+sensor_phase:battery_key+1;
        power_trace.fault_code=error;
        battery.value.state=BATTERY_SERVICE_FAULTED;
        battery.value.error=BATTERY_SERVICE_CONTAINMENT;
        working=false;unlock(f);
        if(battery_mode)console_printf("smc-battery: fault=%u key=%s metadata=%u phase=%u status=%x\n",
            (uint64_t)error,error==0x107?"LKSB":sensor_phase?sensor_key():battery_keys[battery_key].name,(uint64_t)battery_metadata,
            (uint64_t)transport.failed_phase,(uint64_t)transport.status);
        if(!combined)return;
    }
    uint64_t f=lock();snapshot.state=SRV_SMC_FAULT;snapshot.flags=0;snapshot.error=error;snapshot.failures++;
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
    if(keyboard_trial.state==SMC_KEYBOARD_PENDING) {
        keyboard_trial=(struct smc_keyboard_trial_status){.state=SMC_KEYBOARD_LOCKED};
    }
#endif
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
    if(fan_trial.state==SMC_FAN_PENDING)
        fan_trial=(struct smc_fan_trial_status){.state=SMC_FAN_LOCKED};
#endif
    if(probe.kind==SMC_PROBE_ALS) {
        probe=(struct smc_probe_result){.kind=SMC_PROBE_ALS,.state=SMC_PROBE_FAULT,.error=error};
    } else if(probe.state==SMC_PROBE_PENDING) {
        probe.state=SMC_PROBE_FAULT;probe.error=error;
    }
    snapshot.phase=transport.failed_phase;snapshot.last_status=transport.status;working=false;unlock(f);
    smc_print_status();
}
#ifdef SRVROS_PRO112_BATTERY_INFO
/* Keep the next pair on schedule even when keys repeat during a sample. */
static void pro112_schedule_pair(void) {
    uint64_t f=lock();
    stage=4;
    due=timer_ticks()+100;
    if(pro112_keys) {
        fan_deadline=due;
        if(light_pending)due=timer_ticks()+1;
    }
    unlock(f);
}
#endif
static void battery_reply(void) {
    if(battery_metadata) {
        if(!metadata(transport.result,battery_keys[battery_key].size,battery_keys[battery_key].type)) {
            fault(0x101);return;
        }
        if(++battery_key==AC_END) { battery_metadata=false;battery_key=AC_BEGIN; }
        return;
    }
    uint16_t *words=battery_words;
    words[battery_key]=transport.result[0];
    if(battery_keys[battery_key].size==2)
        words[battery_key]=(uint16_t)(words[battery_key]<<8)|transport.result[1];
    if(battery_key++!=AC_END)return;
    battery_key=AC_BEGIN;
    uint64_t now=timer_monotonic_us();
    bool valid=words[PRESENT]==1 && words[AC_BEGIN]<=1 && words[AC_END]<=1 &&
        words[VOLTAGE]>=6000 && words[VOLTAGE]<=16000 && words[CURRENT]!=0x8000 &&
        words[FULL] && words[FULL]!=UINT16_MAX && words[REMAINING]<=words[FULL] && words[SOC]<=100;
    struct sbs_snapshot sample={.generation=++battery_generation,.started_us=battery_began,.completed_us=now};
    if(valid) {
        sample.valid=SBS_VALID_SOC|SBS_VALID_VOLTAGE|SBS_VALID_CURRENT|SBS_VALID_CAPACITY;
        sample.relative_soc=words[SOC];
        sample.capacity_unit=SBS_CAPACITY_UAH;
        sample.voltage_uv=(uint64_t)words[VOLTAGE]*1000;
        sample.current_ua=(int64_t)(int16_t)words[CURRENT]*1000;
        sample.remaining_capacity=(uint64_t)words[REMAINING]*1000;
        sample.full_capacity=(uint64_t)words[FULL]*1000;
    }
#ifdef SRVROS_PRO112_BATTERY_VALUES
    if(stage==PRO112_VALUES) {
        /* The bounded sampler keeps this cache private. Desktop readers
         * receive a locked copy and never own the SMC transport. */
        uint64_t irq=lock();
        trial_power.value.state=BATTERY_SERVICE_ACTIVE;
        bool ok=battery_cache_publish(&trial_power,&sample,words[AC_BEGIN]!=0,
            words[AC_BEGIN]==words[AC_END],battery_began,now);
        bool report=true;
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
        bool ac=words[AC_BEGIN]!=0;
        bool transition=ok && source_phase<3 && ac==(source_phase!=1);
        if(transition)source_phase++;
        report=transition || sample.generation<=3 || !(sample.generation%30) ||
               (!ok && trial_power.value.rejected<=3);
#endif
        unlock(irq);
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
        if(ok && pro112_keys && !ac)discharge112(&sample);
#endif
        if(report)console_printf("pro112-power: n=%u fans=%u ac0=%u present=%u ma=%d mv=%u remaining=%u full=%u soc=%u ac1=%u us=%u ok=%u error=%u\n",
            sample.generation,snapshot.samples,(uint64_t)words[AC_BEGIN],(uint64_t)words[PRESENT],
            (int64_t)(int16_t)words[CURRENT],(uint64_t)words[VOLTAGE],(uint64_t)words[REMAINING],
            (uint64_t)words[FULL],(uint64_t)words[SOC],(uint64_t)words[AC_END],
            now-battery_began,(uint64_t)ok,(uint64_t)trial_power.value.error);
        pro112_schedule_pair();
        return;
    }
#endif
    uint64_t f=lock();
    battery.value.state=BATTERY_SERVICE_ACTIVE;
    bool on_ac=words[AC_BEGIN]!=0;
    bool published=battery_cache_publish(&battery,&sample,on_ac,words[AC_BEGIN]==words[AC_END],battery_began,now);
    if(published && (air62_power || air72_power)) {
        if(on_ac) power_trace.ac_samples++; else power_trace.battery_samples++;
        /* Observe an ordered AC -> battery -> AC cycle, ignoring torn reads. */
        if(power_trace.phase<3 && on_ac==(power_trace.phase!=1)) power_trace.phase++;
    }
    unlock(f);
    if(desktop_shared) {
        battery_mode=false;
        due=timer_ticks()+150;
    } else if(combined) {
        /* One owner of the port pair. Return to F0Ac only after the trailing
         * ACIN reply, never in the middle of a battery transaction. */
        battery_mode=false;
        due=timer_ticks()+100;
        /* Schedule only after the trailing ACIN. Leave the next fan
         * deadline intact. Only the keyboard profile continues past discovery. */
        fan_deadline=due;
        if(illumination && published && !stopping && (light_enabled || sample.generation<=50) &&
           (sample.generation==1 || !(sample.generation%2))) {
            resume_due=due;
            f=lock();
            probe=(struct smc_probe_result){.kind=sample.generation==1?SMC_PROBE_KEYBOARD:SMC_PROBE_ALS,
                                            .state=SMC_PROBE_PENDING};
            probe_stage=0;
            due=timer_ticks()+1;
            unlock(f);
        }
        if(light_pending) due=timer_ticks()+1;
        console_printf("pro121-power: generation=%u accepted=%u ac_start=%u ac_end=%u soc=%u voltage_uv=%u current_ua=%d remaining_uah=%u full_uah=%u error=%u\n",
            sample.generation,(uint64_t)published,(uint64_t)words[AC_BEGIN],(uint64_t)words[AC_END],
            (uint64_t)sample.relative_soc,sample.voltage_uv,sample.current_ua,
            sample.remaining_capacity,sample.full_capacity,(uint64_t)battery.value.error);
    } else if(air_sensors && !power_trace.keyboard_checked) sensor_phase=AIR_COUNT_INFO;
    else if(fan_ready) sensor_phase=AIR_FAN;
    else if(air_lid_ready) {
        air_battery_due=timer_ticks()+150;
        due=timer_ticks()+1;
    } else due=timer_ticks()+150;
}
static void sensor_reply(void) {
    const uint8_t *v=transport.result;
    uint64_t f=lock();
    snapshot.transactions++;
    switch(sensor_phase) {
    case AIR_COUNT_INFO:
        sensor_phase=metadata(v,1,"ui8 ")?AIR_COUNT:AIR_LIGHT_INFO;
        break;
    case AIR_COUNT:
        if(v[0]==1) { snapshot.fan_count=1;sensor_phase=AIR_FAN_INFO; }
        else sensor_phase=AIR_LIGHT_INFO;
        break;
    case AIR_FAN_INFO:
        fan_ready=metadata(v,2,"fpe2");
        sensor_phase=fan_ready?AIR_FAN:AIR_LIGHT_INFO;
        break;
    case AIR_FAN:
        snapshot.fan_millirpm=smc_fan_millirpm(v);
        snapshot.sampled_us=timer_monotonic_us();snapshot.samples++;
        snapshot.flags=SRV_SMC_FAN_VALID;snapshot.state=SRV_SMC_ACTIVE;
        sensor_phase=power_trace.keyboard_checked?AIR_BATTERY:AIR_LIGHT_INFO;
        break;
    case AIR_LIGHT_INFO:
        /* LKSB is write-only. Only the key-info command is allowed here. */
        power_trace.keyboard_checked=1;
        power_trace.keyboard_attributes=v[5];
        power_trace.keyboard_match=v[0]==2 && v[1]=='{' && v[2]=='l' && v[3]=='k' &&
            v[4]=='b' && (v[5]&0x40) && !(v[5]&0x80);
        sensor_phase=air_lid_requested?AIR_LID_INFO:AIR_BATTERY;
        break;
    case AIR_LID_INFO:
        air_lid_ready=metadata(v,1,"ui8 ");
        sensor_phase=AIR_BATTERY;
        break;
    case AIR_LID: {
        uint64_t now=timer_monotonic_us();
        air_lid.stable=air_lid.valid && now-air_lid.sampled_us<=1000000 &&
                       v[0]<=1 && air_lid.closed==(v[0]==1);
        air_lid.valid=v[0]<=1;
        air_lid.closed=v[0]==1;
        air_lid.samples++;
        air_lid.sampled_us=now;
        sensor_phase=AIR_BATTERY;
        due=timer_ticks()+(light_pending?1:10);
        if(due>air_battery_due) due=air_battery_due;
        unlock(f);
        return;
    }
    default: break;
    }
    if(sensor_phase==AIR_LIGHT_INFO && !fan_ready) snapshot.state=SRV_SMC_UNAVAILABLE;
    if(sensor_phase==AIR_BATTERY) {
        air_battery_due=timer_ticks()+150;
        due=light_pending || air_lid_ready?timer_ticks()+1:air_battery_due;
    }
    unlock(f);
}
bool smc_probe_request(enum smc_probe_kind kind,unsigned fan) {
    uint64_t f=lock();
    if(!working || stopping || battery_mode || pro81 || pro121 || snapshot.state!=SRV_SMC_ACTIVE || probe.state==SMC_PROBE_PENDING ||
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
       keyboard_trial.state==SMC_KEYBOARD_PENDING || keyboard_trial.state==SMC_KEYBOARD_LOCKED ||
#endif
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
       fan_trial.state==SMC_FAN_PENDING || fan_trial.state==SMC_FAN_LOCKED ||
#endif
       kind<SMC_PROBE_ALS || kind>SMC_PROBE_FAN_MAX ||
       ((kind==SMC_PROBE_FAN_TARGET || kind==SMC_PROBE_FAN_MIN || kind==SMC_PROBE_FAN_MAX) && fan>=expected_fans) ||
       ((kind==SMC_PROBE_ALS || kind==SMC_PROBE_KEYBOARD || kind==SMC_PROBE_FAN_MODE) && fan!=0)) {
        unlock(f);return false;
    }
    probe=(struct smc_probe_result){.kind=kind,.state=SMC_PROBE_PENDING,.fan=fan};
    probe_stage=0;due=timer_ticks();unlock(f);return true;
}
void smc_probe_status(struct smc_probe_result *out) { if(out) { uint64_t f=lock();*out=probe;unlock(f); } }
static bool probe_metadata_ok(void) {
    const uint8_t *p=transport.result;
    if(probe.kind==SMC_PROBE_KEYBOARD)
        return p[0]==2 && p[1]=='{' && p[2]=='l' && p[3]=='k' && p[4]=='b' && (p[5]&0x40);
    if(probe.kind==SMC_PROBE_ALS)
        return ((!illumination && p[0]==6) || p[0]==10) && p[1]=='{' && p[2]=='a' && p[3]=='l' && p[4]=='v' && (p[5]&0x80);
    if(probe.kind==SMC_PROBE_FAN_MODE)return metadata(p,2,"ui16");
    return metadata(p,2,"fpe2");
}
static void probe_step(void) {
    if(transport.phase==SMC_IDLE || transport.phase==SMC_DONE) {
        if(!probe_stage) {
            const char *key=probe.kind==SMC_PROBE_ALS?"ALV0":probe.kind==SMC_PROBE_KEYBOARD?"LKSB":probe.kind==SMC_PROBE_FAN_MODE?"FS! ":
                probe.kind==SMC_PROBE_FAN_TARGET?(probe.fan?"F1Tg":"F0Tg"):
                probe.kind==SMC_PROBE_FAN_MIN?(probe.fan?"F1Mn":"F0Mn"):(probe.fan?"F1Mx":"F0Mx");
            for(unsigned i=0;i<4;i++)probe_key[i]=key[i];
        }
        if(!smc_transport_begin(&transport,!probe_stage,probe_key,probe_stage?probe.length:6,timer_monotonic_us())) { fault(0x100);return; }
    }
    int result=0;
    for(unsigned i=0;i<32 && !result;i++) {
        result=smc_transport_poll(&transport,timer_monotonic_us());
        if(!result && !timer_delay_us(8)) { smc_transport_cancel(&transport);result=-1; }
    }
    due=timer_ticks()+1;
    if(result<0) { fault(transport.error);return; }
    if(!result)return;
    uint64_t f=lock();snapshot.transactions++;snapshot.last_status=transport.status;
    if(!probe_stage) {
        for(unsigned i=0;i<6;i++)probe.metadata[i]=transport.result[i];
        if(!probe_metadata_ok()) { probe.state=SMC_PROBE_REFUSED;unlock(f);return; }
        probe.length=transport.result[0];
        if(probe.kind==SMC_PROBE_KEYBOARD)probe.state=SMC_PROBE_DONE;
        else probe_stage=1;
    } else {
        for(unsigned i=0;i<probe.length;i++)probe.value[i]=transport.result[i];
        if(probe.kind==SMC_PROBE_ALS) {
            probe.alv0_raw_level=probe.length==6 ? probe.value[2] :
                (((uint32_t)probe.value[6]<<8)|probe.value[7])>>2;
            probe.sampled_us=timer_monotonic_us();
            probe.als_valid=true;
        }
        probe.state=SMC_PROBE_DONE;
    }
    unlock(f);
}
/* Serialized word writer. Each byte is admitted through the same separate
 * input-open/busy observations as the read transport. A timed-out command is
 * never followed by restore until idle is observed independently. */
static bool trial_wait(bool input) {
    uint64_t start=timer_monotonic_us(),last=start;
    bool opened=!input;
    for(unsigned n=0;n<4096;n++) {
        uint64_t now=timer_monotonic_us();
        if(now<last || now-start>=500000) return false;
        last=now;
        uint8_t s=transport.io.status(transport.io.context);
        if(s&1) return false;
        if(!input) { if(!(s&0x0f)) return true; }
        else if(!opened) { if(!(s&2))opened=true; }
        else if(s&2)opened=false;
        else if(s&4)return true;
        if(!timer_delay_us(8))return false;
    }
    return false;
}
static bool trial_write(const char key[4],const uint8_t bytes[2]) {
    if(!trial_wait(false))return false;
    transport.io.command(transport.io.context,0x11);
    const uint8_t wire[7]={(uint8_t)key[0],(uint8_t)key[1],(uint8_t)key[2],(uint8_t)key[3],2,bytes[0],bytes[1]};
    for(unsigned n=0;n<sizeof(wire);n++) {
        if(!trial_wait(true))return false;
        transport.io.argument(transport.io.context,wire[n]);
    }
    return trial_wait(false);
}

/* The S3 signal owner runs before Home or with its worker held. Require the
 * exact write-only keyboard key metadata, even after firmware wake.
 * Establish off explicitly and finish every pulse with an off command. */
static bool signal_owner;

static bool signal_info(void) {
    if (!boot_transaction(true, "LKSB")) return false;
    const uint8_t *v = transport.result;
    return v[0]==2 && v[1]=='{' && v[2]=='l' && v[3]=='k' && v[4]=='b' && (v[5]&0xc0)==0x40;
}

static bool signal_pulses(unsigned count, unsigned duration) {
    if (!trial_write("LKSB",(const uint8_t[2]){0,0})) return false;
    for (unsigned i=0; i<count; ++i) {
        if (!timer_delay_us(400000)) return false;
        bool on = trial_write("LKSB",(const uint8_t[2]){128,0});
        bool waited = on && timer_delay_us(duration);
        if (!trial_write("LKSB",(const uint8_t[2]){0,0}) || !waited) return false;
    }
    return timer_delay_us(500000);
}

bool smc_air72_signal_start(void) {
#ifdef SRVROS_SMC_VM_FIXTURE
    return false;
#else
    if (initialized || working || !display_profile_is_air72_board() || !timer_reference_ready() ||
        !target() || expected_fans != 1 || pro81 || pro121 || air61_target) return false;
    initialized = true;
    smc_transport_init(&transport, (struct smc_io){0, status, data, command, argument});
    signal_owner = signal_info() && signal_pulses(1, 1200000);
    return signal_owner;
#endif
}

/* A partial count or a repeating blink has no end marker. Only
 * complete the pattern after every short pulse has switched off. */
static bool signal_wake_pattern(unsigned flashes) {
    return signal_pulses(flashes, 450000) && signal_pulses(1, 1200000);
}

static bool signal_wake_code(unsigned code) {
    /* Validate the entire result before lighting the prefix. Reserve
     * 2,1,2,1 for the original repeated PCI failure with no detail. */
    unsigned prefix=code/100, first=code/10%10, second=code%10;
    if (prefix/10==5 || prefix/10==6) {
        /* The final three counts encode 7*root + gain-1 in base five,
         * with one added to each digit. Exclude USB and BAR-less roots. */
        unsigned high=prefix%10;
        if (!high || high>5 || !first || first>5 || !second || second>5) return false;
        unsigned root=((high-1)*25+(first-1)*5+second-1)/7;
        if (!root || root==3 || root==13 || root>=16) return false;
        return signal_wake_pattern(prefix/10) && signal_wake_pattern(high) &&
            signal_wake_pattern(first) && signal_wake_pattern(second);
    }
    if (prefix && (prefix!=21 || code%100==21)) return false;
    return first && first<=(prefix ? 6u : 4u) && second && second<=4 &&
        (!prefix || (signal_wake_pattern(2) && signal_wake_pattern(1))) &&
        signal_wake_pattern(first) && signal_wake_pattern(second);
}

/* Repeat only the result. Never re-enter the hardware trial. */
static bool signal_wake_repeat(unsigned code) {
    if (!signal_wake_code(code)) return false;
    for (unsigned i=0;i<4;i++) if (!timer_delay_us(500000)) return false;
    return signal_wake_code(code);
}

/* Transfer the startup signal owner to Home before creating its worker. */
bool smc_air72_signal_release(void) {
    if (!signal_owner || working || !initialized || !signal_info()) return false;
    signal_owner=false;
    initialized=false;
    return true;
}

bool smc_air72_signal_finish(unsigned code) {
    if (!signal_owner || (working && !(air72_power && desktop_held && !servicing))) return false;
    signal_owner = false;
    return signal_info() && signal_wake_repeat(code);
}

/* Sample and reserve under the same CPU0 lock. A completed command alone
 * does not mean its reply has been decoded, or that the AC bracket closed. */
static bool air72_power_sample(struct air72_power_sample *out) {
    if (!out || !initialized || !air72_power ||
        !battery_mode || !air_sensors || desktop_shared || desktop_held || signal_owner ||
        !air_lid_requested || !air_lid_ready || !air_lid.valid || !air_lid.stable ||
        air_lid.closed || !fan_ready || !snapshot.samples || !(snapshot.flags&SRV_SMC_FAN_VALID) ||
        !light_ready() || light_closing || light_busy || light_pending) return false;
    uint64_t now=timer_monotonic_us();
    struct battery_service_status sample;
    battery_cache_read(&battery,now,&sample);
    if (!(sample.flags&BATTERY_CACHE_FRESH) || !(sample.flags&BATTERY_CACHE_AC_PRESENT) ||
        !sample.epoch || sample.epoch==UINT64_MAX || !sample.sample.generation ||
        now-air_lid.sampled_us>1000000 || now-snapshot.sampled_us>BATTERY_SERVICE_FRESH_US)
        return false;
    *out=(struct air72_power_sample){sample.epoch,sample.sample.generation,snapshot.samples,air_lid.samples};
    return true;
}

/* Refuse the menu request before disconnecting the network if the
 * current sensors cannot support sleep. Recheck under the final hold. */
bool smc_air72_sleep_ready(void) {
    struct air72_power_sample sample;
    uint64_t f=lock();
    bool ok=air72_power_sample(&sample);
    unlock(f);
    return ok;
}

static bool air72_dark_sample(struct air72_power_sample *out) {
    return scheduler_home_held() && !power_trace.light_level && air72_power_sample(out);
}

bool smc_air72_sleep_sample(struct air72_power_sample *out) {
    uint64_t f=lock();
    bool ok=air72_dark_sample(out);
    unlock(f);
    return ok;
}

bool smc_air72_sleep_hold(struct air72_power_sample *before) {
    uint64_t f=lock();
    bool ok=!servicing && transaction_boundary() && !battery_metadata &&
        battery_key==AC_BEGIN && sensor_phase==AIR_BATTERY && !probe_inflight &&
        probe.state!=SMC_PROBE_PENDING && air72_dark_sample(before);
    if (ok) {
        desktop_held=true;
        signal_owner=true;
    }
    unlock(f);
    return ok;
}

bool smc_air72_sleep_resume(void) {
    if (!scheduler_home_held() || !signal_owner || !desktop_held || desktop_shared ||
        !air72_power || !working || stopping || servicing || !transaction_boundary() ||
        !signal_info() || transport.result[5]!=0x50) return false;
    uint64_t f=lock();
    /* Keep the worker and generation counter. Drop every cached observation
     * and rediscover the battery keys, fan, light and lid before thawing. */
    battery_cache_begin(&battery,battery.value.epoch+1);
    battery_key=AC_BEGIN;
    battery_metadata=true;
    battery_began=air_battery_due=0;
    sensor_phase=AIR_BATTERY;
    fan_ready=air_lid_ready=false;
    air_lid=(struct air72_lid_status){0};
    snapshot=(struct srv_smc_status){.version=SRV_SMC_VERSION,.state=SRV_SMC_STARTING};
    power_trace=(struct smc_power_trace){0};
    light_target=0;
    signal_owner=desktop_held=false;
    due=timer_ticks();
    scheduler_wake_all(&wake);
    unlock(f);
    return true;
}

#ifdef SRVROS_PRO112_BATTERY_DESKTOP
/* One outstanding sample. The compositor never waits for the SMC.
 * CPU0 calls with IRQs masked. The worker holds servicing until it has
 * published the reply, so the next poll can consume it exactly once. */
static bool lid112_checked, lid112_failed, lid112_pending;
static int lid112_reply=-2;
static uint64_t lid112_tick;

static bool lid112_gap(void) {
    return transaction_boundary() && stage==4 && battery_key==AC_BEGIN &&
        !light_busy && !light_pending && !light_closing && probe.state!=SMC_PROBE_PENDING &&
        snapshot.state==SRV_SMC_ACTIVE;
}

int smc_pro112_lid(void) {
    if (!pro112_keys || !working || stopping || lid112_failed) return -1;
    if (servicing || !lid112_gap() || lid112_pending) return -2;
    if (lid112_reply>=0) {
        int lid=lid112_reply;
        lid112_reply=-2;
        if (timer_ticks()-lid112_tick<=50) return lid;
    }
    if (timer_ticks()<fan_deadline) {
        lid112_pending=true;
        due=timer_ticks();
        scheduler_wake_all(&wake);
    }
    return -2;
}

static int read_lid112(void) {
    bool info=!lid112_checked;
    if (!boot_transaction(info, "MSLD")) {
        lid112_failed=true;
        fault(transport.error ? transport.error : 0x108);
        return -1;
    }
    if (info) {
        lid112_checked=metadata(transport.result,1,"ui8 ");
        lid112_failed=!lid112_checked;
        return lid112_checked ? -2 : -1;
    }
    if (transport.result[0]>1) { lid112_failed=true;return -1; }
    return transport.result[0];
}

int smc_pro112_lid_parked(void) {
    if (!pro112_keys || !working || stopping || !lid112_checked || lid112_failed ||
        servicing || lid112_pending || !lid112_gap()) return -1;
    return read_lid112();
}

bool smc_pro112_keyboard_sleep(bool dark) {
    if (!pro112_keys || !working || !lid112_checked || servicing || !transaction_boundary() ||
        stage!=4 || light_busy || light_pending || light_closing) return false;
    /* LKSB is write-only. Never guess an inherited brightness. Preserve
     * the user's last confirmed target and all key/slider counters. */
    unsigned level=power_trace.light_level;
    if (!level) return true;
    if (!light_ready() || level>255) return false;
    if (trial_write("LKSB",(const uint8_t[2]){dark?0:(uint8_t)level,0})) return true;
    power_trace.light_errors++;
    fault(0x107);
    return false;
}
#else
int smc_pro112_lid(void) { return -1; }
int smc_pro112_lid_parked(void) { return -1; }
bool smc_pro112_keyboard_sleep(bool dark) { (void)dark;return false; }
#endif

/* The worker consumes only the latest requested target. A new key
 * builds on pending input even while the preceding write is in flight. */
static int request_light(int absolute,bool raise) {
    uint64_t f=lock();
    int result=-1;
    if(light_closing || !light_ready() || (absolute>=0 && (!full_range || absolute>255))) {
        power_trace.light_unready++;goto refused;
    }
    bool first=!power_trace.light_baseline;
    if((light_pending || light_busy) && (!full_range || (first && require_off))) {
        power_trace.light_busy++;result=-2;goto refused;
    }
    if(first && require_off && (raise || absolute>=0)) {
        power_trace.light_first++;result=-3;goto refused;
    }
    unsigned level=light_pending || light_busy?light_target:power_trace.light_level;
    unsigned limit=full_range?255:64;
    unsigned next;
    if(absolute>=0) next=(unsigned)absolute;
    else if(!full_range) next=raise?level+32:level?level-32:0;
    else if(raise) next=level>=240?255:level+16;
    else next=level==255?240:level>16?level-16:0;
    if(next>limit || (!first && next==level)) {
        power_trace.light_limits++;result=-4;goto refused;
    }
    if(absolute>=0) power_trace.light_slider++;
    if(light_pending) power_trace.light_merged++;
    light_target=next;light_pending=true;
    due=timer_ticks();
    scheduler_wake_all(&wake);
    unlock(f);
    return (int)next;
refused:
    power_trace.light_refused++;
    unlock(f);
    return result;
}
int smc_air62_light_key(bool raise) { return request_light(-1,raise); }
/* -1 unavailable, -2 unknown until the first explicit command. */
int smc_air62_slider(int level) {
    if(level>=0) return request_light(level,false);
    uint64_t f=lock();
    int value=-1;
    if(full_range && light_ready() && !light_closing && air71_keys && !power_trace.light_baseline)
        value=-2;
    else if(full_range && light_ready() && !light_closing)
        value=light_pending || light_busy?(int)light_target:
            power_trace.light_baseline?(int)power_trace.light_level:-2;
    unlock(f);
    return value;
}

static void air_light_step(void) {
    uint64_t f=lock();
    bool restore=stopping || light_closing;
    unsigned target=restore?0:light_target;
    light_pending=false;light_busy=true;
    unlock(f);
    const uint8_t bytes[2]={(uint8_t)target,0};
    bool ok=(full_range?target<=255:(target<=64 && !(target%32))) && trial_write("LKSB",bytes);
    /* After an ambiguous command, retry only off, with a fresh idle check.
     * Quarantine the worker if command completion was uncertain. */
    bool recovered=!ok && trial_write("LKSB",(const uint8_t[2]){0,0});
    f=lock();
    light_busy=false;
    if(ok) {
        if(restore) power_trace.light_auto_off++;
        else if(!power_trace.light_baseline) power_trace.light_baseline=1;
        else if(target>power_trace.light_level) power_trace.light_up++;
        else if(target<power_trace.light_level) power_trace.light_down++;
        if(target>power_trace.light_peak) power_trace.light_peak=target;
        power_trace.light_level=target;
        power_trace.light_off=target==0;
    } else {
        power_trace.light_errors++;
        power_trace.light_off=recovered;
        if(recovered) power_trace.light_level=0;
    }
    due=timer_ticks()+1;
    if((combined || pro112_keys) && !restore && !light_pending && fan_deadline>due) due=fan_deadline;
    unlock(f);
    if(!ok) fault(0x107);
}
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
static bool keyboard_write(void *unused,const uint8_t bytes[2]) {
    (void)unused;return trial_write("LKSB",bytes);
}
static void keyboard_step(void) {
    struct smc_keyboard_trial_binding binding={0};
    struct smc_keyboard_trial_original original={0};
    bool owned=smc_vm_keyboard_binding(&binding,&original);
    /* Validate retained metadata; a later fan read may reuse transport.result. */
    binding.metadata_verified=owned && probe.kind==SMC_PROBE_KEYBOARD && probe.state==SMC_PROBE_DONE &&
        probe.metadata[0]==2 && probe.metadata[1]=='{' && probe.metadata[2]=='l' &&
        probe.metadata[3]=='k' && probe.metadata[4]=='b' && (probe.metadata[5]&0x40);
    const struct smc_keyboard_trial_backend backend={NULL,keyboard_write};
    struct smc_keyboard_trial_result result=smc_keyboard_trial_run(&binding,&original,&backend,owned,(uint8_t)keyboard_level);
    uint64_t f=lock();keyboard_trial.result=result;
    keyboard_trial.state=result.outcome==SMC_KEYBOARD_TRIAL_UNCERTAIN ? SMC_KEYBOARD_LOCKED : SMC_KEYBOARD_COMPLETE;
    unlock(f);
    if(result.outcome==SMC_KEYBOARD_TRIAL_UNCERTAIN) { fault(SMC_KEYBOARD_RESTORE_UNCONFIRMED);return; }
    due=timer_ticks()+1;
}
#endif
bool smc_keyboard_trial_request(unsigned level) {
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
    uint64_t f=lock();
    if(level>255 || !working || snapshot.state!=SRV_SMC_ACTIVE ||
       keyboard_trial.state==SMC_KEYBOARD_PENDING || keyboard_trial.state==SMC_KEYBOARD_LOCKED ||
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
       fan_trial.state==SMC_FAN_PENDING || fan_trial.state==SMC_FAN_LOCKED ||
#endif
       probe.state==SMC_PROBE_PENDING || probe.kind!=SMC_PROBE_KEYBOARD || probe.state!=SMC_PROBE_DONE) {
        unlock(f);return false;
    }
    keyboard_level=level;keyboard_trial=(struct smc_keyboard_trial_status){.state=SMC_KEYBOARD_PENDING};
    due=timer_ticks();unlock(f);return true;
#else
    (void)level;return false;
#endif
}
void smc_keyboard_trial_status(struct smc_keyboard_trial_status *out) {
    if(!out)return;
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
    uint64_t f=lock();*out=keyboard_trial;unlock(f);
#else
    *out=(struct smc_keyboard_trial_status){.state=SMC_KEYBOARD_IDLE};
#endif
}
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
static void fan_key(enum smc_fan_word word,unsigned fan,char key[4]) {
    if(word==SMC_FAN_MODE) { key[0]='F';key[1]='S';key[2]='!';key[3]=' ';return; }
    key[0]='F';key[1]=(char)('0'+fan);
    key[2]=word==SMC_FAN_TARGET?'T':'M';
    key[3]=word==SMC_FAN_TARGET?'g':word==SMC_FAN_MINIMUM?'n':'x';
}
/* A fresh transport is permitted only after independent idle proof; this also
 * prevents recovery from sending commands to an ambiguously busy controller. */
static bool fan_read_key(const char key[4],bool info,uint8_t *out,unsigned bytes) {
    if(fan_unconfirmed)return false;
    if(!trial_wait(false)) { fan_unconfirmed=true;return false; }
    struct smc_transport t;smc_transport_init(&t,transport.io);
    if(!smc_transport_begin(&t,info,key,bytes,timer_monotonic_us()))return false;
    int result=0;
    for(unsigned n=0;n<4096 && !result;n++) {
        result=smc_transport_poll(&t,timer_monotonic_us());
        if(!result && !timer_delay_us(8)) { smc_transport_cancel(&t);result=-1; }
    }
    if(result!=1) {
        if(!trial_wait(false))fan_unconfirmed=true;
        return false;
    }
    for(unsigned n=0;n<bytes;n++)out[n]=t.result[n];
    return true;
}
static bool fan_read(void *ctx,enum smc_fan_word word,unsigned fan,uint16_t *value) {
    (void)ctx;char key[4];uint8_t bytes[2];fan_key(word,fan,key);
    if(!fan_read_key(key,false,bytes,2))return false;
    *value=((uint16_t)bytes[0]<<8)|bytes[1];return true;
}
static bool fan_write(void *ctx,enum smc_fan_word word,unsigned fan,uint16_t value) {
    (void)ctx;if(fan_unconfirmed)return false;
    char key[4];fan_key(word,fan,key);
    const uint8_t bytes[2]={(uint8_t)(value>>8),(uint8_t)value};
    return trial_write(key,bytes);
}
static bool fan_metadata(unsigned fan) {
    for(unsigned w=0;w<4;w++) {
        char key[4];uint8_t data[6];fan_key((enum smc_fan_word)w,fan,key);
        if(!fan_read_key(key,true,data,6))return false;
        const char *type=w==SMC_FAN_MODE?"ui16":"fpe2";
        if(data[0]!=2 || data[1]!=(uint8_t)type[0] || data[2]!=(uint8_t)type[1] ||
           data[3]!=(uint8_t)type[2] || data[4]!=(uint8_t)type[3] ||
           (data[5] & (w<=SMC_FAN_TARGET?0xc0:0x80)) != (w<=SMC_FAN_TARGET?0xc0:0x80)) return false;
    }
    return true;
}
static void fan_step(void) {
    struct smc_fan_trial_binding binding={0};fan_unconfirmed=false;
    bool owned=smc_vm_fan_binding(&binding);
    bool metadata_ok=owned && fan_metadata(fan_selected);
    binding.metadata_verified=metadata_ok;
    if(binding.fan_count!=expected_fans)binding.exact_identity=false;
    const struct smc_fan_trial_backend backend={NULL,fan_read,fan_write};
    struct smc_fan_trial_result result=smc_fan_trial_run(&binding,&backend,owned,fan_selected,(uint16_t)fan_target);
    if(fan_unconfirmed) {
        result.outcome=SMC_FAN_TRIAL_UNCERTAIN;
        result.restoration_verified=false;
    }
    uint64_t f=lock();fan_trial.result=result;
    fan_trial.state=result.outcome==SMC_FAN_TRIAL_UNCERTAIN?SMC_FAN_LOCKED:SMC_FAN_COMPLETE;
    unlock(f);
    if(result.outcome==SMC_FAN_TRIAL_UNCERTAIN) { fault(SMC_FAN_TRIAL_UNCONFIRMED);return; }
    due=timer_ticks()+1;
}
#endif
bool smc_fan_trial_request(unsigned fan,unsigned target) {
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
    uint64_t f=lock();
    if(fan>=expected_fans || target>65535 || !working || snapshot.state!=SRV_SMC_ACTIVE ||
       fan_trial.state==SMC_FAN_PENDING || fan_trial.state==SMC_FAN_LOCKED ||
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
       keyboard_trial.state==SMC_KEYBOARD_PENDING || keyboard_trial.state==SMC_KEYBOARD_LOCKED ||
#endif
       probe.state==SMC_PROBE_PENDING) { unlock(f);return false; }
    fan_selected=fan;fan_target=target;fan_trial=(struct smc_fan_trial_status){.state=SMC_FAN_PENDING};
    due=timer_ticks();unlock(f);return true;
#else
    (void)fan;(void)target;return false;
#endif
}
void smc_fan_trial_status(struct smc_fan_trial_status *out) {
    if(!out)return;
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
    uint64_t f=lock();*out=fan_trial;unlock(f);
#else
    *out=(struct smc_fan_trial_status){.state=SMC_FAN_IDLE};
#endif
}
/* Stop at a transaction boundary without reclassifying an in-flight reply. */
static void stop_at_boundary(void) {
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
    if(monitor112() && trial_power.value.state!=BATTERY_SERVICE_FAULTED)
        trial_power.value.state=BATTERY_SERVICE_STOPPED;
#endif
    if(probe.state==SMC_PROBE_PENDING)
        probe=(struct smc_probe_result){.kind=probe.kind,.state=SMC_PROBE_REFUSED};
    working=false;
}
static void service_transaction(void) {
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
    if (lid112_pending) {
        /* Drop the request if a key or a fan sample became due first.
         * The desktop will ask again. Never splice a telemetry pair. */
        lid112_pending=false;
        if (!stopping && lid112_gap() && timer_ticks()<fan_deadline) {
            lid112_reply=read_lid112();
            uint64_t f=lock();
            lid112_tick=timer_ticks();
            due=light_pending ? lid112_tick : fan_deadline;
            unlock(f);
            return;
        }
    }
#endif
    if(light_enabled && transaction_boundary()) {
        if(stopping && power_trace.light_level) { air_light_step();return; }
        /* Pro writes use the idle gap after telemetry, never the gap
         * between F0Ac and F1Ac or within an AC-bracketed sample. */
        if(!stopping && light_pending && !sensor_phase && battery_key==AC_BEGIN &&
           (!pro112_keys || (stage==4 && timer_ticks()<fan_deadline)) &&
           (!combined || (!battery_mode && probe.state!=SMC_PROBE_PENDING && timer_ticks()<fan_deadline))) {
            air_light_step();return;
        }
    }
    if(stopping && transaction_boundary()) { stop_at_boundary();return; }
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
    if(fan_trial.state==SMC_FAN_PENDING &&
       (transport.phase==SMC_IDLE || transport.phase==SMC_DONE)) { fan_step();return; }
#endif
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
    if(keyboard_trial.state==SMC_KEYBOARD_PENDING &&
       (transport.phase==SMC_IDLE || transport.phase==SMC_DONE)) { keyboard_step();return; }
#endif
    /* A metadata transaction can span worker slices before probe_stage
     * changes. Never let the fan or battery decoder consume that reply. */
    if(probe.state==SMC_PROBE_PENDING && (probe_inflight || transaction_boundary())) {
        probe_inflight=true;
        probe_step();
        if(probe.state!=SMC_PROBE_PENDING) {
            probe_inflight=false;
            if((fan_keys() || pro112_keys) && light_enabled && probe.kind==SMC_PROBE_KEYBOARD) {
                uint64_t f=lock();
                power_trace.keyboard_checked=1;
                power_trace.keyboard_attributes=probe.metadata[5];
                power_trace.keyboard_match=probe.state==SMC_PROBE_DONE && probe.metadata[5]==0x50;
                due=timer_ticks()+(pro112_keys?1:100);
                unlock(f);
            } else if(illumination) {
                const uint8_t *m=probe.metadata;
                console_printf("pro121-light: generation=%u key=%s state=%u size=%u type=%x flags=%x valid=%u raw=%u word2=%u word4=%u word6=%u word8=%u us=%u error=%u\n",
                    battery_generation,probe.kind==SMC_PROBE_KEYBOARD?"LKSB":"ALV0",
                    (uint64_t)probe.state,(uint64_t)m[0],
                    ((uint64_t)m[1]<<24)|((uint64_t)m[2]<<16)|((uint64_t)m[3]<<8)|m[4],
                    (uint64_t)m[5],(uint64_t)probe.als_valid,(uint64_t)probe.alv0_raw_level,
                    ((uint64_t)probe.value[2]<<8)|probe.value[3],
                    ((uint64_t)probe.value[4]<<8)|probe.value[5],
                    ((uint64_t)probe.value[6]<<8)|probe.value[7],
                    ((uint64_t)probe.value[8]<<8)|probe.value[9],
                    probe.sampled_us,(uint64_t)probe.error);
                uint64_t f=lock();
                if(probe.kind==SMC_PROBE_KEYBOARD && light_enabled) {
                    power_trace.keyboard_checked=1;
                    power_trace.keyboard_attributes=m[5];
                    power_trace.keyboard_match=probe.state==SMC_PROBE_DONE && m[5]==0x50;
                } else if(probe.kind==SMC_PROBE_ALS) {
                    ambient_us=probe.als_valid?probe.sampled_us:0;
                    ambient_raw=((uint32_t)probe.value[2]<<8)|probe.value[3];
                }
                due=light_pending?timer_ticks()+1:resume_due;
                unlock(f);
                if(probe.kind==SMC_PROBE_ALS && !probe.als_valid)illumination=false;
            }
        }
        return;
    }
    if(transaction_boundary()) {
        const char *key=battery_mode?battery_keys[battery_key].name:stage<2?"FNum":(stage==3 || stage==5)?"F1Ac":"F0Ac";
        bool info=battery_mode?battery_metadata:stage==0 || stage==2 || stage==3;
        unsigned size=info?6:battery_mode?battery_keys[battery_key].size:stage==1?1:2;
        uint64_t now=timer_monotonic_us();
        /* Share the worker, never interleave a battery sample or a light command. */
        if(air_lid_ready && !sensor_phase && battery_key==AC_BEGIN && timer_ticks()<air_battery_due)
            sensor_phase=AIR_LID;
#ifdef SRVROS_PRO112_BATTERY_INFO
#ifdef SRVROS_PRO112_BATTERY_VALUES
        if(stage==PRO112_VALUES) {
            if(battery_key>AC_END || battery_metadata || battery_mode || sensor_phase ||
               !info_target || info_matches!=(1u<<AC_END)-1 || !sample_due112()) {
                fault(0x108);return;
            }
            key=battery_keys[battery_key].name;
            info=false;
            size=battery_keys[battery_key].size;
            if(battery_key==AC_BEGIN)battery_began=now;
        } else
#endif
        if(stage==PRO112_KEY_INFO) {
            if(info_index>=AC_END || battery_mode || sensor_phase) { fault(0x108);return; }
            key=battery_keys[info_index].name;
            info=true;
            size=6;
        } else
#endif
        if(sensor_phase) {
            key=sensor_key();
            info=sensor_phase!=AIR_COUNT && sensor_phase!=AIR_FAN && sensor_phase!=AIR_LID;
            size=info?6:(sensor_phase==AIR_COUNT || sensor_phase==AIR_LID)?1:2;
        } else if(battery_mode && !info && battery_key==AC_BEGIN) battery_began=now;
        if(!smc_transport_begin(&transport,info,key,size,now)) { fault(0x100);return; }
    }
    int result=0;
    /* Bounded short service slice, with interrupts enabled by the scheduler. */
    for(unsigned i=0;i<32 && !result;i++) {
        result=smc_transport_poll(&transport,timer_monotonic_us());
        if(!result && !timer_delay_us(8)) { smc_transport_cancel(&transport);result=-1; }
    }
    due=timer_ticks()+1;
    if(result<0) { fault(transport.error);return; }
    if(!result)return;
    if(sensor_phase) { sensor_reply();return; }
    if(battery_mode) { battery_reply();return; }
    uint64_t f=lock();snapshot.transactions++;snapshot.last_status=transport.status;unlock(f);
#ifdef SRVROS_PRO112_BATTERY_INFO
#ifdef SRVROS_PRO112_BATTERY_VALUES
    if(stage==PRO112_VALUES) { battery_reply();return; }
#endif
    if(stage==PRO112_KEY_INFO) {
        const uint8_t *p=transport.result;
        unsigned i=info_index++;
        bool match=metadata(p,battery_keys[i].size,battery_keys[i].type);
        match=match && p[5]==(i==CURRENT?0x81:0x80);
        if(match)info_matches|=1u<<i;
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
        else {
            uint64_t irq=lock();
            trial_power.value.state=BATTERY_SERVICE_UNAVAILABLE;
            unlock(irq);
        }
#endif
        uint32_t type=((uint32_t)p[1]<<24)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<8)|p[4];
        console_printf("pro112-smc-info: key=%s size=%u type=%x flags=%x match=%u fans=%u\n",
            battery_keys[i].name,(uint64_t)p[0],(uint64_t)type,(uint64_t)p[5],(uint64_t)match,snapshot.samples);
        pro112_schedule_pair();
        return;
    }
#endif
    if((stage==0 && !metadata(transport.result,1,"ui8 ")) ||
       ((stage==2 || stage==3) && !metadata(transport.result,2,"fpe2"))) { fault(0x101);return; }
    if(stage==1) {
        if(transport.result[0]!=expected_fans) { fault(0x102);return; }
        f=lock();snapshot.fan_count=expected_fans;unlock(f);
    }
    if(stage<2)stage++;
    else if(stage==2)stage=expected_fans==2?3:4;
    else if(stage==3)stage=4;
    else if(stage==4 && expected_fans==2) {
        pending_fan0=smc_fan_millirpm(transport.result);stage=5;
    } else {
        f=lock();
        snapshot.fan_millirpm=expected_fans==2?pending_fan0:smc_fan_millirpm(transport.result);
        snapshot.fan1_millirpm=expected_fans==2?smc_fan_millirpm(transport.result):0;
        snapshot.sampled_us=timer_monotonic_us();snapshot.samples++;
        snapshot.flags=SRV_SMC_FAN_VALID;snapshot.state=SRV_SMC_ACTIVE;unlock(f);
        stage=4;
#ifdef SRVROS_PRO112_BATTERY_INFO
        if(info_target && expected_fans==2 && !combined && !desktop_shared && !stopping) {
            if(info_index<AC_END) {
                stage=PRO112_KEY_INFO;
                if(pro112_keys && snapshot.samples==1)smc_probe_request(SMC_PROBE_KEYBOARD,0);
                return;
            }
#ifdef SRVROS_PRO112_BATTERY_VALUES
            if(info_matches==(1u<<AC_END)-1 && sample_due112()) {
#ifndef SRVROS_PRO112_BATTERY_DESKTOP
                if(!battery_generation)battery_cache_begin(&trial_power,1);
#endif
                stage=PRO112_VALUES;
                return;
            }
#endif
            pro112_schedule_pair();
            return;
        }
#endif
        /* One metadata-only request after the first valid fan transaction.
         * LKSB is write-only. Require an explicit off command before raising. */
        if(fan_keys() && light_enabled && snapshot.samples==1 &&
           smc_probe_request(SMC_PROBE_KEYBOARD,0))return;
        if(combined || desktop_shared)battery_mode=true;
        else due=timer_ticks()+(air71_keys && light_pending?1:100);
    }
}
static void step(void) {
    uint64_t f = lock();
    if (!working || desktop_held) { unlock(f); return; }
    servicing = true;
    unlock(f);
    service_transaction();
    f = lock();
    servicing = false;
    unlock(f);
}

/* Lid reads run with interrupts masked. A caller can yield to retire
 * other devices while holding this reservation. Never interrupt a key
 * transaction, including the interval between DONE and reply decoding. */
bool smc_desktop_hold(void) {
    uint64_t f = lock();
    bool available = !desktop_shared || (!servicing && !desktop_held && transaction_boundary());
    if (available && desktop_shared) desktop_held = true;
    unlock(f);
    return available;
}

void smc_desktop_release(bool woke) {
    uint64_t f = lock();
    if (desktop_shared && desktop_held) {
        if (!lid_probe) working = false;
        if (woke && working) {
            /* Never splice two sides of a sleep into one AC sample. */
            battery_cache_begin(&battery, battery.value.epoch + 1);
            battery_key = AC_BEGIN;
            battery_metadata = true;
            battery_mode = false;
            stage = 0;
            snapshot.flags = 0;
            snapshot.state = SRV_SMC_STARTING;
            due = timer_ticks();
        }
        desktop_held = false;
    }
    unlock(f);
}

static void worker(void *arg) { (void)arg;for(;;) {
    if(!working) { scheduler_wait(&wake,ready,0);continue; }
    scheduler_wait_timeout(&wake,ready,0,desktop_held ? timer_ticks()+1 : due);if(ready(0))step();
} }
bool smc_desktop_start(void) {
    if (!initialized || !pro81 || !lid_probe || working || stopping || desktop_shared ||
        !transaction_boundary()) return false;
    battery_cache_begin(&battery, 1);
    battery_key = AC_BEGIN;
    battery_metadata = true;
    battery_mode = false;
    snapshot.state = SRV_SMC_STARTING;
    stage = 0;
    desktop_shared = working = true;
    due = timer_ticks();
    if (scheduler_spawn_io_service("smc", worker, 0, ready)) return true;
    desktop_shared = working = false;
    snapshot.state = SRV_SMC_UNAVAILABLE;
    battery.value.state = BATTERY_SERVICE_UNAVAILABLE;
    battery.value.error = BATTERY_SERVICE_SPAWN;
    return false;
}

static void smc_start(bool read_battery,bool with_power) {
    if(initialized)return;
    initialized=true;battery_mode=read_battery;combined=with_power;
#ifndef SRVROS_SMC_VM_FIXTURE
    struct smc_io io={0,status,data,command,argument};
    bool admitted=timer_reference_ready() && ((air62_power || air72_power)?air_battery_target():target());
#else
    struct smc_io io={0};
    bool admitted=!read_battery && timer_reference_ready() && smc_vm_fixture_io(&io,&expected_fans) &&
        expected_fans && expected_fans<=2 && io.status && io.read && io.command && io.argument;
#endif
    if(battery_mode || combined) {
        battery_cache_begin(&battery,1);battery_metadata=true;
        if(!admitted || !(combined?pro121:(pro81 || air62_power || air72_power))) {
            battery.value.state=BATTERY_SERVICE_UNAVAILABLE;
            if(combined) { snapshot.state=SRV_SMC_UNAVAILABLE;smc_print_status(); }
            return;
        }
    }
    if(!battery_mode) {
        snapshot.state=SRV_SMC_UNAVAILABLE;
        if(!admitted) { smc_print_status();return; }
        snapshot.state=SRV_SMC_STARTING;
    }
    if(fan_keys() && !battery_mode && !combined && expected_fans==1) {
        light_enabled=require_off=true;
        full_range=air61_keys && air61_target;
    }
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
    if(monitor112()) {
        battery_cache_begin(&trial_power,1);
        /* No light writes on startup. The first explicit key or slider
         * command selects an absolute level, starting at dark for F6. */
        if(!battery_mode && !combined && display_profile_is_pro112_board())
            pro112_keys=light_enabled=full_range=true;
    }
#endif
    smc_transport_init(&transport,io);
    working=true;due=timer_ticks();
    if(!scheduler_spawn_io_service("smc",worker,0,ready)) {
        working=false;
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
        if(monitor112())trial_power.value.state=BATTERY_SERVICE_UNAVAILABLE;
#endif
        if(battery_mode || combined) { battery.value.state=BATTERY_SERVICE_UNAVAILABLE;battery.value.error=BATTERY_SERVICE_SPAWN; }
        if(!battery_mode) { snapshot.state=SRV_SMC_UNAVAILABLE;snapshot.error=0x103; }
    }
    if(!battery_mode)smc_print_status();
}
void smc_init(void) { smc_start(false,false); }
void smc_air71_keys_init(bool range) {
    if(initialized)return;
    air71_keys=true;
    smc_init();
    if(air71_target && light_enabled && working)full_range=range;
}
/* The GUI is detached. Discard queued changes and let the sole worker
 * finish any in-flight command, then return to dark at a transaction
 * boundary. Leave fan sampling alive for the next Home session. */
bool smc_air71_light_finish(void) {
    if(!air71_keys || !light_enabled)return true;
    uint64_t start=timer_monotonic_us(),f=lock();
    light_closing=true;
    if(light_pending) { light_pending=false;power_trace.light_refused++; }
    for(;;) {
        if(!light_busy && !light_pending) {
            if(power_trace.light_errors)break;
            if(!power_trace.light_level) {
                power_trace.light_baseline=0;
                light_closing=false;
                unlock(f);
                return true;
            }
            if(!light_ready())break;
            light_target=0;light_pending=true;due=timer_ticks();
            scheduler_wake_all(&wake);
        }
        if(!working || timer_monotonic_us()-start>=600000)break;
        unlock(f);
        scheduler_yield();
        f=lock();
    }
    unlock(f);
    return false;
}
void smc_air61_keys_init(void) {
    if(initialized)return;
    air61_keys=true;
    smc_init();
}
bool smc_pro121_power_init(bool read_light,bool keyboard) {
    if(initialized)return false;
    illumination=read_light;
    smc_start(false,true);
    if(!working || !pro121 || !keyboard || !read_light)return false;
    light_enabled=full_range=true;
    require_off=true;
    return true;
}
void smc_battery_init(void) { smc_start(true,false); }
bool smc_air72_battery_init(void) {
    if(initialized) return false;
    air72_power=true;
    smc_start(true,false);
    return working;
}
bool smc_air62_battery_init(void) {
    if(initialized) return false;
    air62_power=true;
    smc_start(true,false);
    return working;
}
bool smc_air72_lid_status(struct air72_lid_status *out) {
    uint64_t f=lock();
    *out=air_lid;
    out->light_busy=light_pending || light_busy;
    bool ok=air_lid_requested && working && !stopping && !desktop_held &&
        (!power_trace.keyboard_checked || sensor_phase==AIR_LID_INFO || air_lid_ready);
    unlock(f);
    return ok;
}

bool smc_air72_home_init(bool lid) {
    if(initialized) return false;
    air_lid_requested=lid;
    /* Use one transport. Discover FNum, F0Ac and LKSB only after a
     * complete battery sample. The write-only keyboard light needs
     * an explicit F5 to establish off before any raise or slider. */
    air_sensors=true;
    light_enabled=require_off=full_range=true;
    snapshot.state=SRV_SMC_STARTING;
    if(smc_air72_battery_init()) return true;
    snapshot.state=SRV_SMC_UNAVAILABLE;
    return false;
}
bool smc_air62_sensors_init(void) {
    if(initialized) return false;
    air_sensors=true;
    snapshot.state=SRV_SMC_STARTING;
    if(smc_air62_battery_init()) return true;
    snapshot.state=SRV_SMC_UNAVAILABLE;
    return false;
}
bool smc_air62_light_init(void) {
    if(!smc_air62_sensors_init()) return false;
    require_off=true;light_enabled=true;
    return true;
}
bool smc_air62_range_init(bool attended) {
    if(!smc_air62_light_init()) return false;
    full_range=true;
    require_off=attended;
    return true;
}
void smc_power_trace_read(struct smc_power_trace *out) {
    uint64_t f=lock();
    *out=power_trace;
    unlock(f);
}
void smc_battery_status(struct battery_service_status *out) {
    if(!out)return;
    uint64_t f=lock();
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
    if(monitor112()) {
        battery_cache_read(&trial_power,timer_monotonic_us(),out);
        if(out->flags&BATTERY_CACHE_FRESH) {
            fresh_reads++;
            if(out->flags&BATTERY_CACHE_AC_PRESENT)ac_reads++;else dc_reads++;
        }
    } else
#endif
    battery_cache_read(&battery,timer_monotonic_us(),out);
    unlock(f);
}
void smc_status(struct srv_smc_status *out) {
    if(!out)return;
    uint64_t f=lock();
    *out=snapshot;
    if(combined && working && !stopping && illumination && ambient_us && snapshot.state==SRV_SMC_ACTIVE) {
        uint64_t now=timer_monotonic_us();
        if(now>=ambient_us && now-ambient_us<=3000000) {
            out->flags|=SRV_SMC_AMBIENT_VALID;
            out->ambient_raw=ambient_raw;
        }
    }
    unlock(f);
}
bool smc_quiesce(void) {
    uint64_t f=lock();
    stopping=true;
    if(light_pending) {light_pending=false;power_trace.light_refused++;}
    if(!servicing && transaction_boundary() && !light_busy && !power_trace.light_level) stop_at_boundary();
    if(working) { due=timer_ticks();scheduler_wake_all(&wake); }
    unlock(f);
    uint64_t start=timer_monotonic_us();
    while(working && timer_monotonic_us()-start<600000) scheduler_yield();
    return !working && transaction_boundary() &&
        (!light_enabled || (!light_busy && !power_trace.light_level && !power_trace.light_errors));
}
void smc_print_status(void) {
    struct srv_smc_status s;smc_status(&s);
#ifdef SRVROS_PRO112_BATTERY_INFO
#ifdef SRVROS_PRO112_BATTERY_DESKTOP
    if(pro112_keys && stopping && !working)
        console_printf("pro112-keylight: checked=%u match=%u flags=%x first=%u up=%u down=%u slider=%u peak=%u level=%u auto_off=%u errors=%u\n",
            (uint64_t)power_trace.keyboard_checked,(uint64_t)power_trace.keyboard_match,
            (uint64_t)power_trace.keyboard_attributes,(uint64_t)power_trace.light_baseline,
            (uint64_t)power_trace.light_up,(uint64_t)power_trace.light_down,(uint64_t)power_trace.light_slider,
            (uint64_t)power_trace.light_peak,(uint64_t)power_trace.light_level,
            (uint64_t)power_trace.light_auto_off,(uint64_t)power_trace.light_errors);
    if(monitor112() && stopping && !working)
        console_printf("pro112-power-end: phase=%u samples=%u rejected=%u reads=%u ac=%u dc=%u partial=%u fan_half=%u state=%u\n",
            (uint64_t)source_phase,trial_power.value.attempts,trial_power.value.rejected,fresh_reads,
            ac_reads,dc_reads,(uint64_t)battery_key,(uint64_t)(stage==5),(uint64_t)trial_power.value.state);
#endif
    if(stopping && !working)
        console_printf("pro112-smc-end: count=%u mask=%u fans=%u failures=%u\n",
            (uint64_t)info_index,(uint64_t)info_matches,s.samples,s.failures);
#endif
    console_printf("smc: state=%u flags=%x fans=%u fan_millirpm=%u sample_us=%u samples=%u transactions=%u failures=%u error=%u phase=%u status=%x; fan control disabled, native fan reading NOT_TESTED\n",
        (uint64_t)s.state,(uint64_t)s.flags,(uint64_t)s.fan_count,(uint64_t)s.fan_millirpm,s.sampled_us,s.samples,s.transactions,s.failures,(uint64_t)s.error,(uint64_t)s.phase,(uint64_t)s.last_status);
    if(s.fan_count==2)console_printf("smc-fans: fan0_millirpm=%u fan1_millirpm=%u flags=%u sample_us=%u samples=%u\n",
        (uint64_t)s.fan_millirpm,(uint64_t)s.fan1_millirpm,(uint64_t)s.flags,s.sampled_us,s.samples);
    if(s.state==SRV_SMC_FAULT) {
#ifdef SRVROS_SMC_FAN_VM_FIXTURE
        if(s.error==SMC_FAN_TRIAL_UNCONFIRMED) {
            console_write("smc: fan trial unconfirmed; worker quarantined\n");
            return;
        }
#endif
#ifdef SRVROS_SMC_KEYBOARD_VM_FIXTURE
        if(s.error==SMC_KEYBOARD_RESTORE_UNCONFIRMED) {
            console_write("smc: keyboard restore unconfirmed; worker quarantined\n");
            return;
        }
#endif
        /* A failed worker is quarantined, so this retained reply is stable.
         * Repeat it at desktop exit in case the original failure scrolled out
         * of the bounded boot log. The optional discovery API may also query its fixed, documented keys. */
        uint64_t bytes=0;char key[5]={0};
        for(unsigned i=0;i<4;i++)key[i]=transport.key[i]>=32&&transport.key[i]<=126?transport.key[i]:'?';
        for(unsigned i=0;i<transport.received && i<6;i++)bytes|=(uint64_t)transport.result[i]<<(i*8);
        console_printf("smc: failed-key=%s stage=%u command=%x requested=%u received=%u first_bytes_le=%x\n",
            key,(uint64_t)stage,(uint64_t)transport.command,(uint64_t)transport.length,(uint64_t)transport.received,bytes);
    }
}
