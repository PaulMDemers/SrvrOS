/* Host MMIO only. Model the armed surface and the live base separately. */
static bool bf(const char *,unsigned);
static uint64_t ticks;
static bool model_excluded;
static uint64_t model_ptes[1536];
static uint32_t model_frame=UINT32_MAX-1,model_pending,model_live;
static unsigned model_arms;

static bool native_map(unsigned i,bool open)
{
    assert(i<6 && model_excluded);
    if (!i && open) {
        for (unsigned n=0;n<1536;n++) model_ptes[n]=NATIVE_DUMMY;
        if (bf("device-scanout-foreign",1)) model_ptes[FIX_PAGES-1]^=4096;
    }
    if (!open)
        for (unsigned n=0;n<1536;n++) assert(model_ptes[n]==NATIVE_DUMMY);
    return !bf("device-scanout-map",i+1);
}

bool vmm_reserved_guard_pin_writers(const struct vmm_reserved_guard *g,uint64_t root,
    const struct vmm_alias_span *spans,unsigned count,const void *owner)
{
    assert(count==5 && spans[0].pages==1 && spans[1].pages==3 && spans[2].pages==1 &&
        spans[1].physical==0xc0881000 && spans[2].physical==0xc0101000 &&
        spans[3].physical==0xc0060000 && spans[4].physical==0xc0044000 && model_excluded);
    return vmm_reserved_guard_pin_writer(g,root,spans[0].physical,spans[0].virtual_base,owner);
}

static volatile uint64_t *native_ptes(void)
{
    if (independent_reopened && !native.stores && bf("device-scanout-changed",1))
        model_ptes[FIX_PAGES-1]^=4096;
    if (native.stores%FIX_PAGES==500 &&
        bf("device-scanout-partial",native.invalidations+1)) model_ptes[500]^=4096;
    return model_ptes;
}

static bool native_invalidate_idle(void)
{
    assert(!independent_reopened && !native.stores && !native.invalidations && !model_arms);
    unsigned n=native.preflight_pages ? 2 : 1;
    if (n==2 && bf("device-scanout-late",1)) ticks+=BDW_BOOT_PHASE_US+1;
    return !bf("device-scanout-busy",n);
}

static bool native_invalidate(void)
{
    assert(model_arms==native.invalidations*2 && !model_live && !model_pending);
    for (unsigned i=0;i<1536;i++)
        assert(model_ptes[i]==(native.invalidations || i>=FIX_PAGES ?
            NATIVE_DUMMY : (native.physical+4096*i)|1));
    return !bf("device-scanout-invalidate",native.invalidations+1);
}

static uint32_t native_load(uint32_t reg)
{
    switch (reg) {
    case 0x6001c:return FIX_SOURCE;
    case 0x70040:return model_frame;
    case 0x70180:return FIX_PLANE;
    case 0x70188:return bf("device-scanout-stride",model_arms+1)?4096:FIX_STRIDE;
    case 0x7019c:return model_pending;
    case 0x701a4:return 0;
    case 0x701ac:return model_live;
    default:assert(false);return 0;
    }
}

static void native_arm(uint32_t value)
{
    assert(native.invalidations==1 && model_arms<2 && native.published &&
        value==(model_arms?0:NATIVE_SURFACE) && model_live==model_pending);
    if (!bf("device-scanout-post",++model_arms)) model_pending=value;
}

static bool native_wait(void)
{
    if (bf("device-scanout-timeout",model_arms)) ticks+=BDW_FLIP_US+1;
    model_frame++;
    if (!bf("device-scanout-latch",model_arms)) model_live=model_pending;
    else model_live=4096;
    if (model_arms==2 && bf("device-scanout-mutate",1)) model_ptes[4]^=4096;
    return true;
}

static uint32_t model_imr=UINT32_MAX,model_iir,model_crc;

static void native_crc_delay(void *ctx,uint32_t us)
{
    assert(ctx==&native && us==100);
    ticks+=us;
    ++model_frame;
    if (model_crc && !(model_imr&BDW_EDP_CRC_DONE)) model_iir|=BDW_EDP_CRC_DONE;
}

static uint32_t native_crc_load(uint32_t reg)
{
#ifdef SRVROS_AIR71_SCANOUT
    if (reg==BDW_EDP_PIPE_IIR && bf("device-scanout-underrun",1)) return BDW_EDP_FIFO_UNDERRUN;
#endif
    switch (reg) {
    case BDW_EDP_PIPE_IMR:return model_imr;
    case BDW_EDP_PIPE_IIR:return model_iir;
    case BDW_EDP_PIPE_IER:return 0;
    case BDW_EDP_CRC_CTL:return model_crc;
    case BDW_EDP_CRC_RES:
        assert(model_crc && model_iir==BDW_EDP_CRC_DONE);
        if (model_live && !bf("device-scanout-unchanged",1)) return 0xbbcc;
        if (model_arms==2 && bf("device-scanout-return",1)) return 0xccdd;
        return 0xaabb;
    default:assert(false);return 0;
    }
}

static void native_crc_store(uint32_t reg,uint32_t value)
{
    switch (reg) {
    case BDW_EDP_PIPE_IMR:model_imr=value;break;
    case BDW_EDP_PIPE_IIR:model_iir&=~value;break;
    case BDW_EDP_CRC_CTL:model_crc=value;break;
    default:assert(false);
    }
}
