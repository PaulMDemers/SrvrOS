#ifndef SRVROS_BRIGHTNESS_KEYS_H
#define SRVROS_BRIGHTNESS_KEYS_H
/* GUI_BRIGHTNESS commands reserved for the active attended compositor.
 * The regular Settings packet continues to accept percentages only. */
#define SRV_LIGHT_ACTIVE 256u
#define SRV_LIGHT_DIM 257u
#define SRV_LIGHT_RAISE 258u
#endif
