#pragma once
#include <srvros/display_resource_audit.h>

/* Internal panel only. Two independent boots of e24fd3b003d41c43.
 * Check offsets and values so a shared list reorder cannot silently change the profile.
 * This predicate does not establish device identity or grant wake access. */
static inline bool pro112_route_matches(const struct display_resource_snapshot *s) {
    static const struct { unsigned offset; uint32_t value; } controls[]={
        {0x70008, 0x00000000},
        {0x71008, 0x00000000},
        {0x72008, 0x00000000},
        {0x7f008, 0xc0000008},
        {0x60400, 0x00030000},
        {0x61400, 0x00030000},
        {0x62400, 0x00030000},
        {0x6f400, 0x82010006},
        {0x70180, 0x98000400},
        {0x71180, 0x00000000},
        {0x72180, 0x00000000},
        {0x70280, 0x00000000},
        {0x71280, 0x00000000},
        {0x72280, 0x00000000},
        {0x70080, 0x00000000},
        {0x71080, 0x00000000},
        {0x72080, 0x00000000},
        {0x68080, 0x00800000},
        {0x68880, 0x00000000},
        {0x69080, 0x00000000},
        {0x64000, 0x80000017},
        {0x64100, 0x00000000},
        {0x64200, 0x00000000},
        {0x64300, 0x00000000},
        {0x64400, 0x00000080},
        {0x41000, 0x80002900},
    };
    _Static_assert(sizeof(controls)/sizeof(controls[0])==DISPLAY_RESOURCE_COUNT,"route length");
    if (!s || s->state!=1 || s->read_count!=DISPLAY_RESOURCE_COUNT ||
        !s->begin || s->end<=s->begin || s->end-s->begin>100000) return false;
    for (unsigned i=0;i<4;i++) {
        uint32_t expected=i ? 0x40000000u : 0xc0000000u;
        if (s->before[i]!=expected || s->after[i]!=expected) return false;
    }
    for (unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i++)
        if (display_resource_offsets[i]!=controls[i].offset || s->raw[i]!=controls[i].value) return false;
    return true;
}

/* Both snapshots must independently match the pinned profile. Timestamps
 * are comparable only within one boot. */
static inline bool pro112_route_pair_matches(const struct display_resource_snapshot *first,
                                              const struct display_resource_snapshot *last) {
    return pro112_route_matches(first) && pro112_route_matches(last) && first->end<last->begin;
}
