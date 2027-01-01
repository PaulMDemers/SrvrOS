/* A one-shot internal radio client. The boot CPU maps both BARs before
 * creating user address spaces. Home keeps the same kernel mappings and
 * DMA allocation through TCP service and retirement. INTx stays masked. */
#include "bcm4360_sta.h"
#include <srvros/console.h>
#include <srvros/wpa2_ccmp.h>
#include <srvros/wpa2_nonce.h>
#include <srvros/wpa2_crypto.h>
#include <srvros/display_profile.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>

enum { MEM=2, MASTER=4, INTX_OFF=1024,
       PAGES=520, ARENA=1024, WINDOW=0x80, COMMON=0x18000000 };
#ifdef SRVROS_BCM4360_MODEL
static uint64_t aperture;
#else
static const uint64_t aperture=0xffffc001f0000000ull;
#endif
/* Each board has a contiguous 2 MiB RAM BAR followed by 32 KiB of
 * registers. Never derive an MMIO address from an unverified device. */
static const struct air_layout { uint32_t ram,regs; }
    air71={0xc1000000u,0xc1200000u}, air72={0xc1000000u,0xc1200000u}, air61={0xb0400000u,0xb0600000u};
static const struct air_layout *layout;
#ifdef SRVROS_PRO112_WIFI
/* Captured 02:00.0, independently of the Air layout on bus 3. */
static const struct air_layout pro112={0xa0400000u,0xa0600000u};
static bool pro_home(void) { return layout==&pro112; }
#else
static bool pro_home(void) { return false; }
#endif
/* Air6,1 permissions are tied to the exact boot recipe. The attach
 * profile has no second claim. Ordinary desktop has no entry. */
static const struct air61_profile {
    const char *name;
    enum sta_mode mode;
    bool dma, hold, probe, associate, wpa, network;
} air61_profiles[]={
    [AIR_BCM_ATTACH]  ={.name="attach-only"},
    [AIR_BCM_PREPARE] ={.name="prepare",.mode=STA_PREPARE},
    [AIR_BCM_PASSIVE] ={.name="passive",.mode=STA_PASSIVE,.dma=true},
    [AIR_BCM_HOLD]    ={.name="tx-hold",.mode=STA_TX_HOLD,.dma=true,.hold=true},
    [AIR_BCM_PROBE]   ={.name="probe-once",.mode=STA_PROBE_ONCE,.dma=true,.hold=true,.probe=true},
    [AIR_BCM_ASSOC]   ={.name="associate",.mode=STA_ASSOCIATE,.dma=true,.hold=true,.probe=true,.associate=true},
    [AIR_BCM_WPA]     ={.name="wpa-proof",.mode=STA_ASSOCIATE,.dma=true,.hold=true,.probe=true,.associate=true,.wpa=true},
    [AIR_BCM_CHECK]   ={.name="check",.mode=STA_ASSOCIATE,.dma=true,.hold=true,.probe=true,.associate=true,.wpa=true,.network=true},
    [AIR_BCM_HOME]    ={.name="home",.mode=STA_ASSOCIATE,.dma=true,.hold=true,.probe=true,.associate=true,.wpa=true,.network=true},
    [AIR_BCM_PROFILES]={.name="profiles",.mode=STA_ASSOCIATE,.dma=true,.hold=true,.probe=true,.associate=true,.wpa=true,.network=true},
};
static const struct air61_profile *air61_trial;
static const struct pci_device *card;
static struct sta_result air_result,radio_result;
static struct sta_scan scan,focused;
static bool passive,tx_hold,probe_once_mode,association_mode;
static struct sta_link link_result;
static struct sta_probe probe_result;
static struct sta_hold proposal;
static bool preparing, probe_passed, probed, receiving, exposed;
static const char *phase="not-run";
static unsigned chip, erom, command, cap_pm, cap_pcie, power, config_refused, refused_value;
#ifdef SRVROS_AIR62_WIFI
#include "../src/air62_wifi.h"
static struct air62_wifi_status air62_session;
static unsigned air62_rows;
#endif
static bool matched, retired=true, passed;
static unsigned pcie2, wrapper_pages, translated, rom_words, rejected, cap_header;
static unsigned rom_component, rom_descriptor, rom_revision;
static uint64_t elapsed;

/* Only the BAR window registers can change. Never forward a write to PCI
 * command, interrupt routing, resources, link controls or power management. */
static const unsigned windows[]={ WINDOW,0x70,0x74,0x78,0x84 };
static uint16_t air72_control;
static uint32_t original[sizeof windows/sizeof *windows];
static bool changed[sizeof windows/sizeof *windows];

static unsigned cfg_read(unsigned offset) { return pci_read_config32(card,offset); }
/* Decode the BCMA interconnect ROM before trusting a wrapper address.
 * Each optional 64-bit address and size word belongs to the descriptor
 * before it, even when it happens to resemble a core or a terminator. */
static bool read_layout(const volatile uint32_t *rom,unsigned count) {
    unsigned id=0, cores=0, pages=0, gen2=0;
    bool common=false, d11=false;
    rom_words=0;
    while(rom_words<count) {
        unsigned w=rom[rom_words++];
        rom_descriptor=w;
        if(w==15) {
            if(!common || !d11 || !gen2 || (pages&3)!=3)return false;
            pcie2=gen2;
            wrapper_pages=pages;
            return true;
        }
        if(!(w&1))return false;
        if((w&15)==1) {
            if(rom_words>=count)return false;
            unsigned b=rom[rom_words++];
            rom_component=w;rom_revision=b;
            if((b&15)!=1 || ++cores>32)return false;
            id=(w>>20)==0x4bf?(w>>8)&0xfff:0;
            if(id==0x83c) {
                if(gen2)return false;
                gen2=b>>24;
            }
            if(id==0x812 && b>>24!=42)return false;
            continue;
        }
        if(!cores)return false;
        if((w&15)==3)continue;
        if((w&7)!=5)return false;
        bool page=!(w&0x30);
        if(w&8) {
            if(rom_words>=count)return false;
            if(rom[rom_words++])page=false;
        }
        if((w&0x30)==0x30) {
            if(rom_words>=count)return false;
            unsigned size=rom[rom_words++];
            if(size&8) {
                if(rom_words>=count)return false;
                rom_words++;
            }
        }
        if(!page)continue;
        unsigned addr=w&~4095u;
        if(!(w&0xfc0)) {
            if(id==0x800 && addr==COMMON)common=true;
            if(id==0x812 && addr==COMMON+4096)d11=true;
        }
        if((w&0x80) && addr>=0x18100000 && addr<0x18120000)
            pages|=1u<<((addr-0x18100000)/4096);
    }
    return false;
}

static bool cfg_write(unsigned offset,unsigned value) {
    /* STA can request the legacy WIN2 during enumeration. On the Air
     * PCIe capability space starts there. Only translate actual BCMA
     * wrapper selections to the verified Gen2 WIN2 at 0x70. Capability
     * reads still see the real header. */
    if(offset==0xac && cap_pcie==0xac && pcie2 && value>=0x18100000 &&
       value<0x18120000 && !(value&4095) && (wrapper_pages&(1u<<((value-0x18100000)/4096)))) {
        offset=0x70;
        translated++;
    }
    uint32_t current=cfg_read(offset);
    if(current==value)return true;
    if(layout==&air72 && offset==0xb4 && !rejected)
        console_printf("air72-radio-refused: live=%x saved=%x requested=%x\n",
            (uint64_t)current,(uint64_t)air72_control,(uint64_t)value);
    /* During wlc_init the Pro STA asks to route the D11 interrupt.
     * This owner polls. Consume just that request while fenced and
     * leave PCI_INT_MASK and the host interrupt configuration intact. */
    if(pro_home() && preparing && offset==0x94 && current!=UINT32_MAX &&
       value==(current|0x200u) && pci_read_config16(card,4)==(MEM|INTX_OFF))return true;
    for(unsigned i=0;i<sizeof windows/sizeof *windows;i++) {
        if(offset!=windows[i] || original[i]==UINT32_MAX)continue;
        if((value<COMMON || value>=0x18200000 || (value&4095)) && value!=original[i])break;
        changed[i]=true;
        pci_write_config32(card,offset,value);
        return cfg_read(offset)==value;
    }
    if(!rejected++) { config_refused=offset;refused_value=value; }
    return false;
}

static bool identity(const struct pci_device *p) {
    return p && p->bus==(pro_home()?2:3) && !p->device && !p->function && !p->header_type && !p->prog_if &&
        p->bar[0]==(layout->regs|4) && !p->bar[1] && p->bar[2]==(layout->ram|4) && !p->bar[3] &&
        !pci_read_config8(p,0x0e) &&
        p->vendor_id==0x14e4 && p->device_id==0x43a0 && p->revision==3 &&
        p->class_code==2 && p->subclass==0x80 &&
        pci_read_config32(p,0)==0x43a014e4 && pci_read_config32(p,8)==0x02800003 &&
        pci_read_config32(p,0x2c)==(pro_home()?0x0134106b:0x0117106b) &&
        pci_read_config32(p,0x10)==(layout->regs|4) && !pci_read_config32(p,0x14) &&
        pci_read_config32(p,0x18)==(layout->ram|4) && !pci_read_config32(p,0x1c);
}
static bool capabilities(void) {
    if(!(pci_read_config16(card,6)&16))return false;
    unsigned pos=pci_read_config8(card,0x34);
    uint64_t seen=0;
    while(pos) {
        if(pos<0x40 || (pos&3) || (seen&(1ull<<(pos/4))))return false;
        seen|=1ull<<(pos/4);
        unsigned id=pci_read_config8(card,pos);
        if(id==1) {
            if(cap_pm || pos>0xf8)return false;
            cap_pm=pos;
        }
        if(id==0x10) {
            if(cap_pcie || pos>0xf4)return false;
            cap_pcie=pos;
        }
        pos=pci_read_config8(card,pos+1);
    }
    if(cap_pm!=0x48 || cap_pcie!=0xac)return false;
    cap_header=cfg_read(cap_pcie);
    /* WIN2 has a different location on PCIe Gen2 chips. Reject any
     * layout in which an allowed selector overlaps a standard capability. */
    for(unsigned i=0;i<sizeof windows/sizeof *windows;i++)
        if((windows[i]>=cap_pm && windows[i]<cap_pm+8) ||
           (windows[i]>=cap_pcie && windows[i]<cap_pcie+60))return false;
    return true;
}
static bool drained(void) {
    for(unsigned i=0;i<1000;i++) {
        unsigned status=pci_read_config16(card,cap_pcie+10);
        if(status==0xffff)return false;
        if(!(status&32))return true;
        if(!timer_delay_us(10))return false;
    }
    return false;
}

static bool fence(unsigned target) {
    pci_write_config16(card,4,target);
    return pci_read_config16(card,4)==target && drained();
}

/* Home starts after the sole-root mapping check. Other address spaces
 * now exist, but the boot CPU must still be running on the original
 * kernel root with interrupts masked. Recheck the complete private pool
 * and every BAR page after startup and again at the actual DMA grant. */
static struct {
    uint64_t root,physical;
    const uint8_t *pool;
    unsigned passes,bar_pages;
    bool current,tagged,alias;
} dma_owner;

static bool home_dma_valid(void) {
    struct vmm_alias_observation a;
    dma_owner.bar_pages=0;
    dma_owner.tagged=dma_owner.alias=false;
    dma_owner.current=vmm_kernel_root_current(dma_owner.root);
    if(!dma_owner.current)return false;
    dma_owner.tagged=pmm_frames_have_tag(dma_owner.physical,ARENA,PMM_FRAME_DMA);
    if(!dma_owner.tagged)return false;
    dma_owner.alias=pmm_phys_to_virt(dma_owner.physical)==dma_owner.pool &&
        vmm_kernel_dma_alias(dma_owner.root,(uintptr_t)dma_owner.pool,dma_owner.physical,ARENA,39,&a) &&
        a.pat_index==0;
    if(!dma_owner.alias)return false;
    for(unsigned i=0;i<PAGES;i++) {
        if(!vmm_kernel_mmio_pat3_matches(dma_owner.root,aperture+i*4096,layout->ram+i*4096,39,true))
            return false;
        ++dma_owner.bar_pages;
    }
    ++dma_owner.passes;
    return true;
}

static bool dma_admitted(void) {
    if(!dma_owner.root)return vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space());
    return dma_owner.passes==1 && home_dma_valid();
}

/* The Haswell DMA profiles may acknowledge a nonfatal
 * latch already present before ownership. Do not clear a new error or
 * retry a failed write. Device Status is W1C, adjacent to Device Control. */
static struct {
    unsigned entry, isolated, ack, baseline, detached, reclaim, listen, final;
} air61_pcie;
static bool air61_dma_trial(void) {
    return (layout==&air61 || pro_home()) && air61_trial && air61_trial->dma;
}
static unsigned device_status(void) { return pci_read_config16(card,cap_pcie+10); }
static bool air61_baseline(void) {
    if(preparing) {
        air61_pcie.reclaim=device_status();
        return !(air61_pcie.reclaim&0x2e);
    }
    unsigned status=device_status();
    air61_pcie.isolated=status;
    if(air61_pcie.entry&0x2e) {
        if((status!=0x12 && status!=0x13) || status!=air61_pcie.entry ||
           !identity(card) || cfg_read(cap_pcie)!=cap_header ||
           pci_read_config16(card,4)!=(MEM|INTX_OFF) || device_status()!=status)return false;
        air61_pcie.ack=2;
        pci_write_config16(card,cap_pcie+10,2);
        air61_pcie.baseline=device_status();
        return air61_pcie.baseline==(status&~2u);
    }
    air61_pcie.baseline=status;
    return !(status&0x2e);
}
static bool air61_before_listen(void) {
    air61_pcie.listen=device_status();
    radio_result.pcie_status=air61_pcie.listen;
    return !(air61_pcie.listen&0x2e);
}

#ifdef SRVROS_AIR71_WIFI_HOME
static const bool air71_home=true;
#else
static const bool air71_home=false;
#endif
#ifdef SRVROS_AIR71_RECEIVE
static const bool air71_receive=true;
#else
static const bool air71_receive=false;
#endif

