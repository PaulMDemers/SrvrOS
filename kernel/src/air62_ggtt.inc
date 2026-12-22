/* Analyze only the private copy after both full passes and safe retirement.
 * Never export arbitrary host PFNs. Equality tests use full raw words.
 * Haswell bit 11 is cache control, not a physical address bit. */
static void ggtt_region(const uint32_t *words,const struct backing *b,unsigned start,unsigned end) {
    unsigned zero=0,invalid=0,front=0,stolen=0,external=0;
    unsigned same=0,tail=0,slot=0,page0=0,linear=0,repeated=0;
    unsigned run=0,longest=0;
    uint64_t first=b->first&0xfffff000u;
    for(unsigned i=start;i<end;i++) {
        uint32_t w=words[i];
        if(!w) {
            zero++;
            if(++run>longest)longest=run;
            continue;
        }
        run=0;
        same+=w==words[start];
        tail+=w==words[TABLE_WORDS-1];
        slot+=w==words[SLOT];
        page0+=w==words[0];
        if(i>start && w==words[i-1])repeated++;
        if(!(w&1)){invalid++;continue;}
        if(i>start && (uint64_t)words[i-1]+4096==w)linear++;
        uint64_t pa=(w&0xfffff000ull)|((w&0x7f0ull)<<28);
        if(pa>=first && pa<first+TILE_PAGES*4096ull)front++;
        else if(pa>=b->base && pa<b->end)stolen++;
        else external++;
    }
    put("region");field("start",start);field("end",end);
    field("zero",zero);field("invalid",invalid);field("front",front);
    field("stolen",stolen);field("external",external);
    field("same",same);field("tail",tail);field("slot",slot);field("page0",page0);
    field("linear",linear);field("repeated",repeated);field("longest",longest);
    field("flags",words[start]&0x80f);put("\n");
}

static void ggtt_summary(const uint32_t *words,const struct backing *b) {
    if(!words || b->passes!=2){put("ggtt incomplete\n");return;}
    static const unsigned bounds[]={0,65536,SLOT,SLOT+STEP,SLOT+2*STEP,262144,TABLE_WORDS};
    for(unsigned i=1;i<N(bounds);i++)ggtt_region(words,b,bounds[i-1],bounds[i]);

    /* Independent cross-check of every 8 MiB window, including partially
     * occupied ones. A nonzero invalid entry still excludes a window. */
    uint64_t mask[4]={0};
    for(unsigned i=0;i<TABLE_WORDS;i++)
        if(words[i])mask[i/STEP/64]|=1ull<<((i/STEP)%64);
    put("occupied");field("a",mask[0]);field("b",mask[1]);
    field("c",mask[2]);field("d",mask[3]);put("\n");

    /* Every maximal zero run large enough for one padded image, including
     * runs crossing region boundaries. Two 5-digit hexadecimal page indices
     * per half-open interval. At most 386 records for a 524288-word table. */
    put("zero-runs ");
    unsigned begin=0;
    for(unsigned i=0;i<=TABLE_WORDS;i++) {
        if(i<TABLE_WORDS && !words[i])continue;
        if(i-begin>=TILE_PAGES) {
            char pair[11]={0};
            for(unsigned j=0;j<5;j++) {
                pair[4-j]="0123456789abcdef"[(begin>>(4*j))&15];
                pair[9-j]="0123456789abcdef"[(i>>(4*j))&15];
            }
            put(pair);
        }
        begin=i+1;
    }
    put("\n");
}
