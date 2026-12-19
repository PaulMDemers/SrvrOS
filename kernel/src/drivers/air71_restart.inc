/* v14 only. Stop host access to the idle function, retaining the link.
 * Never replay firmware DMA addresses or acknowledge sticky events.
 * A mismatch leaves tag_owed set, forcing the existing containment halt. */
static struct {
    unsigned bases[4],writes,checks,tag;
    uint64_t start,elapsed;
} restart71;

static bool restart_owner(unsigned cmd) {
    return air_audio_command_guard_mode(pch.dev,pch.root,true,cmd,true) &&
           bootstrap_smi_count(BOOT_SMI_START)==air_boot.seed_smi &&
           timer_monotonic_us()-restart71.start<10000;
}

static bool restart_snapshot_state(unsigned cmd,unsigned state) {
    if(!(cmd&2) || !restart_owner(cmd) || !cs71_quiet_state(cmd,state))return false;
    for(unsigned i=0;i<4;i++){
        unsigned base=air_audio_read(0x40+16*(i/2)+4*(i%2),4);
        if(!restart71.checks)restart71.bases[i]=base;
        else if(base!=restart71.bases[i])return false;
    }
    restart71.checks++;
    return restart_owner(cmd);
}

static bool restart_snapshot(unsigned cmd) {return restart_snapshot_state(cmd,1);}

static bool restart_command(unsigned from,unsigned to) {
    if(!restart_owner(from))return false;
    restart71.writes++;
    pci_write_config16(pch.dev,4,to);
    return pci_read_config16(pch.dev,4)==to && restart_owner(to);
}

__attribute__((noinline)) static bool air71_controller_cycle(void) {
    if(restart71.writes || !tag_owed || temporary!=62 || !pch.complete ||
       pch.uncertain || pch.owed || !bootstrap_smi_supported())return false;
    restart71.start=timer_monotonic_us();
    if(!restart_snapshot(6) || !restart_command(6,2) || !restart_snapshot(2) ||
       !restart_command(2,0))return false;
    /* PCI configuration and clock only until memory decode reads back.
     * STATESTS=1 and RIRBSTS=1 must survive, WAKEEN/INTSTS remain zero.
     * A latched bit cannot count repeated events on that same bit. */
    if(!timer_delay_us(1000) || !restart_command(0,2) || !restart_snapshot(2) ||
       !timer_delay_us(100) || !restart_snapshot(2) ||
       !restart_command(2,6) || !restart_snapshot(6))return false;
    restart71.elapsed=timer_monotonic_us()-restart71.start;
    return restart71.elapsed>=1100 && restart71.elapsed<10000 &&
           route_read(17,0xf0800,&restart71.tag) && restart71.tag==62;
}