#ifdef SRVROS_AIR71_ENDURANCE
static const bool air71_endurance=true;
#else
static const bool air71_endurance=false;
#endif
#ifdef SRVROS_AIR71_WORKER
static const bool air71_worker=true;
#else
static const bool air71_worker=false;
#endif
#ifdef SRVROS_AIR71_HTTP
static const bool air71_http=true;
#else
static const bool air71_http=false;
#endif
#ifdef SRVROS_AIR71_DHCP
static const bool air71_dhcp=true;
#else
static const bool air71_dhcp=false;
#endif
#ifdef SRVROS_AIR71_WPA
static const bool air71_wpa=true;
#else
static const bool air71_wpa=false;
#endif
#if defined(SRVROS_AIR71_ASSOC) || defined(SRVROS_AIR71_WPA)
static const bool air71_assoc=true;
#else
static const bool air71_assoc=false;
#endif
#if defined(SRVROS_AIR71_PROBE) || defined(SRVROS_AIR71_ASSOC) || defined(SRVROS_AIR71_WPA)
static const bool air71_probe=true;
#else
static const bool air71_probe=false;
#endif
/* The transmit profiles intercept the initial producer. Only images with probe permission may publish a checked probe on channel 161. */
#if defined(SRVROS_AIR71_HOLD) || defined(SRVROS_AIR71_PROBE) || defined(SRVROS_AIR71_ASSOC) || defined(SRVROS_AIR71_WPA)
static const bool air71_hold=true;
#else
static const bool air71_hold=false;
#endif
#ifdef SRVROS_AIR71_DISCOVER
static const bool air71_discover=true;
#else
static const bool air71_discover=false;
#endif
#ifdef SRVROS_AIR71_SUSTAIN
static const bool sustained=true;
#else
static const bool sustained=false;
#endif
static bool air71_receive_scope(void);
static bool air71_before_listen(void) {
    const struct sta_result *r=&radio_result;
    radio_result.pcie_status=device_status();
    return (air71_receive || air71_home) && layout==&air71 && !(r->pcie_status&0x2e) &&
        r->bands && r->channels && ((air71_discover || air71_hold || air71_home)?(r->channel && r->channel<197 && scan.allowed[r->channel]):r->channel==161) && !r->tune_error && !r->mpc_error &&
        r->ring_valid && r->ring_heads==15 && r->tx_idle==15 && !r->tx_maps &&
        r->verified==256 && r->rx_maps==256 && !r->unmaps && !r->refused &&
        !r->timed_out && !r->other_rx && !r->aux_changed;
}

/* This is private to the PCI owner. STA configuration writes cannot
 * reach the command register. A pool ever exposed to the device stays
 * reserved until reboot, including on failed command readback. */
static bool receive_master(bool enable) {
    if(!enable) {
        if(!exposed)return false;
        if(!fence(MEM|INTX_OFF) || !identity(card))retired=false;
        return retired;
    }
    if(layout==&air71 && (passive!=(air71_discover || air71_hold || air71_home) ||
       tx_hold!=(air71_hold || air71_home) || probe_once_mode!=(air71_probe || air71_home) ||
       association_mode!=(air71_assoc || air71_home) ||
       !air71_receive_scope() ||
       !preparing || !receiving || !probe_passed || exposed || !retired ||
       radio_result.rx_gate!=4 || !radio_result.attempted || !air71_before_listen()))return false;
    if((layout==&air61 || pro_home()) && (!air61_dma_trial() || !passive ||
       association_mode!=air61_trial->associate || probe_once_mode!=air61_trial->probe ||
       tx_hold!=air61_trial->hold))return false;
    if(!receiving || !preparing || !probe_passed || exposed || !retired ||
       !identity(card) || rejected || cfg_read(cap_pcie)!=cap_header ||
       pci_read_config16(card,4)!=(MEM|INTX_OFF) || (pci_read_config16(card,cap_pm+4)&3) ||
       cfg_read(WINDOW)!=COMMON+4096 || !dma_admitted() ||
       !drained())return false;
    /* A suffix of ones is ambiguous if the PCIe device also reports
     * an unsupported request, non-fatal error or fatal error. */
    radio_result.pcie_status=pci_read_config16(card,cap_pcie+10);
    if(radio_result.pcie_status&0x2e)return false;
    exposed=true;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    pci_write_config16(card,4,MEM|INTX_OFF|MASTER);
    return pci_read_config16(card,4)==(MEM|INTX_OFF|MASTER);
}

static bool restore_windows(void) {
    bool ok=true;
    for(unsigned i=0;i<sizeof windows/sizeof *windows;i++)
        if(changed[i] && !cfg_write(windows[i],original[i]))ok=false;
    return ok;
}
static void progress(unsigned step,const char *name) {
    console_printf("BCM4360  %u  %s\n",(uint64_t)(step+(preparing?20:0)),name);
    console_flush();
}

#include "bcm4360_discovery.inc"

/* One verified peer, a distinct challenge for each association. Secrets stay outside the STA DMA
 * arena. Only the private software CCMP owner receives keys. */
static bool prove_mode,proof_erased,client_mode;
static uint64_t epoch=1;
static struct {
    bool enabled,surveying,surveyed,first,complete,ended;
    uint64_t worker;
    /* A single reservation for this PCI owner, never lent to another
     * device or returned to the PMM after the first DMA grant. */
    uint64_t pool,root;
    void *alias;
    unsigned scrubs,reuses,retries;
    uint8_t station[6],pmk[32],nonce[32];
} rejoin;
static struct {
    struct wpa2_handshake hs;
    struct wpa2_ccmp ccmp;
    struct sta_proof wire;
    uint8_t pmk[32],nonce[32];
} secret;

static bool advance_proof(bool third) {
    struct wpa2_handshake *hs=&secret.hs;
    struct sta_proof *w=&secret.wire;
    const struct wpa2_hs_peer *peer=&live_join.peer;
    if(!prove_mode || !link_result.associated || !w->size || w->size>sizeof w->rx)return false;
    bool ok=third?wpa2_hs_tx_result(hs,epoch,WPA2_HS_CONFIRMED):
        wpa2_hs_start(hs,peer,secret.pmk,secret.nonce,epoch);
    erase_private(secret.pmk,sizeof secret.pmk);
    erase_private(secret.nonce,sizeof secret.nonce);
    ok=ok && wpa2_hs_receive(hs,epoch,peer->aa,peer->spa,w->rx,w->size);
    link_result.proof_error=hs->last_rx;
    erase_private(w->rx,sizeof w->rx);
    w->size=0;
    if(third)return ok && hs->phase==WPA2_HS_KEYS_READY && !hs->keys_may_live;
    if(!ok)return false;
    uint8_t standard[22];
    unsigned bytes=link_result.station_bytes;
    link_result.default_ie=bytes==sizeof standard &&
        mt76_rsn_station_ie(standard,sizeof standard)==bytes && bytes_equal(standard,w->station_ie,bytes);
    w->reply_size=wpa2_hs_emit_assoc_m2(hs,epoch,w->station_ie,bytes,w->reply,sizeof w->reply);
    return w->reply_size==99+bytes;
}

static bool install_proof(void) {
    struct sta_link *l=&link_result;
    struct wpa2_handshake *hs=&secret.hs;
    struct sta_proof *w=&secret.wire;
    if(!prove_mode || !l->verified || !l->m2_released || l->peer_exit || l->rx_conflict ||
       l->installed || hs->phase!=WPA2_HS_KEYS_READY)return false;
    struct wpa2_hs_keys keys={0};
    l->installed=wpa2_hs_take_keys(hs,epoch,&keys) && wpa2_ccmp_install(&secret.ccmp,hs,&keys) &&
        (!personal.enabled || personal.automatic || wpa2_ccmp_enable_rotation(&secret.ccmp,hs));
    erase_private(&keys,sizeof keys);
    erase_private(w->reply,sizeof w->reply);
    w->reply_size=0;
    if(!l->installed || !wpa2_hs_install_result(hs,epoch,WPA2_HS_CONFIRMED))return false;
    w->reply_size=wpa2_hs_emit(hs,epoch,w->reply,99);
    return w->reply_size==99;
}

static bool activate_proof(void) {
    const struct sta_link *l=&link_result;
    return l->installed && l->m4==1 && l->m4_released && !l->peer_exit && !l->repeat_m3 &&
        wpa2_hs_tx_result(&secret.hs,epoch,WPA2_HS_CONFIRMED) &&
        wpa2_ccmp_activate(&secret.ccmp,&secret.hs);
}

static bool verify_protected(const uint8_t *frame,size_t size) {
    return link_result.active && wpa2_ccmp_verify(&secret.ccmp,epoch,frame,size);
}

#include "bcm4360_profiles.inc"
#include "bcm4360_home.inc"
/* Armed only by the attended Air7,2 foreground before the controller
 * starts. A Settings disconnect or link loss never becomes a sleep request. */
static struct {
    bool (*park)(void);
    bool parked;
    unsigned limit;
    uint64_t requested,restored,confirmed,awaiting;
    enum { SLEEP_OFF, SLEEP_READY, SLEEP_QUEUED } menu;
} sleep_link;

/* Only this word crosses from the station to the desktop. Publish it
 * for each eligible saved lease and withdraw it before worker teardown. */
