#include "../kernel/src/air71_cpu_wake.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    struct tick_counts counts={0};
    struct tick_observation o={0};
    tick_classify(&counts,&o);
    assert(!counts.clear);
    o.timer=true;
    tick_deadline(&o,100,104,false);
    tick_classify(&counts,&o);
    assert(counts.clear==1 && counts.clear_long==1);
    tick_deadline(&o,100,100,true);
    tick_classify(&counts,&o);
    tick_deadline(&o,100,103,false);
    tick_classify(&counts,&o);
    assert(counts.sleep_only==2 && counts.sleep_long==1);
    tick_deadline(&o,100,100,false);
    tick_classify(&counts,&o);
    o=(struct tick_observation){.timer=true};
    tick_deadline(&o,100,99,true);
    tick_classify(&counts,&o);
    assert(counts.other_due==2);
    o.net=o.io=o.ready=true;
    tick_classify(&counts,&o);
    assert(counts.veto==1 && counts.net==1 && counts.io==1 && counts.ready==1);
    struct wake_counts c={0};
    for(unsigned i=0;i<256;i++) {
        wake_record(&c,i,3,42,42);
        wake_record(&c,i,0,41,42);
        wake_record(&c,i,0,42,42);
    }
    for(unsigned i=0;i<17;i++) assert(c.lines[i]==1);
    wake_record(&c,32,8,42,42);
    assert(c.lines[0]==2 && c.lines[1]==1);
    uint8_t data[]={0,8,0,0,1,0,0,0, 0,8,1,2,1,0,0,0, 0,8,2,255,0,0,0,0};
    struct wake_inventory m=wake_inventory(data,sizeof(data));
    assert(m.valid && m.enabled==5 && m.disabled==1);
    assert(!wake_inventory(data,sizeof(data)-1).valid);
    data[11]=0;assert(!wake_inventory(data,sizeof(data)).valid);
    data[11]=32;assert(!wake_inventory(data,sizeof(data)).valid);
    data[0]=9;assert(!wake_inventory(data,sizeof(data)).valid);
    data[0]=0;data[1]=0;assert(!wake_inventory(data,sizeof(data)).valid);
    if(argc==2) {
        FILE *f=fopen(argv[1],"rb");assert(f);
        uint8_t table[4096];size_t n=fread(table,1,sizeof(table),f);fclose(f);
        assert(n>44 && n<sizeof(table) && !memcmp(table,"APIC",4));
        m=wake_inventory(table+44,n-44);
        assert(m.valid && m.enabled==15 && m.disabled==4);
    }
    puts("PASS HLT resume filtering, IRQ slots and MADT inventory");
}
