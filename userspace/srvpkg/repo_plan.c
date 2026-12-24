/* Resolve dependencies from publisher-verified manifests. Keep the
 * verified payloads alive through activation, without a second mirror fetch. */
#include "repository.h"

#include <stdio.h>
#include <stdlib.h>

#define PLAN_DOWNLOADS 16
#define PLAN_BYTES (64u << 20)

struct node {
    const struct srv_package_identity *release;
    struct package *pkg; /* NULL for a dependency already active in this profile. */
    int allow_catalog, visiting, complete;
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
    int cache, offline;
};

static struct node *lookup(struct plan *plan, const char *id) {
    for (unsigned i = 0; i < plan->count; i++)
        if (!strcmp(plan->nodes[i].release->id, id)) return plan->nodes + i;
    return NULL;
}

/* Each ID has at most two candidates. Prefer a matching installed release.
 * A later edge can narrow that choice to the catalog release only when all
 * earlier constraints also accepted it. No archive is downloaded twice. */
static const char *resolve(struct plan *plan, const struct srv_package_receipt *parent, unsigned index,
                           const struct repo_target *requested) {
    const struct srv_package_identity *pin = parent ? parent->requires + index : &requested->package;
    struct node *node = lookup(plan, pin->id);
    if (parent) {
        for (unsigned i = 0; i < plan->catalog->count; i++) {
            if (srv_package_satisfies(parent, index, &plan->catalog->items[i].package)) {
                requested = plan->catalog->items + i;
                break;
            }
        }
    }
    if (node) {
        if (!requested) node->allow_catalog = 0;
        if (srv_package_satisfies(parent, index, node->release)) return NULL;
        if (node->pkg || !node->allow_catalog) return "Conflicting dependency releases.";
    } else {
        if (plan->count == REPO_ITEMS + SRV_BUNDLE_LOOKUP_MAX) return "Too many dependencies.";
        node = plan->nodes + plan->count++;
        node->allow_catalog = requested != NULL;
        if (parent) for (unsigned i = 0; i < plan->active.count; i++) {
            if (srv_package_satisfies(parent, index, &plan->active.items[i].package)) {
                node->release = &plan->active.items[i].package;
                return NULL;
            }
        }
    }
    if (!requested) {
        char description[PACKAGE_REQUIREMENT_BYTES];
        package_requirement(parent, index, description);
        fprintf(stderr, "Required: %s\n", description);
        return parent->before[index].revision ? "Dependency range unavailable in this profile and repository." :
            "Exact dependency unavailable in this profile and repository.";
    }
    node->release = &requested->package;
    if (plan->downloads == PLAN_DOWNLOADS) return "Plan exceeds 16 downloaded packages.";
    plan->downloads++;
    struct package *pkg = node->pkg = calloc(1, sizeof(*pkg));
    if (!pkg) return "Cannot allocate package.";
    const char *error = plan->cache >= 0 ?
        repo_cache_fetch(plan->cache, plan->offline, plan->source, requested, plan->home, pkg) :
        repo_fetch(plan->source, requested, plan->home, pkg, NULL);
    if (error) return error;
    if (pkg->tar_size > PLAN_BYTES - plan->bytes) return "Plan exceeds 64 MiB of expanded archives.";
    plan->bytes += pkg->tar_size;
    for (unsigned i = 0; i < plan->count; i++) {
        struct package *other = plan->nodes[i].pkg;
        if (other && other != pkg && !strcmp(other->application, pkg->application))
            return "Two packages claim the same application.";
    }
    for (unsigned i = 0; i < pkg->receipt.dependencies; i++) {
        error = resolve(plan, &pkg->receipt, i, NULL);
        if (error) return error;
    }
    return NULL;
}

/* Defer ordering until shared dependencies have their final selection. */
static const char *order_node(struct plan *plan, struct node *node) {
    if (!node) return "Incomplete installation plan.";
    if (node->complete) return NULL;
    if (node->visiting) return "Dependency cycle in repository packages.";
    node->visiting = 1;
    if (node->pkg) {
        const struct srv_package_receipt *receipt = &node->pkg->receipt;
        for (unsigned i = 0; i < receipt->dependencies; i++) {
            const char *error = order_node(plan, lookup(plan, receipt->requires[i].id));
            if (error) return error;
        }
    }
    node->visiting = 0;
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
                         const struct repo_target *target, const char *home, int preview, int cache, int offline,
                         struct repo_review *review) {
    struct plan *plan = calloc(1, sizeof(*plan));
    if (!plan) return "Cannot allocate installation plan.";
    plan->source = source;
    plan->cache = cache;
    plan->offline = offline;
    plan->home = home;
    plan->catalog = catalog;
    const char *error = srv_package_store_error(srv_package_list(home, &plan->active));
    if (!error) error = resolve(plan, NULL, 0, target);
    if (!error) error = order_node(plan, plan->nodes);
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
    if (!error && review) {
        struct package *downloads[PLAN_DOWNLOADS];
        unsigned count = 0;
        for (unsigned i = 0; i < plan->ordered; ++i)
            if (plan->order[i]->pkg) downloads[count++] = plan->order[i]->pkg;
        error = repo_review_packages(review, downloads, count, preview);
    }
    if (!error) error = apply(plan, preview);
    for (unsigned i = 0; i < plan->count; i++)
        if (plan->nodes[i].pkg) package_release(plan->nodes[i].pkg);
    free(plan);
    return error;
}

/* Confirmation must cover exactly the reviewed downloads, including order,
 * archives and publisher keys. A dependency becoming available locally can
 * change the plan even while the catalog itself stays identical. */
const char *repo_review_packages(struct repo_review *review, struct package **packages,
                                 unsigned count, int preview) {
    if (!review) return NULL;
    const char *changed = "The package plan changed. Review it again.";
    if (!count || count > SRV_PACKAGE_GROUP_MAX || (!preview && count != review->count)) return changed;
    for (unsigned i = 0; i < count; ++i) {
        struct repo_review_item *item = review->items + i;
        const struct package *pkg = packages[i];
        if (!preview) {
            const struct srv_package_identity *actual = &pkg->receipt.package;
            if (strcmp(item->signer, pkg->receipt.signer) || strcmp(item->hash, pkg->receipt.archive) ||
                strcmp(item->publisher, pkg->publisher) || item->size != pkg->unpacked_size ||
                strcmp(item->release.id, actual->id) || strcmp(item->release.version, actual->version) ||
                item->release.revision != actual->revision) return changed;
        } else {
            item->release = pkg->receipt.package;
            strcpy(item->signer, pkg->receipt.signer);
            strcpy(item->publisher, pkg->publisher);
            strcpy(item->hash, pkg->receipt.archive);
            item->size = pkg->unpacked_size;
        }
    }
    review->count = count;
    return NULL;
}
