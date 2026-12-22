#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Stack-local, zero-initialized and never copied. Begin enters the kernel.
 * Checkpoints can visit the caller repeatedly without dropping the pin. */
struct root_scope {
    struct root_scope *parent;
    uint64_t caller, generation, kernel;
    bool in_kernel;
};
bool root_scope_begin(struct root_scope *scope);
bool root_scope_move(struct root_scope *scope, bool kernel, bool finish);
bool root_scope_return_kernel(uint64_t expected);

/* After admission a failed return must not continue into user memory or
 * issue MMIO in the wrong CR3. Keep the pin and stop at the boundary. */
static inline void root_scope_caller(struct root_scope *scope) {
    if (!root_scope_move(scope,false,false)) __builtin_trap();
}
static inline void root_scope_kernel(struct root_scope *scope) {
    if (!root_scope_move(scope,true,false)) __builtin_trap();
}
static inline void root_scope_end(struct root_scope *scope) {
    if (!root_scope_move(scope,false,true)) __builtin_trap();
}
