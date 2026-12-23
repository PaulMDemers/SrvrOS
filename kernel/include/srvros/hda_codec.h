#ifndef SRVROS_HDA_CODEC_H
#define SRVROS_HDA_CODEC_H
#include <srvros/hda_core.h>
#define HDA_AIR72_RESET_SSID 0x10134208u
#define HDA_PRO81_APPLE_SSID 0x106b1c00u
#define HDA_PRO81_RESET_SSID 0x10134206u
enum hda_output { HDA_SPEAKERS=0, HDA_HEADPHONES=1 };
enum hda_profile { HDA_GENERIC, HDA_AIR7, HDA_PRO11_2, HDA_AIR6_1, HDA_PRO8_1, HDA_PRO12_1, HDA_AIR6_2, HDA_AIR7_2, HDA_AIR7_1, HDA_AIR7_2_RESUME };

struct hda_codec {
    struct hda_core *controller;
    uint32_t vendor, subsystem, gpio_mask, gpio_direction, gpio_data;
    uint8_t address, afg, routes, pin[3], dac[3];
    uint32_t dac_caps[3], pin_caps[3], dac_amp[3], pin_amp[3];
    bool apple, pro81, available, muted;
    enum hda_output output;
};
bool hda_codec_discover(struct hda_codec *,struct hda_core *,enum hda_profile profile);
/* Only a muted, parked CS4206 from a verified boot may use its reset defaults. */
bool hda_codec_resume_pro81(struct hda_codec *, uint32_t observed_subsystem);
bool hda_codec_route(struct hda_codec *,enum hda_output);
bool hda_codec_mute(struct hda_codec *,bool mute);
bool hda_codec_headphones(struct hda_codec *,bool *present);
bool hda_codec_pro81_quiet(struct hda_codec *);
#endif
