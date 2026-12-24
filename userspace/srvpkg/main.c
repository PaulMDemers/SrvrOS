#include <srvros/account_store_session.h>
#include "repository.h"

#include <srvros/profile_session.h>
#include <stdio.h>

static void maintain_profile(const char *home) {
    char *args[] = {"srvpkg", "auto-remove", "sweep", NULL};
    const char *error = package_repository(home, 3, args);
    if (error) fprintf(stderr, "Automatic profile maintenance deferred. %s\n", error);
}

/* A manual catalog check remains metadata-only. App updates require a
 * successful online catalog check and a second per-installation opt-in. */
static const char *check_updates(const char *home, const char *name) {
    char *refresh[] = {"srvpkg", "auto-refresh", "check", NULL};
    char *upgrade[] = {"srvpkg", "auto-update", "check", NULL};
    const char *error = package_repository_for(home, 3, refresh, name);
    if (error) srv_package_log(home, "refresh", NULL, NULL, error, NULL);
    else error = package_repository_for(home, 3, upgrade, name);
    return error;
}

/* A broken mirror must not starve the remaining sources. Each invocation
 * reacquires the lock and checks the current policy for that source. */
static const char *all_sources(const char *home, int argc, char **argv) {
    struct package_sources list;
    int automatic = !argv;
    const char *error = package_sources(home, &list, automatic);
    if (error) return error;
    if (!list.count) {
        if (automatic) return "No repositories enabled for automatic refresh.";
        puts("No configured repositories.");
        return NULL;
    }
    unsigned succeeded = 0;
    for (unsigned i = 0; i < list.count; i++) {
        const char *name = list.names[i];
        printf("[%s]\n", name);
        error = automatic ? check_updates(home, name) : package_repository_for(home, argc, argv, name);
        if (error) fprintf(stderr, "[%s] %s\n", name, error);
        else succeeded++;
    }
    if (automatic && succeeded) maintain_profile(home);
    return succeeded == list.count ? NULL : "One or more repository sources failed.";
}

#ifndef SRVPKG_HOST
static const char *scheduled_updates(const char *home) {
    return all_sources(home, 0, NULL);
}
#endif

#ifndef SRVPKG_HOST
#include "refresh_schedule.h"
#endif

#include <stdlib.h>

