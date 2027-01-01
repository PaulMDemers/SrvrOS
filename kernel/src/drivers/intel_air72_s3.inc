/* The foreground owns a frozen, already running compositor. The original
 * plane is the reference. Only the dark handoff may leave the driver. */
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_edp_platform.h>
static struct {
    struct bdw_edp_baseline_report baseline;
    struct bdw_edp_cycle_report cycle;
    struct bdw_edp_reopen_report reopen;
    struct bdw_edp_pwm_report light;
    struct bdw_edp_source_image image;
    bool (*sleep)(void);
    unsigned step,command;
    bool complete, repeat, requested;
    uint32_t well_before, well_after;
    uint32_t offset,value;
    struct {
        uint32_t vga,clock,buffer,transport,mask;
        unsigned table,index;
        uint64_t expected,observed;
        bool sampled;
    } reset;
} panel_s3;

static bool panel_layout(void) {
    const struct pci_device *host=pci_device_at(0), *gpu=air_display.adapter.common.gpu;
    return host && gpu && pci_read_config32(host,0)==0x16048086 &&
        pci_read_config32(host,0x50)==0x2c1 && pci_read_config32(host,0xb0)==0x8c000001 &&
        pci_read_config32(host,0xb4)==0x8b800001 && pci_read_config32(host,0xbc)==0x90000001 &&
        pci_read_config32(gpu,0x50)==0x2c1 && pci_read_config32(gpu,0x5c)==0x8c000001;
}

static bool panel_owned(void *ctx) {
    const struct pci_device *gpu=air_display.adapter.common.gpu;
    return ctx==&panel_s3 && desk.parked && !desk.bound && !desk.events &&
        desk.front==DESK_ORIGINAL && desk_pwm.blank_pending && desk_guard() &&
        scheduler_home_held() && pci_read_config16(gpu,4)==panel_s3.command &&
        pci_read_config32(gpu,0)==0x16268086 && pci_read_config32(gpu,0x10)==0xc0000004 &&
        !pci_read_config32(gpu,0x14) && pci_read_config32(gpu,0x18)==0xb000000c &&
        !pci_read_config32(gpu,0x1c);
}

static bool panel_source(void *ctx,const struct bdw_edp_source_image *image) {
    return image && image->backing==&desk && image->epoch==desk.token.epoch &&
        panel_owned(ctx);
}

static volatile uint32_t *panel_reg(uint32_t offset,bool write) {
    if (offset&3) return NULL;
    for (unsigned i=0;i<DESK_MAPS;i++) {
        if (desk_pages[i]!=(offset&~4095u)) continue;
        if (i==8 || i==DESK_INVALIDATE || (i>=DESK_BOOT && i<DESK_PWM_CPU) ||
            (write && !desk_writable(i)) || !desk_alias(i)) return NULL;
        return desk_reg(i,offset);
    }
    return NULL;
}

static bool panel_read(void *ctx,uint32_t offset,uint32_t *value) {
    volatile uint32_t *port=panel_reg(offset,false);
    if (!port || !panel_owned(ctx)) return false;
    panel_s3.offset=offset;
    panel_s3.value=*value=*port;
    return true;
}

static enum intel_gt_write panel_write(void *ctx,uint32_t offset,uint32_t value) {
    volatile uint32_t *port=panel_reg(offset,true);
    if (!port || !panel_owned(ctx)) return GT_WRITE_NONE;
    desk_fence();
    *port=value;
    desk_fence();
    return GT_WRITE_DONE;
}

static uint64_t panel_now(void *ctx) { (void)ctx; return desk_clock(); }
static void panel_delay(void *ctx,uint32_t us) { (void)ctx; (void)timer_delay_us(us); }

/* Keep the first rejected entry separate from the last MMIO read. */
static bool panel_backing_mismatch(unsigned table,unsigned index,uint64_t expected,uint64_t live) {
    panel_s3.reset.table=table;
    panel_s3.reset.index=index;
    panel_s3.reset.expected=expected;
    panel_s3.reset.observed=live;
    return false;
}

