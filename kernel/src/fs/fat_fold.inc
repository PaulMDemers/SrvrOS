/* Default full case folding, streamed so expansions never consume path space.
 * Invalid UTF-8 fails closed even when both byte strings are identical. */
#include "fat_fold_data.inc"

static unsigned lower(unsigned c) { return c>='A' && c<='Z'?c+32:c; }

static bool next_scalar(const uint8_t **input,unsigned *value) {
    const uint8_t *s=*input;
    unsigned c=*s++;
    if(c>=128) {
        if(c<194 || c>244) return false;
        unsigned extra=c<224?1:c<240?2:3;
        c&=0x7f>>(extra+1);
        for(unsigned i=0;i<extra;i++) {
            if((*s&192)!=128) return false;
            c=(c<<6)|(*s++&63);
        }
        if((extra==2 && c<2048) || (extra==3 && c<65536) ||
           (c>=0xd800 && c<=0xdfff) || c>0x10ffff) return false;
    }
    *value=c;*input=s;
    return true;
}

struct fold_input {
    const uint8_t *s;
    unsigned second,third;
};
static unsigned next_fold(struct fold_input *f) {
    if(f->second) {
        unsigned c=f->second;
        f->second=f->third;f->third=0;
        return c;
    }
    unsigned c;
    if(!next_scalar(&f->s,&c)) return UINT32_MAX;
    if(c<128) return lower(c);
    unsigned lo=0,hi=sizeof fold_ranges/sizeof *fold_ranges;
    while(lo<hi) {
        unsigned i=(lo+hi)/2;
        const struct fold_range *r=fold_ranges+i;
        if(c<r->first) hi=i;
        else if(c>r->last) lo=i+1;
        else return (c-r->first)%r->step?c:r->base+c-r->first;
    }
    lo=0;hi=sizeof fold_expansions/sizeof *fold_expansions;
    while(lo<hi) {
        unsigned i=(lo+hi)/2;
        const struct fold_expansion *r=fold_expansions+i;
        if(c<r->code) hi=i;
        else if(c>r->code) lo=i+1;
        else {
            f->second=r->values[1];f->third=r->values[2];
            return r->values[0];
        }
    }
    return c;
}
static bool same_name(const char *a,const char *b) {
    /* Directory scans compare many common ASCII prefixes. Switch both
     * streams together when either side may expand, e.g. SS and ß. */
    while((uint8_t)*a<128 && (uint8_t)*b<128) {
        if(lower(*a)!=lower(*b)) return false;
        if(!*a) return true;
        a++;b++;
    }
    struct fold_input left={.s=(const uint8_t *)a},right={.s=(const uint8_t *)b};
    for(;;) {
        unsigned c=next_fold(&left);
        if(c==UINT32_MAX || c!=next_fold(&right)) return false;
        if(!c) return true;
    }
}
