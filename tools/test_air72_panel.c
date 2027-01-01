/* Exercise the native dark handoff and backing, with PCI and the display
 * register file replaced by host memory. Source/link timing has a separate
 * device model in test_intel_bdw_edp.c. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pci.h>
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_edp_platform.h>

enum { DESK_PAGES=1484, DESK_BYTES=DESK_PAGES*4096, DESK_ORIGINAL=2,
       DESK_INVALIDATE=9, DESK_BOOT=11, DESK_GTT=14, DESK_PWM_CPU=20,
       DESK_MAPS=31, DESK_IMR=0x44404 };
#define NATIVE_DUMMY UINT64_C(0x8c001001)
static const uint32_t desk_pages[DESK_MAPS]={
    0x70000,0x71000,0x72000,0x60000,0x41000,0x43000,0x6f000,0x7f000,0x100000,0x101000,0x44000,
    0x800000,0x801000,0x802000,0x881000,0x882000,0x883000,0x884000,0x885000,0x886000,
    0x48000,0xc8000,0x42000,0x45000,0x46000,0x64000,0x65000,0x68000,0xc2000,0xc7000,0x130000
};
static struct pci_device host,gpu;
static struct { struct { struct { struct pci_device *gpu; } common; } adapter; } air_display={{{&gpu}}};
static struct { bool parked,bound,events,reset_plane; unsigned front,saved_front;
    struct { uint64_t epoch; } token; uint64_t frames; } desk;
static struct { bool blank_pending; uint32_t lit; } desk_pwm;
static struct { struct { uint64_t fence[32]; } sample[2]; } backing;
static uint64_t table[DESK_MAPS*512];
static unsigned command,fault;
static bool desk_s3=true;
static uintptr_t desk_va(unsigned i) { return (uintptr_t)&table[512*i]; }
static volatile uint64_t *desk_table(unsigned b) { return (void *)desk_va(DESK_GTT+3*b); }
static volatile uint32_t *desk_reg(unsigned i,unsigned reg) { return (void *)(desk_va(i)+(reg&4095)); }
static bool desk_alias(unsigned i) { return i<DESK_MAPS && !(fault==7 && i==18); }
static bool desk_writable(unsigned i) { return i<DESK_MAPS; }
static bool desk_guard(void) { return true; }
static bool scheduler_home_held(void) { return fault!=6; }
static bool desk_active(void) { return true; }
static bool desk_live(unsigned slot) { return slot==2; }
static bool desk_vector(bool bound) { return !bound; }
static uint64_t desk_clock(void) { return 1; }
static bool timer_delay_us(uint64_t us) { return us>0; }
static unsigned well_writes;
static void desk_fence(void) {
    *desk_reg(9,8)=0;
    volatile uint32_t *driver=desk_reg(23,BDW_EDP_WELL_DRIVER);
    if (*driver==BDW_EDP_WELL_REQUEST) {
        well_writes++;
        if (fault!=13) *driver|=BDW_EDP_WELL_ON;
    }
}
static void console_printf(const char *fmt,...) { (void)fmt; }
const struct pci_device *pci_device_at(uint64_t i) { return i?&gpu:&host; }
uint16_t pci_read_config16(const struct pci_device *p,uint8_t off) {
    assert(p==&gpu && off==4); return command;
}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t off) {
    if (off==0x50) return 0x2c1;
    if (p==&host) {
        if (!off) return 0x16048086;
        if (off==0xb0) return fault==5?0:0x8c000001;
        if (off==0xb4) return 0x8b800001;
        if (off==0xbc) return 0x90000001;
    }
    if (!off) return 0x16268086;
    if (off==0x10) return 0xc0000004;
    if (off==0x18) return 0xb000000c;
    if (off==0x5c) return 0x8c000001;
    return 0;
}
void pci_write_config16(const struct pci_device *p,uint8_t off,uint16_t value) {
    assert(p==&gpu && off==4 && value==7 && command==2);
    if (fault!=8) command=value;
}
#include "../kernel/src/drivers/intel_air72_s3.inc"

static bool dark(void) {
    command=2;
    if (fault!=1) {
        memset(table+8*512,0,4096);
        memset(table+11*512,0,9*4096);
    }
    if (fault==0 || fault==9 || fault==10) {
        *desk_reg(28,BDW_EDP_SOUTH_CHICKEN2)=fault==10?5:4;
        if (fault!=9) {
            *desk_reg(21,BDW_EDP_PWM_CONTROL)=0;
            *desk_reg(21,BDW_EDP_PWM_DATA)=0;
        }
    }
    if (fault==0 || fault==11 || fault==12) {
        *desk_reg(24,0x46100)=fault==11 ? 0x20000000 : 0xe0000000;
        *desk_reg(25,0x64000)=0x81;
        *desk_reg(25,0x64040)=fault==12 ? 0x80040000 : 0;
    }
    if (fault==2) desk_table(1)[DESK_PAGES-1]=0xdead001;
    if (fault==3) table[8*512+31]=1;
    if (fault==4) *desk_reg(2,0x180)=0x80000000;
    return true;
}

static void test_well(void) {
    volatile uint32_t *driver=desk_reg(23,BDW_EDP_WELL_DRIVER);
    const uint32_t owned=BDW_EDP_WELL_REQUEST|BDW_EDP_WELL_ON;
    const uint32_t states[]={0,BDW_EDP_WELL_ON,BDW_EDP_WELL_REQUEST,owned,owned|1,UINT32_MAX};
    command=7;
    desk.parked=desk_pwm.blank_pending=true;
    desk.front=DESK_ORIGINAL;
    desk.token.epoch=1;
    for (unsigned pass=0;pass<2;pass++) {
        for (unsigned i=0;i<sizeof states/sizeof states[0];i++) {
            memset(&panel_s3,0,sizeof panel_s3);
            if (pass) {
                panel_s3.step=8;
                panel_s3.image.backing=&desk;
                panel_s3.image.epoch=1;
                assert(!panel_begin(dark));
                panel_s3.complete=true;
                desk.token.epoch=2;
                assert(!panel_begin(dark));
                desk.token.epoch=1;
            }
            well_writes=0;
            *driver=states[i];
            assert(panel_begin(dark));
            bool expected=states[i]==(pass?owned:BDW_EDP_WELL_ON);
            assert(panel_request_well()==expected);
            assert(well_writes==(!pass && expected));
            assert(*driver==(expected?owned:states[i]));
            assert(!panel_begin(dark));
        }
    }
    memset(&panel_s3,0,sizeof panel_s3);
    fault=13;
    *driver=BDW_EDP_WELL_ON;
    assert(panel_begin(dark) && !panel_request_well() && !panel_begin(dark));
    puts("Air7,2 well: PASS initial request, retained request without rewrite, stale lease and failed readback");
}

int main(void) {
    test_well();
    for (unsigned i=0;i<=12;i++) {
        memset(&panel_s3,0,sizeof panel_s3);
        memset(table,0,sizeof table);
        fault=0;
        command=panel_s3.command=7;
        panel_s3.sleep=dark;
        desk.reset_plane=false;
        desk.parked=desk_pwm.blank_pending=true;
        desk.front=2;
        desk.token.epoch=1;
        backing.sample[1].fence[0]=table[8*512]=BDW_AIR_TILE_FENCE;
        for (unsigned n=0;n<DESK_PAGES;n++) {
            table[11*512+n]=NATIVE_DUMMY+4096ull*n;
            desk_table(0)[n]=desk_table(1)[n]=NATIVE_DUMMY;
        }
        *desk_reg(4,0)=0x80000000;
        *desk_reg(23,BDW_EDP_WELL_DRIVER)=0xc0000000;
        *desk_reg(28,BDW_EDP_SOUTH_CHICKEN2)=0x24;
        *desk_reg(21,BDW_EDP_PWM_CONTROL)=0xc0000000;
        *desk_reg(21,BDW_EDP_PWM_DATA)=panel_s3.image.pch_pwm_data=0xad90000;
        *desk_reg(29,BDW_EDP_PPS_ON_DELAYS)=BDW_EDP_PPS_ON_AIR72;
        *desk_reg(29,BDW_EDP_PPS_OFF_DELAYS)=BDW_EDP_PPS_OFF_AIR72;
        *desk_reg(29,BDW_EDP_PPS_DIVISOR)=BDW_EDP_PPS_DIV_AIR72;
        *desk_reg(10,DESK_IMR)=i==1?0x7fffffff:UINT32_MAX;
        panel_s3.image.epoch=1;
        panel_s3.image.ddi_lane_bits=0x10;
        panel_s3.image.backing=&desk;
        panel_s3.cycle.mask_live=0x7fffffff;
        assert(panel_backing(false,&panel_s3.image.backing_hash));
        fault=i;
        enum bdw_edp_dark_result result=panel_suspend(&panel_s3,&panel_s3.image);
        if (i<2) {
            assert(result==(i?BDW_EDP_DARK_UNCHANGED:BDW_EDP_DARK_S3_BUFFER_RESET));
            assert(panel_s3.reset.sampled && panel_s3.reset.vga==0x80000000);
            assert(panel_s3.light.complete && panel_s3.light.writes==(i?0u:5u));
            assert(*desk_reg(28,BDW_EDP_SOUTH_CHICKEN2)==0x24);
            assert(*desk_reg(21,BDW_EDP_PWM_CONTROL)==0xc0000000);
            assert(*desk_reg(21,BDW_EDP_PWM_DATA)==0xad90000);
            uint64_t hash;
            assert(command==7 && panel_backing(false,&hash) && hash==panel_s3.image.backing_hash);
        } else {
            assert(result==BDW_EDP_DARK_REFUSED);
            if (i==2) assert(panel_s3.reset.table==3 && panel_s3.reset.index==DESK_PAGES-1 &&
                             panel_s3.reset.observed==0xdead001);
            if (i==3) assert(panel_s3.reset.table==4 && panel_s3.reset.index==31);
            if (i==11 || i==12) assert(panel_s3.reset.sampled && panel_s3.reset.buffer==0x81);
            if (i==9 || i==10) assert(panel_s3.step==6 && !panel_s3.light.writes &&
                             *desk_reg(28,BDW_EDP_SOUTH_CHICKEN2)==(i==9?4u:5u));
            if (i!=6) assert(command==2);
            if (i!=6 && i!=8) assert(!table[11*512]);
        }
    }
    puts("Air7,2 panel: PASS PWM increment, lost and retained mappings, fence, late conflict, reader, stolen memory, owner, alias and command");
}
