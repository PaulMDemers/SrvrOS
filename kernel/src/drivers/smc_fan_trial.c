#include <srvros/smc_fan_trial.h>
static bool read_word(const struct smc_fan_trial_backend *b,struct smc_fan_trial_result *r,
                      enum smc_fan_word key,unsigned fan,uint16_t *value) {
    r->reads++;
    if(b->read(b->context,key,fan,value))return true;
    r->errors++;return false;
}
static bool write_word(const struct smc_fan_trial_backend *b,struct smc_fan_trial_result *r,
                       enum smc_fan_word key,unsigned fan,uint16_t value) {
    r->writes++;r->mutation_attempted=true;
    if(b->write(b->context,key,fan,value))return true;
    r->errors++;return false;
}
struct smc_fan_trial_result smc_fan_trial_run(const struct smc_fan_trial_binding *binding,
    const struct smc_fan_trial_backend *b,bool opt_in,unsigned fan,uint16_t target) {
    struct smc_fan_trial_result r={.outcome=SMC_FAN_TRIAL_REFUSED};
    if(!binding || !b || !b->read || !b->write || !opt_in || !binding->exact_identity ||
       !binding->metadata_verified || !binding->control_semantics_verified ||
       !binding->fan_count || binding->fan_count>2 || fan>=binding->fan_count)return r;
    uint16_t mode,old,min,max,current,check;
    if(!read_word(b,&r,SMC_FAN_MODE,fan,&mode) || !read_word(b,&r,SMC_FAN_TARGET,fan,&old) ||
       !read_word(b,&r,SMC_FAN_MINIMUM,fan,&min) || !read_word(b,&r,SMC_FAN_MAXIMUM,fan,&max))return r;
    r.original_mode=mode;r.original_target=old;r.minimum=min;r.maximum=max;r.captured=true;
    if(min>max || old<min || old>max || target<min || target>max)return r;
    const uint16_t mask=(uint16_t)(1u<<fan), manual=(uint16_t)(mode|mask);
    /* Recheck before the first write so a changed shared manual word is not
     * overwritten. Exclusive worker ownership covers our own transactions. */
    if(!read_word(b,&r,SMC_FAN_MODE,fan,&current) || current!=mode)return r;
    bool ok=write_word(b,&r,SMC_FAN_TARGET,fan,target);
    if(ok)ok=write_word(b,&r,SMC_FAN_MODE,fan,manual);
    if(ok)ok=read_word(b,&r,SMC_FAN_TARGET,fan,&check) && check==target;
    if(ok)ok=read_word(b,&r,SMC_FAN_MODE,fan,&check) && check==manual;
    if(!ok && !r.errors)r.errors++;
    /* An ambiguous write may have changed hardware. Attempt restoration on
     * every path after the first attempted write. Never overwrite another
     * fan's changed mode bits. For auto original mode, release manual first. */
    bool restored=true;
    if(!read_word(b,&r,SMC_FAN_MODE,fan,&current) || (current & (uint16_t)~mask)!=(mode & (uint16_t)~mask))restored=false;
    if(restored && !(mode&mask))restored=write_word(b,&r,SMC_FAN_MODE,fan,mode);
    if(restored)restored=write_word(b,&r,SMC_FAN_TARGET,fan,old);
    if(restored && (mode&mask))restored=write_word(b,&r,SMC_FAN_MODE,fan,mode);
    if(restored)restored=read_word(b,&r,SMC_FAN_TARGET,fan,&check) && check==old;
    if(restored)restored=read_word(b,&r,SMC_FAN_MODE,fan,&check) && check==mode;
    if(!restored) { if(!r.errors)r.errors++;r.outcome=SMC_FAN_TRIAL_UNCERTAIN;return r; }
    r.restoration_verified=true;
    r.outcome=ok?SMC_FAN_TRIAL_RESTORED:SMC_FAN_TRIAL_RESTORED_AFTER_ERROR;
    return r;
}
