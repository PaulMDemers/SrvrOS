/* Native SrvrOS services for the locally supplied Broadcom hybrid object.
 * No Linux module, runtime or wireless stack. The attach-only client cannot
 * start a radio, publish DMA descriptors or schedule callbacks after detach. */
#include "bcm4360_sta.h"
#include <stdarg.h>

extern bool wlc_chipmatch(uint16_t,uint16_t);
extern void *wlc_attach(void *,uint16_t,uint16_t,unsigned,bool,void *,void *,unsigned,void *,unsigned *);
extern unsigned wlc_detach(void *);
extern int wlc_ioctl(void *,int,void *,int,void *);
extern void *wlc_wlcif_get_by_index(void *,unsigned);
_Static_assert(sizeof(struct sta_revision)==68,"WLC_GET_REVINFO ABI");

static const struct sta_bus *bus;
static struct sta_result *result;
static unsigned used;
uint32_t g_assert_type;
enum { PCI=1, GET_REVINFO=98, BAD_CFG=1, BAD_REG, BAD_MAP, NO_SPACE, BAD_FREE,
       BAD_TIMER, UNEXPECTED_IO, BAD_FORMAT, DELAY_FAILED, BAD_PACKET };
static void refuse(unsigned code,unsigned detail) {
    if(!result->refused) { result->refused=code; result->detail=detail; }
}

void *osl_memset(void *d,int c,size_t n) {
    for(size_t i=0;i<n;i++) ((uint8_t *)d)[i]=c;
    return d;
}
void *osl_memcpy(void *d,const void *s,size_t n) {
    for(size_t i=0;i<n;i++) ((uint8_t *)d)[i]=((const uint8_t *)s)[i];
    return d;
}
void *osl_memmove(void *d,const void *s,size_t n) {
    if((uintptr_t)d<=(uintptr_t)s) return osl_memcpy(d,s,n);
    while(n) { n--; ((uint8_t *)d)[n]=((const uint8_t *)s)[n]; }
    return d;
}
int osl_memcmp(const void *a,const void *b,size_t n) {
    for(size_t i=0;i<n;i++) {
        int diff=((const uint8_t *)a)[i]-((const uint8_t *)b)[i];
        if(diff) return diff;
    }
    return 0;
}
int osl_strlen(const char *s) { int n=0;while(s[n]) n++;return n; }
int osl_strncmp(const char *s,const char *t,unsigned n) {
    while(n--) { int d=(uint8_t)*s-(uint8_t)*t++;if(d || !*s++)return d; }
    return 0;
}
int osl_strcmp(const char *s,const char *t) { return osl_strncmp(s,t,UINT32_MAX); }
char *osl_strcpy(char *d,const char *s) { return osl_memcpy(d,s,(size_t)osl_strlen(s)+1); }
char *osl_strncpy(char *d,const char *s,unsigned n) {
    for(unsigned i=0;i<n;i++) { d[i]=*s;if(*s)s++; }
    return d;
}
char *osl_strchr(const char *s,int c) { do { if(*s==(char)c)return (char *)s; }while(*s++);return NULL; }
char *osl_strrchr(const char *s,int c) {
    char *last=NULL;
    do { if(*s==(char)c)last=(char *)s; }while(*s++);
    return last;
}

/* Board-variable names use the integer/string subset of printf. Suppress
 * unsolicited vendor debug output (which can include device identifiers). */
