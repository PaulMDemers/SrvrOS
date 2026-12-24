#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#define BAR_HOST_TEST
#include "../kernel/diagnostics/pro112_barmap.c"

#ifdef SRVROS_PRO112_CCCLOCK
enum { PASS_LOADS=10, VALUE_INDEX=7 };
#define SAMPLE_TAG "pro112-ccclock: pass=%u bar0=31e0 width=4 cap=58680001 ext=3 pmucap=10a22b11 ctl=01770381 status=0000002e "
#define SAMPLE_TIME " begin_us=%u end_us=%u"
#elif defined(SRVROS_PRO112_PMUSTAT)
enum { PASS_LOADS=9, VALUE_INDEX=6 };
#define SAMPLE_TAG "pro112-pmustat: pass=%u bar0=3608 width=4 cap=58680001 ext=3 pmucap=10a22b11 ctl=01770381 "
#elif defined(SRVROS_PRO112_PMUCTL)
enum { PASS_LOADS=8, VALUE_INDEX=5 };
#define SAMPLE_TAG "pro112-pmuctl: pass=%u bar0=3600 width=4 cap=58680001 ext=3 pmucap=10a22b11 "
#elif defined(SRVROS_PRO112_CHIPWORD)
enum { PASS_LOADS=5, VALUE_INDEX=2 };
#define SAMPLE_TAG "pro112-chipword: pass=%u bar0=3028 width=4 "
#endif

#ifndef SAMPLE_TIME
#define SAMPLE_TIME ""
#endif

enum fault { GOOD, NOT_HELD, ALIAS, CACHE, OCCUPIED, FIRST, SECOND, THIRD,
             LOST, BAD_LEAF, FOREIGN, LOST_TAG,
#ifdef SRVROS_PRO112_SELECTOR
             BAD_ID, BAD_ROM, MID_LOSS, LATE_LOSS,
#ifdef PRO112_FIXED_WORD
#ifdef SRVROS_PRO112_CCCLOCK
             ZERO_START, STUCK_FIRST, BACKWARD, STUCK_SECOND,
#endif
             NONZERO, ONES, DEAD_WORD, CHANGED_WORD, BAD_READ, BAD_LAST=BAD_READ+2*PASS_LOADS-1,
             LOST_AT, LOST_END=LOST_AT+2*PASS_LOADS,
#endif
#endif
#ifdef SRVROS_PRO112_CCINFO
             BAD_CAP, BUSY, DRIFT, NO_OPTIONAL, INFO_LOSS,
#endif
#ifdef SRVROS_PRO112_BOARDID
             PROFILE, OTP, SIG, FORMAT, SSID, SVID, BLANK, ERASED, CHANGED, CRC_DRIFT, DROPPED, LAST_BUSY,
#endif
#ifdef SRVROS_PRO112_SHADOWID
             PRODUCT_DRIFT, VENDOR_DRIFT, EMPTY_IDS,
#endif
#ifdef SRVROS_PRO112_D11STATE
             PROFILE, OTP, ASSERTED, DEAD, RESERVED, RESET_DRIFT, IO_DRIFT,
             LEAF_DRIFT, ACTIVE, END_BUSY, SECOND_BUSY, FINAL_BUSY,
#ifdef SRVROS_PRO112_D11CLOCK
             RELEASED, WRONG_IOST, CLOCK_DEAD, CLOCK_HIGH, CLOCK_DRIFT,
#endif
             DROP0, DROP_END=DROP0+2*D11_FIELDS,
#endif
             AFTER };
