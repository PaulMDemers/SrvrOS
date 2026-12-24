/* Run on a disposable guest. Fault containment is verified in child processes. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <srvros/sys.h>

enum { page = 4096, mib = 1<<20, rw = PROT_READ | PROT_WRITE, anon = MAP_PRIVATE | MAP_ANONYMOUS };
#define CHECK(x) do { if (!(x)) { printf("anonymous: failed line %d errno %d\n", __LINE__, errno); abort(); } } while (0)
static uint64_t resident(void) {
    struct srv_process_info info;
    CHECK(srv_proc_list(SRV_PROC_LIST_BY_PID | srv_getpid(), &info)>0);
    return info.user_mapped_bytes;
}

static void expect_fault(pid_t child) {
    int status;
    CHECK(child>0 && waitpid(child,&status,0)==child);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status)==SIGSEGV);
}

static void mappings(void) {
    size_t size=320*mib;
    uint64_t initial=resident();
    volatile unsigned char *p=mmap(NULL,size,rw,anon,-1,0);
    CHECK(p!=MAP_FAILED && resident()==initial);
    CHECK(p[0]==0 && p[size-1]==0);
    p[0]=19;
    p[size-1]=27;
    CHECK(resident()==initial+2*page);
    CHECK(!mprotect((void *)p,size,PROT_NONE));
    CHECK(!mprotect((void *)p,size,rw) && p[0]==19 && resident()==initial+2*page);
    pid_t child=fork();
    if (!child) {
        CHECK(p[0]==19 && p[4*page]==0);
        p[0]=5;
        p[4*page]=77;
        _exit(0);
    }
    int status;
    CHECK(child>0 && waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(p[0]==19 && p[4*page]==0);
    CHECK(!madvise((void *)p,5*page,MADV_DONTNEED));
    CHECK(resident()==initial+page && p[0]==0 && p[size-1]==27);
    CHECK(!mprotect((void *)(p+page),page,PROT_READ));
    child=fork();
    if (!child) { p[page]=7; _exit(2); }
    expect_fault(child);
    CHECK(!mprotect((void *)(p+page),page,rw));
    for (unsigned i=1;i<=550;i++) {
        CHECK(!mprotect((void *)(p+i*page),page,PROT_NONE));
        CHECK(!mprotect((void *)(p+i*page),page,rw));
    }
    CHECK(mmap((void *)p,2*page,PROT_NONE,anon|MAP_FIXED,-1,0)==p);
    CHECK(!mprotect((void *)p,2*page,rw) && p[0]==0);
    int fds[2];
    CHECK(!pipe(fds) && write(fds[1],"cold",4)==4);
    char *cold=(char *)p+7*page-2;
    CHECK(read(fds[0],cold,4)==4 && !memcmp(cold,"cold",4));
    close(fds[0]); close(fds[1]);
    CHECK(!munmap((void *)(p+page),page));
    child=fork();
    if (!child) { (void)p[page]; _exit(2); }
    expect_fault(child);
    CHECK(!munmap((void *)p,page) && !munmap((void *)(p+2*page),size-2*page));
    CHECK(resident()==initial);
    puts("anonymous: 320 MiB sparse mapping, fork, permissions, discard and cold I/O passed");
}

static void *worker(void *crash) {
    pthread_attr_t attr;
    void *base;
    size_t n,guard;
    CHECK(!pthread_getattr_np(pthread_self(),&attr));
    CHECK(!pthread_attr_getstack(&attr,&base,&n) && n==8*mib);
    CHECK(!pthread_attr_getguardsize(&attr,&guard) && guard==2*page);
    if (crash) *((volatile unsigned char *)base-1)=1;
    return (void *)(uintptr_t)resident();
}

static void stacks(void) {
    pthread_attr_t attr;
    pthread_t thread;
    size_t guard;
    CHECK(!pthread_attr_init(&attr));
    CHECK(!pthread_attr_getguardsize(&attr,&guard) && guard==page);
    CHECK(!pthread_attr_setguardsize(&attr,page+1));
    CHECK(!pthread_attr_setstacksize(&attr,8*mib));
    pid_t child=fork();
    if (!child) {
        CHECK(!pthread_create(&thread,&attr,worker,&attr));
        pthread_join(thread,NULL);
        _exit(2);
    }
    expect_fault(child);
    uint64_t before=resident();
    for (unsigned i=0;i<20;i++) {
        void *rss;
        CHECK(!pthread_create(&thread,&attr,worker,NULL));
        CHECK(!pthread_join(thread,&rss));
        CHECK((uintptr_t)rss<before+mib && resident()<before+16*page);
    }
    CHECK(!pthread_attr_destroy(&attr));
    puts("anonymous: guarded stack SIGSEGV and 20 sparse 8 MiB thread stacks passed");
}

static void heap(void) {
    uint64_t initial=resident();
    volatile unsigned char *a=sbrk(mib);
    CHECK(a!=(void *)-1 && resident()==initial);
    a[mib-1]=17;
    CHECK(resident()==initial+page);
    CHECK(sbrk(-mib)!=(void *)-1 && resident()==initial);
    CHECK(sbrk(mib)==a && a[mib-1]==0);
    CHECK(sbrk(-mib)!=(void *)-1);
    unsigned char *p=calloc(4,mib);
    CHECK(p && resident()<initial+64*page);
    memset(p,0x6a,4*mib);
    uint64_t full=resident();
    CHECK(full>=initial+4*mib);
    unsigned char *q=realloc(p,mib);
    CHECK(q && q[0]==0x6a && q[mib-1]==0x6a && resident()<full-2*mib);
    free(q);
    CHECK(resident()<initial+64*page);
    p=calloc(4,mib);
    CHECK(p && p[0]==0 && p[mib]==0 && p[4*mib-1]==0);
    free(p);
    puts("anonymous: heap shrink, sparse calloc, realloc and page return passed");
}

int main(void) {
    puts("anonymous: start");
    mappings();
    heap();
    stacks();
    puts("anonymous: ok");
    return 0;
}
