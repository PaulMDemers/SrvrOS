/* Resolve exact dependencies from publisher-verified manifests. Keep the
 * verified payloads alive through activation, without a second mirror fetch. */
#include "repository.h"

#include <stdio.h>
#include <stdlib.h>

#define PLAN_DOWNLOADS 16
#define PLAN_BYTES (64u << 20)

struct node {
    const struct srv_package_identity *release;
    struct package *pkg; /* NULL for a dependency already active in this profile. */
    int complete;
};

struct plan {
    const struct repo_documents *source;
    const char *home;
    const struct repo_catalog *catalog;
    struct srv_package_inventory active;
    struct node nodes[REPO_ITEMS + SRV_BUNDLE_LOOKUP_MAX];
    struct node *order[REPO_ITEMS + SRV_BUNDLE_LOOKUP_MAX];
    unsigned count, ordered, downloads;
    size_t bytes;
};

static int same(const struct srv_package_identity *a, const struct srv_package_identity *b) {
    return !strcmp(a->id, b->id) && !strcmp(a->version, b->version) && a->revision == b->revision;
}

static const char *resolve(struct plan *plan, const struct srv_package_identity *release,
                           const struct repo_target *requested) {
    for (unsigned i = 0; i < plan->count; i++) {
        struct node *previous = &plan->nodes[i];
        if (strcmp(previous->release->id, release->id)) continue;
        if (!same(previous->release, release)) return "Conflicting exact dependency releases.";
        return previous->complete ? NULL : "Dependency cycle in repository packages.";
    }
    if (plan->count == REPO_ITEMS + SRV_BUNDLE_LOOKUP_MAX) return "Too many dependencies.";
    struct node *node = &plan->nodes[plan->count++];
    node->release = release;
    if (!requested) {
        for (unsigned i = 0; i < plan->active.count; i++) {
            if (same(&plan->active.items[i].package, release)) {
                node->complete = 1;
                plan->order[plan->ordered++] = node;
                return NULL;
            }
        }
        for (unsigned i = 0; i < plan->catalog->count; i++) {
            if (same(&plan->catalog->items[i].package, release)) {
                requested = &plan->catalog->items[i];
                break;
            }
        }
        if (!requested) {
            fprintf(stderr, "Required: %s %s-%u\n", release->id, release->version, release->revision);
            return "Exact dependency unavailable in this profile and repository.";
        }
    }

    if (plan->downloads == PLAN_DOWNLOADS) return "Plan exceeds 16 downloaded packages.";
    plan->downloads++;
    struct package *pkg = node->pkg = calloc(1, sizeof(*pkg));
    if (!pkg) return "Cannot allocate package.";
    const char *error = repo_fetch(plan->source, requested, plan->home, pkg, NULL);
    if (error) return error;
    if (pkg->tar_size > PLAN_BYTES - plan->bytes) return "Plan exceeds 64 MiB of expanded archives.";
    plan->bytes += pkg->tar_size;
    for (unsigned i = 0; i + 1 < plan->count; i++) {
        struct package *other = plan->nodes[i].pkg;
        if (other && !strcmp(other->application, pkg->application))
            return "Two packages claim the same application.";
    }
    for (unsigned i = 0; i < pkg->receipt.dependencies; i++) {
        error = resolve(plan, &pkg->receipt.requires[i], NULL);
        if (error) return error;
    }
    node->complete = 1;
    plan->order[plan->ordered++] = node;
    return NULL;
}

static const char *apply(struct plan *plan, int preview) {
    for (unsigned i = 0; i < plan->ordered; i++) {
        struct node *node = plan->order[i];
        const struct srv_package_identity *id = node->release;
        if (node->pkg && !preview) {
            /* The store checks the full original receipt under its install lock,
             * including dependencies and any concurrent changes since planning. */
            const char *error = package_install(node->pkg, plan->home, node != plan->nodes);
            if (error) {
                fprintf(stderr, "Failed to activate %s. Check srvpkg list for completed installs.\n", id->id);
                return error;
            }
        }
        printf("%s %s %s-%u\n", !node->pkg ? "Keep" : preview ? "Install" : "Installed",
               id->id, id->version, id->revision);
    }
    return NULL;
}

const char *repo_install(const struct repo_documents *source, const struct repo_catalog *catalog,
                         const struct repo_target *target, const char *home, int preview) {
    struct plan *plan = calloc(1, sizeof(*plan));
    if (!plan) return "Cannot allocate installation plan.";
    plan->source = source;
    plan->home = home;
    plan->catalog = catalog;
    const char *error = srv_package_store_error(srv_package_list(home, &plan->active));
    if (!error) error = resolve(plan, &target->package, target);
    /* The graph accounts for forward dependencies, some not yet active.
     * Preflight ownership, release and reverse dependency conflicts separately
     * against the current store. Never pass this projection to the installer. */
    for (unsigned i = 0; !error && i < plan->ordered; i++) {
        const struct package *pkg = plan->order[i]->pkg;
        if (!pkg) continue;
        struct srv_package_receipt candidate = pkg->receipt;
        candidate.dependencies = 0;
        error = srv_package_store_error(srv_package_check(home, pkg->application, &candidate));
    }
    if (!error) error = apply(plan, preview);
    for (unsigned i = 0; i < plan->count; i++)
        if (plan->nodes[i].pkg) package_release(plan->nodes[i].pkg);
    free(plan);
    return error;
}
