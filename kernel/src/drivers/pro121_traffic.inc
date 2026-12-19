/* One pass before and one after the completion census. Even an open,
 * idle, stable packet is only the starting point for a future request. */
static bool p121_packet(struct p121_wake *w,unsigned n) {
    static const struct {unsigned page,reg;} fields[]={
        {P_TLB,0x40d0},{P_MSG,0x8028},{P_MSG,0x8108},
        {P_MSG,0x8000},{P_MSG,0x8004},{P_MSG,0x8008},{P_MSG,0x800c},{P_MSG,0x8010},
        {P_MSG,0x8014},{P_MSG,0x8038},{P_MSG,0x8014},
        {P_ENGINE+1,0x12870},{P_ENGINE+1,0x12878},
        {P_ENGINE+3,0x1c870},{P_ENGINE+3,0x1c878},{P_MSG,0x8040},
        {P_RESET,0x9120},{P_THREAD,0x138064},{P_RESET,0x941c},{P_MSG,0x8030},
        {P_TLB,0x40d0},{P_MSG,0x8028},{P_MSG,0x8108}
    };
    _Static_assert(sizeof(fields)/sizeof(*fields)==P121_PACKET_WORDS,"traffic packet length");
    if(n>=2 || w->packets!=n || !intel_gt_access_check(&w->lease))return false;
    for(unsigned i=0;i<P121_PACKET_WORDS;i++) {
        unsigned page=fields[i].page,reg=fields[i].reg;
        if(p121_pa(w,page)!=0xc0000000ull+(reg&~4095u) || !p121_leaf(w,page))return false;
        uint32_t value=p121_load(page,reg);
        if(value==UINT32_MAX)return false;
        w->packet[n][i]=value;
    }
    if(!intel_gt_access_check(&w->lease))return false;
    w->packets++;
    return true;
}
static void p121_packet_report(const struct p121_wake *w) {
    console_printf("pro121-traffic: passes=%u words=23 requests=0 grants=0\n",(uint64_t)w->packets);
    for(unsigned n=0;n<w->packets;n++) {
        const uint32_t *v=w->packet[n];
        for(unsigned i=0;i<20;i+=5)
            console_printf("pro121-traffic: pass=%u first=%u data=%u,%u,%u,%u,%u\n",
                (uint64_t)n,(uint64_t)i,(uint64_t)v[i],(uint64_t)v[i+1],(uint64_t)v[i+2],
                (uint64_t)v[i+3],(uint64_t)v[i+4]);
        console_printf("pro121-traffic: pass=%u first=20 data=%u,%u,%u\n",
            (uint64_t)n,(uint64_t)v[20],(uint64_t)v[21],(uint64_t)v[22]);
    }
}
