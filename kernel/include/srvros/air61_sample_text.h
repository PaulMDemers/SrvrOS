#pragma once
/* Prime trusted code for register sampling and the Pro two-pass rehearsal. */
#if defined(SRVROS_AIR61_REGISTER_SAMPLE) || defined(SRVROS_PRO112_SERIES)
#define AIR61_PRIME_TEXT 1
#define AIR61_SAMPLE_CODE __attribute__((section(".text.air61_sample")))
#else
#define AIR61_SAMPLE_CODE
#endif
