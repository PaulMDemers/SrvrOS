/* Hosted Pro STA lifetime, with the same PCI, GSI and DMA providers
 * used by the direct queue tests. One fresh process per attempt. */
struct sta_revision fixture_board;
static unsigned visits,stops,waited,stop_polls;
static uint8_t ram[2097152];
#define VISIT(id) (1u<<(id))

static void serve_peer(void) {
    unsigned before=peer_completions;
    lines[0x34]|=REMOTE_IRR;
    deliver_peer();
    assert(peer_completions==before+1 && lines[0x34]==0xa029);
}

void fixture_visit(unsigned id) {
    assert(result.step==id && !(visits&VISIT(id)) && rx.session && !rx.detached);
    visits|=VISIT(id);
    assert(read_card(4)==0x08100402 && !pci_claim_release(&claim));
    assert(!pro112_rx_release_input(&rx) && !irq_handler_remove(peer_token));
    if (id==2 || id==13) serve_peer();
    if (id==12 && STAGE("late-drift")) lines[0x35]=1u<<24;
    if (id==12 && rx.attempted) {
        assert(rx.retired && rx.watch_closed && result.fenced && unmaps==2);
        if (placed) {
            const uint32_t *original=(const void *)(heap+(rx.base-0x1000000));
            for (unsigned i=0;i<256;i++) assert(original[i*4+2]==addresses[i]);
        }
    }
}
static bool fixture_write(unsigned offset,unsigned value) { assert(0);return false; }
static uint64_t fixture_now(void) { return 1+waited*100; }
static bool fixture_watch(int (*fn)(void *),void *ctx,int *rc,struct sta_result *r) {
    assert(r==&result && !stops && !rx.attempted && !starts);
    *rc=fn(ctx);
    return true;
}
static void fixture_stop(void) { assert(!stops++); }
static bool fixture_listen(void) {
    assert(!rx.attempted && !starts && result.held==1 && result.ring_heads==15);
    assert(result.initial_base==rx.base && result.active==256 && result.rx_maps==256 && !result.tx_maps);
    assert(rx.base==(CASE("live-watch-sta-vendor")?0x1019000:BASE));
    uint32_t *ring=(void *)(heap+(rx.base-0x1000000));
    for (unsigned i=0;i<256;i++) addresses[i]=ring[i*4+2];
    assert(rx.startup==PRO112_CHANNEL && result.rx_gate==3 && pro112_rx_radio_valid(&rx));
    if (STAGE("gate-mac")) regs[0x120/4]^=1u<<26;
    if (STAGE("gate-channel")) result.target_channel=1;
    if (STAGE("gate-clock")) regs[0x1e0/4]=0;
    if (STAGE("gate-swap")) {
        unsigned tmp=ring[2];ring[2]=ring[6];ring[6]=tmp;
    }
    if (STAGE("policy")) rx.batch.finish=NULL;
    if (STAGE("drift")) lines[0x35]=1u<<24;
    return true;
}
/* Choose a translation only for the descriptor read. Packet writes
 * always use the fetched address and the current write-only leaves. */
