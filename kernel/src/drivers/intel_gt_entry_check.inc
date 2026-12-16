/* Live preflight only. Never import an observation from another boot. */
static struct {
 unsigned stage,passes,verified,slot;
 uint64_t expected,actual;
 bool returned,complete;
} entry_check;

static bool entry_span(unsigned first,unsigned count,bool linear) {
 unsigned start=gt_range.count[0];
 if(!gt_range_batch(0,first,count) || gt_range.count[0]!=start+count ||
    gt_range.mapped || gt_range.maps!=gt_range.retired)return false;
 for(unsigned i=0;i<count;i++) {
  uint64_t expected=NATIVE_DUMMY+(linear?4096ull*(first+i):0);
  uint64_t actual=gt_range.words[0][start+i];
  if(actual!=expected) {
   entry_check.slot=first+i;
   entry_check.expected=expected;
   entry_check.actual=actual;
   return false;
  }
  ++entry_check.verified;
 }
 return true;
}

static bool entry_vector(void) {
 if(!bootstrap_smi_check(BOOT_SMI_TRANSLATION) || !gt_range_live(0))return false;
 /* Both passes are pre-reset. Never advance the live range phase. */
 gt_range.count[0]=0;
 unsigned first=GT_RANGE_FIRST;
#if defined(SRVROS_AIR71_EFI_WAKE) && defined(SRVROS_INTEL_GT_RING_CHECK)
 if(result.after.subsystem==0x011a106b) {
  first=AIR71_OBSERVER_PAGES-GT_RANGE_TAIL;
  if(result.air71_recipe!=AIR71_EFI_RING || backing.count!=first ||
     air_boot.scanout.pages!=AIR71_OBSERVER_PAGES || backing.pte[0]!=NATIVE_DUMMY)return false;
 }
#endif
 if(!entry_span(first,GT_RANGE_TAIL,true) ||
    !entry_span(GT_RANGE_CANDIDATE,1,true) ||
    !entry_span(GT_SECOND_SLOT-1,3,true) ||
    !entry_span(GT_COMMAND_FIRST,GT_COMMAND_PAGES,true) ||
    !entry_span(BOOT_DRIVER_SLOT,1,false) ||
    !entry_span(BOOT_GPU_COMMAND_FIRST,BOOT_RENDER_COUNT,false))return false;
 for(unsigned i=0;i<GT_SCANOUT_PAGES;i+=512) {
  unsigned remaining=GT_SCANOUT_PAGES-i;
  if(!entry_span(NATIVE_FIRST+i,remaining>512?512:remaining,false))return false;
 }
 if(gt_range.count[0]!=GT_RANGE_CAPACITY || !bootstrap_smi_check(BOOT_SMI_TRANSLATION))return false;
 ++entry_check.passes;
 return true;
}

#if defined(SRVROS_INTEL_GT_RING_CHECK) || defined(SRVROS_INTEL_GT_PRESENT)
/* The transition core independently checks all 92 source words, two live
 * blitter samples, the reader snapshot, epoch and original owner at store. */
static bool entry_store_allowed(void) {
 return entry_check.stage==1 && wake_irq_off() && !trial_mapping_fault &&
  bootstrap_smi_supported() && bootstrap_smi_count(BOOT_SMI_START)==air_boot.seed_smi;
}
#endif

static bool entry_transition_ok(const struct intel_ring_transition *r,
                                const struct intel_gt_access *g,unsigned writes) {
 return r->complete && r->returned && !r->uncertain && !r->borrow.active &&
  r->kind==(writes?IRT_KIND_ENABLED:IRT_KIND_DISABLED) &&
  r->bcs.entry_disabled==!writes && r->bcs.disabled && !r->bcs.uncertain &&
  r->store_calls==writes && r->bcs.attempts==writes && r->bcs.writes==writes &&
  r->epoch_advanced==writes && r->epoch_after==r->epoch_before+writes &&
  g->engine_epoch==r->epoch_after && r->post_bound && r->readers_bound &&
  r->post.complete && !r->post.enabled && r->post.engine_epoch==g->engine_epoch;
}

#ifdef SRVROS_INTEL_GT_PRESENT
/* No reset, slot reservation, or PCI change yet. Reuse the live GT
 * borrow and original clocks. Nothing here replaces the owner checks
 * at reset or the final compare immediately before publication. */
