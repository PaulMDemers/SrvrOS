#include <assert.h>
#include "../kernel/diagnostics/pro121_efi_agents.h"
#include "../kernel/diagnostics/pro121_efi_routes.h"
#include "../kernel/diagnostics/pro121_efi_wake.h"

static unsigned reads,fail,drift,commands,bad_command;
static uint32_t command(unsigned off) {
    assert(off==4);
    return ++commands==bad_command ? 3 : 7;
}
static bool read_word(unsigned off,unsigned n,uint32_t *out) {
    assert(n==1 && off==(reads%2 ? PRO121_WAKE_ACK : PRO121_WAKE_REQ));
    reads++;
    *out=reads==drift ? 1 : off==PRO121_WAKE_REQ ? 0x10000 : 0;
    if(reads+4==fail)*out=UINT32_MAX;
    return reads!=fail;
}
static void wake_cases(void) {
    const struct pro121_reader r={.config=command,.words=read_word};
    for(unsigned i=0;i<=16;i++) {
        fail=i<=8 ? i : 0;
        drift=i>8 && i<=12 ? i-8 : 0;
        bad_command=i>12 ? i-12 : 0;
        reads=commands=0;
        struct pro121_wake w={7,1,1,2};
        assert(pro121_read_wake(&r,&w)==(i==0));
        if(i)assert(vacant(&w,sizeof(w)));
        else assert(reads==4 && commands==4 && valid_wake(&w) && w.request==65536 && !w.ack);
    }
}
int main(void) {
    wake_cases();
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
    a.checked=a.released=2;
    struct route_report routes={.magic=0x32524750,.images=1,.edges=3,.loaded=5,
        .dev={{16,0x162b8086,0,1},{24,0x160c8086,0,1}},
        .out={{.flags=2,.nodes=2,.path=17,.entries=1,.modes=16,.managers=1,.methods={1,1,1}}},
        .image={{.flags=3}},.link={{0,1,17,1,16},{0,1,25,1,48},{1,2,0,1,16}}};
    assert(valid_routes(&routes,&a));
#define REFUSE(field,n) do {struct route_report c=routes; c.field=n; assert(!valid_routes(&c,&a));} while(0)
    REFUSE(dev[1].rid,16); REFUSE(dev[0].id,1); REFUSE(edges,49); REFUSE(images,17);
    REFUSE(link[0].image,0); REFUSE(link[1].rid,30); REFUSE(out[0].path,9);
    REFUSE(out[0].methods[2],2); REFUSE(out[0].managers,0); REFUSE(image[0].flags,2);
    REFUSE(dev[2].id,123); REFUSE(link[2].output,0); REFUSE(link[2].mode,2);
    REFUSE(reason,1); REFUSE(item,1); REFUSE(stage,1);
    REFUSE(magic,PRO121_PROVIDERS);
    routes.magic=PRO121_PROVIDERS;
    routes.out[0].nodes=routes.out[0].path=routes.out[0].flags=0;
    assert(valid_routes(&routes,&a));
    REFUSE(link[2].kind,4); REFUSE(link[2].kind,3); REFUSE(out[0].methods[0],2);
    REFUSE(id_errors[0],1); REFUSE(id_errors[3],1);
    assert(!providers_complete(&routes,&a));
    struct agent_report two=a;
    struct route_report both=routes;
    two.gops=2;
    assert(!providers_complete(&both,&two));
    both.out[1].methods[0]=both.out[1].methods[1]=both.out[1].methods[2]=1;
    assert(providers_complete(&both,&two));
    both.images=2;
    both.image[1].flags=1;
    both.out[1].methods[1]=2;
    assert(valid_routes(&both,&two) && !providers_complete(&both,&two));
    both.out[1].methods[0]=both.out[1].methods[2]=2;
    assert(providers_complete(&both,&two));
    struct route_report panel=both;
    panel.magic=PRO121_PANEL;
    panel.out[0].flags=37;
    panel.out[1].flags=36;
    panel.image[0]=(struct route_image){.flags=0x0c4403,.file={0x0cb4e51b,0x4afea3ca,0x38cbb6b5,0xe3aed17e}};
    panel.image[1]=(struct route_image){.flags=0x0c4401,.file={0x4ddeafa4,0x4b9df480,0x3a1e9b88,0xd65b60e6}};
    panel.panel=(struct panel_report){.gpu=1,.core=2,.output=2,.entries=8,.drivers=1,.children=6,
        .child=3,.same_agent=1,.instances=2,.instance=1,.gpu_nodes=2,.child_nodes=3,.output_nodes=4,
        .backlight=1,.connector=1,.passes=2};
    assert(providers_complete(&panel,&two));
#define PANEL_BAD(field,n) do {struct route_report v=panel; v.field=n; assert(!valid_routes(&v,&two));} while(0)
    PANEL_BAD(panel.drivers,2); PANEL_BAD(panel.children,17); PANEL_BAD(panel.child,7);
    PANEL_BAD(panel.child,0); PANEL_BAD(panel.entries,6); PANEL_BAD(panel.gpu,2);
    PANEL_BAD(panel.core,1); PANEL_BAD(panel.output,1); PANEL_BAD(panel.instance,3);
    PANEL_BAD(panel.synthetic,2); PANEL_BAD(panel.backlight,2); PANEL_BAD(panel.connector,2);
    PANEL_BAD(panel.passes,1); PANEL_BAD(panel.child_nodes,4); PANEL_BAD(panel.gpu_nodes,3);
    PANEL_BAD(image[0].file[3],0); PANEL_BAD(image[1].file[3],0);
    PANEL_BAD(magic,PRO121_MARKED_PATHS); PANEL_BAD(out[1].flags,32);
    panel.magic=PRO121_CONNECTOR;
    assert(!valid_routes(&panel,&two));
    panel.panel.same_agent=0;
    panel.connector=(struct connector_report){.entries=2,.drivers=1,.children=1,.output_child=1,
        .output_same_agent=1,.child_binding=1,.child_image=2,.driver_image=2,.same_child=1};
    assert(providers_complete(&panel,&two));
    PANEL_BAD(magic,PRO121_PANEL); PANEL_BAD(panel.connector,0); PANEL_BAD(connector.entries,1);
    PANEL_BAD(connector.drivers,0); PANEL_BAD(connector.drivers,2); PANEL_BAD(connector.output_child,0);
    PANEL_BAD(connector.child_binding,0); PANEL_BAD(connector.child_image,1); PANEL_BAD(connector.driver_image,3);
    PANEL_BAD(connector.same_private,1); PANEL_BAD(panel.same_agent,1);
    panel.connector.same_child=0;
    panel.connector.driver_image=1;
    assert(providers_complete(&panel,&two));
    PANEL_BAD(connector.same_private,1);
    panel.magic=PRO121_EXIT_PROFILE;
    panel.connector.child_image=1;
    panel.connector.driver_image=2;
    PANEL_BAD(profile.passes,2);
    panel.profile=(struct exit_profile){.platform=0x162b0002,.panel_gate=1,.aux_gate=1,.event_set=1,.stops=3,.passes=2};
    assert(providers_complete(&panel,&two));
    PANEL_BAD(magic,PRO121_CONNECTOR); PANEL_BAD(profile.aux_gate,0); PANEL_BAD(profile.platform,0x162b0001);
    PANEL_BAD(profile.event_set,2); PANEL_BAD(profile.suppressed,10); PANEL_BAD(profile.stops,2);
    PANEL_BAD(profile.passes,1); PANEL_BAD(connector.child_image,2);
    panel.magic=PRO121_WAKE_PROFILE;
    assert(!valid_routes(&panel,&two));
    panel.wake=(struct pro121_wake){7,0x10000,0,2};
    assert(providers_complete(&panel,&two));
    PANEL_BAD(magic,PRO121_EXIT_PROFILE); PANEL_BAD(wake.command,3);
    PANEL_BAD(wake.request,UINT32_MAX); PANEL_BAD(wake.ack,UINT32_MAX);
    PANEL_BAD(wake.passes,1); PANEL_BAD(profile.passes,0);
    panel.magic=PRO121_PLATFORM;
    assert(providers_complete(&panel,&two));
    PANEL_BAD(platform.slot,1); PANEL_BAD(platform.passes,2);
    panel.platform=(struct platform_report){1,0,0,0,1,1,2};
    assert(providers_complete(&panel,&two));
    PANEL_BAD(magic,PRO121_WAKE_PROFILE); PANEL_BAD(platform.matched,0);
    PANEL_BAD(platform.marker,10); PANEL_BAD(platform.guarded,2); PANEL_BAD(platform.gate,2);
    PANEL_BAD(platform.bar,3); PANEL_BAD(platform.slot,2); PANEL_BAD(platform.passes,1);
    panel.magic=PRO121_STORAGE;
    assert(!valid_routes(&panel,&two));
    two.checked=two.released=3;
    panel.dev[2]=(struct route_device){0x400,0xa801144d,0x01060101,1};
    panel.images=3;
    panel.image[2]=(struct route_image){.flags=0x0c4403,.version=0xfffffff0,
        .file={0x95af7e4d,0x47ffc45d,0xbcd9b2ae,0x3f6b4613}};
    panel.link[panel.edges++]=(struct route_link){0,1,0x401,3,16};
    assert(providers_complete(&panel,&two));
    PANEL_BAD(dev[2].rid,0xfa); PANEL_BAD(dev[2].drivers,0); PANEL_BAD(dev[2].drivers,2);
    PANEL_BAD(dev[2].id,0x29228086); PANEL_BAD(dev[2].cr,0x01060102);
    PANEL_BAD(image[2].version,1); PANEL_BAD(image[2].flags,0x0c4401);
    PANEL_BAD(link[3].image,1); PANEL_BAD(link[3].mode,8); PANEL_BAD(link[3].rid,25);
    PANEL_BAD(connector.child_image,3); PANEL_BAD(connector.driver_image,3);
    PANEL_BAD(link[2].image,3); PANEL_BAD(edges,3); PANEL_BAD(out[1].methods[0],3);
    PANEL_BAD(clients.passes,2);
    panel.magic=PRO121_MEDIA;
    assert(!valid_routes(&panel,&two));
    panel.clients=(struct media_report){.scanned=6,.media=3,.descendants=2,.disk=2,.fs=1,
        .info=1,.paired=1,.split=1,.split_users=2,.split_drivers=1,.block_users=3,.disk_users=1,.fs_users=1,.other_users=2,
        .drivers=2,.children=2,.shared=3,.agents=4,.anonymous=1,.passes=2};
    assert(providers_complete(&panel,&two));
    PANEL_BAD(magic,PRO121_STORAGE); PANEL_BAD(clients.passes,1); PANEL_BAD(clients.media,2);
    PANEL_BAD(clients.scanned,2); PANEL_BAD(clients.scanned,65); PANEL_BAD(clients.disk,0);
    PANEL_BAD(clients.fs,0); PANEL_BAD(clients.info,4); PANEL_BAD(clients.paired,4);
    PANEL_BAD(clients.split,0); PANEL_BAD(clients.split_users,3); PANEL_BAD(clients.split_drivers,3);
    PANEL_BAD(clients.split_anonymous,2); PANEL_BAD(clients.split_users,0);
    PANEL_BAD(clients.children,3); PANEL_BAD(clients.shared,4); PANEL_BAD(clients.agents,0);
    PANEL_BAD(clients.agents,7); PANEL_BAD(clients.anonymous,4); PANEL_BAD(clients.other_users,512);
    PANEL_BAD(dev[2].drivers,0); PANEL_BAD(image[2].version,1);
    two.checked=two.released=2;
#undef PANEL_BAD
    both.magic=PRO121_PROVIDER_PATHS;
    assert(!providers_complete(&both,&two));
    both.image[0].flags=0x0c0103;
    both.image[1].flags=0x040201;
    assert(!valid_routes(&both,&two));
    both.image[1].file[0]=1;
    assert(providers_complete(&both,&two));
    both.magic=PRO121_MARKED_PATHS;
    both.image[0].flags=0x0c4203;
    both.image[1].flags=0x44e401;
    assert(providers_complete(&both,&two));
    both.magic=PRO121_PROVIDER_PATHS;
    assert(!valid_routes(&both,&two));
    both.magic=PRO121_MARKED_PATHS;
    both.image[0].flags=0x2c4203;
    assert(!valid_routes(&both,&two));
    both.image[0].flags=0x0c2203;
    assert(!valid_routes(&both,&two));
    both.image[0].flags=0x0c1003;
    assert(!valid_routes(&both,&two));
    both.image[0].flags=0x0c9003;
    assert(valid_routes(&both,&two));
    both.magic=PRO121_PROVIDER_PATHS;
    both.image[1].flags=0x040201;
    both.image[0].flags=0x010c03;
    assert(!valid_routes(&both,&two));
    both.image[0].flags=0x110103;
    assert(!valid_routes(&both,&two));
    both.image[0].flags=0x011003;
    assert(valid_routes(&both,&two));
    both.image[0].file[0]=1;
    assert(!valid_routes(&both,&two));
    both.image[0].file[0]=0;
    both.magic=PRO121_PROVIDERS;
    assert(!valid_routes(&both,&two));
    both.image[0].flags=3;
    both.image[1].flags=1;
    both.out[0].methods[0]=0;
    assert(!providers_complete(&both,&two));
    a.checked=a.released=3;
    routes.dev[2]=(struct route_device){177,UINT32_MAX,UINT32_MAX,0};
    routes.id_errors[0]=4;
    assert(valid_routes(&routes,&a));
    REFUSE(dev[2].id,1); REFUSE(dev[2].cr,1);
    a.checked=a.released=2;
    routes=(struct route_report){.magic=0x32524750,.stage=4,.item=1,.reason=3,
        .dev={{16,0x162b8086,0,1},{24,0x160c8086,0,1}}};
    assert(valid_routes(&routes,&a));
    REFUSE(magic,PRO121_PROVIDERS);
    REFUSE(clients.passes,2);
    REFUSE(stage,0); REFUSE(stage,7); REFUSE(item,0); REFUSE(item,2); REFUSE(reason,9);
    REFUSE(out[0].methods[0],1); REFUSE(image[0].flags,1); REFUSE(link[0].mode,8);
    REFUSE(dev[1].rid,25); REFUSE(dev[2].rid,50); REFUSE(loaded,1);
    routes=(struct route_report){.magic=PRO121_PCI_ONLY,
        .dev={{16,0x162b8086,0,1},{24,0x160c8086,0,1}}};
    assert(valid_routes(&routes,&a));
    REFUSE(magic,0x32524750); REFUSE(stage,1); REFUSE(item,1); REFUSE(reason,1);
    REFUSE(dev[1].rid,16); REFUSE(dev[2].id,1); REFUSE(dev[0].drivers,0);
    REFUSE(images,1); REFUSE(edges,1); REFUSE(loaded,1); REFUSE(out[3].methods[2],1);
    REFUSE(image[15].flags,1); REFUSE(link[47].mode,8);
    return 0;
}
