/* Extend the PCH observation harness with a single bus-master writer. */
#define IHG_ACTIVE 1
#define BOOT_SMI_START 1
static struct mock_wake { bool uncertain; } mock_wake;
static struct { unsigned seed_smi; } air_boot;
static bool joint_owner_guard(void *j){return j==&joint && mode!=12;}
static unsigned smi,writes;
static bool bootstrap_smi_supported(void){return true;}
static unsigned bootstrap_smi_count(unsigned point){assert(point==1);return smi;}
void pci_write_config16(const struct pci_device *d,uint8_t off,uint16_t value){
    assert(d==&mock_pch && mapped && off==4 && writes<2);
    assert(command==(writes?2:6) && value==(writes?6:2));
    writes++;
    if((mode==13 && value==2) || (mode==14 && value==6))return;
    command=value;
}
#include "../kernel/src/drivers/air71_pch.inc"

static void trial(unsigned fault,unsigned stop){
    mode=fault;
    command=6;maps=writes=smi=0;mapped=false;memset(&pch,0,sizeof(pch));
    memset(mock_mmio,0,sizeof(mock_mmio));
    mock_mmio[0]=1;mock_mmio[1]=0x44;mock_mmio[8]=1;
    if(mode==9)mock_mmio[8]=0;
    if(mode==10)mock_mmio[0x80]=2;
    if(mode==11)mock_mmio[0x5c]=2;
    if(mode==18)command=2;
    clock_us=1080000;
    bool ok=true;
    for(unsigned n=9;n<=24;n++) {
        if(n==13 && mode==15)smi++;
        if(!air_pch_before(n,1000000)){ok=false;break;}
        assert(command==((n>=13 && n<=20)?2:6));
        clock_us+=10000;
        if(n==15 && mode==16)mock_mmio[0x4c]=2;
        if(n==15 && mode==17)smi++;
        if(n==stop || !air_pch_after(n)){ok=false;break;}
    }
    bool complete=air_pch_close();
    bool retained=mode==8 || mode==14 || mode==16 || mode==17;
    assert(!mapped || mode==8);
    assert(pch.complete==(!mode && !stop) && complete==(ok && !retained));
    assert((pch.uncertain || pch.owed || pch.mapped)==retained);
    if(!retained && mode!=18)assert(command==6);
    if(!mode)assert(writes==(stop && stop<13?0:2));
    else if(mode==13 || mode==16 || mode==17)assert(writes==1);
    else if(mode==14 || mode==8)assert(writes==2);
    else assert(!writes);
    printf("case=%u stop=%u\n",mode,stop);
    assert(air_pch_report()==!retained);
}
int main(void){
    joint.scope.state=1;joint.wake=&mock_wake;
    trial(0,0);
    for(unsigned n=9;n<=24;n++)trial(0,n);
    for(unsigned i=2;i<=18;i++)trial(i,0);
}
