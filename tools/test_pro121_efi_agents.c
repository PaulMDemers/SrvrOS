#include <assert.h>
#include "../kernel/diagnostics/pro121_efi_agents.h"
#include "../kernel/diagnostics/pro121_efi_routes.h"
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
