/* CPU0 during the automatic desktop interval. Keep the first entries and
 * the first workspace open separately. Never retain a path or a buffer. */
#include "pro121_order.h"
enum { ORDER_OPENS=12, ORDER_BULKS=96 };
struct order_open {
    uint64_t entry,resolved,identity,syscall,workspace,depth;
};
struct order_bulk {
    uint64_t start,end,identity,syscall,depth,in,bytes,desktop_state,open_entry;
};
static struct {
    bool active;
    uint64_t claim,slot,identity,invalid,opens,bulks;
    uint64_t requested,copied,caller,returned,success;
    struct order_open paths[ORDER_OPENS],workspace;
    struct order_bulk transfers[ORDER_BULKS];
} order;

#ifdef SRVROS_PRO121_JITTER
#include "pro121_combined.inc"
uint64_t pro121_usb_scope(uint64_t *call) {
    uint64_t n=thread_at(current_thread)->io_syscall;
    *call=n<256?n:256;
    return io_owner==current_thread?io_depth:0;
}
#endif
void pro121_order_start(void) { order.active=true; }
void pro121_order_finish(void) { order.active=false; }

void pro121_order_claim(void) {
    if(!order.active || order.claim)return;
    order.claim=pro121_startup_stamp();
    order.slot=current_thread;
    order.identity=thread_at(current_thread)->identity;
    if(!order.claim || !order.identity)order.invalid++;
}

static bool workspace_path(const char *p) {
    return p[0]=='/' && p[1]=='w' && p[2]=='o' && p[3]=='r' && p[4]=='k' &&
        (!p[5] || p[5]=='/');
}

/* The kernel copy can name /work even when a parent lookup fails.
 * It is a literal prefix, never proof of the resolved namespace. */
void pro121_open_request(const char *path) {
#ifdef SRVROS_PRO121_JITTER
    if(order.active)combined_request(path);
#endif
    if(!order.active || order.requested || !workspace_path(path))return;
    const struct thread *t=thread_at(current_thread);
    order.requested=t->order_open_at;
    order.caller=t->identity;
    order.copied=pro121_startup_stamp();
    if(!order.requested || order.requested>=order.copied)order.invalid++;
}
void pro121_open_return(unsigned success) {
#ifdef SRVROS_PRO121_JITTER
    if(order.active)combined_return(success);
#endif
    if(!order.active || !order.requested || order.returned ||
       thread_at(current_thread)->identity!=order.caller)return;
    order.returned=pro121_startup_stamp();
    order.success=success;
    if(order.returned<=order.copied)order.invalid++;
}

void pro121_order_open(const char *storage) {
    if(!order.active || (order.opens==ORDER_OPENS && order.workspace.entry))return;
    const struct thread *t=thread_at(current_thread);
    if(t->io_syscall!=SYS_OPEN_MODE && t->io_syscall!=SYS_OPEN)return;
    struct order_open row={t->order_open_at,pro121_startup_stamp(),t->identity,
        t->io_syscall,workspace_path(storage),io_depth};
    if(!row.entry || row.entry>=row.resolved) { order.invalid++;return; }
    if(order.opens<ORDER_OPENS)order.paths[order.opens++]=row;
    if(row.workspace && !order.workspace.entry)order.workspace=row;
}

unsigned pro121_order_bulk(unsigned in,uint64_t bytes) {
    if(!order.active || order.bulks==ORDER_BULKS)return 0;
    uint64_t stamp=pro121_startup_stamp();
    if(!stamp) { order.invalid++;return 0; }
    const struct thread *t=thread_at(current_thread);
    unsigned state=0;
    if(order.claim) {
        const struct thread *desk=thread_at(order.slot);
        if(desk->identity!=order.identity)order.invalid++;
        state=desk->state==THREAD_READY?1:desk->state==THREAD_RUNNING?2:3;
    }
    uint64_t entry=(t->io_syscall==SYS_OPEN_MODE || t->io_syscall==SYS_OPEN)?t->order_open_at:0;
    order.transfers[order.bulks++]=(struct order_bulk){
        stamp,0,t->identity,t->io_syscall,io_depth,in,bytes,state,entry};
    return order.bulks;
}

void pro121_order_done(unsigned token) {
    if(!token || !order.active)return;
    struct order_bulk *r=&order.transfers[token-1];
    r->end=pro121_startup_stamp();
    if(r->end<=r->start || thread_at(current_thread)->identity!=r->identity)order.invalid++;
}

static void order_path_report(uint64_t i,const struct order_open *p) {
    console_printf("pro121-path: %u %u %u %u %u %u %u\n",i,p->entry,p->resolved,
        startup_role(p->identity),p->syscall,p->workspace,p->depth);
}
static void order_report(void) {
#ifdef SRVROS_PRO121_JITTER
    combined_report();
#endif
    if(order.identity!=startup.desktop || !order.claim)order.invalid++;
    console_printf("pro121-order: 2 %u %u %u %u %u\n",order.claim,order.opens,order.bulks,
        (uint64_t)(order.workspace.entry!=0),order.invalid);
    console_printf("pro121-request: %u %u %u %u %u\n",order.requested,order.copied,
        order.returned,order.requested?startup_role(order.caller):0,order.success);
    for(unsigned i=0;i<order.opens;i++)order_path_report(i,&order.paths[i]);
    if(order.workspace.entry)order_path_report(ORDER_OPENS,&order.workspace);
    for(unsigned i=0;i<order.bulks;i++) {
        const struct order_bulk *t=&order.transfers[i];
        console_printf("pro121-bulk: %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,t->start,t->end,startup_role(t->identity),t->syscall,t->depth,
            t->in,t->bytes,t->desktop_state,t->open_entry);
    }
}
