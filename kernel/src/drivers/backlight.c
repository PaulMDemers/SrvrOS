#include <srvros/backlight.h>
#include <srvros/display_access.h>
static struct backlight_io device;
static bool available,air61;
static struct display_access_token air61_owner;
static struct air61_pwm_result panel;
static bool dimmed;
static uint32_t period;
static bool cpu_pwm,pro112,pro121,air62_pwm;
static bool (*session_owns_pwm)(void);
static struct backlight_trial trial;
static uint32_t pro112_saved,pro112_selected,pro112_dim;
static bool sample_pwm(uint32_t *raw,bool allow_dark) {
    if(!available) return false;
    uint32_t cpu=device.read(device.context,0),control=device.read(device.context,1);
    uint32_t pch=device.read(device.context,2);
    *raw=cpu_pwm?device.read(device.context,3):pch;
    /* Check the captured route and period on every operation. */
    if((cpu_pwm && (cpu!=0x80000000u || control!=0x80000000u || (pch&65535) || (*raw>>16))) ||
       (pro121 && device.read(device.context,3)!=0) ||
       (!cpu_pwm && (cpu || control!=0xc0000000u)) || (pch>>16)!=period ||
       (!allow_dark && !(*raw&65535)) || (*raw&65535)>period) {
        available=false;return false;
    }
    return true;
}
static bool sample(uint32_t *raw) { return sample_pwm(raw,false); }
static bool write_verified(uint32_t value) {
    device.write_duty(device.context,value);
    uint32_t readback;
    if(sample(&readback) && readback==value) return true;
    available=false;
    return false;
}
static bool backlight_bind_profile_inner(struct backlight_io io,enum backlight_profile profile) {
    pro112=profile==BACKLIGHT_PRO11_2;
    pro112_saved=pro112_selected=pro112_dim=0;
    available=false;air62_pwm=cpu_pwm=false;
    air61=profile==BACKLIGHT_AIR6_1;
    air61_owner=(struct display_access_token){0};
    trial=(struct backlight_trial){0};
    if(!io.read || !io.write_duty) return false;
    switch(profile) {
    case BACKLIGHT_AIR7_2: case BACKLIGHT_AIR6_1: case BACKLIGHT_AIR6_2: period=2777;break;
    case BACKLIGHT_PRO11_2: period=1953;break;
    case BACKLIGHT_PRO12_1: period=1388;break;
    case BACKLIGHT_PRO8_1: period=1808;break;
    default: return false;
    }
    pro121=profile==BACKLIGHT_PRO12_1;
    cpu_pwm=profile==BACKLIGHT_PRO8_1;
    device=io;available=true;uint32_t raw;
    if(!sample(&raw)) return false;
    air62_pwm=profile==BACKLIGHT_AIR6_2;
    if(cpu_pwm || pro121 || pro112 || air62_pwm) trial.initial_duty=raw&65535;
    if(air62_pwm && trial.initial_duty<139) {available=air62_pwm=false;return false;}
    return true;
}
static int backlight_percent_inner(unsigned value) {
    if(value && (value<5 || value>100)) return -1;
    uint32_t raw;if(!sample(&raw)) return -1;
    if(value) {
        uint32_t next=(raw&0xffff0000u)|((period*value+50)/100);
        if(next!=raw) {
            if(!write_verified(next)) return -1;
            if(cpu_pwm || pro121 || pro112 || air62_pwm) {
                trial.writes++;
                if(value<=50) trial.low=true;
                if(value>=60) trial.high=true;
            }
            raw=next;
        }
    }
    return (int)(((raw&65535)*100+period/2)/period);
}

struct backlight_trial backlight_air62_finish(void) {
    if(!air62_pwm) return (struct backlight_trial){0};
    if(!display_access_enter()) {
        air62_pwm=available=false;
        return trial;
    }
    uint32_t raw;
    if(sample(&raw)) {
        trial.final_duty=raw&65535;
        trial.restored=trial.final_duty==trial.initial_duty ||
            (trial.writes && write_verified((period<<16)|trial.initial_duty));
    }
    air62_pwm=available=false;
    display_access_leave();
    return trial;
}

