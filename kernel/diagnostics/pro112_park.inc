/* Private Pro11,2 handoff. Like Air6,1, never restart a firmware ring.
 * The only engine store clears VALID and preserves the 64 KiB size. */
static struct {
    unsigned verified, backing, pre;
    uint32_t control, fifo[3];
    const char *gate;
} park112={.gate="entry"};

static bool park_pages112(void) {
    if (wake_pages112[6]!=0x22000 || wake_pages112[9]!=0x20f000) return false;
    if (!wake_identity112() || !wake_route112(wake_owner112)) return false;
    for (unsigned i=0;i<COUNT(wake_pages112);i++) if (!wake_mapping112(i)) return false;
    /* Recheck all 16 live PTEs against the full two-pass alias census. */
    for (unsigned i=0x3ef0;i<0x3f00;i++) {
#ifdef PRO112_HOST
        extern uint32_t pro112_test_park_entry(unsigned);
        uint32_t v=pro112_test_park_entry(i);
#else
        uint32_t v=*(volatile const uint32_t *)(WAKE112_VA+9*4096+4*(i%1024));
#endif
        if (v!=entries112[i] || v!=STOLEN+4096*i+1) return false;
    }
    if (park112.backing<3) park112.backing++;
    return true;
}

static bool park_check112(struct hsw_wake_result *r,const struct hsw_wake_io *io,unsigned phase) {
    park112.gate="route-backing";
    if (!park_pages112()) return false;
    park112.gate="resample";
    uint32_t ctl=phase ? 0xf000u : 0xf001u;
    for (unsigned j=0;j<HSW_WORDS;j++) {
        if (!hsw_wake_held(r,io)) return false;
        unsigned offset=j<16 ? hsw_engines[j/4]+0x30+4*(j%4) : hsw_extra[j-16];
        uint32_t word=io->read(offset);
        if (j==23) {
            if (word==UINT32_MAX || (word&127)<=20) return false;
            if (phase<3) park112.fifo[phase]=word;
        } else if (word!=(j==15 ? ctl : r->words[0][j])) return false;
    }
    park112.gate="final";
    uint32_t pos=r->words[0][12];
    return hsw_wake_held(r,io) && io->read(0x2209c)==0x200 &&
        io->read(0x22030)==pos && io->read(0x22034)==pos && io->read(0x22074)==pos &&
        io->read(0x2203c)==ctl && hsw_wake_held(r,io);
}

#ifdef SRVROS_PRO112_REHEARSE
#include "pro112_rehearse.inc"
#endif
static bool hsw_park(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
    park112.gate="profile";
    if (park_attempts || !bcs_expected112(r->words[0]) || !park_check112(r,io,0)) return false;
    park112.pre=1;
    park112.gate="posting";
    park_attempts=1;
#ifdef PRO112_HOST
    extern void pro112_test_disable(uint32_t);
    pro112_test_disable(0xf000u);
#else
    *(volatile uint32_t *)(WAKE112_VA+6*4096+0x3c)=0xf000u;
#endif
    if (!hsw_wake_held(r,io)) return false;
    park112.control=io->read(0x2203c);
    if (park112.control!=0xf000) return false;
    for (;park112.verified<2;park112.verified++)
        if (!park_check112(r,io,park112.verified+1)) return false;
#ifdef SRVROS_PRO112_REHEARSE
    if (!rh112_run(r,io)) return false;
#endif
    park112.gate="verified";
    return true;
}

static void park_report112(void) {
    console_printf("pro112-park: v=1 gate=%s backing=%u pre=%u attempts=%u control=%x verified=%u fifo0=%x fifo1=%x fifo2=%x restores=0 ownership=0\n",
        park112.gate,(uint64_t)park112.backing,(uint64_t)park112.pre,(uint64_t)park_attempts,
        (uint64_t)park112.control,(uint64_t)park112.verified,(uint64_t)park112.fifo[0],
        (uint64_t)park112.fifo[1],(uint64_t)park112.fifo[2]);
}