/* First inspect the entire set. Only a cleared entry can be repaired.
 * The source is fixed stolen memory plus two withdrawn private ranges.
 * Never substitute a fresh physical page or overwrite a foreign mapping. */
static bool panel_backing(bool repair,uint64_t *hash) {
    if (!panel_owned(&panel_s3) || !panel_layout()) return false;
    for (unsigned i=0;i<DESK_MAPS;i++) if (!desk_alias(i)) return false;
    volatile uint64_t *fences=(volatile uint64_t *)desk_va(8);
    volatile uint64_t *boot=(volatile uint64_t *)desk_va(DESK_BOOT);
    bool changed=false;
    for (unsigned pass=0;pass<=(repair?2u:0u);pass++) {
        uint64_t sum=1;
        for (unsigned b=0;b<3;b++) {
            volatile uint64_t *table=b?desk_table(b-1):boot;
            for (unsigned i=0;i<DESK_PAGES;i++) {
                uint64_t expected=NATIVE_DUMMY+(b?0:4096ull*i),live=table[i];
                if (live!=expected) {
                    if (live || !repair || pass==2)
                        return panel_backing_mismatch(b+1,i,expected,live);
                    if (pass==1) {
                        if (intel_bdw_ggtt_exchange(table+i,0,expected)!=GT_WRITE_DONE) return false;
                        changed=true;
                    }
                }
                sum=sum*33+live;
            }
        }
        for (unsigned i=0;i<32;i++) {
            uint64_t expected=backing.sample[1].fence[i],live=fences[i];
            if (live!=expected) {
                if (i || live || !repair || pass==2 || expected!=BDW_AIR_TILE_FENCE)
                    return panel_backing_mismatch(4,i,expected,live);
                if (pass==1) {
                    volatile uint32_t *reg=desk_reg(8,0);
                    reg[1]=expected>>32;
                    desk_fence();
                    reg[0]=(uint32_t)expected;
                    desk_fence();
                    if (fences[0]!=expected) return false;
                    changed=true;
                }
            }
        }
        if (!panel_owned(&panel_s3) || !panel_layout()) return false;
        if (pass==1 && changed) {
            volatile uint32_t *inv=desk_reg(DESK_INVALIDATE,8);
            if (*inv) return false;
            desk_fence();
            *inv=1;
            desk_fence();
            if (*inv) return false;
        }
        *hash=sum;
    }
    return true;
}

static bool panel_hash(void *ctx,const struct bdw_edp_source_image *image,uint64_t *hash) {
    return panel_source(ctx,image) && panel_backing(false,hash);
}

static bool panel_snapshot(void *ctx,struct bdw_edp_baseline_sample *s) {
    if (!desk_live(DESK_ORIGINAL) || !panel_backing(false,&s->backing_hash) ||
        !panel_read(ctx,0x46100,&s->port) || !panel_read(ctx,0x64000,&s->buffer) ||
        !panel_read(ctx,0x64040,&s->transport) || !panel_read(ctx,0x130040,&s->lcpll) ||
        !panel_read(ctx,0x46200,&s->cdclk) || s->cdclk!=674) return false;
    for (unsigned i=0;i<BDW_EDP_PHY_ENTRIES;i++)
        for (unsigned j=0;j<2;j++)
            if (!panel_read(ctx,0x64e00+8*i+4*j,&s->phy[i][j])) return false;
    return true;
}

