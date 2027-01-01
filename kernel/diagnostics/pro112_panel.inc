/* After the whole-BAR absence check and live display qualification, borrow
 * two otherwise unused pages for this client lifetime only. IRQs are off
 * at both boundaries. Never map the CPU control page writable. */
#define PWM112_VA 0xffffc001f3100000ull
static const uint64_t pwm112_pa[]={0xa0048000,0xa00c8000};
static unsigned pwm112_pages;
static bool pwm112_bound;
static uint32_t pwm112_read(void *ctx,unsigned i) {
    (void)ctx;
    static const unsigned offsets[]={0x250,0x1250,0x1254,0x254};
    return *(volatile uint32_t *)(PWM112_VA+offsets[i]);
}
static void pwm112_write(void *ctx,uint32_t value) {
    (void)ctx;
    *(volatile uint32_t *)(PWM112_VA+0x1254)=value;
}
static int pwm112_level(unsigned value) {
    if (!pwm112_bound || !live112_pending() || !live112_pinned() || broker112.fault) return -1;
#ifdef SRVROS_PRO112_WIFI
    if (value) pro112_cpu_dim(false);
#endif
    if (value && !live112_dim(false)) return -1;
    return backlight_pro112_percent(&broker112.token,value);
}
static bool pwm112_idle_ready(void) {
    return unified112 && pwm112_bound && live112_pending() && live112_pinned() && !broker112.fault;
}
#ifdef SRVROS_PRO112_WIFI
static bool pwm112_idle_minimum(void) {
    return pwm112_idle_ready() && backlight_pro112_minimum(&broker112.token);
}
/* Start the same idle interval without touching the PWM registers.
 * The later panel dim is idempotent for both the GT and CPU policy. */
static bool pwm112_idle_begin(void) {
    if (!pwm112_idle_ready() || !live112_dim(true)) return false;
    pro112_cpu_dim(true);
    return true;
}
#endif
static bool pwm112_idle(bool dim) {
    if (!pwm112_idle_ready()) return false;
#ifdef SRVROS_PRO112_WIFI
    if (!dim) pro112_cpu_dim(false);
#endif
    if (!dim && !live112_dim(false)) return false;
    if (!backlight_pro112_idle(&broker112.token,dim) || (dim && !live112_dim(true))) return false;
#ifdef SRVROS_PRO112_WIFI
    if (dim) pro112_cpu_dim(true);
#endif
    return true;
}
static void pwm112_open(void) {
    uint64_t root=vmm_kernel_address_space(),actual;
    if (!vmm_diagnostic_sole_kernel_root(root) || !display_access_allowed()) return;
    for (unsigned i=0;i<2;i++) {
        uint64_t va=PWM112_VA+4096*i;
        if (vmm_virt_to_phys_in_space(root,va,&actual)) return;
        bool ok=vmm_map_page_in_space(root,va,pwm112_pa[i],VMM_PAGE_CACHE_DISABLE|
            VMM_PAGE_NO_EXECUTE|(i ? VMM_PAGE_WRITABLE : 0));
        bool present=vmm_virt_to_phys_in_space(root,va,&actual);
        if (ok || present) pwm112_pages++;
        if (!ok || !present || actual!=pwm112_pa[i]) return;
    }
    pwm112_bound=backlight_bind_profile((struct backlight_io){NULL,pwm112_read,pwm112_write},BACKLIGHT_PRO11_2);
}
static bool pwm112_close(void) {
    uint64_t root=vmm_kernel_address_space(),actual;
    if (!vmm_diagnostic_sole_kernel_root(root) || !display_access_allowed()) return false;
    struct backlight_trial panel=backlight_pro112_finish();
    bool ok=!pwm112_bound || panel.restored;
    while (pwm112_pages) {
        unsigned i=--pwm112_pages;
        uint64_t va=PWM112_VA+4096*i;
        if (!vmm_unmap_page_in_space(root,va,&actual) || actual!=pwm112_pa[i] ||
            vmm_virt_to_phys_in_space(root,va,&actual)) ok=false;
    }
    console_printf("pro112-panel: ready=%u initial=%u final=%u writes=%u restored=%u retired=%u\n",
        (uint64_t)pwm112_bound,(uint64_t)panel.initial_duty,(uint64_t)panel.final_duty,
        (uint64_t)panel.writes,(uint64_t)panel.restored,(uint64_t)ok);
    pwm112_bound=false;
    return ok;
}
