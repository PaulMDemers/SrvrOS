/* Broadwell Air PCH override. Only the owner of the active primary plane can
 * change duty. Never touch PWM enable, period, CPU duty or panel power. */
enum { DESK_PWM_CPU=DESK_GTT+6, DESK_PWM_PCH=DESK_PWM_CPU+1 };
#ifdef SRVROS_AIR72_S3_HOME
_Static_assert(DESK_PWM_PCH+10==DESK_MAPS,"Air S3 panel layout");
#else
_Static_assert(DESK_PWM_PCH+1==DESK_MAPS,"Broadwell Air PWM layout");
#endif
static struct {
    uint32_t saved,lower;
    unsigned dims,restores,refused,handback;
    bool pending,blank_pending;
    uint32_t lit;
    uint32_t initial,selected;
    unsigned changes,errors;
    bool returned;
} desk_pwm;

static bool desk_pwm_sample(uint32_t *value)
{
    if (!air_display.registered || !desk.active || !desk.bound ||
        !desk_live(desk.front) || desk_pages[DESK_PWM_CPU]!=0x48000 ||
        desk_pages[DESK_PWM_PCH]!=0xc8000 || desk_writable(DESK_PWM_CPU) ||
        !desk_writable(DESK_PWM_PCH) || !desk_alias(DESK_PWM_CPU) ||
        !desk_alias(DESK_PWM_PCH)) return false;
    const struct pci_device *gpu=air_display.adapter.common.gpu;
#ifdef SRVROS_AIR71_SERVICES
    if (pci_read_config32(gpu,0x2c)!=0x011a106b) return false;
#endif
    if (pci_read_config16(gpu,4)!=7 || (pci_read_config32(gpu,0x10)&~15u)!=result.mmio_base ||
        pci_read_config32(gpu,0x14) || *desk_reg(DESK_PWM_CPU,0x48250) ||
        *desk_reg(DESK_PWM_PCH,0xc8250)!=0xc0000000u) return false;
    *value=*desk_reg(DESK_PWM_PCH,0xc8254);
    return (*value>>16)==2777 && (((*value&65535)>=139 && (*value&65535)<=2777) ||
        (desk_pwm.blank_pending && !(*value&65535)));
}

static bool desk_pwm_change(bool dim)
{
    uint32_t raw,confirm;
    if (desk_pwm.blank_pending) return false;
    if (dim && !desk_dim_allowed()) return false;
    if (!dim && !desk_pwm.pending) return true;
    if (!desk_pwm_sample(&raw)) return false;
    if (dim) {
        if (desk_pwm.pending) return raw==desk_pwm.lower;
        if (desk_pwm.selected && raw!=desk_pwm.selected) return false;
        unsigned duty=raw&65535;
        if (duty<=139) return false;
        desk_pwm.saved=raw;
        desk_pwm.lower=(raw&0xffff0000u)|(duty/2<139?139:duty/2);
    } else {
        /* An outside writer may have restored the original already. Do
         * not overwrite a third value or use an obsolete BAR mapping. */
        if (raw==desk_pwm.saved) {
            desk_pwm.pending=false;
            ++desk_pwm.restores;
            return true;
        }
        if (raw!=desk_pwm.lower) return false;
    }
    if (!desk_pwm_sample(&confirm) || confirm!=raw) return false;
    uint32_t next=dim?desk_pwm.lower:desk_pwm.saved;
    volatile uint32_t *port=desk_reg(DESK_PWM_PCH,0xc8254);
    desk_pwm.pending=true;
    *port=next;
    uint32_t posted=*port;
    if (!desk_pwm_sample(&confirm) || posted!=next || confirm!=next) return false;
    desk_pwm.pending=dim;
    if (dim) ++desk_pwm.dims;
    else ++desk_pwm.restores;
    return true;
}

static bool desk_idle_dim(bool dim)
{
    if (desk_pwm_change(dim)) return true;
    ++desk_pwm.refused;
    /* Resolve an uncertain dim immediately when still verifiable.
     * Retain any unresolved obligation for the handback check. */
    if (dim && desk_pwm.pending) (void)desk_pwm_change(false);
    return false;
}

/* Keep manual brightness and temporary dimming separate. A query while
 * dimmed reports the user's setting. A key press first restores that
 * setting so the subsequent idle wake cannot undo the new selection. */
static unsigned desk_percent(uint32_t raw)
{
    return ((raw&65535)*100+2777/2)/2777;
}

static bool desk_manual_store(uint32_t old,uint32_t next)
{
    uint32_t raw;
    if (!desk_pwm_sample(&raw) || raw!=old) return false;
    volatile uint32_t *port=desk_reg(DESK_PWM_PCH,0xc8254);
    *port=next;
    uint32_t posted=*port;
    return desk_pwm_sample(&raw) && posted==next && raw==next;
}

/* Blanking borrows the current user setting, even when it differs from
 * the inherited duty. A zero is admissible only during this obligation. */
static bool desk_blank(bool blank)
{
    uint32_t raw;
    if (!blank && !desk_pwm.blank_pending) return true;
    if (blank) {
        if (desk_pwm.errors || desk_pwm.blank_pending || !desk_idle_dim(false) ||
            !desk_pwm_sample(&raw) || (desk_pwm.selected && raw!=desk_pwm.selected)) return false;
        desk_pwm.lit=raw;
        desk_pwm.blank_pending=true;
        if (desk_manual_store(raw,raw&0xffff0000u)) return true;
        (void)desk_blank(false);
        return false;
    }
    if (!desk_pwm_sample(&raw)) return false;
    if (raw!=desk_pwm.lit && ((raw&65535) || !desk_manual_store(raw,desk_pwm.lit))) return false;
    desk_pwm.blank_pending=false;
    return true;
}

static int desk_brightness(unsigned percent)
{
    if (desk_pwm.blank_pending) return -1;
    uint32_t raw;
    if ((percent && (percent<5 || percent>100)) || desk_pwm.errors) return -1;
    if (percent && !desk_idle_dim(false)) return -1;
    if (!desk_pwm_sample(&raw)) return -1;
    if (desk_pwm.pending) return raw==desk_pwm.lower?(int)desk_percent(desk_pwm.saved):-1;
    if (desk_pwm.selected && raw!=desk_pwm.selected) return -1;
    if (!percent || percent==desk_percent(raw)) return (int)desk_percent(raw);
    if (!desk_pwm.initial) desk_pwm.initial=raw;
    uint32_t next=percent==desk_percent(desk_pwm.initial)?desk_pwm.initial:
                  (raw&0xffff0000u)|((percent*2777+50)/100);
    desk_pwm.selected=next;
    desk_pwm.returned=false;
    if (!desk_manual_store(raw,next)) {
        ++desk_pwm.errors;
        /* A refused store may have left the previous duty intact. */
        uint32_t observed;
        if (desk_pwm_sample(&observed) && observed==raw) desk_pwm.selected=raw;
        return -1;
    }
    ++desk_pwm.changes;
    return (int)percent;
}

static bool desk_dim_end(void)
{
    if (!desk_blank(false)) return false;
    if (desk_pwm.pending) ++desk_pwm.handback;
    if (!desk_idle_dim(false)) return false;
    if (!desk_pwm.initial) return true;
    uint32_t raw;
    if (!desk_pwm_sample(&raw)) return false;
    if (raw!=desk_pwm.initial && (raw!=desk_pwm.selected ||
        !desk_manual_store(raw,desk_pwm.initial))) return false;
    desk_pwm.returned=true;
    desk_pwm.selected=0;
    return true;
}
