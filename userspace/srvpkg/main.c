#include "package.h"

#include <srvros/profile_session.h>

#include <stdio.h>
#include <stdlib.h>

static int usage(int error) {
    fputs("Usage: srvpkg inspect FILE\n"
          "       srvpkg verify FILE\n"
          "       srvpkg install FILE\n"
          "       srvpkg remove PACKAGE-ID\n"
          "       srvpkg trust PUBLIC-KEY-FILE PUBLISHER\n", error ? stderr : stdout);
    return error;
}

static int fail(const char *error) {
    fprintf(stderr, "srvpkg: %s\n", error);
    return 1;
}

int main(int argc, char **argv) {
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) return usage(0);
    struct srv_profile_session profile;
    const char *home = srv_profile_session_from_env(&profile) && profile.id[0] ? profile.home : NULL;
#ifndef SRVPKG_HOST
    if ((argc == 2 || argc == 3) && !strcmp(argv[1], "review")) return package_review(argv[2], home);
#endif
    int inspect = argc == 3 && !strcmp(argv[1], "inspect");
    int verify = argc == 3 && !strcmp(argv[1], "verify");
    int install = argc == 3 && !strcmp(argv[1], "install");
    int remove = argc == 3 && !strcmp(argv[1], "remove");
    int trust = argc == 4 && !strcmp(argv[1], "trust");
    if (!inspect && !verify && !install && !remove && !trust) return usage(2);
    if (!inspect && !home) return fail("An active persistent profile is required.");
    if (trust) {
        char fingerprint[65];
        const char *error = package_trust(home, argv[2], argv[3], fingerprint);
        if (error) return fail(error);
        printf("Trusted %s (%s) for profile %s.\n", argv[3], fingerprint, profile.id);
        return 0;
    }
    if (remove) {
        const char *error = srv_package_store_error(srv_package_remove(home, argv[2]));
        if (error) return fail(error);
        printf("Removed %s from profile %s.\n", argv[2], profile.id);
        return 0;
    }
    struct package *pkg = calloc(1, sizeof(*pkg));
    if (!pkg) return fail("Not enough memory to read the package.");
    const char *error = package_read(pkg, argv[2], inspect ? NULL : home);
    if (!error && install) error = package_install(pkg, home);
    if (!error) {
        const struct srv_package_identity *item = &pkg->receipt.package;
        printf("%s\nPackage: %s %s-%u\nApplication: %s\nScope: profile\nPayload: %u bytes\n",
            pkg->name, item->id, item->version, item->revision, pkg->application, pkg->unpacked_size);
        for (unsigned i = 0; i < pkg->receipt.dependencies; i++) {
            const struct srv_package_identity *dependency = pkg->receipt.requires + i;
            printf("Requires: %s %s-%u\n", dependency->id, dependency->version, dependency->revision);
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
    return error ? fail(error) : 0;
}
