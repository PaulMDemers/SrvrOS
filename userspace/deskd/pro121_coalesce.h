/* Only the diagnostic Help trajectory owns this envelope. A hold expires
 * at the next complete recomposition. No queued pointers or worker writes. */
enum { MERGE_HOLD, MERGE_COPY, MERGE_FALLBACK };
struct merge_state { unsigned pending,shown; };
struct merge_record {
    unsigned action,strips,pending,shown,repaired,interrupted;
};

static bool merge_consistent(struct glide_point a,struct glide_point b) {
    if(a.line<0 || a.line>=1646 || b.line<0 || b.line>=1646 ||
       a.begin<=0 || a.end<a.begin || b.begin<a.end || b.end<b.begin ||
       a.end-a.begin>50 || b.end-b.begin>50 || b.end-a.begin>20000)return false;
    /* 5440/537 us per line. Include both query brackets, one line of
     * quantization and 0.2% period uncertainty, including a wrap. */
    long low=b.begin-a.end-1,high=b.end-a.begin+1;
    for(long n=(b.line-a.line+1646)%1646;n<=3291;n+=1646)
        if((n-1)*5440*998<=high*537*1000 && (n+1)*5440*1002>=low*537*1000)return true;
    return false;
}

static unsigned merge_decide(unsigned i,unsigned pending,struct glide_point before,
                             struct glide_point request,struct glide_point fresh) {
    bool stop=coop_stop_move(i);
    if(!merge_consistent(before,request) || !merge_consistent(request,fresh) ||
       fresh.end-request.begin>(stop?20000-1545:3500))return MERGE_FALLBACK;
    if(fresh.line>=1090 || fresh.line<=156)return MERGE_COPY;
    return stop || pending>=2 ? MERGE_FALLBACK : MERGE_HOLD;
}

/* Reissue the entire envelope once on a strip failure. Do not publish
 * completion for a partial image. A second failure ends the diagnostic. */
static bool merge_submit(struct merge_state *s,struct merge_record *r,unsigned i,
                         const uint32_t *pixels,unsigned stride,uint64_t *bytes) {
    if(r->action==MERGE_HOLD) {
        if(coop_stop_move(i) || s->pending>=2)return false;
        s->pending++;
    } else {
        for(unsigned attempt=0;attempt<2;attempt++) {
            unsigned strip=0;
            for(;strip<8;strip++) {
                unsigned y=320+strip*96;
                if(blitrect(256,y,1056,96,pixels+y*stride+256,stride))break;
                r->strips++;
                *bytes+=1056*96*4;
            }
            if(strip==8)break;
            if(attempt)return false;
            r->repaired=1;
        }
        s->pending=0;
        s->shown=i+1;
    }
    r->pending=s->pending;
    r->shown=s->shown;
    return true;
}
