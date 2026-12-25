/* Release and mapping checks adapted from pro121_efi_import.c. */
#include <srvros/console.h>
#include <limine.h>
#include <stddef.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>

extern volatile struct limine_memmap_request memmap_request;
extern volatile struct limine_hhdm_request hhdm_request;
#ifdef SRVROS_PRO112_EFICLIENTS
/* Use the firmware map observer's request. only one system table is needed. */
extern volatile struct limine_efi_system_table_request pro112_system_request;
#define system_request pro112_system_request
#else
__attribute__((used, section(".limine_requests")))
static volatile struct limine_efi_system_table_request system_request = {
    .id=LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID
};
#endif

__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_file_request file_request = {
    .id=LIMINE_EXECUTABLE_FILE_REQUEST_ID
};
/* Only the exact release directory loaded by the sibling Limine is valid. */
static uint64_t loader_release(void) {
    const struct limine_executable_file_response *r=file_request.response;
    if (!r || r->revision || !r->executable_file || !r->executable_file->path) return 0;
    const char *p=r->executable_file->path;
    static const char prefix[]="/EFI/srvros/", suffix[]="/srvros.elf";
    for (unsigned i=0;i<sizeof(prefix)-1;i++) if (*p++!=prefix[i]) return 0;
    uint64_t id=0;
    for (unsigned i=0;i<16;i++) {
        char c=*p++;
        if (c>='0' && c<='9') id=id*16+(c-'0');
        else if (c>='a' && c<='f') id=id*16+(c-'a'+10);
        else return 0;
    }
    for (unsigned i=0;i<sizeof(suffix);i++) if (*p++!=suffix[i]) return 0;
    return id;
}

#include "pro112_efi_read.h"
struct config_entry { uint64_t guid_lo, guid_hi, address; };
#ifdef SRVROS_PRO112_EFICLIENTS
struct client_group {
    uint32_t entries, first, classes, unclassified, modes, anonymous, managing, parent, targets;
};
struct manager_edge {
    uint8_t source,slot,kind,mode,agent,parent,child,targets;
    uint32_t peers,opens;
};
struct manager_tree {
    uint32_t nodes,agents,edges,protocols,entries,classes;
    struct manager_edge rows[64];
};
struct network_ref {
    uint8_t mode,agent,node,controller,parent,targets,peers,path;
    uint32_t opens;
};
struct network_refs {
    uint32_t count,additional_agents;
    struct network_ref rows[16];
};
struct clients { uint32_t present,entries,opens,modes; };
static const uint16_t sources[]={0x200,0xe2,0xfb,0xa0,0x400,0xe4};
#endif
struct record {
    uint64_t magic, address, release, valid;
    uint32_t rp, link, command, device, ep_link, final, header, ue, ce, extended;
#ifdef SRVROS_PRO112_EFICLIENTS
    uint32_t checked,released,iommu,watchdog;
    struct clients rows[6];
    uint32_t drivers,children,linked,pci_children,shared,targets;
    uint32_t protocols,known,child_entries,child_opens,child_modes,managing,other,child_targets;
    uint32_t interfaces,matched,path_entries,network_entries,path_opens,network_opens;
    struct manager_tree tree;
    struct network_refs refs;
    uint32_t stage,reason,status,index,listed,classes,opened,closed;
    struct client_group groups[4];
#elif defined(SRVROS_PRO112_EFILOG)
    uint32_t selector[3], words[2][4], complete;
#endif
};
#ifdef SRVROS_PRO112_EFICLIENTS
#define PCI_MAGIC 0x112bc4360000000aull
_Static_assert(sizeof(struct record)==1688 && offsetof(struct record,groups)==1544 && offsetof(struct record,rows)==88 &&
               offsetof(struct record,drivers)==184 && offsetof(struct record,protocols)==208 &&
               offsetof(struct record,interfaces)==240 && offsetof(struct record,tree)==264 &&
               offsetof(struct record,refs)==1312 && offsetof(struct record,stage)==1512, "EFI PCI client ABI");

/* Ordinals are assigned in first encounter order. Require reachability
 * from the only linked WLAN child and the same PCI scope per agent. */
