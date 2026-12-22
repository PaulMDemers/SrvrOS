/* Public RAM-only checks. At every step, reject a changed request and
 * reject the original request if retried on that same state. */
static void query_tests(void) {
    struct query_dma d={0};
    for(unsigned i=0;i<QUERY_OPS;i++) {
        struct query_op op=query_expected(i);
        assert(!query_complete(&d));
        assert(op.off>=0x200 && op.off<0x380 && !(op.off&3));
        if(op.write) {
            assert((op.off&63)==0 || (op.off&63)==8 || op.off==0x228);
            if(!(op.off&63))assert(!(op.value&1));
            else assert(op.value==UINT32_MAX || op.value==0xff0);
        }
        for(unsigned j=0;j<(op.write?41u:9u);j++) {
            struct query_dma bad=d;
            unsigned command=0x402,core=CC+4096,wrapper=WRAP+4096,step=2,width=4;
            struct query_op changed=op;
            switch(j) {
            case 0:command|=4;break;
            case 1:command=2;break;
            case 2:core=CC;break;
            case 3:wrapper=WRAP;break;
            case 4:step=3;break;
            case 5:changed.off^=4;break;
            case 6:changed.off=0x304;break;
            case 7:width=2;break;
            case 8:changed.write=!op.write;break;
            default:changed.value^=1u<<(j-9);break;
            }
            assert(!query_probe(&bad,command,core,wrapper,step,changed.off,width,
                                changed.write,&changed.value));
            assert(bad.stopped && bad.reads==d.reads && bad.writes==d.writes);
            assert(!query_probe(&bad,0x402,CC+4096,WRAP+4096,2,op.off,4,op.write,&op.value));
        }
        uint32_t v=op.write?op.value:~op.value;
        assert(query_probe(&d,0x402,CC+4096,WRAP+4096,2,op.off,4,op.write,&v));
        assert(v==op.value);
    }
    assert(query_complete(&d));
    uint32_t value=UINT32_MAX;
    assert(!query_probe(&d,0x402,CC+4096,WRAP+4096,2,0x228,4,true,&value));
    assert(!query_complete(&d));
    puts("PASS 59 isolated D11 probes, command, window, phase, width, value and retry denials");
}
