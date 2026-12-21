#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <inttypes.h>
#include "../kernel/diagnostics/pro112_aer.c"
#ifdef SRVROS_PRO112_AERLOG
#include <stdlib.h>
#define PRO112_HANDOFF_TEST
static bool hf_quiet(void) { return false; }
static uint32_t inl(unsigned port_id) { (void)port_id; abort(); }
static void outl(unsigned port_id,uint32_t value) { (void)port_id; (void)value; abort(); }
#endif
#include "../kernel/diagnostics/pro112_fence.c"

static const char args[] = "srvros.storage=ram srvros.workspace-volume=12345678 srvros.trackpad=gestures "
                           "srvros.desktop=retina-trial srvros.desktop-release=0123456789abcdef";
static struct pci_device devices[] = {{.device=28,.function=2},{.bus=2},{.bus=2}};
static unsigned count, stores, pending;
static bool ignored, stopped, emit, late;
static uint64_t now;
static struct air61_read_series_result series;
static struct air61_read_pass_result passes[2];
static uint32_t rp[64] = {
    [0]=0x8c148086,[1]=0x100007,[2]=0x060400d5,[6]=0x20200,[8]=0xa060a040,
    [16]=0x1428010,[18]=0x11000e,[20]=0x70110043
};
#ifdef SRVROS_PRO112_D11CLOCK
static uint32_t observed=0x11000e;
uint32_t pro112_wlan_rp03_device(void) { return observed; }
#endif
static uint32_t ep[64] = {
    [0]=0x43a014e4,[1]=0x8100006,[2]=0x02800003,[4]=0xa0600004,[6]=0xa0400004,
    [11]=0x0134106b,[13]=0x48,[18]=0xfe035801,[19]=0x4108,[22]=0x806805,
    [26]=0x44ac09,[43]=0x20010,[45]=0x123c10,[47]=0x10110143
};
static uint32_t ext[] = {0x13c10001,0x8000,0,0x62030,0x2000,0x2000,0xaf};
#ifdef SRVROS_PRO112_AERLOG
#include "test_pro112_aerlog.inc"
#endif
#ifdef PRO112_SWITCH_HOST_TEST
enum injection { NORMAL, IGNORE, BAD_READ, FOREIGN, CHANGED, ERROR_FLAG,
                 IDENTITY_LOST, MASTER_ON, STUCK, DRIFT, NO_DELAY };
