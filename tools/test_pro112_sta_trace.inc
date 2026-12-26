/* Hosted request source and independent OSL observer. No BAR or config
 * stores. The pinned owner and the vendor's virtual windows are distinct. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pro112_query.h"

struct request {
    unsigned phase,pci,core,wrapper,off,width,write,value;
};
static struct request script[1024];
static unsigned length,cursor,cut,selectors;
static unsigned wrapper_window=0x18101000;
static struct query_dma probes;
static bool narrow,drift_before,drift_after;
void fixture_lose_route(void);

/* Common projection of both archives. Digits select cores at +80, R
 * selects EROM. Uppercase selects wrappers at +70, lowercase requests
 * the legacy +ac alias. '=' is the one unchanged +d4 request. */
static const char route[]=
    "0R0a0a1b2c3d4e3D4E1B0A1B0A1B0A1B0A1B0A1B0A1B0A1B1B0A1B0A0A1B0A1B0A1B1B1B1B"
    "=0A1B0A1B0A1B0A1B0A1B0A1B0A1B0A0A0A0A0A1B0A0A0A1B0A1B2C1B";
enum { SELECTORS=131, PROBE_AT=127, READINESS_EVENTS=820+131, CLOCK_EVENTS=805+131+33 };
_Static_assert(sizeof route==SELECTORS+1,"PCI request count");

static void selector(unsigned i,unsigned *off,unsigned *value) {
    char c=route[i];
    if(c=='=') { *off=0xd4;*value=0x400; }
    else if(c=='R') { *off=0x80;*value=0x1810a000; }
    else if(c<='4') { *off=0x80;*value=0x18000000+4096*(c-'0'); }
    else {
        *off=c>='a'?0xac:0x70;
        *value=0x18100000+4096*(c-(*off==0xac?'a':'A'));
    }
}

static void projection(void) {
    unsigned core=0x18001000,wrapper=0x18101000;
    for(unsigned i=0;i<SELECTORS;i++) {
        if(i==PROBE_AT) {
            for(unsigned j=0;j<QUERY_OPS;j++) {
                if(j==20 || j==33 || j==46)
                    script[length++]=(struct request){2,0,core,wrapper,0x1500,4,0,0x1008};
                struct query_op q=query_expected(j);
                script[length++]=(struct request){2,0,core,wrapper,q.off,4,q.write,q.value};
            }
        }
        unsigned off,value;
        selector(i,&off,&value);
        script[length++]=(struct request){2,1,core,wrapper,off,4,1,value};
        if(off==0x80)core=value;
        if(off==0xac || off==0x70)wrapper=value;
    }
    script[length++]=(struct request){3,1,core,wrapper,0,4,0,0x43a014e4};
    const unsigned detach[]={0x3064,0x3068,0x308c};
    for(unsigned i=0;i<3;i++)
        script[length++]=(struct request){13,0,core,wrapper,detach[i],4,0,0};
}

const char *fixture_trace_init(const char *name) {
    if(!strcmp(name,"recorded")) {
        assert(scanf("%u%u",&length,&cut)==2 && (length==READINESS_EVENTS || length==CLOCK_EVENTS) && cut<=length);
        for(unsigned i=0;i<length;i++) {
            struct request *r=script+i;
            assert(scanf("%u%u%x%x%x%u%u%x",&r->phase,&r->pci,&r->core,&r->wrapper,
                         &r->off,&r->width,&r->write,&r->value)==8);
            assert((r->phase==2 || r->phase==3 || r->phase==13) && r->pci<=1 && r->write<=1);
            assert((r->width==4 || (!r->pci && r->width==2)) && !(r->off&(r->width-1)));
            assert(r->off<(r->pci?256:32768) && (r->width==4 || r->value<=UINT16_MAX));
        }
        char extra;
        assert(scanf(" %c",&extra)==EOF);
    } else if(!strncmp(name,"trace",5)) {
        projection();
        if(!strcmp(name,"trace-alias"))cut=4;
        else if(!strcmp(name,"trace-width")) { cut=PROBE_AT+1;narrow=true; }
        else if(!strcmp(name,"trace-before")) { cut=PROBE_AT+1;drift_before=true; }
        else if(!strcmp(name,"trace-drift")) { cut=PROBE_AT+2;drift_after=true; }
        else if(!strcmp(name,"trace-query"))cut=length-3;
        else if(!strcmp(name,"trace-detach"))cut=length;
        else assert(!strcmp(name,"trace"));
    } else return name;
    return cut?name:"ok";
}

