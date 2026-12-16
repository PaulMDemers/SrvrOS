/* Independent expected panel and EFI values for the register models. */
#ifdef SRVROS_AIR71_SCANOUT
#define FIX_FENCE 0x021ff02b00000001ull
#define FIX_PLANE 0x98000400u
#define FIX_STRIDE 5632u
#define FIX_FIRST 1056u
#define FIX_PAGES 1184u
#define FIX_SUBSYSTEM 0x011a106bu
#define FIX_WIDTH 1366u
#define FIX_HEIGHT 768u
#define FIX_SOURCE 0x055502ffu
#else
#define FIX_FENCE 0x021ff02f00000001ull
#define FIX_PLANE 0xd8000400u
#define FIX_STRIDE 6144u
#define FIX_FIRST 1356u
#define FIX_PAGES 1484u
#define FIX_SUBSYSTEM 0x011b106bu
#define FIX_WIDTH 1440u
#define FIX_HEIGHT 900u
#define FIX_SOURCE 0x059f0383u
#endif
