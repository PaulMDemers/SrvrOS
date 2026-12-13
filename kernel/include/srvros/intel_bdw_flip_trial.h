#ifndef SRVROS_INTEL_BDW_FLIP_TRIAL_H
#define SRVROS_INTEL_BDW_FLIP_TRIAL_H
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_primary_flip.h>
#include <srvros/scanout_memory.h>

enum bdw_flip_trial_stage {
    BDW_TRIAL_EMPTY, BDW_TRIAL_ORIGINAL, BDW_TRIAL_FORWARD,
    BDW_TRIAL_CANDIDATE, BDW_TRIAL_RETURN, BDW_TRIAL_VERIFY_RETURN
};

struct bdw_flip_trial {
    enum bdw_flip_trial_stage stage;
    struct intel_bdw_primary_flip forward, back;
    struct bdw_edp_baseline_report original, candidate, restored;
    struct scanout_reader reader;
    bool candidate_matched, original_restored, candidate_retired;
};

/* A started leg can lose ownership during its first observation, even
 * before any SURF write is attempted. Keep that lifetime pinned. */
static inline bool intel_bdw_flip_trial_retained(const struct bdw_flip_trial *r)
{
    return r->forward.retained || r->back.retained ||
        (r->forward.p.attempts && !r->original_restored) ||
        r->original.retained || r->candidate.retained || r->restored.retained;
}

struct bdw_flip_trial_io {
    struct bdw_flip_io plane;
    struct bdw_edp_baseline_io crc;
    /* Register a fresh leg while both mappings stay continuously pinned. */
    struct bdw_flip_source *(*admit)(void *ctx, bool returning);
};

/* Blocking, isolated diagnostic only. Provide an original zeroed report and
 * hold both immutable images through the entire call. Even confirmed return
 * leaves lease retirement to the owner. All callbacks must be bounded. */
bool intel_bdw_flip_trial(struct bdw_flip_trial *, const struct bdw_flip_trial_io *,
                          uint32_t expected_candidate_crc);
/* Test a pinned, unchanged alternate alias. The two settled CRCs must differ
 * from the original. The provider independently verifies the entire alias. */
bool intel_bdw_alias_flip_trial(struct bdw_flip_trial *, const struct bdw_flip_trial_io *);
/* Check forward admission against the original lease object and extent.
 * The caller must hold that lease, its backing and all display readers. */
bool intel_bdw_leased_flip_trial(struct bdw_flip_trial *, const struct bdw_flip_trial_io *,
                               uint32_t expected_candidate_crc, const struct scanout_space_token *);
/* Boot fence owner only. Match the original plane at zero and the exact
 * alternate mapping including the fetch tail before posting the flip. */
struct bdw_fenced_trial_owner {
    const void *mapping;
    uint64_t root;
    void *context;
    bool (*held)(void *);
};
bool intel_bdw_fenced_flip_trial(struct bdw_flip_trial *, const struct bdw_flip_trial_io *,
                                 uint32_t expected_candidate_crc, const struct bdw_fenced_trial_owner *);
/* Forward admission supplies &memory->publication.range and its exact extent.
 * After verifying rollback, the provider must independently prove that Pipe A
 * and any associated prefetch can no longer read that candidate. This callback
 * runs under the same plane owner and while the publication reader is pinned.
 * If retirement is uncertain, keep the report and its resources alive. */
bool intel_bdw_mapped_flip_trial(struct bdw_flip_trial *, const struct bdw_flip_trial_io *,
                                 uint32_t expected_candidate_crc, struct scanout_memory *,
                                 const struct scanout_memory_token *,
                                 bool (*retired)(void *, const struct scanout_space_token *,
                                                 const struct intel_bdw_primary_flip *));
#endif
