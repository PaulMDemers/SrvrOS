#ifndef SRVROS_INTEL_BDW_VM_H
#define SRVROS_INTEL_BDW_VM_H
#include <srvros/intel_bdw_render.h>
#include <srvros/scanout_space.h>

/* A private legacy32 address space. The bootstrap owner never submits or
 * shares its root. Live GGTT entries and already submitted VMs are outside
 * this API. All calls are serialized by the boot owner on CPU0. */
enum { BDW_VM_BASE=0x20000000, BDW_VM_RESULT=BDW_VM_BASE+8192,
       BDW_VM_FRAME=BDW_VM_BASE+65536, BDW_VM_FRAME_PAGES=1484,
       BDW_VM_LEAF0=26, BDW_VM_LEAF1=2, BDW_VM_LEAF2=3, BDW_VM_PD0=27 };
enum bdw_vm_state { BDW_VM_NEW, BDW_VM_BUSY, BDW_VM_READY, BDW_VM_BOUND,
                    BDW_VM_FAULT, BDW_VM_CLOSED };
struct bdw_vm;
struct bdw_vm_pin {
    const struct bdw_vm *vm;
    uint64_t serial;
    unsigned slot;
};
struct bdw_vm {
    const struct bdw_vm *self;
    struct scanout_space space;
    struct scanout_space_pool pool;
    struct scanout_space_token mapping;
    const struct bdw_vm_pin *pins[4];
    const struct bdw_render_config *source;
    struct bdw_render_config config;
    uint64_t descriptor, frame, owner;
    void *base, *ctx;
    bool (*held)(void *);
    bool (*flush)(void *,uint32_t);
    enum bdw_vm_state state;
    unsigned stores, binds, returns;
};

/* The caller pins the full 1484-page frame followed by the 32 context
 * pages, with no other DMA or CPU writer, for the lifetime of this VM.
 * The context descriptor must remain unpublished, including during faults. */
bool intel_bdw_vm_open(struct bdw_vm *,const struct bdw_render_config *,uint64_t descriptor,
                       void *context_pages,uint64_t frame,void *ctx,
                       bool (*held)(void *),bool (*flush)(void *,uint32_t));
bool intel_bdw_vm_bind(struct bdw_vm *,unsigned pages,uint64_t *serial);
bool intel_bdw_vm_pin(struct bdw_vm *,uint64_t serial,struct bdw_vm_pin *);
bool intel_bdw_vm_translate(struct bdw_vm *,const struct bdw_vm_pin *,uint32_t va,uint64_t *physical);
bool intel_bdw_vm_unpin(struct bdw_vm *,struct bdw_vm_pin *);
bool intel_bdw_vm_unbind(struct bdw_vm *,uint64_t serial);
bool intel_bdw_vm_close(struct bdw_vm *);
#endif
