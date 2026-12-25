#include <assert.h>
#include "../kernel/diagnostics/pro121_efi_agents.h"
int main(void) {
    struct agent_report a={.magic=0x31414750,.checked=26,.released=26,.gops=1};
    assert(!valid_agents(&a,false));
    a.rows[0]=(struct agent_row){.id=0x162b8086,.command=7,.present=1,
        .entries=2,.opens=2,.modes=24,.drivers=1,.children=1,.gops=1};
    assert(valid_agents(&a,false));
#define BAD(field,n) do {struct agent_report changed=a; changed.field=n; assert(!valid_agents(&changed,false));} while(0)
    BAD(checked,25); BAD(released,24); BAD(magic,1); BAD(rows[0].id,1);
    BAD(rows[1].command,1); BAD(rows[0].opens,1); BAD(rows[0].children,0);
    BAD(rows[0].shared,1); BAD(rows[0].shared,2); BAD(rows[0].modes,128);
    BAD(rows[0].gop_managers,1); BAD(rows[0].exclusive,1); BAD(rows[0].protocols,129);
    a.rows[1]=(struct agent_row){.id=0x160c8086,.present=1,.entries=1,.opens=2,
        .modes=48,.drivers=1,.exclusive=1,.shared=1};
    a.rows[0].shared=2;
    assert(valid_agents(&a,false));
    return 0;
}