static enum injection fault;
static unsigned switches;
static bool bad_read;
void pci_write_config32(const struct pci_device *d,uint8_t off,uint32_t v) {
    assert(d==devices+1 && off==0x80 && ep[1]==0x08100402 && stores==1);
    assert(switches<2 && ep[0]==0x43a014e4);
    if (!switches++) {
        assert(ep[32]==0x18001000 && v==TARGET_PAGE);
        if (fault!=IGNORE) ep[32]=v;
        if (fault==BAD_READ) bad_read=true;
        if (fault==FOREIGN) ep[32]=0x18002000;
        if (fault==CHANGED) ep[28]=0;
        if (fault==ERROR_FLAG) ext[1]|=1;
        if (fault==IDENTITY_LOST) ep[0]=UINT32_MAX;
        if (fault==MASTER_ON) ep[1]|=4;
    } else {
        assert(ep[32]==TARGET_PAGE && v==0x18001000);
        if (fault!=STUCK) ep[32]=v;
    }
}
#endif
uint64_t pci_device_count(void) { return count; }
const struct pci_device *pci_device_at(uint64_t i) { return devices+i; }
uint32_t pci_read_config32(const struct pci_device *d,uint8_t off) {
    assert(!(off&3));
#ifdef PRO112_SWITCH_HOST_TEST
    if (d==devices+1 && off==0x80 && bad_read) { bad_read=false; return UINT32_MAX; }
#endif
#ifdef SRVROS_PRO112_AERLOG
    if (tracing && inject(d,off)) return corrupt ? ((d->bus ? ep : rp)[off/4]^1) : UINT32_MAX;
#endif
    return (d->bus ? ep : rp)[off/4];
}
uint16_t pci_read_config16(const struct pci_device *d,uint8_t off) {
    assert(d == devices+1 && (off == 4 || off == 0xb6));
    if (off == 4) return ep[1];
    if (stores && pending) { pending--; return 0x32; }
    return ep[45] >> 16;
}
bool pci_read_extended_config32(const struct pci_device *d,uint16_t off,uint32_t *out) {
#ifdef SRVROS_PRO112_AERLOG
    if (tracing) {
        bool bad=inject(d,off);
        if (bad && !corrupt) return false;
        *out=(off>=284 ? words[(off-284)/4] : ext[(off-256)/4]) ^ (unsigned)bad;
        return true;
    }
#endif
    assert(off>=256 && off<=280 && !(off&3));
    *out = d->bus ? ext[(off-256)/4] : 0;
    return true;
}
void pci_write_config16(const struct pci_device *d,uint8_t off,uint16_t v) {
    assert(d==devices+1 && off==4 && v==0x402 && ep[1]==0x08100006 && !stores);
    stores++;
    if (!ignored) ep[1]=(ep[1]&0xffff0000)|v;
}
bool timer_reference_ready(void) { return true; }
bool timer_delay_us(uint64_t us) {
    assert(us==10 || us==20000);
#ifdef PRO112_SWITCH_HOST_TEST
    if (switches==2 && fault==DRIFT) ep[32]=0x18002000;
    if (switches==2 && fault==NO_DELAY) return false;
#endif
    now+=us;
    if (late) ep[1] |= 4;
    return !stopped;
}
uint64_t timer_monotonic_us(void) { return ++now; }
bool vmm_diagnostic_sole_kernel_root(uint64_t root) { return root==series.root; }
const struct air61_read_series_result *vmm_air61_read_window_result(void) { return &series; }
const struct air61_read_pass_result *vmm_air61_read_window_pass(unsigned i) { return &passes[i]; }
void console_printf(const char *fmt, ...) {
#ifdef SRVROS_PRO112_AERLOG
    note_log(fmt);
#endif
    if (!emit) return;
    va_list args;
    va_start(args, fmt);
    while (*fmt) {
        if (*fmt != '%') putchar(*fmt);
        else {
            fmt++;
            assert(*fmt == 'x' || *fmt == 'u');
            printf(*fmt == 'x' ? "0x%016" PRIx64 : "%" PRIu64, va_arg(args, uint64_t));
        }
        fmt++;
    }
    va_end(args);
}
static void reset(void) {
#ifdef PRO112_SWITCH_HOST_TEST
    memset(&sw,0,sizeof sw);
    switches=0; fault=NORMAL; bad_read=false;
    ep[0]=0x43a014e4; ep[32]=0x18001000; ep[28]=0x18101000;
    ep[29]=ep[30]=ep[33]=0;
#endif
    attempted=passed=ignored=stopped=late=false;
    card=port=NULL;
    stores=writes=polls=pending=0;
    count=2;
    ep[1]=0x08100006;
    ep[45]=0x123c10;
    ext[1]=0x8000;
    series=(struct air61_read_series_result){.root=4096,.state=AIR61_READ_COMPLETE,.retired=2};
    for (unsigned i=0; i<2; i++) {
        memset(&passes[i],0,sizeof passes[i]);
        passes[i].window.state=AIR61_WINDOW_RETIRED;
        passes[i].window.frees=2;
        passes[i].attempts=passes[i].reads=12;
        passes[i].evidence.pt[80]=0x80000000fed91039ull;
        uint32_t v[]={0x41000000,16,0xd20080,0x20660462,0xd20080,0,0xf010da,0,0,0x12345000,0,0x41000000};
        memcpy(passes[i].values,v,sizeof v);
    }
    pro112_aer_capture(false);
    pro112_aer_capture(true);
}
#ifdef SRVROS_PRO112_AERLOG
#include "test_pro112_aerlog_main.inc"
#elif defined(SRVROS_PRO112_EROM)
#include "test_pro112_erom.inc"
#elif defined(SRVROS_PRO112_PCIEPI)
#include "test_pro112_pciepi.inc"
#else
static void trial(bool success,unsigned expected) {
    pro112_fence_once(true,args);
    assert(passed==success && stores==expected);
    pro112_fence_once(true,args);
    pro112_fence_exit();
    assert(stores==expected && writes==expected);
#ifdef PRO112_SWITCH_HOST_TEST
    assert(switches==(success?2u:0u) && sw.ok==success);
#endif
}
int main(int argc,char **argv) {
    reset();
#ifdef PRO112_SWITCH_HOST_TEST
    if (argc==1) {
        for (unsigned i=0;i<5;i++) {
            reset();
            ep[(unsigned[]){32,28,29,30,33}[i]]^=4096;
            trial(false,0);
        }
        for (unsigned i=IGNORE;i<=NO_DELAY;i++) {
            reset(); fault=i;
            pro112_fence_once(true,args);
            pro112_fence_once(true,args);
            assert(!sw.ok && passed && stores==1);
            assert(switches==((i==IGNORE || i==FOREIGN || i==IDENTITY_LOST || i==MASTER_ON)?1u:2u));
            if (i==BAD_READ || i==CHANGED || i==ERROR_FLAG || i==NO_DELAY) assert(ep[32]==D11_PAGE);
            if (i==FOREIGN || i==DRIFT) assert(ep[32]==0x18002000);
            if (i==STUCK || i==MASTER_ON || i==IDENTITY_LOST) assert(ep[32]==ROM_PAGE);
        }
        reset();
    }
#endif
#ifdef SRVROS_PRO112_BOARDID
    trial(false,0); /* aligned but unexpected selector pair */
    ep[32]=0x18001000; ep[28]=0x18101000;
    reset();
#endif
#ifdef SRVROS_PRO112_D11CLOCK
    for (unsigned i=0;i<2;i++) {
        observed=rp[18]=0x10000e | (i<<16);
        reset(); trial(true,1);
        reset(); samples[0][0].device^=1u<<16; trial(false,0);
        reset(); samples[1][0].device^=1u<<16; trial(false,0);
        reset(); observed^=1u<<16; trial(false,0); observed=rp[18];
        reset(); rp[18]^=1u<<16; trial(false,0); rp[18]=observed;
        reset(); pro112_fence_once(true,args); assert(pro112_fence_held());
        rp[18]^=1u<<16;
        assert(!pro112_fence_held() && stores==1);
        rp[18]=observed;
    }
    for (unsigned i=0;i<32;i++) if (i!=16) {
        observed=rp[18]=0x11000e^(1u<<i);
        reset(); trial(false,0);
    }
    observed=rp[18]=0x11000e;
    reset();
#else
    rp[18]=0x10000e; reset(); trial(false,0);
    rp[18]=0x11000e; reset();
#endif
    if (argc==2) {
        emit=true;
        pro112_fence_once(true,args);
#ifdef PRO112_SWITCH_HOST_TEST
        if (!strcmp(argv[1],"drift")) ep[32]=0x18002000;
#endif
        if (!strcmp(argv[1],"lost")) ep[1]|=4;
        pro112_fence_exit();
        return 0;
    }
#ifdef SRVROS_PRO112_SELECTOR
    ep[0x80/4]=0x18001000;
    ep[0x70/4]=0x18101000;
    static const unsigned offsets[]={0x80,0x70,0x74,0x78,0x84};
    for (unsigned i=0;i<5;i++) {
        unsigned at=offsets[i]/4,save=ep[at];
        reset(); ep[at]=UINT32_MAX; trial(false,0);
        reset(); ep[at]=save; pro112_fence_once(true,args);
        assert(pro112_fence_held());
        ep[at]^=4096;
        assert(!pro112_fence_held() && stores==1);
        ep[at]=save;
    }
    reset(); ep[0x80/4]|=4; trial(false,0); ep[0x80/4]&=~4u;
    reset();
#endif
    trial(true,1);
    assert(polls==1 && ep[1]==0x08100402);
    reset(); pending=999; trial(true,1); assert(polls==1000);
    reset(); pending=1000; trial(false,1); assert(polls==1000);
    reset(); ignored=true; trial(false,1);
    reset(); stopped=true; trial(false,1);
    reset(); late=true; trial(false,1);
    reset(); count=3; trial(false,0);
    reset(); series.retired=1; trial(false,0);
    reset(); passes[1].values[0]|=0x80000000; trial(false,0);
    reset(); passes[0].evidence.pt[80]^=4096; trial(false,0);
    reset(); samples[0][1].ce=0; trial(false,0);
    reset(); ext[1]=0; trial(false,0);
    reset(); ep[1]|=0x400; trial(false,0);
    reset(); ep[45]|=0x200000; trial(false,0);
    reset(); ep[11]=0x0117106b; trial(false,0); ep[11]=0x0134106b;
    reset(); pro112_fence_once(true,"srvros.storage=ram"); trial(false,0);
    reset(); pro112_fence_once(false,args); trial(false,0);
    puts("Pro11,2 fence: admission, 16-bit store, timeout, delayed drift and no retry passed");
}
#endif