static bool valid_tree(const struct record *r, unsigned eligible, unsigned unnamed) {
    const struct manager_tree *t=&r->tree;
    if (!r->valid) {
        static const struct manager_tree empty={0};
        return same(&empty,t,sizeof(empty));
    }
    if (!t->nodes || t->nodes>32 || t->edges>64 || t->agents>t->edges ||
        t->protocols<r->protocols+t->nodes-1 || t->protocols>r->protocols+64*(t->nodes-1) ||
        t->entries<r->child_entries || t->entries>r->child_entries+256*(t->nodes-1) ||
        (t->classes&~255u) || (r->known&~t->classes) ||
        (unsigned)__builtin_popcount(t->classes&~r->known)>t->protocols-r->protocols) return false;
    unsigned nodes=1,agents=0,source=0,slot=0,root=0,parents=0,modes=0,targets=0;
    uint64_t opens=0;
    for (unsigned i=0;i<t->edges;i++) {
        const struct manager_edge *e=&t->rows[i];
        const unsigned named=(unsigned)__builtin_popcount(e->targets);
        if (!e->source || e->source>nodes || e->source<source ||
            !e->slot || e->slot>64 || (source==e->source && e->slot<slot) ||
            (e->kind&(e->kind-1)) || (e->kind&~t->classes) ||
            (e->mode!=8 && e->mode!=16 && e->mode!=32 && e->mode!=48) ||
            !e->agent || e->agent>agents+1 || e->parent>1 ||
            (!!e->child!=(e->mode==8)) || e->child==e->source || e->child>nodes+1 ||
            !e->opens || (e->targets&~eligible) || e->peers<named || e->peers>named+unnamed ||
            (e->parent && !(e->targets&1))) return false;
        for (unsigned j=0;j<i;j++) {
            const struct manager_edge *p=&t->rows[j];
            if (p->source==e->source && p->slot==e->slot && p->kind!=e->kind) return false;
            if (p->agent==e->agent && (p->parent!=e->parent || p->targets!=e->targets || p->peers!=e->peers)) return false;
            if (p->agent!=e->agent && p->parent && e->parent) return false;
        }
        source=e->source;
        slot=e->slot;
        if (e->agent>agents) agents++;
        if (e->child>nodes) nodes++;
        if (source!=1) continue;
        if (slot>r->protocols || (e->kind&~r->known)) return false;
        root++;
        parents+=e->parent;
        modes|=e->mode;
        targets|=e->targets;
        opens+=e->opens;
    }
    static const struct manager_edge blank={0};
    for (unsigned i=t->edges;i<64;i++)
        if (!same(&blank,&t->rows[i],sizeof(blank))) return false;
    return nodes==t->nodes && agents==t->agents && t->edges-root<=t->entries-r->child_entries &&
        root==r->managing && parents==root-r->other && modes==(r->child_modes&56) &&
        targets==r->child_targets && opens+r->child_entries-root<=r->child_opens;
}

/* Account for each incidental Simple Network entry exactly once. The
 * matched image GET is already in the origin report, managers in tree. */
static bool valid_refs(const struct record *r, unsigned eligible, unsigned unnamed) {
    const struct network_refs *refs=&r->refs;
    const struct manager_tree *t=&r->tree;
    unsigned agents=t->agents, network=!!r->network_opens, accounted=network*2;
    uint64_t opens=(uint64_t)r->network_opens+r->path_opens;
    if (refs->count>16 || refs->additional_agents>refs->count) return false;
    for (unsigned i=0;i<t->edges;i++) {
        const struct manager_edge *e=&t->rows[i];
        if (e->source!=1) continue;
        network+=e->kind==2;
        accounted++;
        opens+=e->opens;
    }
    if (network+refs->count!=r->network_entries || accounted+refs->count>r->child_entries) return false;
    for (unsigned i=0;i<refs->count;i++) {
        const struct network_ref *v=&refs->rows[i];
        unsigned named=(unsigned)__builtin_popcount(v->targets);
        if ((v->mode!=1 && v->mode!=2 && v->mode!=4) || !(v->mode&r->child_modes) ||
            !v->opens || v->agent>agents+1 || v->node>t->nodes ||
            (v->controller>t->nodes && v->controller!=255) || v->path>1 || v->parent>1 ||
            (v->parent && !(v->targets&1)) || (v->targets&~eligible) ||
            v->peers<named || v->peers>named+unnamed ||
            (!v->agent && (v->node || v->parent || v->peers || v->path))) return false;
        for (unsigned j=0;j<t->edges;j++) {
            const struct manager_edge *e=&t->rows[j];
            if (e->agent==v->agent && (e->targets!=v->targets || e->peers!=v->peers || e->parent!=v->parent)) return false;
            if (e->agent!=v->agent && e->parent && v->parent) return false;
            if (e->source==1 && e->kind==1 && e->agent==v->agent && !v->path) return false;
        }
        for (unsigned j=0;j<i;j++) {
            const struct network_ref *p=&refs->rows[j];
            if (p->agent==v->agent && (p->targets!=v->targets || p->peers!=v->peers ||
                p->parent!=v->parent || p->node!=v->node || p->path!=v->path)) return false;
            if (p->agent!=v->agent && ((p->parent && v->parent) || (v->node && p->node==v->node))) return false;
        }
        if (v->agent>agents) agents++;
        opens+=v->opens;
    }
    static const struct network_ref blank={0};
    for (unsigned i=refs->count;i<16;i++)
        if (!same(&blank,&refs->rows[i],sizeof(blank))) return false;
    return agents==t->agents+refs->additional_agents && opens+r->child_entries-accounted-refs->count<=r->child_opens;
}

