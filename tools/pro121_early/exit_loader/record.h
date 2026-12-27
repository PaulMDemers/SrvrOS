#ifndef PRO121_Q35_EXIT_RECORD
#define PRO121_Q35_EXIT_RECORD
#include "compare.h"

// Q35 only, beyond the firmware observation in the reserved handoff page.
#define EXIT_MARKER 2144u
#define EXIT_ARM 2152u
#define EXIT_SLOT 2160u
#define EXIT_COOKIE 0x5133354c4f414445ull
#define EXIT_TAG 0x3154495845353351ull
#define EXIT_SCRATCH 0x8b800000ull

struct exit_record {
    uint64_t tag, boot, source_check, attempts, passes;
    struct sample state;
    uint64_t check;
};
_Static_assert(RECEIPT_OFFSET + sizeof(struct observation) <= EXIT_MARKER &&
               sizeof(struct exit_record) == 96 && EXIT_SLOT + sizeof(struct exit_record) <= 4096,
               "Q35 exit layout");

static inline uint64_t exit_hash(const struct exit_record *r)
{
    const struct sample *s = &r->state;
    const uint64_t words[] = {r->tag, r->boot, r->source_check, r->attempts, r->passes,
                              s->status, s->version, s->cap, s->ecap, s->root, s->irta};
    uint64_t v = 14695981039346656037ull;
    for (unsigned i = 0; i < 11; i++) v = (v ^ words[i]) * 1099511628211ull;
    return v;
}

static inline bool exit_valid(const struct exit_record *r, const struct observation *first)
{
    const uint64_t status = r->state.status;
    return r->tag == EXIT_TAG && r->boot == first->boot && r->source_check == first->check &&
           r->attempts && r->attempts <= 129 && r->passes == 2 && r->check == exit_hash(r) &&
           same_unit_and_pointers(&r->state, &first->before) &&
           (status == 0xc3000000 || status == 0x43000000 || status == 0xc1000000 || status == 0x41000000);
}
#endif