static int usage(int error) {
    fputs("Usage: srvpkg inspect FILE\n"
          "       srvpkg browse\n"
          "       srvpkg ca-update --recover-clock\n"
          "       srvpkg system verify|plan|install FILE [FILE ...]\n"
          "       srvpkg system update [--recover-clock]\n"
          "       srvpkg system search [TEXT]\n"
          "       srvpkg system rotate-root VERSION [--recover-clock]\n"
          "       srvpkg system plan|install --repo PACKAGE-ID [PACKAGE-ID ...]\n"
          "       srvpkg system upgrade [--plan]\n"
          "       srvpkg system hold|unhold PACKAGE-ID\n"
          "       srvpkg system holds\n"
          "       srvpkg system auto-update status|refresh-only|plan|check|disable\n"
          "       srvpkg system auto-update enable [--with-dependencies]\n"
          "       srvpkg system remove PACKAGE-ID [PACKAGE-ID ...]\n"
          "       srvpkg system list|check|rollback|recover|clean\n"
          "       srvpkg verify FILE\n"
          "       srvpkg install FILE\n"
          "       srvpkg [--source NAME] source|update|search|plan|download|install --repo|list --upgradable|upgrade|auto-refresh|auto-update ...\n"
          "       srvpkg [--source NAME] update --recover-clock\n"
          "       srvpkg [--source NAME] rotate-root VERSION [--recover-clock]\n"
          "       srvpkg sources | update --all | search --all TEXT | auto-update check --all\n"
          "       srvpkg update [https://HOST[:PORT] ROOT-FILE [CA.pem|--system-ca]]\n"
          "       srvpkg update http://IPv4:PORT ROOT-FILE\n"
          "       srvpkg auto-refresh enable|disable|status|check\n"
          "       srvpkg auto-update enable|disable|status PACKAGE-ID\n"
          "       srvpkg auto-update enable PACKAGE-ID --install-missing\n"
          "       srvpkg auto-update plan [PACKAGE-ID]\n"
          "       srvpkg auto-update check\n"
          "       srvpkg auto-remove enable|disable|status|plan|check\n"
          "       srvpkg auto-clean enable|disable|status|plan|check\n"
          "       srvpkg auto-rollback enable|disable|status\n"
          "       srvpkg auto-rollback enable [--on-crash] [--coordinated]\n"
          "       srvpkg [--source NAME] priority [0-999]\n"
          "       srvpkg candidates PACKAGE-ID\n"
          "       srvpkg --preferred plan|download|install --repo|upgrade ...\n"
          "       srvpkg source\n"
          "       srvpkg cache PACKAGE-ID|--list|--clean\n"
          "       srvpkg plan [--offline] PACKAGE-ID\n"
          "       srvpkg install --offline PACKAGE-ID\n"
          "       srvpkg search TEXT\n"
          "       srvpkg download PACKAGE-ID OUTPUT\n"
          "       srvpkg install --repo PACKAGE-ID\n"
          "       srvpkg list [--upgradable]\n"
          "       srvpkg upgrade --plan PACKAGE-ID [PACKAGE-ID ...]\n"
          "       srvpkg upgrade PACKAGE-ID\n"
          "       srvpkg upgrade --group PACKAGE-ID PACKAGE-ID ...\n"
          "       srvpkg show PACKAGE-ID\n"
          "       srvpkg why PACKAGE-ID\n"
          "       srvpkg check\n"
          "       srvpkg hold PACKAGE-ID\n"
          "       srvpkg unhold PACKAGE-ID\n"
          "       srvpkg holds\n"
          "       srvpkg mark manual|auto PACKAGE-ID\n"
          "       srvpkg history [PACKAGE-ID] [--failed]\n"
          "       srvpkg rollback PACKAGE-ID\n"
          "       srvpkg rollback --group PACKAGE-ID PACKAGE-ID ...\n"
          "       srvpkg clean\n"
          "       srvpkg remove PACKAGE-ID\n"
          "       srvpkg revoked\n"
          "       srvpkg publisher-policy FILE SHA256\n"
          "       srvpkg trust PUBLIC-KEY-FILE PUBLISHER\n", error ? stderr : stdout);
    return error;
}

static int fail(const char *error) {
    fprintf(stderr, "srvpkg: %s\n", error);
    return 1;
}

static int list_installed(const char *home) {
    struct srv_package_inventory *inventory = malloc(sizeof(*inventory));
    if (!inventory) return fail("Not enough memory to list packages.");
    const char *error = srv_package_store_error(srv_package_list(home, inventory));
    if (!error && !inventory->count) puts("No installed profile packages.");
    if (!error && inventory->count) {
        puts("Package\tRelease\tApplication\tSigner");
        for (unsigned i = 0; i < inventory->count; i++) {
            const struct srv_package_listing *item = inventory->items + i;
            printf("%s\t%s-%u\t%s\t%s\n", item->package.id, item->package.version,
                item->package.revision, item->application, item->signer);
        }
    }
    free(inventory);
    return error ? fail(error) : 0;
}