static const uint32_t *fetch_descriptor(unsigned index) {
    volatile uint32_t *q=regs+0x220/4;
    uint64_t base=predicted_iova(q[0],q[2],q[3],4096);
    assert(base==rx.base && index<256);
    uint64_t iova=base+16*index;
    if (!relocated) return device_range(iova,16,1);
    uint64_t entry=leaf(iova);
    /* The exchange reads descriptors 1, 0, 2, ... from the current page. */
    unsigned expected=STAGE("rx-exchange") && fetches<2 ? 1-fetches : fetches;
    assert(entry==(NEW_RING|1) && index==expected);
    ++fetches;
    if (STAGE("rx-stale-full") || (index==0 && STAGE("rx-stale-first")) ||
        (index==7 && (STAGE("rx-stale-mixed") || STAGE("rx-stale-same"))) ||
        (index==8 && STAGE("rx-stale-late"))) entry=cached_leaf;
    const uint32_t *desc=translated_range(entry,iova,16,1);
    if (desc!=pmm_phys_to_virt(NEW_RING+16*index)) {
        assert(desc==pmm_phys_to_virt(OLD_RING+16*index));
        last_stale=index;
        stale_fetches++;
    }
    return desc;
}
static void write_packet(unsigned index) {
    assert(index<256 && !heap[addresses[index]-0x1000000]);
    unsigned target=STAGE("rx-exchange") && index<2 ? 1-index : index;
    const uint32_t *desc=fetch_descriptor(target);
    assert(desc);
    uint8_t *slot=device_slot(desc);
    if ((index==7 && (STAGE("rx-wrong-half") || STAGE("rx-wrong-page"))) ||
        (index==8 && STAGE("rx-wrong-late"))) {
        /* Perturb the modeled request only. Leave the submitted ring intact. */
        uint64_t iova=predicted_iova(desc[1],desc[2],desc[3],SIZE);
        slot=device_range(iova^(STAGE("rx-wrong-half")?SIZE:4096),SIZE,2);
    }
    assert(slot && !slot[0] && !slot[1]);
    if (beacon_batch) {
        write_beacon(slot,index);
        return;
    }
    slot[0]=8;
    if (index==7 && STAGE("rx-header-only")) return;
    /* All-zero payloads still change the seeded backing. */
    memset(slot+40,0,8);
    if (placed) {
        slot[40]=index;
        slot[41]=255-index;
    }
    if (index==7 && STAGE("rx-length")) slot[1]=8;
    if (index==7 && STAGE("rx-overrun")) slot[48]^=1;
}
static bool stale_read_fault(void) {
    return STAGE("rx-stale-first") || STAGE("rx-stale-mixed") || STAGE("rx-stale-late") ||
        STAGE("rx-stale-full") || STAGE("rx-stale-same");
}
static bool invalid_changes(void) {
    return stale_read_fault() ||
        STAGE("rx-exchange") || STAGE("rx-wrong-half") || STAGE("rx-wrong-page") || STAGE("rx-wrong-late") ||
        STAGE("rx-poll-rewind") || STAGE("rx-header-only") || STAGE("rx-length") || STAGE("rx-overrun") ||
        STAGE("rx-missing") || STAGE("rx-neighbor") || STAGE("rx-stray") ||
        STAGE("rx-late-missing") || STAGE("rx-descriptor") || STAGE("rx-sync") ||
        STAGE("rx-sync-reader") || STAGE("rx-empty-write") || STAGE("rx-ninth");
}
static void check_changes(void) {
    unsigned late=STAGE("rx-full")?248:STAGE("rx-late") || STAGE("rx-late-only");
    unsigned sampled=STAGE("empty") || STAGE("rx-late-only")?0:8;
    assert(rx.retired && rx.changes.verified && rx.changes.sampled==sampled);
    if (relocated) assert(fetches==sampled+late && !stale_fetches);
    if (placed) assert(observed && matched && samples_checked);
    unsigned changed=beacon_batch?beacon_changes:placed?differences:9*(sampled+late);
    assert(rx.changes.late==late && rx.changes.changed_bytes==changed);
    assert(result.completed==sampled && result.checked_frames==sampled && result.received==!!sampled);
}
static void check_rejection(void) {
    if (placed) {
        assert(observed && matched==STAGE("rx-stale-same") && !samples_checked && differences);
        assert(wrong_tags==(STAGE("rx-stale-full")?256u:STAGE("rx-exchange")?2u:0u));
    }
    if (stale_read_fault()) {
        assert(relocated);
        assert(fetches==(STAGE("rx-stale-full")?256u:STAGE("rx-stale-late")?9u:8u));
        assert(stale_fetches==(STAGE("rx-stale-full")?256u:1u));
        assert(last_stale==(STAGE("rx-stale-full")?255u:STAGE("rx-stale-late")?8u:
                            STAGE("rx-stale-first")?0u:7u));
    } else if (relocated) {
        assert(!stale_fetches && fetches==(STAGE("rx-wrong-late")?9u:8u));
    }
    assert(result.refused && !result.fenced && !result.received && !result.checked_frames);
    assert(!result.down_returned && !result.detach_started && result.active==256 && !result.unmaps);
    assert(rx.watch_closed && drains==1 && waits==1 && !rx.master && !rx.retired && !unmaps);
    assert(!rx.changes.verified && !bells && supervisor.key.attempted && supervisor.key.fenced);
    assert(dma_domain_state(&rx.domain)==DMA_QUARANTINED && pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==129);
}
static bool fixture_delay(uint64_t us) {
    if (us==10) {
        assert(waited==(STAGE("rx-poll-rewind")?2u:1u) && rx.posted && !drains && !unmaps && !regs[0x220/4]);
        assert(read_card(4)==0x08100406 && device_watch_state(&watch.state)==WATCH_LIVE);
        assert(++stop_polls<=1000 && (regs[0x230/4]>>28)==2);
        if (STAGE("rx-stuck")) return true;
        regs[0x230/4]&=0xffff;
        if (STAGE("rx-past")) regs[0x230/4]=result.initial_index+4096+16;
        if (STAGE("rx-rewind")) regs[0x230/4]-=16;
        if (STAGE("rx-poll-rewind")) regs[0x230/4]+=16;
        if (STAGE("rx-partial")) regs[0x230/4]++;
        bool full=STAGE("rx-full") || STAGE("rx-stale-full");
        if (full || STAGE("rx-late") || STAGE("rx-late-only") || STAGE("rx-late-missing") ||
            STAGE("rx-wrong-late") || STAGE("rx-stale-late")) {
            unsigned end=full?256:result.completed+1;
            if (!STAGE("rx-late-missing"))
                for (unsigned i=result.completed;i<end;i++) write_packet(i);
            regs[0x230/4]=result.initial_index+end*16;
        }
        return true;
    }
    if (us==50) return false;
    if (us==100 && waited==1 && STAGE("rx-poll-rewind")) {
        assert(result.completed==1 && !drains && rx.master);
        ++waited;
        regs[0x230/4]=0x20000000|result.initial_index;
        return true;
    }
    assert(us==100 && !waited++ && rx.posted && !drains && !unmaps);
    assert(read_card(4)==0x08100406 && dma_domain_state(&rx.domain)==DMA_SEALED);
    unsigned count;
    assert(dma_domain_pending(&rx.domain,&count) && count==2);
    serve_peer();
    if (STAGE("interrupt")) {
        extern void osl_delay(unsigned);
        osl_delay(3000001); /* Abandon an active adapter call. */
        assert(0);
    }
    if (STAGE("expire")) {
        assert(device_watch_poll(&watch.state,15)==WATCH_BLOCKED && bells==1);
        return true;
    }
    if (STAGE("rx-poll-rewind")) {
        write_packet(0);
        regs[0x230/4]=0x20000000|(result.initial_index+16);
        return true;
    }
    if (STAGE("empty") || STAGE("rx-late-only") || STAGE("rx-empty-write")) {
        if (STAGE("rx-empty-write")) write_packet(0);
        regs[0x230/4]=0x20000000|result.initial_index;
        return false;
    }
    for (unsigned i=0;i<8;i++) {
        if (i==7 && STAGE("rx-missing")) continue;
        write_packet(i==7 && STAGE("rx-neighbor")?8:i);
    }
    if (STAGE("rx-stray")) device_slot(device_ring()+4*255)[SIZE-1]^=1;
    if (STAGE("rx-descriptor")) {
        /* Host corruption of the read-only ring, outside the modeled device. */
        uint32_t *ring=pmm_phys_to_virt(maps[0].mapping.physical);
        ring[1023]^=1;
    }
    regs[0x230/4]=0x20000000|(result.initial_index+(STAGE("rx-ninth")?9:8)*16);
    lines[0x34]|=REMOTE_IRR;
    return true;
}

