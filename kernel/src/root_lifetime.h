#pragma once
#include <srvros/vmm.h>

/* Publish both outputs under the same IRQ exclusion as registration.
 * Process-owned roots require generation-checked retirement. */
bool vmm_create_process_space(uint64_t *root,uint64_t *generation);

/* CPU0, IF clear. The pair (physical root, registration generation)
 * identifies one lifetime. Kernel CR3 is permanent with generation zero.
 * Existing pins may resume during drain. New pins cannot be acquired. */
uint64_t vmm_root_generation(uint64_t root);
bool vmm_root_pin(uint64_t root, uint64_t generation);
bool vmm_root_pinned(uint64_t root, uint64_t generation);
bool vmm_root_unpin(uint64_t root, uint64_t generation);
bool vmm_switch_pinned(uint64_t root, uint64_t generation);
enum vmm_retirement vmm_root_drain(uint64_t root, uint64_t generation);
enum vmm_retirement vmm_finish_drain(uint64_t root, uint64_t generation);
