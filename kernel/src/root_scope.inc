/* Included by scheduler.c and the simulated driver bindings. The current
 * thread owns the chain. Only the top stack object can change or close it. */
bool root_scope_begin(struct root_scope *scope) {
    uint64_t flags=scope_irq_save();
    uint64_t caller=vmm_current_address_space(),kernel=vmm_kernel_address_space();
    uint64_t generation=0;
    struct scope_owner *owner=scope_binding(caller,kernel,&generation);
    bool ok=false;
    if (!scope || scope->caller || !caller || !kernel || !owner ||
        owner->pins==UINT64_MAX) goto out;
    if (caller!=kernel) {
        if (!vmm_root_pin(caller,generation)) goto out;
        if (!vmm_switch_pinned(kernel,0)) {
            if (!vmm_root_unpin(caller,generation)) __builtin_trap();
            goto out;
        }
        owner->pins++;
    }
    *scope=(struct root_scope){owner->top,caller,generation,kernel,true};
    owner->top=scope;
    ok=true;
out:
    scope_irq_restore(flags);
    return ok;
}

bool root_scope_move(struct root_scope *scope,bool kernel,bool finish) {
    uint64_t flags=scope_irq_save(),generation=0;
    bool ok=false;
    if (!scope || !scope->caller || (kernel && finish) ||
        scope->kernel!=vmm_kernel_address_space()) goto out;
    struct scope_owner *owner=scope_binding(scope->caller,scope->kernel,&generation);
    if (!owner || owner->top!=scope || generation!=scope->generation ||
        (scope->caller!=scope->kernel && !owner->pins)) goto out;
    uint64_t current=vmm_current_address_space();
    if (current!=(scope->in_kernel ? scope->kernel : scope->caller)) goto out;
    uint64_t dest=kernel ? scope->kernel : scope->caller;
    if (current!=dest && !vmm_switch_pinned(dest,kernel ? 0 : generation)) goto out;
    scope->in_kernel=kernel;
    if (finish) {
        if (scope->caller!=scope->kernel) {
            if (!vmm_root_unpin(scope->caller,generation)) __builtin_trap();
            owner->pins--;
        }
        owner->top=scope->parent;
        *scope=(struct root_scope){0};
    }
    ok=true;
out:
    scope_irq_restore(flags);
    return ok;
}

/* A cooperative backend owns only the kernel side. A callback may leave
 * its bound caller active, never an arbitrary third address space. */
bool root_scope_return_kernel(uint64_t expected) {
    uint64_t flags=scope_irq_save(),generation=0;
    uint64_t current=vmm_current_address_space();
    bool ok=expected && expected==vmm_kernel_address_space() &&
        scope_binding(current,expected,&generation) &&
        (current==expected || vmm_switch_pinned(expected,0));
    scope_irq_restore(flags);
    return ok;
}
