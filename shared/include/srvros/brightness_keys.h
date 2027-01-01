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
#define SRV_LIGHT_SENSOR_TRIAL 4
#define SRV_LIGHT_KBD_DIM 259u
#define SRV_LIGHT_KBD_RAISE 260u
#define SRV_LIGHT_KEYBOARD_TRIAL 5
#define SRV_LIGHT_RANGE_TRIAL 6
#define SRV_LIGHT_AUDIO_TRIAL 7
#define SRV_LIGHT_PRO121_KEYS 8
#define SRV_LIGHT_AIR61_KEYS 9
#define SRV_LIGHT_PRO112_KEYS 10
#define SRV_LIGHT_AIR71_KEYS 11
#define SRV_LIGHT_AIR71_KEYLIGHT 12
#define SRV_LIGHT_AIR71_RANGE 13
#define SRV_LIGHT_KBD_QUERY 261u
#define SRV_LIGHT_IDLE_DIM 262u
#define SRV_LIGHT_RESTORE 263u
#define SRV_LIGHT_IDLE_BEGIN 264u /* Keep the panel at the selected level. */
#define SRV_LIGHT_IDLE_MINIMUM 265u /* Lower an already dimmed panel. */
#define SRV_LIGHT_KBD_SET 512u
#endif
