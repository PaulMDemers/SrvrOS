/* Observations only. This file provides no allocation or ownership API.
 * GEN6+ fence encoding follows intel_ggtt_fencing.c, and the display
 * reader and reservation register sets follow intel_stolen_probe.c. */
static bool decode_windows(struct pro121_layout *out,const struct intel_backing_result *b) {
    unsigned primary=0;
    for(unsigned i=0;i<INTEL_BACKING_FENCES;i++) {
        uint64_t raw=b->sample[0].fence[i];
        if(raw!=b->sample[1].fence[i])return false;
        if(!(raw&1))continue;
        uint32_t lo=(uint32_t)raw,hi=(uint32_t)(raw>>32);
        struct pro121_window *w=&out->windows[i];
        w->first=lo>>12;w->end=(hi>>12)+1;
        w->stride=((hi&0x7ff)+1)*128;w->y=(lo>>1)&1;
        if((lo&0xffc) || (hi&0x800) || w->first>=w->end || w->end>out->entries)return false;
        for(unsigned j=0;j<i;j++) {
            const struct pro121_window *v=&out->windows[j];
            if(v->end && w->first<v->end && v->first<w->end)return false;
        }
        out->enabled++;
        if(!w->first && !w->y && w->stride==10240 && w->end>=PRO121_TOTAL) {
            out->primary=i;primary++;
        }
    }
    return primary==1;
}

static bool scan_guards(struct reader *a,struct intel_backing_sample *s,
                        const struct intel_capture_result *c,const struct intel_backing_result *b,
                        struct pro121_scan *scratch,bool initial) {
    struct intel_backing_endpoint e={0};
    if(!a->io->endpoint(a->io->ctx,&e) || !endpoint_equal(&b->sample[0].endpoint,&e) ||
       !route_endpoint(a,s,c))return false;
    for(unsigned i=0;i<INTEL_BACKING_FENCES;i++) {
        uint64_t raw;
        if(!pair(a,s,0x100000+8*i,&raw) || raw!=b->sample[0].fence[i])return false;
    }
    /* Three sets of primary/alternate eye, cursor and sprite registers.
     * No register value is followed as a pointer. */
    for(unsigned i=0;i<43;i++) {
        uint32_t v,off=i<39?0x70000+4096*(i/13)+offsets[i%13]:extra[i-39];
        if(!word(a,s,off,&v) || v==UINT32_MAX)return false;
        if(initial)scratch->state[i]=v;
        else if(v!=scratch->state[i])return false;
    }
    return true;
}

static bool window_overlap(const struct pro121_layout *out,unsigned first) {
    for(unsigned i=0;i<INTEL_BACKING_FENCES;i++) {
        const struct pro121_window *w=&out->windows[i];
        if(first<w->end && w->first<=first)return true;
    }
    return false;
}

/* Only classify a complete present, contiguous run. No CPU mapping of
 * these pages, cache change, GPU PTE edit, surface write or reader grant. */
static void find_span(struct pro121_layout *out,const struct pro121_scan *scratch,
                      const struct intel_backing_result *b) {
    const struct intel_backing_endpoint *e=&b->sample[0].endpoint;
    const uint32_t *cfg=e->config;
    const uint32_t *state=scratch->state;
    const uint64_t end=state[39]&0xfff00000u,base=b->stolen_base;
    for(unsigned i=0;i<39;i++)if(state[i]!=(i?0u:0x98000400u))out->readers++;
    /* All four guard samples agreed. Keep the conservative veto separate
     * from the numerical layout, including when only link bits are set. */
    out->psr_control=state[41];
    out->psr_status=state[42];
    out->aux=(state[40]>>31) | ((state[41]>>31)<<1) | (state[42]?4u:0u);
    if(e->stolen_entry_type!=1 || e->stolen_entry_base>base ||
       e->stolen_entry_length<b->stolen_end-e->stolen_entry_base ||
       (cfg[1]&63)!=1 || ((cfg[2]|cfg[3]|cfg[4])&0xfffff)!=1 ||
       !(cfg[2]&cfg[3]&cfg[4]&1) || (cfg[3]&0xfff00000u)+b->ggtt_bytes!=base ||
       (cfg[4]&0xfff00000u)!=b->stolen_end || !(state[39]&1) || (state[39]&0xffff8) ||
       end<=base+4096 || end>=b->stolen_end) {out->reason=5;return;}
    out->usable=(unsigned)((end-base)/4096);
    out->reason=(out->readers || out->aux)?6:7;
    unsigned run=0;
    uint64_t last=0;
    for(unsigned i=out->windows[out->primary].end;i<P121_APERTURE;i++) {
        uint64_t v=scratch->aperture[i],pa=v&0xfffff000u;
        if(pa<=base || pa>=end || v!=(pa|1) || window_overlap(out,i)) {run=0;continue;}
        unsigned index=(unsigned)((pa-base)/4096);
        if(scratch->uses[0][index]!=1 || scratch->uses[1][index]!=1){run=0;continue;}
        if(run && pa!=last+4096)run=0;
        last=pa;
        if(!run && (i%P121_ALIGN))continue;
        run++;
        if(run>out->longest) {
            out->longest=run;
            out->run_gpu=i+1-run;
            out->run_data=index+1-run;
        }
        if(run==P121_SPAN && !out->span_gpu) {
            out->span_gpu=i+1-run;
            out->span_data=index+1-run;
            if(out->reason==7) {
                out->first=out->span_gpu;
                out->reason=0;
            }
        }
    }
}

