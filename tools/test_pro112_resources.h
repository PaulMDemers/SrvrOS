/* Host only. A write to a data port targets the last delivered index.
 * Zero represents a synthetic pre-existing selection outside 6 and 14.
 * Record targets touched, not initial values or PLL lock. */
struct pmu_effects {
    unsigned resource,pll,timers,coefficients,updates;
};

static void pmu_deliver(struct pmu_effects *s,unsigned offset,unsigned value) {
    switch(offset) {
    case 0x620:
        assert(value==6);
        s->resource=value;
        break;
    case 0x628:
        assert(value==0x200001 && s->resource<16);
        s->timers|=1u<<s->resource;
        break;
    case 0x660:
        assert(value==6 || value==14);
        s->pll=value;
        break;
    case 0x664:
        assert(value==0x09048562 && s->pll<16);
        s->coefficients|=1u<<s->pll;
        break;
    case 0x3600:
        assert(value&0x400);
        s->updates++;
        break;
    default:
        assert(false);
    }
}
