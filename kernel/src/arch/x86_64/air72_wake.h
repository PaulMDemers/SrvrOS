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

/* Revision 7. Two counts of 1..4, each with a long end marker.
 * Row 3 means bus mastering was already off, row 4 means it was
 * withdrawn here. Both rows require the same halted controller checks. */
enum air72_pci_signal {
    AIR_WAKE_INCOMPLETE = 11, AIR_USB_IDENTITY = 12, AIR_USB_COMMAND = 13, AIR_USB_FENCE = 14,
    AIR_USB_ADDRESS = 21, AIR_USB_DECODE = 22, AIR_USB_LAYOUT = 23, AIR_USB_HALT = 24,
    AIR_PCI_COMMANDS = 31, AIR_PCI_SAME = 32, AIR_PCI_ROOT = 33, AIR_PCI_CHILD = 34,
    AIR_PCI_REVOKED_OFFSET = 10
};

#endif
