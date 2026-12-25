/* Optional read-only payload in the second NVS page. No handles, physical
 * addresses or hardware authorization cross the EFI boundary. */
#ifndef PRO121_EFI_AGENTS_H
#define PRO121_EFI_AGENTS_H
#include <stdbool.h>
#include <stdint.h>
struct agent_row {
    uint32_t id, command, present, entries, opens, modes;
    uint32_t drivers, children, exclusive, shared;
    uint32_t protocols, clients, managers, gops, gop_entries, gop_managers;
};
struct agent_report {
    uint32_t magic, checked, released, gops;
    struct agent_row rows[3];
};
_Static_assert(sizeof(struct agent_report)==208,"Pro agent wire format");
static inline bool valid_agents(const struct agent_report *a,bool synthetic) {
    static const uint32_t ids[]={0x162b8086,0x160c8086,0x9ca08086};
    if(a->magic!=0x31414750 || !a->checked || a->checked>128 ||
       a->released!=a->checked || a->gops>128)return false;
    unsigned seen=0;
    for(unsigned i=0;i<3;i++) {
        const struct agent_row *r=a->rows+i;
        if(!r->present) {
            if(r->id || r->command || r->entries || r->opens || r->modes || r->drivers ||
               r->children || r->exclusive || r->shared || r->protocols || r->clients ||
               r->managers || r->gops || r->gop_entries || r->gop_managers)return false;
            continue;
        }
        seen++;
        if(r->present!=1 || !r->id || r->id==UINT32_MAX || r->command>=65535 ||
           (!synthetic && r->id!=ids[i]) || r->entries>128 || r->opens<r->entries ||
           (!r->entries && r->opens) || r->modes>63 || !!r->modes!=!!r->entries ||
           r->drivers>r->entries || r->children>16 || r->drivers+r->children>r->entries ||
           r->exclusive>r->entries || !!r->drivers!=!!(r->modes&16) ||
           !!r->children!=!!(r->modes&8) || !!r->exclusive!=!!(r->modes&32) ||
           r->shared>7 || (r->shared&(1u<<i)) || (r->shared && !(r->modes&56)) ||
           r->protocols>64*(1+r->children) || r->clients>128*r->protocols ||
           r->managers>r->clients || r->gops>a->gops || r->gops>1+r->children ||
           r->gop_entries>128*r->gops || r->gop_managers>r->gop_entries ||
           r->clients+r->gop_entries+r->entries>256*(1+r->children))return false;
        for(unsigned j=0;j<3;j++)
            if(!!(r->shared&(1u<<j))!=!!(a->rows[j].shared&(1u<<i)))return false;
    }
    return seen<=a->checked && (synthetic || a->rows[0].present);
}
void pro121_print_agents(void);
bool pro121_providers_complete(void);
#endif
