/* Inject mapping and descriptor changes at the pipe's blocking boundary. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_SYSCALL_IO_HOST_TEST
#include "../kernel/src/arch/x86_64/syscall.c"
#include "test_resident_buffer.inc"

static struct process_file file;
static const void *bad;
static char *mutate;
static struct srv_iovec *mutate_iov;
static char replacement[8];
static unsigned committed;
static char captured[8];
static int64_t write_result;
bool vmm_user_range_mapped(uint64_t address, uint64_t length, bool write) {
    (void)length; (void)write; return address != (uint64_t)bad;
}
struct process *process_current(void) { return (struct process *)1; }
struct process_file *process_file_at(struct process *p, uint64_t fd) {
    assert(p == (struct process *)1 && fd == 7); return &file;
}
bool process_file_nonblocking(struct process *p, uint64_t fd) { (void)p; (void)fd; return false; }
bool process_file_pipe_io_safe(struct process *p,uint64_t fd,uint64_t n,bool w) { (void)p;(void)fd;(void)n;(void)w;return true; }
bool scheduler_io_busy(void) { return false; }
void scheduler_io_request_turn(void) {}
void scheduler_io_set_user_safe(bool safe) { (void)safe; }
static bool forbid_allocation;
void *kmalloc(size_t n) { assert(!forbid_allocation); return malloc(n); }
void kfree(void *p) { free(p); }
int64_t process_file_pipe_read_checked(struct process *p,uint64_t fd,uint64_t n,bool nw,process_pipe_copyout copy,void *ctx) {
    assert(p==(struct process *)1 && fd==7 && n>=4 && !nw);
    if (mutate_iov) mutate_iov[1].base = replacement;
    if (mutate) bad = mutate;
    if (!copy(ctx,(const uint8_t *)"ab",2,(const uint8_t *)"cd",2)) return SRV_ERR_FAULT;
    committed++; return 4;
}
int64_t process_file_pipe_write(struct process *p,uint64_t fd,const uint8_t *b,uint64_t n) {
    assert(p==(struct process *)1 && fd==7 && n==4);
    if (mutate) { memset(mutate,'z',4); bad=mutate; }
    memcpy(captured,b,4); return write_result;
}
int64_t process_file_pipe_write_checked(struct process *p,uint64_t fd,uint64_t n,bool nw,process_pipe_copyin copy,void *ctx) {
    assert(p==(struct process *)1 && fd==7 && n==4 && !nw);
    if (mutate) bad=mutate;
    if (!copy(ctx,0,(uint8_t *)captured,2,(uint8_t *)captured+2,2)) return SRV_ERR_FAULT;
    return 4;
}
int64_t process_file_pty_read_checked(struct process *p,uint64_t fd,uint64_t n,process_pipe_copyout copy,void *ctx) {
    return process_file_pipe_read_checked(p,fd,n,false,copy,ctx);
}
int64_t process_file_pty_write_checked(struct process *p,uint64_t fd,uint64_t n,process_pipe_copyin copy,void *ctx) {
    return process_file_pipe_write_checked(p,fd,n,false,copy,ctx);
}
uint64_t process_fd_generation(struct process *p,uint64_t fd) {
    assert(p==(struct process *)1 && fd==7 && file.type==PROCESS_FILE_NET_CONNECTION);
    return 1;
}
int64_t process_handle_alloc(struct process *p,enum process_file_type type,uint64_t h) { (void)p;(void)type;(void)h;assert(0);return -1; }
int64_t net_close(uint64_t h) { (void)h;assert(0);return -1; }
int64_t net_accept_checked(uint64_t h,uint64_t n,bool b,const struct net_transfer *t) { (void)h;(void)n;(void)b;(void)t;assert(0);return -1; }
int64_t net_read_checked(uint64_t h,uint64_t n,bool b,bool peek,const struct net_transfer *t) { (void)h;(void)n;(void)b;(void)peek;(void)t;assert(0);return -1; }
int64_t net_udp_recv_checked(uint64_t h,uint64_t n,bool b,const struct net_transfer *t) { (void)h;(void)n;(void)b;(void)t;assert(0);return -1; }
int64_t net_respond_checked(uint64_t h,const char *d,uint64_t n,bool b,const struct net_transfer *t) {
    assert(h==42 && !b && t->current(t->context) && n==SRV_SOCKET_TCP_TRY_COPY_MAX);
    assert(!memcmp(d,"HTTP",4));
    for(uint64_t i=4;i<n;i++) assert(d[i]=='v');
    return 1400;
}
int64_t net_udp_send_checked(uint64_t h,uint32_t ip,uint16_t port,const uint8_t *d,uint64_t n,bool b,const struct net_transfer *t) { (void)h;(void)ip;(void)port;(void)d;(void)n;(void)b;(void)t;assert(0);return -1; }
/* Other descriptor branches are unreachable in this fixture. */
int64_t net_respond_try_checked(uint64_t h,const char *d,uint64_t n,const struct net_transfer *t) {
    (void)h;(void)d;(void)n;(void)t;assert(0);return -1;
}
bool process_fd_is_console(struct process *p,uint64_t fd,bool input) {
    (void)p;(void)fd;(void)input;assert(0);return false;
}
size_t console_write_n_checked(const char *b,size_t n,bool(*ready)(void *),void *ctx) {
    (void)b;(void)n;(void)ready;(void)ctx;assert(0);return 0;
}
int keyboard_read_char_commit(char *out,bool wait,int (*eligible)(void *),void(*commit)(void *,char),void *ctx) {
    (void)out;(void)wait;(void)eligible;(void)commit;(void)ctx;assert(0);return 0;
}
int64_t process_file_pipe_read(struct process *p,uint64_t f,uint8_t *b,uint64_t n) {
    assert(p==(struct process *)1 && f==7 && n>=4);
    if (mutate_iov) mutate_iov[1].base=replacement;
    if (mutate) bad=mutate;
    memcpy(b,"abcd",4); committed++; return 4;
}
int64_t process_inotify_read(struct process *p,uint64_t fd,uint64_t length,
    const struct srv_iovec *iov,uint64_t count,bool (*copy)(void *,const void *,uint64_t)) {
    (void)p;(void)fd;(void)length;(void)iov;(void)count;(void)copy;
    assert(0);return SRV_ERR_BADF;
}
int64_t process_file_read(struct process *p,uint64_t f,uint8_t *b,uint64_t n) {(void)p;(void)f;(void)b;(void)n;assert(0);return 0;}
int64_t process_file_write(struct process *p,uint64_t f,const uint8_t *b,uint64_t n) {(void)p;(void)f;(void)b;(void)n;assert(0);return 0;}
int64_t process_file_pread(struct process *p,uint64_t f,uint8_t *b,uint64_t n,int64_t o) {(void)p;(void)f;(void)b;(void)n;(void)o;assert(0);return 0;}
int64_t process_file_pwrite(struct process *p,uint64_t f,const uint8_t *b,uint64_t n,int64_t o) {(void)p;(void)f;(void)b;(void)n;(void)o;assert(0);return 0;}
int64_t net_read(uint64_t h,char *b,uint64_t n,bool x) {(void)h;(void)b;(void)n;(void)x;assert(0);return 0;}
int64_t net_respond(uint64_t h,const char *b,uint64_t n,bool x) {(void)h;(void)b;(void)n;(void)x;assert(0);return 0;}
bool process_should_exit_current(void) { return false; }
bool process_signal_pending_current(void) { return false; }
void console_write_n(const char *s,size_t n) {(void)s;(void)n;assert(0);}
void console_putc(char c) {(void)c;assert(0);}
bool keyboard_scan_char(char *c) {(void)c;assert(0);return false;}
char keyboard_read_char(void) {assert(0);return 0;}
int main(int argc, char **argv) {
    if (argc == 2) {
        char a[4]={0}, b[4]={0};
        struct srv_iovec iov[2]={{a,2},{b,2}};
        int64_t result;
        if (!strcmp(argv[1], "read")) {
            file.type=PROCESS_FILE_PIPE_READ; mutate=a;
            result=syscall_read(7,a,4);
            printf("read: result=%lld committed=%u data=%.4s\n",(long long)result,committed,a);
        } else if (!strcmp(argv[1], "readv")) {
            file.type=PROCESS_FILE_PIPE_READ; mutate=b;
            result=syscall_vector_io(7,iov,2,SRV_VECTOR_READ,0);
            printf("readv: result=%lld committed=%u first=%.2s second=%.2s\n",(long long)result,committed,a,b);
        } else if (!strcmp(argv[1], "write")) {
            char input[4]={'a','b','c','d'};
            file.type=PROCESS_FILE_PIPE_WRITE; mutate=input; write_result=4;
            result=syscall_write(7,input,4);
            printf("write: result=%lld captured=%.4s\n",(long long)result,captured);
        } else return 2;
        return 0;
    }
    assert(argc==1);
    char a[4]={0},b[4]={0};
    file.type=PROCESS_FILE_PIPE_READ; mutate=a;
    assert(syscall_read(7,a,4)==SRV_ERR_FAULT && !committed && !a[0]);
    bad=mutate=NULL;
    assert(syscall_read(7,a,4)==4 && committed==1 && !memcmp(a,"abcd",4));
    struct srv_iovec iov[2]={{a,2},{b,2}};
    memset(a,0,4);mutate=b;
    assert(syscall_vector_io(7,iov,2,SRV_VECTOR_READ,0)==SRV_ERR_FAULT && committed==1 && !a[0] && !b[0]);
    bad=mutate=NULL;mutate_iov=iov;
    assert(syscall_vector_io(7,iov,2,SRV_VECTOR_READ,0)==4 && committed==2);
    assert(!memcmp(a,"ab",2) && !memcmp(b,"cd",2) && !replacement[0]);
    file.type=PROCESS_FILE_PIPE_WRITE;char input[4]={'a','b','c','d'};mutate=input;write_result=2;
    assert(syscall_write(7,input,4)==SRV_ERR_FAULT);
    bad=mutate=NULL; assert(syscall_write(7,input,4)==4 && !memcmp(captured,"abcd",4));
    struct srv_iovec source[1]={{input,4}}; mutate=input; write_result=2;
    assert(syscall_vector_io(7,source,1,SRV_VECTOR_WRITE,0)==2 && !memcmp(captured,"abcd",4));
    file.type=PROCESS_FILE_PTY_SLAVE;memset(a,0,4);mutate=a;bad=NULL;mutate_iov=NULL;
    assert(syscall_read(7,a,4)==SRV_ERR_FAULT && !a[0]);
    bad=mutate=NULL;assert(syscall_read(7,a,4)==4 && !memcmp(a,"abcd",4));
    memset(a,0,4);memset(b,0,4);iov[1].base=b;mutate=b;
    assert(syscall_vector_io(7,iov,2,SRV_VECTOR_READ,0)==SRV_ERR_FAULT && !a[0] && !b[0]);
    bad=mutate=NULL;assert(syscall_vector_io(7,iov,2,SRV_VECTOR_READ,0)==4 && !memcmp(a,"ab",2) && !memcmp(b,"cd",2));
    file.type=PROCESS_FILE_PTY_MASTER;memcpy(input,"abcd",4);mutate=input;
    assert(syscall_write(7,input,4)==SRV_ERR_FAULT);
    bad=mutate=NULL;assert(syscall_write(7,input,4)==4 && !memcmp(captured,"abcd",4));
    mutate=input;assert(syscall_vector_io(7,source,1,SRV_VECTOR_WRITE,0)==4 && !memcmp(captured,"abcd",4));
    /* Vite writes a header and a multi-megabyte module in one writev.
     * Check all ranges even when only the first segment can be sent. */
    static char module[3*1024*1024];
    memset(module,'v',sizeof module);
    struct srv_iovec response[]={{"HTTP",4},{module,sizeof module},{a,1}};
    file.type=PROCESS_FILE_NET_CONNECTION;file.handle=42;
    forbid_allocation=true;bad=a;
    assert(syscall_vector_io(7,response,3,SRV_VECTOR_WRITE,0)==SRV_ERR_FAULT);
    bad=NULL;
    assert(syscall_vector_io(7,response,3,SRV_VECTOR_WRITE,0)==1400);
    puts("TCP writev: PASS bounded HTTP snapshot, full range checks and short write");
    puts("pipe-user-mapping: PASS scalar fault, scatter fault/commit, iovec snapshot, write fault, vector write snapshot/partial progress");
}