/* Groups exist only for a complete comparison that refused child clients.
 * They carry no pointers and cannot be used as a successful report. */
static bool valid_groups(const struct record *r) {
    const struct client_group empty={0};
    unsigned total=0;
    for (unsigned i=0;i<4;i++) {
        const struct client_group *g=&r->groups[i];
        if (!g->entries) {
            if (!same(&empty,g,sizeof(empty))) return false;
            continue;
        }
        unsigned n=g->entries, modes=g->modes;
        unsigned min_managers=(unsigned)__builtin_popcount(modes&56)-((modes&48)==48);
        if (r->reason!=23 || n>256 || !g->first || g->first>r->listed ||
            (g->classes&~r->classes) || g->unclassified>n ||
            (!!g->classes!=(n>g->unclassified)) ||
            (unsigned)__builtin_popcount(g->classes)>n-g->unclassified ||
            (g->unclassified && (unsigned)__builtin_popcount(r->classes)==r->listed) ||
            (modes&~63u) || (!!(modes&56)!=!!g->managing) ||
            g->managing<min_managers || g->managing>n ||
            (!!(modes&7)!=(n>g->managing)) ||
            (unsigned)__builtin_popcount(modes&7)>n-g->managing ||
            g->anonymous>n-g->managing || g->parent>g->managing ||
            (g->targets&~63u) || (g->targets && !g->managing) ||
            (g->parent && !(g->targets&1)) ||
            ((i&2) && (g->anonymous || g->parent || g->targets))) return false;
        total+=n;
    }
    return r->reason!=23 || (r->stage==13 && !r->index && !r->status && r->valid &&
        r->opened && r->opened==r->closed && total>r->groups[0].entries &&
        total<=256 && total<=128*r->listed);
}
#elif defined(SRVROS_PRO112_EFILOG)
#define PCI_MAGIC 0x112bc43600000002ull
_Static_assert(sizeof(struct record)==120 && offsetof(struct record,selector)==72 &&
               offsetof(struct record,words)==84, "EFI log ABI");
