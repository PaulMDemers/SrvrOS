#include <srvros/hda_core.h>
#include <srvros/hda_codec.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
struct model {
    uint8_t reg[4096];
    uint64_t time, reset_asserted, reset_released;
    uint32_t vendor, subsystem, powered_nodes;
    uint32_t gpio_mask, gpio_direction, gpio_data;
    uint16_t amp[32], coefficient[64];
    uint8_t pin_control[32], stream[32], coefficient_index;
    unsigned writes, mutations, gpio_writes, pauses, completed, power_delay;
    bool reset_stuck, command_stuck, stop_stuck, frozen_clock, wrong_response, bad_connection;
    bool bad_afg, bad_gpio, bad_amp, bad_bass, bad_pin, bad_revision, no_detect, firmware_pins, mixed_pins;
    unsigned reset_pins;
    bool stale_cleared, run_tagged, no_pcm, no_stereo, unplugged;
};
static uint32_t get(struct model *m,unsigned off,unsigned n) { uint32_t v=0;memcpy(&v,m->reg+off,n);return v; }
static void put(struct model *m,unsigned off,unsigned n,uint32_t v) { memcpy(m->reg+off,&v,n); }
static uint32_t rd(void *ctx,unsigned off,unsigned n) { return get(ctx,off,n); }
static uint32_t response(struct model *m,uint32_t cmd) {
    unsigned node=(cmd>>20)&127,op=(cmd>>8)&0xfff,value=cmd&255;
    bool apple=m->vendor==0x10134208;
    bool pro81=m->vendor==0x10134206;
    if((op&0x700)!=0x700) { op&=0xf00;value=cmd&65535; }
    if(op==0xf00) {
        if(node==0) { if(value==0) return m->vendor;if(value==2) return m->bad_revision?0:pro81?0x100302:0x100300;if(value==4) return 0x10001; }
        if(node==1) { if(value==5) return apple&&!m->bad_afg?0x101:1;if(value==0x11) return pro81?4:m->bad_gpio?0:0xc0000206; }
        if(value==9) {
            if(pro81) {
                if(node==0x11) return 0xf00040;
                if(node==0x0a || node==0x09) return 0x410581;
                if(node==0x0b) return 0x410101;
                return 0xd041d;
            }
            if(apple) return node==0x10?0x40058d:(node==0x12||node==0x13)?0x400501:0xd043d&~(m->no_stereo?1u:0);
            return node==3?0x40010d:0x1d;
        }
        if(value==12 && node==0x10 && m->no_detect) return 0x18;
        if(value==12) return pro81 && node==0x0b?0x50:pro81 && node==0x0a?0x54:apple&&(node==0x12||node==0x13)?0x50:0x1c;
        if(value==14) return 1;
        if(value==10) return apple?0x001e07f0:(1<<17)|(1<<6);
        if(value==11) return m->no_pcm?2:apple?3:1;
        if(value==18) return m->bad_amp?0:pro81?0x80017f73:apple?(node==0x10?0x80034242:0x80017f7f):0x80034a4a;
    }
    if(op==0xf20) return m->subsystem;
    if(op==0xf02) return m->bad_connection||(m->bad_bass&&(node==0x13||node==0x0a))?7:
        (node==0x12 || node==0x0a?3:node==0x13 || node==0x0b?4:2);
    if(op==0xf1c && pro81) {
        assert(node>=9 && node<=11);
        if(m->bad_pin) return 0;
        if(m->reset_pins & (1u<<(node-9)))
            return node==11 ? 0x901700f0 : node==10 ? 0x010140f0 : 0x022140f0;
        return node==11 ? 0x90100120 : node==10 ? 0x90100121 : 0x0e2b4030;
    }
    if(op==0xf1c && (m->subsystem==HDA_AIR72_RESET_SSID || m->subsystem==0x106b7100 || m->subsystem==0x106b7d00 || m->subsystem==0x106b7e00 || m->subsystem==0x106b7200)) return m->bad_pin?0:
        node==0x12?(m->firmware_pins?0x90100110:0x90170011):
        (m->firmware_pins||m->mixed_pins?0x002b4020:0x032b401f);
    if(op==0xf1c) return m->bad_pin?0:node==0x12?0x90100110:node==0x13?0x90100112:0x002b4020;
    if(op==0xf15) return m->gpio_data;
    if(op==0xf16) return m->gpio_mask;
    if(op==0xf17) return m->gpio_direction;
    if(op==0x715) m->gpio_data=value;
    if(op==0x716) m->gpio_mask=value;
    if(op==0x717) m->gpio_direction=value;
    if(op==0x705 && value==0 && node<32) m->powered_nodes|=1u<<node;
    if(op==0x707 && apple) assert(m->powered_nodes&(1u<<node));
    if(op==0xf05) return m->power_delay?(m->power_delay--,0x30):0;
    if(op==0xf09) return m->unplugged?0:0x80000000;
    if(op==0x300) { assert(node<32);m->amp[node]=value; }
    if(op==0x707) { assert(node<32);m->pin_control[node]=value; }
    if(op==0x706) { assert(node<32);m->stream[node]=value; }
    if(op==0x500) { assert(node==(pro81?0x11:0x24)&&value<64);m->coefficient_index=value; }
    if(op==0x400) { assert(node==(pro81?0x11:0x24));m->coefficient[m->coefficient_index]=value; }
    if(op==0xc00) return m->coefficient[m->coefficient_index];
    if(op<0x800) { m->mutations++;if(op>=0x715&&op<=0x717) m->gpio_writes++; }
    return 0;
}
static void wr(void *ctx,unsigned off,unsigned n,uint32_t v) {
    struct model *m=ctx;m->writes++;
    if(off==8) {
        if(m->reset_stuck) return;
        if(!(v&1)) m->reset_asserted=m->time;
        else m->reset_released=m->time;
    }
    if(off==0x68) {
        uint32_t old=get(m,off,2);
        if(v&2) { old&=~2u;m->stale_cleared=true; }
        if(v&1) {
            assert(m->stale_cleared);assert(m->time-m->reset_released>=521);
            old|=1;
            if(!m->command_stuck) {
                put(m,0x64,4,response(m,get(m,0x60,4)));
                old=m->wrong_response?0x16:2;m->completed++;
            }
        }
        put(m,off,n,old);return;
    }
    if(off==0xc0 && n==2) {
        if(m->stop_stuck && !(v&2) && (get(m,off,2)&2)) v|=2;
        if(v&2) m->run_tagged=(get(m,off+2,1)&0xf0)==0x10;
    }
    if(off==0xc3) { assert(n==1);put(m,off,1,get(m,off,1)&~v);return; }
    put(m,off,n,v);
}
static uint64_t now(void *ctx) { struct model *m=ctx;if(!m->frozen_clock) m->time+=10;return m->time; }
static void relax(void *ctx) { ((struct model *)ctx)->pauses++; }
static struct hda_io io(struct model *m) { return (struct hda_io){m,rd,wr,now,relax}; }
static void init(struct model *m) {
    memset(m,0,sizeof(*m));put(m,0,2,0x2201);put(m,8,4,1);put(m,14,2,1);
    m->vendor=0x1af40012;m->subsystem=m->vendor;
    m->gpio_mask=m->gpio_direction=0x30;m->gpio_data=0x20;
}
static void pro81_speakers(void) {
    struct model m;struct hda_core h;struct hda_codec c;
    init(&m);m.vendor=0x10134206;m.subsystem=0x106b1c00;
    assert(hda_core_reset(&h,io(&m)) && hda_codec_discover(&c,&h,HDA_PRO8_1));
    assert(c.pro81 && !c.apple && c.routes==3 && c.muted);
    assert(m.coefficient[3]==0x146a && !m.coefficient[0x33]);
    assert(m.pin_control[0x0b]==0x40 && m.pin_control[0x0a]==0x40 && !m.pin_control[0x09]);
    assert(m.stream[3]==0x10 && m.stream[4]==0x10 && !m.stream[2]);
    assert(m.gpio_mask==0x3a && m.gpio_direction==0x3a && m.gpio_data==0x20);
    assert(hda_codec_pro81_quiet(&c));
    assert(hda_codec_mute(&c,false) && m.gpio_data==0x28 && !hda_codec_pro81_quiet(&c));
    assert(m.amp[3]==0xb073 && m.amp[4]==0xb073 && m.amp[2]==0xb0f3);
    assert(hda_codec_mute(&c,true) && hda_codec_pro81_quiet(&c) && m.gpio_data==0x20);
    assert(!hda_codec_route(&c,HDA_HEADPHONES));
    /* Replay 7539ad03a454cfee with the same boot lease across two
     * resets. Only a complete observed subsystem/pin pair can play. */
    c.available=false;
    struct hda_codec parked=c;
    for(unsigned i=0;i<3;i++) {
        init(&m);m.vendor=0x10134206;put(&m,14,2,9);
        m.subsystem=i<2?0x10134206:0x106b1c00;m.reset_pins=i<2?7:0;
        assert(hda_core_reset(&h,io(&m)) && hda_codec_resume_pro81(&c,m.subsystem));
        assert(c.subsystem==m.subsystem && hda_codec_pro81_quiet(&c));
        assert(m.pin_control[11]==0x40 && m.pin_control[10]==0x40 && !m.pin_control[9]);
        assert(m.stream[3]==0x10 && m.stream[4]==0x10 && !m.stream[2]);
        assert(hda_codec_mute(&c,false) && m.gpio_data==0x28);
        assert(hda_codec_mute(&c,true) && hda_codec_pro81_quiet(&c));
        c.available=false;
    }
    for(unsigned reset=0;reset<=1;reset++) for(unsigned pins=0;pins<8;pins++) {
        init(&m);m.vendor=0x10134206;m.reset_pins=pins;
        m.subsystem=reset?0x10134206:0x106b1c00;
        assert(hda_core_reset(&h,io(&m)));
        if(reset) assert(!hda_codec_discover(&c,&h,HDA_PRO8_1) && !m.mutations);
        if(pins==(reset?7u:0u)) continue;
        c=parked;assert(!hda_codec_resume_pro81(&c,m.subsystem) && !m.mutations);
    }
    for(unsigned fault=0;fault<8;fault++) {
        init(&m);m.vendor=0x10134206;m.subsystem=0x10134206;m.reset_pins=7;c=parked;
        m.bad_revision=fault==0;m.bad_bass=fault==1;m.no_pcm=fault==2;
        if(fault==3) c.pro81=false;
        if(fault==4) c.available=true;
        if(fault==5) c.muted=false;
        if(fault==6) m.subsystem=0x106b1c00;
        if(fault==7) c.address=3;
        assert(hda_core_reset(&h,io(&m)));
        assert(!hda_codec_resume_pro81(&c,0x10134206) && !m.mutations);
    }
    puts("pro81-codec: PASS repeated reset defaults, firmware return, cold rejection, mixed pins and route drift");
    /* Both addresses signal presence on wake. A rejected analog codec
     * must keep its own subsystem and response in the diagnostic. */
    init(&m);m.vendor=0x10134206;m.subsystem=0;put(&m,14,2,9);
    assert(hda_core_reset(&h,io(&m)) && !hda_codec_discover(&c,&h,HDA_PRO8_1));
    assert(!c.address && c.vendor==m.vendor && !c.subsystem && !m.mutations);
    assert(h.last_command==0x001f2000 && !h.last_response);
    init(&m);put(&m,14,2,8);
    assert(hda_core_reset(&h,io(&m)) && !hda_codec_discover(&c,&h,HDA_PRO8_1));
    assert(!h.commands && !m.mutations);
    for(unsigned fault=0;fault<5;fault++) {
        init(&m);m.vendor=0x10134206;m.subsystem=fault==0?0x106b5b00:0x106b1c00;
        m.bad_revision=fault==1;m.bad_pin=fault==2;m.bad_bass=fault==3;
        assert(hda_core_reset(&h,io(&m)));
        assert(!hda_codec_discover(&c,&h,fault==4?HDA_GENERIC:HDA_PRO8_1) && !m.mutations);
    }
}
int main(void) {
    struct model m;struct hda_core h;struct hda_codec c;uint32_t v;
    init(&m);assert(hda_core_reset(&h,io(&m)));assert(h.stream==0xc0&&h.codecs==1);
    assert(m.reset_released-m.reset_asserted>=100);
    put(&m,0x68,2,2);put(&m,0x64,4,0xdeadbeef);
    assert(hda_core_verb(&h,0,0,0xf00,0,&v)&&v==0x1af40012);
    unsigned commands=m.completed;
    assert(!hda_core_verb(&h,15,0,0xf00,0,&v)&&m.completed==commands);
    assert(!hda_core_start(&h,3,4096,2));assert(!hda_core_start(&h,4096,4096,1));
    assert(hda_core_start(&h,4096,4096,2)&&h.playing&&m.run_tagged);
    assert(get(&m,0xc8,4)==4096&&get(&m,0xcc,2)==1&&get(&m,0xd2,2)==0x11);
    put(&m,0xc4,4,512);assert(hda_core_position(&h,&v)&&v==512);
    assert(hda_core_stop(&h)&&!h.playing);
    assert(hda_codec_discover(&c,&h,HDA_GENERIC)&&c.available&&!c.apple);
    assert(c.muted);assert(hda_codec_mute(&c,false)&&!c.muted);assert(hda_codec_mute(&c,true)&&c.muted);
    assert(!hda_codec_route(&c,HDA_HEADPHONES));
    init(&m);m.vendor=0x10134208;m.subsystem=0x106b7e00;m.power_delay=3;
    assert(hda_core_reset(&h,io(&m)));assert(hda_codec_discover(&c,&h,HDA_AIR7)&&c.apple&&m.gpio_writes==3);
    assert((m.powered_nodes&((1u<<1)|(1u<<2)|(1u<<3)|(1u<<16)|(1u<<18)))==((1u<<1)|(1u<<2)|(1u<<3)|(1u<<16)|(1u<<18)));
    assert(m.gpio_mask==0x31&&m.gpio_direction==0x31&&m.gpio_data==0x21);
    assert(m.coefficient[0x33]==1&&m.coefficient[0x34]==0x1c01);
    assert(m.pin_control[0x12]==0x40&&m.pin_control[0x10]==0&&m.stream[3]==0x10&&m.stream[2]==0);
    assert(m.amp[3]==0xb0ff&&m.amp[0x12]==0); /* Captured speaker pin has no amplifier. */
    assert(hda_codec_mute(&c,false)&&m.amp[3]==0xb07f);
    assert(hda_codec_mute(&c,true)&&m.amp[3]==0xb0ff);
    bool plugged=false;assert(hda_codec_headphones(&c,&plugged)&&plugged);
    assert(hda_codec_route(&c,HDA_HEADPHONES)&&c.output==HDA_HEADPHONES);
    assert(m.gpio_data==0x20&&m.pin_control[0x12]==0&&m.pin_control[0x10]==0xc0);
    assert(m.stream[2]==0x10&&m.stream[3]==0&&m.amp[0x10]==0xb0c2);
    assert(hda_codec_mute(&c,false)&&m.amp[2]==0xb07f&&m.amp[0x10]==0xb042);
    m.unplugged=true;assert(hda_codec_headphones(&c,&plugged)&&!plugged);
    assert(hda_codec_route(&c,HDA_SPEAKERS)&&m.gpio_data==0x21);
    unsigned route_writes=m.writes;h.playing=true;
    assert(!hda_codec_route(&c,HDA_HEADPHONES)&&m.writes==route_writes);h.playing=false;
    init(&m);m.vendor=0x10134208;m.subsystem=0x106b7e00;
    assert(hda_core_reset(&h,io(&m)));assert(!hda_codec_discover(&c,&h,HDA_GENERIC)&&m.mutations==0);
    init(&m);m.vendor=0x10134208;m.subsystem=0x106b7e00;m.no_pcm=true;
    assert(hda_core_reset(&h,io(&m)));assert(!hda_codec_discover(&c,&h,HDA_AIR7)&&m.mutations==0);
    init(&m);m.vendor=0x10134208;m.subsystem=0x106b7e00;m.no_stereo=true;
    assert(hda_core_reset(&h,io(&m)));assert(!hda_codec_discover(&c,&h,HDA_AIR7)&&m.mutations==0);
    init(&m);m.vendor=0x10134208;m.subsystem=0x106b7e00;m.power_delay=100;
    assert(hda_core_reset(&h,io(&m)));assert(!hda_codec_discover(&c,&h,HDA_AIR7)&&h.error==HDA_POWER&&m.gpio_writes==0);
    init(&m);m.vendor=0x10134208;m.subsystem=0x106b0000;
    assert(hda_core_reset(&h,io(&m)));assert(!hda_codec_discover(&c,&h,HDA_AIR7)&&m.mutations==0);
    init(&m);m.bad_connection=true;
    assert(hda_core_reset(&h,io(&m)));assert(!hda_codec_discover(&c,&h,HDA_GENERIC)&&m.mutations==0);
    for(unsigned i=0;i<2;i++) {
        init(&m);m.vendor=0x10134208;m.subsystem=i?0x106b7b00:0x106b5e00;
        assert(hda_core_reset(&h,io(&m)) && hda_codec_discover(&c,&h,i?HDA_PRO12_1:HDA_PRO11_2));
        assert(c.routes==3 && m.pin_control[0x12]==0x40 && m.pin_control[0x13]==0x40);
        assert(m.stream[3]==0x10 && m.stream[4]==0x10 && m.stream[2]==0);
        assert(m.amp[3]==0xb0ff && m.amp[4]==0xb0ff);
        assert(hda_codec_mute(&c,false) && m.amp[3]==0xb07f && m.amp[4]==0xb07f);
        assert(hda_codec_mute(&c,true) && m.amp[3]==0xb0ff && m.amp[4]==0xb0ff);
        assert(hda_codec_route(&c,HDA_HEADPHONES));
        assert(m.pin_control[0x12]==0 && m.pin_control[0x13]==0 && m.pin_control[0x10]==0xc0);
        assert(m.stream[3]==0 && m.stream[4]==0 && m.stream[2]==0x10 && m.gpio_data==0x20);
        assert(hda_codec_mute(&c,false) && m.amp[2]==0xb07f && m.amp[4]==0xb0ff);
        assert(hda_codec_route(&c,HDA_SPEAKERS) && m.gpio_data==0x21 && m.stream[4]==0x10);
        bool sensed=false;
        assert(hda_codec_headphones(&c,&sensed) && sensed);
        m.unplugged=true;
        assert(hda_codec_headphones(&c,&sensed) && !sensed);
    }
    for(unsigned fault=0;fault<10;fault++) {
        init(&m);m.vendor=0x10134208;m.subsystem=0x106b7b00;
        m.bad_bass=fault==0;m.bad_pin=fault==1;m.bad_revision=fault==2;
        m.no_detect=fault==3;m.no_pcm=fault==4;m.no_stereo=fault==5;
        if(fault==6)m.subsystem=0x106b5e00;
        if(fault==7)m.subsystem=0x106b7e00;
        enum hda_profile p=fault==8?HDA_AIR7:fault==9?HDA_PRO11_2:HDA_PRO12_1;
        assert(hda_core_reset(&h,io(&m)));
        assert(!hda_codec_discover(&c,&h,p) && m.mutations==0);
    }
    for(unsigned fault=0;fault<6;fault++) {
        init(&m);m.vendor=0x10134208;m.subsystem=0x106b5e00;
        if(fault==0)m.bad_bass=true;
        if(fault==1)m.bad_pin=true;
        if(fault==2)m.bad_revision=true;
        if(fault==3)m.subsystem=0x106b7e00;
        if(fault==4)m.subsystem=0x106b6c00;
        assert(hda_core_reset(&h,io(&m)));
        assert(!hda_codec_discover(&c,&h,fault==5?HDA_AIR7:HDA_PRO11_2) && m.mutations==0);
    }
    for(unsigned pins=0;pins<2;pins++) {
        init(&m);m.vendor=0x10134208;m.subsystem=0x106b7e00;m.firmware_pins=pins;
        assert(hda_core_reset(&h,io(&m)));
        assert(!hda_codec_discover(&c,&h,HDA_AIR7_1) && !m.mutations);
        init(&m);m.vendor=0x10134208;m.subsystem=0x106b7d00;m.firmware_pins=pins;
        assert(hda_core_reset(&h,io(&m)) && hda_codec_discover(&c,&h,HDA_AIR7_1));
        assert(c.muted && c.routes==2 && !m.stream[4] && !m.pin_control[0x13]);
    }
    for(unsigned air72=0;air72<2;air72++) for(unsigned pins=0;pins<2;pins++) {
        init(&m);m.vendor=0x10134208;m.subsystem=air72?0x106b7e00:0x106b7d00;m.firmware_pins=pins;
        assert(hda_core_reset(&h,io(&m)) && hda_codec_discover(&c,&h,air72?HDA_AIR7_2:HDA_AIR7));
        assert(c.routes==2 && c.muted && m.gpio_data==0x21 && m.stream[3]==0x10);
        assert(m.pin_control[0x12]==0x40 && !m.pin_control[0x10]);
        assert(hda_codec_route(&c,HDA_HEADPHONES) && c.muted && m.gpio_data==0x20);
        assert(m.pin_control[0x10]==0xc0 && !m.pin_control[0x12] && m.stream[2]==0x10);
        assert(hda_codec_route(&c,HDA_SPEAKERS) && c.muted && m.gpio_data==0x21);
        assert(!m.stream[4] && !m.stream[5] && !m.pin_control[0x11] && !m.pin_control[0x13] && !m.pin_control[0x14]);
    }
    for(unsigned fault=0;fault<15;fault++) {
        init(&m);m.vendor=0x10134208;m.subsystem=HDA_AIR72_RESET_SSID;
        m.bad_afg=fault==14;
        m.bad_connection=fault==1;m.bad_pin=fault==2;m.bad_revision=fault==3;
        m.mixed_pins=fault==4;m.no_pcm=fault==5;m.no_stereo=fault==6;
        m.bad_gpio=fault==7;m.bad_amp=fault==8;m.firmware_pins=fault==9;
        if(fault==10)put(&m,14,2,2);
        if(fault==11)m.subsystem++;
        if(fault==13)m.subsystem=0x106b7e00;
        assert(hda_core_reset(&h,io(&m)));
        bool ok=hda_codec_discover(&c,&h,fault==12?HDA_AIR7_2:HDA_AIR7_2_RESUME);
        if(!fault || fault==13) {
            assert(ok && c.muted && c.available && c.routes==2 && c.subsystem==m.subsystem);
            assert(hda_codec_route(&c,HDA_HEADPHONES) && c.muted);
        } else assert(!ok && !m.mutations);
    }
    for(unsigned air72=0;air72<2;air72++) for(unsigned fault=0;fault<11;fault++) {
        init(&m);m.vendor=0x10134208;m.subsystem=air72?0x106b7e00:0x106b7d00;
        m.bad_connection=fault==0;m.bad_pin=fault==1;m.bad_revision=fault==2;
        m.mixed_pins=fault==3;m.no_pcm=fault==4;m.no_stereo=fault==5;
        m.bad_gpio=fault==6;m.bad_amp=fault==7;
        if(fault==8)m.subsystem=0x106b7d01;
        if(fault==10 && air72)m.subsystem=0x106b7d00;
        if(fault==9)put(&m,14,2,2);
        assert(hda_core_reset(&h,io(&m)));
        assert(!hda_codec_discover(&c,&h,air72?HDA_AIR7_2:fault==10?HDA_AIR6_1:HDA_AIR7) && !m.mutations);
    }
    for(unsigned air62=0;air62<2;air62++) {
        enum hda_profile profile=air62?HDA_AIR6_2:HDA_AIR6_1;
        unsigned subsystem=air62?0x106b7200:0x106b7100;
        init(&m);m.vendor=0x10134208;m.subsystem=subsystem;
        assert(hda_core_reset(&h,io(&m)) && hda_codec_discover(&c,&h,profile));
        assert(c.routes==2 && c.muted && m.pin_control[0x12]==0x40 && m.pin_control[0x10]==0);
        assert(m.stream[3]==0x10 && m.stream[2]==0 && m.gpio_data==0x21);
        assert(m.gpio_mask==0x31 && m.gpio_direction==0x31);
        assert(m.coefficient[0x33]==1 && m.coefficient[0x34]==0x1c01);
        assert(m.amp[3]==0xb0ff && hda_codec_mute(&c,false) && m.amp[3]==0xb07f);
        assert(hda_codec_route(&c,HDA_HEADPHONES) && c.muted);
        assert(m.pin_control[0x12]==0 && m.pin_control[0x10]==0xc0 && m.gpio_data==0x20);
        assert(m.stream[2]==0x10 && m.stream[3]==0 && m.amp[3]==0xb0ff);
        assert(hda_codec_mute(&c,false) && m.amp[2]==0xb07f && m.amp[0x10]==0xb042);
        assert(hda_codec_route(&c,HDA_SPEAKERS) && c.muted && m.gpio_data==0x21);
        /* No writes to the unused DACs/pins, despite their raw speaker defaults. */
        assert(m.stream[4]==0 && m.stream[5]==0 && m.pin_control[0x11]==0 && m.pin_control[0x13]==0 && m.pin_control[0x14]==0);
        init(&m);m.vendor=0x10134208;m.subsystem=subsystem;m.firmware_pins=true;
        assert(hda_core_reset(&h,io(&m)) && hda_codec_discover(&c,&h,profile));
        assert(c.routes==2 && c.muted && m.stream[3]==0x10 && m.gpio_data==0x21);
        for(unsigned fault=0;fault<10;fault++) {
            init(&m);m.vendor=0x10134208;m.subsystem=subsystem;
            if(fault==0)m.bad_connection=true;
            if(fault==1)m.bad_pin=true;
            if(fault==2)m.bad_revision=true;
            if(fault==3)m.subsystem=air62?0x106b7100:0x106b7200;
            if(fault==4)m.subsystem=0x106b7e00;
            if(fault==5)m.no_pcm=true;
            if(fault==6)m.no_stereo=true;
            if(fault==9)m.mixed_pins=true;
            assert(hda_core_reset(&h,io(&m)));
            enum hda_profile p=fault==7?HDA_AIR7:fault==8?HDA_PRO11_2:profile;
            assert(!hda_codec_discover(&c,&h,p) && m.mutations==0);
        }
    }
    init(&m);m.reset_stuck=true;assert(!hda_core_reset(&h,io(&m))&&h.error==HDA_RESET_TIMEOUT);
    init(&m);m.frozen_clock=true;assert(!hda_core_reset(&h,io(&m))&&m.pauses<=2000000);
    init(&m);assert(hda_core_reset(&h,io(&m)));m.command_stuck=true;
    assert(!hda_core_verb(&h,0,0,0xf00,0,&v)&&h.error==HDA_COMMAND_TIMEOUT&&!h.ready);
    unsigned writes=m.writes;assert(!hda_core_verb(&h,0,0,0xf00,0,&v)&&m.writes==writes);
    init(&m);assert(hda_core_reset(&h,io(&m)));m.wrong_response=true;
    assert(!hda_core_verb(&h,0,0,0xf00,0,&v)&&h.error==HDA_RESPONSE_MISMATCH);
    init(&m);assert(hda_core_reset(&h,io(&m)));assert(hda_core_start(&h,4096,4096,2));
    m.stop_stuck=true;assert(!hda_core_stop(&h)&&h.playing&&!h.ready);
    init(&m);assert(hda_core_reset(&h,io(&m)));assert(hda_core_start(&h,4096,4096,2));
    put(&m,0xc3,1,0x10);assert(!hda_core_position(&h,&v)&&h.error==HDA_STREAM_ERROR&&!h.playing);
    pro81_speakers();
    puts("hda: reset timing, codec profiles, stale responses, DMA and bounded fault paths passed");
}
