#ifndef PRO121_CLASSES_H
#define PRO121_CLASSES_H
/* Preserve aperture positions before private_classify groups the saved
 * words in place. Only a uniform, present interior in the stolen range
 * identifies a candidate. No target dereference or physical address log. */
enum { P121_SHARED_RANGES=32 };
struct private_shared {
    struct { unsigned first,end; } ranges[P121_SHARED_RANGES];
    unsigned runs,total,guard,guard_present;
    bool valid;
};
static struct private_shared private_locate(const uint64_t *words,uint64_t base,uint64_t end) {
    struct private_shared s={0};
    const uint64_t mask=0x0000007ffffff000ull;
    uint64_t ref=words[P121_APERTURE],pa=ref&mask;
    if(!(ref&1) || ref>>39 || pa<base || pa>=end)return s;
    for(unsigned i=P121_APERTURE+1;i<P121_MAX_TABLE-1;i++)
        if(words[i]!=ref)return s;
    for(unsigned i=0;i<P121_APERTURE;i++) {
        uint64_t v=words[i];
        if(!(v&1) || (v&mask)!=pa)continue;
        if(v!=ref)return s;
        if(!s.runs || s.ranges[s.runs-1].end!=i) {
            if(s.runs==P121_SHARED_RANGES)return s;
            s.ranges[s.runs++].first=i;
        }
        s.ranges[s.runs-1].end=i+1;
        s.total++;
    }
    uint64_t guard=words[P121_MAX_TABLE-1];
    s.guard_present=guard&1;
    s.guard=guard==ref;
    if(s.guard_present && (guard&mask)==pa && !s.guard)return s;
    s.valid=true;
    return s;
}

/* Only operate on the saved words, after all MMIO views have retired.
 * Keep aperture and guard references in the grouping, but count only the
 * interior off-aperture slots in the five mutually exclusive classes. */
struct private_classes {
    unsigned zero,invalid,unknown,single,uniform,mixed;
    unsigned groups,largest,cross,stolen,longest,flags;
};
static struct private_classes private_classify(uint64_t *words,unsigned count,
                                              uint64_t base,uint64_t end) {
    const uint64_t mask=0x0000007ffffff000ull,outside=1ull<<63;
    struct private_classes c={0};
    unsigned used=0,run=0;
    uint64_t last=0;
    for(unsigned i=0;i<count;i++) {
        uint64_t v=words[i],pa=v&mask;
        bool interior=i>=P121_APERTURE && i+1<count;
        if(interior) {
            if(!v)c.zero++;
            else if(!(v&1))c.invalid++;
            else if(v>>39)c.unknown++;
            else {
                if(pa>=base && pa<end)c.stolen++;
                run=v==last?run+1:1;
                if(run>c.longest)c.longest=run;
                last=v;
            }
            if(!(v&1) || v>>39)run=0;
        }
        if((v&1) && !(v>>39))words[used++]=v|(interior?0:outside);
        else if(v>>39 && (v&1) && !interior)c.unknown++;
    }
    /* In-place binary radix grouping by physical page only. The high
     * software tag and low flag bits never participate in the key. */
    for(uint64_t bit=1ull<<38;bit>=4096;bit>>=1) {
        uint64_t prefix=mask&~(2*bit-1);
        for(unsigned first=0;first<used;) {
            unsigned split=first;
            uint64_t key=words[first]&prefix;
            do {
                if(!(words[first]&bit)) {
                    uint64_t tmp=words[split];
                    words[split++]=words[first];
                    words[first]=tmp;
                }
                first++;
            } while(first<used && (words[first]&prefix)==key);
        }
    }
    for(unsigned i=0;i<used;) {
        unsigned start=i,n=0;
        uint64_t v=words[i];
        bool mixed=false;
        do {
            if(!(words[i]&outside))n++;
            if((words[i]^v)&4095)mixed=true;
            i++;
        } while(i<used && !((words[i]^v)&mask));
        if(!n)continue;
        if(i-start==1){c.single++;continue;}
        c.groups++;
        if(i-start!=n)c.cross+=n;
        if(mixed)c.mixed+=n;
        else {
            c.uniform+=n;
            if(n>c.largest){c.largest=n;c.flags=v&4095;}
        }
    }
    return c;
}

#endif
