/* Haswell/Broadwell share the two wake preflight offsets. No forcewake
 * transaction, engine register or firmware pointer traversal here. */
#include <srvros/intel_gt_preflight.h>
static bool hsw_gt_guard(void *ctx) {
 (void)ctx;
 return hsw_firmware && !hsw_window_live && !hsw_window_poison && !hsw_gt_reg &&
        !hsw_slot_page && !hsw_slot_words && hsw_config_valid();
}
static bool hsw_gt_endpoint(void *ctx,struct intel_gt_endpoint *out) {
 if(!hsw_gt_guard(ctx))return false;
 *out=(struct intel_gt_endpoint){gpu_base,pci_read_config32(gpu,0xfc),pci_read_config32(gpu,0xe8)};
 return true;
}
static bool hsw_gt_map(void *ctx,uint32_t page) {
 if(!hsw_gt_guard(ctx))return false;
 if(page==(INTEL_GT_REQUEST&~4095u))hsw_gt_reg=INTEL_GT_REQUEST;
 else if(page==(INTEL_GT_ACK&~4095u))hsw_gt_reg=INTEL_GT_ACK;
 else return false;
 if(hsw_map(ctx,page))return true;
 hsw_gt_reg=0;
 return false;
}
static bool hsw_gt_unmap(void *ctx) {
 if(!hsw_gt_reg || !hsw_unmap(ctx))return false;
 hsw_gt_reg=0;
 return true;
}
static bool hsw_gt_observe(unsigned phase,struct intel_gt_preflight_result *r) {
 const struct intel_gt_preflight_io io={NULL,hsw_gt_guard,hsw_gt_endpoint,hsw_gt_map,hsw_read,hsw_gt_unmap,hsw_now};
 if(!intel_gt_preflight_air61(r,&io) || !hsw_gt_guard(NULL)) {
  console_printf("hsw-gt: REFUSED phase=%u status=%u maps=%u retained=%u writes=0 ownership=0\n",
   (uint64_t)phase,(uint64_t)r->status,(uint64_t)r->maps,(uint64_t)(hsw_window_live || hsw_window_poison));
  return false;
 }
 console_printf("hsw-gt: v=1 phase=%u request=%u ack=%u asls=%u swsci=%u maps=%u retained=0 writes=0 ownership=0\n",
  (uint64_t)phase,(uint64_t)r->sample[0].requests,(uint64_t)r->sample[0].ack,
  (uint64_t)r->endpoint.asls,(uint64_t)r->endpoint.swsci,(uint64_t)r->maps);
 return true;
}
#include "haswell_opregion.inc"
#ifdef SRVROS_AIR61_WAKE_ONCE
#include "haswell_wake.inc"
#endif
static bool hsw_gt_trial(const uint64_t runs[2],bool opregion) {
 struct intel_gt_preflight_result a,b;
 if(!hsw_gt_observe(0,&a) || !hsw_copy_trial(runs,true) || !hsw_gt_observe(1,&b))return false;
#ifdef SRVROS_AIR61_WAKE_ONCE
 if(!opregion || a.sample[0].requests || a.sample[0].ack || b.sample[0].requests || b.sample[0].ack)return false;
#endif
 return a.endpoint.asls==b.endpoint.asls && a.endpoint.swsci==b.endpoint.swsci &&
        a.sample[0].requests==b.sample[0].requests && a.sample[0].ack==b.sample[0].ack &&
        (!opregion || hsw_opregion(&b.endpoint));
}
