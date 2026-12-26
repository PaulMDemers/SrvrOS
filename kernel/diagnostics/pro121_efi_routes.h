/* Scalar wire format from boot/pro121-handoff/routes.zig. No raw handles,
 * pointers, executable addresses or device paths. All references use
 * one-based indices except the device rows themselves (raw PCI RIDs). */
#ifndef PRO121_EFI_ROUTES_H
#define PRO121_EFI_ROUTES_H
#include "pro121_efi_agents.h"
#include <stddef.h>
#define PRO121_PROVIDERS 0x31564f50u
#define PRO121_PROVIDER_PATHS 0x32564f50u
#define PRO121_MARKED_PATHS 0x33564f50u
#define PRO121_PANEL 0x34564f50u
#define PRO121_CONNECTOR 0x35564f50u
#define PRO121_EXIT_PROFILE 0x36564f50u
#define PRO121_WAKE_PROFILE 0x37564f50u
#define PRO121_PLATFORM 0x38564f50u
#define PRO121_STORAGE 0x39564f50u
#define PRO121_MEDIA 0x41564f50u
#define PRO121_PCI_ONLY 0x31494350u
struct route_device {uint32_t rid,id,cr,drivers;};
struct route_output {
    uint32_t flags,nodes,pci,adr,path,handle,entries,modes,managers,methods[3];
};
struct route_image {uint32_t flags,version,file[4];};
struct route_link {uint32_t output,kind,rid,image,mode;};
struct panel_report {
    uint32_t synthetic,gpu,core,output,entries,drivers,children,child,same_agent;
    uint32_t instances,instance,gpu_nodes,child_nodes,output_nodes,backlight,connector,passes;
};
struct connector_report {
    uint32_t entries,drivers,children,output_child,output_same_agent;
    uint32_t child_binding,child_image,driver_image,same_private,same_child;
};
struct exit_profile {
    uint32_t platform,panel_gate,aux_gate,event_set,suppressed,stops,passes;
};
struct pro121_wake { uint32_t command, request, ack, passes; };
static inline bool valid_wake(const struct pro121_wake *w) {
    return w->command==7 && w->request!=UINT32_MAX && w->ack!=UINT32_MAX && w->passes==2;
}
struct platform_report {
    uint32_t matched,marker,guarded,gate,bar,slot,passes;
};
struct media_report {
    uint8_t scanned,media,descendants,disk,fs,info,paired,split;
    uint16_t block_users,disk_users,fs_users,other_users;
    uint16_t drivers,children,exclusive,shared,agents,anonymous,passes;
    uint16_t split_users,split_drivers,split_anonymous;
};
struct route_report {
    uint32_t magic,images,edges,loaded;
    struct route_device dev[128];
    struct route_output out[4];
    struct route_image image[16];
    struct route_link link[48];
    uint32_t stage,item,reason;
    uint32_t id_errors[4];
    struct panel_report panel;
    struct connector_report connector;
    struct exit_profile profile;
    struct pro121_wake wake;
    struct platform_report platform;
    struct media_report clients;
};
_Static_assert(sizeof(struct route_report)==3844,"EFI route layout");
static inline bool vacant(const void *p,size_t n) {
    const uint8_t *b=p;
    for(size_t i=0;i<n;i++)if(b[i])return false;
    return true;
}
static inline bool route_present(const struct route_report *r,unsigned n,uint32_t ref) {
    for(unsigned i=0;i<n;i++)if(r->dev[i].rid+1==ref)return true;
    return false;
}
static inline bool storage_profile(uint32_t magic) {
    return magic==PRO121_STORAGE || magic==PRO121_MEDIA;
}
static inline bool valid_media(const struct media_report *c) {
    const int n=c->block_users+c->disk_users+c->fs_users+c->other_users;
    return c->passes==2 && c->scanned<=64 && c->media<=c->scanned && c->media<=32 &&
        c->media==1+c->descendants && c->disk<=c->media && c->fs<=c->media &&
        c->info<=c->media && c->paired<=c->split && c->split<=c->media && n<=512 &&
        c->split_users<=c->other_users && c->split_users<=128*c->split &&
        c->split_drivers<=c->drivers && c->split_anonymous<=c->anonymous &&
        c->split_drivers+c->split_anonymous<=c->split_users &&
        c->drivers-c->split_drivers+c->anonymous-c->split_anonymous<=n-c->split_users &&
        c->block_users<=128*c->media && c->disk_users<=128*c->disk && c->fs_users<=128*c->fs &&
        n==c->drivers+c->children+c->exclusive+c->shared && c->anonymous<=c->shared &&
        c->agents+c->anonymous<=n && (!!c->agents==(n>c->anonymous));
}
static inline bool platform_profile(uint32_t magic) {
    return magic==PRO121_PLATFORM || storage_profile(magic);
}
static inline bool wake_profile(uint32_t magic) {
    return magic==PRO121_WAKE_PROFILE || platform_profile(magic);
}
static inline bool connector_profile(uint32_t magic) {
    return magic==PRO121_CONNECTOR || magic==PRO121_EXIT_PROFILE || wake_profile(magic);
}
static inline bool panel_profile(uint32_t magic) {
    return magic==PRO121_PANEL || connector_profile(magic);
}
static inline bool provider_profile(uint32_t magic) {
    return magic==PRO121_PROVIDERS || magic==PRO121_PROVIDER_PATHS || magic==PRO121_MARKED_PATHS || panel_profile(magic);
}
/* POV2 preserves the v1 flag bits. Each loaded image must report both
 * bounded outcomes from file_paths.zig. Only a unique FV node yields an ID. */
