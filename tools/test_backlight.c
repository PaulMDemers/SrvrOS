#include <assert.h>
#include <stdio.h>
#include <srvros/backlight.h>
#include <srvros/display_access.h>
static uint32_t regs[4];static unsigned reads,writes;static int broken;
static uint32_t read_reg(void *ctx,unsigned reg) { assert(ctx==regs && reg<4);reads++;return regs[reg]; }
static void write_duty(void *ctx,uint32_t value) { assert(ctx==regs);writes++;if(!broken) regs[2]=value; }
static void write_cpu_duty(void *ctx,uint32_t value) { assert(ctx==regs);writes++;if(!broken) regs[3]=value; }
static enum backlight_profile profile;
static unsigned expected_period=2777;
static void ready(void) {
    regs[0]=0;regs[1]=0xc0000000u;regs[2]=(expected_period<<16)|388;broken=0;
    unsigned before=writes;assert(backlight_bind_profile((struct backlight_io){regs,read_reg,write_duty},profile));assert(writes==before);
}
static void exercise(void) {
    ready();
    assert(backlight_percent(0)==(int)((388*100+expected_period/2)/expected_period));
    for(unsigned v=5;v<=100;v++) {
        assert(backlight_percent(v)==(int)v);
        assert(regs[0]==0 && regs[1]==0xc0000000u && (regs[2]>>16)==expected_period);
        assert((regs[2]&65535)>0 && (regs[2]&65535)<=expected_period);
    }
    unsigned r=reads,w=writes;
    assert(backlight_percent(1)==-1 && backlight_percent(101)==-1 && backlight_percent(~0u)==-1);
    assert(reads==r && writes==w);
    assert(backlight_percent(100)==100 && writes==w); /* Same duty is not rewritten. */
    for(unsigned reg=0;reg<3;reg++) {
        ready();regs[reg]^=reg==2?1u<<16:1;w=writes;
        assert(backlight_percent(50)==-1 && writes==w);r=reads;
        assert(backlight_percent(14)==-1 && reads==r && writes==w);
    }
    ready();broken=1;w=writes;assert(backlight_percent(90)==-1 && writes==w+1);
    assert(backlight_percent(14)==-1 && writes==w+1); /* No speculative recovery write. */
    regs[2]=expected_period<<16;assert(!backlight_bind_profile((struct backlight_io){regs,read_reg,write_duty},profile));
    assert(!backlight_bind((struct backlight_io){0}));
}
static void exercise_pro121(void) {
    struct backlight_io io={regs,read_reg,write_duty};
    profile=BACKLIGHT_PRO12_1;expected_period=1388;regs[3]=0;
    exercise();
    ready();
    struct display_access_token token;
    unsigned r=reads,w=writes;
    assert(display_access_acquire(0x112,&token) && display_access_pin(&token));
    assert(backlight_pro121_percent(&token,55)==-1);
    assert(display_access_unpin(&token) && display_access_release(&token,true));
    assert(display_access_acquire(0x121,&token));
    assert(backlight_pro121_percent(&token,55)==-1 && display_access_pin(&token));
    assert(backlight_percent(55)==-1 && backlight_pro121_percent(NULL,55)==-1);
    assert(backlight_pro121_percent(&token,4)==-1 && backlight_pro121_percent(&token,101)==-1);
    assert(reads==r && writes==w);
    assert(backlight_pro121_percent(&token,0)==28 && backlight_pro121_percent(&token,55)==55);
    assert(!backlight_pro121_finish().restored && writes==w+1);
    assert(display_access_unpin(&token) && display_access_release(&token,true));
    assert(backlight_pro121_percent(&token,50)==-1 && backlight_pro121_finish().restored);
    assert(regs[2]==((1388u<<16)|388) && writes==w+2);
    /* Linux capture at full brightness and one reduced slider position. */
    ready();regs[2]=0x056c056c;
    unsigned before=writes;
    assert(backlight_bind_profile(io,profile) && backlight_percent(0)==100 && writes==before);
    regs[2]=0x056c052b;
    assert(backlight_bind_profile(io,profile) && backlight_percent(0)==95 && writes==before);
    assert(backlight_percent(40)==40 && regs[2]==((1388u<<16)|555));
    assert(backlight_percent(75)==75 && regs[2]==((1388u<<16)|1041));
    struct backlight_trial result=backlight_pro121_finish();
    assert(result.low && result.high && result.writes==2 && result.restored);
    assert(result.initial_duty==1323 && result.final_duty==1041 && regs[2]==0x056c052b);
    assert(writes==before+3 && backlight_percent(50)==-1);
    assert(!regs[0] && !regs[3] && regs[1]==0xc0000000u);
    assert(backlight_bind_profile(io,profile));
    regs[3]=1;before=writes;
    assert(backlight_percent(35)==-1 && !backlight_pro121_finish().restored && writes==before);
    assert(!backlight_bind_profile(io,profile));
    regs[3]=0;
    assert(backlight_bind_profile(io,profile));
    assert(backlight_percent(50)==50);
    regs[2]^=1u<<16;before=writes;
    assert(!backlight_pro121_finish().restored && writes==before);
    ready();assert(backlight_percent(70)==70);
    broken=1;before=writes;
    assert(!backlight_pro121_finish().restored && writes==before+1);
    assert(backlight_percent(50)==-1 && writes==before+1);
}
static void exercise_pro81(void) {
    regs[0]=regs[1]=0x80000000u;
    regs[2]=1808u<<16;
    regs[3]=0x690;
    broken=0;
    struct backlight_io io={regs,read_reg,write_cpu_duty};
    unsigned before=writes;
    assert(backlight_bind_profile(io,BACKLIGHT_PRO8_1) && writes==before);
    assert(backlight_percent(0)==93 && writes==before);
    assert(backlight_percent(35)==35 && regs[3]==633);
    assert(backlight_percent(75)==75 && regs[3]==1356);
    struct backlight_trial result=backlight_pro81_finish();
    assert(result.low && result.high && result.restored && result.writes==2);
    assert(result.initial_duty==0x690 && result.final_duty==1356);
    assert(regs[3]==0x690 && writes==before+3 && backlight_percent(35)==-1);
    assert(regs[0]==0x80000000u && regs[1]==0x80000000u && regs[2]==1808u<<16);
    assert(backlight_bind_profile(io,BACKLIGHT_PRO8_1));
    regs[1]|=1u<<30; /* A route change prevents further writes, including restoration. */
    before=writes;
    assert(!backlight_pro81_finish().restored && writes==before);
    assert(!backlight_bind_profile(io,BACKLIGHT_PRO8_1));
    regs[1]=0x80000000u;
    assert(backlight_bind_profile(io,BACKLIGHT_PRO8_1));
    broken=1;
    assert(backlight_percent(35)==-1 && !backlight_pro81_finish().restored && writes==before+1);
}
int main(void) {
    assert(backlight_percent(0)==-1 && !reads && !writes);
    ready();assert(backlight_bind((struct backlight_io){regs,read_reg,write_duty}));
    assert(!backlight_bind_profile((struct backlight_io){regs,read_reg,write_duty},BACKLIGHT_PRO11_2));
    ready();struct display_access_token t;assert(display_access_acquire(1,&t));
    unsigned r=reads,w0=writes;assert(backlight_percent(10)==-1 && backlight_percent(0)==-1);
    assert(reads==r && writes==w0 && display_access_release(&t,true));
    exercise();
    ready();
    assert(display_access_acquire(61,&t) && display_access_pin(&t));
    assert(!backlight_air61_open(&t)); /* Wrong provider. */
    assert(display_access_unpin(&t) && display_access_release(&t,true));
    profile=BACKLIGHT_AIR6_1;exercise();ready();
    assert(display_access_acquire(62,&t) && display_access_pin(&t));
    assert(!backlight_air61_open(&t) && backlight_percent(50)==-1);
    assert(display_access_unpin(&t) && display_access_release(&t,true));
    assert(display_access_acquire(61,&t) && !backlight_air61_open(&t));
    assert(display_access_pin(&t) && backlight_air61_open(&t));
    assert(!backlight_air61_open(&t) && !display_access_enter());
    assert(backlight_percent(0)==14 && backlight_percent(4)==-1 && backlight_percent(55)==55);
    uint32_t selected=regs[2];
    assert(backlight_air61_idle(true) && (regs[2]&65535)==(selected&65535)/2);
    assert(backlight_percent(0)==55 && backlight_air61_idle(true));
    assert(backlight_air61_idle(false) && regs[2]==selected);
    assert(backlight_percent(5)==5 && !backlight_air61_idle(true));
    assert(backlight_percent(8)==8 && backlight_air61_idle(true) && (regs[2]&65535)==139);
    assert(backlight_percent(60)==60 && backlight_air61_idle(false));
    assert(backlight_air61_idle(true));
    struct air61_pwm_result panel=backlight_air61_close();
    assert(panel.restored && panel.dims==3 && panel.restores==3 && !panel.errors);
    assert(regs[2]==panel.initial && (regs[2]&65535)==388 && !backlight_air61_idle(true));
    assert(backlight_air61_open(&t) && backlight_air61_idle(true));
    regs[2]++;
    w0=writes;
    assert(!backlight_air61_idle(false) && backlight_percent(60)==-1 && writes==w0);
    assert(!backlight_air61_close().restored && writes==w0);
    regs[2]=panel.initial;
    assert(backlight_air61_open(&t));
    broken=1;
    assert(!backlight_air61_idle(true) && regs[2]==panel.initial);
    panel=backlight_air61_close();
    assert(panel.restored && panel.errors==1 && !panel.dims);
    broken=0;
    assert(backlight_air61_open(&t));
    assert(display_access_unpin(&t));
    r=reads;w0=writes;
    assert(backlight_percent(60)==-1 && reads==r && writes==w0);
    backlight_air61_close();
    assert(backlight_percent(0)==-1 && display_access_release(&t,true));
    ready();assert(display_access_acquire(61,&t) && display_access_pin(&t) && backlight_air61_open(&t));
    regs[1]^=1;assert(backlight_percent(40)==-1 && writes==w0);
    backlight_air61_close();
    assert(display_access_unpin(&t) && display_access_release(&t,true));
    ready();regs[2]=(2777u<<16)|1228;unsigned before=writes;assert(backlight_percent(0)==44 && writes==before);
    regs[2]=(1953u<<16)|1228;assert(!backlight_bind_profile((struct backlight_io){regs,read_reg,write_duty},BACKLIGHT_AIR6_1));
    assert(writes==before);
    profile=BACKLIGHT_AIR6_2;exercise();ready();
    assert(display_access_acquire(0x4169723632ull,&t));
    assert(backlight_air62_percent(&t,40)==-1 && display_access_pin(&t));
    assert(backlight_percent(0)==-1 && backlight_air62_percent(&t,0)==14);
    assert(backlight_air62_percent(&t,4)==-1 && backlight_air62_percent(&t,40)==40);
    assert(display_access_unpin(&t) && display_access_release(&t,true));
    assert(backlight_air62_percent(&t,50)==-1);
    ready();
    unsigned start=writes;
    assert(backlight_percent(0)==14 && writes==start);
    assert(backlight_percent(19)==19 && backlight_percent(14)==14);
    struct backlight_trial air=backlight_air62_finish();
    assert(air.restored && air.writes==2 && air.initial_duty==388 && air.final_duty==389);
    assert(regs[2]==((2777u<<16)|388) && writes==start+3 && backlight_percent(0)==-1);
    ready();start=writes;air=backlight_air62_finish();assert(air.restored && !air.writes && writes==start);
    ready();assert(backlight_percent(65)==65);start=writes;regs[1]^=1;
    assert(!backlight_air62_finish().restored && writes==start);
    ready();regs[2]=(2777u<<16)|138;
    assert(!backlight_bind_profile((struct backlight_io){regs,read_reg,write_duty},profile));
    profile=BACKLIGHT_PRO11_2;expected_period=1953;exercise();
    ready();
    assert(display_access_acquire(0x121,&t) && display_access_pin(&t));
    assert(backlight_pro121_percent(&t,50)==-1);
    assert(display_access_unpin(&t) && display_access_release(&t,true));
    struct display_access_token token112={0};
    assert(display_access_acquire(0x112,&token112));
    assert(backlight_pro112_percent(&token112,40)==-1);
    assert(!backlight_pro112_idle(&token112,true));
    assert(display_access_pin(&token112));
    assert(backlight_percent(50)==-1 && backlight_pro112_percent(&token112,4)==-1);
    assert(backlight_pro112_percent(&token112,55)==55);
    uint32_t selected112=regs[2];
    unsigned before112=writes;
    assert(!backlight_pro112_minimum(&token112) && writes==before112);
    assert(backlight_pro112_idle(&token112,true) && writes==before112+1);
    assert((regs[2]&65535)==(selected112&65535)/2);
    assert(backlight_pro112_idle(&token112,true) && writes==before112+1);
    assert(backlight_pro112_percent(&token112,0)==55 && writes==before112+1);
    assert(!backlight_pro112_minimum(NULL));
    assert(backlight_pro112_minimum(&token112) && (regs[2]&65535)==98);
    assert(backlight_pro112_minimum(&token112) && writes==before112+2);
    assert(backlight_pro112_percent(&token112,0)==55);
    assert(backlight_pro112_idle(&token112,false) && regs[2]==selected112);
    assert(backlight_pro112_idle(&token112,true)); /* close while dimmed */
    assert(backlight_pro112_minimum(&token112));
    for(unsigned n=0;n<2;n++) {
        assert(!backlight_pro112_sleep(NULL,true) && !backlight_pro112_sleep(&token112,false));
        assert(backlight_pro112_sleep(&token112,true) && regs[2]==(1953u<<16));
        assert(!backlight_pro112_idle(&token112,false));
        assert(!backlight_pro112_sleep(&token112,true) && backlight_pro112_percent(&token112,60)==-1);
        assert(backlight_pro112_sleep(&token112,false) && regs[2]==selected112);
    }
    assert(!backlight_pro112_finish().restored);
    assert(display_access_unpin(&token112) && display_access_release(&token112,true));
    assert(backlight_pro112_percent(&token112,50)==-1);
    struct backlight_trial pro=backlight_pro112_finish();
    assert(pro.restored && pro.writes==1 && regs[2]==((1953u<<16)|388));
    ready();
    assert(display_access_acquire(0x112,&token112) && display_access_pin(&token112));
    assert(backlight_pro112_idle(&token112,true));
    assert(backlight_pro112_minimum(&token112));
    assert(backlight_pro112_percent(&token112,60)==60);
    selected112=regs[2];
    assert(backlight_pro112_idle(&token112,false) && regs[2]==selected112);
    assert(backlight_pro112_percent(&token112,5)==5 && !backlight_pro112_idle(&token112,true));
    assert(backlight_pro112_percent(&token112,6)==6 && backlight_pro112_idle(&token112,true));
    assert((regs[2]&65535)==98);
    regs[2]++;before112=writes;
    assert(!backlight_pro112_minimum(&token112) && writes==before112);
    assert(!backlight_pro112_idle(&token112,false) && writes==before112);
    assert(display_access_unpin(&token112) && display_access_release(&token112,true));
    regs[1]=0;
    assert(!backlight_pro112_finish().restored);
    puts("PASS Pro11,2 battery dim, exact restore, manual override, floor, lid wake and drift");
    ready();unsigned w=writes;
    assert(!backlight_bind((struct backlight_io){regs,read_reg,write_duty}));
    assert(writes==w && backlight_percent(50)==-1);
    assert(!backlight_bind_profile((struct backlight_io){regs,read_reg,write_duty},99));
    exercise_pro121();
    exercise_pro81();
    puts("backlight: PASS discovery without writes, 5-100% bounds, mode/period preservation, unchanged-duty suppression, drift/readback quarantine");
}
