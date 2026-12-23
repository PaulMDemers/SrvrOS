/* Identical synthetic PMM responses for the real private allocator rehearsal
 * and the desktop fixture. Opposite slots share low address bits, never RAM.
 * Exercise the first and last pages of the allocator's high address range. */
#if !__STDC_HOSTED__ || !defined(SRVROS_PRO121_DESKTOP_MODEL)
#error Pro high RAM is restricted to the host simulation
#endif
static const uint64_t pro121_high_pa[2][3]={
    {1ull<<32,0x240000000ull,0x380000000ull},
    {1ull<<38,(1ull<<38)+0x40000000,(1ull<<39)-1360ull*4096}
};