bool air_bcm4360_sleep_request(bool request) {
    if(!request)return __atomic_load_n(&sleep_link.menu,__ATOMIC_ACQUIRE)==SLEEP_READY;
    unsigned expected=SLEEP_READY;
    return __atomic_compare_exchange_n(&sleep_link.menu,&expected,SLEEP_QUEUED,false,
                                       __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}

/* Each successful checkpoint unlocks only the following lease. A late
 * or repeated acknowledgement cannot skip an unrecorded transition. */
bool air_bcm4360_confirm_sleep_link(uint64_t token) {
    if(token<2 || token>sleep_link.limit ||
       __atomic_load_n(&sleep_link.awaiting,__ATOMIC_ACQUIRE)!=token)return false;
    uint64_t previous=token-1;
    return __atomic_compare_exchange_n(&sleep_link.confirmed,&previous,token,false,
                                       __ATOMIC_RELEASE,__ATOMIC_RELAXED);
}

bool air_bcm4360_arm_sleep(bool (*park)(void),unsigned limit) {
    if(!park || !limit || limit>=UINT32_MAX || sleep_link.park || layout!=&air72 || !probe_passed || preparing ||
       !retired || exposed || epoch!=1 || !air_bcm4360_interactive())return false;
    sleep_link.limit=limit;
    sleep_link.confirmed=1;
    sleep_link.park=park;
    return true;
}

#include "bcm4360_dhcp.inc"

static void clear_proof(void) {
    bool removed=secret.ccmp.phase==WPA2_CCMP_EMPTY ||
        (wpa2_ccmp_retire(&secret.ccmp,epoch) && wpa2_ccmp_erased(&secret.ccmp,epoch));
    link_result.removed=link_result.installed && removed && secret.ccmp.phase==WPA2_CCMP_CLOSED;
    bool closed=!secret.hs.generation || wpa2_hs_retire(&secret.hs,epoch,removed);
    erase_private(&secret,sizeof secret);
    volatile const uint8_t *p=(const volatile uint8_t *)&secret;
    unsigned any=0;
    for(unsigned i=0;i<sizeof secret;i++)any|=p[i];
    proof_erased=!any && removed && closed;
}


static bool station_rsn_valid(const uint8_t *ie,unsigned bytes) {
    struct mt76_rsn_profile security;
    return mt76_rsn_psk_ccmp(ie,bytes,&security)==MT76_RSN_OK;
}

static bool match_peer_rsn(const uint8_t *ie,unsigned bytes) {
    return bytes==live_join.peer.rsne_size && bytes_equal(ie,live_join.peer.rsne,bytes);
}

/* Validate before touching a previously published pool. A PCI status
 * read alone says nothing about posted writes. Require the stopped RX
 * reader, idle TX rings, detached core and balanced mappings as well. */
static bool pool_owned(uint64_t root) {
    struct vmm_alias_observation a;
    return rejoin.pool && rejoin.root==root && rejoin.alias && retired && identity(card) &&
        pci_read_config16(card,4)==(MEM|INTX_OFF) && cfg_read(cap_pcie)==cap_header &&
        !(pci_read_config16(card,cap_pm+4)&3) && drained() &&
        !(pci_read_config16(card,cap_pcie+10)&0x2e) && vmm_kernel_root_current(root) &&
        pmm_frames_have_tag(rejoin.pool,ARENA,PMM_FRAME_DMA) &&
        pmm_phys_to_virt(rejoin.pool)==rejoin.alias &&
        vmm_kernel_dma_alias(root,(uintptr_t)rejoin.alias,rejoin.pool,ARENA,39,&a) &&
        a.pat_index==0;
}

static bool pool_blank(void) {
    const volatile uint64_t *p=rejoin.alias;
    uint64_t any=0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    for(unsigned i=0;i<ARENA*4096/sizeof *p;i++)any|=p[i];
    return !any;
}

static bool pool_scrub(uint64_t root) {
    const struct sta_result *r=&radio_result;
    /* A fresh survey can reject a changed peer before a proposal exists.
     * As for the parked survey, require every TX head to remain empty. */
    bool no_join=client_mode && rejoin.surveyed && !scan.live_peer && scan.complete &&
        scan.policy_restored && !proposal.phase && !proposal.held && proposal.idle;
    bool tx_safe=(rejoin.surveying || no_join)?
        !r->tx_maps && !proposal.maps && !proposal.requests && scan.tx_empty_before==15 &&
        scan.tx_empty_after==15 && !scan.tx_paused:proposal.idle && proposal.cleared;
    if(!exposed || !r->stopped || !r->fenced || !r->filter_restored || r->rx_error ||
       !tx_safe || r->tx_fault || r->active || r->allocated ||
       r->pending || r->down_pending || r->packets || r->timers || r->refused ||
       r->rx_maps+r->tx_maps!=r->unmaps || r->ring_count!=r->ring_frees ||
       (lease.worker && !lease.stopped) || (lease.admitted && !lease.cleared) ||
       lease.dispatch || deferred.size ||
       !pool_owned(root))return false;
    erase_private(rejoin.alias,ARENA*4096);
    if(!pool_blank())return false;
    rejoin.scrubs++;
    return true;
}

/* Keep the private Air7,1 image free of Home callbacks and key storage.
 * Only the dedicated receive image may install a DMA callback. */
#ifdef SRVROS_AIR71_ATTACH
static const bool private_air71=true;
#else
static const bool private_air71=false;
#endif
static bool air71_receive_scope(void) {
    if(air71_home)return personal.enabled && !personal.automatic && air_bcm4360_interactive() &&
        prove_mode && client_mode && lease.requested && rejoin.enabled && home.started && dma_owner.root && dma_owner.passes==1;
    return air71_receive && prove_mode==air71_wpa && !client_mode && lease.requested==air71_dhcp && rejoin.enabled==air71_worker && !personal.enabled;
}
static bool air71_peer(void) {
    return prepare_live_peer() && (!air71_worker || epoch==1 ||
        (epoch==2 && rejoin.first && bytes_equal(rejoin.station,scan.station,6)));
}

static void attach(uint64_t root) {
    if(private_air71 && (receiving!=(air71_receive && preparing) || exposed || layout!=&air71 || lease.requested!=(air71_dhcp && preparing) || rejoin.enabled!=(air71_worker && preparing) ||
                        passive!=((air71_discover || air71_hold) && preparing) || tx_hold!=(air71_hold && preparing) ||
                        probe_once_mode!=(air71_probe && preparing) || association_mode!=(air71_assoc && preparing) ||
                        client_mode || prove_mode!=(air71_wpa && preparing) || personal.enabled))return;
#if defined(SRVROS_AIR71_ATTACH) && !defined(SRVROS_AIR71_PREPARE)
    if(preparing)return;
#endif
    bool reuse=preparing && rejoin.enabled && (epoch>1 || rejoin.surveyed);
    phase="pool";
    if(reuse) {
        /* Check again after Home has run. A late store, changed alias or
         * lost ownership disqualifies this pool before STA sees it. */
        if((epoch>1 && !rejoin.first) || rejoin.scrubs!=epoch-1+rejoin.surveyed+rejoin.retries ||
           rejoin.reuses+1!=rejoin.scrubs ||
           !pool_owned(root) || !pool_blank())return;
        rejoin.reuses++;
    }
    uint64_t pool=reuse?rejoin.pool:pmm_alloc_frames_tagged(ARENA,PMM_FRAME_DMA);
    if(!pool)return;
    if(rejoin.enabled && preparing && !reuse) {
        rejoin.pool=pool;
        rejoin.root=root;
        rejoin.alias=pmm_phys_to_virt(pool);
    }
    if(pool<=(1ull<<32)-ARENA*4096) {
        const struct sta_bus ops={
            .regs=(volatile void *)(aperture+layout->regs-layout->ram),.ram=(volatile void *)aperture,
            .base=layout->regs,.ram_base=layout->ram,.pool=reuse?rejoin.alias:pmm_phys_to_virt(pool),
            .physical=pool,.capacity=ARENA*4096,
            .read=cfg_read,.write=cfg_write,.now=timer_monotonic_us,.delay=timer_delay_us,
            .progress=progress,.watch=bcm4360_watch_run,.watch_stop=bcm4360_watch_stop,
            .discovery_only=air71_discover && receiving,
            .single_batch=air71_receive && !sustained && !air71_discover && !air71_hold && receiving,
            .before_listen=(air71_receive || air71_home) && receiving?air71_before_listen:air61_dma_trial() && receiving?air61_before_listen:NULL,
            .master=(!private_air71 || air71_receive) && receiving?receive_master:NULL,.scan=passive?&scan:NULL,
            .proof=prove_mode && !rejoin.surveying?&secret.wire:NULL,
            .link=association_mode && !rejoin.surveying?&link_result:NULL,.valid_m1=wpa2_hs_m1_valid,.station_rsn=station_rsn_valid,
            .probe=probe_once_mode && !rejoin.surveying?&probe_result:NULL,.match_rsn=match_peer_rsn,
            .hold=tx_hold && !rejoin.surveying?&proposal:NULL,.join=tx_hold && !rejoin.surveying?live_join.request:NULL,
            .scan_turn=!private_air71 && lease.requested?home_scan_turn:NULL,
            .connect_turn=!private_air71 && client_mode && rejoin.surveyed && !rejoin.surveying?home_connect_turn:NULL,
            .prepare_peer=air71_hold && tx_hold?air71_peer:!private_air71 && passive?home_prepare_peer:NULL,
            .focused=passive && !air71_discover?&focused:NULL,.target=air71_discover?NULL:(const char *)target_name(),.personal=personal.enabled,
            .retry_empty_focus=layout==&air61 && rejoin.surveying && !personal.enabled,
            .target_size=air71_discover?0:target_size(),.target_channel=air71_discover?0:target_channel(),
            .beacon=!private_air71 && receiving && !passive?observe_beacon:NULL
        };
#ifdef SRVROS_AIR71_PREPARE
        if(preparing) {
            struct sta_result *x=&radio_result;
#ifdef SRVROS_AIR71_RECEIVE
            passed=pmm_frames_have_tag(pool,ARENA,PMM_FRAME_DMA) && sta_prepare(&ops,x) &&
                x->mastered && x->published && x->stopped && x->fenced && x->filter_restored &&
                x->mac_before==x->mac_after && !x->rx_error && !x->tx_fault && (air71_discover || air71_hold || x->beacon_fcs) &&
                x->completed && x->checked_frames && !x->timed_out &&
                (air71_dhcp?(x->tx_maps>=7 && x->tx_maps<=(air71_worker?80u:air71_http?40u:19u) && x->tx_maps==link_result.finished &&
                    link_result.check==8 && !link_result.data_mode && !link_result.data_fault &&
                    link_result.protected_valid && link_result.protected_checked<=link_result.protected_rx):
                 air71_wpa?(x->tx_maps>=5 && x->tx_maps<=16 && x->tx_maps==link_result.finished &&
                    link_result.check==8 && !link_result.data_mode && !link_result.data_tx &&
                    link_result.protected_checked<=8 && link_result.protected_checked<=link_result.protected_rx):
                 air71_assoc?(x->tx_maps>=3 && x->tx_maps<=12 && x->tx_maps==link_result.finished &&
                    link_result.check==8 && !link_result.data_mode && !link_result.proof_step &&
                    !link_result.m2 && !link_result.m4 && !link_result.data_tx):x->tx_maps==(unsigned)air71_hold) &&
                x->unmaps==x->rx_maps+x->tx_maps;
            if(air71_discover || air71_hold) {
                passed=passed && scan.complete && scan.passive==1 && scan.phase==6 && !scan.error &&
                    scan.visits>=2 && !scan.delta && !scan.scan_channel && scan.hw_channel==x->channel &&
                    !scan.tx_paused && scan.tx_stops==scan.tx_resumes && scan.tx_empty_before==15 &&
                    (air71_hold?(focused.complete && focused.passive==1 && !focused.error &&
                        scan.policy_verified && scan.policy_restored && !scan.restore_error && scan.live_peer &&
                        proposal.held && proposal.idle && proposal.verified && !proposal.active):
                        (scan.tx_empty_after==15 && !scan.policy_step && !focused.complete && !scan.live_peer)) &&
                    x->rounds && x->consumed==x->refilled && x->rx_maps==256+x->refilled &&
                    x->service_gate==6 && x->irq_claimed && x->irq_deferred &&
                    x->timer_requests==x->timer_repeats && x->elapsed_us<=(air71_endurance?71000000u:15000000u);
            } else if(sustained) {
                /* A partial run can receive valid beacons without ever
                 * recycling a buffer or wrapping the descriptor ring. */
                passed=passed && x->checked_frames==8 && x->ring_slots && x->rounds>=2 &&
                    x->refilled>=x->ring_slots+16 && x->recycled && x->consumed==x->refilled &&
                    x->completed>=x->consumed && x->completed-x->consumed<=256 &&
                    x->rx_maps==256+x->refilled && x->service_gate==6 && x->irq_claimed &&
                    x->irq_deferred && x->timer_requests==x->timer_repeats &&
                    x->idle_requests==x->idle_suppressed && x->polls<=360000 && x->elapsed_us<=45000000u;
            } else {
                passed=passed && x->completed<=256 && !x->rounds && !x->refilled && x->rx_maps==256 &&
                    x->polls<=8000 && x->elapsed_us<=1000000u;
            }
            if(exposed && (!x->fenced || (x->mastered && (!x->stopped || !x->filter_restored))))retired=false;
            phase=air71_dhcp?"dhcp-incomplete":air71_wpa?"proof-incomplete":air71_assoc?"association-incomplete":
                air71_probe?"probe-incomplete":air71_hold?"tx-incomplete":air71_discover?"discover":sustained?(passed?"sustained":"sustain"):(passed?"received":"receive");
#else
            passed=sta_prepare(&ops,x) && x->bands && x->channels && !x->mpc_error &&
                x->held && x->io_checked && x->initial_index==x->rx_index &&
                x->verified && x->verified==x->staged && x->staged==x->rx_maps && x->rx_maps==x->unmaps &&
                !x->tx_maps && !x->mastered && !x->published && !x->timed_out;
            phase=passed?"prepared":"radio";
#endif
        } else
#endif
        if(!private_air71 && preparing) {
            if(lease.requested) {
                dma_owner.root=root;
                dma_owner.physical=pool;
                dma_owner.pool=ops.pool;
                home.attempted=true;
                if(epoch==1 && !rejoin.surveyed)home.started=home_scan_start();
            }
            passed=(!home.attempted || (home.started && home_dma_valid())) && sta_prepare(&ops,&radio_result);
            phase=receiving?(passed?"received":"receive"):(passed?"prepared":"radio");
        } else {
            uint64_t start=timer_monotonic_us();
            passed=sta_attach(&ops,&air_result);
            elapsed=timer_monotonic_us()-start;
            phase=passed?"detached":"attach";
        }
    }
    if((pci_read_config16(card,4)&MASTER) || !drained())retired=false;
    else {
        if(preparing && rejoin.enabled && exposed) {
            bool scrubbed=pool_scrub(root);
            if(passed && !scrubbed) { passed=false;phase="pool-retirement"; }
        } else if(prove_mode && radio_result.fenced && radio_result.stopped)
            erase_private(pmm_phys_to_virt(pool),ARENA*4096);
        /* Never return an allocation whose ownership was lost. */
        if(!reuse && !exposed && (!dma_owner.root || pmm_frames_have_tag(pool,ARENA,PMM_FRAME_DMA)))
            pmm_free_frame_range(pool,ARENA);
    }
    dma_owner.root=dma_owner.physical=0;
    dma_owner.pool=NULL;
}

static void park_survey(uint64_t root);
static void restart_radio(uint64_t root);

static void run_stage(void) {
    card=NULL;
    cap_pm=cap_pcie=pcie2=wrapper_pages=rom_words=0;
    for(unsigned i=0;i<sizeof windows/sizeof *windows;i++)changed[i]=false;
    passed=false;
    phase="profile";
    matched=sta_matches(0x14e4,0x43a0);
    if(!matched || !layout)return;
#ifdef SRVROS_PRO112_WIFI
    if(!preparing)console_write("pro112-wifi: BCM4360 02:00.0 mode=profiles\n");
#elif defined(SRVROS_AIR62_WIFI)
    if(!preparing)console_write("air-bcm4360: board=air62 mode=session\n");
#else
    if(layout==&air61 && !preparing)console_printf("air-bcm4360: board=air61 mode=%s\n",air61_trial->name);
#endif
    phase="pci";
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(identity(p)) {
            if(card)return;
            card=p;
        }
    }
    if(!card || !capabilities())return;
    /* The Pro's vendor capability spans the selector registers. Require
     * the measured Gen2 endpoint and masked MSI before using polled I/O. */
    if(pro_home() && (cap_header!=0x00020010 || cfg_read(0x68)!=0x0044ac09 ||
       cfg_read(0x58)!=0x00806805 || cfg_read(0x48)!=0xfe035801))return;
    if(layout==&air71)
        console_printf("air71-wifi: %s 03:00.0 id=%x revision=%u subsystem=%x regs=%x ram=%x\n",
            receiving?"receive":preparing?"prepare":"attach-only",(uint64_t)pci_read_config32(card,0),(uint64_t)card->revision,
            (uint64_t)pci_read_config32(card,0x2c),(uint64_t)layout->regs,(uint64_t)layout->ram);
    uint64_t root=vmm_kernel_address_space();
    command=pci_read_config16(card,4);
    power=pci_read_config16(card,cap_pm+4);
    phase="admission";
    if(command==0xffff || (power&3) || !timer_reference_ready() ||
       !vmm_diagnostic_sole_kernel_root(root))return;
    if(pro_home() && command!=(preparing?(MEM|INTX_OFF):(MEM|MASTER)))return;
    if(preparing && (command&(MASTER|INTX_OFF))!=INTX_OFF) {
        if(layout==&air71)retired=false;
        return;
    }
    unsigned leave=command&~MASTER;
    if(air61_dma_trial() && !preparing)air61_pcie.entry=device_status();
    phase="fence";
    retired=fence(leave|INTX_OFF|MEM);
    if(!retired) { (void)fence(leave|INTX_OFF);return; }
    if(air61_dma_trial()) {
        phase="pcie-baseline";
        if(!air61_baseline())return;
    }
    phase="mapping";
    unsigned count=0;
    const uint64_t flags=VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH|VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE;
    for(;count<PAGES;count++) {
        uint64_t va=aperture+count*4096,pa;
        if(vmm_virt_to_phys_in_space(root,va,&pa) ||
           !vmm_map_page_in_space(root,va,layout->ram+count*4096,flags))break;
    }
    if(count==PAGES) {
        progress(1,"Reading chip and PCIe layout");
        for(unsigned i=0;i<sizeof windows/sizeof *windows;i++)original[i]=cfg_read(windows[i]);
        if(layout==&air72 && preparing && cap_pcie==0xac)
            air72_control=pci_read_config16(card,cap_pcie+8);
        phase="selector";
        if(original[0]!=UINT32_MAX && cfg_write(WINDOW,COMMON)) {
            volatile uint32_t *cc=(void *)(aperture+layout->regs-layout->ram);
            chip=cc[0];erom=cc[0xfc/4];
            phase="silicon";
            if(chip==0x15034360 && erom==0x1810a000 && cfg_write(WINDOW,erom) &&
               read_layout(cc,256) && (!pro_home() || pcie2==1) &&
               cfg_write(WINDOW,original[0]) && identity(card) &&
               pci_read_config16(card,4)==(leave|INTX_OFF|MEM) && drained())attach(root);
        }
        if(!private_air71 && rejoin.surveying && passed && retired)park_survey(root);
        if(!private_air71 && rejoin.enabled && preparing && passed && retired)restart_radio(root);
        if(!restore_windows())retired=false;
    }
    while(count) {
        uint64_t pa=0;
        count--;
        if(!vmm_unmap_page_in_space(root,aperture+count*4096,&pa) || pa!=layout->ram+count*4096)retired=false;
    }
    /* Retain INTx masking after touching the core. No SrvrOS interrupt
     * handler is registered for this card. Do not restore inherited BME. */
    if(!fence(leave|INTX_OFF) || !identity(card) || cfg_read(cap_pcie)!=cap_header)retired=false;
    if(layout==&air71) {
        unsigned final=pci_read_config16(card,4);
        if(final!=(leave|INTX_OFF) || ((!(air71_receive || air71_home) || !preparing) && (exposed || receiving)) || rejected)retired=false;
        if((air71_receive || air71_home) && preparing) {
            unsigned status=device_status();
            if(status&0x2e) { passed=false;phase="pcie-status"; }
            console_printf("air71-wifi: pcie_final=%x\n",(uint64_t)status);
        }
        console_printf("air71-wifi: final_command=%x master=%u interrupts_masked=%u exposed=%u retired=%u\n",
            (uint64_t)final,(uint64_t)!!(final&MASTER),(uint64_t)!!(final&INTX_OFF),
            (uint64_t)exposed,(uint64_t)retired);
    }
    if(air61_dma_trial()) {
        unsigned status=device_status();
        if(preparing)air61_pcie.final=status;
        else air61_pcie.detached=status;
        if(status&0x2e) { passed=false;phase="pcie-status"; }
    }
}