#else
#define PCI_MAGIC 0x112bc43600000001ull
_Static_assert(sizeof(struct record)==72, "EFI observer ABI");
#endif
static struct config_entry directory[1024];
static unsigned inspect(struct record *out) {
    const struct limine_efi_system_table_response *efi=system_request.response;
    const struct limine_hhdm_response *h=hhdm_request.response;
    if (!efi || efi->revision || !h || !h->offset || (h->offset&4095) ||
        (uint64_t)efi->address<h->offset) return 1;
    struct system_table s;
    const void *system=mapped((uint64_t)efi->address-h->offset,sizeof(s),LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!system || system!=efi->address) return 1;
    sample(&s,system,sizeof(s));
    if (!exited(&s)) return 2;
    if (!s.count || s.count>1024) return 3;
    size_t bytes=s.count*sizeof(directory[0]);
    const void *table=mapped(s.entries,bytes,LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!table) return 3;
    sample(directory,table,bytes);
    uint64_t pa=0;
    for (size_t i=0;i<s.count;i++) {
        const struct config_entry *e=&directory[i];
        if (e->guid_lo!=0x45174d5cced7ab12ull || e->guid_hi!=0x883b472677ad7182ull) continue;
        if (pa || !e->address) return 4;
        pa=e->address;
    }
    if (pa<0x100000 || pa>=0x7b800000 || (pa&4095)) return 5;
    const struct record *r=mapped(pa,4096,LIMINE_MEMMAP_ACPI_NVS);
    if (!r || !pmm_frame_has_tag(pa,PMM_FRAME_RESERVED)) return 6;
    sample(out,r,sizeof(*out));
    if (!same(out,r+1,sizeof(*out)) || !same(out,r,sizeof(*out)) ||
        !same(directory,table,bytes) || !same(&s,system,sizeof(s))) return 7;
    if (out->magic!=PCI_MAGIC || out->address!=pa ||
        !out->release || out->release!=loader_release() || out->valid>1 ||
        out->extended>1 || (out->extended && out->header!=0x13c10001) ||
        (!out->extended && (out->ue || out->ce))) return 8;
#ifdef SRVROS_PRO112_EFICLIENTS
    /* Expose failure metadata only after verifying both copies, the ABI,
     * release and bounds. Partial reports can never enter the client path. */
    if (out->stage>17 || out->status>65535 || out->index>128 || out->listed>64 ||
        (out->classes&~255u) || (unsigned)__builtin_popcount(out->classes)>out->listed ||
        out->opened>128 || out->closed>out->opened || !valid_groups(out)) return 14;
    if (out->stage) {
        const struct record zero={0};
        if (!out->reason || (out->reason>27 && out->reason!=255) ||
            !same(&zero.checked,&out->checked,offsetof(struct record,stage)-offsetof(struct record,checked)))
            return 14;
        return 9;
    }
    if (out->reason || out->status || out->index || out->listed!=out->protocols ||
        out->classes!=out->known || out->opened!=out->checked || out->closed!=out->released) return 14;
    if (!out->checked || out->checked>128 || out->checked!=out->released ||
        out->iommu>128 || out->watchdog>128) return 9;
    unsigned present=0,entries=0;
    for (unsigned i=0;i<6;i++) {
        const struct clients *c=&out->rows[i];
        if (c->present>1 || (!c->present && c->entries) || c->entries>128 ||
            c->opens<c->entries || (!c->entries && c->opens) ||
            (!!c->entries!=!!c->modes) || (c->modes&~63u)) return 10;
        present+=c->present;
        entries+=c->entries;
    }
    if (present>out->checked || entries>512 ||
        out->valid!=(out->rows[0].present && out->rows[1].present)) return 11;
    const struct clients *card=&out->rows[0];
    unsigned eligible=0;
    for (unsigned i=1;i<6;i++)
        if (out->rows[i].modes&56) eligible|=1u<<i;
    unsigned named=(unsigned)__builtin_popcount(out->targets);
    unsigned incidental=(unsigned)__builtin_popcount(card->modes&7u);
    if ((card->modes&32) && !out->drivers) incidental++;
    if (out->drivers>128 || out->children>128 || out->drivers+out->children+incidental>card->entries ||
        (!!out->drivers!=!!(card->modes&16)) || (!!out->children!=!!(card->modes&8)) ||
        out->linked>out->children || (out->linked && !out->drivers) ||
        out->pci_children>out->children || (out->pci_children && out->checked<2) ||
        (out->targets&~eligible) || named>out->shared || out->shared>named+out->checked-present ||
        (out->shared && !(card->modes&56))) return 12;
    /* Only the measured one-child topology permits a native child inventory.
     * No matching PCI route in Q35 must produce an entirely empty row. */
    if (out->valid && (out->children!=1 || out->linked!=1 || out->pci_children)) return 13;
    if (card->modes&56) eligible|=1;
    unsigned modes=out->child_modes;
    unsigned min_managers=(unsigned)__builtin_popcount(modes&56u)-((modes&48)==48);
    if (!!out->protocols!=!!out->valid || out->protocols>64 || (out->known&~255u) ||
        (unsigned)__builtin_popcount(out->known)>out->protocols ||
        out->child_entries>256 || out->child_entries>128*out->protocols ||
        out->child_opens<out->child_entries || (!!out->child_entries!=!!out->child_opens) ||
        (modes&~63u) || (!!out->child_entries!=!!modes) ||
        (!!out->managing!=!!(modes&56)) || out->managing<min_managers ||
        out->managing>out->child_entries || out->other>out->managing ||
        (unsigned)__builtin_popcount(modes&7u)>out->child_entries-out->managing ||
        (!!(modes&7u)!=(out->child_entries>out->managing)) ||
        (out->child_targets&~eligible) || (out->child_targets && !out->managing) ||
        (out->other<out->managing && !(out->child_targets&1)) ||
        (!out->other && (out->child_targets&~(out->targets|1u)))) return 13;
    /* Never infer the origin of a reference from agent identity alone.
     * Only a complete, unchanged pair may contribute to the child totals. */
    if (out->interfaces>16 || out->matched!=out->valid ||
        out->path_entries>128 || out->network_entries>128 ||
        out->path_entries+out->network_entries>out->child_entries ||
        (out->matched && (!out->interfaces || (out->known&3)!=3)) ||
        (!!out->path_opens!=!!out->network_opens)) return 15;
    if (out->path_opens) {
        uint64_t inherited=(uint64_t)out->path_opens+out->network_opens;
        if (!out->path_entries || !out->network_entries || !(modes&2) ||
            out->child_entries-out->managing<2+(unsigned)__builtin_popcount(modes&5u) ||
            inherited+out->child_entries-2>out->child_opens ||
            (out->child_entries==2 && inherited!=out->child_opens)) return 15;
    }
    if (!valid_tree(out,eligible,out->checked-present)) return 16;
    if (!valid_refs(out,eligible,out->checked-present)) return 17;
#elif defined(SRVROS_PRO112_EFILOG)
    if (out->complete>1 || (out->complete && (!out->valid || !out->extended))) return 9;
    for (unsigned i=0;i<3;i++)
        if (out->selector[i]!=out->selector[0] || (out->selector[i]&4095) ||
            (!out->complete && out->selector[i])) return 9;
    for (unsigned i=0;i<4;i++)
        if (out->words[0][i]!=out->words[1][i] || out->words[0][i]==UINT32_MAX ||
            (!out->complete && out->words[0][i])) return 9;
#endif
    return 0;
}

