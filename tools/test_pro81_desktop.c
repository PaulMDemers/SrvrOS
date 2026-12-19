#include <assert.h>
#include <stdio.h>
#include <srvros/pro81_desktop.h>

#define RAM "srvros.storage=ram"
#define INSTALLED "srvros.virtio=on srvros.root="
#define ID "01234567-89ab-cdef-0123-456789abcdef"
#define SYSTEM " srvros.root-format=exfat-v1 srvros.root-role=system"
#define AUTH " srvros.auth=desktop srvros.ehci-root=trial"

int main(void) {
    assert(pro81_desktop_select(true, RAM, false) == PRO81_DESKTOP_RAM);
    assert(pro81_desktop_select(true, RAM " srvros.ehci=trackpad", false) == PRO81_DESKTOP_RAM);
    assert(pro81_desktop_select(true, INSTALLED ID SYSTEM AUTH, false) == PRO81_DESKTOP_INSTALLED);
    assert(pro81_desktop_select(true, RAM " srvros.ehci=s3-regular", true) == PRO81_DESKTOP_CHECK);
    const char *refused[] = {NULL, "", RAM " srvros.pro81-display=legacy", RAM " srvros.ehci=display-probe",
        RAM " srvros.ehci=trackpad srvros.audio=hda", RAM " " RAM, INSTALLED, INSTALLED ID SYSTEM,
        INSTALLED "00000000-0000-0000-0000-000000000000" SYSTEM AUTH, INSTALLED "bad" SYSTEM AUTH,
        INSTALLED ID SYSTEM " srvros.auth=recovery", INSTALLED ID SYSTEM AUTH AUTH};
    for (unsigned i=0;i<sizeof refused/sizeof *refused;i++)
        assert(!pro81_desktop_select(true, refused[i], false));
    assert(!pro81_desktop_select(false, RAM, true));
    assert(!pro81_desktop_select(false, INSTALLED ID SYSTEM AUTH, false));
    puts("pro81-desktop: PASS exact RAM, installed and attended profile selection, recovery and foreign refusals");
}
