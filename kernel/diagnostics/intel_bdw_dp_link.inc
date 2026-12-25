/* Private to the external provider. A single pre-staged RGB888 SST
 * route on pipe B. No PLL, PHY table, timing or watermark stores. */
#define LINK_ON (1u << 31)
#define PIPE_ACTIVE (1u << 30)
#define BUF_IDLE (1u << 7)
#define DDI_B_FUNC 0x61400u
#define PIPE_B_CONF 0x71008u
#define PIPE_B_FRAME 0x71040u
#define PLANE_B 0x71180u
#define SURF_B 0x7119cu
#define XRGB8888 0x18000000u
#define TIMING(hi, lo) ((((uint32_t)(hi) - 1) << 16) | ((lo) - 1))

static bool link_register(const struct channel *c, uint32_t reg, bool write)
{
    if (!c->route || !c->plan) return false;
    if (reg == c->ddi || reg == c->ddi + 0x40 || reg == DDI_B_FUNC ||
        reg == PIPE_B_CONF || reg == PLANE_B || reg == SURF_B) return true;
    if (write) return false;
    uint32_t phy = 0x64e00 + 0x60 * c->grant.port;
    if (reg >= phy && reg < phy + 9 * 8) return true;
    if (reg == 0x46100 + 4u * c->grant.port || reg == c->ddi + 0x44) return true;
    switch (reg) {
    case 0x130040: case 0x46144: case 0x45104:
    case 0x44414: case 0x44418: case 0x4441c:
    case 0x6f400: case 0x7f008: case 0x701ac:
    case 0x61000: case 0x61004: case 0x61008: case 0x6100c: case 0x61010:
    case 0x61014: case 0x6101c: case 0x61030: case 0x61034: case 0x61040:
    case 0x61044: case 0x61410: case 0x71030: case PIPE_B_FRAME:
    case 0x71188: case 0x711a4: case 0x711ac:
        return true;
    default: return false;
    }
}

/* The discovery entry point cannot reach this DPCD write set. */
static bool link_request(struct channel *c, const uint8_t *tx, unsigned size)
{
    if (!c->prepared || size < 4 || size > 9) return false;
    unsigned addr = ((unsigned)tx[1] << 8) | tx[2];
    if (tx[0] == 0x90)
        return size == 4 && ((addr == 0x202 && tx[3] == 5) || (addr == 0x100 && tx[3] == 2));
    if (tx[0] != 0x80 || size != 5u + tx[3] || c->enabled) return false;
    const struct bdw_dp_plan *p = c->plan;
    switch (addr) {
    case 0x600: return !c->transport && size == 5 && tx[4] == 1;
    case 0x107: return !c->transport && size == 6 && !tx[4] && tx[5] == 1;
    case 0x100: return !c->transport && size == 6 && tx[4] == p->rate &&
                        tx[5] == (p->lanes | p->enhanced);
    case 0x102:
        if (size == 5 && !tx[4]) return c->transport != 0;
        if (size != 5u + p->lanes || tx[4] != 0x21 + ((c->transport >> 8) & 7)) return false;
        break;
    case 0x103:
        if (size != 4u + p->lanes) return false;
        break;
    default: return false;
    }
    if (!c->transport || (c->transport & 0x700) > 0x100) return false;
    for (unsigned i = size - p->lanes; i < size; i++)
        if (tx[i] != c->drive) return false;
    return true;
}

static bool matches(struct channel *c, uint32_t reg, uint32_t mask, uint32_t expected)
{
    uint32_t v;
    return read_reg(c, reg, &v) && v != UINT32_MAX && (v & mask) == expected;
}

static bool panel_ok(struct channel *c)
{
    return matches(c, 0x6f400, 0xf7000000, 0x82000000) &&
           matches(c, 0x7f008, LINK_ON | PIPE_ACTIVE, LINK_ON | PIPE_ACTIVE) &&
           matches(c, 0x701ac, UINT32_MAX, c->route->panel_surface);
}

/* The independent owner chooses the PLL, PHY, watermark and GGTT
 * backing. Recompute the timing and ratios from the discovered sink. */
