/* Only the Pro host alias walker uses this alternate predicate. The
 * ordinary diagnostic_sole_root must still refuse registered peers. */
static bool inspection_inventory_root(uint64_t,struct vmm_range_observation *,unsigned,uint64_t);
#define diagnostic_sole_root inspection_inventory_root
#include "../kernel/src/memory/vmm_alias_inventory.inc"
#undef diagnostic_sole_root
