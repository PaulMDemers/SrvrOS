#include <srvros/display_profile.h>
#include <stddef.h>
#include <limine.h>
#include "machine_smbios.h"

/* Keep historical profile gates independent of the strict unified decision.
 * Display hints accept either table. The private radio and Air7 gates have
 * always required a complete pair in every advertised table. */
static struct machine_hints legacy[2];
static enum machine_id agreed;
static struct machine_detection observed;

struct machine_detection machine_current(void) { return observed; }

static bool model(enum machine_id id) {
    return legacy[0].model == id || legacy[1].model == id;
}

static bool pair(enum machine_id id) {
    return legacy[0].pair == id || legacy[1].pair == id;
}

void display_profile_init(const struct limine_smbios_response *smbios,
                          const struct limine_memmap_response *memmap, uint64_t hhdm) {
    const void *entry32 = smbios ? smbios->entry_32 : NULL;
    const void *entry64 = smbios ? smbios->entry_64 : NULL;
    observed = machine_identify(smbios, memmap, hhdm, legacy);
    agreed = entry32 ? legacy[0].pair : legacy[1].pair;
    if (entry64 && legacy[1].pair != agreed) agreed = MACHINE_UNKNOWN;
}

bool display_profile_is_air71_board(void) { return agreed == MACHINE_AIR71; }
bool display_profile_is_air72_board(void) { return agreed == MACHINE_AIR72; }
bool display_profile_is_pro112_board(void) { return pair(MACHINE_PRO112); }
bool display_profile_is_air61_wifi_board(void) { return agreed == MACHINE_AIR61; }
bool display_profile_is_air62_wifi_board(void) { return agreed == MACHINE_AIR62; }

/* Conflicting SMBIOS 2/3 model hints cannot grant either Air6 profile. */
bool display_profile_is_air61(void) { return model(MACHINE_AIR61) && !model(MACHINE_AIR62); }
bool display_profile_is_air62(void) { return model(MACHINE_AIR62) && !model(MACHINE_AIR61); }
bool display_profile_is_air61_board(void) { return display_profile_is_air61() && pair(MACHINE_AIR61); }
bool display_profile_is_air62_board(void) { return display_profile_is_air62() && pair(MACHINE_AIR62); }
bool display_profile_is_pro81(void) { return model(MACHINE_PRO81); }
bool display_profile_is_pro81_board(void) { return pair(MACHINE_PRO81); }

unsigned display_profile_scale(uint64_t width, uint64_t height) {
    bool retina = model(MACHINE_PRO112) || model(MACHINE_PRO121);
    return retina && width >= 2560 && height >= 1600 ? 2 : 1;
}