int osl_printf(const char *fmt,...) { (void)fmt;return 0; }
int osl_vsnprintf(char *dst,size_t size,const char *fmt,va_list args) {
    size_t n=0;
#define PUT(ch) do { char byte=(ch); if(n+1<size)dst[n]=byte;n++; }while(0)
    while(*fmt) {
        if(*fmt!='%') { PUT(*fmt++);continue; }
        fmt++;
        if(*fmt=='%') { PUT(*fmt++);continue; }
        char pad=*fmt=='0'?'0':' ';
        unsigned width=0;
        while(*fmt>='0' && *fmt<='9') {
            width=width*10+*fmt++-'0';
            if(width>4096)goto invalid;
        }
        bool wide=*fmt=='l';
        if(wide)fmt++;
        if(*fmt=='s') {
            const char *s=va_arg(args,const char *);
            if(!s)s="(null)";
            while(*s) { PUT(*s++); }
        } else if(*fmt=='c') { PUT(va_arg(args,int)); }
        else {
            bool hex=*fmt=='x' || *fmt=='X';
            bool sign=*fmt=='d' || *fmt=='i';
            if(!hex && !sign && *fmt!='u')goto invalid;
            const char *digits=*fmt=='X'?"0123456789ABCDEF":"0123456789abcdef";
            unsigned radix=hex?16:10, pos=0;
            char tmp[24];
            uint64_t v;
            if(sign) {
                int64_t i=wide?va_arg(args,long):va_arg(args,int);
                v=(uint64_t)i;
                if(i<0) { PUT('-');v=0-v;if(width)width--; }
            } else v=wide?va_arg(args,unsigned long):va_arg(args,unsigned);
            do { tmp[pos++]=digits[v%radix];v/=radix; }while(v);
            while(width>pos) { PUT(pad);width--; }
            while(pos) { PUT(tmp[--pos]); }
        }
        fmt++;
    }
#undef PUT
    if(size)dst[n<size?n:size-1]=0;
    return (int)n;
invalid:
    refuse(BAD_FORMAT,(uint8_t)*fmt);
    if(size)dst[0]=0;
    return -1;
}
int osl_snprintf(char *s,size_t n,const char *f,...) {
    va_list ap;va_start(ap,f);int rc=osl_vsnprintf(s,n,f,ap);va_end(ap);return rc;
}
int osl_sprintf(char *s,const char *f,...) {
    va_list ap;va_start(ap,f);int rc=osl_vsnprintf(s,SIZE_MAX,f,ap);va_end(ap);return rc;
}

/* The whole contiguous allocation is retired together with the fenced
 * client. Freed addresses cannot be reused during this attempt. */
static void *allocate(unsigned n,unsigned alignment) {
    uint64_t p=(uint64_t)bus->physical+used+16;
    p=(p+alignment-1)&~(uint64_t)(alignment-1);
    if(!n || p+n>(uint64_t)bus->physical+bus->capacity) { refuse(NO_SPACE,n);return NULL; }
    used=(unsigned)(p+n-bus->physical);
    uint32_t *ptr=(void *)(bus->pool+used-n);
    ptr[-1]=n;
    result->allocated+=n;
    result->peak=used;
    return osl_memset(ptr,0,n);
}
void *osl_malloc(void *os,unsigned n) { (void)os;return allocate(n,16); }
void osl_mfree(void *os,void *ptr,unsigned n) {
    (void)os;
    uintptr_t off=(uintptr_t)ptr-(uintptr_t)bus->pool;
    if(off<16 || off>=used || (off&15) || !n || ((uint32_t *)ptr)[-1]!=n || result->allocated<n) {
        refuse(BAD_FREE,n);return;
    }
    ((uint32_t *)ptr)[-1]=0;result->allocated-=n;
}
unsigned osl_malloced(void *os) { (void)os;return result->allocated; }
void *osl_dma_alloc_consistent(void *os,unsigned n,uint16_t bits,unsigned *total,unsigned long *pa) {
    (void)os;
    if(bits>20) { refuse(NO_SPACE,bits);return NULL; }
    void *p=allocate(n,bits<12?4096:1u<<bits);
    if(p) { *total=n;*pa=bus->physical+((uint8_t *)p-bus->pool); }
    return p;
}
void osl_dma_free_consistent(void *os,void *va,unsigned n,unsigned long pa) {
    if(pa!=bus->physical+((uintptr_t)va-(uintptr_t)bus->pool))refuse(BAD_FREE,n);
    else osl_mfree(os,va,n);
}
unsigned osl_dma_map(void *os,void *va,unsigned n,int dir,void *pkt,void *map) {
    (void)os;(void)va;(void)n;(void)dir;(void)pkt;(void)map;refuse(UNEXPECTED_IO,1);return 0;
}
void osl_dma_unmap(void *os,unsigned pa,unsigned n,int dir) {
    (void)os;(void)pa;(void)n;(void)dir;refuse(UNEXPECTED_IO,2);
}
void *osl_cached(void *p) { return p; }
void *osl_uncached(void *p) { return p; }
unsigned osl_sysuptime(void) { return bus->now()/1000; }
void osl_delay(unsigned us) { if(!bus->delay(us)) refuse(DELAY_FAILED,us); }
unsigned osl_pci_bus(void *os) { (void)os;return 3; }
unsigned osl_pci_slot(void *os) { (void)os;return 0; }
unsigned osl_pci_read_config(void *os,unsigned off,unsigned n) {
    (void)os;
    if(n!=4 || off>252 || (off&3)) { refuse(BAD_CFG,off);return UINT32_MAX; }
    return bus->read(off);
}
void osl_pci_write_config(void *os,unsigned off,unsigned n,unsigned value) {
    (void)os;
    if(n!=4 || off>252 || (off&3) || !bus->write(off,value))refuse(BAD_CFG,off);
}
static bool inside(uintptr_t p,uintptr_t base,unsigned length,unsigned n) {
    return n && n<=length && p-base<=length-n;
}
void *osl_reg_map(unsigned addr,unsigned n) {
    if(inside(addr,bus->base,32768,n))return (void *)(bus->regs+(addr-bus->base));
    if(inside(addr,bus->ram_base,2097152,n))return (void *)(bus->ram+(addr-bus->ram_base));
    refuse(BAD_MAP,addr);return NULL;
}
void osl_reg_unmap(void *va) { (void)va; } /* mappings owned by the PCI caller */
static bool reg_ok(uintptr_t p,unsigned n) {
    if(!(p&(n-1)) && (inside(p,(uintptr_t)bus->regs,32768,n) ||
                       inside(p,(uintptr_t)bus->ram,2097152,n)))return true;
    refuse(BAD_REG,(unsigned)p);return false;
}
#define ACCESS(suffix,type) \
type osl_read##suffix(volatile type *p) { \
    if(!reg_ok((uintptr_t)p,sizeof(type)))return (type)-1; \
    result->reads++;return *p; \
} \
void osl_write##suffix(type v,volatile type *p) { \
    if(reg_ok((uintptr_t)p,sizeof(type))) { result->writes++;*p=v; } \
}
ACCESS(b,uint8_t)
ACCESS(w,uint16_t)
ACCESS(l,uint32_t)