bool air_bcm4360_probe(enum air_bcm_scope scope) {
    if(probed)return false;
    probed=true;
#ifdef SRVROS_PRO112_WIFI
    if(scope!=AIR_BCM_PROFILES || !display_profile_is_pro112_board())return false;
    layout=&pro112;
    air61_trial=&air61_profiles[AIR_BCM_PROFILES];
#elif defined(SRVROS_AIR62_WIFI)
    /* Same Haswell BAR layout, independently qualified board and recipe.
     * No diagnostic or pre-provisioned network grants on this kernel. */
    if(scope!=AIR_BCM_PROFILES || !display_profile_is_air62_wifi_board() ||
       display_profile_is_air61_wifi_board() || display_profile_is_air71_board() ||
       display_profile_is_air72_board())return false;
    layout=&air61;
    air61_trial=&air61_profiles[AIR_BCM_PROFILES];
#elif defined(SRVROS_AIR71_ATTACH) || defined(SRVROS_AIR71_WIFI_HOME)
#ifdef SRVROS_AIR71_WIFI_HOME
    const enum air_bcm_scope expected=AIR_BCM_HOME;
#elif defined(SRVROS_AIR71_WPA)
    const enum air_bcm_scope expected=AIR_BCM_WPA;
#elif defined(SRVROS_AIR71_ASSOC)
    const enum air_bcm_scope expected=AIR_BCM_ASSOC;
#elif defined(SRVROS_AIR71_PROBE)
    const enum air_bcm_scope expected=AIR_BCM_PROBE;
#elif defined(SRVROS_AIR71_HOLD)
    const enum air_bcm_scope expected=AIR_BCM_HOLD;
#elif defined(SRVROS_AIR71_RECEIVE)
    const enum air_bcm_scope expected=AIR_BCM_PASSIVE;
#elif defined(SRVROS_AIR71_PREPARE)
    const enum air_bcm_scope expected=AIR_BCM_PREPARE;
#else
    const enum air_bcm_scope expected=AIR_BCM_ATTACH;
#endif
    if(scope==expected && display_profile_is_air71_board() &&
       !display_profile_is_air72_board() && !display_profile_is_air61_wifi_board())layout=&air71;
#else
    bool a=display_profile_is_air72_board(), b=display_profile_is_air61_wifi_board();
    if(a && !b)layout=&air72;
    if(b && !a && (unsigned)scope<sizeof air61_profiles/sizeof *air61_profiles && air61_profiles[scope].name) {
        layout=&air61;
        air61_trial=&air61_profiles[scope];
    }
#endif
    phase="watchdog";
    console_write("air-bcm4360: rx_publish=deferred\n");
    bool tested=bcm4360_watch_test();
    console_printf("air-bcm4360: timer_escape=%u\n",(uint64_t)tested);
    if(!tested)return false;
    run_stage();
    if(air61_dma_trial())console_printf("air-bcm4360: pcie_entry=%x isolated=%x ack=%x baseline=%x detached=%x\n",
        (uint64_t)air61_pcie.entry,(uint64_t)air61_pcie.isolated,(uint64_t)air61_pcie.ack,
        (uint64_t)air61_pcie.baseline,(uint64_t)air61_pcie.detached);
    probe_passed=passed && retired;
    console_printf("air-bcm4360-checkpoint: phase=%s clean=%u retired=%u translated=%u reclaimed=%u refused=%u allocated=%u\n",
        phase,(uint64_t)probe_passed,(uint64_t)retired,(uint64_t)translated,(uint64_t)air_result.reclaimed,
        (uint64_t)air_result.refused,(uint64_t)air_result.allocated);
    return probe_passed;
}

static void validate_transfer(bool between) {
    if(tx_hold && passed) {
        unsigned total=association_mode?link_result.finished:1;
        passed=binding.ready && (between || (networks.verified && networks.removed)) &&
            proposal.phase==5 && !proposal.error && proposal.verified && proposal.idle &&
            proposal.maps==total && proposal.unmaps==total && proposal.requests==total && proposal.cleared;
        if(probe_once_mode) {
            passed=passed && probe_result.gate==7 && probe_result.sent && probe_result.consumed &&
                probe_result.matching && proposal.queue==3 && proposal.kind==0x40;
            if(association_mode) {
                const struct sta_link *l=&link_result;
                passed=passed && !l->blocked_stage && l->auth_format && l->auth_check==5 &&
                    l->associated && l->disconnected && l->stage==7 && l->auth_reply &&
                    l->assoc_reply && !l->auth_status && !l->assoc_status && !l->read_error &&
                    l->primary==target_channel() && l->width && l->channel_checks==l->auth+l->assoc+l->leave+l->ba_sent+l->bar_sent+l->m2+l->m4+l->data_tx+l->sync_sent+l->rxba_sent &&
                    l->queued==total && l->published==total && l->finished==total && l->freed==total &&
                    (!l->leave || l->leave_released) &&
                    l->probes+l->auth+l->assoc+l->leave+l->ba_sent+l->bar_sent+l->m2+l->m4+l->data_tx+l->sync_sent+l->rxba_sent==total;
                phase=passed?"associated":"association-incomplete";
                if(prove_mode) {
                    passed=passed && ((!l->ba_seq && !l->ba_check && !l->ba_sent) ||
                        (l->ba_seq && l->ba_check==4 && l->ba_sent==1)) &&
                        ((!l->bar_seq && !l->bar_check && !l->bar_sent) ||
                         (l->ba_sent && l->ba_reply==5 && l->bar_sent==1 && l->bar_released &&
                          l->bar_seq==l->ba_seq+2 && l->bar_check==6)) &&
                        !l->rx_conflict && !l->peer_exit && (l->sta_m3 || l->raw_m3) &&
                        l->m1 && l->m2==1 && l->m2_released && l->m3 &&
                        l->verified && l->proof_step==11 && l->installed && l->m4==1 &&
                        l->m4_released && l->active && !l->repeat_m3 && l->removed && proof_erased;
                    if(air71_dhcp) {
                        bool parked=air71_worker && epoch==1;
                        passed=passed && !between && !client_mode && lease.worker==air71_worker &&
                            (parked?provider_live && !lease.retired:!provider_live && lease.retired) &&
                            (!air71_worker || (lease.stopped && lease.service && lease.service!=lease.supervisor &&
                                lease.turns>=lease.packets && lease.packets>=6 && l->data_tx<=44 &&
                                rejoin.scrubs==epoch && rejoin.reuses==epoch-1 &&
                                (parked || (epoch==2 && rejoin.first && lease.service==rejoin.worker)))) &&
                            lease.requested && lease.registered && lease.admitted && lease.configured &&
                            lease.cleared && lease.end==NET_DHCP_SUCCESS &&
                            lease.discover>=1 && lease.discover<=2 && lease.offer==1 && lease.request==1 && lease.ack==1 &&
                            lease.delivered>=2 && lease.delivered<=lease.received && lease.received<=l->protected_checked &&
                            (air71_http?lease_transfer_valid(l):l->data_tx==lease.discover+lease.request) &&
                            l->data_released==l->data_tx && l->data_check==5 &&
                            l->data_queue==l->m4_queue && l->data_kind==l->m4_kind && l->leave && l->leave_released &&
                            l->data_rx==l->protected_checked+l->data_pending+l->data_drops &&
                            l->data_rx<=l->protected_rx && l->data_peak<=STA_DATA_RX &&
                            !l->sync_parked && !l->sync_tail && l->sync_sent==l->sync_mapped &&
                            l->sync_sent==l->sync_released && (!l->sync_sent || l->sync_check==6) &&
                            l->rxba_sent==l->rxba_mapped && l->rxba_sent==l->rxba_released &&
                            (!l->rxba_sent || (l->rxba_check==6 && l->rxba_sent<=l->rxba_valid));
                        if(air71_worker)
                            phase=passed?(parked?"worker-parked":"worker-complete"):"worker-incomplete";
                        else if(air71_http && lease.configured)
                            phase=passed?"http-complete":lease.answer?"http-incomplete":"dns-incomplete";
                        else phase=passed?"dhcp-complete":"dhcp-incomplete";
                    } else if(lease.requested) {
                        passed=passed && dma_owner.passes==2 &&
                            (between ? home.disconnect && provider_live : home.closed && home.exited && home.removed) &&
                            lease.configured && lease.cleared && (between || lease.retired) &&
                            !l->data_fault && l->data_tx==l->data_released &&
                            radio_result.idle_requests==radio_result.idle_suppressed &&
                            radio_result.idle_suppressed<=l->tx_only &&
                            l->data_rx==l->protected_checked+l->data_pending+l->data_drops &&
                            l->data_rx<=l->protected_rx && l->data_peak<=STA_DATA_RX &&
                            !l->sync_parked && !l->sync_tail && l->sync_deferred<=l->sync_sent &&
                            (!l->sync_chained || l->sync_chained<l->sync_sent) &&
                            l->sync_sent==l->sync_mapped && l->sync_sent==l->sync_released &&
                            (!l->sync_sent || (l->sync_check==6 && l->sync_sent<=sta_lifetime_limit(personal.enabled,STA_DATA_BAR_MAX))) &&
                            l->rxba_sent==l->rxba_mapped && l->rxba_sent==l->rxba_released &&
                            (!l->rxba_sent || (l->rxba_check==6 && l->rxba_sent<=l->rxba_valid)) &&
                            lease.offer && lease.ack && lease.worker && lease.stopped && lease.service && lease.service!=lease.supervisor &&
                            lease.turns>=lease.packets && lease_transfer_valid(l);
                        phase=passed?"home-complete":home.connected?"home-incomplete":lease.worker?"worker-incomplete":
                            lease.answer?"handoff-incomplete":
                            lease.configured?"dns-incomplete":"dhcp-incomplete";
                    } else phase=passed?"handshake-complete":"proof-incomplete";
                }
            } else phase=passed?"probe-reply":"probe-incomplete";
        } else phase=passed?"tx-held":"tx-incomplete";
    }
}

static void arm_proof(const uint8_t *pmk,const uint8_t *nonce,bool dhcp) {
    for(unsigned i=0;i<32;i++) {
        secret.pmk[i]=pmk[i];
        secret.nonce[i]=nonce[i];
    }
    lease.requested=dhcp;
    if((!air71_wpa || air71_dhcp) && dhcp)secret.wire.network=lease_network;
    secret.wire.advance=advance_proof;
    secret.wire.install=install_proof;
    secret.wire.activate=activate_proof;
    secret.wire.verify=verify_protected;
}

/* Check the complete radio lifetime before publishing another generation.
 * The same parked worker and DMA reservation remain private to this owner. */
static bool finish_generation(uint64_t root) {
    lease_address_report();
    clear_proof();
    const struct net_device_ops id={.context=&secret.wire.data,.send=lease_send};
    passed=net_device_sole_selected_idle(&id) && exposed && radio_result.stopped && radio_result.fenced && radio_result.filter_restored &&
        !radio_result.active && radio_result.rx_maps+radio_result.tx_maps==radio_result.unmaps &&
        !rejected && !config_refused && restore_windows() && identity(card) && drained() &&
        pci_read_config16(card,4)==(MEM|INTX_OFF) && cfg_read(cap_pcie)==cap_header &&
        cfg_read(WINDOW)==original[0] && rejoin.scrubs==epoch+rejoin.surveyed+rejoin.retries && pool_owned(root) &&
        home.command.serial==2*epoch+home.rejections && lease.service && (!rejoin.first || lease.service==rejoin.worker) &&
        decode_surveys();
    validate_transfer(true);
    if(!passed)return false;
#ifdef SRVROS_AIR62_WIFI
    ++air62_session.leases;
#endif
    if(!rejoin.first) {
        rejoin.first=true;
        rejoin.worker=lease.service;
        for(unsigned i=0;i<6;i++)rejoin.station[i]=scan.station[i];
    }
#ifdef SRVROS_AIR71_RECONNECT
    console_printf("air71-reconnect: epoch=%u channel=%u generation=%u exit=%u off=%u keys_removed=%u cleared=%u\n",
        epoch,(uint64_t)target_channel(),epoch+home.rejections,(uint64_t)home.exit_connected,
        (uint64_t)link_result.disconnected,(uint64_t)proof_erased,(uint64_t)lease.cleared);
#endif
    console_printf("air-bcm4360: lease_epoch=%u worker=1 cleared=1 scrubbed=1 erased=1 tx=%u rx=%u syn=%u fin=%u unmaps=%u\n",
        epoch,(uint64_t)link_result.data_tx,lease.packets,(uint64_t)lease.syn,(uint64_t)lease.fin,
        (uint64_t)radio_result.unmaps);
    return true;
}

