/* Independent host witness. Walk the PMM allocation in physical order.
 * Never use the simulated VT-d walk, descriptor contents or the transport's
 * slot function to decide where a packet should have appeared. */
enum { OLD_RING=0x100000, FIRST_DATA=OLD_RING+4096, DATA_BYTES=256*SIZE,
       NEW_RING=FIRST_DATA+2*DATA_BYTES };
static bool relocated;
static uint32_t previous_ring[1024];
static uint64_t cached_leaf;
static unsigned fetches,stale_fetches,last_stale;
static bool placed,moved,upper,observed,matched,samples_checked;
static unsigned differences,wrong_tags;
static uint8_t baseline[DATA_BYTES];

static void select_placement(void) {
    if (!strncmp(test,"ring-",5)) {
        relocated=true;
        test+=5;
    }
    if (!strncmp(test,"moved-",6)) {
        moved=true;
        test+=6;
    }
    if (!strncmp(test,"lower-",6) || !strncmp(test,"upper-",6)) {
        placed=true;
        upper=*test=='u';
        test+=6;
        assert(!strncmp(test,"live-watch-sta-",15));
        rx.placement=upper?RX_UPPER_FIRST:RX_LOWER_FIRST;
    } else assert(!moved && !relocated);
}

/* Inverse of the two layouts, expressed as page groups. Each group of
 * 16 pages receives one of the eight lanes, starting at its last page. */
static unsigned descriptor_at(unsigned slot) {
    if (!placed) return slot;
    unsigned page=slot/2,lane=7-page/16,round=15-page%16;
    return 16*round+lane+8*((slot%2)!=upper);
}

static void reserve_old_backing(void) {
    assert(maps[0].mapping.physical==(relocated?NEW_RING:OLD_RING));
    if (relocated) {
        /* Return both packet ranges before the data allocation. Keep the
         * old ring reserved as general memory with a valid previous list.
         * Exchange adjacent pages, preserving slot halves and lengths. */
        pmm_free_frame_range(FIRST_DATA,2*DATA_BYTES/4096);
        for (unsigned slot=0;slot<256;slot++) {
            uint32_t *desc=previous_ring+4*descriptor_at(slot);
            desc[1]=SIZE;
            desc[2]=DATA+SIZE*(STAGE("rx-stale-same")?slot:slot^2);
            desc[3]=0x80000000;
        }
        memcpy(pmm_phys_to_virt(OLD_RING),previous_ring,sizeof previous_ring);
    }
    if (!moved) return;
    /* Allocate intervening frames after the ring, before packet allocation.
     * The original destination is now unrelated general memory. */
    assert(pmm_alloc_frames(128)==FIRST_DATA);
    memset(pmm_phys_to_virt(FIRST_DATA),0x6d,DATA_BYTES);
}

static void check_old_backing(void) {
    if (relocated) {
        assert(pmm_frame_has_tag(OLD_RING,PMM_FRAME_GENERAL));
        assert(!memcmp(pmm_phys_to_virt(OLD_RING),previous_ring,sizeof previous_ring));
    }
    if (!moved) return;
    assert(pmm_frames_have_tag(FIRST_DATA,128,PMM_FRAME_GENERAL));
    const uint8_t *old=pmm_phys_to_virt(FIRST_DATA);
    for (unsigned i=0;i<DATA_BYTES;i++) assert(old[i]==0x6d);
}

/* Synthetic length 8, first two payload bytes identify the descriptor.
 * This also catches two plausible completions exchanged in place. */
static bool expected_packet(const uint8_t *bytes,unsigned index) {
    return bytes[0]==8 && !bytes[1] && bytes[40]==index && bytes[41]==255-index &&
        !bytes[42] && !bytes[43] && !bytes[44] && !bytes[45] && !bytes[46] && !bytes[47];
}
/* Check the injected fault itself, separately from deciding whether the
 * batch is valid. Swapping adjacent pages exchanges descriptor rounds
 * (16 apart). A lone redirected write must leave its own slot untouched. */
static void check_stale_slot(unsigned index,const uint8_t *before,const uint8_t *after) {
    unsigned source=index;
    if (!STAGE("rx-stale-same") &&
        (stale_fetches==256 || index==last_stale || index==(last_stale^16)))
        source^=16;
    if (source>=fetches) {
        assert(!memcmp(before,after,SIZE));
    } else {
        assert(expected_packet(after,source));
        assert(!memcmp(before+2,after+2,38) && !memcmp(before+48,after+48,SIZE-48));
    }
}
static void observe_backing(const struct dma_mapping *m,bool device) {
    assert(m->bytes==DATA_BYTES && m->iova==DATA &&
           m->physical==FIRST_DATA+(moved?DATA_BYTES:0));
    const uint8_t *bytes=pmm_phys_to_virt(m->physical);
    if (device) {
        assert(!starts && !rx.master && !observed);
        memcpy(baseline,bytes,DATA_BYTES);
        return;
    }
    assert(!observed && rx.watch_closed && !rx.master && drains==1 && !unmaps);
    observed=true;
    check_old_backing();
    unsigned count=((result.stopped_reader-result.initial_index)&0xffff)/16;
    assert(count<=256 && (!relocated || count==fetches));
    matched=true;
    for (unsigned slot=0;slot<256;slot++) {
        const uint8_t *before=baseline+SIZE*slot,*after=bytes+SIZE*slot;
        unsigned index=descriptor_at(slot);
        if (stale_fetches) check_stale_slot(index,before,after);
        if (index<count && !expected_packet(after,index)) {
            matched=false;
            /* Only the host knows the expected packet identity. Leave
             * missing and stray slots to the normal transport checks. */
            if (after[0]==8 && !after[1]) wrong_tags++;
        }
        for (unsigned j=0;j<SIZE;j++) {
            if (after[j]==before[j]) continue;
            differences++;
            if (index>=count || (j!=0 && (j<40 || j>=48))) matched=false;
        }
    }
}

/* Called at the existing progress boundary after DMA retirement but
 * before STA scrubs its CPU samples. Check logical order and late exclusion. */
void fixture_samples(const uint8_t samples[8][2048]) {
    if (!placed) return;
    assert(!samples_checked && observed && matched && rx.retired && unmaps==2);
    samples_checked=true;
    for (unsigned i=0;i<8;i++) {
        bool present=i<result.completed;
        if (present) assert(expected_packet(samples[i],i));
        for (unsigned j=present?48:0;j<SIZE;j++) assert(!samples[i][j]);
    }
}
