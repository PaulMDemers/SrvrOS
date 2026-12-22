/* Private host replay only. The inputs are independent replies, never
 * values from a device. Only the descriptor fixture may return synthetic addresses. */
enum { VECTOR_BYTES=8192, VECTOR_SPACE=VECTOR_BYTES+16 };
struct base_probe {
    struct { unsigned off,value; bool write; } op[20];
    unsigned count,index,writes,reads,cut,rx_mask,tx_mask,alignment;
    unsigned vectors,acquired,freed,client_frees,denied;
    void *vector[2];
};
static struct base_probe *probe_script;

static void probe_op(struct base_probe *t,unsigned off,bool write,unsigned value) {
    unsigned i=t->count++;
    assert(i<sizeof t->op/sizeof *t->op);
    t->op[i].off=off;t->op[i].write=write;t->op[i].value=value;
}
static unsigned probe_mask(struct base_probe *t,unsigned base,unsigned reply,unsigned pointer) {
    probe_op(t,base+8,true,UINT32_MAX);
    probe_op(t,base+8,false,reply);
    if(!(reply&0xfff))return 0x1fff;
    probe_op(t,base+4,false,pointer);
    return pointer|15;
}
static void probe_plan(struct base_probe *t,unsigned rx,unsigned tx,unsigned pointer,unsigned align) {
    t->rx_mask=probe_mask(t,0x220,rx,pointer);
    for(unsigned i=0;i<3;i++)probe_op(t,0x220,false,0);
    t->tx_mask=probe_mask(t,0x200,tx,~pointer);
    for(unsigned i=0;i<5;i++)probe_op(t,0x200,false,0);
    probe_op(t,0x200,true,0x30000);
    probe_op(t,0x200,false,0);
    probe_op(t,0x200,false,0);
    probe_op(t,0x200,true,0);
    probe_op(t,0x208,true,0xff0);
    probe_op(t,0x208,false,align);
    t->alignment=align?4:13;
}
static bool probe_register(uintptr_t p,unsigned n,bool write) {
    struct base_probe *t=probe_script;
    unsigned i=t->index;
    assert(i<t->count && n==4 && write==t->op[i].write);
    assert(p==(uintptr_t)regs+t->op[i].off && !bus->master && !result->active);
    if(write)assert(offered==t->op[i].value);
    if(i==t->cut) {
        reset_test->stopped=true;
        timeout(BAD_REG,t->op[i].off);
    }
    t->index++;
    if(write)t->writes++;
    else {
        memcpy(regs+t->op[i].off,&t->op[i].value,4);
        t->reads++;
    }
    return true;
}
static void *probe_vector(void *os,unsigned n) {
    struct base_probe *t=probe_script;
    assert(t && t->index==t->count && t->vectors<2 && n==VECTOR_BYTES);
    /* Pinned amd64 dma_attach stores RX and both TX masks in the
     * 304-byte client. Compare before the allocation can unwind it. */
    unsigned masks[3];
    memcpy(masks,(uint8_t *)wrapper->block+0x11c,sizeof masks);
    assert(masks[0]==t->tx_mask && masks[1]==t->tx_mask && masks[2]==t->rx_mask);
    t->vectors++;
    void *ptr=checked_malloc(os,n);
    if(ptr)t->vector[t->acquired++]=ptr;
    return ptr;
}
void *osl_dma_alloc_consistent(void *os,unsigned n,uint16_t bits,unsigned *total,unsigned long *pa) {
    struct base_probe *t=probe_script;
    assert(t && t->index==t->count && t->acquired==2 && !t->denied);
    if(desc)return descriptor_alloc(os,n,bits,total,pa);
    assert(n==16384 && bits==t->alignment && !bus->master);
    t->denied++;
    return NULL;
}
