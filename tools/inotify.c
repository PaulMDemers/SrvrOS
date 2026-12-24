/* Exercise the public Linux API through the actual guest descriptor paths. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) do { if(!(x)) { printf("inotify failed line %d errno %d\n",__LINE__,errno); abort(); } } while(0)
static _Alignas(16) unsigned char buf[8192];
static size_t used,offset;

static void receive(int fd) {
    ssize_t n=read(fd,buf,sizeof(buf));
    CHECK(n>0);
    offset=0;
    used=n;
}

static uint32_t expect(int wd,unsigned mask,const char *name) {
    CHECK(used-offset>=sizeof(struct inotify_event));
    struct inotify_event *e=(void *)(buf+offset);
    if(e->wd!=wd || e->mask!=mask) printf("got wd %d mask %x expected %d %x\n",e->wd,e->mask,wd,mask);
    CHECK(e->wd==wd && e->mask==mask && !(e->len%16));
    offset+=sizeof(*e)+e->len;
    CHECK(offset<=used && (name ? e->len>strlen(name) && !strcmp(e->name,name) : !e->len));
    return e->cookie;
}

/* Use one Linux descriptor for every leaf, including the last path in
 * the tree. Each explicit removal emits a distinct IN_IGNORED. */
static void large_tree(void) {
    int fd=inotify_init1(IN_NONBLOCK);
    int ids[512];
    CHECK(fd>=0);
    for(int pass=0;pass<2;pass++) {
        for(int i=0;i<512;i++) {
            char path[128];
            snprintf(path,sizeof(path),"/fat/apps/inventory.app/stores/area%d/shop%d",i/16,i%16);
            ids[i]=inotify_add_watch(fd,path,IN_ONLYDIR|IN_MOVE);
            CHECK(ids[i]>0 && (!i || ids[i]>ids[i-1]));
        }
        for(int i=0;i<512;i++) CHECK(!inotify_rm_watch(fd,ids[i]));
    }
    int wd=inotify_add_watch(fd,"input",IN_CREATE);
    CHECK(wd>0 && !mkdir("input/overflow",0700));
    for(int i=0;i<1024;i++) {
        if(i%64==0) receive(fd);
        expect(i+1,IN_IGNORED,NULL);
    }
    receive(fd);
    expect(-1,IN_Q_OVERFLOW,NULL);
    CHECK(!mkdir("input/resumed",0700));
    receive(fd);
    expect(wd,IN_CREATE|IN_ISDIR,"resumed");
    CHECK(!close(fd));
    puts("inotify 512 directory watches, 1024 records and overflow recovery passed");
}