struct packet {
    void *link,*next;
    unsigned pri,start,length,capacity;
    uint8_t tag[32],data[];
};
static unsigned packets;
struct packet *osl_pktget(void *os,unsigned n) {
    if(n>65536) { refuse(BAD_PACKET,n);return NULL; }
    struct packet *p=osl_malloc(os,sizeof(*p)+n+256);
    if(p) { p->length=n;p->start=128;p->capacity=n+256;packets++; }
    return p;
}
void osl_pktfree(void *os,struct packet *p,bool send) {
    if(send)refuse(UNEXPECTED_IO,3);
    while(p && packets) {
        struct packet *next=p->next;
        packets--;osl_mfree(os,p,sizeof(*p)+p->capacity);p=next;
    }
    if(p)refuse(BAD_PACKET,0);
}
unsigned osl_pktalloced(void *os) { (void)os;return packets; }
struct packet *osl_pktdup(void *os,struct packet *p) {
    struct packet *copy=osl_pktget(os,p->length);
    if(copy) {
        copy->pri=p->pri;
        osl_memcpy(copy->data+copy->start,p->data+p->start,p->length);
    }
    return copy;
}
uint8_t *osl_pktdata(void *os,struct packet *p) { (void)os;return p->data+p->start; }
unsigned osl_pktlen(void *os,struct packet *p) { (void)os;return p->length; }
unsigned osl_pktheadroom(void *os,struct packet *p) { (void)os;return p->start; }
unsigned osl_pkttailroom(void *os,struct packet *p) { (void)os;return p->capacity-p->length-p->start; }
void *osl_pktnext(void *os,struct packet *p) { (void)os;return p->next; }
void osl_pktsetnext(struct packet *p,void *next) { p->next=next; }
void osl_pktsetlen(void *os,struct packet *p,unsigned n) {
    (void)os;
    if(n<=p->capacity-p->start)p->length=n;
    else refuse(BAD_PACKET,n);
}
void *osl_pktpush(void *os,struct packet *p,int n) {
    if((unsigned)n>p->start) { refuse(BAD_PACKET,n);return NULL; }
    p->start-=n;p->length+=n;return osl_pktdata(os,p);
}
void *osl_pktpull(void *os,struct packet *p,int n) {
    if((unsigned)n>p->length) { refuse(BAD_PACKET,n);return NULL; }
    p->start+=n;p->length-=n;return osl_pktdata(os,p);
}
void *osl_pkttag(struct packet *p) { return p->tag; }
void *osl_pktlink(struct packet *p) { return p->link; }
void osl_pktsetlink(struct packet *p,void *x) { p->link=x; }
unsigned osl_pktprio(struct packet *p) { return p->pri; }
void osl_pktsetprio(struct packet *p,unsigned x) { p->pri=x; }
bool osl_pktshared(void *p) { (void)p;return false; }

/* There is no event loop during synchronous attach. Keep timer ownership
 * explicit, check cancellation and reject a request to bring up the link. */
