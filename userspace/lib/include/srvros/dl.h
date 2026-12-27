#ifndef SRVROS_DL_H
#define SRVROS_DL_H

/* Optional hook supplied by a static executable. Return a stable address
 * for a public symbol, or NULL to continue the SDK's normal search. */
#ifdef __cplusplus
extern "C" {
#endif
void *srvros_dl_export(const char *name);
#ifdef __cplusplus
}
#endif
#endif
