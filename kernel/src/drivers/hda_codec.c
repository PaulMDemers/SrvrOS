#include <srvros/hda_codec.h>

#define PRO81_HEADPHONE_GPIO 2u
#define PRO81_SPEAKER_GPIO 8u
#define PRO81_OUTPUT_GPIOS (PRO81_HEADPHONE_GPIO|PRO81_SPEAKER_GPIO)

static bool verb(struct hda_codec *c,unsigned node,unsigned op,unsigned value,uint32_t *out) {
    uint32_t ignored;
    return hda_core_verb(c->controller,c->address,node,op,value,out?out:&ignored);
}
static bool parameter(struct hda_codec *c,unsigned node,unsigned id,uint32_t *out) {
    return verb(c,node,0xf00,id,out);
}
static bool power_on(struct hda_codec *c,unsigned node) {
    if(!verb(c,node,0x705,0,0)) return false;
    for(unsigned attempt=0;attempt<20;attempt++) {
        uint32_t state;
        if(!verb(c,node,0xf05,0,&state)) return false;
        if(state&0x100) { c->controller->error=HDA_POWER;return false; }
        if(!(state&0xff)) return true;
        if(!hda_core_delay(c->controller,5000)) return false;
    }
    c->controller->error=HDA_POWER;return false;
}
static bool amp(struct hda_codec *c,unsigned node,uint32_t caps,uint32_t acaps,bool mute) {
    if(!(caps&4)) return true;
    unsigned unity=acaps&127, steps=(acaps>>8)&127;
    if(unity>steps) return false;
    return verb(c,node,0x300,0xb000|unity|(mute?128:0),0);
}
static bool validate_route(struct hda_codec *c,unsigned r) {
    uint32_t pincap,connections,pcm,formats;
    if(!parameter(c,c->pin[r],9,&c->pin_caps[r]) ||
       !parameter(c,c->dac[r],9,&c->dac_caps[r]) ||
       !parameter(c,c->pin[r],12,&pincap) ||
       !parameter(c,c->pin[r],14,&connections) || connections!=1 ||
       !verb(c,c->pin[r],0xf02,0,&connections) || connections!=c->dac[r] ||
       ((c->pin_caps[r]>>20)&15)!=4 || ((c->dac_caps[r]>>20)&15)!=0 ||
       !(c->dac_caps[r]&1) || !(pincap&16)) return false;
    unsigned format_node=(c->dac_caps[r]&16)?c->dac[r]:c->afg;
    if(!parameter(c,format_node,10,&pcm)||!parameter(c,format_node,11,&formats) ||
       !(pcm&(1<<6)) || !(pcm&(1<<17)) || !(formats&1)) return false;
    if((c->dac_caps[r]&4) && !parameter(c,(c->dac_caps[r]&8)?c->dac[r]:c->afg,18,&c->dac_amp[r])) return false;
    if((c->pin_caps[r]&4) && !parameter(c,(c->pin_caps[r]&8)?c->pin[r]:c->afg,18,&c->pin_amp[r])) return false;
    return true;
}
static bool pro81_identity(struct hda_codec *c) {
    uint32_t revision, gpio_caps, widget;
    if(!parameter(c,0,2,&revision) || revision!=0x100302 ||
       !parameter(c,c->afg,0x11,&gpio_caps) || (gpio_caps&0xff)!=4 ||
       !parameter(c,0x11,9,&widget) || widget!=0xf00040) return false;
    /* Main, headphone and bass in route order. The entire tuple must
     * match the live subsystem. Never rewrite the subsystem or pin defaults. */
    static const uint32_t firmware[]={0x90100120,0x0e2b4030,0x90100121};
    static const uint32_t reset[]={0x901700f0,0x022140f0,0x010140f0};
    const uint32_t *expected=c->subsystem==HDA_PRO81_RESET_SSID ? reset : firmware;
    for(unsigned r=0;r<c->routes;r++) {
        uint32_t config;
        if(!verb(c,c->pin[r],0xf1c,0,&config) || config!=expected[r]) return false;
    }
    return true;
}
static bool pro81_initialize(struct hda_codec *c) {
    uint32_t coefficient;
    if(!power_on(c,c->afg) ||
       !verb(c,c->afg,0xf16,0,&c->gpio_mask) || !verb(c,c->afg,0xf17,0,&c->gpio_direction) ||
       !verb(c,c->afg,0xf15,0,&c->gpio_data)) return false;
    /* CS4206 DAC ramp, FIFO-error mute and high-pass filter. */
    return verb(c,0x11,0x703,1,0) && verb(c,0x11,0x500,3,0) &&
        verb(c,0x11,0x400,0x146a,0) && verb(c,0x11,0xc00,0,&coefficient) && coefficient==0x146a;
}
static bool pro81_speaker_power(struct hda_codec *c,bool enabled) {
    if(c->controller->playing) return false;
    uint32_t data;
    unsigned expected=(c->gpio_data&~PRO81_OUTPUT_GPIOS)|(enabled?PRO81_SPEAKER_GPIO:0);
    return verb(c,c->afg,0x715,expected,0) && verb(c,c->afg,0xf15,0,&data) &&
        (data&PRO81_OUTPUT_GPIOS)==(expected&PRO81_OUTPUT_GPIOS);
}
bool hda_codec_pro81_quiet(struct hda_codec *c) {
    uint32_t data;
    return c && c->pro81 && c->available && c->muted && !c->controller->playing &&
        verb(c,c->afg,0xf15,0,&data) && !(data&PRO81_OUTPUT_GPIOS);
}
static bool discover(struct hda_codec *c,struct hda_core *h,enum hda_profile profile,
                     uint32_t pro81_subsystem) {
    if(!c||!h||!h->ready) return false;
    *c=(struct hda_codec){.controller=h};
    /* This board's analog route is exclusively codec zero. A later
     * HDMI response must never replace its discovery result. */
    unsigned limit = profile == HDA_PRO8_1 ? 1 : 15;
    for(unsigned address=0;address<limit;address++) {
        if(!(h->codecs&(1u<<address))) continue;
        c->address=address;
        uint32_t groups,type;
        if(!parameter(c,0,0,&c->vendor)||!parameter(c,0,4,&groups)) return false;
        /* Initial supported codecs have one AFG, node 1. Unsupported hardware
         * stays untouched: don't guess a speaker GPIO or an analog route. */
        if(groups!=0x10001 || !parameter(c,1,5,&type)||(type&255)!=1) continue;
        c->afg=1;
        if(!verb(c,1,0xf20,0,&c->subsystem)) return false;
        /* The Air7,2 loses the Apple subsystem ID in S3. A reset ID
         * alone cannot identify the board or authorize speaker power. */
        bool air72=profile==HDA_AIR7_2 || profile==HDA_AIR7_2_RESUME;
        bool reset72=profile==HDA_AIR7_2_RESUME && type==0x101 && c->subsystem==HDA_AIR72_RESET_SSID;
        bool air7=address==0 && c->vendor==0x10134208 &&
            (((profile==HDA_AIR7 || profile==HDA_AIR7_1) && c->subsystem==0x106b7d00) ||
             (air72 && (c->subsystem==0x106b7e00 || reset72)));
        bool pro121=profile==HDA_PRO12_1 && address==0 && c->vendor==0x10134208 && c->subsystem==0x106b7b00;
        bool pro=pro121 || (profile==HDA_PRO11_2 && c->vendor==0x10134208 && c->subsystem==0x106b5e00);
        bool air6=c->vendor==0x10134208 &&
            ((profile==HDA_AIR6_1 && c->subsystem==0x106b7100) ||
             (profile==HDA_AIR6_2 && address==0 && c->afg==1 && c->subsystem==0x106b7200));
        c->pro81=profile==HDA_PRO8_1 && address==0 && c->vendor==0x10134206 &&
            c->subsystem==pro81_subsystem && (pro81_subsystem!=HDA_PRO81_RESET_SSID || type==1);
        c->apple=air7 || air6 || pro || (profile==HDA_AIR7 && c->vendor==0x10134208 && c->subsystem==0x106b7e00);
        bool qemu=profile==HDA_GENERIC && (c->vendor==0x1af40012||c->vendor==0x1af40022||c->vendor==0x1af40032);
        if(!c->apple&&!c->pro81&&!qemu) continue;
        c->pin[0]=c->apple?0x12:3; c->dac[0]=c->apple?3:2;
        c->pin[1]=0x10; c->dac[1]=2;
        c->routes=pro?3:c->apple?2:1;
        c->pin[2]=0x13;c->dac[2]=4;
        if(c->pro81) {
            /* Main, inactive headphone, and bass routes in that order. */
            c->routes=3;
            c->pin[0]=0x0b;c->dac[0]=4;
            c->pin[1]=0x09;
            c->pin[2]=0x0a;c->dac[2]=3;
            if(!pro81_identity(c)) return false;
        }
        if(pro || air6 || air7) {
            uint32_t value;
            if(!parameter(c,0,2,&value)||value!=0x100300) return false;
            uint32_t defaults[3];
            for(unsigned r=0;r<c->routes;r++)
                if(!verb(c,c->pin[r],0xf1c,0,&defaults[r])) return false;
            if(air6 || air7) {
                /* Air6 and Air7 Linux init_pin_configs and live codec dump.
                 * Accept complete observed pairs, never a guessed hybrid. */
                bool firmware=defaults[0]==0x90100110 && defaults[1]==0x002b4020;
                bool raw=defaults[0]==0x90170011 && defaults[1]==0x032b401f;
                if(!raw && (reset72 || !firmware)) return false;
            } else if(defaults[0]!=0x90100110 || defaults[1]!=0x002b4020 ||
                      defaults[2]!=0x90100112) return false;
        }
        for(unsigned r=0;r<c->routes;r++) if(!validate_route(c,r)) return false;
        /* Air7: match the complete captured output widgets before power,
         * coefficient or GPIO writes. The other raw speaker pins stay idle. */
        if(air7) {
            uint32_t gpio;
            if(!parameter(c,c->afg,0x11,&gpio) || (gpio&0xffffff)!=0x206 ||
               c->pin_caps[0]!=0x400501 || c->pin_caps[1]!=0x40058d ||
               c->dac_caps[0]!=0xd043d || c->dac_caps[1]!=0xd043d ||
               c->dac_amp[0]!=0x80017f7f || c->dac_amp[1]!=0x80017f7f ||
               c->pin_amp[1]!=0x80034242) return false;
        }
        if(profile==HDA_AIR6_2) {
            uint32_t hp;
            if(!parameter(c,0x10,12,&hp) || hp!=0x1c || c->pin_amp[1]!=0x80034242 ||
               c->dac_amp[0]!=0x80017f7f || c->dac_amp[1]!=0x80017f7f) return false;
        }
        if(pro121) {
            /* Captured main and bass pins, stereo DACs and a sense-capable headphone jack.
             * Validate all three paths before the first codec mutation. */
            for(unsigned r=0;r<3;r++) {
                uint32_t caps;
                if(c->pin_caps[r]!=(r==1?0x40058du:0x400501u) || c->dac_caps[r]!=0xd043d ||
                   !parameter(c,c->pin[r],12,&caps) || caps!=(r==1?0x1cu:0x50u)) return false;
            }
        }
        if(c->pro81) {
            if(!pro81_initialize(c)) return false;
        } else if(c->apple) {
            /* CS4208 A1 coefficient setup, gated by the observed codec + board
             * subsystem. Register values are documented in the audio bring-up
             * note; only explicitly matched boards use these coefficients. */
            if(!power_on(c,1)||!verb(c,0x24,0x703,1,0)||
               !verb(c,0x24,0x500,0x33,0)||!verb(c,0x24,0x400,1,0)||
               !verb(c,0x24,0x500,0x34,0)||!verb(c,0x24,0x400,0x1c01,0)||
               !verb(c,1,0xf16,0,&c->gpio_mask)||!verb(c,1,0xf17,0,&c->gpio_direction)||
               !verb(c,1,0xf15,0,&c->gpio_data)) return false;
            if(!verb(c,1,0x716,c->gpio_mask|1,0)||
               !verb(c,1,0x717,c->gpio_direction|1,0)) return false;
        }
        c->available=true;
        return hda_codec_route(c,HDA_SPEAKERS);
    }
    return false;
}
bool hda_codec_discover(struct hda_codec *c,struct hda_core *h,enum hda_profile profile) {
    return discover(c,h,profile,HDA_PRO81_APPLE_SSID);
}
bool hda_codec_resume_pro81(struct hda_codec *c,uint32_t observed_subsystem) {
    if(!c || !c->controller || c->controller->playing || !c->pro81 || c->available ||
       !c->muted || c->address || c->vendor!=0x10134206 || c->routes!=3 ||
       (c->subsystem!=HDA_PRO81_APPLE_SSID && c->subsystem!=HDA_PRO81_RESET_SSID) ||
       (observed_subsystem!=HDA_PRO81_APPLE_SSID && observed_subsystem!=HDA_PRO81_RESET_SSID))
        return false;
    /* Re-read the identity and validate all connections before power,
     * GPIO or amplifier setup. A change since the wake probe is a fault. */
    return discover(c,c->controller,HDA_PRO8_1,observed_subsystem);
}
bool hda_codec_route(struct hda_codec *c,enum hda_output output) {
    if(!c||!c->available||output>HDA_HEADPHONES || (output==HDA_HEADPHONES&&!c->apple)) return false;
    if(c->controller->playing) return false;
    for(unsigned r=0;r<c->routes;r++) {
        bool active=(r==1)==(output==HDA_HEADPHONES);
        uint32_t caps=c->dac_caps[r];
        if((caps&(1<<10))&&!power_on(c,c->dac[r])) goto fail;
        if((c->pin_caps[r]&(1<<10))&&!power_on(c,c->pin[r])) goto fail;
        if(!amp(c,c->dac[r],caps,c->dac_amp[r],true) ||
           !amp(c,c->pin[r],c->pin_caps[r],c->pin_amp[r],true) ||
           !verb(c,c->dac[r],0x200,0x11,0)||
           !verb(c,c->dac[r],0x706,active?0x10:0,0)||
           !verb(c,c->pin[r],0x707,active?(r==1?0xc0:0x40):0,0)) goto fail;
    }
    if(c->apple&&!verb(c,1,0x715,(c->gpio_data&~1u)|(output==HDA_SPEAKERS),0)) goto fail;
    c->muted=true;
    if(c->pro81) {
        uint32_t mask,direction;
        if(!verb(c,c->afg,0x715,c->gpio_data&~PRO81_OUTPUT_GPIOS,0) ||
           !verb(c,c->afg,0x716,c->gpio_mask|PRO81_OUTPUT_GPIOS,0) ||
           !verb(c,c->afg,0x717,c->gpio_direction|PRO81_OUTPUT_GPIOS,0) ||
           !verb(c,c->afg,0xf16,0,&mask) || (mask&PRO81_OUTPUT_GPIOS)!=PRO81_OUTPUT_GPIOS ||
           !verb(c,c->afg,0xf17,0,&direction) || (direction&PRO81_OUTPUT_GPIOS)!=PRO81_OUTPUT_GPIOS ||
           !hda_codec_pro81_quiet(c)) goto fail;
    }
    c->output=output;return true;
fail:
    c->available=false; return false;
}
bool hda_codec_mute(struct hda_codec *c,bool mute) {
    if(!c||!c->available) return false;
    if(c->pro81 && !mute && c->muted && !pro81_speaker_power(c,true)) goto fail;
    for(unsigned r=0;r<c->routes;r++) {
        if((r==1)!=(c->output==HDA_HEADPHONES)) continue;
        if(!amp(c,c->dac[r],c->dac_caps[r],c->dac_amp[r],mute)||
           !amp(c,c->pin[r],c->pin_caps[r],c->pin_amp[r],mute)) goto fail;
    }
    if(c->pro81 && mute && !pro81_speaker_power(c,false)) goto fail;
    c->muted=mute;return true;
fail:
    if(c->pro81) (void)pro81_speaker_power(c,false);
    c->available=false;return false;
}
bool hda_codec_headphones(struct hda_codec *c,bool *present) {
    uint32_t sense;
    if(!c||!c->available||!c->apple||!present||!verb(c,0x10,0xf09,0,&sense)) return false;
    *present=(sense>>31)!=0; return true;
}