/* POV3 has separate file, end and other markers in each status byte. */
static inline bool valid_path_code(unsigned code) {
    const unsigned status=code&31, marks=code&224;
    if(status==1 || status==12)return marks==0;
    if(status==2)return !(marks & ~64u);
    if(status==16)return !!(marks&128);
    if(status==3 || (status>=13 && status<=15))return !(marks&32);
    return status>0 && status<16;
}
static inline bool valid_image_paths(const struct route_image *v, bool marked) {
    unsigned relative=(v->flags>>8)&255, full=(v->flags>>16)&255;
    if(v->flags & ~0x00ffff07u)return false;
    if(!(v->flags&1))return !relative && !full && vacant(v->file,sizeof(v->file));
    if(marked) {
        if(!valid_path_code(relative) || !valid_path_code(full))return false;
        relative&=31;
        full&=31;
    }
    if(!relative || relative>16 || relative==12 || !full || full>16)return false;
    return (relative==4 || full==4)==!vacant(v->file,sizeof(v->file));
}
static inline bool valid_panel(const struct route_report *r,const struct agent_report *a) {
    static const uint32_t broadwell[4]={0x0cb4e51b,0x4afea3ca,0x38cbb6b5,0xe3aed17e};
    static const uint32_t core[4]={0x4ddeafa4,0x4b9df480,0x3a1e9b88,0xd65b60e6};
    const struct panel_report *p=&r->panel;
    if(r->stage || p->synthetic>1 || p->passes!=2 || a->gops!=2 ||
       !p->output || p->output>2 || !p->gpu || p->gpu>r->images ||
       !p->core || p->core>r->images || p->drivers!=1 ||
       !p->child || p->child>p->children || p->children>16 ||
       p->entries<=p->children || p->entries>128 || p->same_agent>1 ||
       !p->instance || p->instance>p->instances || p->instances>128 ||
       !p->gpu_nodes || p->gpu_nodes>=p->child_nodes ||
       p->child_nodes>=p->output_nodes || p->output_nodes>63 ||
       p->backlight>1 || p->connector>1 || a->rows[0].drivers!=1)return false;
    const struct route_output *o=&r->out[p->output-1],*console=&r->out[2-p->output];
    if((o->flags&1) || !(console->flags&1))return false;
    for(unsigned i=0;i<3;i++)if(o->methods[i]!=p->core)return false;
    unsigned found=0;
    for(unsigned i=0;i<r->edges;i++) {
        const struct route_link *l=&r->link[i];
        if(l->kind==1 && l->rid==17 && l->mode==16 && l->image==p->gpu)found++;
    }
    if(found!=1 || (r->image[p->gpu-1].flags&7)!=3)return false;
    if(!p->synthetic) {
        if(!(o->flags&4) || !(console->flags&4))return false;
        for(unsigned i=0;i<4;i++)
            if(r->image[p->gpu-1].file[i]!=broadwell[i] || r->image[p->core-1].file[i]!=core[i])return false;
    }
    return true;
}
static inline bool valid_connector(const struct route_report *r) {
    const struct connector_report *c=&r->connector;
    const struct panel_report *p=&r->panel;
    if(p->connector!=1 || c->drivers!=1 || c->entries>128 || c->children>=c->entries ||
       c->output_child>1 || c->output_child>c->children || c->output_same_agent>c->output_child ||
       c->child_binding>1 || c->same_private>1 || c->same_child>1 ||
       !c->driver_image || c->driver_image>r->images || !c->child_image || c->child_image>r->images ||
       !(r->image[c->driver_image-1].flags&1) || !(r->image[c->child_image-1].flags&1))return false;
    /* Three agent handles have zero, one or three equal pairs.
     * Distinct bindings may still refer to the same loaded image. */
    if(c->same_child+c->same_private+p->same_agent==2 ||
       (c->same_private && c->driver_image!=p->core) ||
       (c->same_child && (!c->child_binding || c->child_image!=c->driver_image)) ||
       (p->same_agent && (!c->child_binding || c->child_image!=p->core)))return false;
    return true;
}
static inline bool valid_exit_profile(const struct route_report *r) {
    const struct exit_profile *p=&r->profile;
    const struct connector_report *c=&r->connector;
    if(p->passes!=2 || p->stops!=3 || p->event_set>1 || p->suppressed>1)return false;
    if(!r->panel.synthetic && (c->driver_image!=r->panel.core || c->child_image!=r->panel.gpu ||
        r->panel.same_agent || c->same_private || c->same_child || !c->child_binding ||
        !c->output_child || !c->output_same_agent))return false;
    /* These are table flags, not proof the event fired. */
    switch(p->platform) {
    case 0: case 0x162b0000: return p->panel_gate==1 && !p->aux_gate;
    case 0x162b0002: return p->panel_gate==1 && p->aux_gate==1;
    case 0x162b0004: case 0x162b0008: return !p->panel_gate && !p->aux_gate;
    default: return false;
    }
}
/* V9 appends a distinct image and a single PCI I/O manager. OVMF uses
 * its real ICH9 driver. Never accept that controller on the Pro. */
