/* Air7,2 PCH override. Only the owner of the active primary plane can
 * change duty. Never touch PWM enable, period, CPU duty or panel power. */
enum { DESK_PWM_CPU=DESK_GTT+6, DESK_PWM_PCH=DESK_PWM_CPU+1 };
_Static_assert(DESK_PWM_PCH+1==DESK_MAPS,"Air7,2 PWM layout");
static struct {
    uint32_t saved,lower;
    unsigned dims,restores,refused,handback;
    bool pending;
} desk_pwm;

static bool desk_pwm_sample(uint32_t *value)
{
    if (!air_display.registered || !desk.active || !desk.bound ||
        !desk_live(desk.front) || desk_pages[DESK_PWM_CPU]!=0x48000 ||
        desk_pages[DESK_PWM_PCH]!=0xc8000 || desk_writable(DESK_PWM_CPU) ||
        !desk_writable(DESK_PWM_PCH) || !desk_alias(DESK_PWM_CPU) ||
        !desk_alias(DESK_PWM_PCH)) return false;
    const struct pci_device *gpu=air_display.adapter.common.gpu;
    if (pci_read_config16(gpu,4)!=7 || (pci_read_config32(gpu,0x10)&~15u)!=result.mmio_base ||
        pci_read_config32(gpu,0x14) || *desk_reg(DESK_PWM_CPU,0x48250) ||
        *desk_reg(DESK_PWM_PCH,0xc8250)!=0xc0000000u) return false;
    *value=*desk_reg(DESK_PWM_PCH,0xc8254);
    return (*value>>16)==2777 && (*value&65535)>=139 && (*value&65535)<=2777;
}

static bool desk_pwm_change(bool dim)
{
    uint32_t raw,confirm;
    if (dim && !desk_dim_allowed()) return false;
    if (!dim && !desk_pwm.pending) return true;
    if (!desk_pwm_sample(&raw)) return false;
    if (dim) {
        if (desk_pwm.pending) return raw==desk_pwm.lower;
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

static bool desk_dim_end(void)
{
    if (desk_pwm.pending) ++desk_pwm.handback;
    return desk_idle_dim(false);
}