static bool panel_resources(void) {
    void *ctx=&panel_s3;
    const struct bdw_edp_dark_io dark={ctx,panel_owned,panel_read,panel_write,panel_now,panel_delay};
    const struct bdw_edp_pwm_io pwm={ctx,panel_owned,panel_read,panel_write,panel_now};
    struct bdw_edp_pwm_report *light=&panel_s3.light;
    struct bdw_edp_pps_report timing;
    const struct bdw_edp_pps_image pps={BDW_EDP_PPS_ON_AIR72,BDW_EDP_PPS_OFF_AIR72,BDW_EDP_PPS_DIV_AIR72};
    const struct bdw_edp_pwm_image saved={0xc0000000,panel_s3.image.pch_pwm_data};
    uint32_t driver,on,off,div,control,data;
    if (!panel_read(ctx,BDW_EDP_WELL_DRIVER,&driver)) return false;
    if (driver!=0xc0000000 && !intel_bdw_edp_reopen_resources(&dark,&panel_s3.reopen)) return false;
    panel_s3.step=5;
    if (!panel_read(ctx,BDW_EDP_PPS_ON_DELAYS,&on) || !panel_read(ctx,BDW_EDP_PPS_OFF_DELAYS,&off) ||
        !panel_read(ctx,BDW_EDP_PPS_DIVISOR,&div)) return false;
    if ((on!=pps.on || off!=pps.off || div!=pps.divisor) &&
        !intel_bdw_edp_pps_restore(&dark,pps,false,&timing)) return false;
    panel_s3.step=6;
    if (!panel_read(ctx,BDW_EDP_PWM_CONTROL,&control) || !panel_read(ctx,BDW_EDP_PWM_DATA,&data))
        return false;
    if (control!=saved.control || data!=saved.data)
        return intel_bdw_edp_pwm_restore(&pwm,saved,false,light);
    /* An already enabled controller must retain the exact clock. */
    light->before=light->after=saved;
    if (!panel_read(ctx,BDW_EDP_SOUTH_CHICKEN2,&light->clock_before)) return false;
    light->clock_after=light->clock_before;
    light->complete=light->clock_after==BDW_EDP_AIR72_CHICKEN2;
    return light->complete;
}

static enum bdw_edp_dark_result panel_suspend(void *ctx,const struct bdw_edp_source_image *image) {
    if (!panel_source(ctx,image)) return BDW_EDP_DARK_REFUSED;
    panel_s3.step=3;
    if (!panel_s3.sleep()) return BDW_EDP_DARK_REFUSED;
    panel_s3.step=4;
    panel_s3.command=2;
    if (!panel_layout() || !panel_resources()) return BDW_EDP_DARK_REFUSED;
    panel_s3.step=7;
    /* Capture the reset image together before repairing any translations.
     * Later checks still use live reads at the point of use. */
    if (!panel_read(ctx,0x41000,&panel_s3.reset.vga) ||
        !panel_read(ctx,0x46100,&panel_s3.reset.clock) ||
        !panel_read(ctx,0x64000,&panel_s3.reset.buffer) ||
        !panel_read(ctx,0x64040,&panel_s3.reset.transport) ||
        !panel_read(ctx,DESK_IMR,&panel_s3.reset.mask)) return BDW_EDP_DARK_REFUSED;
    panel_s3.reset.sampled=true;
    /* Only the reset signature observed after S3. The source
     * rechecks the buffer and lane owner before enabling it. */
    bool lost=panel_s3.reset.buffer==0x81 && image->ddi_lane_bits;
    if (lost && (panel_s3.reset.clock!=0xe0000000 || panel_s3.reset.transport ||
                 panel_s3.reset.mask!=UINT32_MAX)) return BDW_EDP_DARK_REFUSED;
    /* No active consumer may overlap the translations. */
    uint32_t value;
    const uint32_t stopped[]={0x70180,0x71180,0x72180,0x70280,0x71280,0x72280,0x64000,0x7f008,0x6f400,0x43208,0x6f800};
    for (unsigned i=0;i<sizeof stopped/sizeof *stopped;i++)
        if (!panel_read(ctx,stopped[i],&value) || (value&0x80000000)) return BDW_EDP_DARK_REFUSED;
    for (unsigned pipe=0;pipe<3;pipe++)
        if (!panel_read(ctx,0x70080+4096*pipe,&value) || (value&0x3fu))
            return BDW_EDP_DARK_REFUSED;
    if (!panel_read(ctx,0x41000,&value) || value==UINT32_MAX || !(value&0x80000000))
        return BDW_EDP_DARK_REFUSED;
    uint64_t hash;
    if (!panel_backing(true,&hash) || hash!=image->backing_hash) return BDW_EDP_DARK_REFUSED;
    panel_s3.step=8;
    pci_write_config16(air_display.adapter.common.gpu,4,7);
    panel_s3.command=7;
    if (!panel_owned(ctx) || !panel_read(ctx,DESK_IMR,&value)) return BDW_EDP_DARK_REFUSED;
    if (!lost && value==panel_s3.cycle.mask_live) return BDW_EDP_DARK_UNCHANGED;
    if (value!=UINT32_MAX) return BDW_EDP_DARK_REFUSED;
    /* The reset replay bypasses the lost gamma LUT. A matching pipe
     * CRC is still mandatory before the presenter can use this mode. */
    desk.reset_plane=true;
    return lost?BDW_EDP_DARK_S3_BUFFER_RESET:BDW_EDP_DARK_RESET_RECOVERED;
}

