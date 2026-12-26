#include "pro121_efi_routes.h"
#include <srvros/pci.h>
static struct route_report routes;
static struct pro121_wake kernel_wake;
static void print_routes(void) {
    uint64_t count=pci_device_count();
    if(count>PCI_MAX_DEVICES)return;
    console_printf("pro121-routes: version=2 efi=%u kernel=%u outputs=%u loaded=%u images=%u links=%u grants=0\n",
        (uint64_t)original.checked,count,(uint64_t)original.gops,
        (uint64_t)routes.loaded,(uint64_t)routes.images,(uint64_t)routes.edges);
    for(unsigned i=0;i<original.checked;i++) {
        const struct route_device *d=&routes.dev[i];
        console_printf("pro121-rid: efi=%u id=%u cr=%u drivers=%u\n",
            (uint64_t)d->rid,(uint64_t)d->id,(uint64_t)d->cr,(uint64_t)d->drivers);
    }
    for(unsigned i=0;i<count;i++) {
        const struct pci_device *d=pci_device_at(i);
        if(!d)return;
        console_printf("pro121-rid: kernel=%u id=%u cr=%u\n",
            ((uint64_t)d->bus<<8)|(d->device<<3)|d->function,
            ((uint64_t)d->device_id<<16)|d->vendor_id,
            ((uint64_t)d->class_code<<24)|(d->subclass<<16)|(d->prog_if<<8)|d->revision);
    }
    if(routes.magic==PRO121_PCI_ONLY) {
        console_write("pro121-pci-only: version=1 attribution=0 grants=0\n");
        return;
    }
    if(provider_profile(routes.magic))
        console_printf("pro121-providers: version=%u device_paths=%u eg2=%u grants=0 errors0=%u errors1=%u errors2=%u errors3=%u\n",
            (uint64_t)(routes.magic==PRO121_MEDIA ? 10 : routes.magic==PRO121_STORAGE ? 9 : routes.magic==PRO121_PLATFORM ? 8 : routes.magic==PRO121_WAKE_PROFILE ? 7 : routes.magic==PRO121_EXIT_PROFILE ? 6 : routes.magic==PRO121_CONNECTOR ? 5 : routes.magic==PRO121_PANEL ? 4 : routes.magic==PRO121_MARKED_PATHS ? 3 : routes.magic==PRO121_PROVIDER_PATHS ? 2 : 1),
            (uint64_t)(panel_profile(routes.magic)),(uint64_t)(panel_profile(routes.magic)),
            (uint64_t)routes.id_errors[0],(uint64_t)routes.id_errors[1],
            (uint64_t)routes.id_errors[2],(uint64_t)routes.id_errors[3]);
    if(routes.stage) {
        console_printf("pro121-route-refused: stage=%u item=%u reason=%u grants=0\n",
            (uint64_t)routes.stage,(uint64_t)routes.item,(uint64_t)routes.reason);
        return;
    }
    for(unsigned i=0;i<original.gops;i++) {
        const struct route_output *o=&routes.out[i];
        console_printf("pro121-gop: index=%u flags=%u nodes=%u pci=%u adr=%u path=%u handle=%u entries=%u modes=%u managers=%u query=%u set=%u blt=%u\n",
            (uint64_t)i+1,(uint64_t)o->flags,(uint64_t)o->nodes,(uint64_t)o->pci,(uint64_t)o->adr,
            (uint64_t)o->path,(uint64_t)o->handle,(uint64_t)o->entries,(uint64_t)o->modes,
            (uint64_t)o->managers,(uint64_t)o->methods[0],(uint64_t)o->methods[1],(uint64_t)o->methods[2]);
    }
    for(unsigned i=0;i<routes.images;i++) {
        const struct route_image *v=&routes.image[i];
        console_printf("pro121-image: index=%u flags=%u version=%u a=%u b=%u c=%u d=%u\n",
            (uint64_t)i+1,(uint64_t)v->flags,(uint64_t)v->version,(uint64_t)v->file[0],
            (uint64_t)v->file[1],(uint64_t)v->file[2],(uint64_t)v->file[3]);
    }
    for(unsigned i=0;i<routes.edges;i++) {
        const struct route_link *l=&routes.link[i];
        console_printf("pro121-link: output=%u kind=%u rid=%u image=%u mode=%u\n",
            (uint64_t)l->output,(uint64_t)l->kind,(uint64_t)l->rid,(uint64_t)l->image,(uint64_t)l->mode);
    }
    if(panel_profile(routes.magic)) {
        const struct panel_report *p=&routes.panel;
        console_printf("pro121-eg2: synthetic=%u gpu=%u core=%u output=%u entries=%u drivers=%u children=%u child=%u same_agent=%u\n",
            (uint64_t)p->synthetic,(uint64_t)p->gpu,(uint64_t)p->core,(uint64_t)p->output,
            (uint64_t)p->entries,(uint64_t)p->drivers,(uint64_t)p->children,(uint64_t)p->child,(uint64_t)p->same_agent);
        console_printf("pro121-panel: instances=%u instance=%u gpu_nodes=%u child_nodes=%u output_nodes=%u backlight=%u connector=%u passes=%u grants=0\n",
            (uint64_t)p->instances,(uint64_t)p->instance,(uint64_t)p->gpu_nodes,(uint64_t)p->child_nodes,
            (uint64_t)p->output_nodes,(uint64_t)p->backlight,(uint64_t)p->connector,(uint64_t)p->passes);
    }
    if(connector_profile(routes.magic)) {
        const struct connector_report *c=&routes.connector;
        console_printf("pro121-connector: entries=%u drivers=%u children=%u output_child=%u output_same_agent=%u child_binding=%u child_image=%u driver_image=%u same_private=%u same_child=%u grants=0\n",
            (uint64_t)c->entries,(uint64_t)c->drivers,(uint64_t)c->children,(uint64_t)c->output_child,
            (uint64_t)c->output_same_agent,(uint64_t)c->child_binding,(uint64_t)c->child_image,
            (uint64_t)c->driver_image,(uint64_t)c->same_private,(uint64_t)c->same_child);
    }
    if(routes.magic==PRO121_EXIT_PROFILE || wake_profile(routes.magic)) {
        const struct exit_profile *p=&routes.profile;
        console_printf("pro121-exit-profile: platform=%u panel_gate=%u aux_gate=%u event_set=%u suppressed=%u stops=%u passes=%u grants=0\n",
            (uint64_t)p->platform,(uint64_t)p->panel_gate,(uint64_t)p->aux_gate,(uint64_t)p->event_set,
            (uint64_t)p->suppressed,(uint64_t)p->stops,(uint64_t)p->passes);
    }
    if(wake_profile(routes.magic)) {
        const struct pro121_wake *e=&routes.wake,*k=&kernel_wake;
        console_printf("pro121-wake-pair: efi_command=%u efi_request=%u efi_ack=%u efi_passes=%u kernel_command=%u kernel_request=%u kernel_ack=%u kernel_passes=%u grants=0\n",
            (uint64_t)e->command,(uint64_t)e->request,(uint64_t)e->ack,(uint64_t)e->passes,
            (uint64_t)k->command,(uint64_t)k->request,(uint64_t)k->ack,(uint64_t)k->passes);
    }
    if(platform_profile(routes.magic)) {
        const struct platform_report *p=&routes.platform;
        console_printf("pro121-platform: matched=%u marker=%u guarded=%u gate=%u bar=%u slot=%u passes=%u grants=0\n",
            (uint64_t)p->matched,(uint64_t)p->marker,(uint64_t)p->guarded,(uint64_t)p->gate,
            (uint64_t)p->bar,(uint64_t)p->slot,(uint64_t)p->passes);
    }
    if(routes.magic==PRO121_MEDIA) {
        const struct media_report *c=&routes.clients;
        console_printf("pro121-media: scanned=%u media=%u descendants=%u disk=%u fs=%u info=%u paired=%u passes=%u grants=0\n",
            (uint64_t)c->scanned,(uint64_t)c->media,(uint64_t)c->descendants,(uint64_t)c->disk,
            (uint64_t)c->fs,(uint64_t)c->info,(uint64_t)c->paired,(uint64_t)c->passes);
        console_printf("pro121-opens: block=%u disk=%u fs=%u other=%u drivers=%u children=%u exclusive=%u shared=%u agents=%u anonymous=%u\n",
            (uint64_t)c->block_users,(uint64_t)c->disk_users,(uint64_t)c->fs_users,(uint64_t)c->other_users,
            (uint64_t)c->drivers,(uint64_t)c->children,(uint64_t)c->exclusive,(uint64_t)c->shared,
            (uint64_t)c->agents,(uint64_t)c->anonymous);
        console_printf("pro121-split: interfaces=%u entries=%u drivers=%u anonymous=%u\n",
            (uint64_t)c->split,(uint64_t)c->split_users,(uint64_t)c->split_drivers,(uint64_t)c->split_anonymous);
    }
}
