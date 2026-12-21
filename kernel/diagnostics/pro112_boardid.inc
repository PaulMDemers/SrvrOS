/* Fixed ChipCommon shadow. Word indices per Broadcom bcmsrom_fmt.h.
 * No addresses or lengths supplied by the device. No serial commands. */
#ifdef BAR_HOST_TEST
static uint16_t shadow_load(uint64_t address);
#else
static inline uint16_t shadow_load(uint64_t address) {
    __asm__ volatile("lfence" ::: "memory");
    return *(const volatile uint16_t *)(uintptr_t)address;
}
#endif

static bool board_profile(void) {
    static const uint32_t expected[]={0x58680001,0xa4d,3,0x10a22b11,0x23};
    if (trial.loads!=12) return false;
    for (unsigned i=0;i<5;i++)
        if (info[0][i]!=expected[i] || info[1][i]!=expected[i]) return false;
    return true;
}

#ifdef SRVROS_PRO112_FULLROM
#include "pro112_fullrom.inc"
#else
static struct {
    uint16_t rev[2], format;
#ifdef SRVROS_PRO112_SHADOWID
    uint16_t ids[2][2];
#endif
    unsigned loads, guards;
} board;

static bool shadow_guard(uint64_t link) {
    if (!controls() || !parents(link) || !exact()) return false;
    board.guards++;
    return fixed_read(SLOT_BASE+0x3190)==0x23;
}

static bool board_identity(uint64_t link) {
    static const uint8_t words[]={64,233,2,3,65};
    static const uint16_t match[]={0x0634,11,0x0134,0x106b};
    if (board.loads || board.guards || !board_profile()) return false;
    for (unsigned pass=0;pass<2;pass++) {
        if (!shadow_guard(link)) return false;
        for (unsigned i=0;i<5;i++) {
            if (!controls() || !parents(link) || !exact()) return false;
            uint16_t v=shadow_load(SLOT_BASE+0x3800+2ull*words[i]);
            board.loads++;
            if (i==1) {
                if (pass && v!=board.format) return false;
                board.format=v;
                v &= 0xff; /* Check stability, no full-image CRC claim. */
            }
#ifdef SRVROS_PRO112_SHADOWID
            /* The fixed PCI identity was already checked by the fence.
             * Observe the independent SPROM fields, never grant admission. */
            if (i==2 || i==3) {
                if (pass && v!=board.ids[0][i-2]) return false;
                board.ids[pass][i-2]=v;
                continue;
            }
#endif
            if (i<4) {
                if (v!=match[i]) return false;
            } else {
                if (!v || v==0xffff || (pass && v!=board.rev[0])) return false;
                board.rev[pass]=v;
            }
        }
        if (!shadow_guard(link)) return false;
    }
    return controls() && parents(link) && exact();
}
#endif