const char *fixture_trace_init(const char *);
unsigned fixture_trace_end(const void *,const struct sta_result *);
void fixture_lose_route(void) { lines[0x35]=1u<<24; }

static void release_session(void) {
    check_old_backing();
    assert(rx.detached && !result.allocated && !result.packets && !result.active);
    assert(result.ring_count==result.ring_frees && pci_claim_state(&claim)==PCI_CLAIMED);
    lines[0x34]|=REMOTE_IRR;
    assert(!pro112_rx_release_input(&rx) && !pci_claim_release(&claim));
    assert(!pro112_rx_publish(&rx,&test_wifi));
    deliver_peer();
    assert(pro112_rx_release_input(&rx) && !pro112_rx_release_input(&rx));
    assert(pci_claim_release(&claim));
    serve_peer();
    assert(irq_handler_remove(peer_token) && ioapic_hold_release(&owner));
}

static void run_session(struct sta_bus *ops,struct sta_revision captured) {
    fixture_board=captured;
#ifndef PRO112_PRIVATE_START
    fixture_stage=fixture_trace_init(fixture_stage);
    extern void fixture_progress(unsigned,const char *);
    ops->progress=fixture_progress;
#endif
    ops->ram=ram;
    ops->now=fixture_now;
    ops->write=fixture_write;
    ops->delay=fixture_delay;
    ops->before_listen=fixture_listen;
    ops->watch=fixture_watch;
    ops->watch_stop=fixture_stop;
    assert(!sta_attach(ops,&result) && !visits && !rx.admitted);
    ops->watch_stop=NULL;
    assert(!sta_prepare(ops,&result) && !visits && !rx.admitted);
    ops->watch_stop=fixture_stop;
#ifdef PRO112_PRIVATE_START
    extern bool vendor_start(struct sta_bus *,struct sta_result *);
    assert(STAGE("vendor"));
    bool route_valid=vendor_start(ops,&result);
    assert(!sta_prepare(ops,&result) && rx.admitted && rx.session);
    if (result.attempted) {
        assert(starts==1 && mapped==2 && rx.posted && waited==1 && !stops);
        assert(result.mastered && result.published && regs[0x224/4]==0x101a000);
        assert(read_card(4)==0x08100402 && !pci_claim_release(&claim) && !irq_handler_remove(peer_token));
        if (STAGE("rx-stuck") || STAGE("rx-past")) {
            assert(stop_polls==(STAGE("rx-stuck")?1000u:1u));
            assert(!drains && !unmaps && !rx.retired && supervisor.key.fenced && !bells);
            assert(device_watch_poll(&watch.state,11)==WATCH_BLOCKED && bells==1);
            assert(pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==129);
        } else if (invalid_changes()) {
            check_rejection();
        } else if (STAGE("expire")) {
            assert(!drains && !unmaps && !rx.retired && supervisor.key.fenced && bells==1);
            assert(pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==129);
        } else {
            check_changes();
            assert(stop_polls==1 && drains==1 && waits==1 && unmaps==2 && rx.retired && rx.watch_closed && !rx.master);
            assert(!pmm_tagged_frames(PMM_FRAME_DMA_PINNED) && result.filter_restored && !bells);
        }
        if (rx.detached) {
            assert(route_valid && peer_completions==2 && pci_claim_state(&claim)==PCI_CLAIMED);
            release_session();
            return;
        }
    } else {
        assert(!starts && !mapped && !rx.attempted && !rx.master && !rx.posted);
        assert(!pmm_tagged_frames(PMM_FRAME_DMA_PINNED) && read_card(4)==0x08100402);
        assert(!result.mastered && !result.published && !result.detach_started && !result.timed_out);
    }
    assert(pci_claim_state(&claim)==PCI_QUARANTINED && !pci_claim_release(&claim));
    assert(!pro112_rx_release_input(&rx) && !ioapic_hold_release(&owner));
    assert(!irq_handler_remove(peer_token) && stops==(unsigned)(result.step>=7 && !result.up_returned));
    assert(ioapic_hold_check(&owner)==route_valid && ioapic_hold_check(&rx.input)==route_valid);
    if (route_valid) serve_peer();
#else
    bool ok=sta_prepare(ops,&result);
    assert(!sta_prepare(ops,&result) && rx.admitted && rx.session);
    assert(ok==(STAGE("ok") || STAGE("default") || STAGE("default24") || STAGE("rx-late") || STAGE("rx-full")));
    assert(read_card(4)==0x08100402 && !pci_claim_release(&claim));
    unsigned failed=fixture_trace_end(regs,&result);
    if (failed) {
        assert(!ok && !rx.detached && !result.detach_returned && !result.timed_out);
        assert(!pro112_rx_release_input(&rx) && !ioapic_hold_release(&owner));
        assert(pci_claim_state(&claim)==PCI_QUARANTINED && !irq_handler_remove(peer_token));
        assert(!pmm_tagged_frames(PMM_FRAME_DMA_PINNED));
        if (failed==13) {
            assert(visits==(VISIT(2)|VISIT(3)|VISIT(7)|VISIT(12)|VISIT(13)));
            assert(result.detach_started && !result.ring_frees && rx.retired && unmaps==2);
        } else {
            assert(visits==(failed==2?VISIT(2):VISIT(2)|VISIT(3)));
            assert(!starts && !mapped && !rx.attempted && !result.published && !result.rx_maps);
        }
        if (STAGE("trace-drift") || STAGE("trace-before")) {
            lines[0x35]=0;
            assert(!ioapic_hold_check(&owner) && !ioapic_hold_check(&rx.input));
        } else serve_peer();
        return;
    }
    unsigned expected=VISIT(2);
    if (!STAGE("attach")) expected|=VISIT(3);
    if (!STAGE("attach") && !STAGE("revision")) expected|=VISIT(7);
    bool hold_failed=STAGE("tx-busy") || STAGE("no-idle") || STAGE("no-clock") || STAGE("dead-clock");
    bool init_failed=STAGE("init-clock") || STAGE("init-tx") || STAGE("init-swap");
    bool up_failed=STAGE("up-clock") || STAGE("up-tx") || STAGE("up-rx") ||
                   STAGE("up-secondary") || STAGE("up-extra-tx");
    bool frozen=STAGE("repeat-producer") || STAGE("early-unmap");
    if (frozen) {
        assert(result.refused && result.detail==0x224 && result.held==1 && rx.startup==PRO112_HELD);
        assert(!result.init_returned && !result.up_returned && !result.unmaps && result.active==256);
    }
    if (hold_failed || init_failed || up_failed) {
        assert(result.refused && !result.up && result.held==1 && result.verified==256);
        assert(!result.published && !result.received && !result.rx_gate && !rx.attempted);
        assert(result.init_returned==(init_failed || up_failed) && result.up_returned==up_failed);
        assert(rx.startup==(hold_failed?0:init_failed?PRO112_HELD:PRO112_INIT_RETURN));
    }
    bool power_failed=STAGE("disabled") || STAGE("radio-error");
    bool channel_failed=STAGE("channel-error") || STAGE("scanning") || STAGE("target") ||
                        STAGE("partial") || STAGE("mistune") || STAGE("unlisted") || STAGE("dfs");
    bool gate_failed=STAGE("gate-mac") || STAGE("gate-channel") || STAGE("gate-clock") || STAGE("gate-swap");
    if (power_failed || channel_failed || gate_failed) {
        assert(result.up && result.refused && result.powered==!power_failed && !result.published);
        assert(rx.startup==(power_failed?PRO112_UP_RETURN:channel_failed?PRO112_POWER:PRO112_CHANNEL));
        assert(result.rx_gate==(gate_failed?3u:0u) && !result.mac_listen && !rx.attempted);
        if (!gate_failed) assert(result.detail==(power_failed?37u:29u));
    }
    if (STAGE("mpc-error") || STAGE("tune-error") || STAGE("bands-error") || STAGE("no-channels")) {
        expected&=~VISIT(7);
        assert(result.refused && !result.init_calls && !result.up && !result.rx_maps);
    }
    if (STAGE("down-count") || STAGE("down-tx") || STAGE("down-producer") || STAGE("down-order") ||
        STAGE("down-missing") || STAGE("down-rx") || STAGE("down-remap") || STAGE("down-packet")) {
        expected|=VISIT(12);
        assert(result.refused && !result.detach_started && rx.retired && result.step==12);
        unsigned left=STAGE("down-count") || STAGE("down-tx") || STAGE("down-order") || STAGE("down-producer")?256:
                      STAGE("down-packet")?0:1;
        assert(result.active==left && result.unmaps==256-left && result.packets==(left?left:1));
        assert(result.down_returned==(STAGE("down-missing") || STAGE("down-packet")));
    }
    bool clean=ok || STAGE("revision") || STAGE("empty") || STAGE("rx-late-only");
    if (clean && !STAGE("revision")) check_changes();
    if (clean || STAGE("detach") || STAGE("detach-pending") || STAGE("down-pending") ||
        STAGE("late-drift") || STAGE("leak")) {
        if (!STAGE("revision")) expected|=VISIT(12);
        if (!STAGE("down-pending") && !STAGE("late-drift")) expected|=VISIT(13);
    }
    assert(result.detach_started==!!(expected&VISIT(13)));
    assert(result.detach_returned==(result.detach_started && !STAGE("detach")));
    assert(result.pending==(unsigned)STAGE("detach-pending"));
    assert(result.down_pending==(unsigned)STAGE("down-pending"));
    if (STAGE("leak")) assert(result.ring_frees==4 && result.allocated==4096);
    assert(visits==expected && stops==(unsigned)(hold_failed || init_failed || frozen || STAGE("startup") || STAGE("startup-selector")));
    if (STAGE("startup-selector"))
        assert(result.refused && result.detail==0x80 && result.writes==9 && !result.rx_maps);
    assert(result.timed_out==(STAGE("attach") || STAGE("startup") || STAGE("interrupt") || STAGE("detach")));
    assert(!result.tx_maps && !result.refilled && !irq_handler_remove(peer_token));
    if (ok) {
        assert(result.init_returned && result.up_returned && result.down_returned && rx.startup==PRO112_RECEIVE);
        unsigned channel=STAGE("default24")?6:STAGE("default")?36:161;
        assert(rx.channel==channel && result.requested_channel==(channel==161?161u:0u));
        assert(result.received && result.checked_frames==8 && result.completed==8 && result.filter_restored);
        assert(result.ring_count==5 && result.rx_maps==256 && result.unmaps==256 && waits==1);
    }
    if (STAGE("empty")) assert(!result.received && result.fenced && !result.completed);
    bool clock_loss=STAGE("grant-clock") || STAGE("publish-clock");
    bool grant_failed=clock_loss || STAGE("grant-radio") || STAGE("publish-mac");
    if (grant_failed) {
        assert(rx.startup==PRO112_RECEIVE && !result.published && !rx.posted);
        assert((!clock_loss || !regs[0x1e0/4]) && regs[0x224/4]==0x8000 && !rx.data_ticket);
        assert(!!rx.ring_ticket==(STAGE("publish-clock") || STAGE("publish-mac")));
    }
    if (STAGE("budget"))
        assert(!rx.master && !result.mastered && !rx.posted && !rx.ring_ticket && !rx.data_ticket);
    bool reader_failed=STAGE("rx-stuck") || STAGE("rx-past") || STAGE("rx-rewind") || STAGE("rx-partial");
    if (reader_failed) {
        assert(stop_polls==(STAGE("rx-stuck")?1000u:1u) && !drains && result.refused);
        assert(result.active==256 && !result.unmaps && !result.fenced && !result.down_returned);
    }
    if (reader_failed || grant_failed || STAGE("interrupt") || STAGE("budget")) {
        assert(device_watch_state(&watch.state)==WATCH_STOPPING && !bells);
        assert(device_watch_poll(&watch.state,11)==WATCH_BLOCKED && bells==1);
    }
    if (invalid_changes()) {
        if (STAGE("rx-poll-rewind")) assert(result.detail==0x230 && result.stopped_reader==0x8010);
        check_rejection();
    } else if (reader_failed || grant_failed || STAGE("expire") || STAGE("deadline") || STAGE("interrupt") || STAGE("budget")) {
        assert(supervisor.key.attempted && supervisor.key.fenced && !rx.retired && !unmaps);
        assert(pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==129);
        assert(drains==(unsigned)STAGE("deadline") && bells==(unsigned)!STAGE("deadline"));
    } else {
        assert(!pmm_tagged_frames(PMM_FRAME_DMA_PINNED));
        if (expected&VISIT(12)) assert(rx.retired && unmaps==2);
        else assert(!starts && !mapped && !rx.attempted);
    }
    if (STAGE("drift") || STAGE("late-drift")) lines[0x35]=0;
    if (clean) {
        release_session();
    } else {
        assert(!rx.detached && !pro112_rx_release_input(&rx) && !ioapic_hold_release(&owner));
        assert(pci_claim_state(&claim)==PCI_QUARANTINED && !pci_claim_release(&claim));
        if (!STAGE("drift") && !STAGE("late-drift")) serve_peer();
    }
#endif
}