static enum fault fault;
#ifdef PRO112_FIXED_WORD
static unsigned samples;
#ifdef SRVROS_PRO112_CCCLOCK
static unsigned ticks;
uint64_t timer_monotonic_us(void) {
    unsigned n=ticks++;
    assert(n<4 && trial.loads==((n+1)/2)*PASS_LOADS);
    if (fault==ZERO_START && n==0) return 0;
    if (fault==BACKWARD && n==2) return 100;
    if ((fault==STUCK_FIRST && n==1) || (fault==STUCK_SECOND && n==3)) return 100+n-1;
    return 100+n;
}
#endif
#endif
#ifdef SRVROS_PRO112_D11STATE
static unsigned rows, headers, stops, partial;
#ifdef SRVROS_PRO112_D11CLOCK
static unsigned clocks;
#endif
#endif
#ifdef SRVROS_PRO112_SHADOWID
static unsigned data_rows;
static bool captured(void) {
    return fault==GOOD || fault==SSID || fault==SVID || fault==EMPTY_IDS;
}
#endif
static jmp_buf halted;
static struct air61_read_pass_result pass;
static uint64_t ram[5][512];
static unsigned allocated, freed, calls, flushes;
#if !defined(SRVROS_PRO112_EROM) && !defined(SRVROS_PRO112_PCIEPI)
static unsigned reports;
#endif
#ifdef SRVROS_PRO112_BOARDID
static uint16_t shadow_load(uint64_t va) {
#ifdef SRVROS_PRO112_FULLROM
    static const uint16_t image[234]={[0]=1,[2]=0x112,[3]=0x106b,[64]=0x634,[65]=0x2420,[233]=0xd50b};
    unsigned i=board.loads%234;
    assert(board.loads<468 && va==SLOT_BASE+0x3800+2*i);
    assert(board.guards==1+2*(board.loads/234) && !freed && flushes==520);
    if ((fault==SIG && i==64) || (fault==FORMAT && i==233) ||
        (fault==SSID && i==2) || (fault==SVID && i==3) ||
        (fault==CHANGED && board.loads==466)) return image[i]^1;
    if (fault==CRC_DRIFT && board.loads==467) return image[i]^0x100;
    if (fault==BLANK && !i) return 0;
    if (fault==ERASED && !i) return UINT16_MAX;
    return image[i];
#else
    static const unsigned offsets[]={0x3880,0x39d2,0x3804,0x3806,0x3882};
    static const uint16_t data[]={0x634,0xee0b,0x134,0x106b,0x7a01};
    unsigned i=board.loads%5;
    assert(board.loads<10 && va==SLOT_BASE+offsets[i] && board.guards==1+2*(board.loads/5));
    assert(flushes==520 && !freed && ram[1][7]==0x2002023);
#ifdef SRVROS_PRO112_SHADOWID
    if (fault==EMPTY_IDS && (i==2 || i==3)) return 0xffff;
    if ((fault==PRODUCT_DRIFT && board.loads==7) || (fault==VENDOR_DRIFT && board.loads==8))
        return data[i]^1;
#endif
    if (board.loads==6 && fault==CRC_DRIFT) return data[i]^0x100;
    if (i==4 && fault==BLANK) return 0;
    if ((i<4 && fault==SIG+i) || (fault==CHANGED && board.loads==9)) return data[i]^1;
    if (i==4 && fault==ERASED) return UINT16_MAX;
    return data[i];
#endif
}
#endif
static const uint64_t base=0x2000000;