#ifdef SRVROS_PRO112_AERLOG
static struct record observed;
bool pro112_efi_matches(uint32_t rp) {
    const struct record *r=&observed;
    return r->valid && r->extended && r->rp==rp && r->final==rp &&
        r->link==0x70110043 && r->command==0x08100006 && r->device==0x123c10 &&
        r->ep_link==0x10110143 && r->ue==0x8000 && r->ce==0x2000;
}
#endif

void pro112_efipci_report(void) {
    struct record r={0};
    unsigned error=inspect(&r);
    if (error) {
        console_printf("pro112-efipci: rejected=%u\n",(uint64_t)error);
#ifdef SRVROS_PRO112_EFICLIENTS
        if (error==9 && r.stage)
            console_printf("pro112-efifault: stage=%u reason=%u status=%u index=%u listed=%u classes=%u opened=%u closed=%u\n",
                (uint64_t)r.stage,(uint64_t)r.reason,(uint64_t)r.status,(uint64_t)r.index,
                (uint64_t)r.listed,(uint64_t)r.classes,(uint64_t)r.opened,(uint64_t)r.closed);
        if (error==9 && r.reason==23) {
            for (unsigned i=0;i<4;i++) {
                const struct client_group *g=&r.groups[i];
                console_printf("pro112-efigroup: flags=%u entries=%u first=%u classes=%u unknown=%u modes=%u anonymous=%u managing=%u parent=%u targets=%u\n",
                    (uint64_t)i,(uint64_t)g->entries,(uint64_t)g->first,(uint64_t)g->classes,
                    (uint64_t)g->unclassified,(uint64_t)g->modes,(uint64_t)g->anonymous,
                    (uint64_t)g->managing,(uint64_t)g->parent,(uint64_t)g->targets);
            }
        }
#endif
        return;
    }
#ifdef SRVROS_PRO112_AERLOG
#ifdef SRVROS_PRO112_EFILOG
    console_printf("pro112-efilog: complete=%u before=%x between=%x after=%x writes=0 attach=0\n",
        (uint64_t)r.complete,(uint64_t)r.selector[0],(uint64_t)r.selector[1],(uint64_t)r.selector[2]);
    if (r.complete)
        for (unsigned i=0;i<2;i++)
            console_printf("pro112-efilog: copy=%u dw0=%x dw1=%x dw2=%x dw3=%x\n",
                (uint64_t)i,(uint64_t)r.words[i][0],(uint64_t)r.words[i][1],
                (uint64_t)r.words[i][2],(uint64_t)r.words[i][3]);
    if (r.complete) observed=r;
#else
    observed=r;
#endif
#endif
#ifdef SRVROS_PRO112_EFICLIENTS
    console_printf("pro112-eficlients: release=%x checked=%u closed=%u iommu=%u watchdog=%u links=1 child=1 trace=1 origin=1 tree=1 refs=1 authority=none\n",
        r.release,(uint64_t)r.checked,(uint64_t)r.released,(uint64_t)r.iommu,(uint64_t)r.watchdog);
    for (unsigned i=0;i<6;i++) {
        const struct clients *c=&r.rows[i];
        console_printf("pro112-eficlients: rid=%u present=%u entries=%u opens=%u modes=%u\n",
            (uint64_t)sources[i],(uint64_t)c->present,(uint64_t)c->entries,(uint64_t)c->opens,(uint64_t)c->modes);
    }
    console_printf("pro112-efilinks: drivers=%u children=%u linked=%u pci_children=%u shared=%u targets=%u\n",
        (uint64_t)r.drivers,(uint64_t)r.children,(uint64_t)r.linked,
        (uint64_t)r.pci_children,(uint64_t)r.shared,(uint64_t)r.targets);
    console_printf("pro112-efichild: protocols=%u known=%u entries=%u opens=%u modes=%u managing=%u other=%u targets=%u\n",
        (uint64_t)r.protocols,(uint64_t)r.known,(uint64_t)r.child_entries,(uint64_t)r.child_opens,
        (uint64_t)r.child_modes,(uint64_t)r.managing,(uint64_t)r.other,(uint64_t)r.child_targets);
    console_printf("pro112-efistage: complete=1 listed=%u classes=%u opened=%u closed=%u\n",
        (uint64_t)r.listed,(uint64_t)r.classes,(uint64_t)r.opened,(uint64_t)r.closed);
    console_printf("pro112-efiorigin: interfaces=%u matched=%u path_entries=%u network_entries=%u path_opens=%u network_opens=%u\n",
        (uint64_t)r.interfaces,(uint64_t)r.matched,(uint64_t)r.path_entries,
        (uint64_t)r.network_entries,(uint64_t)r.path_opens,(uint64_t)r.network_opens);
    console_printf("pro112-efitree: nodes=%u agents=%u edges=%u protocols=%u entries=%u classes=%u\n",
        (uint64_t)r.tree.nodes,(uint64_t)r.tree.agents,(uint64_t)r.tree.edges,
        (uint64_t)r.tree.protocols,(uint64_t)r.tree.entries,(uint64_t)r.tree.classes);
    for (unsigned i=0;i<r.tree.edges;i++) {
        const struct manager_edge *e=&r.tree.rows[i];
        console_printf("pro112-efiedge: source=%u slot=%u class=%u mode=%u agent=%u parent=%u child=%u targets=%u peers=%u opens=%u\n",
            (uint64_t)e->source,(uint64_t)e->slot,(uint64_t)e->kind,(uint64_t)e->mode,(uint64_t)e->agent,
            (uint64_t)e->parent,(uint64_t)e->child,(uint64_t)e->targets,(uint64_t)e->peers,(uint64_t)e->opens);
    }
    console_printf("pro112-efirefs: entries=%u additional_agents=%u\n",
        (uint64_t)r.refs.count,(uint64_t)r.refs.additional_agents);
    for (unsigned i=0;i<r.refs.count;i++) {
        const struct network_ref *v=&r.refs.rows[i];
        console_printf("pro112-efiref: index=%u mode=%u agent=%u node=%u controller=%u parent=%u targets=%u peers=%u path=%u opens=%u\n",
            (uint64_t)i+1,(uint64_t)v->mode,(uint64_t)v->agent,(uint64_t)v->node,(uint64_t)v->controller,
            (uint64_t)v->parent,(uint64_t)v->targets,(uint64_t)v->peers,(uint64_t)v->path,(uint64_t)v->opens);
    }
#endif
    console_printf("pro112-efipci: release=%x valid=%u rp=%x link=%x command=%x device=%x ep_link=%x final=%x header=%x ue=%x ce=%x extended=%u\n",
        r.release,r.valid,(uint64_t)r.rp,(uint64_t)r.link,(uint64_t)r.command,
        (uint64_t)r.device,(uint64_t)r.ep_link,(uint64_t)r.final,(uint64_t)r.header,
        (uint64_t)r.ue,(uint64_t)r.ce,(uint64_t)r.extended);
}
