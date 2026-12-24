/* One original-owner transition. The source remains immutable evidence.
 * Only the post-transition census can qualify the idle interval. */
static bool air_bcs_authorized;

static bool air_bcs_store_allowed(void)
{
    return air_bcs_authorized && !trial_mapping_fault && wake_irq_off() &&
        bootstrap_smi_supported() && bootstrap_smi_count(BOOT_SMI_START)==air_boot.seed_smi;
}

static bool air_bcs_handoff(struct wake_adapter *a,struct intel_gt_access *g,
                            const struct intel_completion_result *source)
{
    const struct intel_ring_transition *r=&ring_native.result;
    if(!bcs_matches(source) || !source->complete || !source->stable || source->reason ||
       (source->enabled && source->enabled!=16) || source->pending || source->flip_wait ||
       source->tlb_pending || source->parser_idle!=3 || g->engine_epoch || r->object ||
       !air_vcs1_ready() || !vcs1_inputs(source) || !vcs1_owner(a,g) ||
       !bootstrap_smi_supported() || bootstrap_smi_count(BOOT_SMI_START)!=air_boot.seed_smi ||
       trial_mapping_fault || !wake_irq_off())return false;
    unsigned writes=source->enabled==16;
    air_bcs_authorized=writes;
    bool ok=ring_run(a,g,source,true);
    air_bcs_authorized=false;
    if(!ok || a->uncertain)return false;
    if(!r->complete || r->uncertain || !r->returned || r->reason || r->borrow.active ||
       g->borrows || g->dependents || r->parent!=g || r->source!=source ||
       r->kind!=(writes?IRT_KIND_ENABLED:IRT_KIND_DISABLED) ||
       !r->bcs.disabled || r->bcs.uncertain || r->bcs.entry_disabled!=!writes ||
       r->store_calls!=writes || r->bcs.attempts!=writes || r->bcs.writes!=writes ||
       r->epoch_before || r->epoch_after!=writes || r->epoch_advanced!=writes ||
       g->engine_epoch!=writes || !r->post_bound || !r->readers_bound ||
       r->post.parent!=g || r->post.engine_epoch!=writes || r->post.reads!=92 ||
       r->post.begin_us<=source->end_us || !vcs1_profile(&r->post) ||
       !vcs1_owner(a,g) || bootstrap_smi_count(BOOT_SMI_START)!=air_boot.seed_smi) {
        a->uncertain=true;
        return false;
    }
    return true;
}

static void air_bcs_report(void)
{
    const struct intel_ring_transition *r=&ring_native.result;
    console_printf("air71-transition: kind=%u reason=%u readers=%u samples=%u attempts=%u writes=%u epoch=%u,%u returned=%u complete=%u\n",
        (uint64_t)r->kind,(uint64_t)r->reason,(uint64_t)r->reader_attempts,(uint64_t)r->bcs.samples,
        (uint64_t)r->store_calls,(uint64_t)r->bcs.writes,(uint64_t)r->epoch_before,
        (uint64_t)r->epoch_after,(uint64_t)r->returned,(uint64_t)r->complete);
    if(r->post.complete)completion_report_named(&r->post,"air71-post");
}
