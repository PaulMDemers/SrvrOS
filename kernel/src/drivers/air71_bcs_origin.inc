/* First checked GT lease only. Never read a sleeping engine or access
 * the backing memory named by the inherited ring. Report after release. */
static struct {
    uint32_t words[2][INTEL_COMPLETION_WORDS];
    uint64_t us[2];
    unsigned smi[2], count;
} bcs_origin;

static void bcs_point(struct wake_adapter *a,struct intel_gt_access *g,unsigned n)
{
    if(n>1 || bcs_origin.count!=n || a->uncertain || joint.wake!=a ||
       joint.scope.gpu!=g || joint.scope.state!=IHG_ACTIVE || g->borrows ||
       g->dependents || !intel_gt_access_check(g))return;
    uint32_t *w=bcs_origin.words[n];
    if(!completion_group(a,4,w) || !engine_guard(a) || !intel_gt_access_check(g))return;
    for(unsigned i=0;i<INTEL_COMPLETION_WORDS;i++)if(w[i]==UINT32_MAX)return;
    if(w[7]&~1u)return;
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    if(!bootstrap_smi_supported())return;
    bcs_origin.smi[n]=bootstrap_smi_count(BOOT_SMI_START)-air_boot.seed_smi;
#endif
    bcs_origin.us[n]=now(a);
    if(bcs_origin.us[n])bcs_origin.count++;
}

static bool bcs_matches(const struct intel_completion_result *c)
{
    if(bcs_origin.count!=2 || bcs_origin.us[0]>c->begin_us || bcs_origin.us[1]<c->end_us ||
       bcs_origin.smi[0] || bcs_origin.smi[1])return false;
    for(unsigned i=0;i<INTEL_COMPLETION_WORDS;i++)
        if(bcs_origin.words[0][i]!=c->words[0][4][i] ||
           bcs_origin.words[1][i]!=c->words[1][4][i])return false;
    return true;
}

static void bcs_origin_report(void)
{
    for(unsigned n=0;n<bcs_origin.count;n++) {
        const uint32_t *w=bcs_origin.words[n];
        console_printf("air71-bcs: n=%u us=%u smi_delta=%u d=%u,%u,%u,%u,%u,%u,%u,%u\n",
            (uint64_t)n,bcs_origin.us[n],(uint64_t)bcs_origin.smi[n],
            (uint64_t)w[0],(uint64_t)w[1],(uint64_t)w[2],(uint64_t)w[3],
            (uint64_t)w[4],(uint64_t)w[5],(uint64_t)w[6],(uint64_t)w[7]);
    }
}