static void report_first_generation(void) {
    if(client_mode) {
        const struct sta_link *l=&link_result;
        unsigned q=l->data_queue;
        if(q>=4) { passed=false;return; }
        console_printf("air-bcm4360: first_chain=%u deferred=%u parked=%u\n",
            (uint64_t)l->sync_chained,(uint64_t)l->sync_deferred,(uint64_t)l->sync_parked);
        console_printf("air-bcm4360: first_sync=%u mapped=%u released=%u check=%u fifo=%u lag=%u kind=%x\n",
            (uint64_t)l->sync_sent,(uint64_t)l->sync_mapped,(uint64_t)l->sync_released,(uint64_t)l->sync_check,
            (uint64_t)l->sync_fifo,(uint64_t)l->sync_lag,(uint64_t)l->sync_kind);
        console_printf("air-bcm4360: tx_ring=%u slots=%u wraps=%u finished=%u recycled=%u consumed=%u peak=%u\n",
            (uint64_t)q,(uint64_t)l->tx_slots[q],(uint64_t)l->tx_wraps[q],(uint64_t)l->done[q],
            (uint64_t)l->tx_recycled,(uint64_t)radio_result.consumed,(uint64_t)radio_result.peak);
    }
    if(client_mode)console_printf("air-bcm4360: first_ethernet=%u rx=%u syn=%u fin=%u queued=%u bootstrap=%u\n",
        (uint64_t)lease.frames_tx,(uint64_t)lease.frames_rx,(uint64_t)lease.syn,(uint64_t)lease.fin,
        (uint64_t)lease.queued,(uint64_t)(lease.discover+lease.request));
    if(client_mode)console_printf("air-bcm4360: first_client=%u packets=%u tx=%u unmaps=%u dma=%u erased=%u\n",
        (uint64_t)lease.client,lease.packets,(uint64_t)link_result.data_released,
        (uint64_t)radio_result.unmaps,(uint64_t)dma_owner.passes,(uint64_t)proof_erased);
    else console_printf("air-bcm4360: first_series=%u status=%u packets=%u tx=%u unmaps=%u dma=%u erased=%u\n",
        (uint64_t)series.completed,(uint64_t)lease.http_status,lease.packets,(uint64_t)link_result.data_released,
        (uint64_t)radio_result.unmaps,(uint64_t)dma_owner.passes,(uint64_t)proof_erased);
}

static void reset_generation(void) {
    exposed=false;
    proof_erased=false;
    erase_private(&dma_owner,sizeof dma_owner);
    erase_private(&scan,sizeof scan);
    erase_private(&focused,sizeof focused);
    erase_private(&live_join,sizeof live_join);
    erase_private(&binding,sizeof binding);
    erase_private(&networks,sizeof networks);
    erase_private(&discovery,sizeof discovery);
    erase_private(&proposal,sizeof proposal);
    erase_private(&probe_result,sizeof probe_result);
    erase_private(&link_result,sizeof link_result);
    erase_private(&radio_result,sizeof radio_result);
    erase_private(&series,sizeof series);
#ifdef SRVROS_AIR62_WIFI
    air62_session.total_tx+=lease.frames_tx;
    air62_session.total_rx+=lease.frames_rx;
#endif
    erase_private(&lease,sizeof lease);
}

/* Resume from a fully parked lease or survey. Temporarily count the
 * upcoming lease while reusing the same DMA reservation for RX only. */
static bool profile_rescan(uint64_t serial) {
    if(session_only)return false;
    uint64_t root=rejoin.root;
    bool after=serial==2*epoch+home.rejections+1;
    if(!rejoin.surveyed || !home.owner || !pool_owned(root) || !pool_blank() ||
       !drained() || cfg_read(WINDOW)!=original[0] || rejoin.scrubs>=UINT32_MAX-1 ||
       (!after && serial!=2*epoch+home.rejections-1))return false;
    wifi_service_remove(home.owner);
    home.owner=0;
    home.scanning=wifi_service_publish_scanning(&home_provider);
    if(!home.scanning)return false;
    home.scan_start=timer_monotonic_us();
    profiles.refreshing=rejoin.surveying=true;
    if(after)++epoch;
    reset_generation();
    erase_private(personal.ap,sizeof personal.ap);
    erase_private(personal.row,sizeof personal.row);
    personal.index=personal.count=0;
    lease.requested=true;
    passed=false;
    attach(root);
    uint64_t generation=epoch+home.rejections;
    if(after)--epoch;
    profiles.refreshing=rejoin.surveying=false;
    bool clean=passed && retired;
    passed=false;
    if(!clean || !radio_result.received || rejected || config_refused || dma_owner.passes!=2 ||
       !exposed || !restore_windows() || !pool_owned(root) || !pool_blank() ||
       cfg_read(WINDOW)!=original[0] || rejoin.reuses+1!=rejoin.scrubs ||
       !scan.complete || !scan.policy_verified || !scan.policy_restored || scan.station_ready!=7 ||
       scan.station_error || !bytes_equal(rejoin.station,scan.station,6) ||
       !(decode_scan(&scan) || (scan.count==0 && scan.bytes==12)))return false;
    ++rejoin.retries;
    ++profiles.rescans;
    profiles.parked=true;
    home_scan_end();
    /* A rescan uses a fresh authenticated workspace read. In particular
     * a forgotten or unavailable profile cannot survive as a cached PMK. */
    profile_load();
    rank_catalog();
    personal_catalog();
    return profile_publish(generation,serial);
}

/* A lost directed probe precedes authentication. Only retry a completely
 * silent peer after successful cancellation, detach and DMA retirement.
 * Keep the original command and unused challenge. Never republish a TX
 * descriptor or retry a rejected response, association or key exchange. */
static void attach_connection(uint64_t root) {
    attach(root);
    const struct sta_probe *p=&probe_result;
    const struct sta_result *r=&radio_result;
    if(!client_mode || !rejoin.surveyed || !passed || !retired || p->matching)return;
    passed=false;
    /* Phase 5 requires cancellation (including already disassociated)
     * and an idle readback on the original channel. */
    if(p->gate!=7 || !p->sent || !p->consumed || p->polls<250 || p->fault ||
       p->frames!=p->after-p->before || p->candidates || p->responses || p->addressed ||
       proposal.phase!=5 || proposal.error || !proposal.verified || !scan.policy_restored ||
       !proposal.idle || !proposal.cleared || proposal.requests!=1 || proposal.maps!=1 ||
       proposal.unmaps!=1 || proposal.queue!=3 || proposal.kind!=0x40 ||
       link_result.stage || link_result.queued || link_result.associated || secret.hs.generation ||
       secret.ccmp.phase!=WPA2_CCMP_EMPTY || lease.admitted || lease.worker ||
       !home.connect || home.connected || home.command.serial!=2*epoch+home.rejections-1 ||
       !exposed || rejected || config_refused || dma_owner.passes!=2 ||
       !r->received || !r->stopped || !r->fenced || !r->filter_restored || r->active ||
       r->tx_maps!=1 || r->rx_maps!=256+r->consumed || r->unmaps!=r->rx_maps+1 || !restore_windows() ||
       !pool_owned(root) || cfg_read(WINDOW)!=original[0] || !pool_blank() ||
       rejoin.reuses+1!=rejoin.scrubs || rejoin.scrubs!=epoch+1+rejoin.retries ||
       rejoin.scrubs==UINT32_MAX || !decode_surveys() || !binding.ready ||
       !air_bcm4360_home_turn())return;
    uint64_t now=timer_monotonic_us();
    if(now<=connection_clock.start)return;
    ++rejoin.retries;
    connection_clock=(struct connection_clock){.start=now,.resumed=now,
        .retry_us=now-connection_clock.start,.previous=live_join};
    console_printf("air-bcm4360: probe_miss=%u frames=%u polls=%u consumed=%u unmaps=%u scrubbed=1\n",
        epoch,(uint64_t)p->frames,(uint64_t)p->polls,(uint64_t)r->consumed,(uint64_t)r->unmaps);
    reset_generation();
    lease.requested=true;
    attach(root);
    if(!probe_result.matching)passed=false;
}

/* A failed personal association is not a lease. Retain the lease token
 * but advance the UI generation and command serial. Retry only on a new
 * user request after the old station, DMA and key material are gone. */
static void connect_generation(uint64_t root) {
    for(;;) {
        profiles.parked=false;
        attach_connection(root);
        /* Keep one aggregate per attempt before a retry clears the scan.
         * Never publish the target, address or any credential material. */
        if(personal.enabled && !personal.automatic && retired)
            console_printf("air-bcm4360: confirmation=%u complete=%u visits=%u records=%u wildcard=%u peer=%u probe=%u stage=%u\n",
                epoch+home.rejections,(uint64_t)scan.complete,(uint64_t)scan.visits,(uint64_t)scan.count,
                (uint64_t)focused.complete,(uint64_t)scan.live_peer,(uint64_t)probe_result.matching,(uint64_t)link_result.stage);
        if(!personal.enabled || personal.automatic || !retired || home.connected ||
           home.disconnect || !home.connect || !home.owner || lease.registered || lease.admitted ||
           lease.worker || home.command.operation!=SRV_WIFI_CONNECT ||
           home.command.serial!=2*epoch+home.rejections-1)return;
        passed=false;
        if(!exposed || rejected || config_refused || !scan.complete || !scan.policy_restored ||
           !radio_result.stopped || !radio_result.fenced || !radio_result.filter_restored ||
           radio_result.active || rejoin.scrubs!=epoch+1+rejoin.retries ||
           rejoin.reuses+1!=rejoin.scrubs || rejoin.scrubs==UINT32_MAX ||
           !restore_windows() || !identity(card) || !drained() ||
           pci_read_config16(card,4)!=(MEM|INTX_OFF) || cfg_read(cap_pcie)!=cap_header ||
           cfg_read(WINDOW)!=original[0] || !pool_owned(root) || !pool_blank())return;
        clear_proof();
        if(!proof_erased || !wifi_service_finish(home.owner,&home,&home.command,false) ||
           !wifi_service_retry_connection(home.owner,&home,&home.command,epoch+home.rejections+1))return;
        erase_private(&profiles.candidate,sizeof profiles.candidate);
        profiles.remember=false;
        /* A vanished BSS may return. Never loop on a rejected key. */
        bool missing=profiles.automatic && !link_result.stage && !probe_result.matching &&
            !probe_result.candidates && !probe_result.responses && !probe_result.addressed;
        profiles.paused=!missing;
        if(missing) {
            profiles.delay=profiles.delay>=30?60:profiles.delay?2*profiles.delay:10;
            profiles.retry_at=timer_monotonic_us()+profiles.delay*1000000ull;
        }
        profiles.automatic=false;
        ++home.rejections;
        ++rejoin.retries;
        home.connect=false;
        phase="await-retry";
        if(!home_wait_connect(2*epoch+home.rejections-1))return;
        home.connect=true;
        reset_generation();
        arm_proof(rejoin.pmk,rejoin.nonce,true);
        erase_private(rejoin.pmk,sizeof rejoin.pmk);
        erase_private(rejoin.nonce,sizeof rejoin.nonce);
    }
}

/* The initial survey has no TX callbacks. Publish its row only after
 * detach, fence, pool scrub and independent replay of both scans. */
static void park_survey(uint64_t root) {
    passed=false;
    phase="survey-retirement";
    if(rejected || config_refused || !exposed || !radio_result.received || dma_owner.passes!=2 ||
       rejoin.scrubs!=1 || rejoin.reuses || !restore_windows() || !pool_owned(root) ||
       cfg_read(WINDOW)!=original[0] || !pool_blank())return;
    if(personal.enabled) {
        if(!scan.complete || !scan.policy_verified || !scan.policy_restored || scan.station_ready!=7 ||
           scan.station_error || !(decode_scan(&scan) || (!personal.automatic && !scan.count && scan.bytes==12)))return;
    } else if(!decode_surveys() || !binding.ready)return;
    for(unsigned i=0;i<6;i++)rejoin.station[i]=scan.station[i];
    rejoin.surveying=false;
    rejoin.surveyed=true;
    phase="await-connect";
    uint64_t start=timer_monotonic_us();
    if(!home_publish_peer() || !home_wait_connect(1) || !pool_owned(root) ||
       cfg_read(WINDOW)!=original[0] || !pool_blank())return;
    home.connect=true;
    console_printf("air-bcm4360: parked_scan=1 tx=%u consumed=%u unmaps=%u active=%u scrubbed=1 wait_us=%u\n",
        (uint64_t)radio_result.tx_maps,(uint64_t)radio_result.consumed,(uint64_t)radio_result.unmaps,
        (uint64_t)radio_result.active,timer_monotonic_us()-start);
    if(scan.focus_retried)console_write("air-bcm4360: empty_focus_retry=1\n");
    /* A manual credential is supplied only after the survey has retired. */
    reset_generation();
    if(personal.enabled && !personal.automatic) {
        arm_proof(rejoin.pmk,rejoin.nonce,true);
        erase_private(rejoin.pmk,sizeof rejoin.pmk);
        erase_private(rejoin.nonce,sizeof rejoin.nonce);
    }
    lease.requested=true;
    connect_generation(root);
}

/* finish_generation has stopped the worker, cleared the address, removed
 * session keys, verified mapping balance and scrubbed the pinned pool. */
static bool sleep_lease_idle(void) {
    const struct net_device_ops id={.context=&secret.wire.data,.send=lease_send};
    return sleep_link.requested==epoch && sleep_link.park && sleep_link.restored+1==epoch &&
        epoch<=sleep_link.limit && profiles.autojoin==epoch && !profiles.losses &&
        __atomic_load_n(&sleep_link.confirmed,__ATOMIC_ACQUIRE)==epoch && home.started && home.connected && home.disconnect && !home.exit_connected &&
        home.owner && !home.scanning && !home.rejections && !profiles.lost &&
        rejoin.first && rejoin.surveyed && !rejoin.surveying && rejoin.worker==lease.service &&
        lease.worker && lease.stopped && lease.cleared && !lease.dispatch && !deferred.size &&
        provider_live && net_device_sole_selected_idle(&id) && proof_erased &&
        retired && exposed && radio_result.stopped && radio_result.fenced && !radio_result.active &&
        radio_result.rx_maps+radio_result.tx_maps==radio_result.unmaps &&
        dma_owner.passes==2 && !dma_owner.root && !dma_owner.pool &&
        pool_owned(rejoin.root) && pool_blank();
}

/* Home owns the number of connections. A completed Disconnect first
 * exposes a fresh selectable generation, including on the final lease.
 * The foreground owner verifies the actual desktop exit status later. */
static void restart_radio(uint64_t root) {
    while(passed && retired) {
        if(!finish_generation(root))return;
        if(epoch==1)report_first_generation();
        if(!passed)return;
        passed=false;
        if(home.exit_connected) {
            /* No desktop remains to consume a new selectable generation. */
            rejoin.ended=wifi_service_finish(home.owner,&home,&home.command,true);
            passed=rejoin.ended;
            return;
        }
        bool sleeping=sleep_link.requested==epoch && sleep_link.restored!=epoch;
        if(sleeping) {
            if(!sleep_lease_idle() || root!=rejoin.root || sleep_link.parked)return;
            /* Reload the saved catalog from the verified mount after wake. */
            erase_private(&profiles.list,sizeof profiles.list);
            sleep_link.parked=true;
            console_printf("air72-wifi-park: epoch=%u worker_idle=1 dma_idle=1 pool_blank=1\n",epoch);
            if(!sleep_link.park() || sleep_link.restored!=epoch || !pool_owned(root) || !pool_blank())return;
            sleep_link.parked=false;
        }
        phase="rearm";
        if(epoch>=UINT32_MAX || !wifi_service_rearm_connection(home.owner,&home,&home.command,epoch+home.rejections+1))return;
        if(personal.enabled && !personal.automatic) {
            profiles.paused=!(profiles.lost || sleeping);
            if(sleeping && !profile_rescan(2*epoch+home.rejections+1))return;
            if(profiles.lost && !session_only) {
                profiles.lost=false;
                profiles.retry_at=timer_monotonic_us()+2000000;
            }
        }
        if(!home_wait_connect(2*epoch+home.rejections+1)) {
            passed=rejoin.ended;
            return;
        }
        home.connected=home.disconnect=false;
        phase="fresh-nonce";
        if((!personal.enabled || personal.automatic) && epoch>1 && !wpa2_nonce_generate(rejoin.nonce))return;
        ++epoch;
        reset_generation();
        arm_proof(rejoin.pmk,rejoin.nonce,true);
        if(personal.enabled && !personal.automatic)erase_private(rejoin.pmk,sizeof rejoin.pmk);
        erase_private(rejoin.nonce,sizeof rejoin.nonce);
        connect_generation(root);
    }
}

