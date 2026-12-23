#ifndef SRVROS_AIR72_WAKE_H
#define SRVROS_AIR72_WAKE_H

/* Internal wake cleanup results, independent of the terminal signal. */
enum air72_cleanup {
    AIR72_CLEAN = 0,
    AIR72_CONTEXT = 11, AIR72_CONTROL = 12, AIR72_SCI = 13, AIR72_LID_MASK = 14,
    AIR72_EC_BUSY = 21, AIR72_EC_READ = 22, AIR72_ECSS = 23, AIR72_EWLO = 24,
    AIR72_DECODE = 31, AIR72_PADS = 32, AIR72_MASKS = 33, AIR72_STATUS = 34,
    AIR72_FIXED = 43
};

/* Internal PCI results. Starting with revision 17, the terminal path
 * maps a successful root comparison to the isolated timer result. */
enum air72_pci_signal {
    AIR_WAKE_INCOMPLETE = 11, AIR_USB_IDENTITY = 12, AIR_USB_COMMAND = 12, AIR_USB_ADDRESS = 12,
    AIR_ROOT_IDENTITY = 13, AIR_ROOT_ENDPOINT = 13, AIR_ROOT_BRIDGE = 13,
    AIR_USB_FENCE = 14, AIR_USB_ASSIGN = 14, AIR_USB_DECODE = 14,
    AIR_USB_PROBE = 21, AIR_USB_RESET = 21, AIR_ROOT_BUS = 22,
    AIR_ROOT_COMMAND = 23, AIR_ROOT_FENCE = 24, AIR_ROOT_WRITE = 34,
    AIR_ENDPOINT_HELD = 31, AIR_BRIDGE_HELD = 32, AIR_PREF_HELD = 33, AIR_ROOT_POST = 34,
    AIR_ROOT_SAME = 41, AIR_ENDPOINT_RESTORED = 42, AIR_BRIDGE_RESTORED = 43, AIR_BOTH_RESTORED = 44
};

#endif
