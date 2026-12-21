#ifndef SRVROS_AIR72_WAKE_H
#define SRVROS_AIR72_WAKE_H

/* Revision 5 terminal signal. Each decimal digit is a short pulse
 * count followed by a long delimiter. Zero is never a signal. */
enum air72_cleanup {
    AIR72_CLEAN = 0,
    AIR72_CONTEXT = 11, AIR72_CONTROL = 12, AIR72_SCI = 13, AIR72_LID_MASK = 14,
    AIR72_EC_BUSY = 21, AIR72_EC_READ = 22, AIR72_ECSS = 23, AIR72_EWLO = 24,
    AIR72_DECODE = 31, AIR72_PADS = 32, AIR72_MASKS = 33, AIR72_STATUS = 34,
    AIR72_PCI_COMMANDS = 41, AIR72_PCI_SAME = 42, AIR72_FIXED = 43, AIR72_PCI_LAYOUT = 44
};

#endif