void air_bcm4360_prepare(enum sta_mode mode) {
    if(!probe_passed || preparing)return;
#ifdef SRVROS_AIR71_PREPARE
    const enum sta_mode allowed=air71_assoc?STA_ASSOCIATE:air71_probe?STA_PROBE_ONCE:air71_hold?STA_TX_HOLD:
        air71_discover?STA_PASSIVE:air71_receive?STA_RECEIVE:STA_PREPARE;
    if(layout!=&air71 || !retired || exposed || mode!=allowed)return;
    if(air71_probe && (personal.enabled || target_channel()!=161 || !air71_receive_scope()))return;
    association_mode=air71_assoc;
    probe_once_mode=air71_probe;
    tx_hold=air71_hold;
    passive=air71_discover || air71_hold;
    receiving=air71_receive;
    preparing=true;
    for(;;) {
        run_stage();
#ifdef SRVROS_AIR71_ENDURANCE
        if(lease.worker)report_route();
#endif
        if(air71_endurance)
            console_printf("air71-endurance: epoch=%u span_us=%u waits=%u max_poll_gap_us=%u radio_us=%u\n",
                epoch,series.span,(uint64_t)series.turns,series.max_poll_gap,(uint64_t)radio_result.elapsed_us);
        if(air71_dhcp) {
            if(provider_live && (!air71_worker || epoch==2))lease.retired=retire_provider();
            if((provider_live && (!air71_worker || epoch==2)) ||
               (lease.worker && !lease.stopped) || (lease.admitted && !lease.cleared))retired=false;
            erase_private(lease_plain,sizeof lease_plain);
            erase_private(lease_frame,sizeof lease_frame);
            erase_private(&deferred,sizeof deferred);
        }
        if(air71_wpa)clear_proof();
        if(air71_hold) {
            /* Replay both surveys after fencing and PCI handback. Only the
             * intercepted queue may retain a descriptor, checked by build_join. */
            passed=passed && retired && decode_surveys() && binding.ready && !networks.excess;
            erase_private(focused.data,sizeof focused.data);
            erase_private(focused.station,sizeof focused.station);
            erase_private(scan.data,sizeof scan.data);
            if(air71_worker && epoch==1)for(unsigned i=0;i<6;i++)rejoin.station[i]=scan.station[i];
            erase_private(scan.station,sizeof scan.station);
            erase_private(&live_join,sizeof live_join);
            discovery_trial();
            validate_transfer(false);
        } else if(air71_discover) {
            passed=passed && retired && decode_scan(&scan);
            erase_private(scan.data,sizeof scan.data);
            erase_private(scan.station,sizeof scan.station);
            discovery_trial();
            passed=passed && networks.published && networks.verified && networks.removed &&
                !networks.excess && networks.count==networks.low+networks.high && networks.signal_count;
            phase=passed?"discovered":"discover";
        }
        if(!air71_worker || !passed || !retired || epoch!=1)break;
        /* The registry stays sealed. Only an idle parked provider may
         * cross the boundary after full PCI teardown and key removal. */
        const struct net_device_ops id={.context=&secret.wire.data,.send=lease_send};
        passed=false;
        phase="worker-rearm";
        if(!net_device_sole_selected_idle(&id) || !pool_blank() || !drained() ||
           !vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space()))break;
        rejoin.first=true;
        rejoin.worker=lease.service;
        console_printf("air71-worker: injected=%u observed=%u lost_stop=%u waits=%u\n",
            (uint64_t)series.inject_loss,(uint64_t)series.loss_verified,
            (uint64_t)(series.carrier_down && lease.stopped),(uint64_t)series.loss_waits);
        console_printf("air71-worker: bootstrap=%u dns=%u gateway=%u decrypted=%u mapped_rx=%u mapped_tx=%u acks=%u gap_polls=%u busy_ticks=%u\n",
            (uint64_t)(lease.discover+lease.request),(uint64_t)lease.queries,(uint64_t)lease.gateway,
            (uint64_t)lease.received,(uint64_t)radio_result.rx_maps,(uint64_t)radio_result.tx_maps,
            (uint64_t)series.acks,(uint64_t)series.gap_polls,(uint64_t)series.busy_ticks);
        console_printf("air71-worker: first=%u status=%u span_us=%u turns=%u packets=%u tx=%u unmaps=%u cleared=1 stopped=1 erased=1 scrubbed=1\n",
            (uint64_t)series.completed,(uint64_t)lease.http_status,series.span,lease.turns,
            lease.packets,(uint64_t)link_result.data_released,(uint64_t)radio_result.unmaps);
        epoch=2;
        reset_generation();
        arm_proof(rejoin.pmk,rejoin.nonce,true);
        erase_private(rejoin.pmk,sizeof rejoin.pmk);
        erase_private(rejoin.nonce,sizeof rejoin.nonce);
    }
    if(air71_worker) {
        if(provider_live)lease.retired=retire_provider();
        if(provider_live)retired=false;
        rejoin.complete=passed && retired && epoch==2 && rejoin.first && lease.retired;
        passed=rejoin.complete;
        console_printf("air71-worker: epoch=%u complete=%u same_worker=%u scrubs=%u reuses=%u gap_polls=%u\n",
            epoch,(uint64_t)rejoin.complete,(uint64_t)(rejoin.first && lease.service==rejoin.worker),
            (uint64_t)rejoin.scrubs,(uint64_t)rejoin.reuses,(uint64_t)series.gap_polls);
    }
    return;
#endif
    if(layout==&air61 || pro_home()) {
        bool profiles_mode=air61_trial==&air61_profiles[AIR_BCM_PROFILES];
        if(!air61_trial || personal.enabled!=profiles_mode || prove_mode!=air61_trial->wpa ||
           (profiles_mode || air61_trial==&air61_profiles[AIR_BCM_HOME])!=air_bcm4360_interactive() ||
           lease.requested!=air61_trial->network || client_mode!=air61_trial->network ||
           air61_trial==&air61_profiles[AIR_BCM_ATTACH] || mode!=air61_trial->mode)return;
    } else if(air71_home && layout==&air71) {
        if(!personal.enabled || personal.automatic || !air_bcm4360_interactive() ||
           !prove_mode || !client_mode || !lease.requested || !rejoin.enabled ||
           !retired || exposed || mode!=STA_ASSOCIATE)return;
    } else if(layout!=&air72)return;
    preparing=true;receiving=mode!=STA_PREPARE;
    association_mode=mode==STA_ASSOCIATE;
    probe_once_mode=association_mode || mode==STA_PROBE_ONCE;
    tx_hold=probe_once_mode || mode==STA_TX_HOLD;
    passive=tx_hold || mode==STA_PASSIVE;
    rejoin.surveying=client_mode && rejoin.enabled;
    run_stage();
    erase_private(rejoin.pmk,sizeof rejoin.pmk);
    erase_private(rejoin.nonce,sizeof rejoin.nonce);
    erase_private(rejoin.station,sizeof rejoin.station);
    erase_private(&connection_clock.previous,sizeof connection_clock.previous);
    if(retired)lease_address_report();
    if(provider_live)lease.retired=retire_provider();
    if(prove_mode && !proof_erased)clear_proof();
    if(passive) {
        if(!rejoin.ended && passed && retired && radio_result.fenced && radio_result.filter_restored)
            passed=decode_surveys();
        if(!passed && lease.admitted && !lease.configured)phase="dhcp-incomplete";
        else if(!passed && client_mode && probe_result.gate==7 && !probe_result.matching)
            phase=probe_result.candidates?"probe-rejected":"probe-unanswered";
        else if(!passed && scan.complete)phase="scan";
        erase_private(scan.data,sizeof scan.data);
        erase_private(focused.data,sizeof focused.data);
        erase_private(scan.station,sizeof scan.station);
        erase_private(&live_join,sizeof live_join);
    }
    if(client_mode)console_printf("air-bcm4360: exit_connected=%u epoch=%u stopped=%u cleared=%u retired=%u\n",
        (uint64_t)home.exit_connected,epoch,(uint64_t)lease.stopped,(uint64_t)lease.cleared,(uint64_t)lease.retired);
    bool parked=profiles.parked && rejoin.ended && rejoin.first && passed && retired && lease.retired;
    if(home.attempted && retired)
        home_finish(parked || (passed && radio_result.fenced && link_result.disconnected && link_result.leave_released &&
            lease.stopped && lease.cleared && lease.retired && proof_erased));
    if(receiving && !personal.enabled)discovery_trial();
    if(!personal.enabled)validate_transfer(false);
    else {
        console_printf("air-bcm4360: personal_rows=%u automatic=%u selected=%u verified=%u\n",
            (uint64_t)personal.count,(uint64_t)personal.automatic,(uint64_t)personal.index,
            (uint64_t)(binding.ready && rejoin.ended && passed && home.closed && home.removed));
        if(!personal.automatic)console_printf("air-bcm4360: reliability=1 group_replies=%u pairwise_requests=%u lease_losses=%u\n",
            (uint64_t)profiles.group_replies,(uint64_t)profiles.pairwise_requests,(uint64_t)profiles.lease_losses);
        if(!personal.automatic)console_printf("air-bcm4360: profiles=%u saves=%u forgets=%u scans=%u auto=%u losses=%u error=%u\n",
            (uint64_t)profiles.list.count,(uint64_t)profiles.commits,(uint64_t)profiles.forgets,
            (uint64_t)profiles.rescans,(uint64_t)profiles.autojoin,(uint64_t)profiles.losses,(uint64_t)profiles.error);
#ifdef SRVROS_AIR62_WIFI
        air62_session.auto_attempts=profiles.autojoin;
        air62_session.saved=profiles.list.count;
        air62_session.saves=profiles.commits;
        air62_session.forgets=profiles.forgets;
        air62_session.profile_error=profiles.error;
#endif
        erase_private(&profiles,sizeof profiles);
#ifdef SRVROS_AIR62_WIFI
        air62_rows=personal.count;
#endif
        erase_private(&personal,sizeof personal);
    }
    if(rejoin.enabled) {
        rejoin.complete=rejoin.ended && passed && rejoin.first && (parked || lease.service==rejoin.worker) &&
            rejoin.reuses+1==rejoin.scrubs && rejoin.scrubs==epoch+rejoin.surveyed+rejoin.retries;
        console_printf("air-bcm4360: pool_pages=%u reuses=%u scrubs=%u reserved=%u\n",
            (uint64_t)ARENA,(uint64_t)rejoin.reuses,(uint64_t)rejoin.scrubs,(uint64_t)(exposed || rejoin.scrubs));
        if(!rejoin.complete) {
            if(passed)phase="reconnect-incomplete";
            passed=false;
        }
        console_printf("air-bcm4360: reconnect_first=%u epoch=%u complete=%u same_worker=%u\n",
            (uint64_t)rejoin.first,epoch,(uint64_t)rejoin.complete,
            (uint64_t)(lease.service && lease.service==rejoin.worker));
    }
}

void air_bcm4360_personal(bool automatic) {
    /* Only the private Settings profile may load saved peers on Air6,1.
     * The automatic fixture uses a pre-provisioned peer, not saved networks. */
    bool settings=(layout==&air61 || pro_home()) && air61_trial==&air61_profiles[AIR_BCM_PROFILES] &&
        !automatic && air_bcm4360_interactive();
    if(air71_home && layout==&air71)
        settings=!automatic && air_bcm4360_interactive() && retired && !exposed;
    if((layout!=&air72 && !settings) || !probe_passed || preparing || prove_mode)return;
    personal.enabled=true;
    personal.automatic=automatic;
    if(automatic)return;
    client_mode=prove_mode=rejoin.enabled=lease.requested=true;
    air_bcm4360_prepare(STA_ASSOCIATE);
}

void air_bcm4360_prove(uint8_t pmk[32],uint8_t nonce[32],bool dhcp,uint8_t next_nonce[32],bool client) {
    bool local=layout==&air61 && air61_trial && air61_trial!=&air61_profiles[AIR_BCM_PROFILES] && air61_trial->wpa &&
        dhcp==air61_trial->network && (next_nonce!=NULL)==dhcp && client==dhcp;
    bool single=air71_wpa && layout==&air71 && retired && !exposed && !personal.enabled &&
        target_channel()==161 && dhcp==air71_dhcp && (next_nonce!=NULL)==air71_worker && !client && !lease.requested && !rejoin.enabled;
    bool ready=(layout==&air72 || local || single) && probe_passed && !preparing && !prove_mode;
    if(next_nonce) {
        ready=ready && dhcp && !bytes_equal(nonce,next_nonce,32);
        if(ready) {
            rejoin.enabled=true;
            for(unsigned i=0;i<32;i++) {
                rejoin.pmk[i]=pmk[i];
                rejoin.nonce[i]=next_nonce[i];
            }
        }
        erase_private(next_nonce,32);
    }
    client_mode=ready && client && dhcp;
    if(ready)arm_proof(pmk,nonce,dhcp);
    erase_private(pmk,32);erase_private(nonce,32);
    if(!ready)return;
    prove_mode=true;
    air_bcm4360_prepare(STA_ASSOCIATE);
    if(single && !preparing)clear_proof();
    if(air71_worker) {
        erase_private(rejoin.pmk,sizeof rejoin.pmk);
        erase_private(rejoin.nonce,sizeof rejoin.nonce);
        erase_private(rejoin.station,sizeof rejoin.station);
    }
}

bool air_bcm4360_retired(void) { return retired; }
#ifdef SRVROS_PRO112_WIFI
bool pro112_wifi_idle(void) {
    return retired && !provider_live && (!lease.worker || lease.stopped) &&
        (!lease.admitted || lease.cleared);
}
#endif

