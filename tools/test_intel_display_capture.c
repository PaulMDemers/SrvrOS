#include "../kernel/src/drivers/pro121_display.h"
#include <srvros/intel_display_capture.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct fake {
    struct intel_capture_identity id;
    unsigned identities,maps,unmaps,reads,clocks,timing;
    int fail_map,fail_unmap,change_identity;
    uint32_t bad_offset;
    bool well_off,well_changes,register_changes,frozen,backwards,rewind_start,rewind_sample;
    uint64_t time;
    bool owned[INTEL_CAPTURE_PAGES];
};
static bool identify(void *p,struct intel_capture_identity *id) {
    struct fake *f=p;*id=f->id;
    if((int)++f->identities==f->change_identity) id->bar[0]+=0x1000000;
    return true;
}
static bool map(void *p,unsigned n,uint64_t physical) {
    struct fake *f=p;assert(n<INTEL_CAPTURE_PAGES && !f->owned[n]);
    assert(physical==0xc0000000ull+intel_capture_pages[n]);
    if((int)n==f->fail_map)return false;
    f->owned[n]=true;f->maps++;return true;
}
static bool unmap(void *p,unsigned n) {
    struct fake *f=p;assert(n<INTEL_CAPTURE_PAGES && f->owned[n]);f->unmaps++;
    if((int)n==f->fail_unmap)return false;
    f->owned[n]=false;return true;
}
static uint64_t now(void *p) {
    struct fake *f=p;f->clocks++;
    if(f->backwards && f->clocks>3)return 0;
    if(!f->frozen)f->time+=100;
    if(f->rewind_start && f->clocks==3)return 0;
    if(f->rewind_sample && f->clocks==204)return f->time-600;
    return f->time;
}
static bool read(void *p,uint32_t off,uint32_t *value) {
    struct fake *f=p;assert(intel_capture_offset_allowed(off));
    bool mapped=false;
    for(unsigned i=0;i<INTEL_CAPTURE_PAGES;i++)if((off&~4095u)==intel_capture_pages[i])mapped=f->owned[i];
    assert(mapped);f->reads++;*value=0;
    if(off>=0x45400 && off<=0x4540c) {
        *value=f->well_off?0:0xc0000000;
        if(f->well_changes && f->reads>50)*value^=0x80000000;
    }
    if(off==0x6001c)*value=f->id.subsystem==0x011a106b ? (1365u<<16)|767 : (1439u<<16)|899;
    if(off==0x70180)*value=0x98000000;
    if(off==0x70188)*value=f->id.subsystem==0x011a106b ? 5632 : 6144;
    if(off==0x70000 || off==0x70040)*value=(uint32_t)f->time;
    if(f->timing) {
        if(off==0x70180)*value=0x98000400;
        if(off==0x6f00c || off==0x6f010)*value=0x031f02ff;
        if(off==0x70000)*value=f->timing==4?800:768;
        if(off==0x70040) {
            uint32_t frame=(uint32_t)(f->time/(f->timing==5?10000:16667));
            *value=f->timing==2?0:f->timing==3?frame*2:frame+UINT32_MAX-3;
        }
    }
    if(off==f->bad_offset)*value=UINT32_MAX;
    if(f->register_changes && off==0x70188 && f->time>20000)*value+=64;
    return true;
}
static struct fake fresh(void) {
    return (struct fake){.id={.id=0x16268086,.class_rev=0x03000009,.subsystem=0x011b106b,
        .pch=0x9cc38086,.command=2,.power_valid=1,.firmware_match=1,.mmio_safe=1,
        .bar={0xc0000004,0,0xb000000c,0}},.fail_map=-1,.fail_unmap=-1,.change_identity=-1,.bad_offset=UINT32_MAX};
}
static const struct intel_capture_fb fb={0xb0000000,1440,900,6144,32,1,8,16,8,8,8,0};
static bool run(struct fake *f,const struct intel_capture_fb *frame,struct intel_capture_result *r) {
    return intel_display_capture(r,frame,&(struct intel_capture_io){f,identify,map,unmap,read,now});
}
#define PLAIN "srvros.storage=ram srvros.workspace-volume=6ada85bb srvros.desktop-release=0123456789abcdef srvros.capture=intel-display srvros.capture-failure=reboot"
static void air71(const char *recipe) {
    struct intel_capture_result r;
    for(unsigned n=0;n<=14;n++) {
        struct fake f=fresh();f.id.subsystem=0x011a106b;
        struct intel_capture_fb panel={0xb0000000,1366,768,5632,32,1,8,16,8,8,8,0};
        const char *line=recipe;
        switch(n) {
        case 1: assert(!run(&f,&panel,&r) && !f.maps && !f.reads);continue;
        case 2: line=PLAIN " srvros.intel-backing=read-only";break;
        case 3: line="srvros.capture=intel-display srvros.capture-failure=reboot";break;
        case 4: f.id.firmware_match=0;break;
        case 5: f.id.bar[0]+=0x1000000;break;
        case 6: f.id.bar[2]+=0x10000000;break;
        case 7: panel.width++;break;
        case 8: panel.height++;break;
        case 9: panel.pitch=6144;break;
        case 10: panel.physical++;break;
        case 11: panel.physical=0xbffff000;break;
        case 12: panel.physical=0xaffff000;break;
        case 13: f.id.subsystem=0x0119106b;break;
        case 14: panel.red_shift=0;break;
        }
        bool ok=intel_display_capture_boot(&r,&panel,&(struct intel_capture_io){&f,identify,map,unmap,read,now},line);
        if(n) assert(!ok && !f.maps && !f.reads);
        else assert(ok && f.maps==9 && f.unmaps==9 && !r.retained && r.linear_relation==1 &&
                    r.sample[0].reads==58 && r.sample[1].reads==58);
    }
}
static void route_tests(struct intel_capture_result r) {
    struct intel_display_route route;
    assert(!intel_display_route(&r,3,&route));
    for(unsigned n=0;n<2;n++) {
        r.sample[n].trans[3][3]=0x82010006;
        r.sample[n].trans[3][4]=0xc0000000;
        r.sample[n].trans[1][3]=0xa2000006;
        r.sample[n].trans[1][4]=0xc0000000;
        r.sample[n].source[1]=(1919u<<16)|1079;
    }
    assert(intel_display_route(&r,3,&route) && !route.port && !route.pipe &&
           !strcmp(route.link,"edp") && route.source_width==1440 && route.source_height==900);
    assert(!intel_display_route(&r,1,&route));
    r.active_planes|=2;
    assert(intel_display_route(&r,1,&route) && route.port==2 && route.pipe==1 &&
           !strcmp(route.link,"dp-sst") && route.source_width==1920 && route.source_height==1080);
    r.sample[0].trans[1][3]=0x90000000;
    assert(!intel_display_route(&r,1,&route));
    r.sample[1].trans[1][3]=0x90000000;
    assert(intel_display_route(&r,1,&route) && !strcmp(route.link,"hdmi"));
    r.sample[0].trans[1][3]=r.sample[1].trans[1][3]=0x94000000;
    assert(!intel_display_route(&r,1,&route));
    r.status=INTEL_CAPTURE_UNSTABLE;
    assert(!intel_display_route(&r,3,&route));
    r.status=INTEL_CAPTURE_OBSERVED;r.retained=1;
    assert(!intel_display_route(&r,3,&route));
}

