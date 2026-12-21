/* Host-only contract for one private read slot. The enclosing post-exit
 * fixture supplies held(), including exclusion and earlier-work completion.
 * No physical mapping API, native page tables or executable callbacks. */
enum { TABLE_OFFSET=0x800000, BLOCKS=2048, BLOCK_BYTES=4096, WORDS=1024,
       SLOT=0x400000, ROOT=0x1000 };
#define TABLE_BASE UINT64_C(0xc0800000)
#define READ_FLAGS ((UINT64_C(1)<<63)|0x11) /* present, supervisor, RO, NX, PCD */
enum inspect_fault { CLEAN, WRONG_ROOT, INTERRUPTS, WRITE_ENABLED, USER_ENABLED,
    EXEC_ENABLED, CACHE_CHANGE, WRONG_PAGE, SECOND_ALIAS, WRONG_OWNER, REACQUIRE,
    UNMAP_FAILED, INVALIDATION_FAILED, LOST_AFTER_INVALIDATION, CHANGED_ENTRY };
struct ticket {
    uint64_t owner, generation, root, serial;
    unsigned block;
};
static struct {
    uint64_t owner, root, serial, leaf, cached;
    unsigned completed, aliases, inject_at;
    enum inspect_fault fault;
    bool masked, busy, quarantined;
} slot;

static void reset_slot(void) {
    memset(&slot,0,sizeof(slot));
    slot.root=ROOT;
    slot.owner=gate;
    slot.masked=true;
}

/* Hypothetical MMIO exclusion independent of PMM tags. Reject even a
 * partial overlap from a large mapping, or a change to the slot VA.
 * The parent already ruled out preexisting aliases before activation. */
static bool overlaps(uint64_t a,uint64_t size,uint64_t b,uint64_t length) {
    return a<=b ? b-a<size : a-b<length;
}
static bool public_map(uint64_t va,uint64_t pa,uint64_t bytes) {
    return bytes && bytes-1<=UINT64_MAX-va && bytes-1<=UINT64_MAX-pa &&
        !overlaps(va,bytes,SLOT,BLOCK_BYTES) &&
        !overlaps(pa,bytes,TABLE_BASE,BLOCKS*BLOCK_BYTES);
}
static bool context_held(void) {
    return held() && gate && slot.owner==gate &&
        slot.root==ROOT && slot.masked && !slot.quarantined;
}
static bool owned(void) {
    return trial.phase==READING && context_held();
}
static bool vacant(void) {
    return !slot.busy && !slot.leaf && !slot.cached && !slot.aliases;
}
static bool valid_ticket(const struct ticket *t) {
    if (!owned() || !slot.busy || slot.aliases!=1 || t->owner!=slot.owner ||
        t->root!=slot.root || t->generation!=provider.generation || t->serial!=slot.serial ||
        t->block!=slot.completed%BLOCKS) return false;
    uint64_t expected=(TABLE_BASE+t->block*BLOCK_BYTES)|READ_FLAGS;
    return slot.leaf==expected && slot.cached==expected;
}
static bool begin_read(unsigned off,unsigned count,struct ticket *t) {
    if (!owned() || !vacant() || slot.serial==UINT64_MAX || slot.completed>=2*BLOCKS ||
        count!=WORDS || off!=TABLE_OFFSET+(slot.completed%BLOCKS)*BLOCK_BYTES) return false;
    slot.busy=true;
    *t=(struct ticket){gate,provider.generation,slot.root,++slot.serial,slot.completed%BLOCKS};
    slot.leaf=(TABLE_BASE+t->block*BLOCK_BYTES)|READ_FLAGS;
    slot.cached=slot.leaf;
    slot.aliases=1;
    return true;
}
static bool quarantine(void) {
    slot.quarantined=true;
    trial.phase=LOST;
    return false;
}
static bool inspect(unsigned off,unsigned count,uint32_t *out) {
    struct ticket t;
    if (!out || !begin_read(off,count,&t)) return quarantine();
    enum inspect_fault f=slot.inject_at==slot.completed ? slot.fault : CLEAN;
    struct ticket competing;
    if (begin_read(off,count,&competing) || public_map(0,TABLE_BASE+t.block*BLOCK_BYTES,BLOCK_BYTES) ||
        public_map(SLOT,0,BLOCK_BYTES) || !valid_ticket(&t)) return quarantine();
    /* Only local scratch can see an uncommitted read. */
    uint32_t scratch[WORDS];
    if (!model_words(off,count,scratch)) return quarantine();
    switch (f) {
    case WRONG_ROOT:slot.root+=4096;break;
    case INTERRUPTS:slot.masked=false;break;
    case WRITE_ENABLED:slot.leaf|=2;break;
    case USER_ENABLED:slot.leaf|=4;break;
    case EXEC_ENABLED:slot.leaf&=~(UINT64_C(1)<<63);break;
    case CACHE_CHANGE:slot.leaf^=8;break;
    case WRONG_PAGE:slot.leaf^=4096;break;
    case SECOND_ALIAS:++slot.aliases;break;
    case WRONG_OWNER:++slot.owner;break;
    case REACQUIRE:++provider.generation;break;
    case CHANGED_ENTRY:scratch[WORDS-2]^=2;break;
    default:break;
    }
    if (!valid_ticket(&t) || f==UNMAP_FAILED) return quarantine();
    slot.leaf=0;
    slot.aliases=0;
    if (f!=INVALIDATION_FAILED) slot.cached=0;
    if (f==LOST_AFTER_INVALIDATION) ++provider.generation;
    if (!owned() || slot.cached || slot.leaf || slot.aliases) return quarantine();
    slot.busy=false;
    ++slot.completed;
    memcpy(out,scratch,sizeof(scratch));
    return true;
}
#undef TABLE_BASE
#undef READ_FLAGS