int main(void) {
    CHECK(chdir("/fat")==0 && mkdir("input",0700)==0);
    CHECK(inotify_init1(1)==-1 && errno==EINVAL);
    int fd=inotify_init1(IN_CLOEXEC|IN_NONBLOCK);
    CHECK(fd>=0 && fcntl(fd,F_GETFD)&FD_CLOEXEC);
    CHECK(fcntl(fd,F_GETFL)&O_NONBLOCK);
    CHECK(inotify_add_watch(fd,"absent",IN_MODIFY)==-1 && errno==ENOENT);
    CHECK(inotify_add_watch(fd,"input",IN_ONLYDIR)==-1 && errno==EINVAL);
    int wd=inotify_add_watch(fd,"input",IN_ONLYDIR|IN_CREATE);
    CHECK(wd>0 && inotify_add_watch(fd,"input",IN_CREATE|IN_MASK_CREATE)==-1 && errno==EEXIST);
    CHECK(inotify_add_watch(fd,"input",IN_MASK_ADD|IN_MOVE|IN_DELETE)==wd);
    CHECK(read(fd,buf,sizeof(buf))==-1 && errno==EAGAIN);
    int alias=dup(fd);
    CHECK(alias>=0 && !fcntl(alias,F_GETFD));
    int ep=epoll_create1(EPOLL_CLOEXEC);
    struct epoll_event ev={.events=EPOLLIN,.data.u64=123};
    CHECK(ep>=0 && epoll_ctl(ep,EPOLL_CTL_ADD,alias,&ev)==0);
    CHECK(mkdir("input/a",0700)==0 && rename("input/a","input/b")==0 && rmdir("input/b")==0);
    struct pollfd p={.fd=fd,.events=POLLIN};
    CHECK(poll(&p,1,0)==1 && p.revents==POLLIN);
    CHECK(epoll_wait(ep,&ev,1,500)==1 && ev.data.u64==123 && ev.events==EPOLLIN);
    int bytes=-1;
    CHECK(ioctl(alias,FIONREAD,&bytes)==0 && bytes==128);
    CHECK(read(fd,buf,31)==-1 && errno==EINVAL);
    struct iovec v[]={{buf,9},{buf+9,87}};
    CHECK(readv(alias,v,2)==96);
    used=96;offset=0;
    expect(wd,IN_CREATE|IN_ISDIR,"a");
    unsigned cookie=expect(wd,IN_MOVED_FROM|IN_ISDIR,"a");
    CHECK(cookie && cookie==expect(wd,IN_MOVED_TO|IN_ISDIR,"b"));
    receive(fd);
    expect(wd,IN_DELETE|IN_ISDIR,"b");
    CHECK(offset==used && !epoll_wait(ep,&ev,1,0));
    CHECK(!close(ep) && !close(fd));
    CHECK(!inotify_rm_watch(alias,wd));
    CHECK(inotify_rm_watch(alias,wd)==-1 && errno==EINVAL);
    receive(alias);
    expect(wd,IN_IGNORED,NULL);
    puts("inotify descriptor aliases, poll, epoll, readv and rename cookies passed");

    int out=open("input/item",O_RDWR|O_CREAT|O_TRUNC,0600);
    CHECK(out>=0 && !close(out));
    CHECK(inotify_add_watch(alias,"input/item",IN_ONLYDIR|IN_MODIFY)==-1 && errno==ENOTDIR);
    int item=inotify_add_watch(alias,"input/item",IN_OPEN|IN_CLOSE|IN_ACCESS|IN_MODIFY);
    CHECK(item>0);
    out=open("input/item",O_RDWR);
    CHECK(out>=0 && write(out,"a",1)==1 && write(out,"b",1)==1);
    char c;
    CHECK(lseek(out,0,SEEK_SET)==0 && read(out,&c,1)==1 && c=='a' && !close(out));
    receive(alias);
    expect(item,IN_OPEN,NULL);
    expect(item,IN_MODIFY,NULL);
    expect(item,IN_ACCESS,NULL);
    expect(item,IN_CLOSE_WRITE,NULL);
    CHECK(offset==used);
    CHECK(inotify_add_watch(alias,"input/item",IN_ATTRIB|IN_ONESHOT)==item);
    CHECK(!chmod("input/item",0644) && !chmod("input/item",0600));
    receive(alias);
    expect(item,IN_ATTRIB,NULL);
    expect(item,IN_IGNORED,NULL);
    CHECK(offset==used);
    item=inotify_add_watch(alias,"input/item",IN_DELETE_SELF|IN_MOVE_SELF);
    CHECK(item>0 && !rename("input/item","input/new") && !unlink("input/new"));
    receive(alias);
    expect(item,IN_MOVE_SELF,NULL);
    expect(item,IN_DELETE_SELF,NULL);
    expect(item,IN_IGNORED,NULL);
    CHECK(offset==used && !close(alias));
    puts("inotify file lifecycle, mask updates, coalescing and oneshot passed");

    fd=inotify_init();
    wd=inotify_add_watch(fd,"input",IN_CREATE);
    CHECK(fd>=0 && wd>0 && !(fcntl(fd,F_GETFL)&O_NONBLOCK));
    pid_t child=fork();
    if(!child) {
        usleep(50000);
        _exit(mkdir("input/child",0700)==0?0:1);
    }
    CHECK(child>0);
    receive(fd);
    expect(wd,IN_CREATE|IN_ISDIR,"child");
    int status;
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(!close(fd));
    puts("inotify blocking cross-process wake passed");
    large_tree();
    return 0;
}
