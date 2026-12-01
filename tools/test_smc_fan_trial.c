#include <srvros/smc_fan_trial.h>
#include <assert.h>
#include <stdio.h>
struct mock { uint16_t mode,target,min,max;unsigned calls,fail_at,corrupt_at, writes;bool fail_after_write,other_change; };
static bool rd(void *ctx,enum smc_fan_word key,unsigned fan,uint16_t *v) {
    struct mock *m=ctx;(void)fan;m->calls++;
    if(m->calls==m->fail_at)return false;
    if(m->other_change && m->calls==8)m->mode^=2;
    *v=key==SMC_FAN_MODE?m->mode:key==SMC_FAN_TARGET?m->target:key==SMC_FAN_MINIMUM?m->min:m->max;
    if(m->calls==m->corrupt_at)*v^=1;
    return true;
}
static bool wr(void *ctx,enum smc_fan_word key,unsigned fan,uint16_t value) {
    struct mock *m=ctx;(void)fan;m->calls++;m->writes++;
    if(m->calls==m->fail_at && !m->fail_after_write)return false;
    if(key==SMC_FAN_MODE)m->mode=value;else { assert(key==SMC_FAN_TARGET);m->target=value; }
    return m->calls!=m->fail_at;
}
static struct smc_fan_trial_result run(struct mock *m,bool opt,uint16_t target) {
    const struct smc_fan_trial_binding binding={true,true,true,2};
    const struct smc_fan_trial_backend b={m,rd,wr};
    return smc_fan_trial_run(&binding,&b,opt,0,target);
}
static struct mock initial(void) { return (struct mock){.mode=2,.target=4000,.min=2000,.max=8000}; }
int main(void) {
    struct mock m=initial();struct smc_fan_trial_result r=run(&m,false,5000);
    assert(r.outcome==SMC_FAN_TRIAL_REFUSED && !m.calls);
    m=initial();r=run(&m,true,9000);assert(r.outcome==SMC_FAN_TRIAL_REFUSED && !m.writes);
    m=initial();r=run(&m,true,5000);assert(r.outcome==SMC_FAN_TRIAL_RESTORED && r.restoration_verified && m.mode==2 && m.target==4000 && !r.errors);
    m=initial();m.mode=3;r=run(&m,true,5000);assert(r.outcome==SMC_FAN_TRIAL_RESTORED && m.mode==3 && m.target==4000);
    /* Failed preconditions never write. Ambiguous trial writes still restore. */
    for(unsigned i=1;i<=5;i++) { m=initial();m.fail_at=i;r=run(&m,true,5000);assert(r.outcome==SMC_FAN_TRIAL_REFUSED && !m.writes); }
    for(unsigned i=6;i<=9;i++) { m=initial();m.fail_at=i;m.fail_after_write=true;r=run(&m,true,5000);assert(r.outcome==SMC_FAN_TRIAL_RESTORED_AFTER_ERROR && r.restoration_verified && m.mode==2 && m.target==4000); }
    m=initial();m.corrupt_at=8;r=run(&m,true,5000);assert(r.outcome==SMC_FAN_TRIAL_RESTORED_AFTER_ERROR && m.mode==2 && m.target==4000);
    for(unsigned i=10;i<=14;i++) { m=initial();m.fail_at=i;r=run(&m,true,5000);assert(r.outcome==SMC_FAN_TRIAL_UNCERTAIN && !r.restoration_verified); }
    m=initial();m.other_change=true;r=run(&m,true,5000);assert(r.outcome==SMC_FAN_TRIAL_UNCERTAIN && m.mode==1);
    struct smc_fan_trial_binding no={0};struct smc_fan_trial_backend b={&m,rd,wr};
    m=initial();r=smc_fan_trial_run(&no,&b,true,0,5000);assert(r.outcome==SMC_FAN_TRIAL_REFUSED && !m.calls);
    puts("smc-fan-trial: PASS gating, bounds, shared-mode preservation, reversible auto/manual and fault accounting");
}