bool pro121_scan_watched(struct pro121_layout *out,struct pro121_scan *scratch,
                        const struct pro121_backing *pro,const struct intel_capture_result *c,
                        const struct intel_backing_io *io,struct pro121_watch *watch) {
    if(!out || !scratch || !pro || !io || !io->endpoint || !io->map || !io->unmap ||
       !io->read || !io->now)return false;
    *out=(struct pro121_layout){.reason=1};
    const struct intel_backing_result *b=&pro->audit;
    if(!pro121_route(c) || c->status!=INTEL_CAPTURE_OBSERVED || c->retained ||
       b->status!=1 || b->retained || b->count!=PRO121_IMAGE || b->fence_matches!=1 ||
       b->sample[0].present!=PRO121_IMAGE || !b->sample[0].contiguous ||
       b->sample[0].stolen!=PRO121_IMAGE || pro->tail_present[0]!=PRO121_TAIL ||
       pro->tail_stolen[0]!=PRO121_TAIL || b->ggtt_bytes<8ull*P121_APERTURE ||
       b->ggtt_bytes>8ull*P121_MAX_TABLE || (b->ggtt_bytes&4095) ||
       b->stolen_end<=b->stolen_base || b->stolen_end-b->stolen_base>4096ull*P121_MAX_STOLEN)return false;
    out->entries=(unsigned)(b->ggtt_bytes/8);
    if(!decode_windows(out,b) || (watch && watch->passes!=0 && watch->passes!=2))return false;
    if(watch && watch->baseline) {
        if(!watch->passes)watch->entries=out->entries;
        if(watch->entries!=out->entries)return false;
    }
    static struct intel_backing_result counters;
    counters=(struct intel_backing_result){0};
    struct reader a={io,&counters,0,false,out->entries,true};
    uint64_t previous=0;
    for(unsigned pass=0;pass<2;pass++) {
        struct intel_backing_sample *s=&counters.sample[pass];
        for(unsigned i=0;i<P121_MAX_STOLEN;i++)scratch->uses[pass][i]=0;
        out->reason=2;
        uint64_t start=io->now(io->ctx);
        if(!start || start<previous || !scan_guards(&a,s,c,b,scratch,!pass))goto done;
        previous=start;
        uint64_t hash=14695981039346656037ull;
        for(unsigned i=0;i<out->entries;i++) {
            if(!(i&511)) {
                uint64_t now=io->now(io->ctx);
                if(now<previous || now-start>1500000){out->reason=3;goto done;}
                previous=now;
            }
            uint64_t v;
            if(!pair(&a,s,0x800000+8*i,&v)){out->reason=4;goto done;}
            if(watch && watch->baseline) {
                if(!watch->passes)watch->baseline[i]=v;
                else if(watch->baseline[i]!=v)watch->drift++;
            }
            if(i<PRO121_TOTAL && v!=pro->words[i])goto done;
            if(i<PRO121_IMAGE)hash=backing_hash_word(hash,v);
            if(i<P121_APERTURE) {
                if(!pass)scratch->aperture[i]=v;
                else if(v!=scratch->aperture[i])goto done;
            }
            uint64_t pa=v&0x0000007ffffff000ull;
            /* Exclude aperture, intervening fences and final guard page.
             * Select once, never substitute a new candidate after drift. */
            if(watch && i>=P121_APERTURE && i+1<out->entries) {
                if(!v && !window_overlap(out,i)) {
                    watch->zeros[watch->passes]++;
                    if(!watch->passes && !watch->slot) {
                        watch->slot=i;
                        watch->original=v;
                    }
                }
                if(i==watch->slot) {
                    watch->samples++;
                    if(v!=watch->original || window_overlap(out,i))watch->changed++;
                }
            }
            if(watch && (v&1))for(unsigned j=0;j<P121_PRIVATE_BANDS;j++)
                if(watch->base[j]<=pa && pa<watch->end[j])watch->hits++;
            if((v&1) && pa>=b->stolen_base && pa<b->stolen_end) {
                unsigned k=(unsigned)((pa-b->stolen_base)/4096);
                if(scratch->uses[pass][k]<2)scratch->uses[pass][k]++;
            }
        }
        if(hash!=b->sample[pass].hash || !scan_guards(&a,s,c,b,scratch,false))goto done;
        uint64_t now=io->now(io->ctx);
        if(now<previous || now<=start || now-start>1500000){out->reason=3;goto done;}
        if(watch)watch->passes++;
        previous=now;out->elapsed[pass]=now-start;out->reads[pass]=s->reads;out->passes++;
    }
    if(counters.maps!=40+2*out->entries/512 || out->reads[0]!=298+3*out->entries || out->reads[1]!=out->reads[0])goto done;
    out->reason=0;
    find_span(out,scratch,b);
done:
    if(!retire(&a)){out->reason=8;out->first=0;}
    out->maps=counters.maps;out->retained=counters.retained;
    volatile uint8_t *p=(volatile uint8_t *)scratch;
    for(unsigned i=0;i<sizeof(*scratch);i++)p[i]=0;
    return out->passes==2 && !out->retained && (!out->reason || (out->reason>=5 && out->reason<=7));
}

bool pro121_scan_fences(struct pro121_layout *out,struct pro121_scan *scratch,
                        const struct pro121_backing *pro,const struct intel_capture_result *c,
                        const struct intel_backing_io *io) {
    return pro121_scan_watched(out,scratch,pro,c,io,NULL);
}
