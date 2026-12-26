/* Host-only contract. There is deliberately no way to derive leases from
 * EFI reports, a PCI claim, a closed traffic bit or a quiet engine. */
#if !__STDC_HOSTED__ || !defined(SRVROS_DMA_HOST_TEST)
#error synthetic takeover provider only
#endif

/* Each bit denotes an independent, continuous exclusion of *foreign*
 * accesses. A route includes aliases and the ability to initiate later.
 * The last two include unresolved EFI 00:16.1 and unenumerated paths. */
enum { PCI_ROUTES=26, EFI_ONLY=26, OTHER_PATHS=27, ALL_ROUTES=(1u<<28)-1 };
enum destination { CONTROLS, TRANSLATIONS, ORIGINAL, RING, PRIVATE_A, PRIVATE_B,
                   OWNER_MEMORY, DESTINATIONS };
enum writer { RUNTIME_FW, SMM, PLATFORM_WAKE, PANEL_AUX, AUDIO_SMBUS,
              SIDEBAND, CPU_ALIAS, SUBMISSION, ROUTE_CONFIG, WRITERS };
struct post_identity {
    uint64_t boot_id, kernel_entry, epoch, claims[4];
};
struct post_lease {
    struct post_identity id;
    uint64_t since, generation[WRITERS];
    uint32_t denied[DESTINATIONS];
    /* The synthetic allocator reserves two disjoint high memory arenas.
     * Cover the entire arena, including holes, before assigning pages. */
    uint64_t start[2], end[2];
};
struct post_sample {
    struct post_identity id;
    uint64_t when, generation[WRITERS], display, table, ring;
    unsigned command, request, ack, passes;
};
struct post_receipt {
    struct post_identity id;
    uint64_t ticket, sequence, generation[WRITERS];
    uint32_t drained[DESTINATIONS];
    uint64_t retired;
    unsigned banks, invalidated;
    bool global_complete;
};
/* Supplied independently by the kernel entry path. EFI notification
 * time and the pre-loader clock cannot stand in for this boundary. */
struct kernel_start {
    uint64_t boot_id, kernel_entry;
    bool exited;
};
struct post_provider {
    bool (*storage_held)(const struct post_lease *);
    struct post_lease lease;
    uint64_t (*sequence)(void);
    bool (*baseline)(struct post_sample *);
    bool (*completion)(uint64_t, bool, struct post_receipt *);
};
struct post_state {
    struct post_lease held;
    struct post_sample first;
    uint64_t ticket, drain, completion;
    bool ready, revoked, single;
};
static bool same_identity(const struct post_identity *a,const struct post_identity *b) {
    return a->boot_id==b->boot_id && a->kernel_entry==b->kernel_entry &&
           a->epoch==b->epoch && !memcmp(a->claims,b->claims,sizeof a->claims);
}
static bool covered(const uint32_t *routes,bool single) {
    for(unsigned i=0;i<DESTINATIONS;i++)
        if(routes[i]!=(single && i==PRIVATE_B?0:ALL_ROUTES))return false;
    return true;
}
static bool post_live(struct post_state *p,const struct post_provider *src) {
    const struct post_lease *a=&p->held,*b=&src->lease;
    if(p->revoked || !p->ready || (p->single && (!src->storage_held || !src->storage_held(b))) ||
       !same_identity(&a->id,&b->id) ||
       a->since!=b->since || memcmp(a->generation,b->generation,sizeof a->generation) ||
       !covered(b->denied,p->single) || memcmp(a->start,b->start,sizeof a->start) ||
       memcmp(a->end,b->end,sizeof a->end))p->revoked=true;
    return !p->revoked;
}
static bool post_sample_valid(struct post_state *p,const struct post_provider *src,
                              struct post_sample *s,uint64_t after) {
    uint64_t floor=src->sequence();
    return floor>=after && post_live(p,src) && src->baseline(s) && post_live(p,src) &&
        same_identity(&p->held.id,&s->id) && s->when>floor && s->when<=src->sequence() && s->when<UINT64_MAX &&
        !memcmp(s->generation,p->held.generation,sizeof s->generation) &&
        s->passes==2 && s->command==7 && s->request==0x10000 && !s->ack &&
        s->display && s->table && s->ring;
}
static bool post_begin(struct post_state *p,const struct post_provider *src,
                       const struct kernel_start *entry,uint64_t epoch,const uint64_t *groups) {
    const struct post_lease *a=&src->lease;
    if(p->ready || p->revoked || !src->sequence || !src->baseline || !src->completion ||
       !entry->exited || !entry->boot_id || !entry->kernel_entry ||
       a->id.boot_id!=entry->boot_id || a->id.kernel_entry!=entry->kernel_entry ||
       a->since<=entry->kernel_entry ||
       a->id.epoch!=epoch || memcmp(a->id.claims,groups,sizeof a->id.claims))return false;
    for(unsigned i=0;i<WRITERS;i++)
        if(!a->generation[i] || a->generation[i]==UINT64_MAX)return false;
    for(unsigned i=0;i<2;i++) {
        if(i && p->single) {
            if(a->start[i] || a->end[i])return false;
            continue;
        }
        uint64_t base=0x100000000ull+i*6144ull*4096;
        if(a->start[i]!=base || a->end[i]!=base+6144ull*4096)return false;
    }
    p->held=*a;
    p->ready=true;
    return post_sample_valid(p,src,&p->first,a->since);
}
static bool post_completion(struct post_state *p,const struct post_provider *src,
                            const struct p121_model *m,uint64_t ticket,bool gpu) {
    struct post_receipt r={0};
    uint64_t floor=src->sequence();
    if(!ticket || ticket!=m->ticket || m->epoch!=p->held.id.epoch ||
       m->state!=P121_RETAINED || p->completion ||
       (gpu ? !p->drain || ticket!=p->ticket : p->drain!=0) ||
       !post_live(p,src) || !src->completion(ticket,gpu,&r) || !post_live(p,src) ||
       !same_identity(&p->held.id,&r.id) || r.ticket!=ticket ||
       memcmp(r.generation,p->held.generation,sizeof r.generation) ||
       floor<(gpu?p->drain:p->first.when) || r.sequence<=floor ||
       r.sequence>src->sequence() || r.sequence==UINT64_MAX ||
       !covered(r.drained,p->single))return false;
    if(!gpu) {
        if(r.retired || r.banks || r.invalidated || r.global_complete)return false;
        p->ticket=ticket;
        p->drain=r.sequence;
        return true;
    }
    /* A posting read alone is insufficient. The provider must independently
     * attest completion while the ticket is still closed. */
    if(!m->posted || m->completed!=P121_ALL || m->issued!=INTEL_ENGINE_COUNT+1 ||
       m->progress.ticket!=ticket || m->progress.generation<=m->baseline ||
       m->progress.pipeline!=P121_ALL || m->progress.memory!=P121_ALL ||
       r.retired!=m->progress.generation || r.banks!=255 ||
       r.invalidated!=P121_ALL || !r.global_complete)return false;
    p->completion=r.sequence;
    return true;
}
static bool post_recheck(struct post_state *p,const struct post_provider *src) {
    struct post_sample s={0};
    return p->completion && post_sample_valid(p,src,&s,p->completion) &&
        s.display==p->first.display && s.table==p->first.table && s.ring==p->first.ring;
}