static int rollback_group(const char *home, unsigned count, char **ids) {
    if (!home) return fail("An active persistent profile is required.");
    if (count > SRV_PACKAGE_GROUP_MAX) return fail("Too many packages for group rollback.");
    struct srv_package_inventory *inventory = malloc(sizeof(*inventory));
    if (!inventory) return fail("Cannot allocate package inventory.");
    struct srv_package_listing *items[SRV_PACKAGE_GROUP_MAX] = {0};
    const char *error = srv_package_store_error(srv_package_list(home, inventory));
    for (unsigned i = 0; !error && i < count; i++) {
        for (unsigned j = 0; j < inventory->count; j++)
            if (!strcmp(ids[i], inventory->items[j].package.id)) items[i] = inventory->items + j;
        if (!items[i]) error = "Package is not active in this profile.";
    }
    if (!error) error = srv_package_store_error(srv_package_rollback_group(home, items, count));
    for (unsigned i = 0; i < count; i++)
        srv_package_log(home, "rollback", ids[i], error ? NULL : &items[i]->package, error, "group");
    if (!error) for (unsigned i = 0; i < count; i++)
        printf("Activated %s %s-%u.\n", ids[i], items[i]->package.version, items[i]->package.revision);
    free(inventory);
    if (!error) maintain_profile(home);
    return error ? fail(error) : 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) return usage(0);
    struct srv_profile_session profile;
    const char *home = srv_profile_session_from_env(&profile) && srv_profile_has_store(&profile) ? profile.home : NULL;
#ifndef SRVPKG_HOST
    if (argc == 2 && !strcmp(argv[1], "--catalog-worker")) {
        if (!home) return fail("An active persistent profile is required.");
        return refresh_loop("srvpkg", "catalog verified.", scheduled_updates, home);
    }
    if ((argc == 1 && !strcmp(srv_bundle_entry_name(argv[0]), "packages")) ||
        (argc == 2 && !strcmp(argv[1], "browse"))) return package_browser(home);
    if (argc > 0 && !strcmp(srv_bundle_entry_name(argv[0]), "packages"))
        return package_review(argc > 1 ? argv[1] : NULL, home);
    if ((argc == 2 || argc == 3) && !strcmp(argv[1], "review")) return package_review(argv[2], home);
