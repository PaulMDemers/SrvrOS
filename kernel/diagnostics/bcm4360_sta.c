/* Native SrvrOS services for the locally supplied Broadcom hybrid object.
 * This client stages descriptors with bus mastering off. Its timers never
 * leave this synchronous owner. No Linux module or Linux runtime is loaded. */
#include "bcm4360_sta.h"
#include <stdarg.h>
#ifdef SRVROS_PRO112_RX
#if defined(SRVROS_PRO112_OWNER) || defined(SRVROS_PRO112_ATTACH_MODEL)
#error The Pro receive transport must be a separate build
#endif
#include "pro112_rx.h"
#endif
#ifdef SRVROS_PRO112_OWNER
#include "pro112_owner.h"
#ifdef SRVROS_PRO112_ATTACH_MODEL
#error The native owner cannot use the scripted model
#endif
#endif

extern bool wlc_chipmatch(uint16_t,uint16_t);
extern void *wlc_attach(void *,uint16_t,uint16_t,unsigned,bool,void *,void *,unsigned,void *,unsigned *);
extern int wlc_up(void *);
extern bool wlc_sendpkt(void *,void *,void *);
extern unsigned wlc_down(void *);
extern void wlc_reset(void *);
extern void wlc_init(void *);
extern bool wlc_isr(void *,bool *);
struct sta_dpc_info { unsigned processed; };
extern bool wlc_dpc(void *,bool,struct sta_dpc_info *);
extern bool wlc_intrsupd(void *);
extern void wlc_intrson(void *);
extern unsigned wlc_intrsoff(void *);
extern void wlc_intrsrestore(void *,unsigned);
extern void *wlc_pub(void *);
extern int wlc_set(void *,int,int);
extern int wlc_iovar_getint(void *,const char *,int *);
extern int wlc_iovar_setint(void *,const char *,int);
extern unsigned wlc_detach(void *);
extern int wlc_ioctl(void *,int,void *,int,void *);
extern void *wlc_wlcif_get_by_index(void *,unsigned);
_Static_assert(sizeof(struct sta_revision)==68,"WLC_GET_REVINFO ABI");

static const struct sta_bus *bus;
static struct sta_result *result;
static bool sta_rx_enabled(const struct sta_bus *ops) { return ops->master || ops->batch; }
static unsigned used,window;
static void *controller;
static bool starting,stopping,servicing,firing;
enum { SAMPLE_LIMIT=8, POSTED=256, MAX_SLOTS=2048, MAX_CONSUMED=65536 };
static unsigned posted_rx[POSTED];
static uint8_t saved_rx[SAMPLE_LIMIT][2048] __attribute__((aligned(16)));
enum { MAX_RINGS=32, MAX_BUFFERS=512 };
struct region { unsigned pa,length; };
static struct region rings[MAX_RINGS];
uint32_t g_assert_type;
enum { PCI=1, GET_REVINFO=98, BAD_CFG=1, BAD_REG, BAD_MAP, NO_SPACE, BAD_FREE,
       BAD_TIMER, UNEXPECTED_IO, BAD_FORMAT, DELAY_FAILED, BAD_PACKET, POLL_TIMEOUT, BAD_QUEUE };
static void refuse(unsigned code,unsigned detail) {
#ifdef SRVROS_PRO112_ATTACH_MODEL
    result->refusals++;
#endif
    if(!result->refused) { result->refused=code; result->detail=detail; }
}

/* Synchronous platform checks and the radio startup guard may abandon an attempt.
 * They check the budget before accessing hardware, with no kernel lock
 * held. No callback can run later, and the PCI owner outside this frame
 * still fences the card and retires the entire private pool. */
static void *outer_escape[5],*pump_escape[5];
static void **escape=outer_escape;
static uint64_t began;
static _Noreturn void timeout(unsigned reason,unsigned detail) {
    if((starting || servicing) && bus->watch_stop)bus->watch_stop();
    result->timed_out=true;
    refuse(reason,detail);
    __builtin_longjmp(escape,1);
}
#ifdef SRVROS_PRO112_OWNER
/* Policy stops use the same synchronous unwind as a deadline. Preserve
 * the distinction in the receipt. Only attach can enter this variant. */
static _Noreturn void owner_stop(unsigned reason,unsigned detail) {
    refuse(reason,detail);
    __builtin_longjmp(escape,1);
}
#endif
static void budget(void) {
    unsigned n=++result->callbacks;
    if(n<4000000 && ((n&255) || bus->now()-began<3000000))return;
    timeout(POLL_TIMEOUT,result->step);
}
#ifdef SRVROS_PRO112_RX
static struct pro112_rx *rx_session;
static void startup_checkpoint(enum pro112_startup_point point);
static _Noreturn void rx_refuse(unsigned code,unsigned detail) {
    if((starting || servicing) && bus->watch_stop)bus->watch_stop();
    refuse(code,detail);
    __builtin_longjmp(escape,1);
}
static void check_session(void) {
    if(rx_session && (rx_session->bus!=bus || rx_session->result!=result ||
       !pro112_rx_session_check(rx_session)))rx_refuse(BAD_QUEUE,result->step);
}
#endif
static void step(unsigned id,const char *name) {
    result->step=id;
    if(bus->progress)bus->progress(id,name);
#ifdef SRVROS_PRO112_RX
    check_session();
#endif
}

/* Record only the first occurrence of each operation. Never log device
 * data or packet contents. Leave the parent stage intact for timeouts. */
