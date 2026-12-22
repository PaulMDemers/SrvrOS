/* Run the production scope transitions against each fixture's CR3 double. */
#include "../kernel/src/root_scope.h"
#include <srvros/vmm.h>
struct scope_owner {struct root_scope *top;uint64_t pins;};
static struct scope_owner test_scopes;
static bool scope_refuse_pin,scope_refuse_switch;
static uint64_t scope_refs;
static uint64_t scope_irq_save(void) {return 0;}
static void scope_irq_restore(uint64_t flags) {(void)flags;}
static struct scope_owner *scope_binding(uint64_t root,uint64_t kernel,uint64_t *gen) {
    *gen=root==kernel?0:37;
    return &test_scopes;
}
static bool mock_scope_pin(uint64_t root,uint64_t gen) {
    if (!root || gen!=37 || scope_refuse_pin) return false;
    scope_refs++;
    return true;
}
static bool mock_scope_unpin(uint64_t root,uint64_t gen) {
    if (!root || gen!=37 || !scope_refs) return false;
    scope_refs--;
    return true;
}
static bool mock_scope_switch(uint64_t root,uint64_t gen) {
    if (scope_refuse_switch || (root==vmm_kernel_address_space()?gen!=0:(!scope_refs || gen!=37))) return false;
    vmm_switch_address_space(root);
    return vmm_current_address_space()==root;
}
#define vmm_root_pin mock_scope_pin
#define vmm_root_unpin mock_scope_unpin
#define vmm_switch_pinned mock_scope_switch
#include "../kernel/src/root_scope.inc"
#undef vmm_root_pin
#undef vmm_root_unpin
#undef vmm_switch_pinned
