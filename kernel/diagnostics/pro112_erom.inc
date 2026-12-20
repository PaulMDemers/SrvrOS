/* Included by the fenced PCI owner only. The sole BAR accessor checks
 * the current read-only mapping. Descriptors never supply an MMIO address.
 * Follow the Air decoder's 256-word bound, including extension words. */
extern bool pro112_erom_word(unsigned index,uint32_t *out);
enum { ROM_LIMIT=256 };
static struct {
    uint32_t data[ROM_LIMIT];
    unsigned count,loads;
    bool match;
} rom;

static bool next_word(uint32_t *out) {
    if (rom.count>=ROM_LIMIT || !check(4,FENCED) || !window_set(ROM_PAGE) ||
        !pro112_erom_word(rom.count,out)) return false;
    rom.loads++;
    rom.data[rom.count++]=*out;
    return *out!=UINT32_MAX;
}

/* Only find a complete, repeatable stream here. Decode component and
 * address relationships offline. Never treat payload 0xf as an end tag. */
static bool capture_rom(void) {
    unsigned cores=0;
    uint32_t w,extra;
    while (next_word(&w)) {
        if (w==15) {
            if (!cores) return false;
            for (unsigned i=0;i<rom.count;i++) {
                if (!check(4,FENCED) || !window_set(ROM_PAGE) ||
                    !pro112_erom_word(i,&extra)) return false;
                rom.loads++;
                if (extra!=rom.data[i]) return false;
            }
            return check(4,FENCED) && window_set(ROM_PAGE);
        }
        if ((w&15)==1) {
            if (++cores>32 || !next_word(&extra) || (extra&15)!=1) return false;
            continue;
        }
        if (!cores) return false;
        if ((w&15)==3) continue;
        if ((w&7)!=5) return false;
        if ((w&8) && !next_word(&extra)) return false;
        if ((w&0x30)==0x30) {
            if (!next_word(&extra)) return false;
            if ((extra&8) && !next_word(&extra)) return false;
        }
    }
    return false;
}

static void report_rom(void) {
    console_printf("pro112-erom: words=%u loads=%u match=%u writes=0 attach=0\n",
        (uint64_t)rom.count,(uint64_t)rom.loads,(uint64_t)rom.match);
    /* Four low-word-first dwords per row. The static tail is zero. */
    for (unsigned i=0;i<rom.count;i+=4)
        console_printf("pro112-erom-data: index=%u a=%x b=%x\n",(uint64_t)i,
            rom.data[i]|((uint64_t)rom.data[i+1]<<32),
            rom.data[i+2]|((uint64_t)rom.data[i+3]<<32));
}
