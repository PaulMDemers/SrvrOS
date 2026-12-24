/* This receipt ties observations to unbound RAM. It grants no hardware access.
 * No PMM or page-table scans, logging or cleanup dependencies inside wake. */
static struct {
    struct private_trial *owner;
    uint64_t gate,loan[2],parent[2],at[5];
    unsigned points;
    bool failed,closed;
} survey;

static bool survey_live(const struct private_trial *t) {
    if(!t || t!=survey.owner || survey.failed || survey.closed ||
       t->phase!=3 || t->created!=6 || t->scanned!=2 || t->verified!=6 ||
       t->returned || t->reason || t->samples!=4 || t->watch.passes!=4 ||
       t->watch.entries!=P121_MAX_TABLE || t->watch.changed ||
       pair.gate!=survey.gate || pair.mapped || pair.checked || pair.restored ||
       !p121_ring_held() || !pair_held(t) || !census[1].complete ||
       census[1].root!=vmm_current_address_space())return false;
    for(unsigned i=0;i<2;i++)
        if(pair.loan_id[i]!=survey.loan[i] || pair.parent_id[i]!=survey.parent[i])return false;
    for(unsigned i=0;i<6;i++) {
        const struct private_band *b=&t->band[i];
        const struct cache_run *r=&census[1].run[i];
        if(b->returning || b->base!=r->base || b->token.epoch!=r->epoch ||
           b->hold[1].serial!=r->serial || b->hold[1].memory.epoch!=r->epoch)return false;
    }
    return true;
}

#ifdef SRVROS_PRO121_PAT
static bool p121_pat_survey(unsigned n) {
    return n<2 && survey.points==2+2*n && survey_live(survey.owner) &&
        (census[1].strict&8u) && (census[1].effective&8u);
}
#endif

static bool survey_point(unsigned n) {
    uint64_t stamp=now(NULL);
    if(n>=5 || n!=survey.points || !survey_live(survey.owner) ||
       stamp<(n?survey.at[n-1]:census[1].end)) {
        survey.failed=true;
        return false;
    }
    survey.at[survey.points++]=stamp;
    return true;
}

static bool survey_begin(struct private_trial *t,uint64_t base,uint64_t end) {
    if(survey.owner || !cache_holds(t,2) || !pair_held(t) ||
       !cache_same(census,census+1) || !private_locate(pair.baseline,base,end).valid)return false;
    /* Preserve the ordinary pre-wake rejection of unknown entries without
     * sorting (and thereby destroying) the ordered reference table. */
    for(unsigned i=0;i<P121_MAX_TABLE;i++)
        if(!(pair.baseline[i]&1) || pair.baseline[i]>>39)return false;
    survey.owner=t;
    survey.gate=pair.gate;
    for(unsigned i=0;i<2;i++) {
        survey.loan[i]=pair.loan_id[i];
        survey.parent[i]=pair.parent_id[i];
    }
    return survey_point(0);
}

static bool survey_walks(const struct private_trial *t,const struct pro121_layout *l,
                         const struct pro121_watch *w) {
    if(!survey_live(t) || survey.points!=5 || l->retained || l->passes!=2 || l->maps!=4136 ||
       l->entries!=P121_MAX_TABLE || w->passes!=4 || w->changed || w->drift || w->hits ||
       w->baseline!=pair.baseline || w->entries!=l->entries)return false;
    for(unsigned i=0;i<6;i++)
        if(w->base[i]!=t->watch.base[i] || w->end[i]!=t->watch.end[i])return false;
    return true;
}

static bool survey_close(struct private_trial *t,bool post) {
    if(!post || survey.points!=5 || !survey_live(t) || !cache_holds(t,2) ||
       !census[2].complete || !cache_same(census,census+2) ||
       census[2].begin<survey.at[4])goto fail;
    for(unsigned i=0;i<6;i++)
        if(census[1].run[i].serial!=census[2].run[i].serial)goto fail;
    /* The only forward exchange is on the RAM shadow after final evidence. */
    if(!pair_forward(t,PAIR_WORDS) || !pair_restore(t))goto fail;
    for(unsigned i=0;i<6;i++)
        if(!scanout_memory_hold_end(&t->band[i].hold[1]))goto fail;
    ++t->phase;
    if(!private_return(t))goto fail;
    survey.closed=true;
    return true;
fail:
    survey.failed=true;
    return false;
}

#ifndef PRO121_PRIVATE_TEST
static bool private_survey(struct private_trial *t,const struct pro121_cpu *cpu,
                           struct backing_adapter *a,const struct pro121_backing *pro,
                           struct pro121_scan *work,const struct intel_backing_io *io) {
    uint64_t base=pro->audit.stolen_base,end=pro->audit.stolen_end;
    if(!a->fenced() || a->mapped || !p121_ring_verified || !t->pci[9] || !t->pci[10] ||
       (t->pci[8]&256) || !intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu) ||
       !survey_begin(t,base,end))return false;
    console_write("pro121-held: begin holds=6 loans=2 pages=8320 bound=0\n");
    pro121_gt_audit(a,cpu,t->pci[9],t->pci[10]);
    if(survey.points!=5 || !survey_live(t) || a->mapped || !a->fenced() ||
       !intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu))return false;
    console_printf("pro121-held: start=%u prewake=%u before=%u after=%u released=%u\n",
        survey.at[0],survey.at[1],survey.at[2],survey.at[3],survey.at[4]);
    /* A comparison-only pass pair. Never reseed or sort the original. */
    struct pro121_watch post=t->watch;
    post.passes=2;
    post.zeros[2]=post.zeros[3]=0;
    struct pro121_layout l={0};
    a->fence_entries=pro->audit.ggtt_bytes/8;
    bool ok=pro121_scan_watched(&l,work,pro,a->panel,io,&post);
    a->fence_entries=0;
    ok=ok && survey_walks(t,&l,&post) && pro121_cpu_layout(&l,&pro->audit) &&
       p121_ring_backing(post.baseline,post.entries,base,end) &&
       !a->mapped && a->fenced() && intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu);
    console_printf("pro121-held: post=%u passes=%u maps=%u retained=%u drift=%u hits=%u\n",
        (uint64_t)ok,(uint64_t)l.passes,(uint64_t)l.maps,(uint64_t)l.retained,
        (uint64_t)post.drift,(uint64_t)post.hits);
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    ok=survey_close(t,ok && private_cpu_views(t,cpu,a->common.cr3) && a->fenced() &&
                    intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu));
    if(flags&512)__asm__ volatile("sti":::"memory");
    if(census[2].begin)cache_report(2,&cpu->before);
    return ok;
}
#endif