static void milestone(unsigned n,const char *name) {
    if(result->step!=9 || (result->milestones&(1u<<n)))return;
    result->milestones|=1u<<n;
    if(bus->progress)bus->progress(n<9?270+n:2942+n,name);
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
 * client. Only released, unmapped packets qualify for reuse. */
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
/* Once held, only the controlled shutdown may dismantle the queue. */
static inline void check_new_dma(void) {
#ifdef SRVROS_PRO112_RX
    if(rx_session && result->held)
        rx_refuse(BAD_QUEUE,0x224);
#endif
}
void *osl_dma_alloc_consistent(void *os,unsigned n,uint16_t bits,unsigned *total,unsigned long *pa) {
    check_new_dma();
#ifdef SRVROS_PRO112_OWNER
    owner_stop(BAD_MAP,n);
#endif
    (void)os;
    if(servicing) { refuse(BAD_QUEUE,n);return NULL; }
    if(bits>20) { refuse(NO_SPACE,bits);return NULL; }
    unsigned slot=0;
    while(slot<MAX_RINGS && rings[slot].length)slot++;
    if(slot==MAX_RINGS) { refuse(NO_SPACE,n);return NULL; }
    void *p=allocate(n,bits<12?4096:1u<<bits);
    if(p) {
        *total=n;*pa=bus->physical+((uint8_t *)p-bus->pool);
        rings[slot]=(struct region){*pa,n};
        result->ring_count++;
    }
    return p;
}
void osl_dma_free_consistent(void *os,void *va,unsigned n,unsigned long pa) {
#ifdef SRVROS_PRO112_RX
    if(result->held) {
        check_session();
        if(!result->down_returned || result->active || !result->detach_started ||
           result->step!=13)rx_refuse(BAD_FREE,n);
    }
#endif
    if(servicing) { refuse(BAD_QUEUE,n);return; }
    for(unsigned i=0;i<MAX_RINGS;i++) {
        if(rings[i].pa==pa && rings[i].length==n &&
           pa==bus->physical+((uintptr_t)va-(uintptr_t)bus->pool)) {
            rings[i]=(struct region){0};
            result->ring_frees++;
            osl_mfree(os,va,n);
            return;
        }
    }
    refuse(BAD_FREE,n);
}
void *osl_cached(void *p) { return p; }
void *osl_uncached(void *p) { return p; }
unsigned osl_sysuptime(void) { budget();return bus->now()/1000; }
void osl_delay(unsigned us) {
    result->last_delay=us;
    budget();
    if(us>3000000 || bus->now()-began>3000000-us || !bus->delay(us)) {
        timeout(DELAY_FAILED,us);
    }
}
#ifdef SRVROS_PRO112_ATTACH_MODEL
#if !__STDC_HOSTED__
#error Pro11,2 STA model requires a hosted test
#endif
static bool model_register(uintptr_t p,unsigned n,bool write);
static bool model_authorized(const struct sta_bus *ops);
static bool model_revision(const struct sta_revision *r);
#endif
/* The receive owner pins the real PCI selectors to D11. Vendor config
 * calls and attach/query/detach probes have no pass-through authority.
 * Only a hosted fixture can answer these requests from a transcript. */
#ifdef SRVROS_PRO112_STA_REPLAY
#if !__STDC_HOSTED__ || !defined(SRVROS_PRO112_RX)
#error STA replay requires the hosted Pro receive fixture
#endif
static bool replay_access(bool pci,uintptr_t off,unsigned n,bool write,unsigned *value);
#ifdef PRO112_PRIVATE_START
static void replay_ready(void);
#endif
#endif
static inline bool rx_access(bool pci,uintptr_t off,unsigned n,bool write,unsigned *value) {
#ifdef SRVROS_PRO112_RX
#if !defined(SRVROS_PRO112_STA_REPLAY) || !defined(PRO112_PRIVATE_START)
    if(!pci && result->step!=2 && result->step!=3 && result->step!=13)return false;
#endif
    check_session();
#ifdef SRVROS_PRO112_STA_REPLAY
    if(rx_session && replay_access(pci,off,n,write,value)) {
        check_session();
        return true;
    }
#else
    (void)n;(void)write;(void)value;
#endif
    rx_refuse(pci?BAD_CFG:BAD_REG,(unsigned)off);
#else
    (void)pci;(void)off;(void)n;(void)write;(void)value;
    return false;
#endif
}

#if defined(SRVROS_PRO112_ATTACH_MODEL) || defined(SRVROS_PRO112_OWNER) || defined(SRVROS_PRO112_RX)
unsigned osl_pci_bus(void *os) { (void)os;return 2; }
#else
unsigned osl_pci_bus(void *os) { (void)os;return 3; }
#endif
unsigned osl_pci_slot(void *os) { (void)os;return 0; }
unsigned osl_pci_read_config(void *os,unsigned off,unsigned n) {
    (void)os;
    budget();
    unsigned reply=0;
    if(rx_access(true,off,n,false,&reply))return reply;
#ifdef SRVROS_PRO112_OWNER
    if(n!=4 || off>252 || (off&3))owner_stop(BAD_CFG,off);
    unsigned value=bus->read(off);
    if(value==UINT32_MAX)owner_stop(BAD_CFG,off);
    return value;
#else
    if(n!=4 || off>252 || (off&3)) { refuse(BAD_CFG,off);return UINT32_MAX; }
    return bus->read(off);
#endif
}
void osl_pci_write_config(void *os,unsigned off,unsigned n,unsigned value) {
    (void)os;
    budget();
    if(rx_access(true,off,n,true,&value)) {
        if(off==0x80)window=value;
        return;
    }
#ifdef SRVROS_PRO112_OWNER
    /* The owner models both selectors in RAM. A legacy wrapper request
     * must leave the primary register window selected. */
    if(n!=4 || off>252 || (off&3) || !bus->write(off,value))owner_stop(BAD_CFG,off);
    if(off==0x80)window=value;
#else
    if(servicing) { refuse(BAD_CFG,off);return; }
    if(n!=4 || off>252 || (off&3) || !bus->write(off,value))refuse(BAD_CFG,off);
    else if(off==0x80)window=value;
#endif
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
static bool reg_ok(uintptr_t p,unsigned n,bool write,unsigned value) {
    result->last_reg=(unsigned)(p-(uintptr_t)bus->regs);
#ifdef SRVROS_PRO112_OWNER
    if(write) {
        pro112_owner_write_attempt(p,window,n,value);
        owner_stop(BAD_REG,result->last_reg);
    }
    if(!pro112_owner_read(p,window,n))owner_stop(BAD_REG,result->last_reg);
#else
    (void)value;
#endif
    budget();
    if((p&(n-1)) || (!inside(p,(uintptr_t)bus->regs,32768,n) &&
                    !inside(p,(uintptr_t)bus->ram,2097152,n))) {
        refuse(BAD_REG,(unsigned)p);return false;
    }
#ifdef SRVROS_PRO112_ATTACH_MODEL
    if(!model_register(p,n,write)) { refuse(BAD_REG,result->last_reg);return false; }
#endif
    /* Track even partial writes to a secondary RX bank throughout attach
     * and radio startup. A bank touched by STA cannot count as a hole. */
    unsigned offset=result->last_reg;
#ifdef SRVROS_PRO112_RX
    if(write && result->held && window==0x18001000 && offset>=0x200 && offset<0x380) {
        /* Only suspend or disable the four TX engines and disable RX0.
         * Never accept another producer or a new ring during shutdown. */
        bool tx=offset<0x300 && !(offset&63) && (value==2 || !value);
        if(!stopping || result->step!=12 || !rx_session->retired || n!=4 ||
           (!tx && (offset!=0x220 || value)))rx_refuse(BAD_QUEUE,offset);
    }
#endif
    if(write && sta_rx_enabled(bus) && !result->attempted && window==0x18001000 &&
       offset>=0x260 && offset<0x380 &&
       (offset&63)>=32 && (offset&63)<56)
        result->aux_writes|=1u<<((offset-0x220)/64);
    if(result->step==9 && window==0x18001000 && result->last_reg<4096) {
        unsigned off=result->last_reg;
        milestone(1,"First core register access");
        if(write && (off==0x164 || off==0x166)) {
            result->object_writes++;
            milestone(2,"Writing core object memory");
            if(result->object_writes==4096)milestone(3,"4096 object writes reached");
        }
        if(off==0x3fc || off==0x3fe)milestone(4,"Accessing PHY registers");
        if(write && off>=0x200 && off<0x380)milestone(5,"Programming DMA registers");
    }
    return true;
}
static bool handle_queue_write(uintptr_t address,unsigned width,unsigned value);
#define ACCESS(suffix,type) \
type osl_read##suffix(volatile type *p) { \
    if(!reg_ok((uintptr_t)p,sizeof(type),false,0))return (type)-1; \
    result->reads++; \
    unsigned reply=0; \
    if(rx_access(false,(uintptr_t)p-(uintptr_t)bus->regs,sizeof(type),false,&reply))return (type)reply; \
    return *p; \
} \
void osl_write##suffix(type v,volatile type *p) { \
    if(!reg_ok((uintptr_t)p,sizeof(type),true,v))return; \
    unsigned value=v; \
    if(rx_access(false,(uintptr_t)p-(uintptr_t)bus->regs,sizeof(type),true,&value)) { \
        result->writes++;return; \
    } \
    if(!handle_queue_write((uintptr_t)p,sizeof(type),v)) { \
        result->writes++;*p=v; \
    } \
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
struct buffer {
    struct packet *pkt;
    struct region mapping;
    unsigned direction,tx_sequence;
    bool completed;
};
static struct buffer buffers[MAX_BUFFERS];
static struct buffer *held_buffer;
/* The local OSL public prefix can register a packet completion hook.
 * Keep its lifetime strictly inside the synchronous STA session. */
struct sta_os {
    bool tags,mmio;
    void (*tx_fn)(void *,void *,unsigned);
    void *tx_ctx,*reserved[3];
};
_Static_assert(offsetof(struct sta_os,tx_fn)==8 && offsetof(struct sta_os,tx_ctx)==16,
               "STA AMD64 OSL completion layout");
static struct sta_os *session_os;
static void link_rx(const uint8_t *data);
static bool link_queue(unsigned off,unsigned width,unsigned value);
static bool live_queue(volatile uint32_t *d);

static unsigned held_count(void) {
    return bus->hold?bus->hold->maps-bus->hold->unmaps:0;
}
static bool holding(void) {
    return bus->hold && bus->hold->active;
}

/* A returned packet cannot be republished during the same refill. Keep
 * these allocations charged until handed back to STA or finally drained. */
static struct { struct packet *pkt; unsigned round; } cache[64];
static unsigned cached;
/* The polling owner has at most one encrypted data template in flight.
 * The vendor may replace or decline it. Retain only this exact packet
 * after final TX status, unmap and callback return. */
enum { DATA_ALLOCATION=128+14+STA_DATA_BODY_MAX-8 };
static struct packet *data_buffer,*returned_data;
static struct packet *take_packet(unsigned n) {
    for(unsigned i=0;i<cached;i++) {
        struct packet *p=cache[i].pkt;
        if(cache[i].round==result->rounds || p->capacity!=n+256)continue;
        cache[i]=cache[--cached];
        cache[cached].pkt=NULL;
        result->recycled++;
        return osl_memset(p,0,sizeof(*p)+n+256);
    }
    return NULL;
}
static void drain_packets(void) {
    if(returned_data) {
        osl_mfree(NULL,returned_data,sizeof(struct packet)+DATA_ALLOCATION+256);
        returned_data=NULL;
    }
    while(cached) {
        struct packet *p=cache[--cached].pkt;
        cache[cached].pkt=NULL;
        osl_mfree(NULL,p,sizeof(*p)+p->capacity);
    }
}

/* Translate a 16-bit device position to a monotone completion count.
 * Less than one ring can be outstanding. A rewind cannot masquerade as
 * a wrap because the unique candidate must lie inside the posted span. */
static bool reader_count(unsigned status,unsigned *out) {
    struct sta_result *r=result;
    unsigned bytes=(status-r->initial_index)&0xffff;
    if((status>>28)>2 || (bytes&15))return false;
    unsigned pos=bytes/16;
    unsigned floor=r->consumed>r->completed?r->consumed:r->completed;
    if(r->ring_slots) {
        if(pos>=r->ring_slots)return false;
        pos+=floor/r->ring_slots*r->ring_slots;
        if(pos<floor)pos+=r->ring_slots;
    }
    if(pos<floor || pos>r->staged+r->refilled)return false;
    *out=pos;
    return true;
}

static struct buffer *owner(struct packet *p) {
    for(unsigned i=0;i<MAX_BUFFERS;i++)
        if(buffers[i].pkt==p)return &buffers[i];
    return NULL;
}

/* wlc_sendpkt may propose an immediate Block Ack request just before
 * the corresponding QoS EAPOL frame, within the same callback. Only a
 * checked, still parked request can reserve a second descriptor. */
static bool awaiting_proof_data(const struct sta_link *l) {
    return bus->proof && l && l->sending && firing && l->stage==8 && l->proof_step==3 &&
        !l->blocked_stage && l->ba_seq==l->queued && l->queued==l->published+1 &&
        l->ba_check==4 && !l->ba_sent && !l->m2 && bus->hold->phase==2;
}

/* Only the receive service for this ADDBA/M2 exchange may propose a
 * short control packet. Mapping it does not move the hardware producer. */
static bool bar_window(const struct sta_link *l) {
    return bus->proof && l && l->stage==8 && l->proof_step==5 &&
        !l->sending && !l->blocked_stage && l->associated && bus->hold->phase==2 &&
        l->ba_sent==1 && l->m2==1 && l->ba_tid==l->m2_tid && !l->bar_sent &&
        l->published==l->ba_seq+1 && l->finished==l->published;
}

static bool control_window(const struct sta_link *l) {
    return bus->proof && l && l->data_mode && l->stage==8 && l->proof_step==11 &&
        !l->sending && !l->blocked_stage && !l->peer_exit && !l->repeat_m3 &&
        l->associated && l->active && l->m4_released && bus->hold->phase==2 &&
        l->finished==l->published;
}

static bool rxba_window(const struct sta_link *l) {
    return control_window(l) && l->rxba_sent<sta_lifetime_limit(bus && bus->personal,STA_RX_BA_MAX) && l->rxba_released==l->rxba_sent;
}

/* A TX status callback can request resynchronization of the established
 * outgoing agreement. This is independent of the peer's RX agreement. */
static bool data_bar_window(const struct sta_link *l) {
    return control_window(l) && l->data_tx && l->m4_kind==0x88 &&
        l->ba_sent==1 && l->ba_tid==l->m2_tid && l->ba_reply==5 &&
        l->ba_accepted && l->ba_accepted<=l->ba_window && l->bar_sent==1 &&
        l->bar_released && l->sync_sent<sta_lifetime_limit(bus && bus->personal,STA_DATA_BAR_MAX) &&
        (l->sync_sent==l->sync_released ||
         /* STA may offer one successor from the preceding BAR's TX
          * completion. Only the callback can hold it. Outside service
          * the prior release must already have been accounted for. */
         (servicing && !firing && l->sync_sent==l->sync_released+1 &&
          ((l->sync_mapped==l->sync_sent && l->sync_seq==l->published) ||
           (l->sync_mapped==l->sync_sent+1 && l->sync_seq==l->published+1))));
}

/* No DMA address may point outside a live packet's own data area. The
 * direction and exact size must come back on unmap before packet release. */
unsigned osl_dma_map(void *os,void *va,unsigned n,int dir,void *pkt,void *map) {
    check_new_dma();
#ifdef SRVROS_PRO112_OWNER
    owner_stop(BAD_MAP,n);
#endif
    struct buffer *b=owner(pkt);
    bool tx=dir==1 && servicing && holding();
    if(dir==1 && bus->hold && !tx) { refuse(BAD_MAP,n);return 0; }
    bool follow=tx && bus->link && bus->link->stage && bus->link->published;
    if(tx && (bus->hold->phase>(follow?3u:2u) || result->refused || !bus->scan->live_peer ||
              !bus->scan->policy_verified || bus->scan->policy_restored ||
              (follow?(result->tx_maps>=sta_lifetime_limit(bus && bus->personal,STA_LINK_MAX) ||
                       (bus->link->queued!=bus->link->published &&
                        !(awaiting_proof_data(bus->link) && n==128+26+8+bus->proof->reply_size)) ||
                       result->tx_maps!=bus->link->queued || bus->scan->query):result->tx_maps!=0) ||
              !b || b->tx_sequence || !pkt || n<24 || n>2048 || b->pkt->length!=n ||
              b->pkt->start>b->pkt->capacity || va!=b->pkt->data+b->pkt->start ||
              !live_queue((void *)bus->regs))) {
        refuse(BAD_MAP,n);return 0;
    }
    if(servicing && !tx && (firing || dir!=2 || n!=2048 || result->rx_maps>=result->staged+result->consumed)) {
        refuse(BAD_MAP,n);return 0;
    }
    if(!controller || !pkt || !b || b->mapping.length || (dir!=1 && dir!=2) ||
       !inside((uintptr_t)va,(uintptr_t)b->pkt->data,b->pkt->capacity,n)) {
        refuse(BAD_MAP,n);return 0;
    }
    bool response=false,sync=false;
    if(follow && bus->link->associated && !bus->link->sending && bus->hold->phase!=3 &&
       !(n==STA_BAR_BYTES && !firing && bar_window(bus->link) && !bus->link->bar_seq)) {
        struct sta_link *l=bus->link;
        /* Classify only a fully bounded STA-owned buffer. Do not log
         * frame bytes, addresses or action tokens, even on refusal. */
        if(l->data_mode && n==STA_BAR_BYTES) {
            l->sync_kind=((const uint8_t *)va)[128];
            sync=!firing && data_bar_window(l) && l->sync_mapped==l->sync_sent;
        } else if(l->data_mode) {
            l->rxba_candidate=n;
            l->rxba_type=3;
            if(n==STA_RX_BA_BYTES) {
                const uint8_t *f=(const uint8_t *)va+128;
                if(f[0]==0xd0 && f[24]==3 && f[25]<=1)l->rxba_type=1+f[25];
            }
        }
        response=n==STA_RX_BA_BYTES && !firing && rxba_window(l) &&
            l->rxba_pending && l->rxba_mapped==l->rxba_sent;
        if(!response && !sync) { refuse(BAD_QUEUE,n);return 0; }
    }
    unsigned pa=bus->physical+((uint8_t *)va-bus->pool);
    if(tx) {
        if(!follow) {
            held_buffer=b;
            bus->hold->length=n;
        }
        b->tx_sequence=++bus->hold->maps;
        if(sync) {
            if(bus->link->sync_sent!=bus->link->sync_released)bus->link->sync_chained++;
            bus->link->sync_mapped++;
            bus->link->sync_seq=b->tx_sequence;
            bus->link->sync_check=0;
        }
        if(response) {
            bus->link->rxba_mapped++;
            bus->link->rxba_seq=b->tx_sequence;
            bus->link->rxba_check=0;
        }
    } else if(servicing)posted_rx[result->rx_maps%POSTED]=pa;
    b->mapping=(struct region){pa,n};b->direction=dir;b->completed=false;
    milestone(7,"Mapping the first packet");
    result->map_count++;result->active++;
    if(result->active==2)milestone(9,"Second packet mapped");
    if(result->active==16)milestone(10,"16 packets mapped");
    if(result->active==32)milestone(11,"32 packets mapped");
    if(result->active==64)milestone(12,"64 packets mapped");
    if(dir==2)result->rx_maps++;else result->tx_maps++;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    return pa;
}
void osl_dma_unmap(void *os,unsigned pa,unsigned n,int dir) {
#ifdef SRVROS_PRO112_RX
    if(result->held) {
        if(!stopping || result->step!=12)rx_refuse(BAD_QUEUE,0x224);
        if(result->unmaps>=POSTED || result->active!=POSTED-result->unmaps ||
           pa!=posted_rx[result->unmaps] || n!=2048 || dir!=2)rx_refuse(BAD_MAP,result->unmaps);
        if(!pro112_rx_stopped(rx_session))rx_refuse(BAD_QUEUE,0x220);
    }
#endif
    bool tx=dir==1 && bus->hold;
    if(tx && bus->link) {
        if(!held_count() || (!result->fenced && (!servicing || !holding() ||
           !live_queue((void *)bus->regs)))) { refuse(BAD_MAP,n);return; }
    } else if(tx) {
        if(!held_buffer || held_buffer->mapping.pa!=pa || held_buffer->mapping.length!=n ||
           held_count()!=1 || (!result->fenced && (!servicing || !bus->hold->held ||
           !live_queue((void *)bus->regs)))) { refuse(BAD_MAP,n);return; }
    } else if(servicing) {
        volatile uint32_t *d=(void *)bus->regs;
        unsigned done=0;
        if(firing || !reader_count(d[0x230/4],&done) || result->consumed>=sta_lifetime_limit(bus && bus->personal,MAX_CONSUMED) ||
           result->consumed>=done || dir!=2 || n!=2048 ||
           pa!=posted_rx[result->consumed%POSTED]) {
            refuse(BAD_QUEUE,pa);return;
        }
    }
    for(unsigned i=0;i<MAX_BUFFERS;i++) {
        struct buffer *b=&buffers[i];
        if(b->pkt && n && b->mapping.pa==pa && b->mapping.length==n && b->direction==(unsigned)dir) {
            if(tx && bus->link) {
                const struct sta_link *l=bus->link;
                bool cancelled=l->blocked_stage && bus->hold->phase==3 &&
                    b->tx_sequence==l->queued && l->queued==l->finished+1 && l->finished==l->published;
                if(!b->tx_sequence || (!result->fenced && b->tx_sequence>l->finished && !cancelled)) {
                    refuse(BAD_MAP,n);return;
                }
            }
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if(!tx && servicing && holding() && bus->link && bus->link->stage)
                link_rx(bus->pool+(pa-bus->physical));
            /* A scan can deliver one frame per channel. Copy each sample
             * on confirmed completion, before STA may reuse its storage. */
            if(servicing && !tx && bus->scan && result->consumed<SAMPLE_LIMIT)
                osl_memcpy(saved_rx[result->consumed],bus->pool+(pa-bus->physical),2048);
            b->mapping=(struct region){0};b->direction=0;
            b->completed=servicing && !tx;
            if(tx)bus->hold->unmaps++;
            else if(servicing)result->consumed++;
            result->active--;result->unmaps++;
            return;
        }
    }
    refuse(BAD_MAP,n);
}

struct packet *osl_pktget(void *os,unsigned n) {
    milestone(6,"Allocating a packet buffer");
    if(n>65536) { refuse(BAD_PACKET,n);return NULL; }
    struct buffer *b=owner(NULL);
    if(!b) { refuse(NO_SPACE,n);return NULL; }
    struct packet *p=servicing?take_packet(n):NULL;
    if(!p)p=osl_malloc(os,sizeof(*p)+n+256);
    b->pkt=p;b->completed=false;
    if(p) { p->length=n;p->start=128;p->capacity=n+256;packets++; }
    return p;
}
static struct packet *data_packet(unsigned n) {
    if(n>DATA_ALLOCATION || data_buffer || !servicing || !holding() || !bus->link)return NULL;
    if(returned_data) {
        struct buffer *b=owner(NULL);
        if(!b || owner(returned_data) || returned_data->capacity!=DATA_ALLOCATION+256)return NULL;
        data_buffer=returned_data;
        returned_data=NULL;
        osl_memset(data_buffer,0,sizeof *data_buffer+DATA_ALLOCATION+256);
        data_buffer->start=128;
        data_buffer->capacity=DATA_ALLOCATION+256;
        b->pkt=data_buffer;
        b->completed=false;
        packets++;
        bus->link->tx_recycled++;
    } else data_buffer=osl_pktget(session_os,DATA_ALLOCATION);
    if(data_buffer)data_buffer->length=n;
    return data_buffer;
}

void osl_pktfree(void *os,struct packet *p,bool send) {
    if(send && bus->link) {
        struct buffer *b=owner(p);
        if(!p || !b || !b->tx_sequence || b->mapping.length || p->next ||
           (!result->fenced && (!servicing || !holding()))) { refuse(UNEXPECTED_IO,3);return; }
        if(servicing && !result->refused && session_os->tx_fn) {
            bus->link->callbacks++;
            session_os->tx_fn(session_os->tx_ctx,p,0);
        }
    } else if(send && (!bus->hold || !p || !held_buffer || held_buffer->pkt!=p ||
                       !bus->hold->unmaps || p->next))refuse(UNEXPECTED_IO,3);
    while(p && packets) {
        struct buffer *b=owner(p);
        if(!b || b->mapping.length) { refuse(BAD_PACKET,1);return; }
        bool recycle=false;
        if(p==data_buffer) {
            recycle=send && servicing && !result->refused && !result->fenced &&
                bus->link && bus->link->data_mode && b->tx_sequence &&
                b->tx_sequence<=bus->link->finished && !p->next && !returned_data &&
                p->capacity==DATA_ALLOCATION+256;
            data_buffer=NULL;
        }
        if(b->tx_sequence && bus->link)bus->link->freed++;
        b->tx_sequence=0;
        if(b==held_buffer) {
            held_buffer=NULL;
            bus->hold->cleared=true;
        }
        b->pkt=NULL;
        struct packet *next=p->next;
        packets--;
        if(recycle)returned_data=p;
        else if(servicing && b->completed && cached<sizeof cache/sizeof cache[0]) {
            cache[cached].pkt=p;
            cache[cached++].round=result->rounds;
            if(cached>result->cached_peak)result->cached_peak=cached;
        } else osl_mfree(os,p,sizeof(*p)+p->capacity);
        b->completed=false;p=next;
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

/* Timers belong to the platform. The core releases some individually
 * and leaves others for its caller after wlc_detach (wl_linux.c). */
struct sta_timer {
    struct sta_timer *next;
    void (*fn)(void *);
    void *arg;
    uint64_t deadline,period;
    bool armed;
};
static struct sta_timer *timers;
static struct sta_timer **find_timer(struct sta_timer *t) {
    struct sta_timer **link=&timers;
    while(*link && *link!=t)link=&(*link)->next;
    return link;
}
void *wl_init_timer(void *wl,void (*fn)(void *),void *arg,const char *name) {
    if(result->timers>=256) { refuse(BAD_TIMER,1);return NULL; }
    struct sta_timer *t=osl_malloc(wl,sizeof(*t));
    if(t) { t->next=timers;timers=t;t->fn=fn;t->arg=arg;result->timers++; }
    return t;
}
void wl_add_timer(void *wl,struct sta_timer *t,unsigned ms,int periodic) {
    if(!*find_timer(t)) { refuse(BAD_TIMER,2);return; }
    uint64_t delta=(uint64_t)ms*1000;
    t->period=periodic?(delta?delta:1):0;
    t->deadline=bus->now()+delta;
    t->armed=true;
}
bool wl_del_timer(void *wl,struct sta_timer *t) {
    if(!*find_timer(t)) { refuse(BAD_TIMER,3);return false; }
    t->armed=false;return true;
}
void wl_free_timer(void *wl,struct sta_timer *t) {
    struct sta_timer **link=find_timer(t);
    if(!*link) { refuse(BAD_TIMER,4);return; }
    *link=t->next;
    t->armed=false;
    result->timers--;
    osl_mfree(wl,t,sizeof(*t));
}
unsigned wl_pcie_bar1(void *wl,uint8_t **addr) { *addr=(uint8_t *)bus->ram;return 2097152; }
int wl_osl_pcie_rc(void *wl,unsigned op,int param) { return 0; }
bool wl_alloc_dma_resources(void *wl,unsigned width) { return width>=32; }
char *wl_ifname(void *wl,void *iface) { return "wl0"; }
void wl_dump_ver(void *wl,void *buf) {}
/* Host event codes from the local STA bcmevent.h. A partial list
 * may be usable. Preserve real failures across subsequent events. */
enum { SCAN_EVENT=26, SCAN_PARTIAL=8 };
static bool scan_failed(const struct sta_scan *s) {
    return s->status && s->status!=SCAN_PARTIAL;
}
void wl_event(void *wl,char *name,void *event) {
    /* wlc_event starts with the host-order wl_event_msg header. */
    if(!event || !bus || !bus->scan || !servicing)return;
    uint32_t type,status;
    osl_memcpy(&type,(uint8_t *)event+4,4);
    osl_memcpy(&status,(uint8_t *)event+8,4);
    if(holding()) {
        struct sta_hold *h=bus->hold;
        h->events++;h->event=type;h->status=status;
        return;
    }
    if(type!=SCAN_EVENT)return;
    struct sta_scan *s=bus->scan;
    if(s->phase<3 || s->phase>5) { refuse(UNEXPECTED_IO,type);return; }
    s->events++;
    if(status==SCAN_PARTIAL) {
        s->partials++;
        s->home_reads=0;
    }
    if(!scan_failed(s))s->status=status;
}
void wl_event_sync(void *wl,char *name,void *event) {}
void wl_txflowcontrol(void *wl,void *iface,bool active,int pri) {}
void wl_set_monitor(void *wl,int enabled) { if(enabled)refuse(UNEXPECTED_IO,4); }
void wl_monitor(void *wl,void *rx,void *pkt) { refuse(UNEXPECTED_IO,5); }
/* The native RX tap and the STA Ethernet callback can report the same
 * message in one interrupt. Consume one copy only. A mismatch cannot
 * advance the handshake. Neither path authorizes keys or IP traffic. */
static void proof_m3(const uint8_t *key,unsigned bytes,bool raw) {
    struct sta_proof *p=bus->proof;
    struct sta_link *l=bus->link;
    if(!p || !l->associated || !l->m2 || bus->hold->phase!=2 ||
       bytes<99 || bytes>sizeof p->rx || key[1]!=3 || key[5]!=0x13 || key[6]!=0xca)return;
    if(l->m4)l->repeat_m3=true;
    if(l->m3 || l->proof_step!=5)return;
    if(raw)l->raw_m3++;else l->sta_m3++;
    if(p->size) {
        if(p->size!=bytes || osl_memcmp(p->rx,key,bytes))l->rx_conflict=true;
        return;
    }
    p->size=bytes;
    osl_memcpy(p->rx,key,bytes);
}

/* Only an Ethernet delivery from the selected peer can start M1. */
void wl_sendup(void *wl,void *iface,void *pkt,int count) {
    struct packet *p=pkt;
    struct buffer *b=owner(p);
    if(!holding() || !bus->link || !servicing || count!=1 || !p || !b ||
       b->mapping.length || b->tx_sequence || p->next || p->start>p->capacity ||
       p->length>p->capacity-p->start || p->length<14) { refuse(UNEXPECTED_IO,6);return; }
    const uint8_t *f=p->data+p->start;
    bus->link->delivered++;
    if(f[12]==0x88 && f[13]==0x8e && !osl_memcmp(f,bus->scan->station,6) &&
       !osl_memcmp(f+6,bus->join+36,6)) {
        bus->link->eapol++;
        if(bus->link->assoc_reply && !bus->link->assoc_status && bus->hold->phase==2 &&
           bus->valid_m1 && bus->valid_m1(f+14,p->length-14))bus->link->m1++;
        struct sta_proof *proof=bus->proof;
        if(proof && !proof->size && bus->hold->phase==2 && bus->link->assoc_reply &&
           !bus->link->assoc_status && p->length>=14+99 && p->length<=14+sizeof proof->rx &&
           !bus->link->proof_step && bus->valid_m1(f+14,p->length-14)) {
            proof->size=p->length-14;
            osl_memcpy(proof->rx,f+14,proof->size);
        }
        if(proof)proof_m3(f+14,p->length-14,false);
    }
    osl_pktfree(NULL,p,false);
}
int wl_up(void *wl) {
    if(!controller || starting || stopping || servicing) { refuse(UNEXPECTED_IO,7);return -1; }
    starting=true;
    int rc=-1;
    if(!bus->watch || !bus->watch_stop ||
       !bus->watch(wlc_up,controller,&rc,result))timeout(POLL_TIMEOUT,result->step);
    starting=false;
    return rc;
}
void wl_down(void *wl) {
    if(!controller || stopping || servicing) { refuse(UNEXPECTED_IO,8);return; }
    stopping=true;
    result->down_pending+=wlc_down(controller);
    stopping=false;
}
void wl_intrson(void *wl) {
    if(controller)wlc_intrson(controller);
    else refuse(UNEXPECTED_IO,11);
}
unsigned wl_intrsoff(void *wl) { return controller?wlc_intrsoff(controller):0; }
void wl_intrsrestore(void *wl,unsigned mask) {
    if(controller)wlc_intrsrestore(controller,mask);
    else if(mask)refuse(UNEXPECTED_IO,12);
}
unsigned wl_reset(void *wl) {
    if(!controller || servicing) { refuse(UNEXPECTED_IO,9);return 1; }
    unsigned mask=wl_intrsoff(wl);
#ifdef SRVROS_PRO112_RX
    /* wlc_down calls back into wl_reset. Keep the shutdown phase. */
    if(stopping) {
        check_session();
        if(result->step!=12 || !rx_session->retired)rx_refuse(BAD_QUEUE,0x220);
    } else
#endif
    step(8,"Resetting the wireless core");
    result->reset_calls++;
    wlc_reset(controller);
    wl_intrsrestore(wl,mask);
    return 0;
}
void wl_init(void *wl) {
    if(wl_reset(wl))return;
    window=bus->read(0x80);
    step(9,"Initializing the wireless core");
    result->init_calls++;
    wlc_init(controller);
#ifdef SRVROS_PRO112_RX
    result->init_returned=true;
    startup_checkpoint(PRO112_INIT_RETURN);
#endif
    milestone(8,"Wireless core initialization returned");
}
void osl_pcmcia_read_attr(void *os,unsigned off,char *buf,int n) { refuse(UNEXPECTED_IO,13); }
void osl_pcmcia_write_attr(void *os,unsigned off,char *buf,int n) { refuse(UNEXPECTED_IO,14); }
void *osl_os_open_image(char *name) { return NULL; }
int osl_os_get_image_block(char *buf,int len,void *image) { return -1; }
void osl_os_close_image(void *image) {}

bool sta_matches(uint16_t vendor,uint16_t device) {
    return vendor==0x14e4 && device==0x43a0 && wlc_chipmatch(vendor,device);
}
static bool matched_board(const struct sta_revision *r) {
#ifdef SRVROS_PRO112_RX
    return pro112_rx_revision(r);
#else
    return r->vendor==0x14e4 && r->device==0x43a0 && r->chip==0x4360 && r->bus==PCI &&
        r->chiprev==3 && r->core==42 && r->phy==11 && r->phyrev==1 && r->radio==0x42069000 &&
        r->board==0x117 && r->boardrev==0x2205;
#endif
}

/* The first producer wrap proposes a power-of-two ring size. Accept it
 * only if the full address, allocation bounds, end-of-table marker and
 * every live mapping agree. Thereafter the size is immutable. */
static bool valid_span(unsigned low,unsigned tail,unsigned skipped) {
    result->fill_check=1;
    unsigned count=result->active-held_count();
    if(!count || count>=MAX_BUFFERS || result->tx_maps!=(bus->hold?bus->hold->maps:0) ||
       count+skipped!=result->rx_maps || result->unmaps!=skipped+(bus->hold?bus->hold->unmaps:0) || (low&15))return false;
    result->fill_check=2;
    unsigned total=count+skipped,slots=result->ring_slots;
    if(!skipped) {
        unsigned length=count*16;
        if(tail!=length && tail!=low+length && tail!=((low+length)&0x1fff))return false;
    } else {
        if(count!=POSTED || total>sta_lifetime_limit(bus && bus->personal,MAX_CONSUMED)+POSTED || tail<low || (tail&15))return false;
        unsigned next=(tail-low)/16;
        if(!slots && next!=total) {
            if(next>=total)return false;
            slots=total-next;
            if(slots<=POSTED || slots>MAX_SLOTS || (slots&(slots-1)) ||
               slots<=POSTED+result->refilled || slots<=skipped)return false;
        }
        if(next!=(slots?total%slots:total))return false;
    }
    result->fill_check=3;
    unsigned length=(slots?slots:total)*16;
    unsigned i=0;
    while(i<MAX_RINGS && !inside(low,rings[i].pa,rings[i].length,length))i++;
    if(i==MAX_RINGS)return false;
    result->ring_bytes=rings[i].length-(low-rings[i].pa);
    const uint32_t *base=(const void *)(bus->pool+(low-bus->physical));
    bool found[MAX_BUFFERS]={0};
    for(unsigned at=0;at<count;at++) {
        unsigned seq=skipped+at,slot=slots?seq%slots:seq;
        const uint32_t *desc=base+4*slot;
        result->fill_check=4;
        result->fill_slot=slot;
        result->fill_flags=desc[1]&0xffff8000;
        result->fill_high=desc[3];
        unsigned bytes=desc[1]&0x7fff;
        result->fill_bytes=bytes;
        if((skipped || (bus->scan && result->published)) && (bytes!=2048 || desc[2]!=posted_rx[seq%POSTED]))return false;
        if(!!(desc[0]&(1u<<28))!=(slots && slot+1==slots) || (desc[1]&0x30000) || desc[3]!=0x80000000 || !bytes)return false;
        result->fill_check=5;
        unsigned j=0;
        for(;j<MAX_BUFFERS;j++) {
            const struct buffer *b=&buffers[j];
            if(b->direction==2 && b->pkt && b->mapping.pa==desc[2] &&
               b->mapping.length>=bytes && !found[j])break;
        }
        if(j==MAX_BUFFERS)return false;
        found[j]=true;
    }
    result->ring_slots=slots;
    result->fill_check=6;
    return true;
}

static bool valid_fill(unsigned low,unsigned tail) {
    return valid_span(low,tail,0);
}

/* TX slots do not establish the presence of corresponding RX engines.
 * Sample control, producer, both address words and both status words
 * with the D11 window selected and PCI mastering still off. */
static void sample_secondary(volatile uint32_t *d,bool first) {
    for(unsigned i=1;i<6;i++) {
        volatile uint32_t *rx=d+(0x220+64*i)/4;
        unsigned *bank=result->aux[i-1],bit=1u<<i;
        unsigned ones=0;
        for(unsigned j=0;j<6;j++) {
            unsigned word=rx[j];
            if(!first && word!=bank[j])result->aux_changed|=bit;
            if(word==UINT32_MAX)ones++;
            bank[j]=word;
        }
        if(first)continue;
        if(ones==6)result->aux_ones|=bit;
        if(ones || (bank[0]&1) || (bank[4]>>28) || (bank[5]>>28))
            result->other_rx|=bit;
    }
}

static bool idle_at(volatile uint32_t *q,unsigned advance);
static bool idle_queue(volatile uint32_t *q) { return idle_at(q,0); }
enum { TX_SUSPEND=2, TX_FLUSH=16 };

/* A passive channel change can mute transmission. Every enabled TX
 * engine must still own its original empty ring, with producer and
 * reader parked together. Only the independent probe owner can move
 * each expected idle position, by one checked descriptor at a time. */
static unsigned tx_slot(const struct sta_link *l,unsigned queue,unsigned advance) {
    unsigned count=l->done[queue]+advance,slots=l->tx_slots[queue];
    return slots?count%slots:count;
}
static bool scan_tx_idle(volatile uint32_t *d) {
    struct sta_scan *s=bus->scan;
    if(!s)return true;
    if(result->tx_maps!=(bus->hold?bus->hold->maps:0) || result->tx_idle!=15)return false;
    for(unsigned i=0;i<4;i++) {
        volatile uint32_t *q=d+0x200/4+16*i;
        unsigned expected=s->tx_control[i]|((s->tx_paused&(1u<<i))?TX_SUSPEND:0);
        unsigned done=bus->link && bus->link->finished?tx_slot(bus->link,i,0):(i==3);
        unsigned advance=bus->probe && bus->probe->consumed?16*done:0;
        if(q[0]!=expected || q[2]!=s->tx_base[i] || !idle_at(q,advance)) {
            result->tx_fault=i+1;result->tx_index=q[1];result->tx_status=q[4];
            return false;
        }
    }
    return true;
}

static bool live_queue(volatile uint32_t *d) {
    struct sta_result *r=result;
    return window==0x18001000 && bus->read(0x80)==window && (bus->read(4)&0x406)==0x406 &&
        d[0x220/4]==r->rx_ctl && d[0x228/4]==r->initial_base && d[0x22c/4]==r->rx_high &&
        d[0x224/4]==r->live_tail && !(d[0x234/4]>>28) && scan_tx_idle(d);
}

/* A watchdog may ask for a fill when all buffers are already posted.
 * Suppress even an exact repeat. Neither the hardware nor the deferred
 * service's proposed producer may be changed by a timer. */
static bool timer_repeat(unsigned value) {
    struct sta_result *r=result;
    volatile uint32_t *d=(void *)bus->regs;
    unsigned slot=r->staged+r->refilled,done;
    if(r->ring_slots)slot%=r->ring_slots;
    r->timer_requests++;
    r->timer_value=value;
    r->timer_refilled=r->refilled;
    r->timer_expected=r->initial_base+16*slot;
    r->timer_readback=UINT32_MAX;
    if(r->refused || (!bus->scan && r->rounds<2) || r->staged!=POSTED || r->active!=POSTED+held_count() ||
       r->refilled!=r->consumed || r->refill_target!=r->timer_expected || !live_queue(d))return false;
    r->timer_readback=d[0x224/4];
    if(r->timer_readback!=r->live_tail ||
       (r->live_tail!=r->timer_expected && r->live_tail!=(r->timer_expected&0xffff)) ||
       (value!=r->timer_expected && value!=r->live_tail) || !reader_count(d[0x230/4],&done))return false;
    r->timer_repeats++;
    return true;
}

/* Only the owner performs the read/modify/write. Match the full
 * requested control against the pinned word, never mask a different
 * request into a suspend. Reads by STA continue to hit the device. */
static bool scan_tx_request(unsigned off,unsigned width,unsigned value) {
    struct sta_scan *s=bus->scan;
    volatile uint32_t *d=(void *)bus->regs;
    if(!s || result->refused)return false;
    s->tx_offset=off;s->tx_width=width;s->tx_wanted=value;
    s->tx_before=s->tx_after=s->tx_state=UINT32_MAX;
    if(width!=4 || (off&63) || off>=0x300 || s->query || s->passive!=1 ||
       (s->phase!=3 && s->phase!=4 && !holding()) || !result->published || !live_queue(d))return false;
    unsigned i=(off-0x200)/64,bit=1u<<i;
    volatile uint32_t *q=d+off/4;
    unsigned before=s->tx_before=q[0];
    s->tx_after=before;s->tx_state=q[4];
    if(before!=(s->tx_control[i]|((s->tx_paused&bit)?TX_SUSPEND:0)))return false;
    if(value==before) { s->tx_repeats++;return true; }
    if((value^before)!=TX_SUSPEND)return false;
    q[0]=value;
    result->writes++;
    s->tx_after=q[0];
    s->tx_state=q[4];
    if(s->tx_after!=value)return false;
    s->tx_paused^=bit;
    s->tx_seen|=bit;
    if(value&TX_SUSPEND)s->tx_stops++;
    else s->tx_resumes++;
    return live_queue(d);
}

/* D11 adds a hardware header. Classify only an unambiguous open-system
 * authentication request or a directed probe for the pinned peer. The
 * offset is diagnostic, never authorization to send a frame. */
static unsigned held_kind(const uint8_t *p,unsigned n,unsigned *header) {
    unsigned kind=0;
    for(unsigned i=0;i<=256 && i+26<=n;i++) {
        const uint8_t *f=p+i;
        if((f[0]!=0xb0 && f[0]!=0x40) || (f[1]&~8u) ||
           osl_memcmp(f+10,bus->scan->station,6))continue;
        bool peer=!osl_memcmp(f+4,bus->join+36,6) && !osl_memcmp(f+16,bus->join+36,6);
        if(f[0]==0xb0) {
            if(!peer || i+30>n || f[24] || f[25] || f[26]!=1 || f[27] || f[28] || f[29])continue;
        } else {
            const uint8_t broadcast[6]={255,255,255,255,255,255};
            if(!peer && (osl_memcmp(f+4,broadcast,6) || osl_memcmp(f+16,broadcast,6)))continue;
            if(f[24] || f[25]!=bus->target_size || i+26+bus->target_size>n ||
               osl_memcmp(f+26,bus->target,bus->target_size))continue;
        }
        if(kind)return 0;
        kind=f[0];*header=i;
    }
    return kind;
}

static bool hold_producer(unsigned off,unsigned width,unsigned value) {
    struct sta_hold *h=bus->hold;
    struct sta_scan *s=bus->scan;
    volatile uint32_t *d=(void *)bus->regs;
    unsigned q=(off-0x204)/64;
    h->requests++;
    if(bus->link && bus->link->stage)return link_queue(off,width,value);
    if(result->refused || h->held || width!=4 || q>=4 || h->phase>2 ||
       !held_buffer || held_count()!=1 || !live_queue(d))return false;
    unsigned base=s->tx_base[q];
    h->queue=q;h->offset=value-base;
    if(value!=base+16 || s->tx_min_bytes<32 || s->tx_paused ||
       !inside(base,bus->physical,bus->capacity,32))return false;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    const volatile uint32_t *desc=(const void *)(bus->pool+(base-bus->physical));
    h->control=desc[0];h->flags=desc[1];
    if((h->control&0xd0000000)!=0xc0000000 || (h->flags&0x37fff)!=h->length ||
       desc[2]!=held_buffer->mapping.pa || desc[3]!=0x80000000 ||
       desc[4] || desc[5] || desc[6] || desc[7])return false;
    h->held=true;
    h->kind=held_kind(bus->pool+(held_buffer->mapping.pa-bus->physical),h->length,&h->header);
    h->verified=h->kind!=0;
    return live_queue(d);
}

/* The packet mapping is a CPU bookkeeping operation. A producer write
 * makes descriptors visible to the engine. Never issue that write
 * through STA. Only the independent receive owner can release a checked fill.
 * All reads (including STA reads of the producer) still hit hardware. */
static bool handle_queue_write(uintptr_t address,unsigned width,unsigned value) {
    uintptr_t off=address-(uintptr_t)bus->regs;
    if(servicing && off>=0x200 && off<0x380) {
        if(holding() && (off&63)==4) {
            if(!hold_producer((unsigned)off,width,value))refuse(BAD_QUEUE,(unsigned)off);
            return true;
        }
        if(off!=0x224 || width!=4) {
            if(!scan_tx_request((unsigned)off,width,value))refuse(BAD_QUEUE,(unsigned)off);
            return true;
        }
        if(firing) {
            if(!timer_repeat(value))refuse(BAD_QUEUE,0x224);
            return true;
        }
        result->refill_requests++;
        result->refill_target=value;
        return true;
    }
    if(!result->active || off<0x200 || off>=0x380 || (off&0x1c)!=4)return false;
    unsigned selected=bus->read(0x80);
    if(selected==window && selected!=0x18001000 && selected!=UINT32_MAX)return false;
    if(selected!=0x18001000 || selected!=window || off!=0x224 || width!=4 || !starting || result->step!=9 ||
       (bus->read(4)&0x406)!=0x402) {
        refuse(BAD_QUEUE,(unsigned)off);
        return true;
    }
    milestone(13,"Holding the receive queue update");
    volatile uint32_t *d=(void *)bus->regs;
    unsigned low=d[0x228/4],index=d[0x224/4];
    if(!result->held) {
        result->initial_base=low;
        result->initial_index=index;
        if(sta_rx_enabled(bus))sample_secondary(d,true);
    }
    result->held++;
    result->requested=value;
    bool empty=index==0 || index==low || index==(low&0x1fff) || index==(low&0xfff);
    /* The producer on this Air reads back 0x8000 for the observed
     * 0x...8000 base. Accept this encoding only with an idle reader
     * at the same position and a full-address first fill. */
    if(!empty && index==(low&0xffff) && value==low+16*result->active &&
       d[0x230/4]==(0x20000000u|index))empty=true;
    if(!empty || low!=result->initial_base || index!=result->initial_index ||
       d[0x22c/4]!=0x80000000 || !valid_fill(low,value)) {
        refuse(BAD_QUEUE,value);
        milestone(14,"Receive queue rejected before publication");
        return true;
    }
    result->verified=result->active;
#ifdef SRVROS_PRO112_RX
    startup_checkpoint(PRO112_HELD);
#endif
    milestone(15,"Receive buffers verified without publishing");
    return true;
}

/* Recheck the live ring after startup. Never substitute the held value
 * for the device register or count staged buffers as transferred. */
static void inspect_rings(void) {
    if(bus->read(0x80)!=0x18001000 || (bus->read(4)&0x406)!=0x402)return;
    volatile uint32_t *d=(void *)bus->regs;
    for(unsigned i=0;i<6;i++) {
        unsigned control=d[(0x200+64*i)/4];
        if(control!=UINT32_MAX && (control&1))result->tx_enabled|=1u<<i;
    }
    result->io_checked=true;
    result->rx_ctl=d[0x220/4];result->rx_index=d[0x224/4];
    unsigned low=d[0x228/4];
    result->rx_high=d[0x22c/4];result->rx_status=d[0x230/4];
    if(!result->held || result->verified!=result->active || !result->verified ||
       result->rx_ctl==UINT32_MAX || !(result->rx_ctl&1) || result->rx_high!=0x80000000 ||
       result->rx_status==UINT32_MAX || result->rx_index!=result->initial_index ||
       low!=result->initial_base || !valid_fill(low,result->requested))return;
    result->staged=result->active;
    result->ring_valid=true;
}

/* The rev 42 hardware reports the low 16 bits of the current descriptor.
 * Require agreement between the full software address, the empty hardware
 * producer and the idle reader. No masked comparison of packet addresses. */
static bool idle_at(volatile uint32_t *q,unsigned advance) {
    unsigned base=q[2],ptr=q[1],status=q[4];
    if(!base || (base&15) || q[3]!=0x80000000 || ptr!=((base+advance)&0xffff) ||
       status!=(0x20000000u|ptr) || (q[5]&0xf0000000))return false;
    for(unsigned j=0;j<MAX_RINGS;j++)
        if(inside(base,rings[j].pa,rings[j].length,16))return true;
    return false;
}

/* Broadcom can discard a coherent allocation and retry during attach.
 * Count live registrations at the DMA boundary, independently of how
 * many allocation calls were needed. The arena never reuses a span. */
static bool ring_inventory(void) {
    struct sta_result *r=result;
    r->ring_prior=r->ring_frees;
    r->ring_live=0;
    for(unsigned i=0;i<MAX_RINGS;i++) {
        const struct region *a=&rings[i];
        if(!a->length)continue;
        if(a->pa<=bus->physical || (a->pa&4095) ||
           !inside(a->pa,bus->physical,used,a->length))return false;
        const uint32_t *p=(const void *)(bus->pool+(a->pa-bus->physical));
        if(p[-1]!=a->length)return false;
        r->ring_live++;
    }
    return r->ring_live>=5 && r->ring_count==r->ring_live+r->ring_prior;
}

/* Reserve the allocation covering all staged RX descriptors. Each TX
 * head must occupy a different live allocation, even when two hardware
 * addresses point at disjoint offsets in the same allocation. */
static unsigned owned_tx_heads(const unsigned bases[4],unsigned *minimum) {
    unsigned empty=0,allocations=0;
    for(unsigned j=0;j<MAX_RINGS;j++)
        if(inside(result->initial_base,rings[j].pa,rings[j].length,POSTED*16))allocations|=1u<<j;
    if(!allocations)return 0;
    for(unsigned i=0;i<4;i++) {
        unsigned base=bases[i],j=0;
        while(j<MAX_RINGS && !inside(base,rings[j].pa,rings[j].length,32))j++;
        if(j==MAX_RINGS || (allocations&(1u<<j)))continue;
        allocations|=1u<<j;
        unsigned room=rings[j].length-(base-rings[j].pa);
        if(!*minimum || room<*minimum)*minimum=room;
        const volatile uint32_t *p=(const void *)(bus->pool+(base-bus->physical));
        unsigned bits=0;
        for(unsigned k=0;k<8;k++)bits|=p[k];
        if(!bits)empty|=1u<<i;
    }
    return empty;
}

#ifdef SRVROS_PRO112_RX
/* Freeze the five queue identities and all 256 buffer addresses at the
 * held update. A different but internally valid set cannot replace it. */
static void recheck_held(bool capture) {
    struct pro112_rx *p=rx_session;
    struct sta_result *r=result;
    check_session();
    if(!p || p->attempted || p->master || r->timed_out ||
       r->refused || r->held!=1 || r->verified!=POSTED || r->active!=POSTED ||
       r->rx_maps!=POSTED || r->tx_maps || r->unmaps || r->published ||
       r->requested!=r->initial_base+4096 || r->initial_index!=(r->initial_base&0xffff) ||
       window!=0x18001000 || !ring_inventory() || !valid_fill(r->initial_base,r->requested))
        rx_refuse(BAD_QUEUE,0x224);
    if(capture) {
        p->base=r->initial_base;
        for(unsigned i=0;i<4;i++)p->tx_base[i]=p->regs[0x208/4+i*16];
    }
    unsigned room=0;
    if(r->initial_base!=p->base || owned_tx_heads(p->tx_base,&room)!=15)
        rx_refuse(BAD_QUEUE,0x208);
    const uint32_t *desc=(const void *)(p->pool+(p->base-p->pool_base));
    for(unsigned i=0;i<POSTED;i++,desc+=4) {
        if(desc[0] || desc[1]!=2048 || desc[3]!=0x80000000 ||
           (!capture && posted_rx[i]!=desc[2]))rx_refuse(BAD_QUEUE,0x228);
        posted_rx[i]=desc[2];
    }
    if(!pro112_rx_staged(p))rx_refuse(BAD_QUEUE,0x1e0);
}
static void startup_checkpoint(enum pro112_startup_point point) {
    struct pro112_rx *p=rx_session;
    unsigned expected=point<=PRO112_UP_RETURN?9:point<=PRO112_CHANNEL?10:21;
    if(!p || p->startup+1!=point || result->step!=expected)rx_refuse(BAD_QUEUE,0x224);
    recheck_held(point==PRO112_HELD);
    p->startup=point;
}
#endif

static unsigned empty_tx_heads(struct sta_scan *s) {
    return owned_tx_heads(s->tx_base,&s->tx_min_bytes);
}

static bool queues_ready(volatile uint32_t *d) {
    unsigned bases[4]={0},minimum=0;
    struct sta_result *r=result;
    r->rx_gate=1;
    if(!r->powered || r->refused || !r->ring_valid || r->held!=1 || r->staged!=256 ||
       r->requested!=r->initial_base+4096 || r->rx_ctl!=0x036c0851 ||
       r->tx_enabled!=15 || r->tx_maps || !idle_queue(d+0x220/4) || !ring_inventory())return false;
    r->rx_gate=2;
    sample_secondary(d,false);
    for(unsigned i=0;i<6;i++) {
        volatile uint32_t *tx=d+(0x200+64*i)/4;
        if(tx[0]&1) {
            if(i>=4 || !idle_queue(tx) || (tx[0]&(0x30004|TX_SUSPEND|TX_FLUSH)) || tx[2]==r->initial_base) {
                r->tx_fault=i+1;r->tx_index=tx[1];r->tx_status=tx[4];
                return false;
            }
            bases[i]=tx[2];
            if(bus->scan) {
                bus->scan->tx_base[i]=bases[i];
                bus->scan->tx_control[i]=tx[0];
            }
            r->tx_idle|=1u<<i;
        }
    }
    if(r->tx_idle!=15 || r->aux_changed || bus->read(0x80)!=0x18001000 ||
       (bus->read(4)&0x406)!=0x402 || !idle_queue(d+0x220/4) || !scan_tx_idle(d))return false;
    /* On the matched Air only, distinguish a uniform unmapped suffix
     * from enable bits. Require all 24 words twice, no STA writes there,
     * a responsive RX1 and live adjacent TX queues. Never ignore a
     * single failed read, a shorter suffix or an enabled real channel. */
    if(r->aux_ones==0x3c && !(r->aux_writes&0x3c) && r->other_rx==0x3c) {
        r->aux_holes=0x3c;
        r->other_rx&=~r->aux_holes;
    }
    if(r->other_rx)return false;
    r->rx_gate=3;
    r->ring_heads=owned_tx_heads(bases,&minimum);
    if(bus->scan) {
        bus->scan->tx_min_bytes=minimum;
        bus->scan->tx_empty_before=r->ring_heads;
    }
    if(r->ring_heads!=15)return false;
    return d[0x220/4]==r->rx_ctl && d[0x228/4]==r->initial_base &&
        d[0x224/4]==r->initial_index && valid_fill(r->initial_base,r->requested);
}

/* D11 maccontrol, as in brcmsmac/d11.h. Where possible leave the
 * original register untouched. No general promiscuous or monitor mode. */
enum { MAC_CTL=0x120/4, MAC_IRQ=0x128/4, TSF_LOW=0x180/4, RX_IRQ=0x20/4,
       BEACON_FILTER=1u<<20, MAC_WAKE=1u<<26, MAC_GMODE=1u<<31 };

#ifdef SRVROS_PRO112_RX
static void check_radio_gate(void) {
    recheck_held(false);
    if(rx_session->startup!=PRO112_CHANNEL || !pro112_rx_radio_valid(rx_session) ||
       rx_session->regs[MAC_CTL]!=rx_session->mac)rx_refuse(BAD_QUEUE,0x120);
}
#endif

/* Between guarded calls require the exact last confirmed control word.
 * Only STA changes the wake override and the band during a scan. */
static unsigned listening_control(void) {
    return result->mac_listen^(bus->scan?bus->scan->delta:0);
}

static bool restore_filter(volatile uint32_t *d) {
    struct sta_result *r=result;
    if(bus->read(0x80)!=0x18001000 || (bus->read(4)&0x406)!=0x402)return false;
    unsigned live=d[MAC_CTL];
    /* On an aborted excursion leave the last verified STA state alone.
     * Restore only our filter and allow fenced teardown. The trial still
     * fails unless STA itself returned to its original control word. */
    unsigned delta=bus->scan?bus->scan->delta:0;
    unsigned target=r->mac_before^delta;
    if((delta && !r->refused) || (live!=target && live!=(target|BEACON_FILTER)))return false;
    if(live!=target)d[MAC_CTL]=target;
    r->mac_after=d[MAC_CTL];
    r->filter_restored=r->mac_after==r->mac_before;
    return r->mac_after==target;
}

static bool valid_fcs(const uint8_t *frame,unsigned n) {
    uint32_t crc=UINT32_MAX;
    for(unsigned i=0;i<n;i++) {
        crc^=frame[i];
        for(unsigned bit=0;bit<8;bit++)crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    return crc==0xdebb20e3u;
}

#ifdef SRVROS_PRO112_RX
/* The one synchronous STA owner groups the stopped batch privately.
 * Never call out to a service or hand out frame pointers during teardown. */
static struct {
    uint8_t bssid[SAMPLE_LIMIT][6];
    struct pro112_networks networks;
} survey;
_Static_assert(sizeof survey.networks.rows/sizeof survey.networks.rows[0]==SAMPLE_LIMIT,"survey capacity");

static void observe_pro_beacon(const uint8_t *frame,unsigned size) {
    struct mt76_rx_beacon b;
    if(!rx_session->retired || !result->filter_restored || !pro112_rx_radio_valid(rx_session) ||
       wifi_rx_beacon_frame(frame,size,rx_session->channel,&b)!=MT76_RX_OK)return;
    for(unsigned j=0;j<6;j++)if(b.transmitter[j]!=b.bssid[j])return;
    unsigned i=0;
    for(;i<survey.networks.count;i++) {
        unsigned j=0;
        while(j<6 && survey.bssid[i][j]==b.bssid[j])j++;
        if(j==6)break;
    }
    if(i==SAMPLE_LIMIT)return;
    struct wifi_observation *row=&survey.networks.rows[i];
    unsigned n=b.hidden?0:b.ssid_size;
    if(i==survey.networks.count) {
        survey.networks.count++;
        for(unsigned j=0;j<6;j++)survey.bssid[i][j]=b.bssid[j];
        *row=(struct wifi_observation){.size=n,.hidden=b.hidden,.channel=b.channel,
            .privacy=b.privacy,.rsn=b.rsn_present,.wpa=b.wpa_present};
        for(unsigned j=0;j<n;j++)row->ssid[j]=b.ssid[j];
    } else {
        if(row->size!=n || row->channel!=b.channel || row->privacy!=b.privacy ||
           row->rsn!=b.rsn_present || row->wpa!=b.wpa_present)row->conflict=true;
        for(unsigned j=0;j<n;j++)if(row->ssid[j]!=b.ssid[j])row->conflict=true;
    }
    row->observations++;
}
#endif

/* Match a broadcast infrastructure beacon with a complete set of bounded
 * information elements. Check the trailing FCS independently. Never log
 * addresses, names or any part of a frame. */
static void check_beacon(const uint8_t *frame,unsigned n) {
    if(n<42 || frame[0]!=0x80 || (frame[1]&3) || !(frame[34]&1) ||
       !(frame[32]|frame[33]) || frame[36]!=0 || frame[37]>32)return;
    for(unsigned i=4;i<10;i++)if(frame[i]!=0xff)return;
    for(unsigned pos=36;pos<n-4;) {
        if(n-4-pos<2 || frame[pos+1]>n-4-pos-2)return;
        pos+=2+frame[pos+1];
    }
    result->beacons++;
    if(valid_fcs(frame,n)) {
        result->beacon_fcs++;
#ifdef SRVROS_PRO112_RX
        observe_pro_beacon(frame,n-4);
#else
        if(bus->beacon)bus->beacon(frame,n-4,result->channel);
#endif
    }
}

/* Dispatch only on the polling owner. A callback can cancel, rearm or
 * free its timer, so advance the deadline first and never use t after it. */
int bcm4360_timer_service(void *context) {
    struct sta_timer_call *call=context;
    if(!servicing || !firing || !call || !call->fn)return -1;
    call->fn(call->arg);
    return 0;
}

/* Validate the callback against the preceding readback. A passive scan
 * can change WAKE and GMODE only on entry or in a guarded service round.
 * Reapply bit 20 to the observed value, never to a cached band setting. */
static bool keep_listening(volatile uint32_t *d,unsigned raw,unsigned *refreshes,bool excursion) {
    struct sta_scan *s=bus->scan;
    unsigned next=raw|BEACON_FILTER,change=next^listening_control();
    if(change && (!s || !excursion || s->passive!=1 || (s->phase!=3 && s->phase!=4 && !holding()) ||
                  (change&~(MAC_WAKE|MAC_GMODE))))return false;
    if(next!=raw) {
        if((result->mac_before&BEACON_FILTER) || !live_queue(d) || d[MAC_CTL]!=raw)return false;
        d[MAC_CTL]=next;
        if(d[MAC_CTL]!=next)return false;
        (*refreshes)++;
    }
    if(change) {
        s->delta=next^result->mac_listen;
        s->changed|=change;
        s->transitions++;
    }
    return true;
}

static bool finish_timer(volatile uint32_t *d,int rc) {
    struct sta_result *r=result;
    unsigned done;
    if(!live_queue(d)) { refuse(BAD_QUEUE,0x224);return false; }
    r->timer_mac=r->timer_return=d[MAC_CTL];
    if(rc || r->refused || !reader_count(d[0x230/4],&done) ||
       !valid_span(r->initial_base,r->refill_target,r->refilled)) {
        refuse(BAD_TIMER,6);return false;
    }
    if(!keep_listening(d,r->timer_return,&r->filter_refreshes,true)) {
        refuse(BAD_QUEUE,0x120);return false;
    }
    r->timer_mac=listening_control();
    return true;
}

static bool service_timers(volatile uint32_t *d) {
    for(unsigned i=0;i<8;i++) {
        uint64_t now=bus->now();
        struct sta_timer *t=timers;
        while(t && (!t->armed || t->deadline>now))t=t->next;
        if(!t)return true;
        if(!t->fn || result->timer_calls>=sta_lifetime_limit(bus->personal,4096)) {
            refuse(BAD_TIMER,5);return false;
        }
        if(!live_queue(d) || d[MAC_CTL]!=listening_control()) {
            refuse(BAD_TIMER,7);return false;
        }
        struct sta_timer_call call={t->fn,t->arg};
        t->armed=t->period!=0;
        t->deadline=now+t->period;
        result->timer_calls++;
        int rc=-1;
        began=now;
        servicing=firing=true;
        if(!bus->watch(bcm4360_timer_service,&call,&rc,result))timeout(POLL_TIMEOUT,24);
        servicing=firing=false;
        if(!finish_timer(d,rc))return false;
        if(holding() && bus->hold->held)return true;
    }
    return true;
}

/* The wrapper runs under the same timer guard as wlc_up. Device INTx
 * stays masked. Only the CPU owner invokes these callbacks. */
int bcm4360_rx_service(void *core) {
    struct sta_result *r=result;
    if(!servicing || !controller || core!=controller)return -1;
    r->irq_polled=true;
    r->irq_deferred=false;
    r->irq_claimed=wlc_isr(core,&r->irq_deferred);
    if(!r->irq_claimed || !r->irq_deferred || r->refused)return 0;
    for(unsigned i=0;i<4;i++) {
        if(i && !wlc_intrsupd(core))return -1;
        struct sta_dpc_info info={0};
        r->dpc_calls++;
        r->service_more=wlc_dpc(core,true,&info);
        r->processed+=info.processed;
        if(r->refused)return -1;
        if(!r->service_more) {
            wlc_intrson(core);
            return 1;
        }
    }
    return -1;
}

/* Only the owner can publish a verified replacement span. */
static bool replenish(volatile uint32_t *d) {
    struct sta_result *r=result;
    unsigned previous=r->refill_requests,prior_target=r->refill_target;
    struct sta_link *l=holding()?bus->link:NULL;
    unsigned before=r->processed,dpcs=r->dpc_calls;
    if(r->completed>sta_lifetime_limit(bus && bus->personal,MAX_CONSUMED) || !live_queue(d) || d[MAC_CTL]!=listening_control())return false;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    for(unsigned i=r->consumed;i<r->completed;i++) {
        const volatile uint16_t *length=(const void *)(bus->pool+(posted_rx[i%POSTED]-bus->physical));
        unsigned n=*length;
        if(!n || n>2048-((r->rx_ctl&0xfe)>>1))return false;
    }
    r->service_gate=1;
    r->irq_mask=d[0x12c/4];
    int rc=-1;
    began=bus->now();
    servicing=true;
    if(!bus->watch(bcm4360_rx_service,controller,&rc,r))timeout(POLL_TIMEOUT,23);
    servicing=false;
    if(l)l->rxba_pending=false;
    if(rc!=1 || r->refused || r->service_more)return false;
    r->service_gate=2;
    if(l && l->stage) {
        l->services++;
        l->processed+=r->processed-before;
        if(r->consumed==r->refilled && r->completed==r->consumed) {
            /* STA can request an unchanged full RX producer when TX
             * status races an RX interrupt. No buffer was consumed.
             * Never publish here, even if the request is identical. */
            unsigned repeats=r->refill_requests-previous,done;
            if(repeats) {
                r->idle_requests+=repeats;
                r->idle_value=r->refill_target;
                r->idle_readback=d[0x224/4];
                r->idle_refilled=r->refilled;
                if(repeats!=1 || r->idle_value!=prior_target ||
                   (r->idle_readback!=prior_target && r->idle_readback!=(prior_target&0xffff)) ||
                   !reader_count(d[0x230/4],&done))return false;
            }
            if(!live_queue(d) || !valid_span(r->initial_base,prior_target,r->refilled) ||
               !keep_listening(d,d[MAC_CTL],&bus->scan->refreshes,true))return false;
            r->idle_suppressed+=repeats;
            r->dpc_calls=dpcs;
            r->processed=before;
            l->tx_only++;
            r->service_gate=6;
            return true;
        }
        if(r->processed-before<r->consumed-r->refilled)return false;
        r->processed=before+(r->consumed-r->refilled);
    }
    if(r->consumed<r->completed || r->consumed<=r->refilled || r->consumed>sta_lifetime_limit(bus && bus->personal,MAX_CONSUMED) || r->active!=r->staged+held_count() ||
       r->refill_requests==previous)return false;
    r->service_gate=3;
    if(!valid_span(r->initial_base,r->refill_target,r->consumed))return false;
    r->service_gate=4;
    if(!live_queue(d))return false;
    unsigned status=d[0x230/4];
    if(!reader_count(status,&r->completed))return false;
    r->rx_after=status;
    unsigned mac=d[MAC_CTL];
    if(mac!=listening_control() &&
       (!bus->scan || !keep_listening(d,mac,&bus->scan->refreshes,true)))return false;
    r->service_gate=5;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    d[0x224/4]=r->refill_target;
    r->live_tail=d[0x224/4];
    if(r->live_tail!=r->refill_target && r->live_tail!=(r->refill_target&0xffff))return false;
    r->refilled=r->consumed;
    r->rounds++;
    r->service_gate=6;
    return true;
}

/* No vendor callback here. Also used when the watchdog abandons live
 * processing, before any PCI window restoration or pool retirement. */
static bool close_receive(void) {
#ifdef SRVROS_PRO112_RX
    if(!pro112_rx_check(bus))return false;
#endif
    struct sta_result *r=result;
    volatile uint32_t *d=(void *)bus->regs;
    if(r->mastered && bus->read(0x80)==0x18001000 && (bus->read(4)&0x406)==0x406) {
        d[0x220/4]=0;
        for(unsigned i=0;i<1000;i++) {
            r->stopped_reader=d[0x230/4];
            if(!(d[0x220/4]&1) && !(r->stopped_reader&0xf0000000)) {
                r->stopped=true;break;
            }
            bool waited=bus->delay(10);
#ifdef SRVROS_PRO112_RX
            /* A timeout can also carry a supervisor stop. Do not read
             * the reader or its error register again after a lost lease. */
            if(!pro112_rx_check(bus))return false;
#endif
            if(!waited)break;
        }
        r->rx_error|=d[0x234/4]&0xf0000000;
    }
    r->fenced=bus->batch ? bus->batch->finish(bus->batch->ctx,r,saved_rx) : bus->master(false);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#ifdef SRVROS_PRO112_RX
    if(r->fenced)check_session();
#endif
    return r->fenced && (!r->mastered || r->stopped) && restore_filter(d);
}

/* Preserve a CPU-only sample before STA consumes the completed packets.
 * Parse it only after shutdown. It is scrubbed on all session exits. */
static void clear_sample(void) {
    volatile uint8_t *p=(volatile uint8_t *)saved_rx;
    for(unsigned i=0;i<sizeof saved_rx;i++)p[i]=0;
}

/* Only the Home controller may suspend between complete operations.
 * While DMA is live every published TX must already be released. Check
 * both the hardware and software view again before resuming. */
static bool connect_ready(volatile uint32_t *d) {
    if(starting || stopping || servicing || firing || result->refused)return false;
    if(!d)return !result->mastered && (bus->read(4)&0x406)==0x402;
    const struct sta_link *l=bus->link;
    return result->mastered && result->published && !result->fenced &&
        l && bus->hold && !l->sending && !l->blocked_stage &&
        l->queued==l->published && l->finished==l->published && l->freed==l->published &&
        bus->hold->maps==l->published && bus->hold->unmaps==l->published &&
        live_queue(d);
}

static bool connect_turn(volatile uint32_t *d) {
    if(!bus->connect_turn)return true;
    if(connect_ready(d) && bus->connect_turn() && connect_ready(d))return true;
    refuse(BAD_QUEUE,0x511);
    return false;
}

#include "bcm4360_scan.inc"

static void post_receive(volatile uint32_t *d) {
    struct sta_result *r=result;
    r->attempted=true;
    r->mastered=bus->batch ? bus->batch->post(bus->batch->ctx,bus,r,posted_rx) : bus->master(true);
    if(r->mastered) {
        if(!bus->batch) {
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            d[0x224/4]=r->requested;
        }
        r->rx_tail=d[0x224/4];
        r->published=r->rx_tail==(r->requested&0xffff) || r->rx_tail==r->requested;
        r->live_tail=r->rx_tail;
    }
}

static void receive_batch(void *iface) {
    struct sta_result *r=result;
    volatile uint32_t *d=(void *)bus->regs;
    step(20,"Checking idle transmit and receive queues");
    if(bus->discovery_only && (!bus->scan || bus->focused || bus->target_size || bus->target_channel ||
       bus->hold || bus->probe || bus->link || bus->proof || bus->beacon || bus->personal ||
       bus->scan_turn || bus->connect_turn || bus->prepare_peer || !bus->before_listen))return;
    if(bus->single_batch && (bus->scan || bus->hold || bus->probe || bus->link || bus->proof ||
       bus->beacon || bus->scan_turn || bus->connect_turn || bus->prepare_peer || !bus->before_listen))return;
#ifdef SRVROS_PRO112_RX
    check_radio_gate();
    if(!queues_ready(d))rx_refuse(BAD_QUEUE,0x220);
#else
    if(!queues_ready(d))return;
#endif
    if(bus->scan && (!r->channel || r->channel>=197 || !bus->scan->allowed[r->channel]))return;
    const uint32_t *desc=(const void *)(bus->pool+(r->initial_base-bus->physical));
    const uint8_t *samples[SAMPLE_LIMIT];
    unsigned offset=(r->rx_ctl&0xfe)>>1;
    for(unsigned i=0;i<POSTED;i++,desc+=4) {
        if((desc[2]&1) || (desc[1]&0x7fff)!=2048)return;
#ifdef SRVROS_PRO112_RX
        if(posted_rx[i]!=desc[2])rx_refuse(BAD_QUEUE,0x228);
#else
        posted_rx[i]=desc[2];
#endif
        if(i>=SAMPLE_LIMIT)continue;
        samples[i]=bus->pool+(desc[2]-bus->physical);
        if(*(const volatile uint16_t *)samples[i])return;
    }
    if(r->refused || r->timed_out)return;
    /* Refuse before touching the MAC filter, while normal teardown is
     * still possible. The owner checks status again at the DMA grant. */
#ifdef SRVROS_PRO112_RX
    check_radio_gate();
    if(!pro112_rx_check(bus) || !bus->before_listen() || !pro112_rx_check(bus)) {
        refuse(BAD_QUEUE,0x220);
        __builtin_longjmp(escape,1);
    }
#else
    if(bus->before_listen && !bus->before_listen())return;
    r->rx_gate=4;
#endif
    step(21,bus->scan?"Starting passive network discovery":"Listening for beacons and servicing the live queue");
#ifdef SRVROS_PRO112_RX
    check_radio_gate();
#endif
    r->mac_before=d[MAC_CTL];
#ifdef SRVROS_PRO112_RX
    if(r->mac_before!=rx_session->mac)rx_refuse(BAD_QUEUE,0x120);
#endif
    /* Running MAC and microcode. Reject AP mode and broad capture. */
    if((r->mac_before&3)!=3 || (r->mac_before&((1u<<18)|(1u<<24))))return;
    unsigned listen=r->mac_before|BEACON_FILTER;
    if(listen!=r->mac_before)d[MAC_CTL]=listen;
    r->mac_listen=d[MAC_CTL];
    if(r->mac_listen!=listen) {
        if(!restore_filter(d)) {
            refuse(BAD_QUEUE,0x120);
            __builtin_longjmp(escape,1);
        }
        return;
    }
    unsigned tsf=d[TSF_LOW];
    uint64_t live_start=bus->now();
#ifdef SRVROS_PRO112_RX
    check_session();
    if(!pro112_rx_radio_valid(rx_session) || r->mac_before!=rx_session->mac ||
       r->mac_listen!=listen || d[MAC_CTL]!=listen)rx_refuse(BAD_QUEUE,0x120);
    startup_checkpoint(PRO112_RECEIVE);
    r->rx_gate=4;
#if defined(SRVROS_PRO112_STA_REPLAY) && defined(PRO112_PRIVATE_START)
    replay_ready();
#endif
#endif
    post_receive(d);
    if(r->mastered) {
        struct sta_scan *scan=bus->scan;
        if(scan && r->published) {
            r->refill_target=r->requested;
            if(!start_scan(d,iface))refuse(BAD_QUEUE,0x500+scan->phase);
        }
        /* Time spent running Home counts toward channel dwell and timer
         * deadlines. Keep diagnostic runs on their original poll cadence. */
        bool desktop=scan && bus->scan_turn;
        uint64_t resumed=live_start,last_timer=live_start,last_query=live_start;
        unsigned idle_polls=0;
        for(unsigned i=0;r->published && !r->refused && i<360000 && (scan || idle_polls<8000);i++) {
#ifdef SRVROS_PRO112_RX
            if(!pro112_rx_check(bus)) {
                refuse(BAD_QUEUE,0x220);
                __builtin_longjmp(escape,1);
            }
#endif
            if(bus->single_batch && bus->now()-live_start>=1000000u)break;
            uint64_t now=desktop?bus->now():0;
            bool query=scan && (desktop?(!i || now-last_query>=25600):!(i&255));
            if(query || (desktop?(!i || now-last_timer>=6400):!(i&63))) {
                last_timer=desktop?now:bus->now();
                if(last_timer-live_start>=(scan?15000000u:45000000u))break;
                if((scan || r->rounds>=2) && !service_timers(d))break;
                if(query) {
                    last_query=now;
                    if(!poll_scan(d,iface)) { refuse(BAD_QUEUE,0x500+scan->phase);break; }
                    if(scan->complete)break;
                }
            }
            /* A 2 ms budget between safe points. Never suspend a guarded
             * call, a timer callback or a live transmit request. */
            if(desktop && (!i || bus->now()-resumed>=2000)) {
                if(servicing || firing || r->tx_maps || !bus->scan_turn()) {
                    refuse(BAD_QUEUE,0x510);
                    break;
                }
                resumed=bus->now();
                if(resumed-live_start>=15000000u)break;
            }
            idle_polls++;
            r->polls++;
            r->rx_after=d[0x230/4];
            r->rx_error=d[0x234/4]&0xf0000000;
            if(r->rx_error || r->rx_after==UINT32_MAX || (r->rx_after>>28)>2)break;
            if(!reader_count(r->rx_after,&r->completed)) {
#ifdef SRVROS_PRO112_RX
                /* A rewind to the initial index can otherwise look like
                 * an empty sample followed by a legitimate late write. */
                refuse(BAD_QUEUE,0x230);
#endif
                r->completed=0;
                break;
            }
            /* The first Air7,1 DMA trial owns one posting only. Stop
             * before inspecting any packet, even on a short batch. */
            if(bus->single_batch && r->completed>=SAMPLE_LIMIT)break;
            if(r->completed>=r->refilled+(scan?1:SAMPLE_LIMIT)) {
                r->mac_irq=d[MAC_IRQ];
                r->rx_irq=d[RX_IRQ];
                if(r->mac_irq==UINT32_MAX || r->rx_irq==UINT32_MAX)break;
                if(!(r->mac_irq&0x8000) || !(r->rx_irq&0x10000)) {
                    /* With a single completion the IRQ may trail the reader. */
                    if(scan && bus->delay(100))continue;
                    break;
                }
                if(!r->rounds) {
                    __atomic_thread_fence(__ATOMIC_ACQUIRE);
                    for(unsigned k=0;k<SAMPLE_LIMIT;k++) {
                        if(!scan)osl_memcpy(saved_rx[k],samples[k],2048);
                        samples[k]=saved_rx[k];
                    }
                    r->first_count=r->completed;
                }
                if(!replenish(d)) {
                    if(r->irq_claimed || r->irq_deferred)refuse(BAD_QUEUE,0x224);
                    break;
                }
                if(r->rounds==1)r->first_refill=r->refilled;
                idle_polls=0;
                if(!scan && r->ring_slots && r->refilled>=r->ring_slots+16)break;
            }
            if(!bus->delay(100)) {
                r->completed=0;
                break;
            }
        }
        if(scan && !scan->complete)refuse(BAD_QUEUE,0x500+scan->phase);
#ifdef SRVROS_PRO112_RX
        /* The last wait may have failed or exhausted the poll budget. */
        if(!pro112_rx_check(bus)) {
            refuse(BAD_QUEUE,0x220);
            __builtin_longjmp(escape,1);
        }
#endif
        r->tsf_delta=d[TSF_LOW]-tsf;
        r->elapsed_us=bus->now()-live_start;
        if(!r->irq_polled) {
            r->mac_irq=d[MAC_IRQ];
            r->rx_irq=d[RX_IRQ];
        }
    }
    began=bus->now();
    if(!close_receive()) {
        /* No vendor teardown on an unconfirmed stop or lost MAC window. */
        refuse(BAD_QUEUE,r->fenced && r->stopped?0x120:0x220);
        __builtin_longjmp(escape,1);
    }
    if(bus->scan && r->fenced) {
        bus->scan->tx_empty_after=empty_tx_heads(bus->scan);
        if(bus->hold)bus->hold->idle=scan_tx_idle(d) && !bus->scan->tx_paused;
        if(bus->probe && bus->probe->consumed && bus->probe->gate==6 && r->stopped)
            inspect_responses();
    }
    if(bus->batch)for(unsigned i=0;i<SAMPLE_LIMIT;i++)samples[i]=saved_rx[i];
    if(r->stopped && r->completed && !r->rx_error && (r->rx_after>>28)<=2) {
        for(unsigned i=0;i<r->completed && i<SAMPLE_LIMIT;i++) {
            unsigned n=*(const volatile uint16_t *)samples[i];
            if(!n || n>2048-offset)break;
            if(!i)r->nonempty=1;
            r->checked_frames++;
            /* Six-byte PHY prefix with optional two-byte alignment pad. */
            const uint8_t *packet=samples[i]+offset;
            if(n>8) {
                unsigned prefix=packet[6]==0x80?6:8;
                check_beacon(packet+prefix,n-prefix);
            }
        }
    }
    unsigned expected=r->completed<SAMPLE_LIMIT?r->completed:SAMPLE_LIMIT;
    r->received=r->published && r->stopped && r->nonempty && r->checked_frames==expected &&
        (!bus->scan || (bus->scan->complete && r->rounds && r->refilled==r->consumed));
    step(22,"Receive window closed");
    clear_sample();
    drain_packets();
}

static void prepare_radio(void *wl,void *core,void *iface) {
    enum { GET_BANDS=140, GET_CHANNELS=217, GET_RADIO=37, SET_CHANNEL=30, GET_CHANNEL=29 };
    unsigned bands[3]={0},channels[257]={256},radio=UINT32_MAX;
    step(4,"Reading supported bands");
    if(!wlc_ioctl(core,GET_BANDS,bands,sizeof bands,iface) && bands[0]<=2)
        result->bands=bands[0];
#ifdef SRVROS_PRO112_RX
    if(!result->bands)rx_refuse(UNEXPECTED_IO,GET_BANDS);
#endif
    step(5,"Reading valid channels");
    if(!wlc_ioctl(core,GET_CHANNELS,channels,sizeof channels,iface) && channels[0]<=256)
        result->channels=channels[0];
#ifdef SRVROS_PRO112_RX
    const unsigned channel_count=result->channels;
    if(!channel_count)rx_refuse(UNEXPECTED_IO,GET_CHANNELS);
#endif
    /* Prefer the locally observed 5 GHz channel only when listed by
     * the radio's board policy. Otherwise leave the default tuning. */
    if(bus->scan) {
        if(!result->channels)return;
        for(unsigned i=1;i<=result->channels;i++) {
            unsigned ch=channels[i];
            if(ch && ch<197)bus->scan->allowed[ch]=true;
        }
    } else if(sta_rx_enabled(bus) && !result->refused) {
        for(unsigned i=1;i<=result->channels;i++)if(channels[i]==161) {
            unsigned channel=161;
#ifdef SRVROS_PRO112_RX
            result->requested_channel=channel;
#endif
            result->tune_error=wlc_ioctl(core,SET_CHANNEL,&channel,sizeof channel,iface);
            break;
        }
    }
    if(result->refused || (bus->read(4)&0x406)!=0x402)return;
#ifdef SRVROS_PRO112_RX
    if(result->tune_error)rx_refuse(UNEXPECTED_IO,SET_CHANNEL);
#endif
    result->activation=true;
    controller=core;
    step(6,"Setting radio power policy");
    result->mpc_error=wlc_iovar_setint(core,"mpc",0);
#ifdef SRVROS_PRO112_RX
    if(result->mpc_error)rx_refuse(UNEXPECTED_IO,6);
#endif
    /* Initialize the private STA instance before enabling DMA. Like the
     * platform adapter, request infrastructure mode explicitly. Open
     * system authentication here is the 802.11 step preceding WPA2. */
    if(bus->scan && (bus->personal || filtering()) && !result->refused) {
        struct scan_call setup={.command=STA_CONFIGURE};
        int rc=-1;
        began=bus->now();
        starting=true;
        if(!bus->watch || !bus->watch_stop ||
           !bus->watch(bcm4360_scan_service,&setup,&rc,result))timeout(POLL_TIMEOUT,6);
        starting=false;
        if(rc || result->refused || result->active || (bus->read(4)&0x406)!=0x402) {
            controller=NULL;
            return;
        }
    }
    step(7,"Starting the radio with PCI DMA disabled");
    if(!connect_turn(NULL)) { controller=NULL;return; }
    uint64_t up_start=bus->now();
    result->up_error=wl_up(wl);
    result->up_us=bus->now()-up_start;
#ifdef SRVROS_PRO112_RX
    result->up_returned=true;
    if(!result->up_error)startup_checkpoint(PRO112_UP_RETURN);
#endif
    if(!result->up_error) {
        result->up=true;
        step(10,"Checking radio power");
#ifdef SRVROS_PRO112_RX
        struct pro112_rx *p=rx_session;
        recheck_held(false);
        p->mac=p->regs[MAC_CTL];
        if((p->mac&3)!=3 || (p->mac&((1u<<18)|(1u<<24))))rx_refuse(BAD_QUEUE,0x120);
        result->radio_error=wlc_ioctl(core,GET_RADIO,&radio,sizeof radio,iface);
        result->radio=radio;
        check_session();
        if(result->radio_error || radio)rx_refuse(UNEXPECTED_IO,GET_RADIO);
        if(p->regs[MAC_CTL]!=p->mac)rx_refuse(BAD_QUEUE,0x120);
        startup_checkpoint(PRO112_POWER);
        result->powered=true;

        /* A short reply must never imply that scanning has stopped. */
        unsigned tune[3]={UINT32_MAX,UINT32_MAX,UINT32_MAX};
        result->channel_error=wlc_ioctl(core,GET_CHANNEL,tune,sizeof tune,iface);
        check_session();
        result->channel=tune[0];
        result->target_channel=tune[1];
        result->scan_channel=tune[2];
        if(sta_primary_spec(tune[0]))
            for(unsigned i=1;i<=channel_count;i++)
                if(channels[i]==tune[0]) { p->channel=tune[0];break; }
        if(!pro112_rx_radio_valid(p))rx_refuse(UNEXPECTED_IO,GET_CHANNEL);
        if(p->regs[MAC_CTL]!=p->mac)rx_refuse(BAD_QUEUE,0x120);
        startup_checkpoint(PRO112_CHANNEL);
#else
        if(!wlc_ioctl(core,GET_RADIO,&radio,sizeof radio,iface))result->powered=!radio;
        result->radio=radio;
        if(sta_rx_enabled(bus)) {
            unsigned tune[3]={0};
            if(!wlc_ioctl(core,GET_CHANNEL,tune,sizeof tune,iface))result->channel=tune[0];
        }
#endif
        step(11,"Verifying receive buffers");
        inspect_rings();
        if(sta_rx_enabled(bus) && connect_turn(NULL))receive_batch(iface);
    }
    step(12,"Stopping the radio");
#ifdef SRVROS_PRO112_RX
    if(result->held && (!rx_session->retired || !result->fenced || !result->stopped ||
       !result->filter_restored))rx_refuse(BAD_QUEUE,0x220);
#endif
    wl_intrsoff(wl);
#ifdef SRVROS_PRO112_RX
    check_session();
#endif
    wl_down(wl);
#ifdef SRVROS_PRO112_RX
    result->down_returned=true;
    check_session();
    if(result->held && (result->refused || result->active || packets ||
       result->unmaps!=POSTED || result->map_count!=POSTED || !pro112_rx_stopped(rx_session)))
        rx_refuse(BAD_QUEUE,0x220);
#endif
    controller=NULL;
}
static bool session(const struct sta_bus *ops,struct sta_result *out,bool prepare) {
#ifdef SRVROS_PRO112_ATTACH_MODEL
    if(prepare || !ops || ops->master || !model_authorized(ops))return false;
#endif
#ifndef SRVROS_PRO112_RX
    if(ops && ops->batch)return false;
#endif
    if(bus || !ops || !out || !ops->regs || !ops->ram || !ops->pool || !ops->physical ||
       !ops->capacity || ops->capacity>UINT32_MAX-ops->physical ||
       ((ops->physical|(uintptr_t)ops->pool)&4095) || !ops->read || !ops->write ||
       !ops->now || !ops->delay || !sta_matches(0x14e4,0x43a0))return false;
#ifdef SRVROS_PRO112_RX
    if(!prepare || !(rx_session=pro112_rx_session_begin(ops,out)))return false;
#endif
    *out=(struct sta_result){0};
    bus=ops;result=out;packets=used=0;held_buffer=NULL;
    data_buffer=returned_data=NULL;
    osl_memset(rings,0,sizeof rings);
    osl_memset(buffers,0,sizeof buffers);
    if(__builtin_setjmp(escape)) {
        /* No calls back into an interrupted core, including detach. Leave
         * counts intact for the failure receipt and drop all references. */
#ifdef SRVROS_PRO112_RX
        servicing=firing=false;
        /* An interrupted STA cannot attest to detach. Never retry it. */
        pro112_rx_session_end(rx_session,false);
        rx_session=NULL;
#else
        if(servicing) {
            servicing=firing=false;
            (void)close_receive();
        }
#endif
        clear_sample();
        data_buffer=returned_data=NULL;
        cached=0;osl_memset(cache,0,sizeof cache);
        result->packets=packets;
        timers=NULL;controller=NULL;starting=stopping=false;
        osl_memset(rings,0,sizeof rings);
        osl_memset(buffers,0,sizeof buffers);
        session_os=NULL;held_buffer=NULL;bus=NULL;result=NULL;
        return false;
    }
    window=bus->read(0x80);
    began=bus->now();
    struct sta_os os={.tags=true,.mmio=true};
    session_os=&os;
    unsigned unit=0;
    step(2,"Attaching the driver");
    void *core=wlc_attach(&unit,0x14e4,0x43a0,0,false,&os,(void *)ops->regs,PCI,(void *)ops,&out->error);
#ifdef SRVROS_PRO112_OWNER
    /* The only permitted observation is an interruption before the
     * first selector store. Even an unexpected return cannot reach ioctl. */
    out->attached=core!=NULL;
    owner_stop(UNEXPECTED_IO,2);
#endif
    if(core) {
        out->attached=true;
        step(3,"Checking board and radio revisions");
        void *iface=wlc_wlcif_get_by_index(core,0);
        out->queried=iface && !wlc_ioctl(core,GET_REVINFO,&out->rev,sizeof(out->rev),iface);
        if(prepare && out->queried && !out->error && !out->refused && matched_board(&out->rev))
            prepare_radio(&unit,core,iface);
#ifdef SRVROS_PRO112_RX
        /* A pending shutdown cannot authorize another vendor call. */
        if(out->down_pending) {
            refuse(UNEXPECTED_IO,12);
            __builtin_longjmp(escape,1);
        }
#endif
        step(13,"Detaching the driver");
#if defined(SRVROS_PRO112_ATTACH_MODEL) || defined(SRVROS_PRO112_RX)
        out->detach_started=true;
#endif
        out->pending=wlc_detach(core);
#if defined(SRVROS_PRO112_ATTACH_MODEL) || defined(SRVROS_PRO112_RX)
        out->detach_returned=true;
#endif
#ifdef SRVROS_PRO112_RX
        if(out->pending) {
            refuse(UNEXPECTED_IO,13);
            __builtin_longjmp(escape,1);
        }
        check_session();
#endif
    }
    while(timers) {
        wl_free_timer(&unit,timers);
        out->reclaimed++;
    }
    out->packets=packets;
    data_buffer=returned_data=NULL;
#ifdef SRVROS_PRO112_RX
    bool detached=pro112_rx_session_end(rx_session,out->detach_returned);
    rx_session=NULL;
#endif
    session_os=NULL;held_buffer=NULL;bus=NULL;result=NULL;
#ifdef SRVROS_PRO112_RX
    if(!detached)return false;
#endif
    return out->ring_count==out->ring_frees && out->queried && !out->pending && !out->refused && !out->allocated && !out->timers &&
        !out->active && !out->packets && !out->error && !out->down_pending &&
#ifdef SRVROS_PRO112_ATTACH_MODEL
        /* Hosted return reports the transaction only. The owner must
         * classify the revision separately after retiring the fixture. */
        out->attached && out->detach_returned && !out->timed_out &&
#else
        matched_board(&out->rev) &&
#endif
        (!prepare || !sta_rx_enabled(ops) || out->received) &&
        (!prepare || (out->up && out->powered && out->ring_valid && out->map_count==out->unmaps));
}
#ifdef SRVROS_PRO112_OWNER
bool pro112_stop_attach(const struct sta_bus *ops,struct sta_result *out) {
    if(!pro112_owner_take(ops,out) || ops->master)return false;
#else
bool sta_attach(const struct sta_bus *ops,struct sta_result *out) {
#endif
#if defined(SRVROS_PRO112_ATTACH_MODEL) || defined(SRVROS_PRO112_OWNER)
    /* Preserve counts across the unwind. Only the owner retires the
     * private arena. Never call back into an interrupted driver. */
    if(bus)return false;
    bool ok=session(ops,out,false);
    used=packets=cached=window=0;
    began=0;
    osl_memset(cache,0,sizeof cache);
    osl_memset(rings,0,sizeof rings);
    osl_memset(buffers,0,sizeof buffers);
    osl_memset(outer_escape,0,sizeof outer_escape);
#ifdef SRVROS_PRO112_OWNER
    return !ok && out->refused && !out->timed_out;
#else
    if(!ok)return false;
    out->transaction_clean=true;
    return model_revision(&out->rev);
#endif
#else
    return session(ops,out,false);
#endif
}
#ifndef SRVROS_PRO112_OWNER
bool sta_prepare(const struct sta_bus *ops,struct sta_result *out) {
#ifdef SRVROS_PRO112_RX
    if(bus)return false;
    bool ok=session(ops,out,true);
    if(ok) {
        struct pro112_rx *p=ops->batch->ctx;
        if(pro112_rx_radio_valid(p))p->networks=survey.networks;
    }
    volatile uint8_t *bytes=(volatile uint8_t *)&survey;
    for(unsigned i=0;i<sizeof survey;i++)bytes[i]=0;
    return ok;
#else
    return session(ops,out,true);
#endif
}
#endif
