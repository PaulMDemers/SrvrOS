#ifndef DESKD_VOLUME_KEYS_H
#define DESKD_VOLUME_KEYS_H

/* The caller has already checked that audio is ready and volume is 0..100.
 * Air7,1 keeps a previous selection above its trial limit on Volume Up. */
static inline unsigned desk_volume_key(unsigned fn, unsigned level,
                                       unsigned limit, unsigned *last) {
    if (level) *last = level;
    if (fn == 10) return level ? 0 : (*last ? *last : 10);
    if (fn == 11) return level > 5 ? level - 5 : 0;
    if (fn == 12) return level + 5 < limit ? level + 5 : limit;
    return level;
}
static inline unsigned air71_volume_key(unsigned fn, unsigned level, unsigned *last) {
    return desk_volume_key(fn, level, level > 25 ? level : 25, last);
}
#endif