static bool staged(struct channel *c)
{
    const struct bdw_dp_plan *p = c->plan;
    const struct bdw_dp_mode *m = &p->mode;
    const struct bdw_dp_route *r = c->route;
    if (!r->surface || (r->surface & 4095) || (r->stride & 63) ||
        r->stride < 4u * m->width || r->stride > 16384 ||
        r->surface + (uint64_t)r->stride * m->height > (1ull << 32) ||
        r->surface == r->panel_surface || !(r->watermark >> 16)) return false;
    const uint32_t image[][2] = {
        {0x46100 + 4u * c->grant.port, p->rate == 6 ? 0x40000000 : 0x20000000},
        {0x46144, ((unsigned)c->grant.port + 1) << 29},
        {0x61000, TIMING(m->htotal, m->width)}, {0x61004, TIMING(m->htotal, m->width)},
        {0x61008, TIMING(m->hsync_end, m->hsync_start)},
        {0x6100c, TIMING(m->vtotal, m->height)}, {0x61010, TIMING(m->vtotal, m->height)},
        {0x61014, TIMING(m->vsync_end, m->vsync_start)},
        {0x6101c, TIMING(m->width, m->height)},
        {0x61030, (63u << 25) | p->data_m}, {0x61034, p->data_n},
        {0x61040, p->link_m}, {0x61044, p->link_n},
        {0x61410, 0x21}, {0x71030, 0}, {0x45104, r->watermark},
        {0x71188, r->stride}, {0x711a4, 0}, {SURF_B, r->surface}
    };
    if (!matches(c, 0x130040, 0xf3e80000u, 1u << 30)) return false;
    for (unsigned i = 0; i < sizeof(image) / sizeof(image[0]); i++)
        if (!matches(c, image[i][0], UINT32_MAX, image[i][1])) return false;
    return true;
}

static bool dark(struct channel *c)
{
    return matches(c, DDI_B_FUNC, UINT32_MAX, 0) &&
           matches(c, PIPE_B_CONF, UINT32_MAX, 0) &&
           matches(c, PLANE_B, UINT32_MAX, XRGB8888) &&
           matches(c, c->ddi + 0x40, UINT32_MAX, 0);
}

static bool put(struct channel *c, uint32_t reg, uint32_t value, uint32_t mask)
{
    return store(c, reg, value, true) && matches(c, reg, mask, value & mask);
}

static bool pause_link(struct channel *c, unsigned us)
{
    if (!access_ok(c)) return false;
    uint64_t before = c->last;
    delay(c, us);
    return access_ok(c) && (c->last - before >= us || fault(c, BDW_AUX_CLOCK));
}

static bool await_bit(struct channel *c, uint32_t reg, uint32_t bit, bool on, unsigned limit)
{
    for (unsigned i = 0; i <= limit; i++) {
        uint32_t value;
        if (!read_reg(c, reg, &value) || value == UINT32_MAX) return false;
        if (!!(value & bit) == on) return true;
        if (i < limit && !pause_link(c, 100)) return false;
    }
    return fault(c, BDW_AUX_TIMEOUT);
}

static bool train_pattern(struct channel *c, uint32_t tp, uint8_t drive)
{
    unsigned swing = drive & 3, emphasis = (drive >> 3) & 3;
    if (swing > 2 || emphasis > 3 - swing) return false;
    unsigned index = (swing == 0 ? 0 : swing == 1 ? 4 : 7) + emphasis;
    uint32_t phy = 0x64e00 + 0x60 * c->grant.port + 8 * index;
    for (unsigned i = 0; i < 2; i++) {
        uint32_t word = c->route->phy[index][i];
        if (!word || !matches(c, phy + 4 * i, UINT32_MAX, word)) return false;
    }
    uint32_t buffer = LINK_ON | (c->original & ~BUF_IDLE) | (index << 24) |
                      ((c->plan->lanes - 1u) << 1);
    if (!put(c, c->ddi + 0x40, tp, UINT32_MAX) ||
        !put(c, c->ddi, buffer, ~BUF_IDLE) ||
        (!c->transport && !pause_link(c, 520)) ||
        !matches(c, c->ddi, UINT32_MAX, buffer)) return false;
    c->drive = drive;
    c->transport = tp;
    c->buffer = buffer;
    return true;
}

static bool enable_pipe(struct channel *c)
{
    const struct bdw_dp_mode *m = &c->plan->mode;
    c->function = 0x82000000u | ((uint32_t)c->grant.port << 28) |
                  (m->hpositive << 16) | (m->vpositive << 17) | ((c->plan->lanes - 1u) << 1);
    if (!staged(c) || !matches(c, DDI_B_FUNC, UINT32_MAX, 0) ||
        !matches(c, PIPE_B_CONF, UINT32_MAX, 0) || !matches(c, PLANE_B, UINT32_MAX, XRGB8888) ||
        !put(c, DDI_B_FUNC, c->function, UINT32_MAX) ||
        !put(c, PIPE_B_CONF, LINK_ON, ~PIPE_ACTIVE) ||
        !await_bit(c, PIPE_B_CONF, PIPE_ACTIVE, true, 500) ||
        !put(c, PLANE_B, LINK_ON | XRGB8888, UINT32_MAX) ||
        !put(c, SURF_B, c->route->surface, UINT32_MAX)) return false;
    for (unsigned i = 0; i < 50; i++) {
        uint32_t live;
        if (!read_reg(c, 0x711ac, &live)) return false;
        if (live == c->route->surface) {
            c->enabled = true;
            return true;
        }
        if (!pause_link(c, 1000)) return false;
    }
    return fault(c, BDW_AUX_TIMEOUT);
}

