#include "../kernel/src/air71_cpu_wake.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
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
