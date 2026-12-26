/* Single protected checkout. Share the desktop's simulated plane, device
 * image, GGTT and boot reservations across the handback. No second slot. */
static struct {
    const struct early_pair *p;
    enum handback_case fault;
    struct scanout_interval grant, child;
    uint64_t gate, parent, serial, epoch, time, translation[DESK_PAGES];
    struct bdw_flip_source source[2];
    struct intel_bdw_primary_flip flip[2];
    unsigned retired;
    bool visible, complete;
} seed;

static bool seed_cache(void) {
    const struct x86_cache_snapshot *s=&cache_sample;
    uint64_t base=MODEL_MMIO+0x800000+span(0).first*8ull;
    if(s->cpu.physical_bits!=39)return false;
    for(unsigned i=0;i<VIEWS;i++)if(!cache_uc(s,base+4096ull*i,MODEL_UC))return false;
    for(unsigned i=0;i<DESK_BANDS;i++) {
        unsigned m,t,e,checks;
        if(!x86_cache_range(s,pa[0][i],pages[i],MODEL_WB,&m,&t,&e,&checks) ||
           !checks || m!=6 || t!=6 || e!=6)return false;
    }
    return true;
}
/* Like the desktop, check both temporary intervals. The persistent loan
 * API requires a sealed parent which would prevent this handback. */
static bool seed_owned(void) {
    return !interrupts && root==desk.root && boot_image_held(seed.p) &&
        seed.epoch==desk.token.epoch && display_access_pinned(&desk.token) &&
        scanout_boot_gate_held(&desk,seed.gate) && protected_ring.sealed &&
        scanout_interval_held(&protected_ring,MODEL_ENDPOINT,ring_span) &&
        seed.grant.serial==seed.parent && seed.child.serial==seed.serial &&
        seed.child.driver==&desk && seed.grant.driver==&desk && !seed.grant.lender &&
        !seed.child.firmware && !seed.grant.firmware && !seed.child.sealed && !seed.grant.sealed &&
        seed.grant.address_pages==MODEL_ENTRIES && seed.child.address_pages==MODEL_ENTRIES &&
        scanout_interval_held(&seed.grant,MODEL_ENDPOINT,span(0)) &&
        scanout_interval_held(&seed.child,MODEL_ENDPOINT,span(0)) &&
        seed.child.lender==&seed.grant && supplied[0]==HANDOFF_ALL && !supplied[1];
}
static bool seed_table(bool bound) {
    unsigned first=span(0).first;
    for(unsigned i=0;i<MODEL_ENTRIES;i++) {
        uint64_t word=bound && i>=first && i-first<DESK_PAGES?
            expected_pte(0,i-first,true):initial_pte(i);
        if(ggtt[i]!=word)return false;
    }
    for(unsigned i=0;i<DESK_PAGES;i++)
        if(seed.translation[i]!=expected_pte(0,i,bound))return false;
    for(unsigned i=0;i<MODEL_FENCE*1024;i++)if(recovery[i]!=(0xdeadbeefu^i))return false;
    for(unsigned i=0;i<16*1024;i++)if(ring_image[i]!=(MODEL_CANARY^i))return false;
    return true;
}
static uint32_t *seed_page(unsigned i) {
    return (uint32_t *)seed.p->cpu[i/1400]+(i%1400)*1024;
}
static uint32_t seed_word(unsigned page,unsigned word) {
    return page<DESK_TILES?0x81ac0000u^(page*1024+word):MODEL_CANARY;
}
static bool seed_pixels(void) {
    for(unsigned i=0;i<DESK_PAGES;i++) {
        const uint32_t *cpu=seed_page(i);
        for(unsigned j=0;j<1024;j++)
            if(cpu[j]!=seed_word(i,j) || device.pixels[0][i][j]!=cpu[j])return false;
    }
    return true;
}
/* Synthetic fetch independent of the CPU's completion report. Compare
 * all visible bytes against the expected image, including the return.
 * This cannot measure a physical pipe CRC. */