#define U(x) ((uint64_t)(x))
static void report_step(const char *session,const struct sta_result *r) {
    console_printf("air-bcm4360: session=%s step=%u timeout=%u callbacks=%u last_reg=%x delay_us=%u reads=%u writes=%u\n",
        session,U(r->step),U(r->timed_out),U(r->callbacks),U(r->last_reg),U(r->last_delay),U(r->reads),U(r->writes));
}
void air_bcm4360_result(void) {
    if(air61_dma_trial())console_printf("air-bcm4360: pcie_reclaim=%x pre_listen=%x pcie_final=%x\n",
        U(air61_pcie.reclaim),U(air61_pcie.listen),U(air61_pcie.final));
#ifdef SRVROS_AIR71_PREPARE
    if(probe_passed && !preparing) {
        phase="checkpoint";
        passed=false;
    }
#endif
    report_step("attach",&air_result);
    if(preparing)report_step("radio",&radio_result);
    if(home.attempted)
        console_printf("air-bcm4360: home_dma=%u current=%u tagged=%u alias=%u bar_pages=%u\n",
            U(dma_owner.passes),U(dma_owner.current),U(dma_owner.tagged),U(dma_owner.alias),U(dma_owner.bar_pages));
    console_printf("air-bcm4360: rom_words=%u gen2_rev=%u wrappers=%x translated=%u rejected=%u\n",
        U(rom_words),U(pcie2),U(wrapper_pages),U(translated),U(rejected));
    if(rom_words && !pcie2)
        console_printf("air-bcm4360: last_component=%x component_info=%x last_descriptor=%x\n",
            U(rom_component),U(rom_revision),U(rom_descriptor));
    console_printf("air-bcm4360: cmd=%x pm_cap=%x pcie_cap=%x power=%x chip=%x erom=%x denied=%x value=%x\n",
        U(command),U(cap_pm),U(cap_pcie),U(power),U(chip),U(erom),U(config_refused),U(refused_value));
    console_printf("air-bcm4360: attach=%u error=%u queried=%u pending=%u refused=%u detail=%x allocated=%u peak=%u timers=%u reads=%u writes=%u us=%u\n",
        U(air_result.attached),U(air_result.error),U(air_result.queried),U(air_result.pending),U(air_result.refused),U(air_result.detail),
        U(air_result.allocated),U(air_result.peak),U(air_result.timers),U(air_result.reads),U(air_result.writes),elapsed);
    const struct sta_revision *r=&air_result.rev;
    console_printf("air-bcm4360: vendor=%x device=%x bus=%u board_vendor=%x reclaimed_timers=%u\n",
        U(r->vendor),U(r->device),U(r->bus),U(r->board_vendor),U(air_result.reclaimed));
    console_printf("air-bcm4360: chip=%x rev=%u d11=%u phy=%u phyrev=%u radio=%x board=%x boardrev=%x nvram=%u\n",
        U(r->chip),U(r->chiprev),U(r->core),U(r->phy),U(r->phyrev),U(r->radio),U(r->board),U(r->boardrev),U(r->nvram));
    if(preparing) {
        const struct sta_result *x=&radio_result;
        console_printf("air-bcm4360: timer_ticks=%u stopped_offset=%x milestones=%x object_writes=%u\n",
            U(x->irq_ticks),U(x->irq_offset),U(x->milestones),U(x->object_writes));
        console_printf("air-bcm4360: clean_attach=%u reattached=%u queried=%u error=%u activate=%u up=%u powered=%u radio=%x up_error=%x mpc_error=%x init=%u resets=%u bands=%u channels=%u\n",
            U(probe_passed),U(x->attached),U(x->queried),U(x->error),U(x->activation),U(x->up),U(x->powered),
            U(x->radio),U(x->up_error),U(x->mpc_error),U(x->init_calls),U(x->reset_calls),U(x->bands),U(x->channels));
        console_printf("air-bcm4360: fill_check=%u slot=%u bytes=%u flags=%x data_high=%x\n",
            U(x->fill_check),U(x->fill_slot),U(x->fill_bytes),U(x->fill_flags),U(x->fill_high));
        console_printf("air-bcm4360: base=%x expected16=%x channel=%u tune_error=%x\n",
            U(x->initial_base),U(x->initial_base&0xffff),U(x->channel),U(x->tune_error));
        if(receiving) {
            console_printf("air-bcm4360: ring_live=%u prior_frees=%u tx_heads=%x total_frees=%u\n",
                U(x->ring_live),U(x->ring_prior),U(x->ring_heads),U(x->ring_frees));
            console_printf("air-bcm4360: aux_ones=%x aux_changed=%x aux_writes=%x aux_holes=%x pcie_status=%x\n",
                U(x->aux_ones),U(x->aux_changed),U(x->aux_writes),U(x->aux_holes),U(x->pcie_status));
            if(x->rx_gate>=2)for(unsigned i=0;i<5;i++) {
                const unsigned *q=x->aux[i];
                console_printf("air-bcm4360: secondary=%u ctl=%x ptr=%x low=%x high=%x status0=%x status1=%x\n",
                    U(i+1),U(q[0]),U(q[1]),U(q[2]),U(q[3]),U(q[4]),U(q[5]));
            }
            console_printf("air-bcm4360: rx_gate=%u tx_idle=%x other_rx=%x tx_fault=%u tx_index=%x tx_status=%x\n",
                U(x->rx_gate),U(x->tx_idle),U(x->other_rx),U(x->tx_fault),U(x->tx_index),U(x->tx_status));
            console_printf("air-bcm4360: mac_before=%x listen=%x mac_after=%x restored=%u polls=%u tsf_delta=%u mac_irq=%x rx_irq=%x\n",
                U(x->mac_before),U(x->mac_listen),U(x->mac_after),U(x->filter_restored),
                U(x->polls),U(x->tsf_delta),U(x->mac_irq),U(x->rx_irq));
            console_printf("air-bcm4360: checked_frames=%u beacons=%u beacon_fcs=%u\n",
                U(x->checked_frames),U(x->beacons),U(x->beacon_fcs));
            console_printf("air-bcm4360: irq_polled=%u claimed=%u deferred=%u mask=%x stopped_reader=%x\n",
                U(x->irq_polled),U(x->irq_claimed),U(x->irq_deferred),U(x->irq_mask),U(x->stopped_reader));
            console_printf("air-bcm4360: rounds=%u dpc=%u processed=%u consumed=%u requests=%u target=%x refilled=%u live_tail=%x\n",
                U(x->rounds),U(x->dpc_calls),U(x->processed),U(x->consumed),U(x->refill_requests),
                U(x->refill_target),U(x->refilled),U(x->live_tail));
            console_printf("air-bcm4360: idle_refills=%u suppressed=%u value=%x readback=%x at_refill=%u\n",
                U(x->idle_requests),U(x->idle_suppressed),U(x->idle_value),U(x->idle_readback),U(x->idle_refilled));
            console_printf("air-bcm4360: first_count=%u first_refill=%u service_gate=%u more=%u service_ticks=%u\n",
                U(x->first_count),U(x->first_refill),U(x->service_gate),U(x->service_more),U(x->service_ticks));
            console_printf("air-bcm4360: ring_slots=%u available_bytes=%u recycled=%u cache_peak=%u timer_calls=%u elapsed_us=%u\n",
                U(x->ring_slots),U(x->ring_bytes),U(x->recycled),U(x->cached_peak),U(x->timer_calls),U(x->elapsed_us));
            console_printf("air-bcm4360: timer_requests=%u repeats=%u value=%x expected=%x readback=%x at_refill=%u timer_mac=%x\n",
                U(x->timer_requests),U(x->timer_repeats),U(x->timer_value),U(x->timer_expected),
                U(x->timer_readback),U(x->timer_refilled),U(x->timer_mac));
            console_printf("air-bcm4360: filter_refreshes=%u timer_return=%x\n",
                U(x->filter_refreshes),U(x->timer_return));
            if(passive) {
                if(air71_discover) {
                    unsigned low=0,high=0;
                    for(unsigned i=1;i<197;i++)if(scan.allowed[i]) {
                        if(i<=14)low++;else high++;
                    }
                    console_printf("air71-scan: allowed_low=%u allowed_high=%u signals=%u wpa=%u privacy=%u complete=%u\n",
                        U(low),U(high),U(networks.signal_count),U(networks.wpa),U(networks.privacy),U(scan.complete));
                }
                console_printf("air-bcm4360: passive=%u scan_phase=%u scan_error=%x scan_polls=%u visits=%u events=%u status=%x scan_mac=%x scan_refreshes=%u\n",
                    U(scan.passive),U(scan.phase),U(scan.error),U(scan.polls),U(scan.visits),U(scan.events),U(scan.status),U(scan.mac),U(scan.refreshes));
                console_printf("air-bcm4360: scan_start_mac=%x changed=%x delta=%x transitions=%u hw_channel=%u scan_channel=%u\n",
                    U(scan.start_mac),U(scan.changed),U(scan.delta),U(scan.transitions),U(scan.hw_channel),U(scan.scan_channel));
                console_printf("air-bcm4360: tx_suspend=%u tx_resume=%u tx_repeat=%u seen=%x paused=%x\n",
                    U(scan.tx_stops),U(scan.tx_resumes),U(scan.tx_repeats),U(scan.tx_seen),U(scan.tx_paused));
                console_printf("air-bcm4360: tx_offset=%x width=%u wanted=%x before=%x after=%x state=%x\n",
                    U(scan.tx_offset),U(scan.tx_width),U(scan.tx_wanted),U(scan.tx_before),U(scan.tx_after),U(scan.tx_state));
                console_printf("air-bcm4360: partial_events=%u home_reads=%u fetches=%u capacity=%u retries=%u\n",
                    U(scan.partials),U(scan.home_reads),U(scan.fetches),U(scan.capacity),U(scan.retries));
                console_printf("air-bcm4360: visits_low=%u visits_high=%u stale=%u unlisted=%u invalid=%u excess=%u\n",
                    U(scan.visits_low),U(scan.visits-scan.visits_low),U(networks.stale),U(networks.unlisted),U(networks.invalid),U(networks.excess));
                console_printf("air-bcm4360: station_queries=%u readable=%x wsec_error=%x auth_error=%x supp_error=%x\n",
                    U(scan.probes),U(scan.readable),U(scan.wsec_error),U(scan.auth_error),U(scan.supp_error));
                console_printf("air-bcm4360: policy_step=%u policy_error=%x policy_verified=%u restore_error=%x policy_restored=%u\n",
                    U(scan.policy_step),U(scan.policy_error),U(scan.policy_verified),U(scan.restore_error),U(scan.policy_restored));
                console_printf("air-bcm4360: tx_empty_before=%x tx_empty_after=%x tx_min_bytes=%u\n",
                    U(scan.tx_empty_before),U(scan.tx_empty_after),U(scan.tx_min_bytes));
                if(scan.focus_retried)console_write("air-bcm4360: empty_focus_retry=1\n");
                console_printf("air-bcm4360: focus_complete=%u passive=%u polls=%u visits=%u events=%u partials=%u status=%x home_reads=%u\n",
                    U(focused.complete),U(focused.passive),U(focused.polls),U(focused.visits),U(focused.events),
                    U(focused.partials),U(focused.status),U(focused.home_reads));
                console_printf("air-bcm4360: focus_records=%u bytes=%u version=%u attempts=%u capacity=%u retries=%u parsed=%u\n",
                    U(focused.count),U(focused.bytes),U(focused.version),U(focused.fetches),U(focused.capacity),
                    U(focused.retries),U(binding.parsed));
                if(tx_hold) {
                    const struct sta_hold *h=&proposal;
                    console_printf("air-bcm4360: join_phase=%u start_error=%x cancel_error=%x waits=%u events=%u event=%u status=%x\n",
                        U(h->phase),U(h->error),U(h->cancel),U(h->waits),U(h->events),U(h->event),U(h->status));
                    console_printf("air-bcm4360: tx_requests=%u queue=%u advance=%x length=%u control=%x flags=%x kind=%x header=%u\n",
                        U(h->requests),U(h->queue),U(h->offset),U(h->length),U(h->control),U(h->flags),U(h->kind),U(h->header));
                    if(probe_once_mode) {
                        const struct sta_probe *p=&probe_result;
                        console_printf("air-bcm4360: probe_sent=%u consumed=%u gate=%u channel=%u scanning=%u initial=%x producer=%x reader=%x fault=%x polls=%u\n",
                            U(p->sent),U(p->consumed),U(p->gate),U(p->channel),U(p->scan_channel),U(p->initial),U(p->producer),U(p->reader),U(p->fault),U(p->polls));
                        console_printf("air-bcm4360: probe_check=%u candidates=%u addressed=%u\n",
                            U(p->check),U(p->candidates),U(p->addressed));
                        console_printf("air-bcm4360: probe_before=%u after=%u frames=%u responses=%u matching=%u\n",
                            U(p->before),U(p->after),U(p->frames),U(p->responses),U(p->matching));
                    }
                    if(association_mode) {
                        const struct sta_link *l=&link_result;
                        console_printf("air-bcm4360: link_stage=%u check=%u kind=%x header=%u length=%u polls=%u channel=%u scanning=%u mac=%x irq=%x rx_irq=%x\n",
                            U(l->stage),U(l->check),U(l->kind),U(l->header),U(l->length),U(l->polls),U(l->channel),
                            U(l->scan_channel),U(l->mac),U(l->irq),U(l->rx_irq));
                        console_printf("air-bcm4360: link_queued=%u published=%u finished=%u freed=%u probes=%u auth=%u assoc=%u leave=%u\n",
                            U(l->queued),U(l->published),U(l->finished),U(l->freed),U(l->probes),U(l->auth),U(l->assoc),U(l->leave));
                        console_printf("air-bcm4360: link_primary=%u width=%u survey=%x reply_center=%u live=%x spec_error=%x checks=%u conflict=%u\n",
                            U(l->primary),U(l->width),U(l->peer_spec),U(l->probe_center),U(l->live_spec),U(l->spec_error),
                            U(l->channel_checks),U(l->center_conflict));
                        console_printf("air-bcm4360: link_txspec=%x bytes=%u flags=%x probe_spec=%x probe_bytes=%u startup=%x startup_error=%x home_checks=%u\n",
                            U(l->tx_spec),U(l->tx_bytes),U(l->header_flags),U(l->probe_spec),U(l->probe_bytes),
                            U(l->startup_spec),U(l->startup_error),U(l->home_checks));
                        console_printf("air-bcm4360: link_auth_format=%u auth_check=%u blocked_stage=%u\n",
                            U(l->auth_format),U(l->auth_check),U(l->blocked_stage));
                        if(prove_mode) {
                            console_printf("air-bcm4360: ba_sequence=%u check=%u tid=%u window=%u sent=%u m2_tid=%u\n",
                                U(l->ba_seq),U(l->ba_check),U(l->ba_tid),U(l->ba_window),U(l->ba_sent),U(l->m2_tid));
                            console_printf("air-bcm4360: bar_sequence=%u check=%u reply=%u window=%u advance=%u sent=%u released=%u\n",
                                U(l->bar_seq),U(l->bar_check),U(l->ba_reply),U(l->ba_accepted),U(l->bar_advance),U(l->bar_sent),U(l->bar_released));
                            console_printf("air-bcm4360: station_ie=%u default_ie=%u raw_m1=%u raw_m3=%u sta_m3=%u conflict=%u peer_exit=%x reason=%u\n",
                                U(l->station_bytes),U(l->default_ie),U(l->raw_m1),U(l->raw_m3),U(l->sta_m3),U(l->rx_conflict),U(l->peer_exit),U(l->peer_reason));
                            console_printf("air-bcm4360: proof_step=%u rx_result=%u m2=%u queue=%u kind=%x length=%u check=%u polls=%u\n",
                                U(l->proof_step),U(l->proof_error),U(l->m2),U(l->m2_queue),U(l->m2_kind),U(l->m2_length),U(l->m2_check),U(l->m2_polls));
                            console_printf("air-bcm4360: proof_released=%u m3=%u verified=%u erased=%u installed=%u\n",
                                U(l->m2_released),U(l->m3),U(l->verified),U(proof_erased),U(l->installed));
                            console_printf("air-bcm4360: m4=%u queue=%u kind=%x length=%u check=%u polls=%u released=%u\n",
                                U(l->m4),U(l->m4_queue),U(l->m4_kind),U(l->m4_length),U(l->m4_check),U(l->m4_polls),U(l->m4_released));
                            console_printf("air-bcm4360: ccmp_active=%u removed=%u repeat_m3=%u protected_rx=%u checked=%u valid=%u\n",
                                U(l->active),U(l->removed),U(l->repeat_m3),U(l->protected_rx),U(l->protected_checked),U(l->protected_valid));
                            if(lease.requested)lease_report(l);
                        }
                        console_printf("air-bcm4360: link_leave_reason=%u peer_mask=%u drain_polls=%u released=%u listen_polls=%u m1=%u\n",
                            U(l->leave_reason),U(l->leave_peer),U(l->leave_polls),U(l->leave_released),U(l->listen_polls),U(l->m1));
                        console_printf("air-bcm4360: link_auth_reply=%u status=%u assoc_reply=%u status=%u read_error=%x associated=%u disconnected=%u\n",
                            U(l->auth_reply),U(l->auth_status),U(l->assoc_reply),U(l->assoc_status),U(l->read_error),U(l->associated),U(l->disconnected));
                        console_printf("air-bcm4360: link_services=%u tx_only=%u processed=%u callbacks=%u delivered=%u eapol=%u\n",
                            U(l->services),U(l->tx_only),U(l->processed),U(l->callbacks),U(l->delivered),U(l->eapol));
                    }
                    console_printf(probe_once_mode?
                        "air-bcm4360: tx_intercepted=%u checked=%u idle_after=%u maps=%u unmaps=%u released=%u\n":
                        "air-bcm4360: tx_held=%u checked=%u parked=%u maps=%u unmaps=%u released=%u\n",
                        U(h->held),U(h->verified),U(h->idle),U(h->maps),U(h->unmaps),U(h->cleared));
                }
                console_printf("air-bcm4360: station_samples=%u sources=%x set_infra=%x set_auth=%x live_peer=%u\n",
                    U(scan.station_samples),U(scan.station_sources),U(scan.set_infra),U(scan.set_auth),U(scan.live_peer));
                console_printf("air-bcm4360: get_infra=%x get_auth=%x named_auth=%x get_addr=%x get_public=%x\n",
                    U(scan.read_infra),U(scan.read_auth),U(scan.named_auth),U(scan.read_addr),U(scan.read_public));
                console_printf("air-bcm4360: station_identity=%u infra=%u auth=%u error=%x matches=%u eligible=%u echoes=%u conflict=%u join_prepared=%u\n",
                    U(scan.station_ready),U(scan.infra),U(scan.auth),U(scan.station_error),U(binding.matches),
                    U(binding.eligible),U(binding.echoes),U(binding.conflict),U(binding.ready));
                console_printf("air-bcm4360: catalog_pages=%u first_low=%u first_high=%u first_psk=%u\n",
                    U(networks.pages),U(networks.first_low),U(networks.first_high),U(networks.first_psk));
                console_printf("air-bcm4360: scan_complete=%u bytes=%u version=%u records=%u channels=%u low_band=%u high_band=%u\n",
                    U(scan.complete),U(scan.bytes),U(scan.version),U(scan.count),U(networks.channels),U(networks.low),U(networks.high));
            }
            console_printf("air-bcm4360: decoded=%u rejected=%u networks=%u visible=%u conflicts=%u rsn=%u psk_ccmp=%u service=%u snapshot=%u removed=%u\n",
                U(networks.decoded),U(networks.rejected),U(networks.count),U(networks.visible),U(networks.conflicts),
                U(networks.rsn),U(networks.psk),U(networks.published),U(networks.verified),U(networks.removed));
            console_printf("air-bcm4360: mastered=%u published=%u tail=%x after=%x error=%x completed=%u nonempty=%u stopped=%u fenced=%u reserved=%u\n",
                U(x->mastered),U(x->published),U(x->rx_tail),U(x->rx_after),U(x->rx_error),U(x->completed),
                U(x->nonempty),U(x->stopped),U(x->fenced),U(exposed));
        }
        console_printf("air-bcm4360: held=%u requested=%x original=%x verified=%u unchanged=%u\n",
            U(x->held),U(x->requested),U(x->initial_index),U(x->verified),
            U(x->held && x->io_checked && x->initial_index==x->rx_index));
        console_printf("air-bcm4360: rings=%u checked=%u rx_ctl=%x rx_index=%x high=%x status=%x tx_enabled=%x staged=%u valid=%u\n",
            U(x->ring_count),U(x->io_checked),U(x->rx_ctl),U(x->rx_index),U(x->rx_high),U(x->rx_status),
            U(x->tx_enabled),U(x->staged),U(x->ring_valid));
        console_printf("air-bcm4360: mapped_rx=%u mapped_tx=%u unmaps=%u active=%u packets=%u allocated=%u peak=%u timers=%u down_pending=%u pending=%u refused=%u detail=%x\n",
            U(x->rx_maps),U(x->tx_maps),U(x->unmaps),U(x->active),U(x->packets),U(x->allocated),
            U(x->peak),U(x->timers),U(x->down_pending),U(x->pending),U(x->refused),U(x->detail));
    }
    console_printf("air-bcm4360-result: match=%u phase=%s retired=%u ready=%u\n",
        U(matched),phase,U(retired),U(passed && retired));
}