int main(int argc,char **argv) {
    if(argc==3 && !strcmp(argv[1],"air71-scanout")) {
        struct fake model=fresh();
        model.id.subsystem=0x011a106b;
        struct intel_capture_fb panel={0xb0000000,1366,768,5632,32,1,8,16,8,8,8,0};
        struct intel_capture_result result;
        if(!intel_display_capture_boot(&result,&panel,&(struct intel_capture_io){
                &model,identify,map,unmap,read,now},argv[2])) {
            assert(!model.maps && !model.reads);
            return 1;
        }
        assert(model.maps==9 && model.unmaps==9 && !result.retained);
        return result.air71_recipe==AIR71_EFI_SCANOUT ? 0 : 1;
    }
    air71(argc==2 ? argv[1] : PLAIN);
    if(argc==2 && strstr(argv[1],"gt-bootstrap-ring-check-v1")) {
        for(unsigned mode=1;mode<=5;mode++) {
            struct fake model=fresh();
            model.id.subsystem=0x011a106b;
            model.timing=mode;
            struct intel_capture_fb panel={0xb0000000,1366,768,5632,32,1,8,16,8,8,8,0};
            struct intel_capture_result capture;
            struct intel_air71_timing timing;
            bool ok=intel_display_capture_timed(&capture,&panel,
                &(struct intel_capture_io){&model,identify,map,unmap,read,now},argv[1],&timing);
            assert(ok==(mode==1) && model.maps==9 && model.unmaps==9 && !capture.retained);
            if(ok)assert(timing.edges==5 && timing.frame[4]-timing.frame[0]==4 &&
                         timing.frame[4]<timing.frame[0] && timing.timestamp[4]-timing.timestamp[0]>=66600);
        }
    }
    struct fake f=fresh();struct intel_capture_result r;
    const struct intel_capture_fb retina={0xb0000000,2560,1600,10240,32,1,8,16,8,8,8,0};
    for(unsigned fault=0;fault<=10;fault++) {
        struct intel_capture_fb panel=retina;
        f=fresh();
        f.id.id=0x162b8086;f.id.subsystem=0x013f106b;
        assert(!run(&f,&panel,&r) && !f.maps);
        f.identities=0;
        switch(fault) {
        case 1:f.id.id=0x16268086;break;
        case 2:f.id.subsystem=0x011b106b;break;
        case 3:f.id.firmware_match=false;break;
        case 4:panel.pitch+=64;break;
        case 5:panel.height--;break;
        case 6:panel.physical=0xaffff000;break;
        case 7:f.id.bar[2]=0xd000000c;break;
        case 8:f.change_identity=3;break;
        case 9:f.fail_unmap=0;break;
        case 10:f.well_off=true;break;
        }
        bool ok=pro121_display_capture(&r,&panel,&(struct intel_capture_io){&f,identify,map,unmap,read,now});
        assert(ok==(fault==0) && f.maps==f.unmaps);
        if(fault>0 && fault<8) assert(!f.maps && !f.reads);
        if(fault==9) assert(r.retained && r.status==INTEL_CAPTURE_RETAINED_MAPPING);
    }
    f=fresh();
    assert(run(&f,&fb,&r));assert(r.status==INTEL_CAPTURE_OBSERVED && f.maps==9 && f.unmaps==9);
    assert(r.sample[0].reads==58 && r.sample[1].reads==58 && r.active_planes==1 && r.linear_relation==1);
    route_tests(r);
    assert(r.sample[1].begin_us-r.sample[0].end_us>=20000 && !r.retained);
    assert(!intel_capture_offset_allowed(0x70184) && !intel_capture_offset_allowed(0x70024));
    assert(!intel_capture_offset_allowed(0xa188) && !intel_capture_offset_allowed(0x800000));
    for(unsigned kind=0;kind<13;kind++) {
        f=fresh();
        switch(kind) {
        case 0:f.id.firmware_match=0;break;case 1:f.id.id=0x0a268086;break;
        case 2:f.id.subsystem++;break;case 3:f.id.class_rev++;break;case 4:f.id.pch++;break;
        case 5:f.id.command=0;break;case 6:f.id.pm=3;break;case 7:f.id.power_valid=0;break;
        case 8:f.id.bar[0]=4;break;case 9:f.id.bar[0]+=0x400000;break;
        case 10:f.id.bar[1]=0x80;break;case 11:f.id.mmio_safe=0;break;case 12:f.id.bar[0]|=8;break;
        }
        assert(!run(&f,&fb,&r) && !f.maps && !f.reads);
    }
    for(unsigned kind=0;kind<8;kind++) {
        f=fresh();struct intel_capture_fb bad=fb;
        switch(kind) {
        case 0:bad.width=4097;break;case 1:bad.pitch=1;break;case 2:bad.bpp=24;break;
        case 3:bad.red_shift=0;break;case 4:bad.physical=UINT64_MAX-100;break;
        case 5:bad.physical=0xc0000000;break;case 6:bad.height=0;break;
        case 7:bad.physical=0xc0800000;break;
        }
        assert(!run(&f,&bad,&r) && !f.maps && !f.reads && r.status==INTEL_CAPTURE_FRAMEBUFFER);
    }
    for(int i=0;i<9;i++) {
        f=fresh();f.fail_map=i;assert(!run(&f,&fb,&r));
        assert(r.status==INTEL_CAPTURE_MAP && f.maps==(unsigned)i && f.unmaps==(unsigned)i && !f.reads);
    }
    f=fresh();f.fail_unmap=4;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_RETAINED_MAPPING && r.retained==(1u<<4));
    f=fresh();f.well_off=true;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_WELL_OFF && f.reads==1 && f.unmaps==9);
    f=fresh();f.well_changes=true;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_UNSTABLE && f.unmaps==9);
    f=fresh();f.bad_offset=0x70180;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_REGISTER && f.unmaps==9);
    for(int call=2;call<=4;call++) {
        f=fresh();f.change_identity=call;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_UNSTABLE && f.unmaps==9);
        if(call==2)assert(!f.reads);
    }
    f=fresh();f.register_changes=true;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_UNSTABLE);
    f=fresh();f.frozen=true;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_CLOCK && f.clocks<=1000010);
    f=fresh();f.backwards=true;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_CLOCK);
    f=fresh();f.rewind_start=true;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_CLOCK);
    f=fresh();f.rewind_sample=true;assert(!run(&f,&fb,&r) && r.status==INTEL_CAPTURE_CLOCK);
    puts("intel-display-capture: PASS profile/format/range refusal, allowlist, stable endpoints, bounded clock, partial-map cleanup and retained failures");
    return 0;
}