static bool panel_begin(bool (*sleep)(void)) {
    bool repeat=panel_s3.step!=0;
    if (!desk_s3 || !sleep || !desk_active() || !desk.parked || !desk.token.epoch ||
        desk.saved_front>1 || !desk_vector(false)) return false;
    if (repeat && (!panel_s3.complete || panel_s3.step!=8 ||
        panel_s3.image.epoch!=desk.token.epoch || panel_s3.image.backing!=&desk)) return false;
    /* Only a verified handback can be superseded by another baseline. */
    __builtin_memset(&panel_s3,0,sizeof panel_s3);
    panel_s3.command=7;
    panel_s3.sleep=sleep;
    panel_s3.step=1;
    panel_s3.repeat=repeat;
    return true;
}

/* EFI leaves the well powered without a driver request. After the
 * first verified wake our request remains asserted under the same
 * display lease. Never toggle it while the pipe is scanning out. */
static bool panel_request_well(void) {
    const uint32_t owned=BDW_EDP_WELL_REQUEST|BDW_EDP_WELL_ON;
    if (!panel_read(&panel_s3,BDW_EDP_WELL_DRIVER,&panel_s3.well_before) ||
        panel_s3.well_before!=(panel_s3.repeat?owned:BDW_EDP_WELL_ON)) return false;
    if (!panel_s3.repeat) {
        if (panel_write(&panel_s3,BDW_EDP_WELL_DRIVER,BDW_EDP_WELL_REQUEST)!=GT_WRITE_DONE)
            return false;
        panel_s3.requested=true;
    }
    return panel_read(&panel_s3,BDW_EDP_WELL_DRIVER,&panel_s3.well_after) &&
        panel_s3.well_after==owned;
}

bool intel_air72_s3_cycle(bool (*sleep)(void)) {
    if (!panel_begin(sleep)) return false;
    const struct bdw_edp_baseline_io io={&panel_s3,panel_owned,panel_snapshot,panel_read,panel_write,panel_now,panel_delay};
    const struct bdw_edp_source_io source={&panel_s3,panel_source,panel_read,panel_write,panel_now,panel_delay,panel_hash};
    struct bdw_edp_baseline_report *base=&panel_s3.baseline;
    struct bdw_edp_source_image *image=&panel_s3.image;
    uint32_t clock;
    if (!panel_read(&panel_s3,BDW_EDP_SOUTH_CHICKEN2,&clock) || clock!=BDW_EDP_AIR72_CHICKEN2 ||
        !intel_bdw_edp_baseline(&io,base) || !panel_request_well()) return false;
    panel_s3.step=2;
    *image=(struct bdw_edp_source_image){.backing=&desk,.epoch=desk.token.epoch,
        .mapped_bytes=DESK_BYTES,.backing_physical=NATIVE_DUMMY&~4095ull,
        .backing_hash=base->sample.backing_hash,.reference_crc=base->crc[2],
        .cdclk_khz=675000,.ddi_lane_bits=base->sample.buffer&0x10010u,
        .pch_pwm_data=desk_pwm.lit&0xffff0000u};
    __builtin_memcpy(image->phy,base->sample.phy,sizeof image->phy);
    bool ok=intel_bdw_edp_source_cycle(&source,image,base,panel_suspend,&panel_s3,&panel_s3.cycle);
    panel_s3.complete=ok && panel_s3.step==8 && desk_live(DESK_ORIGINAL) && desk_vector(false);
    return panel_s3.complete;
}

