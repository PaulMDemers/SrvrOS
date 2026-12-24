    assert(SEL_TOTAL==2234 && sel.done==SEL_TOTAL && !sel.failed && !path_active);
    assert(!sel.pending.full[0] && !sel.pending.full[1]);
    for(unsigned i=0;i<636;i++) {
        const struct sel_step *a=sel.step+i,*b=a+636;
        assert(!a->precise && b->precise && a->flushed>=b->flushed &&
               a->tiles==b->tiles && a->rows==b->rows);
    }
    unsigned first[40][2]={0};
    static const unsigned units[]={120,128,136,144,148,152,156,158,159,160};
    for(unsigned round=0;round<6;round++) {
        bool seen[40]={0};
        for(unsigned j=0;j<40;j++) {
            unsigned base=1272+4*(40*round+j),id=(sel_index(base)-636)/2;
            assert(id<40 && !seen[id]);
            seen[id]=true;
            bool hybrid=(id+round)%2;
            ++first[id][hybrid];
            for(unsigned k=0;k<4;k++) {
                const struct sel_step *r=sel.step+base+k;
                assert(r->precise==(k<2?hybrid:!hybrid));
                assert(r->whole==(r->precise && (id==36 || id==37)));
                assert(r->tiles==sel.step[base].tiles && r->rows==sel.step[base].rows);
                assert(r->flushed==(r->precise?units[id/4]*1600:64*r->tiles));
            }
        }
    }
    for(unsigned i=0;i<40;i++)assert(first[i][0]==3 && first[i][1]==3);
    for(unsigned i=2232;i<2234;i++)assert(!sel.step[i].precise && sel.step[i].flushed==256000);
    for(unsigned j=0;j<SEL_WORDS;j++)assert(!sel.version[j]);