static struct backlight_trial finish(void) {
    uint32_t raw;
    if(sample(&raw)) {
        trial.final_duty=raw&65535;
        trial.restored=trial.final_duty==trial.initial_duty ||
            write_verified((raw&0xffff0000u)|trial.initial_duty);
    }
    available=false;
    return trial;
}

struct backlight_trial backlight_pro81_finish(void) {
    return cpu_pwm?finish():(struct backlight_trial){0};
}

int backlight_air62_percent(const struct display_access_token *owner,unsigned value) {
    if(!air62_pwm || !owner || owner->owner!=0x4169723632ull || !display_access_pinned(owner))return -1;
    return backlight_percent_inner(value);
}
static bool panel112_owned(const struct display_access_token *owner) {
    return pro112 && available && owner && owner->owner==0x112 && display_access_pinned(owner);
}

static unsigned panel112_minimum(void) { return (period*5+50)/100; }

/* Keep the exact selected PWM word through idle. Brightness controls
 * continue to see the user's selection, including the first F1/F2 press. */
bool backlight_pro112_idle(const struct display_access_token *owner,bool dim) {
    if(!panel112_owned(owner) || pro112_saved)return false;
    if(dim==(pro112_selected!=0))return true;
    uint32_t raw;
    if(!sample(&raw))return false;
    if(dim) {
        unsigned duty=raw&65535,minimum=panel112_minimum();
        if(duty<=minimum)return false;
        unsigned lower=duty/2;
        uint32_t next=(period<<16)|(lower<minimum?minimum:lower);
        if(!write_verified(next))return false;
        pro112_selected=raw;
        pro112_dim=next;
    } else {
        if(raw!=pro112_dim || !write_verified(pro112_selected))return false;
        pro112_selected=pro112_dim=0;
    }
    return true;
}

/* Keep the single pre-dim selection for input, manual override and lid wake. */
bool backlight_pro112_minimum(const struct display_access_token *owner) {
    uint32_t raw;
    if(!panel112_owned(owner) || !pro112_selected || pro112_saved ||
       !sample(&raw) || raw!=pro112_dim)return false;
    uint32_t next=(period<<16)|panel112_minimum();
    if(raw==next)return true;
    if(raw<next || !write_verified(next))return false;
    pro112_dim=next;
    return true;
}

int backlight_pro112_percent(const struct display_access_token *owner,unsigned value) {
    if(!panel112_owned(owner) || pro112_saved || (value && (value<5 || value>100)))return -1;
    if(pro112_selected) {
        uint32_t raw;
        if(!sample(&raw) || raw!=pro112_dim)return -1;
        if(!value)return (int)(((pro112_selected&65535)*100+period/2)/period);
        if(!backlight_pro112_idle(owner,false))return -1;
    }
    return backlight_percent_inner(value);
}
/* Zero duty belongs only to the sleep interval. Verify the same route,
 * frequency and exact dark value before restoring the original duty. */
bool backlight_pro112_sleep(const struct display_access_token *owner,bool dark) {
    if (!panel112_owned(owner) || dark==(pro112_saved!=0)) return false;
    uint32_t raw,off=period<<16;
    if (dark) {
        if (!sample(&raw) || (pro112_selected && raw!=pro112_dim)) return false;
        /* Wake counts as activity. Restore the selection directly. */
        uint32_t saved=pro112_selected ? pro112_selected : raw;
        device.write_duty(device.context,off);
        if (!sample_pwm(&raw,true) || raw!=off) return false;
        pro112_saved=saved;
        pro112_selected=pro112_dim=0;
        return true;
    }
    if (!sample_pwm(&raw,true) || raw!=off || !write_verified(pro112_saved)) return false;
    pro112_saved=0;
    return true;
}
int backlight_pro121_percent(const struct display_access_token *owner,unsigned value) {
    if(!pro121 || !owner || owner->owner!=0x121 || !display_access_pinned(owner)) return -1;
    return backlight_percent_inner(value);
}

