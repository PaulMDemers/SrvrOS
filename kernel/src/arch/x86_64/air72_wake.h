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

/* Revision 11 reserves row 4 for a verified reset with DMA off.
 * Its suffix is 1 + endpoint change + 2 * bridge change. */
enum air72_pci_signal {
    AIR_WAKE_INCOMPLETE = 11, AIR_USB_IDENTITY = 12, AIR_USB_COMMAND = 12, AIR_USB_ADDRESS = 12,
    AIR_ROOT_IDENTITY = 13, AIR_ROOT_ENDPOINT = 13, AIR_ROOT_BRIDGE = 13,
    AIR_USB_FENCE = 14, AIR_USB_ASSIGN = 14, AIR_USB_DECODE = 14,
    AIR_USB_PROBE = 21, AIR_USB_LEGACY = 22, AIR_USB_BIOS = 23, AIR_USB_SMI = 24,
    AIR_USB_TIMEOUT = 31, AIR_USB_POST = 32, AIR_USB_STALE = 33, AIR_ROOT_POST = 34,
    AIR_ROOT_SAME = 41, AIR_ROOT_BAR_CHANGE = 42, AIR_ROOT_BRIDGE_CHANGE = 43, AIR_ROOT_BOTH = 44
};

#endif
