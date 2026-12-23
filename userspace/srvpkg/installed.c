#include "package.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned index_of(const struct srv_package_inventory *inventory, const char *id) {
    for (unsigned i = 0; i < inventory->count; i++)
        if (!strcmp(inventory->items[i].package.id, id)) return i;
    return inventory->count;
}

void package_requirement(const struct srv_package_receipt *receipt, unsigned index,
                         char out[PACKAGE_REQUIREMENT_BYTES]) {
    const struct srv_package_identity *pin = receipt->requires + index;
    const struct srv_package_bound *before = receipt->before + index;
    if (before->revision)
        snprintf(out, PACKAGE_REQUIREMENT_BYTES, "%s >=%s-%u <%s-%u", pin->id, pin->version, pin->revision,
                 before->version, before->revision);
    else snprintf(out, PACKAGE_REQUIREMENT_BYTES, "%s %s-%u", pin->id, pin->version, pin->revision);
}

static void show_pins(const struct srv_package_receipt *receipt, const char *label) {
    for (unsigned i = 0; i < receipt->dependencies; i++) {
        char description[PACKAGE_REQUIREMENT_BYTES];
        package_requirement(receipt, i, description);
        printf("%s: %s\n", label, description);
    }
}

static void show(const struct srv_package_snapshot *snapshot, unsigned index) {
    const struct srv_package_detail *detail = snapshot->details + index;
    const struct srv_package_receipt *receipt = &detail->active;
    const struct srv_package_identity *release = &receipt->package;
    printf("Package: %s %s-%u\nApplication: %s\nSigner: %s\nArchive SHA-256: %s\n",
           release->id, release->version, release->revision, snapshot->inventory.items[index].application,
           receipt->signer, receipt->archive);
    printf("Dependency mark: %s\n", detail->dependency ? "automatic" : "none");
    show_pins(receipt, "Requires");
    const struct srv_package_identity *previous = &detail->rollback.package;
    if (*previous->id) {
        printf("Rollback: %s-%u\n", previous->version, previous->revision);
        show_pins(&detail->rollback, "Rollback requires");
    } else puts("Rollback: none");
}

static int explain_pin(const struct srv_package_receipt *parent, const char *id, const char *kind) {
    for (unsigned i = 0; i < parent->dependencies; i++) {
        const struct srv_package_identity *pin = parent->requires + i;
        if (!strcmp(pin->id, id)) {
            char description[PACKAGE_REQUIREMENT_BYTES];
            package_requirement(parent, i, description);
            printf("%s %s %s-%u requires %s\n", kind, parent->package.id,
                   parent->package.version, parent->package.revision, description);
            return 1;
        }
    }
    return 0;
}

/* Walk incoming edges breadth first. Show every parent of a shared package
 * but expand it only once, even if retained releases introduce a cycle. */
static void why(const struct srv_package_snapshot *snapshot, unsigned index) {
    const struct srv_package_inventory *inventory = &snapshot->inventory;
    unsigned queue[SRV_BUNDLE_LOOKUP_MAX] = {index}, count = 1;
    unsigned char visited[SRV_BUNDLE_LOOKUP_MAX] = {0};
    visited[index] = 1;
    printf("%s: %s\n", inventory->items[index].package.id, snapshot->details[index].dependency ?
           "marked as an automatic dependency" : "no automatic dependency mark");
    for (unsigned next = 0; next < count; next++) {
        const char *id = inventory->items[queue[next]].package.id;
        for (unsigned i = 0; i < inventory->count; i++) {
            const struct srv_package_detail *detail = snapshot->details + i;
            int required = explain_pin(&detail->active, id, "Active");
            if (*detail->rollback.package.id) required |= explain_pin(&detail->rollback, id, "Rollback");
            if (required && !visited[i]) {
                queue[count++] = i;
                visited[i] = 1;
            }
        }
    }
    if (count == 1) puts("No active or rollback release requires this package.");
}

static const char *check(const struct srv_package_snapshot *snapshot) {
    const struct srv_package_inventory *inventory = &snapshot->inventory;
    unsigned pins = 0, errors = 0;
    for (unsigned i = 0; i < inventory->count; i++) {
        const struct srv_package_receipt *parent = &snapshot->details[i].active;
        for (unsigned j = 0; j < parent->dependencies; j++) {
            const struct srv_package_identity *pin = parent->requires + j;
            unsigned k = index_of(inventory, pin->id);
            pins++;
            if (k < inventory->count && srv_package_satisfies(parent, j, &inventory->items[k].package))
                continue;
            errors++;
            char description[PACKAGE_REQUIREMENT_BYTES];
            package_requirement(parent, j, description);
            fprintf(stderr, "%s requires %s", parent->package.id, description);
            if (k == inventory->count) fputs(" (missing).\n", stderr);
            else fprintf(stderr, " (installed %s-%u).\n", inventory->items[k].package.version,
                         inventory->items[k].package.revision);
        }
    }
    if (errors) return "Unsatisfied active package dependencies.";
    printf("Checked %u package(s) and %u active dependency pin(s).\n", inventory->count, pins);
    return NULL;
}

const char *package_diagnose(const char *home, const char *action, const char *id) {
    if (id && !srv_bundle_id_valid(id)) return "Invalid package ID.";
    struct srv_package_snapshot *snapshot = malloc(sizeof(*snapshot));
    if (!snapshot) return "Cannot allocate package inventory.";
    enum srv_package_store_result result = srv_package_snapshot(home, snapshot);
    const char *error = srv_package_store_error(result);
    if (result == SRV_PACKAGE_INVALID || result == SRV_PACKAGE_STORAGE)
        error = "Cannot read installed packages. Check active and rollback bundles and receipts.";
    if (!error && !id) error = check(snapshot);
    else if (!error) {
        unsigned index = index_of(&snapshot->inventory, id);
        if (index == snapshot->inventory.count) error = srv_package_store_error(SRV_PACKAGE_MISSING);
        else if (!strcmp(action, "why")) why(snapshot, index);
        else show(snapshot, index);
    }
    free(snapshot);
    return error;
}
