#pragma once
#if defined(SRVROS_PRO112_PAIR) && (defined(SRVROS_PRO112_REHEARSE) || defined(SRVROS_PRO112_FLIP) || defined(SRVROS_PRO112_PARK_ONCE))
#error "RAM-only pair cannot enable device stores"
#endif
#if defined(SRVROS_PRO112_DUAL) && (!defined(SRVROS_PRO112_REHEARSE) || (defined(SRVROS_PRO112_FLIP) && !defined(SRVROS_PRO112_MOTION)))
#error "Dual binding requires the off-screen transaction"
#endif
#if defined(SRVROS_PRO112_MOTION) && (!defined(SRVROS_PRO112_DUAL) || !defined(SRVROS_PRO112_FLIP))
#error "Motion needs two slots and guarded primary flips"
#endif
/* Backing is packed in physical RAM. In the GGTT each surface starts on
 * a new 1024-PTE boundary with room for the primary plane prefetch. */
enum {
    FRAME112_PAGES=5175,
    SLOT112_PAGES=((FRAME112_PAGES+128+1023)/1024)*1024,
#if defined(SRVROS_PRO112_PAIR) || defined(SRVROS_PRO112_DUAL)
    FRAME112_COUNT=2,
#else
    FRAME112_COUNT=1,
#endif
    RAM112_PAGES=FRAME112_COUNT*FRAME112_PAGES
};
_Static_assert(SLOT112_PAGES==6144 && FRAME112_PAGES*4096==11776*1800,"Retina layout");