static bool resume_stop(const char *gate,unsigned offset,unsigned live,unsigned saved) {
    console_printf("air72-radio-stop: gate=%s offset=%x observed=%x expected=%x\n",
        gate,(uint64_t)offset,(uint64_t)live,(uint64_t)saved);
    return false;
}

/* A reset can leave the primary selector at ChipCommon or the EROM
 * instead of zero. WIN2 can select a wrapper from the pre-sleep ROM.
 * Never replay a nonzero change to an unrelated config register. */
static bool resume_selector(unsigned offset,uint32_t value) {
    if (!value) return true;
    if (offset==WINDOW) {
        /* Air7,2 S3 returned this exact primary-window transition.
         * Only overwrite it with the saved selector. Never access
         * the BAR through the inherited selection. */
        return value==COMMON || value==erom ||
            (original[0]==0x18001000 && value==0x18003000);
    }
    return offset==0x70 && value>=0x18100000 && value<0x18120000 &&
        !(value&4095) && (wrapper_pages&(1u<<((value-0x18100000)/4096)));
}

/* Accept either the initial pre-DMA rendezvous or the blocked
 * controller between leases. Never grant bus mastering here. */
bool air_bcm4360_resume_card(void) {
    bool parked=sleep_link.parked;
    if (layout!=&air72 || !probe_passed || !preparing || !home.attempted ||
        (parked ? !sleep_lease_idle() :
         (sleep_link.park || home.started || !rejoin.surveying || epoch!=1 ||
          !retired || exposed || dma_owner.passes)))
        return resume_stop("owner",0,epoch,1);
    uint64_t root=parked?rejoin.root:dma_owner.root;
    if (!card || !identity(card)) return resume_stop("identity",0,0,1);
    unsigned cmd=pci_read_config16(card,4);
    if (cmd!=(INTX_OFF|MEM)) return resume_stop("command",4,cmd,INTX_OFF|MEM);
    unsigned pm=pci_read_config16(card,cap_pm+4);
    if (pm&3) return resume_stop("power",cap_pm+4,pm,0);
    unsigned header=cfg_read(cap_pcie);
    if (header!=cap_header) return resume_stop("express",cap_pcie,header,cap_header);
    if (!drained()) return resume_stop("drain",cap_pcie+10,1,0);
    if (!vmm_kernel_root_current(root)) return resume_stop("root",0,0,1);
    for (unsigned i=0;i<PAGES;i++)
        if (!vmm_kernel_mmio_pat3_matches(root,aperture+i*4096,layout->ram+i*4096,39,true))
            return resume_stop("mapping",i,0,1);

    /* Only restore read request size, relaxed ordering, auxiliary power
     * and no-snoop policy from the same fenced device. Never replay the
     * adjacent W1C status or a function reset. */
    unsigned control=cap_pcie+8, before=pci_read_config16(card,control);
    /* MRRS encodings 6 and 7 are reserved. Bit 15 can initiate FLR. */
    if (cap_pcie!=0xac || before>=0x6000 || air72_control>=0x6000 ||
        ((before^air72_control)&~0x7c10u) || (device_status()&0x2e))
        return resume_stop("control",control,before,air72_control);

    /* Admit every change before making the first write. */
    unsigned reset=0,primary=0;
    bool admitted=true;
    for (unsigned i=0;i<sizeof windows/sizeof *windows;i++) {
        uint32_t value=cfg_read(windows[i]);
        if (windows[i]==WINDOW) primary=value;
        if (value==original[i]) continue;
        if (original[i]==UINT32_MAX || !resume_selector(windows[i],value))
            admitted=resume_stop("selector",windows[i],value,original[i]);
        reset|=1u<<i;
    }
    if (!admitted) return false;
    console_printf("air72-radio-window: primary=%x saved=%x\n",
        (uint64_t)primary,(uint64_t)original[0]);
    for (unsigned i=0;i<sizeof windows/sizeof *windows;i++)
        if ((reset&(1u<<i)) && !cfg_write(windows[i],original[i]))
            return resume_stop("restore",windows[i],cfg_read(windows[i]),original[i]);

    /* Re-read the interconnect just as on cold attach. An identical PCI
     * function alone does not prove the wrapper map survived. */
    if (!cfg_write(WINDOW,COMMON)) return resume_stop("common",WINDOW,cfg_read(WINDOW),COMMON);
    volatile uint32_t *cc=(void *)(aperture+layout->regs-layout->ram);
    unsigned id=cc[0],table=cc[0xfc/4],gen=pcie2,pages=wrapper_pages,words=rom_words;
    bool match=id==chip && table==erom;
    bool layout_ok=match && cfg_write(WINDOW,erom) && read_layout(cc,256) &&
        pcie2==gen && wrapper_pages==pages && rom_words==words;
    /* A rejected scan must not replace the worker's trusted wrapper set. */
    pcie2=gen;
    wrapper_pages=pages;
    rom_words=words;
    if (!restore_windows()) return resume_stop("handback",WINDOW,cfg_read(WINDOW),original[0]);
    if (id!=chip) return resume_stop("chip",0,id,chip);
    if (table!=erom) return resume_stop("erom",0xfc,table,erom);
    if (!layout_ok) return resume_stop("layout",0,0,1);
    for (unsigned i=0;i<sizeof windows/sizeof *windows;i++) {
        unsigned live=cfg_read(windows[i]);
        if (live!=original[i]) return resume_stop("readback",windows[i],live,original[i]);
    }
    if (!identity(card) || !drained() || pci_read_config16(card,4)!=(INTX_OFF|MEM))
        return resume_stop("fence",4,pci_read_config16(card,4),INTX_OFF|MEM);
    if (cfg_read(cap_pcie)!=cap_header || pci_read_config16(card,control)!=before ||
        (device_status()&0x2e))
        return resume_stop("control-drift",control,pci_read_config16(card,control),before);
    if (before!=air72_control) pci_write_config16(card,control,air72_control);
    unsigned after=pci_read_config16(card,control);
    console_printf("air72-radio-control: before=%x saved=%x after=%x\n",
        (uint64_t)before,(uint64_t)air72_control,(uint64_t)after);
    if (after!=air72_control || !drained() || (device_status()&0x2e) ||
        pci_read_config16(card,4)!=(INTX_OFF|MEM))
        return resume_stop("control-readback",control,after,air72_control);
    if (parked) sleep_link.restored=epoch;
    console_printf("air72-radio: pages=%u reset=%x chip=%x erom=%x layout=1\n",
        (uint64_t)PAGES,(uint64_t)reset,(uint64_t)id,(uint64_t)table);
    return true;
}

#ifdef SRVROS_AIR62_WIFI
/* Only non-identifying counters leave the private radio controller. */
struct air62_wifi_status air62_wifi_status(void) {
    return (struct air62_wifi_status){
        .attached=probe_passed,.started=home.started,.published=!!home.owner,
        .connected=home.connected,.configured=lease.configured,.removed=home.removed,
        .retired=retired && !provider_live && (!lease.worker || lease.stopped) &&
                 (!lease.admitted || lease.cleared),.rows=air62_rows,
        .closed=rejoin.complete && passed && home.closed && home.exited && lease.stopped && lease.cleared && lease.retired,
        .tx=lease.frames_tx,.rx=lease.frames_rx,
        .total_tx=air62_session.total_tx+lease.frames_tx,
        .total_rx=air62_session.total_rx+lease.frames_rx,
        .leases=air62_session.leases,
        .auto_connected=air62_session.auto_connected,
        .auto_attempts=air62_session.auto_attempts,
        .saves=air62_session.saves,
        .saved=air62_session.saved,
        .forgets=air62_session.forgets,
        .profile_error=air62_session.profile_error
    };
}
#endif