static bool restore_pipe(struct channel *c)
{
    if (c->enabled) {
        uint32_t first, frame;
        if (!put(c, PLANE_B, XRGB8888, UINT32_MAX) ||
            !put(c, SURF_B, c->route->surface, UINT32_MAX) ||
            !read_reg(c, PIPE_B_FRAME, &first)) return false;
        /* Cross two frame boundaries before disabling the pipe. */
        for (unsigned i = 0; ; i++) {
            if (i == 100 || !pause_link(c, 1000) || !read_reg(c, PIPE_B_FRAME, &frame))
                return false;
            if (frame - first > 3) return false;
            if (frame - first >= 2) break;
        }
        if (!put(c, PIPE_B_CONF, 0, ~PIPE_ACTIVE) ||
            !await_bit(c, PIPE_B_CONF, PIPE_ACTIVE, false, 500) ||
            !put(c, DDI_B_FUNC, 0, UINT32_MAX)) return false;
        c->enabled = false;
    }
    if (c->transport &&
        (!put(c, c->ddi, c->original & ~BUF_IDLE, ~BUF_IDLE) ||
         !put(c, c->ddi + 0x40, 0, UINT32_MAX) ||
         !await_bit(c, c->ddi, BUF_IDLE, true, 20))) return false;
    c->transport = 0;
    c->prepared = false;
    return dark(c) && matches(c, c->ddi, UINT32_MAX, c->original);
}

static bool apply(struct channel *c, enum bdw_dp_step step, uint8_t drive)
{
    if (!ready(c) || !panel_ok(c)) return false;
    uint32_t tp = LINK_ON | (c->plan->enhanced ? 1u << 18 : 0);
    switch (step) {
    case DP_PREPARE:
        if (!dark(c) || !staged(c) || !read_reg(c, c->ddi, &c->original) ||
            (c->original & ~0x10001u) != BUF_IDLE) return false;
        c->prepared = true;
        return true;
    case DP_TPS1: return train_pattern(c, tp, drive);
    case DP_TPS2: return train_pattern(c, tp | 0x100, drive);
    case DP_IDLE:
    case DP_NORMAL:
        tp |= step == DP_IDLE ? 0x200 : 0x300;
        if (!put(c, c->ddi + 0x40, tp, UINT32_MAX)) return false;
        c->transport = tp;
        return step == DP_NORMAL || await_bit(c, c->ddi + 0x44, 1u << 25, true, 20);
    case DP_ENABLE: return enable_pipe(c);
    case DP_RESTORE: return restore_pipe(c);
    }
    return false;
}

static enum intel_gt_write link_source(void *ctx, enum bdw_dp_step step,
                                       const struct bdw_dp_plan *plan, uint8_t drive)
{
    struct channel *c = ctx;
    unsigned before = c->result->source_writes;
    if (plan == c->plan && apply(c, step, drive)) return GT_WRITE_DONE;
    return c->result->source_writes == before ? GT_WRITE_NONE : GT_WRITE_UNCERTAIN;
}

static bool link_live(void *ctx, struct bdw_dp_live *live)
{
    struct channel *c = ctx;
    if (!ready(c) || !panel_ok(c) || !staged(c)) return false;
    live->port = c->grant.port;
    live->panel_ok = true;
    live->underrun = !matches(c, 0x44414, LINK_ON, 0) ||
                     !matches(c, 0x4441c, LINK_ON, 0) ||
                     !matches(c, 0x44418, LINK_ON, 0);
    if (!c->enabled) return !live->underrun && dark(c);
    if (!matches(c, DDI_B_FUNC, UINT32_MAX, c->function) ||
        !matches(c, PIPE_B_CONF, UINT32_MAX, LINK_ON | PIPE_ACTIVE) ||
        !matches(c, PLANE_B, UINT32_MAX, LINK_ON | XRGB8888) ||
        !matches(c, 0x711ac, UINT32_MAX, c->route->surface) ||
        !read_reg(c, PIPE_B_FRAME, &live->frame)) return false;
    live->enabled = true;
    live->mode = c->plan->mode; /* staged() checked every timing and M/N word */
    return true;
}
