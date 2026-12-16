/* Pinned wlc_pub.h sends an Ethernet SDU. The bool return is not a
 * completion. The descriptor, hardware and STA release must all agree. */
static int proof_submit(void *iface) {
    struct sta_link *l=bus->link;
    if(!holding() || !servicing || !firing || !l || !l->sending || !bus->proof ||
       l->queued!=l->finished || l->freed!=l->finished || bus->scan->query)return -1;
    if(l->agg_checks!=2 || l->agg_live_error)return -1;
    unsigned n=14+sizeof bus->proof->reply;
    struct packet *p=osl_pktget(session_os,n+128);
    if(!p || !osl_pktpull(session_os,p,128))return -1;
    uint8_t *f=osl_pktdata(session_os,p);
    osl_memcpy(f,bus->join+36,6);
    osl_memcpy(f+6,bus->scan->station,6);
    f[12]=0x88;f[13]=0x8e;
    osl_memcpy(f+14,bus->proof->reply,sizeof bus->proof->reply);
    osl_pktsetprio(p,7);
    (void)wlc_sendpkt(controller,p,iface);
    return 0;
}

static bool link_proof(volatile uint32_t *d,void *iface,uint64_t start) {
    struct sta_link *l=bus->link;
    struct sta_proof *p=bus->proof;
    l->stage=8;l->proof_step=1;
    if(!l->m1 || !p->size || !p->advance(false))return true;
    l->proof_step=2;
    /* Drain any separate association TX completion first. */
    while(l->freed<l->published && l->m2_polls<200 && bus->now()-start<2000000) {
        l->m2_polls++;
        if(!link_service(d) || !bus->delay(100))return false;
    }
    if(l->freed!=l->published || bus->now()-start>=2000000)return true;
    if(!live_queue(d) || d[MAC_CTL]!=listening_control() || l->blocked_stage || result->refused)return false;
    /* A successful pre-up write is insufficient if the association
     * changed the setting. A normal read error still allows departure. */
    int actual=-1;
    if(!guarded_query(d,iface,STA_AGG_STATE,&actual,sizeof actual,&l->agg_live_error))return false;
    if(l->agg_live_error || l->agg_checks!=1)return true;
    if(actual!=(l->agg_mode==AGG_MANUAL)) { l->agg_live_error=~0u;return true; }
    l->agg_checks++;
    if(bus->now()-start>=2000000)return true;
    l->proof_step=3;
    l->sending=true;
    unsigned rc=0;
    if(!guarded_query(d,iface,STA_M2,NULL,0,&rc) || rc ||
       !keep_listening(d,d[MAC_CTL],&bus->scan->refreshes,true))return false;
    l->proof_step=4;
    if(!l->blocked_stage && l->queued==l->published+1 && !link_publish(d,iface))return false;
    l->sending=false;
    if(!l->m2 || l->blocked_stage)return true;
    l->proof_step=5;
    while(l->m2_polls<10000 && bus->now()-start<2000000) {
        l->m2_polls++;
        if(!link_service(d))return false;
        l->m2_released=l->freed==l->published && bus->hold->unmaps==l->published;
        if(l->m2_released && p->size) {
            l->proof_step=6;
            l->m3=true;
            l->verified=p->advance(true);
            if(l->verified)l->proof_step=7;
            break;
        }
        if(!bus->delay(100))return false;
    }
    return true;
}
