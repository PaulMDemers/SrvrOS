#ifndef SRVROS_BRIGHTNESS_KEYS_H
#define SRVROS_BRIGHTNESS_KEYS_H
/* GUI_BRIGHTNESS commands reserved for the active compositor.
 * The regular Settings packet continues to accept percentages only. */
#define SRV_LIGHT_ACTIVE 256u
#define SRV_LIGHT_DIM 257u
#define SRV_LIGHT_RAISE 258u
#define SRV_LIGHT_TRIAL 1
#define SRV_LIGHT_DESKTOP 2
#define SRV_LIGHT_POWER_TRIAL 3
#endif