#endif
    if (argc == 3 && !strcmp(argv[1], "ca-update") && !strcmp(argv[2], "--recover-clock")) {
        char *bundle = NULL;
        const char *error = repo_load_ca(&bundle, CA_RECOVER);
        free(bundle);
        return error ? fail(error) : 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "system")) {
        if (argc < 3) return usage(2);
        const char *error = package_system(argc - 2, argv + 2);
        return error ? fail(error) : 0;
    }
    const char *name = "default";
    int selected = argc >= 2 && !strcmp(argv[1], "--source");
    if (argc >= 2 && !strcmp(argv[1], "--preferred")) {
        name = NULL;
        selected = 1;
        argc--;
        argv++;
        if (!((argc == 3 && (!strcmp(argv[1], "plan") || !strcmp(argv[1], "upgrade"))) ||
              (argc == 4 && (!strcmp(argv[1], "download") ||
               (!strcmp(argv[1], "install") && !strcmp(argv[2], "--repo")) ||
               (!strcmp(argv[1], "upgrade") && !strcmp(argv[2], "--plan")))))) return usage(2);
    } else if (selected) {
        if (argc < 4) return usage(2);
        name = argv[2];
        argc -= 2;
        argv += 2;
        if (strcmp(argv[1], "priority") && strcmp(argv[1], "rotate-root") && strcmp(argv[1], "update") && strcmp(argv[1], "source") && strcmp(argv[1], "search") &&
            strcmp(argv[1], "plan") && strcmp(argv[1], "cache") && strcmp(argv[1], "download") && strcmp(argv[1], "upgrade") &&
            strcmp(argv[1], "auto-update") && strcmp(argv[1], "auto-refresh") &&
            !(argc == 4 && !strcmp(argv[1], "install") && (!strcmp(argv[2], "--repo") || !strcmp(argv[2], "--offline"))) &&
            !(argc == 3 && !strcmp(argv[1], "list") && !strcmp(argv[2], "--upgradable"))) return usage(2);
    } else if ((argc == 2 && !strcmp(argv[1], "sources")) ||
               (argc == 3 && !strcmp(argv[1], "update") && !strcmp(argv[2], "--all")) ||
               (argc == 4 && !strcmp(argv[1], "search") && !strcmp(argv[2], "--all")) ||
               (argc == 4 && !strcmp(argv[1], "auto-update") && !strcmp(argv[2], "check") &&
                !strcmp(argv[3], "--all"))) {
        if (!home) return fail("An active persistent profile is required.");
        int automatic = !strcmp(argv[1], "auto-update");
        char *args[] = {"srvpkg", argc == 2 ? "source" : argv[1], argc == 4 ? argv[3] : NULL, NULL};
        const char *error = all_sources(home, argc == 4 ? 3 : 2, automatic ? NULL : args);
        return error ? fail(error) : 0;
    }
    if ((argc == 3 && (!strcmp(argv[1], "show") || !strcmp(argv[1], "why"))) ||
        (argc == 2 && !strcmp(argv[1], "check"))) {
        if (!home) return fail("An active persistent profile is required.");
        const char *error = package_diagnose(home, argv[1], argc == 3 ? argv[2] : NULL);
        return error ? fail(error) : 0;
    }
    if (argc == 4 && !strcmp(argv[1], "mark") &&
        (!strcmp(argv[2], "manual") || !strcmp(argv[2], "auto"))) {
        if (!home) return fail("An active persistent profile is required.");
        if (!srv_bundle_id_valid(argv[3])) return fail("Invalid package ID.");
        int automatic = !strcmp(argv[2], "auto");
        struct srv_package_identity release;
        enum srv_package_store_result result = srv_package_mark(home, argv[3], automatic, &release);
        const char *error = srv_package_store_error(result);
        if (result == SRV_PACKAGE_DEPENDENCY) error = "No active package requires this exact release.";
        if (result == SRV_PACKAGE_CONFLICT) error = "Cannot mark a legacy or rollback-protected installation automatic.";
        srv_package_log(home, automatic ? "mark-auto" : "mark-manual", argv[3],
                        error ? NULL : &release, error, NULL);
        if (error) return fail(error);
        printf("Marked %s %s.\n", argv[3], automatic ? "automatic" : "manual");
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "history")) {
        if (!home) return fail("An active persistent profile is required.");
        const char *id = NULL;
        int failed = 0;
        for (int i = 2; i < argc; i++) {
            if (!failed && !strcmp(argv[i], "--failed")) failed = 1;
            else if (!id && argv[i][0] != '-' && srv_bundle_id_valid(argv[i])) id = argv[i];
            else return usage(2);
        }
        const char *error = srv_package_history(home, id, failed);
        return error ? fail(error) : 0;
    }
    if (argc >= 5 && !strcmp(argv[1], "rollback") && !strcmp(argv[2], "--group"))
        return rollback_group(home, argc - 3, argv + 3);
    if ((argc == 3 && !strcmp(argv[1], "rotate-root")) ||
        (argc == 4 && !strcmp(argv[1], "rotate-root") && !strcmp(argv[3], "--recover-clock")) ||
        ((argc == 2 || argc == 4 || argc == 5) && !strcmp(argv[1], "update")) ||
        (argc == 3 && !strcmp(argv[1], "update") && !strcmp(argv[2], "--recover-clock")) ||
        ((argc == 4 || argc == 5) && !strcmp(argv[1], "auto-rollback") && !strcmp(argv[2], "enable") &&
         ((!strcmp(argv[3], "--on-crash") && (argc == 4 || !strcmp(argv[4], "--coordinated"))) ||
          (!strcmp(argv[3], "--coordinated") && (argc == 4 || !strcmp(argv[4], "--on-crash"))))) ||
        (argc == 3 && !strcmp(argv[1], "auto-rollback") &&
         (!strcmp(argv[2], "enable") || !strcmp(argv[2], "disable") || !strcmp(argv[2], "status"))) ||
        (argc == 3 && (!strcmp(argv[1], "auto-remove") || !strcmp(argv[1], "auto-clean")) &&
         (!strcmp(argv[2], "enable") || !strcmp(argv[2], "disable") || !strcmp(argv[2], "status") ||
          !strcmp(argv[2], "plan") || !strcmp(argv[2], "check"))) ||
        (argc == 3 && !strcmp(argv[1], "auto-refresh") &&
         (!strcmp(argv[2], "enable") || !strcmp(argv[2], "disable") ||
          !strcmp(argv[2], "status") || !strcmp(argv[2], "check"))) ||
        (argc == 5 && !strcmp(argv[1], "auto-update") && !strcmp(argv[2], "enable") &&
         !strcmp(argv[4], "--install-missing")) ||
        (argc == 4 && !strcmp(argv[1], "auto-update") &&
         (!strcmp(argv[2], "enable") || !strcmp(argv[2], "disable") || !strcmp(argv[2], "status"))) ||
        ((argc == 3 || argc == 4) && !strcmp(argv[1], "auto-update") && !strcmp(argv[2], "plan")) ||
        (argc == 3 && !strcmp(argv[1], "auto-update") && !strcmp(argv[2], "check")) ||
        (argc == 3 && !strcmp(argv[1], "list") && !strcmp(argv[2], "--upgradable")) ||
        ((argc == 2 || argc == 3) && !strcmp(argv[1], "priority")) ||
        (argc == 3 && !strcmp(argv[1], "candidates")) ||
        (argc == 3 && !strcmp(argv[1], "cache")) ||
        (argc == 4 && (!strcmp(argv[1], "plan") || !strcmp(argv[1], "install")) && !strcmp(argv[2], "--offline")) ||
        (argc == 3 && !strcmp(argv[1], "upgrade")) ||
        (argc >= 4 && !strcmp(argv[1], "upgrade") && !strcmp(argv[2], "--plan")) ||
        (argc >= 5 && !strcmp(argv[1], "upgrade") && !strcmp(argv[2], "--group")) ||
        (argc == 2 && (!strcmp(argv[1], "source") || !strcmp(argv[1], "holds"))) ||
        (argc == 3 && (!strcmp(argv[1], "hold") || !strcmp(argv[1], "unhold"))) ||
        (argc == 3 && (!strcmp(argv[1], "search") || !strcmp(argv[1], "plan"))) ||
        (argc == 4 && (!strcmp(argv[1], "download") ||
                       (!strcmp(argv[1], "install") && !strcmp(argv[2], "--repo"))))) {
        if (!home) return fail("An active persistent profile is required.");
        int automatic = argc == 3 && !strcmp(argv[1], "auto-update") && !strcmp(argv[2], "check");
        const char *error = automatic ? check_updates(home, name) : package_repository_for(home, argc, argv, name);
        if (!error && automatic) maintain_profile(home);
        if (!strcmp(argv[1], "install")) {
            if (error) srv_package_log(home, "install", argv[3], NULL, error, NULL);
            else package_clean_after_install(home);
        }
        if (!error && !strcmp(argv[1], "upgrade") && strcmp(argv[2], "--plan"))
            package_clean_after_install(home);
        return error ? fail(error) : 0;
    }
    if (selected) return usage(2);
    int inspect = argc == 3 && !strcmp(argv[1], "inspect");
    int verify = argc == 3 && !strcmp(argv[1], "verify");
    int install = argc == 3 && !strcmp(argv[1], "install");
    int remove = argc == 3 && !strcmp(argv[1], "remove");
    if (argc == 4 && !strcmp(argv[1], "publisher-policy")) {
        if (!home) return fail("An active persistent profile is required.");
        const char *error = package_policy(home, argv[2], argv[3]);
        if (error) return fail(error);
        puts("Applied publisher policy.");
        return 0;
    }
    int trust = argc == 4 && !strcmp(argv[1], "trust");
    if (argc == 2 && !strcmp(argv[1], "revoked")) {
        if (!home) return fail("An active persistent profile is required.");
        struct srv_package_inventory *inventory = malloc(sizeof(*inventory));
        if (!inventory) return fail("Not enough memory to check releases.");
        const char *error = srv_package_store_error(srv_package_list(home, inventory));
        unsigned count = 0;
        if (!error) for (unsigned i = 0; i < inventory->count; ++i) {
            const struct srv_package_listing *item = inventory->items + i;
            int status = repo_revoked(home, item, NULL);
            if (status < 0) { error = "Cannot read publisher policy."; break; }
            if (status) {
                printf("Revoked %s %s-%u. Replace or remove.\n", item->package.id,
                       item->package.version, item->package.revision);
                ++count;
            }
        }
        free(inventory);
        if (error) return fail(error);
        if (!count) puts("No revoked profile packages.");
        return 0;
    }
    int list = argc == 2 && !strcmp(argv[1], "list");
    int rollback = argc == 3 && !strcmp(argv[1], "rollback");
    int clean = argc == 2 && !strcmp(argv[1], "clean");
    if (!inspect && !verify && !install && !remove && !trust && !list && !rollback && !clean) return usage(2);
    if (!inspect && !home) return fail("An active persistent profile is required.");
    if (list) return list_installed(home);
    if (rollback) {
        struct srv_package_identity release;
        const char *error = srv_package_store_error(srv_package_rollback(home, argv[2], &release));
        srv_package_log(home, "rollback", argv[2], error ? NULL : &release, error, NULL);
        if (error) return fail(error);
        printf("Activated %s %s-%u in profile %s.\n",
            release.id, release.version, release.revision, profile.id[0] ? profile.id : profile.home);
        maintain_profile(home);
        return 0;
    }
    if (clean) {
        const char *error = package_clean(home, 0, 0);
        return error ? fail(error) : 0;
    }
    if (trust) {
        char fingerprint[65];
        const char *error = package_trust(home, argv[2], argv[3], fingerprint);
        if (error) return fail(error);
        printf("Trusted %s (%s) for profile %s.\n", argv[3], fingerprint, profile.id[0] ? profile.id : profile.home);
        return 0;
    }
    if (remove) {
        const char *error = srv_package_store_error(srv_package_remove(home, argv[2]));
        srv_package_log(home, "remove", argv[2], NULL, error, NULL);
        if (error) return fail(error);
        printf("Removed %s from profile %s.\n", argv[2], profile.id[0] ? profile.id : profile.home);
        maintain_profile(home);
        return 0;
    }
    struct package *pkg = calloc(1, sizeof(*pkg));
    if (!pkg) return fail("Not enough memory to read the package.");
    const char *error = package_read(pkg, argv[2], inspect ? NULL : home);
    if (install) {
        const struct srv_package_identity *release = error ? NULL : &pkg->receipt.package;
        if (!error) error = package_install(pkg, home, 0);
        if (error) srv_package_log(home, "install", NULL, release, error, NULL);
    }
    if (!error) {
        const struct srv_package_identity *item = &pkg->receipt.package;
        printf("%s\nPackage: %s %s-%u\nApplication: %s\nScope: profile\nPayload: %u bytes\n",
            pkg->name, item->id, item->version, item->revision, pkg->application, pkg->unpacked_size);
        for (unsigned i = 0; i < pkg->receipt.dependencies; i++) {
            char description[PACKAGE_REQUIREMENT_BYTES];
            package_requirement(&pkg->receipt, i, description);
            printf("Requires: %s\n", description);
        }
        if (inspect) {
            puts("Publisher: unverified");
            for (unsigned i = 0; i < pkg->signatures; i++)
                printf("Claimed signer: %s\n", pkg->signatures_by_key[i].key);
        } else {
            printf("Publisher: %s (%s)\n%s\n", pkg->publisher, pkg->receipt.signer,
                install ? "Package active." : "Signature, payload and application verified.");
        }
    }
    package_release(pkg);
    if (!error && install) package_clean_after_install(home);
    return error ? fail(error) : 0;
}