static bool present_admit(struct wake_adapter *a,struct intel_gt_access *g) {
 const struct intel_ring_transition *r=&ring_native.result;
 if(!entry_transition_ok(r,g,r->kind==IRT_KIND_ENABLED))return bootstrap_fail(128);
 entry_check.stage=2;
 bool ok=entry_vector() && entry_vector() && bootstrap_guard() && engine_guard(a);
 /* Discard the preflight vector before the reset owner takes its independent samples. */
 __builtin_memset(gt_range.words[0],0,sizeof(gt_range.words[0]));
 gt_range.count[0]=0;
 if(a->uncertain || gt_bootstrap_native.failed || trial_mapping_fault ||
    gt_range.mapped || gt_range.maps!=gt_range.retired || !bootstrap_parent() ||
    !wake_irq_off() || !bootstrap_smi_check(BOOT_SMI_TRANSLATION) || !bootstrap_tick())
  return bootstrap_fail(128);
 if(!ok) {
  /* A mismatching, fully unmapped vector can be reported after a clean
   * return. Never take this exit after the first ownership mutation. */
  if(gt_bootstrap_native.command_writes || gt_bootstrap_native.reset.object ||
     gt_bootstrap_native.native_writes || gt_slot_reserved || slot_widi.acquired ||
     !intel_gt_access_return(&gt_bootstrap_native.borrow) || g->borrows || g->dependents ||
     gt_bootstrap_native.borrow.active || !bootstrap_tick())return bootstrap_fail(128);
  entry_check.returned=true;
  return false;
 }
 entry_check.complete=true;
 entry_check.stage=3;
 return true;
}
#else
static void entry_check_run(struct wake_adapter *a,struct intel_gt_access *g,
                            const struct intel_completion_result *c) {
 const struct intel_ring_transition *r=&ring_native.result;
 if(entry_check.stage)return;
 entry_check.stage=1;
 unsigned writes=0;
#ifdef SRVROS_INTEL_GT_RING_CHECK
 if(c->enabled==16)writes=1;
#endif
 if(c->enabled!=(writes?16u:0u) || !c->stable || c->pending || c->flip_wait || c->tlb_pending ||
    !ring_run(a,g,c,true) || a->uncertain)return;
 if(!entry_transition_ok(r,g,writes))goto retain;
 entry_check.stage=2;
 bool ok=bootstrap_enter(a,g);
 if(ok) {
  entry_check.stage=3;
#ifdef AIR71_PANEL_CHECK
  if(result.after.subsystem==0x011a106b)ok=present_progress(10,"Checking GPU mappings");
#endif
  ok=ok && entry_vector() && entry_vector() && bootstrap_display(1) && bootstrap_guard() && engine_guard(a);
 }
 if(a->uncertain || gt_bootstrap_native.failed || gt_range.mapped ||
    gt_range.maps!=gt_range.retired || trial_mapping_fault || gt_bootstrap_native.command_writes ||
    gt_bootstrap_native.reset.object || gt_bootstrap_native.native_writes ||
    !entry_transition_ok(r,g,writes))goto retain;
 if(!gt_bootstrap_native.borrow.active)return;
 if(!bootstrap_parent() || !wake_irq_off() || !bootstrap_smi_check(BOOT_SMI_RETURN) ||
    !bootstrap_tick() || !intel_gt_access_return(&gt_bootstrap_native.borrow) ||
    gt_bootstrap_native.borrow.active || g->borrows || g->dependents ||
    !bootstrap_tick() || !bootstrap_smi_check(BOOT_SMI_END))goto retain;
 entry_check.returned=true;
 entry_check.complete=ok;
 if(ok)entry_check.stage=4;
 return;
retain:
 a->uncertain=true;
}

static void entry_check_report(void) {
 const struct intel_ring_transition *r=&ring_native.result;
 console_printf("intel-entry-check: stage=%u ring=%u reason=%u readers=%u post_reads=%u pci=%u display=%u guards=%u elapsed_us=%u maps=%u retired=%u reads=%u passes=%u verified=%u returned=%u complete=%u ring_writes=%u reset=%u ggtt=0 flip=0\n",
  (uint64_t)entry_check.stage,(uint64_t)r->kind,(uint64_t)r->reason,(uint64_t)r->reader_attempts,
  (uint64_t)r->post.reads,(uint64_t)gt_bootstrap_native.pci_samples,(uint64_t)gt_bootstrap_native.display_samples,
  (uint64_t)gt_bootstrap_native.guards,gt_bootstrap_native.last-gt_bootstrap_native.begin,
  (uint64_t)gt_range.maps,(uint64_t)gt_range.retired,(uint64_t)gt_range.reads,
  (uint64_t)entry_check.passes,(uint64_t)entry_check.verified,(uint64_t)entry_check.returned,
  (uint64_t)entry_check.complete,(uint64_t)r->bcs.writes,(uint64_t)!!gt_bootstrap_native.reset.object);
#ifdef SRVROS_INTEL_GT_RING_CHECK
 console_printf("intel-ring-check: attempts=%u writes=%u epochs=%u,%u start=%x ctl=%x after_start=%x after_ctl=%x returned=%u complete=%u\n",
  (uint64_t)r->store_calls,(uint64_t)r->bcs.writes,(uint64_t)r->epoch_before,(uint64_t)r->epoch_after,
  (uint64_t)r->source_words[1][4][2],(uint64_t)r->source_words[1][4][3],
  (uint64_t)r->post.words[1][4][2],(uint64_t)r->post.words[1][4][3],
  (uint64_t)r->returned,(uint64_t)r->complete);
 if(r->post.complete)completion_report_named(&r->post,"intel-ring-census");
#endif
 if(entry_check.slot)
  console_printf("intel-entry-mismatch: slot=%u expected=%x actual=%x\n",
    (uint64_t)entry_check.slot,entry_check.expected,entry_check.actual);
}
#endif
