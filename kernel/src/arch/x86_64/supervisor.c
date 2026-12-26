#include "supervisor.h"
#include <limine.h>
#include <stddef.h>

struct __attribute__((packed)) desc { uint16_t limit; uint64_t base; };
struct __attribute__((packed)) gate { uint16_t low,cs; uint8_t ist,attr; uint16_t mid; uint32_t high,zero; };
struct __attribute__((packed)) tss {
    uint32_t zero;
    uint64_t rsp[3],reserved,ist[7],reserved2;
    uint16_t reserved3,iomap;
};

static struct boot_slot {
    uint64_t stack_top,cr3;
    struct desc gdtr,idtr;
    _Alignas(16) uint64_t gdt[5];
    struct tss tss;
    _Alignas(16) struct gate idt[256];
    _Alignas(64) unsigned char stack[32768],emergency[4096];
    void (*entry)(void *);
    void *ctx;
    unsigned apic_id;
    unsigned ready;
} slot;
_Static_assert(offsetof(struct limine_mp_info,extra_argument)==24 &&
               offsetof(struct boot_slot,gdtr)==16 && offsetof(struct boot_slot,idtr)==26 &&
               sizeof(struct tss)==104 && sizeof(struct gate)==16,"AP entry ABI");

extern void supervisor_entry(struct limine_mp_info *);
extern void supervisor_trap(void);
unsigned supervisor_failure;

const unsigned *supervisor_fault_latch(void) { return &supervisor_failure; }

bool supervisor_faulted(void) {
    return __atomic_load_n(&supervisor_failure,__ATOMIC_ACQUIRE)!=0;
}

static unsigned local_id(void) {
    unsigned a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    return b>>24;
}

void supervisor_run(struct boot_slot *s) {
    if (s==&slot && __atomic_load_n(&s->ready,__ATOMIC_ACQUIRE) && local_id()==s->apic_id)
        s->entry(s->ctx);
    /* Returning from the permanent AP role is also a failure. */
    supervisor_trap();
}

bool supervisor_launch(struct limine_mp_response *r,unsigned id,void (*entry)(void *),void *ctx) {
    if (!r || !entry || !ctx || !r->cpus || r->revision || r->flags || r->cpu_count<2 ||
        r->cpu_count>64 || id>=64 || r->bsp_lapic_id>=64 || id==r->bsp_lapic_id ||
        r->bsp_lapic_id!=local_id() || slot.ready) return false;
    struct limine_mp_info *ap=NULL;
    uint64_t mask=0;
    for (unsigned i=0;i<r->cpu_count;i++) {
        struct limine_mp_info *p=r->cpus[i];
        if (!p || p->lapic_id>=64 || (mask&(1ull<<p->lapic_id)) || p->goto_address) return false;
        mask|=1ull<<p->lapic_id;
        if (p->lapic_id==id) ap=p;
    }
    if (!ap || !(mask&(1ull<<r->bsp_lapic_id))) return false;
    slot.stack_top=(uint64_t)(slot.stack+sizeof(slot.stack));
    __asm__ volatile("mov %%cr3,%0":"=r"(slot.cr3));
    slot.gdt[1]=0x00af9a000000ffffull;
    slot.gdt[2]=0x00cf92000000ffffull;
    uint64_t t=(uint64_t)&slot.tss;
    slot.gdt[3]=(sizeof(slot.tss)-1)|((t&0xffffff)<<16)|(0x89ull<<40)|((t&0xff000000)<<32);
    slot.gdt[4]=t>>32;
    slot.tss.rsp[0]=slot.stack_top;
    slot.tss.ist[0]=(uint64_t)(slot.emergency+sizeof(slot.emergency));
    slot.tss.iomap=sizeof(slot.tss);
    slot.gdtr=(struct desc){sizeof(slot.gdt)-1,(uint64_t)slot.gdt};
    uint64_t h=(uint64_t)supervisor_trap;
    for (unsigned i=0;i<256;i++) slot.idt[i]=(struct gate){h,8,1,0x8e,h>>16,h>>32,0};
    slot.idtr=(struct desc){sizeof(slot.idt)-1,(uint64_t)slot.idt};
    slot.entry=entry;
    slot.ctx=ctx;
    slot.apic_id=id;
    ap->extra_argument=(uint64_t)&slot;
    __atomic_store_n(&slot.ready,1,__ATOMIC_RELEASE);
    __atomic_store_n(&ap->goto_address,supervisor_entry,__ATOMIC_RELEASE);
    return true;
}