uint64_t intel_air72_s3_frames(void) { return desk.frames; }

void intel_air72_s3_report(void) {
    struct bdw_edp_cycle_report *c=&panel_s3.cycle;
    const struct bdw_edp_pwm_report *light=&panel_s3.light;
    console_printf("air72-well: repeat=%u before=%x requested=%u after=%x\n",
        (uint64_t)panel_s3.repeat,(uint64_t)panel_s3.well_before,
        (uint64_t)panel_s3.requested,(uint64_t)panel_s3.well_after);
    console_printf("air72-pwm: before=%x control=%x data=%x after=%x writes=%u complete=%u retained=%u\n",
        (uint64_t)light->clock_before,(uint64_t)light->before.control,(uint64_t)light->before.data,
        (uint64_t)light->clock_after,(uint64_t)light->writes,(uint64_t)light->complete,(uint64_t)light->retained);
    if (panel_s3.reset.sampled)
        console_printf("air72-panel-reset: vga=%x clock=%x buffer=%x transport=%x mask=%x table=%u index=%u expected=%x observed=%x\n",
            (uint64_t)panel_s3.reset.vga,(uint64_t)panel_s3.reset.clock,(uint64_t)panel_s3.reset.buffer,
            (uint64_t)panel_s3.reset.transport,(uint64_t)panel_s3.reset.mask,
            (uint64_t)panel_s3.reset.table,(uint64_t)panel_s3.reset.index,
            panel_s3.reset.expected,panel_s3.reset.observed);
    const struct bdw_edp_report *link=&c->restore.panel;
    console_printf("air72-ddi: saved=%x lanes=%x reset=%u trained=%x panel=%u stage=%u aux=%x address=%x attempts=%u status=%x crc0=%x crc1=%x reference=%x\n",
        (uint64_t)panel_s3.baseline.sample.buffer,(uint64_t)panel_s3.image.ddi_lane_bits,
        (uint64_t)(c->dark_result==BDW_EDP_DARK_S3_BUFFER_RESET),(uint64_t)c->restore.trained_buffer,
        (uint64_t)link->panel_stage,(uint64_t)link->stage,(uint64_t)link->aux_status,
        (uint64_t)link->aux_address,(uint64_t)link->aux_attempts,(uint64_t)link->panel_status,
        (uint64_t)c->restore.captured_crc[0],(uint64_t)c->restore.captured_crc[1],(uint64_t)panel_s3.image.reference_crc);
    console_printf("air72-panel: step=%u baseline=%u stage=%u well=%u offset=%x value=%x shutdown=%u source=%u register=%x word=%x link=%u frames=%u crc=%u retained=%u\n",
        (uint64_t)panel_s3.step,(uint64_t)panel_s3.baseline.status,(uint64_t)c->stage,
        (uint64_t)panel_s3.reopen.phase,(uint64_t)panel_s3.offset,(uint64_t)panel_s3.value,
        (uint64_t)c->shutdown.source_error,(uint64_t)c->restore.source_error,
        (uint64_t)c->restore.offset,(uint64_t)c->restore.word,(uint64_t)c->restore.panel.result,
        (uint64_t)c->restore.verified_frames,(uint64_t)c->restore.crc_checks,(uint64_t)c->retained);
}