struct backlight_trial backlight_pro112_finish(void) {
    if(!pro112 || !display_access_enter()) return (struct backlight_trial){0};
    struct backlight_trial result=finish();
    pro112=false;
    display_access_leave();
    return result;
}

struct backlight_trial backlight_pro121_finish(void) {
    if(!pro121 || !display_access_enter()) return (struct backlight_trial){0};
    struct backlight_trial result=finish();
    display_access_leave();
    return result;
}

bool backlight_bind(struct backlight_io io) { return backlight_bind_profile(io,BACKLIGHT_AIR7_2); }

bool backlight_air61_open(const struct display_access_token *owner) {
    if(!air61 || !available || air61_owner.epoch || !owner || owner->owner!=61 ||
       !display_access_pinned(owner))return false;
    uint32_t raw;
    if(!sample(&raw))return false;
    panel=(struct air61_pwm_result){.initial=raw,.selected=raw};
    dimmed=false;
    air61_owner=*owner;
    return true;
}

/* Under the presenter's pinned exclusion, only change a duty we still
 * own. A failed readback must never lead to a blind restore. */
static bool air61_set(uint32_t expected,uint32_t next) {
    uint32_t raw;
    if(!air61_owner.epoch || !display_access_pinned(&air61_owner) ||
       !sample(&raw) || raw!=expected) return false;
    if(raw==next) return true;
    device.write_duty(device.context,next);
    return sample(&raw) && raw==next;
}

bool backlight_air61_idle(bool dim) {
    if(!air61_owner.epoch || !display_access_pinned(&air61_owner))return false;
    if(dim==dimmed)return true;
    if(dim) {
        unsigned duty=panel.selected&65535;
        if(panel.errors || duty<=139)return false;
        unsigned lower=duty/2;
        panel.lower=(panel.selected&0xffff0000u)|(lower<139?139:lower);
        if(!air61_set(panel.selected,panel.lower)) {
            panel.errors++;
            return false;
        }
        panel.dims++;
    } else {
        if(!air61_set(panel.lower,panel.selected)) {
            panel.errors++;
            return false;
        }
        panel.restores++;
    }
    dimmed=dim;
    return true;
}

static int air61_percent(unsigned value) {
    if(value && (value<5 || value>100))return -1;
    if(value && (!backlight_air61_idle(false) || panel.errors))return -1;
    uint32_t raw=dimmed?panel.lower:panel.selected;
    uint32_t next=value?(raw&0xffff0000u)|((period*value+50)/100):raw;
    if(!air61_set(raw,next)) {
        if(value)panel.errors++;
        return -1;
    }
    if(value)panel.selected=next;
    return (int)(((panel.selected&65535)*100+period/2)/period);
}

struct air61_pwm_result backlight_air61_close(void) {
    if(!air61_owner.epoch)return (struct air61_pwm_result){0};
    panel.restored=backlight_air61_idle(false) && air61_set(panel.selected,panel.initial);
    air61_owner=(struct display_access_token){0};
    return panel;
}

int backlight_percent(unsigned value) {
    /* GUI calls are IRQ-serialized. Only the validated PWM duty register
     * participates in the lease. Never reopen general display access. */
    if(air61_owner.epoch)
        return air61_percent(value);
    if (session_owns_pwm && session_owns_pwm()) return backlight_percent_inner(value);
    if (!display_access_enter()) return -1;
    int result=backlight_percent_inner(value);
    display_access_leave();
    return result;
}

bool backlight_bind_profile(struct backlight_io io,enum backlight_profile profile) {
    if (!display_access_enter()) return false;
    session_owns_pwm = 0;
    bool ok=backlight_bind_profile_inner(io,profile);
    display_access_leave();return ok;
}

bool backlight_bind_pro81_session(struct backlight_io io, bool (*owns_pwm)(void)) {
    if (!owns_pwm || !backlight_bind_profile(io, BACKLIGHT_PRO8_1)) return false;
    session_owns_pwm = owns_pwm;
    return true;
}
