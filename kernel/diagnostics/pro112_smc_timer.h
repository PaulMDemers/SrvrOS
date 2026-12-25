#pragma once
#include <srvros/smc_transport.h>

/* Read-only probe. The caller keeps the controller exclusive, supplies
 * the existing transport and a bounded clock/ownership check (zero on
 * loss). Never restart the transport or publish a partial observation. */
struct pro112_timer_sample {
    uint64_t start_us,end_us;
    uint16_t remaining;
    uint8_t job,job_flags,timer_flags;
};

struct pro112_timer_reader {
    struct smc_transport *transport;
    uint64_t (*guard)(void *);
    void *ctx;
    uint64_t last;
    bool busy,failed;
};

static bool timer_held(struct pro112_timer_reader *r,uint64_t since) {
    uint64_t now=r->guard(r->ctx);
    if (!now || now<r->last || now-since>=500000) return false;
    r->last=now;
    return true;
}

static bool timer_read_key(struct pro112_timer_reader *r,uint64_t since,bool info,
                           const char key[4],unsigned length) {
    struct smc_transport *t=r->transport;
    if (!timer_held(r,since) || !smc_transport_begin(t,info,key,length,r->last)) return false;
    int result=0;
    while (!result) {
        if (!timer_held(r,since)) { smc_transport_cancel(t); return false; }
        result=smc_transport_poll(t,r->last);
    }
    return result==1 && timer_held(r,since);
}

static bool timer_info(struct pro112_timer_reader *r,uint64_t since,const char key[4],
                       unsigned length,const char type[4],uint8_t *flags) {
    if (!timer_read_key(r,since,true,key,6)) return false;
    const uint8_t *p=r->transport->result;
    if (p[0]!=length || !(p[5]&0x80)) return false;
    for (unsigned i=0;i<4;i++) if (p[i+1]!=type[i]) return false;
    *flags=p[5];
    return true;
}

static bool pro112_timer_sample(struct pro112_timer_reader *r,struct pro112_timer_sample *out) {
    if (!r || !r->transport || !r->guard || r->busy || r->failed || !out) return false;
    r->busy=true;
    struct pro112_timer_sample s={.start_us=r->guard(r->ctx)};
    const uint8_t *p=r->transport->result;
    if (!s.start_us || s.start_us<r->last ||
        !timer_info(r,s.start_us,"NATJ",1,"ui8 ",&s.job_flags) ||
        !timer_info(r,s.start_us,"NATi",2,"ui16",&s.timer_flags) ||
        !timer_read_key(r,s.start_us,false,"NATJ",1)) goto lost;
    s.job=p[0];
    if (!timer_read_key(r,s.start_us,false,"NATi",2)) goto lost;
    s.remaining=((uint16_t)p[0]<<8)|p[1];
    if (!timer_read_key(r,s.start_us,false,"NATJ",1) || p[0]!=s.job) goto lost;
    s.end_us=r->last;
    *out=s;
    r->busy=false;
    return true;
lost:
    r->failed=true;
    r->busy=false;
    return false;
}