#if defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
extern uint32_t test_erom_read(unsigned);
static uint32_t fixed_read(uint64_t va) {
    assert(flushes==520 && !freed && ram[1][7]==0x2002023);
    if (trial.loads==0) { assert(va==SLOT_BASE+0x3000); return 0x15034360; }
    if (trial.loads==1) { assert(va==SLOT_BASE+0x30fc); return 0x1810a000; }
#ifdef SRVROS_PRO112_PCIEPI
    assert(false); return UINT32_MAX;
#else
    assert(reading && va>=SLOT_BASE && va<SLOT_BASE+1024 && !(va&3));
    return test_erom_read((va-SLOT_BASE)/4);
#endif
}
#elif defined(SRVROS_PRO112_SELECTOR)
static uint32_t fixed_read(uint64_t va) {
    assert(flushes==520 && !freed && ram[1][7]==0x2002023);
#ifdef PRO112_FIXED_WORD
#ifdef SRVROS_PRO112_CCCLOCK
    static const unsigned order[]={0,0xfc,4,0xac,0x604,0x600,0x608,0x1e0,0xfc,0};
    static const uint32_t replies[]={0x15034360,0x1810a000,0x58680001,3,0x10a22b11,
                                     0x01770381,0x2e,0,0x1810a000,0x15034360};
#elif defined(SRVROS_PRO112_PMUSTAT)
    static const unsigned order[]={0,0xfc,4,0xac,0x604,0x600,0x608,0xfc,0};
    static const uint32_t replies[]={0x15034360,0x1810a000,0x58680001,3,0x10a22b11,0x01770381,0,0x1810a000,0x15034360};
#elif defined(SRVROS_PRO112_PMUCTL)
    static const unsigned order[]={0,0xfc,4,0xac,0x604,0x600,0xfc,0};
    static const uint32_t replies[]={0x15034360,0x1810a000,0x58680001,3,0x10a22b11,0,0x1810a000,0x15034360};
#else
    static const unsigned order[]={0,0xfc,0x28,0xfc,0};
    static const uint32_t replies[]={0x15034360,0x1810a000,0,0x1810a000,0x15034360};
#endif
    unsigned i=trial.loads;
    assert(i<2*PASS_LOADS && va==SLOT_BASE+0x3000+order[i%PASS_LOADS]);
    uint32_t reply=replies[i%PASS_LOADS];
    if (fault==BAD_READ+i || (fault==BAD_ID && !i) || (fault==BAD_ROM && i==1)) return reply^1;
    if (i%PASS_LOADS==VALUE_INDEX) {
        if (fault==NONZERO) return 0x12340100;
        if (fault==ONES) return UINT32_MAX;
        if (fault==DEAD_WORD) return 0xdeadbeef;
        if (fault==CHANGED_WORD && i==PASS_LOADS+VALUE_INDEX) return 1;
    }
    return reply;
#else
    if (!trial.loads) {
        assert(va==0xffffc001c0003000ull);
        return fault==BAD_ID ? 0xffffffff : 0x15034360;
    }
#ifdef SRVROS_PRO112_CCINFO
#ifdef SRVROS_PRO112_D11STATE
    if (trial.loads==12) {
#ifdef SRVROS_PRO112_D11CLOCK
        static const unsigned offsets[]={0x1804,0x1800,0x1500,0x1408,0x1804};
#else
        static const unsigned offsets[]={0x1804,0x1800,0x1500,0x1804};
#endif
        unsigned n=d11.loads;
        ram[3][1]|=0x20; /* Emulate CPU Accessed on the first wrapper read. */
        if (fault==LEAF_DRIFT && !n) ram[3][1]|=2;
        assert(n<2*D11_FIELDS && va==SLOT_BASE+offsets[n%D11_FIELDS]);
#ifdef SRVROS_PRO112_D11CLOCK
        if (n%5==1) return fault==RESERVED?2:!(fault==RELEASED || (fault==RESET_DRIFT && n==6));
        if (n%5==2) return fault==DEAD?UINT32_MAX:
            (fault==WRONG_IOST || (fault==IO_DRIFT && n==7))?0x1000:0x1008;
        if (n%5==3) {
            if (fault==CLOCK_DEAD) return 0xdead;
            if (fault==CLOCK_HIGH) return 0x10000;
            if (fault==CLOCK_DRIFT && n==8) return 1;
            return fault==ASSERTED?3:0;
        }
        return (fault==ACTIVE && !n) || (fault==END_BUSY && n==4) ||
               (fault==SECOND_BUSY && n==5) || (fault==FINAL_BUSY && n==9);
#else
        if (n%4==1) return fault==RESERVED?2:fault==ASSERTED || (fault==RESET_DRIFT && n==5);
        if (n%4==2) return fault==DEAD?UINT32_MAX:fault==IO_DRIFT && n==6?1:0x1000;
        return (fault==ACTIVE && !n) || (fault==END_BUSY && n==3) ||
               (fault==SECOND_BUSY && n==4) || (fault==FINAL_BUSY && n==7);
#endif
    }
#elif defined(SRVROS_PRO112_BOARDID)
    if (trial.loads==12) {
        assert(va==SLOT_BASE+0x3190 && board.guards<=4);
        return fault==LAST_BUSY && board.guards==4?0x80000023:0x23;
    }
#endif
    if (trial.loads>=2) {
        static const unsigned offsets[]={4,0x2c,0xac,0x604,0x190};
        unsigned i=(trial.loads-2)%(fault==NO_OPTIONAL?3:5);
        assert(va==SLOT_BASE+0x3000+offsets[i]);
#if defined(SRVROS_PRO112_BOARDID) || defined(SRVROS_PRO112_D11STATE)
        if (fault!=NO_OPTIONAL && fault!=BAD_CAP && fault!=BUSY && fault!=DRIFT) {
            static const unsigned profile[]={0x58680001,0xa4d,3,0x10a22b11,0x23};
            if (fault==PROFILE && i==1) return 1;
            if (fault==OTP && i==4) return 0x33;
            return profile[i];
        }
#endif
        if (!i) return fault==BAD_CAP?UINT32_MAX:fault==NO_OPTIONAL?0x10000000:0x50000000;
        if (i==2 && fault==NO_OPTIONAL) return 0x40;
        if (i==4 && fault==BUSY) return 0x80000001;
        return (fault==DRIFT && trial.loads==11)?7:3;
    }
#endif
    assert(trial.loads==1 && va==0xffffc001c00030fcull);
    return fault==BAD_ROM ? 0 : 0x1810a000;
#endif
}
#endif
static _Noreturn void stop(void) { longjmp(halted,1); }
static void invalidate(uint64_t va) {
    unsigned i=flushes%520;
    assert(va==0xffffc001c0000000ull+(i<8?i*4096:0x200000+(i-8)*4096));
    if (!flushes) {
        assert(ram[1][7]==(0x2002003|READ_A) && ram[2][0]==(0x2003003|READ_A) && ram[2][1]==0x2004003);
        for (unsigned j=0;j<512;j++) {
            if (j>=2) assert(!ram[2][j]);
#if defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
            if (!j) { assert(ram[3][0]==0x80000000a0600039ull); continue; }
#endif
#ifdef SRVROS_PRO112_D11STATE
            if (j==1) {
                assert(ram[3][1]==0x80000000a0601039ull);
                assert(ram[4][1]==0x80000000a0401019ull);
                continue;
            }
#endif
            assert(ram[3][j]==(j<8?0x80000000a0600019ull+j*4096+(j==3?READ_A:0):0));
            assert(ram[4][j]==0x80000000a0400019ull+j*4096);
        }
        if (fault==BAD_LEAF) ram[4][511]|=2;
        if (fault==FOREIGN) ram[1][7]=0x777003;
    }
    if (flushes>=520) assert(!ram[1][7]);
    flushes++;
}
#if !defined(SRVROS_PRO112_EROM) && !defined(SRVROS_PRO112_PCIEPI)
void console_printf(const char *fmt,...) {
    if (strstr(fmt,"pro112-cc:")) return;
#ifdef PRO112_FIXED_WORD
    if (!strcmp(fmt,SAMPLE_TAG "value=%x" SAMPLE_TIME " writes=0 attach=0\n")) {
        assert((fault==GOOD || fault==NONZERO) && freed==3 && !ram[1][7] && trial.loads==2*PASS_LOADS);
        va_list args;
        va_start(args,fmt);
        assert(va_arg(args,uint64_t)==samples++);
        assert(va_arg(args,uint64_t)==(fault==NONZERO?0x12340100:0));
#ifdef SRVROS_PRO112_CCCLOCK
        assert(ticks==4 && va_arg(args,uint64_t)==98+2*samples && va_arg(args,uint64_t)==99+2*samples);
#endif
        va_end(args);
        return;
    }
#endif
#ifdef SRVROS_PRO112_D11STATE
#ifdef SRVROS_PRO112_D11CLOCK
    if (strstr(fmt,"pro112-d11clock:")) {
        assert((fault==GOOD || fault==ASSERTED) && rows==2 && freed==3 && !ram[1][7]);
        va_list args;
        va_start(args,fmt);
        assert(va_arg(args,uint64_t)==clocks++);
        assert(va_arg(args,uint64_t)==(fault==ASSERTED?3u:0u));
        va_end(args);
        return;
    }
#endif
    if (strstr(fmt,"pro112-d11state")) {
        bool ok=fault==GOOD || fault==ASSERTED;
        va_list args;
        va_start(args,fmt);
        if (strstr(fmt,"-stop:")) {
            assert(!ok && headers==1 && !stops++ && !ram[1][7] && freed==3);
            const char *stage=va_arg(args,const char *);
            assert(!strcmp(stage,d11.stage));
            if (fault==ACTIVE) assert(!strcmp(stage,"value"));
            if (fault==LEAF_DRIFT) assert(!strcmp(stage,"leaves"));
            if (fault>=DROP0 && fault<=DROP_END) assert(!strcmp(stage,"controls"));
            assert(va_arg(args,uint64_t)==d11.loads);
        } else if (strstr(fmt,"-read:")) {
            assert(!ok && stops==1 && partial<d11.loads);
            assert(va_arg(args,uint64_t)==partial);
            assert(va_arg(args,uint64_t)==d11.sample[partial/D11_FIELDS][partial%D11_FIELDS]);
            partial++;
        } else if (strstr(fmt,"-data:")) {
            assert(ok && freed==3 && !ram[1][7] && headers==1);
            assert(va_arg(args,uint64_t)==rows++);
            assert(!va_arg(args,uint64_t));
#ifdef SRVROS_PRO112_D11CLOCK
            assert(va_arg(args,uint64_t)==1);
            assert(va_arg(args,uint64_t)==0x1008);
#else
            assert(va_arg(args,uint64_t)==(fault==ASSERTED));
            assert(va_arg(args,uint64_t)==0x1000);
#endif
            assert(!va_arg(args,uint64_t));
        } else {
            assert(!headers++ && va_arg(args,uint64_t)==ok);
            assert(va_arg(args,uint64_t)==d11.loads);
        }
        va_end(args);
        return;
    }
#endif
#ifdef SRVROS_PRO112_CCINFO
    if (strstr(fmt,"pro112-ccinfo:")) { assert(freed==3 && !ram[1][7]);return; }
#endif
#ifdef SRVROS_PRO112_BOARDID
#ifdef SRVROS_PRO112_SHADOWID
    if (strstr(fmt,"pro112-shadowid")) {
        va_list args;
        va_start(args,fmt);
        if (strstr(fmt,"-data:")) {
            assert(captured() && freed==3 && !ram[1][7]);
            assert(va_arg(args,uint64_t)==data_rows++);
            assert(va_arg(args,uint64_t)==(fault==EMPTY_IDS?0xffff:fault==SSID?0x135:0x134));
            assert(va_arg(args,uint64_t)==(fault==EMPTY_IDS?0xffff:fault==SVID?0x106a:0x106b));
            assert(va_arg(args,uint64_t)==0x7a01);
        } else {
            assert(va_arg(args,uint64_t)==captured());
            assert(va_arg(args,uint64_t)==board.guards);
            assert(va_arg(args,uint64_t)==board.loads);
        }
        va_end(args);
        return;
    }
#endif
#ifdef SRVROS_PRO112_FULLROM
    if (strstr(fmt,"pro112-fullrom:")) {
        va_list args;
        va_start(args,fmt);
        assert(va_arg(args,uint64_t)==(fault==GOOD));
        assert(va_arg(args,uint64_t)==result.verdict);
        assert(va_arg(args,uint64_t)==board.guards);
        assert(va_arg(args,uint64_t)==board.loads);
        assert(va_arg(args,uint64_t)==result.passes);
        assert(va_arg(args,uint64_t)==board.wiped);
        va_end(args);
        return;
    }
#else
    if (strstr(fmt,"pro112-boardid:")) {
        va_list args;
        va_start(args,fmt);
        assert(va_arg(args,uint64_t)==(fault==GOOD));
        assert(va_arg(args,uint64_t)==board.guards);
        assert(va_arg(args,uint64_t)==board.loads);
        for (unsigned i=0;i<2;i++) assert(va_arg(args,uint64_t)==(fault==GOOD?0x7a01:0));
        va_end(args);
        return;
    }
#endif
#endif
    assert(trial.attempted && !reports++);
    va_list ap;
    va_start(ap,fmt);
    for (unsigned i=0;i<7;i++) (void)va_arg(ap,uint64_t);
#ifdef SRVROS_PRO112_SHADOWID
    assert(va_arg(ap,uint64_t)==captured());
    assert(data_rows==(captured()?2u:0u));
    data_rows=0;
#else
    assert(va_arg(ap,uint64_t)==(fault==GOOD
#ifdef PRO112_FIXED_WORD
        || fault==NONZERO
#endif
#ifdef SRVROS_PRO112_D11STATE
        || fault==ASSERTED
#elif defined(SRVROS_PRO112_CCINFO) && !defined(SRVROS_PRO112_BOARDID)
        || fault==NO_OPTIONAL
#endif
    ));
#endif
    va_end(ap);
}
bool pro112_fence_held(void) {
#ifdef PRO112_FIXED_WORD
    if (fault>=LOST_AT && fault<=LOST_END && trial.loads==fault-LOST_AT && ram[1][7]) return false;
#endif
#ifdef SRVROS_PRO112_D11STATE
    if (fault>=DROP0 && fault<=DROP_END && trial.loads==12 && d11.loads==fault-DROP0) return false;
#endif
#ifdef SRVROS_PRO112_CCINFO
#ifdef SRVROS_PRO112_BOARDID
    if (fault==DROPPED && board.loads==3) return false;
#endif
    if (fault==INFO_LOSS && trial.loads==4) return false;
#endif
#ifdef SRVROS_PRO112_SELECTOR
    if ((fault==MID_LOSS && trial.loads==1) || (fault==LATE_LOSS && trial.loads==2)) return false;
#endif
    return fault!=NOT_HELD && !(fault==LOST && ram[1][7]) && !(fault==AFTER && freed);
}
#endif
bool air61_sample_cache1(struct air61_sample_admission *a) {
    a->cache.cpu.physical_bits=39; a->cache.cpu.cr0=0x10000; a->efer=0x800;
    return true;
}
bool x86_cache_range(const struct x86_cache_snapshot *s,uint64_t pa,uint32_t n,unsigned idx,
                     unsigned *m,unsigned *p,unsigned *e,unsigned *checks) {
    assert(s && idx==3 && ((pa==0xa0600000 && n==8)||(pa==0xa0400000 && n==512)));
    *m=*p=0; *e=fault==CACHE && n==512; *checks=1;
    return true;
}
#if !defined(SRVROS_PRO112_EROM) && !defined(SRVROS_PRO112_PCIEPI)
const struct air61_read_pass_result *vmm_air61_read_window_pass(unsigned i) {
    assert(i==1); return &pass;
}
#endif
uint64_t vmm_kernel_address_space(void) {return base;}
#if !defined(SRVROS_PRO112_EROM) && !defined(SRVROS_PRO112_PCIEPI)
bool vmm_diagnostic_sole_kernel_root(uint64_t r) {return r==base;}
#endif
bool vmm_diagnostic_kernel_physical_unmapped(uint64_t r,const struct vmm_physical_span *b,
 unsigned n,unsigned bits,const struct vmm_alias_ram *ranges,unsigned count,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
    assert(r==base && n==2 && b==bars && bits==39 && ranges && count==1 && out && d);
    assert(!ram[1][7]);
    calls++;
    return fault!=ALIAS;
}
void *pmm_phys_to_virt(uint64_t pa) {
    assert(pa>=base && pa<base+sizeof ram && !(pa&4095));
    return ram[(pa-base)/4096];
}
uint64_t pmm_alloc_frames_above_tagged(uint64_t n,uint64_t min,enum pmm_frame_tag tag) {
    assert(n==1 && min==base && tag==PMM_FRAME_PAGE_TABLE && allocated<3);
    if ((unsigned)fault==FIRST+allocated) return 0;
    return base+4096*(2+allocated++);
}
bool pmm_frame_has_tag(uint64_t pa,enum pmm_frame_tag tag) {
    if (fault==LOST_TAG && flushes==1040) return false;
    return tag==(pa<base+4096*(2+allocated-freed)?PMM_FRAME_PAGE_TABLE:PMM_FRAME_FREE);
}
void pmm_free_frame(uint64_t pa) {
    assert(!ram[1][7] && pa==base+4096*(1+allocated-freed));
    for (unsigned j=0;j<512;j++) assert(!ram[(pa-base)/4096][j]);
    freed++;
}
#if defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
bool test_erom_map(struct air61_read_pass_result *p) {
    struct limine_memmap_entry range={.base=base,.length=sizeof ram,.type=LIMINE_MEMMAP_USABLE};
    struct limine_memmap_entry *entry=&range;
    struct limine_memmap_response map={.entry_count=1,.entries=&entry};
    memset(&trial,0,sizeof trial);
    memset(ram,0,sizeof ram);
    allocated=freed=flushes=calls=0;
#ifdef SRVROS_PRO112_PCIEPI
    pi_loads=0;
    uint16_t word;
    assert(!pro112_pi_load(&word));
#else
    rom_loads=0;
    uint32_t v;
    assert(!pro112_erom_word(0,&v));
#endif
    pass=*p;
    pass.evidence.retired=true;
    pass.window.pdpt=base+4096;
    ram[0][384]=pass.evidence.root_retired[384]=pass.window.pdpt|0x23;
    *p=pass;
    pro112_barmap_once(&map);
    pro112_barmap_once(&map);
#ifdef SRVROS_PRO112_PCIEPI
    assert(!pro112_pi_load(&word));
#else
    assert(!pro112_erom_word(0,&v));
#endif
    assert(trial.removed && trial.absent && !ram[1][7] && flushes==1040 && freed==3);
    return trial.verified;
}
#else
int main(void) {
    struct limine_memmap_entry range={.base=base,.length=sizeof ram,.type=LIMINE_MEMMAP_USABLE};
    struct limine_memmap_entry *entry=&range;
    struct limine_memmap_response map={.entry_count=1,.entries=&entry};
    for (fault=GOOD;fault<=AFTER;fault++) {
#ifdef SRVROS_PRO112_BOARDID
        memset(&board,0,sizeof board);
#ifdef SRVROS_PRO112_FULLROM
        memset(&result,0,sizeof result);
#endif
#endif
#ifdef SRVROS_PRO112_D11STATE
        memset(&d11,0,sizeof d11);
        rows=headers=stops=partial=0;
#ifdef SRVROS_PRO112_D11CLOCK
        clocks=0;
#endif
#endif
        memset(&trial,0,sizeof trial);
        memset(ram,0,sizeof ram);
        memset(&pass,0,sizeof pass);
        allocated=freed=flushes=calls=reports=0;
#ifdef PRO112_FIXED_WORD
        samples=0;
#ifdef SRVROS_PRO112_CCCLOCK
        ticks=0;
#endif
#endif
        pass.evidence.retired=true;
        pass.window.pdpt=base+4096;
        ram[0][384]=pass.evidence.root_retired[384]=pass.window.pdpt|0x23;
        if (fault==OCCUPIED) ram[1][7]=3;
        if (setjmp(halted)) {
            assert((fault==FOREIGN || fault==LOST_TAG) && !freed);
            if (fault==FOREIGN) assert(ram[1][7]==0x777003);
            continue;
        }
        pro112_barmap_once(&map);
        pro112_barmap_once(&map);
        assert(reports==1);
#ifdef PRO112_FIXED_WORD
        assert(samples==((fault==GOOD || fault==NONZERO)?2u:0u));
#endif
#ifdef SRVROS_PRO112_D11STATE
#ifdef SRVROS_PRO112_D11CLOCK
        assert(clocks==rows);
#endif
        assert(partial==(rows?0:d11.loads));
        assert(stops==(!rows && d11.stage!=NULL));
        assert(headers==1 && rows==((fault==GOOD || fault==ASSERTED)?2u:0u));
        if (fault>=DROP0 && fault<=DROP_END) assert(d11.loads==fault-DROP0);
        else if (fault==GOOD || fault==ASSERTED || fault==AFTER) assert(d11.loads==2*D11_FIELDS);
#ifdef SRVROS_PRO112_D11CLOCK
        else if (fault>=DEAD && fault<=CLOCK_DRIFT) {
            static const unsigned counts[]={3,2,7,8,1,1,5,6,10,2,3,4,4,9};
#else
        else if (fault>=DEAD && fault<=FINAL_BUSY) {
            static const unsigned counts[]={3,2,6,7,1,1,4,5,8};
#endif
            assert(d11.loads==counts[fault-DEAD]);
        } else assert(!d11.loads);
#endif
#ifdef SRVROS_PRO112_BOARDID
#ifdef SRVROS_PRO112_FULLROM
        if (fault==DROPPED) assert(board.loads==3 && result.verdict==R11_INCOMPLETE);
        else if (fault>=SIG && fault<=ERASED) assert(board.loads==234 && !result.passes);
        else if (fault>=CHANGED || fault==GOOD) assert(board.loads==468 && board.guards==4);
        else assert(!board.loads);
        if (board.loads) assert(board.wiped && board.loads==result.loads);
        if (fault==LAST_BUSY) assert(result.verdict==R11_GUARD);
        if (fault==CRC_DRIFT || fault==CHANGED) assert(result.verdict==R11_CHECKSUM);
        if (fault==GOOD) assert(result.verdict==R11_VALID && result.passes==2);
#else
#ifdef SRVROS_PRO112_SHADOWID
        if (captured()) assert(board.loads==10 && board.guards==4);
        else if (fault==PRODUCT_DRIFT || fault==VENDOR_DRIFT) assert(board.loads==(fault==PRODUCT_DRIFT?8u:9u));
        else
#endif
        if (fault>=SIG && fault<=BLANK) assert(board.loads==1u+fault-SIG);
        else if (fault==ERASED) assert(board.loads==5);
        else if (fault==CRC_DRIFT) assert(board.loads==7);
        else if (fault==DROPPED) assert(board.loads==3);
        else if (fault==GOOD || fault==CHANGED || fault==LAST_BUSY || fault==AFTER) assert(board.loads==10);
        else assert(!board.loads);
#endif
#endif
        if (fault==NOT_HELD) assert(!calls && !allocated);
        assert(fault!=FOREIGN && fault!=LOST_TAG && allocated==freed);
        assert(ram[1][7]==(fault==OCCUPIED?3:0));
#ifdef SRVROS_PRO112_SELECTOR
        if (fault==BAD_ID || fault==MID_LOSS) assert(trial.loads==1);
        else if (fault==BAD_ROM || fault==LATE_LOSS) assert(trial.loads==2);
#ifdef SRVROS_PRO112_CCINFO
        else if (fault==BAD_CAP) assert(trial.loads==3);
        else if (fault==BUSY) assert(trial.loads==7);
        else if (fault==NO_OPTIONAL) assert(trial.loads==8);
        else if (fault==INFO_LOSS) assert(trial.loads==4);
#if defined(SRVROS_PRO112_BOARDID) || defined(SRVROS_PRO112_D11STATE)
        else if (fault>=PROFILE) assert(trial.loads==12);
#endif
        else if (fault==GOOD || fault==AFTER || fault==DRIFT) assert(trial.loads==12);
#elif defined(PRO112_FIXED_WORD)
#ifdef SRVROS_PRO112_CCCLOCK
        else if (fault==STUCK_FIRST || fault==BACKWARD) assert(trial.loads==PASS_LOADS);
        else if (fault==STUCK_SECOND) assert(trial.loads==2*PASS_LOADS);
#endif
        else if (fault>=LOST_AT && fault<=LOST_END) assert(trial.loads==fault-LOST_AT);
        else if (fault>=BAD_READ && fault<=BAD_LAST) {
            unsigned i=fault-BAD_READ;
            assert(trial.loads==(i%PASS_LOADS==VALUE_INDEX?2*PASS_LOADS:i+1));
        }
        else if (fault==DEAD_WORD || fault==ONES) assert(trial.loads==PASS_LOADS);
        else if (fault==GOOD || fault==AFTER || fault==NONZERO || fault==CHANGED_WORD)
            assert(trial.loads==2*PASS_LOADS);
#else
        else if (fault==GOOD || fault==AFTER) assert(trial.loads==2);
#endif
        else assert(!trial.loads);
#else
        assert(!trial.loads);
#endif
        if (fault==GOOD || fault==LOST || fault==BAD_LEAF || fault>LOST_TAG)
            assert(flushes==1040 && freed==3 && calls>=2);
        else assert(!flushes);
    }
    puts("BAR map host tests passed");
}
#endif
