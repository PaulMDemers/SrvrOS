#ifndef SRVROS_POINTER_CONFIG_H
#define SRVROS_POINTER_CONFIG_H
/* SYS_GUI_POINTER_CONFIG: speed 1..5 and these flags. Only the compositor may
 * change them. Zero leaves typing and trackpad movement independent. */
#define SRV_POINTER_ACCELERATION 1u
#define SRV_POINTER_DISABLE_WHILE_TYPING 2u
#define SRV_POINTER_TAP_CLICK 4u
#define SRV_POINTER_TWO_FINGER_TAP 8u
#define SRV_POINTER_TAPS (SRV_POINTER_TAP_CLICK|SRV_POINTER_TWO_FINGER_TAP)
#define SRV_POINTER_FLAGS 15u
/* Compositor query (speed=0, options=0): zero uses generic preferences.
 * Positive replies carry the recommended speed above the low flag byte. */
#define SRV_POINTER_SPEED_SHIFT 8u
#define SRV_POINTER_AIR62_DEFAULTS ((4u<<SRV_POINTER_SPEED_SHIFT)|SRV_POINTER_ACCELERATION|SRV_POINTER_DISABLE_WHILE_TYPING|SRV_POINTER_TAPS)
#endif