struct sta_timer { void (*fn)(void *);void *arg;bool armed; };
void *wl_init_timer(void *wl,void (*fn)(void *),void *arg,const char *name) {
    struct sta_timer *t=osl_malloc(wl,sizeof(*t));
    if(t) { t->fn=fn;t->arg=arg;result->timers++; }
    return t;
}
void wl_add_timer(void *wl,struct sta_timer *t,unsigned ms,int periodic) { t->armed=true; }
bool wl_del_timer(void *wl,struct sta_timer *t) { t->armed=false;return true; }
void wl_free_timer(void *wl,struct sta_timer *t) {
    if(!t || !result->timers) { refuse(BAD_TIMER,0);return; }
    wl_del_timer(wl,t);result->timers--;osl_mfree(wl,t,sizeof(*t));
}
unsigned wl_pcie_bar1(void *wl,uint8_t **addr) { *addr=(uint8_t *)bus->ram;return 2097152; }
int wl_osl_pcie_rc(void *wl,unsigned op,int param) { return 0; }
bool wl_alloc_dma_resources(void *wl,unsigned width) { return width>=32; }
char *wl_ifname(void *wl,void *iface) { return "wl0"; }
void wl_dump_ver(void *wl,void *buf) {}
void wl_event(void *wl,char *name,void *event) {}
void wl_event_sync(void *wl,char *name,void *event) {}
void wl_txflowcontrol(void *wl,void *iface,bool active,int pri) {}
void wl_set_monitor(void *wl,int enabled) { if(enabled)refuse(UNEXPECTED_IO,4); }
void wl_monitor(void *wl,void *rx,void *pkt) { refuse(UNEXPECTED_IO,5); }
void wl_sendup(void *wl,void *iface,void *p,int count) { refuse(UNEXPECTED_IO,6); }
int wl_up(void *wl) { refuse(UNEXPECTED_IO,7);return -1; }
void wl_down(void *wl) { refuse(UNEXPECTED_IO,8); }
unsigned wl_reset(void *wl) { refuse(UNEXPECTED_IO,9);return 0; }
void wl_init(void *wl) { refuse(UNEXPECTED_IO,10); }
void wl_intrson(void *wl) { refuse(UNEXPECTED_IO,11); }
unsigned wl_intrsoff(void *wl) { return 0; }
void wl_intrsrestore(void *wl,unsigned mask) { if(mask)refuse(UNEXPECTED_IO,12); }
void osl_pcmcia_read_attr(void *os,unsigned off,char *buf,int n) { refuse(UNEXPECTED_IO,13); }
void osl_pcmcia_write_attr(void *os,unsigned off,char *buf,int n) { refuse(UNEXPECTED_IO,14); }
void *osl_os_open_image(char *name) { return NULL; }
int osl_os_get_image_block(char *buf,int len,void *image) { return -1; }
void osl_os_close_image(void *image) {}

bool sta_matches(uint16_t vendor,uint16_t device) {
    return vendor==0x14e4 && device==0x43a0 && wlc_chipmatch(vendor,device);
}
bool sta_attach(const struct sta_bus *ops,struct sta_result *out) {
    if(bus || !ops || !out || !ops->regs || !ops->ram || !ops->pool || !ops->physical ||
       !ops->capacity || ops->capacity>UINT32_MAX-ops->physical ||
       ((ops->physical|(uintptr_t)ops->pool)&4095) || !ops->read || !ops->write ||
       !ops->now || !ops->delay || !sta_matches(0x14e4,0x43a0))return false;
    *out=(struct sta_result){0};
    bus=ops;result=out;packets=used=0;
    struct {
        bool tags,mmio;
        void *tx_fn,*tx_ctx,*reserved[3];
    } os={.tags=true,.mmio=true};
    unsigned unit=0;
    void *core=wlc_attach(&unit,0x14e4,0x43a0,0,false,&os,(void *)ops->regs,PCI,(void *)ops,&out->error);
    if(core) {
        out->attached=true;
        void *iface=wlc_wlcif_get_by_index(core,0);
        out->queried=iface && !wlc_ioctl(core,GET_REVINFO,&out->rev,sizeof(out->rev),iface);
        out->pending=wlc_detach(core);
    }
    bus=NULL;result=NULL;
    return out->queried && !out->pending && !out->refused && !out->allocated && !out->timers &&
        !packets && !out->error && out->rev.vendor==0x14e4 && out->rev.device==0x43a0 &&
        out->rev.chip==0x4360 && out->rev.bus==PCI;
}
