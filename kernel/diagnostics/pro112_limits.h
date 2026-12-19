#pragma once
#ifdef SRVROS_PRO112_INTERACTIVE
#ifdef PRO112_HOST
#define PRO112_CLIENT_LIMIT 4500
#else
/* Keep the cumulative plane/checkpoint counters away from overflow. */
#define PRO112_CLIENT_LIMIT 1000000000u
#endif
#elif defined(SRVROS_PRO112_APPS)
#define PRO112_CLIENT_LIMIT 3700
#else
#define PRO112_CLIENT_LIMIT 180
#endif
