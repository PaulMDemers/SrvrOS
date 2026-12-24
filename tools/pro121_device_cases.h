/* Each case gets a fresh process. A failed device handoff is terminal. */
static void device_case(int argc,char **argv) {
    bool engine=mode==DEV_ENGINE_BUSY || mode==DEV_ENGINE_DIRTY;
    assert(mode<=DEV_LATE_DATA && argc==((mode==DEV_LINE || engine)?4:3));
    if(engine) {
        fault_engine=(unsigned)atoi(argv[3]);
        assert(fault_engine<INTEL_BDW_TLB_ENGINES);
    }
    fault_slot=(unsigned)atoi(argv[2]);
    assert(fault_slot<2);
    if(mode==DEV_LINE) {
        fault_tile=(unsigned)atoi(argv[3]);
        assert(fault_tile<DESK_TILES);
    }
    if(mode==DEV_FALLBACK_STALL)error=NO_EVENT;
    assert(display_present_begin(7));
    uint32_t *pixels=display_present_owned_staging(7)->address;
    bool publishing=mode<=DEV_REPLAY,exiting=mode==DEV_EXIT_STALL;
    unsigned good=fault_slot+(publishing?(mode==DEV_REPLAY?2:0):1);
    for(unsigned i=0;i<=good;i++) {
        /* Readers on the two slots see different bytes. Replays use
         * identical content on the same slot to isolate sequence checks. */
        memset(pixels,1+(i%2),DESK_TILES*4096);
        display_present_damage(0,0,DESK_WIDTH,DESK_HEIGHT);
        if(i==good)break;
        assert(display_present_frame(7) && desk.front==i%2);
        check_image(pixels);
    }
    assert(!device.injected && arms==good && device.accepted==good);
    if(mode==DEV_DELAY) {
        unsigned before=waits;
        assert(display_present_frame(7) && device.injected && device.blocked);
        assert(waits-before>=16 && device.accepted==arms && !device.pending);
        check_image(pixels);
        /* The just-retired slot can now be reused, including a partial tile. */
        pixels[0]^=1;
        display_present_damage(0,0,1,1);
        assert(display_present_frame(7) && desk.front==fault_slot);
        check_image(pixels);
        assert(display_present_end(7) && !reader_pins && device.accepted==arms);
        model_finish(true);
        printf("PASS slot %u delayed completion before reuse and return\n",fault_slot);
        return;
    }
    if(exiting)assert(!display_present_end(7));
    else assert(!display_present_frame(7));
    assert(device.injected && desk.fault && poisoned && published && desk.bound);
    assert(device.accepted==good && desk.retired==good && desk.stores==2*DESK_PAGES);
    if(publishing) {
        assert(arms==good && !device.pending && reader_pins==pin(desk.front));
        if(mode==DEV_REPLAY)assert(device_image(fault_slot) && version(fault_slot)!=desk.sequence);
        else assert(!device_image(fault_slot));
    } else {
        assert(arms==good+1 && device.pending && desk.front==fault_slot);
        assert(live==programmed && live==desk_gpu[desk.target]);
        assert(reader_pins==(exiting?pin(fault_slot):3u));
        if(mode==DEV_LATE_CHANGE || mode==DEV_LATE_DATA) {
            assert(acked==arms);
            if(mode==DEV_LATE_DATA)assert(!device_image(desk.target));
        }
        else {
            assert(device.blocked && (uint32_t)(frame-latch)>=2);
            if(mode==DEV_FALLBACK_STALL)assert(!(iir&DESK_DONE));
            else assert(iir&DESK_DONE);
        }
    }
    unsigned copied=flushes,issued=arms;
    assert(!display_present_frame(7) && !display_present_end(7));
    assert(!display_present_unprepare_owned(&desk.token) && copied==flushes && issued==arms);
    model_finish(false);
    printf("PASS device refusal %u slot %u tile %u engine %u retained both slots\n",mode,fault_slot,fault_tile,fault_engine);
}
