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

/* Revision 8. Each count is terminated by a long light. Only row 4
 * certifies a halted controller at the saved register address. */
enum air72_pci_signal {
    AIR_WAKE_INCOMPLETE = 11, AIR_USB_IDENTITY = 12, AIR_USB_COMMAND = 13, AIR_USB_ADDRESS = 14,
    AIR_ROOT_IDENTITY = 21, AIR_ROOT_ENDPOINT = 22, AIR_ROOT_BRIDGE = 23, AIR_USB_FENCE = 24,
    AIR_USB_ASSIGN = 31, AIR_USB_DECODE = 32, AIR_USB_LAYOUT = 33, AIR_USB_HALT = 34,
    AIR_PCI_COMMANDS = 41, AIR_PCI_SAME = 42, AIR_PCI_ROOT = 43, AIR_PCI_CHILD = 44
};

#endif