static bool seed_scanout(unsigned target) {
    uint32_t fetched=live;
    if(seed.fault==HB_STALE_SCANOUT && target==0)fetched=desk_gpu[DESK_ORIGINAL];
    for(unsigned i=0;i<DESK_TILES;i++) {
        const uint32_t *tile;
        if(fetched==desk_gpu[DESK_ORIGINAL])tile=recovery+i*1024;
        else if(fetched==desk_gpu[0] && seed.translation[i]==expected_pte(0,i,true))
            tile=device.pixels[0][i];
        else return false;
        for(unsigned j=0;j<1024;j++) {
            uint32_t want=target==0?seed_word(i,j):0xdeadbeefu^(i*1024+j);
            if(tile[j]!=want)return false;
        }
    }
    return true;
}
static uint64_t seed_now(void *ctx) { assert(ctx==&seed);return ++seed.time; }
static bool seed_proof(void *ctx,const struct bdw_flip_source *s,struct bdw_flip_proof *out) {
    if(ctx!=&seed || !seed.visible || seed.retired>=2 || s!=seed.source+seed.retired ||
       s->consumer!=seed.flip+seed.retired || !seed_owned())return false;
    unsigned from=seed.retired?0:DESK_ORIGINAL,to=seed.retired?DESK_ORIGINAL:0;
    *out=(struct bdw_flip_proof){s,&desk,&seed,&seed.child,&desk_gpu[from],&desk_gpu[to],
        root,seed.epoch,seed.retired+1,++seed.time,BDW_FLIP_REQUIRED,s->consumer->p.state};
    return true;
}
static bool seed_read(void *ctx,uint32_t reg,uint32_t *out) {
    if(ctx!=&seed || !seed_owned())return false;
    switch(reg) {
    case 0x70040:*out=frame;break;
    case 0x70180:*out=DESK_CONTROL;break;
    case 0x70188:*out=DESK_STRIDE;break;
    case 0x6001c:*out=DESK_SOURCE;break;
    case 0x701a4:*out=0;break;
    case 0x7019c:*out=programmed;break;
    case 0x701ac:*out=live;break;
    default:return false;
    }
    return true;
}
static enum intel_gt_write seed_write(void *ctx,uint32_t reg,uint32_t target) {
    if(ctx!=&seed || reg!=0x7019c || live!=programmed || !seed_owned() ||
       target!=(seed.retired?0:desk_gpu[0]) || !seed.visible)return GT_WRITE_NONE;
    programmed=target;
    return seed.fault==(seed.retired?HB_RETURN:HB_FORWARD)?GT_WRITE_UNCERTAIN:GT_WRITE_DONE;
}
static bool seed_step(unsigned step) {
    unsigned from=step?0:DESK_ORIGINAL,to=step?DESK_ORIGINAL:0;
    struct bdw_flip_source *s=seed.source+step;
    struct intel_bdw_primary_flip *f=seed.flip+step;
    struct bdw_flip_io io={&seed,seed_proof,seed_read,seed_write,seed_now};
    s->object=s;
    s->binding=(struct bdw_flip_binding){.owner=&desk,.provider=&seed,.lifetime=&seed.child,
        .from_mapping=&desk_gpu[from],.to_mapping=&desk_gpu[to],.root=root,.epoch=seed.epoch,
        .sequence=step+1,.admitted_at=++seed.time,.ggtt_address_bytes=1ull<<32,
        .from_gpu=desk_gpu[from],.to_gpu=desk_gpu[to],.mapped_bytes=4128ull*4096,
        .vendor=0x8086,.device=DESK_DEVICE,.source_size=DESK_SOURCE,.control=DESK_CONTROL,
        .stride=DESK_STRIDE};
    if(!(step?intel_bdw_primary_flip_rollback(seed.flip,f,s):intel_bdw_primary_flip_begin(f,s,io)) ||
       intel_bdw_primary_flip_poll(f)!=BDW_FLIP_WAIT)return false;
    ++frame;
    live=programmed;
    if(intel_bdw_primary_flip_poll(f)!=BDW_FLIP_DONE)return false;
    for(unsigned n=0;n<2;n++) {
        ++frame;
        if(!intel_bdw_primary_flip_recheck(f))return false;
    }
    /* A separate synthetic retirement receipt is required even after latch. */
    unsigned receipt=step && seed.fault==HB_READER?1:step+1;
    if(receipt!=seed.retired+1 || !seed_owned() || !seed_table(true) ||
       !seed_pixels() || !seed_scanout(to))return false;
    if(!checkout_storage(step?ON_ORIGINAL:ON_IMAGE))return false;
    seed.retired=receipt;
    return true;
}

