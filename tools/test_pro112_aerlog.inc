static bool efi_ok, tracing, corrupt;
static unsigned step, fault_at, copies, stable, refused;
static uint32_t words[]={0x04000001,0x00e25a0f,0x0200011c,0xdeadbeef};
static bool inject(const struct pci_device *dev,unsigned off) {
    static const unsigned offsets[]={0,8,24,64,80,72,0,4,8,44,172,180,188,
                                     256,260,264,268,272,276,280,284,288,292,296};
    unsigned index=step++%24;
    assert(step<=68 && dev==devices+(index>=6) && off==offsets[index]);
    assert(stores==1 && ep[1]==0x08100402 && !pending && passed && now>=20000);
    return step==fault_at;
}
bool pro112_efi_matches(uint32_t value) { return efi_ok && value==rp[18]; }
uint32_t pro112_wlan_rp03_device(void) { return rp[18]; }
static void begin_log(void) {
    tracing=true;
    step=copies=stable=refused=0;
}
static void note_log(const char *fmt) {
    if (!strncmp(fmt,"pro112-fence: ",14)) begin_log();
    if (strstr(fmt,"pro112-tlp: copy=")) copies++;
    if (strstr(fmt,"pro112-tlp: stable=")) {
        tracing=false;
        if (strstr(fmt,"stable=1")) stable++;
        else refused++;
    }
}