static inline bool valid_storage(const struct route_report *r,unsigned checked) {
    const bool vm=r->panel.synthetic;
    const uint32_t rid=vm?0xfa:0x400;
    bool found=false;
    for(unsigned i=0;i<checked;i++)if(r->dev[i].rid==rid) {
        const struct route_device *d=&r->dev[i];
        if(d->drivers!=1 || d->id!=(vm?0x29228086u:0xa801144du) ||
           d->cr!=(vm?0x01060102u:0x01060101u))return false;
        found=true;
    }
    if(!found || !r->edges || !r->images)return false;
    if(r->connector.driver_image==r->images || r->connector.child_image==r->images)return false;
    const struct route_link *link=&r->link[r->edges-1];
    if(link->kind!=1 || link->rid!=rid+1 || link->output || !(link->mode&16) ||
       link->image!=r->images)return false;
    for(unsigned i=0;i+1<r->edges;i++)
        if(r->link[i].image==r->images || r->link[i].rid==rid+1)return false;
    for(unsigned i=0;i<2;i++)for(unsigned m=0;m<3;m++)
        if(r->out[i].methods[m]==r->images)return false;
    const struct route_image *v=&r->image[r->images-1];
    if((v->flags&7)!=3 || vacant(v->file,sizeof v->file))return false;
    const uint32_t apple[]={0x95af7e4d,0x47ffc45d,0xbcd9b2ae,0x3f6b4613};
    bool match=true;
    for(unsigned i=0;i<4;i++)if(v->file[i]!=apple[i])match=false;
    return !match || (!vm && v->version==0xfffffff0u);
}
static inline bool valid_routes(const struct route_report *r,const struct agent_report *a) {
    static const unsigned target[]={16,24,216};
    const bool providers=provider_profile(r->magic);
    if(!a->checked || a->checked>128 || !a->gops || a->gops>4 ||
       (r->magic!=0x32524750 && r->magic!=PRO121_PCI_ONLY && !providers) || r->loaded>512 || r->images>16 || r->edges>48)return false;
    for(unsigned i=0;i<128;i++) {
        if((r->id_errors[i/32] & (1u<<(i%32))) &&
           (!providers || i>=a->checked || r->dev[i].id!=UINT32_MAX ||
            r->dev[i].cr!=UINT32_MAX))return false;
    }
    for(unsigned i=0;i<a->checked;i++) {
        const struct route_device *d=r->dev+i;
        if(d->rid>65535 || d->drivers>128 || route_present(r,i,d->rid+1))return false;
        for(unsigned j=0;j<3;j++)if(d->rid==target[j] &&
            (d->id!=a->rows[j].id || d->drivers!=a->rows[j].drivers))return false;
    }
    for(unsigned i=0;i<3;i++)
        if(route_present(r,a->checked,target[i]+1)!=!!a->rows[i].present)return false;
    if(panel_profile(r->magic)) {
        if(!valid_panel(r,a))return false;
    } else if(!vacant(&r->panel,sizeof(r->panel)))return false;
    if(connector_profile(r->magic)) {
        if(!valid_connector(r))return false;
    } else if(!vacant(&r->connector,sizeof(r->connector)))return false;
    const struct platform_report *p=&r->platform;
    if(platform_profile(r->magic) && p->matched) {
        if(p->matched!=1 || p->marker>1 || p->guarded>1 || p->gate>1 ||
           p->bar>2 || p->slot>1 || p->passes!=2)return false;
    } else if(!vacant(p,sizeof(*p)))return false;
    if(wake_profile(r->magic)) {
        if(!valid_wake(&r->wake) || (!r->panel.synthetic && a->rows[0].command!=r->wake.command))return false;
    } else if(!vacant(&r->wake,sizeof(r->wake)))return false;
    if(r->magic==PRO121_EXIT_PROFILE || wake_profile(r->magic)) {
        if(!valid_exit_profile(r))return false;
    } else if(!vacant(&r->profile,sizeof(r->profile)))return false;
    if(r->magic==PRO121_PCI_ONLY) {
        return !r->images && !r->edges && !r->loaded &&
            vacant(r->out,sizeof(*r)-offsetof(struct route_report,out)) &&
            vacant(r->dev+a->checked,sizeof(r->dev)-a->checked*sizeof(r->dev[0]));
    }
    if(r->stage) {
        if(!vacant(&r->clients,sizeof r->clients))return false;
        if(providers && (r->stage==2 || r->stage==4 || r->stage==6))return false;
        /* A failed metadata lookup has no publishable graphics records. */
        const uint32_t limit[]={0,512,a->checked,a->gops,a->gops,a->checked,16};
        return r->stage<=6 && r->item<=limit[r->stage] &&
            (r->item || r->stage==1 || r->stage==6) &&
            r->reason>=1 && r->reason<=8 && !r->images && !r->edges && !r->loaded &&
            vacant(r->out,sizeof(r->out)) && vacant(r->image,sizeof(r->image)) &&
            vacant(r->link,sizeof(r->link)) &&
            vacant(r->dev+a->checked,sizeof(r->dev)-a->checked*sizeof(r->dev[0]));
    }
    if(!r->loaded || r->reason || r->item)return false;
    for(unsigned i=0;i<r->images;i++) {
        const struct route_image *v=r->image+i;
        if(r->magic==PRO121_PROVIDER_PATHS || r->magic==PRO121_MARKED_PATHS || panel_profile(r->magic)) {
            if(!valid_image_paths(v,r->magic!=PRO121_PROVIDER_PATHS))return false;
        } else if(v->flags>7)return false;
        if((!(v->flags&1) && !vacant(v->file,sizeof(v->file))) ||
           (!(v->flags&2) && (v->version || (v->flags&4))))return false;
    }
    if(storage_profile(r->magic) && !valid_storage(r,a->checked))return false;
    if(r->magic==PRO121_MEDIA) {
        if(!valid_media(&r->clients))return false;
    } else if(!vacant(&r->clients,sizeof r->clients))return false;
    unsigned managers[4]={0},drivers[3]={0};
    for(unsigned i=0;i<r->edges;i++) {
        const struct route_link *l=r->link+i;
        if(l->output>a->gops || !l->kind || l->kind>4 || !l->image || l->image>r->images ||
           (l->mode!=8 && l->mode!=16 && l->mode!=32 && l->mode!=48) ||
           (l->rid && !route_present(r,a->checked,l->rid)))return false;
        if(providers && l->kind>2)return false;
        if(l->kind==1) {
            if(!l->rid || !!l->output!=(l->mode==8))return false;
            for(unsigned j=0;j<3;j++)if(l->rid==target[j]+1 && (l->mode&16))drivers[j]++;
        }
        if(l->kind==2 || l->kind==4) {
            if(!l->output || l->rid)return false;
            if(l->kind==2)managers[l->output-1]++;
        }
        if(l->kind==3 && l->output && l->mode!=8)return false;
    }
    for(unsigned i=0;i<3;i++)if(drivers[i]!=a->rows[i].drivers)return false;
    for(unsigned i=0;i<a->gops;i++) {
        const struct route_output *o=r->out+i;
        if(providers && o->nodes)return false;
        if(o->flags>63 || o->nodes>63 || o->pci>256 || !!(o->flags&2)!=!!o->nodes ||
           (!o->nodes && (o->pci || o->path || (o->flags&24))) ||
           (!(o->flags&8) && o->adr) || ((o->flags&16) && !o->path) ||
           ((o->flags&4) && !(o->flags&32)) ||
           (o->path && o->path!=65537 && !route_present(r,a->checked,o->path)) ||
           (o->handle && !route_present(r,a->checked,o->handle)) ||
           o->entries>128 || o->modes>63 || !!o->entries!=!!o->modes ||
           o->managers!=managers[i] || o->managers>o->entries ||
           !!o->managers!=!!(o->modes&56))return false;
        for(unsigned j=0;j<3;j++) {
            unsigned m=o->methods[j];
            if(m>r->images || (m && !(r->image[m-1].flags&1)))return false;
        }
    }
#define TAIL_EMPTY(field,n) vacant(r->field+(n),sizeof(r->field)-(n)*sizeof(r->field[0]))
    return TAIL_EMPTY(dev,a->checked) && TAIL_EMPTY(out,a->gops) &&
           TAIL_EMPTY(image,r->images) && TAIL_EMPTY(link,r->edges);
#undef TAIL_EMPTY
}

/* Only the two-output photo trial requires complete attribution to
 * authorize automatic return. A valid refusal is still useful evidence. */
static inline bool providers_complete(const struct route_report *r,const struct agent_report *a) {
    if(!provider_profile(r->magic) || r->stage || a->gops!=2 || !valid_routes(r,a))return false;
    for(unsigned i=0;i<2;i++) {
        const uint32_t *m=r->out[i].methods;
        if(!m[0] || m[0]!=m[1] || m[0]!=m[2])return false;
    }
    return true;
}
#endif