bool boot_round_trip(const struct early_pair *p,enum handback_case fault) {
    if(seed.p || !boot_image_held(p))return false;
    seed.p=p;
    seed.fault=fault;
    seed.epoch=p->token.epoch;
    desk.token=p->token;
    desk.root=root;
    interrupts=false;
    pa=p->physical;
    mode=MODEL_DRAG;
    model_init();
    supplied[1]=0;
    seed.gate=scanout_boot_gate_enter(&desk,MODEL_ENDPOINT);
    if(!seed.gate || !scanout_interval_claim_driver_gpu_only(&seed.grant,&desk,MODEL_ENDPOINT,
        sizeof ggtt,span(0)) || !scanout_interval_borrow_driver(&seed.child,&seed.grant,&desk,span(0)))
        return false;
    seed.parent=seed.grant.serial;
    seed.serial=seed.child.serial;
    memcpy(seed.translation,table[0],sizeof seed.translation);
    if(!seed_owned() || !seed_table(false) || live || programmed || !seed_cache() ||
       !seed_scanout(DESK_ORIGINAL) || !checkout_storage(BEFORE_BIND))return false;
    for(unsigned i=0;i<DESK_PAGES;i++) {
        if(!(i%VIEW_WORDS) && !seed_owned())return false;
        if(fault==HB_PARTIAL && i==1400)return false;
        table[0][i]=expected_pte(0,i,true);
    }
    /* Explicitly model translation and writeback completion in RAM. */
    memcpy(seed.translation,table[0],sizeof seed.translation);
    if(fault==HB_BAD_TLB)seed.translation[4159]=NATIVE_DUMMY;
    if(!seed_table(true) || !seed_owned() || !checkout_storage(BOUND))return false;
    for(unsigned i=0;i<DESK_PAGES;i++) {
        uint32_t *cpu=seed_page(i);
        for(unsigned j=0;j<1024;j++)cpu[j]=seed_word(i,j);
        memcpy(device.pixels[0][i],cpu,4096);
    }
    if(fault==HB_PIXELS)device.pixels[0][3999][1023]^=1;
    seed.visible=seed_pixels();
    if(!seed.visible || !seed_step(0) || !seed_step(1) || seed.retired!=2 ||
       programmed || live || !seed_owned())return false;
    for(unsigned i=DESK_PAGES;i--;) {
        if(!(i%VIEW_WORDS) && !seed_owned())return false;
        table[0][i]=expected_pte(0,i,false);
    }
    if(fault!=HB_UNRESTORED)memcpy(seed.translation,table[0],sizeof seed.translation);
    if(!seed_table(false) || !seed_owned() || !checkout_storage(UNBOUND))return false;
    scanout_interval_release(&seed.child);
    scanout_interval_release(&seed.grant);
    if(scanout_interval_held(&seed.child,MODEL_ENDPOINT,span(0)) ||
       scanout_interval_held(&seed.grant,MODEL_ENDPOINT,span(0)) ||
       !scanout_boot_gate_leave(&desk,seed.gate))return false;
    supplied[0]=0;
    seed.complete=true;
    return true;
}
bool boot_return_intact(const struct early_pair *p,enum handback_case fault) {
    if(!seed.complete || seed.p!=p || !early_held(p) || seed.epoch==p->token.epoch ||
       supplied[0] || supplied[1] || live || programmed || scanout_boot_gate_held(&desk,seed.gate))
        return false;
    if(fault==HB_CHANGED_IMAGE)seed_page(2800)[0]^=1;
    if(fault==HB_STALE_MAPPING)table[0][4159]=expected_pte(0,4159,true);
    if(fault==HB_CHANGED_RING)ring_image[0]^=1;
    return seed_table(false) && seed_pixels();
}

/* Require evidence of the actual stopping point, including the distinction
 * between an uncertain store, a latch and an independent reader receipt. */
void check_seed_stop(enum handback_case f) {
    if(f>=HB_NO_PROVIDER && f<=HB_MISSING_ACK) {
        assert(!seed.p);
        return;
    }
    assert(seed.p && seed.gate && seed.serial && seed.parent);
    if(f==HB_CLEAN || f>=HB_EXPIRED) {
        assert(seed.complete && seed.retired==2 && !scanout_boot_gate_held(&desk,seed.gate));
        if(f==HB_STALE_MAPPING)assert(table[0][4159]==expected_pte(0,4159,true));
        if(f==HB_CHANGED_IMAGE)assert(!seed_pixels());
        if(f==HB_CHANGED_RING)assert(ring_image[0]!=MODEL_CANARY);
        return;
    }
    assert(!seed.complete && scanout_boot_gate_held(&desk,seed.gate));
    switch(f) {
    case HB_PARTIAL:
        assert(table[0][1399]==expected_pte(0,1399,true) && table[0][1400]==NATIVE_DUMMY);
        break;
    case HB_BAD_TLB:assert(table[0][4159]!=seed.translation[4159]);break;
    case HB_PIXELS:assert(!seed.visible && !seed_pixels() && !seed.flip[0].p.attempts);break;
    case HB_FORWARD:case HB_RETURN: {
        unsigned n=f==HB_RETURN;
        assert(seed.retired==n && seed.flip[n].p.uncertain && seed.flip[n].retained &&
               seed.flip[n].reason==BDW_FLIP_WRITE && programmed!=live);
        break;
    }
    case HB_STALE_SCANOUT:
        assert(seed.flip[0].p.state==BDW_FLIP_LATCHED && !seed.retired && live==desk_gpu[0]);
        break;
    case HB_READER:
        assert(seed.flip[1].p.state==BDW_FLIP_LATCHED && seed.retired==1 && !live);
        break;
    case HB_UNRESTORED:
        assert(seed.retired==2 && table[0][0]==NATIVE_DUMMY && seed.translation[0]!=table[0][0]);
        break;
    default:abort();
    }
}