#ifdef PRO112_PRIVATE_START
static bool startup_access(bool pci,uintptr_t off,unsigned n,bool write,unsigned *value);
#endif
static bool replay_access(bool pci,uintptr_t off,unsigned n,bool write,unsigned *value) {
#ifdef PRO112_PRIVATE_START
    if(result->step>=4)return startup_access(pci,off,n,write,value);
#endif
    if(cursor>=length)return false;
    const struct request *r=script+cursor;
    if(result->step!=r->phase || pci!=r->pci || window!=r->core || wrapper_window!=r->wrapper ||
       off!=r->off || n!=r->width || write!=r->write || (write && *value!=r->value))return false;
    if(pci && write) {
        unsigned target,data;
        if(selectors>=SELECTORS || result->step!=2 || n!=4)return false;
        selector(selectors,&target,&data);
        if(off!=target || *value!=data)return false;
        if(off==0x70 || off==0xac)wrapper_window=*value;
        selectors++;
    } else if(!pci && window==0x18001000 && off>=0x200 && off<0x380) {
        if(selectors!=PROBE_AT || !query_probe(&probes,bus->read(4)&0xffff,window,
            wrapper_window,result->step,off,n,write,value))return false;
        if(!write && length==CLOCK_EVENTS && *value!=r->value)return false;
    } else if(!write)*value=r->value;
    cursor++;
    if(drift_after && cursor==cut)fixture_lose_route();
    return true;
}

#ifndef PRO112_PRIVATE_START
static uint8_t snapshot[32768];
static void replay_stage(unsigned phase,void *os) {
    if(!length)return;
    assert(result->step==phase && !result->active && !rx_session->master);
    unsigned reads=result->reads,writes=result->writes;
    memcpy(snapshot,(const void *)bus->regs,sizeof snapshot);
    while(cursor<length && script[cursor].phase==phase) {
        unsigned i=cursor;
        struct request r=script[i];
        if(i+1==cut && !drift_after) {
            if(drift_before)fixture_lose_route();
            else if(narrow)r.width=2;
            else if(r.write)r.value^=1;
            else r.off^=4;
        }
        unsigned reply=0;
        volatile uint8_t *p=bus->regs+r.off;
        if(r.pci) {
            if(r.write)osl_pci_write_config(os,r.off,r.width,r.value);
            else reply=osl_pci_read_config(os,r.off,r.width);
        } else if(r.width==4) {
            if(r.write)osl_writel(r.value,(volatile uint32_t *)p);
            else reply=osl_readl((volatile uint32_t *)p);
        } else {
            if(r.write)osl_writew(r.value,(volatile uint16_t *)p);
            else reply=osl_readw((volatile uint16_t *)p);
        }
        assert(cursor==i+1 && i+1!=cut);
        /* The older request log carries zeros instead of read replies. */
        if(!r.write && length!=READINESS_EVENTS)assert(reply==r.value);
    }
    if(phase==2) {
        unsigned expected_reads=length==READINESS_EVENTS?587:length==CLOCK_EVENTS?577:45;
        unsigned expected_writes=length==READINESS_EVENTS?230:length==CLOCK_EVENTS?225:17;
        assert(result->reads-reads==expected_reads && result->writes-writes==expected_writes);
    } else {
        assert(result->reads-reads==(phase==13?3u:0u) && result->writes==writes);
    }
    assert(!memcmp(snapshot,(const void *)bus->regs,sizeof snapshot));
    assert(selectors==SELECTORS && query_complete(&probes));
    assert(window==0x18001000 && wrapper_window==0x18101000);
}

unsigned fixture_trace_end(const void *regs,const struct sta_result *r) {
    if(!cut) { assert(cursor==length);return 0; }
    const struct request *failed=script+cut-1;
    assert(cursor==cut-1+drift_after && r->step==failed->phase);
    assert(r->refused==(drift_before || drift_after?BAD_QUEUE:failed->pci?BAD_CFG:BAD_REG));
    assert(!memcmp(snapshot,regs,sizeof snapshot));
    return failed->phase;
}
#endif
