/* Guest ABI tests against actual exFAT mutations and the native event wait. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <srvros/sys.h>

#define CHECK(x) do { if (!(x)) { printf("watch failed line %d errno %d\n", __LINE__, errno); abort(); } } while (0)

static void expect(long q,long id,unsigned kind,const char *name) {
    struct srv_watch_event e;
    CHECK(srv_watch_next(q,&e)==1);
    CHECK(e.watch==(uint64_t)id && e.kind==kind && !e.reserved && !strcmp(e.name,name));
}

int main(void) {
    struct srv_event ready;
    long q=srv_event_create();
    CHECK(q>0 && chdir("/fat")==0);
    CHECK(srv_watch_add(q,"missing",0)==SRV_ERR_NOENT);
    CHECK(srv_watch_add(q,".",2)==SRV_ERR_INVAL);
    long dir=srv_watch_add(q,".",0);
    CHECK(dir>0 && srv_event_wait(q,&ready,1,20)==0);
    pid_t child=fork();
    if (!child) {
        if(srv_watch_remove(q,dir)!=SRV_ERR_BADF) _exit(1);
        usleep(40000);
        _exit(mkdir("batch",0700)==0 ? 0 : 2);
    }
    CHECK(child>0 && srv_event_wait(q,&ready,1,5000)==1);
    CHECK(ready.fd==SRV_WATCH_READY_FD && ready.events==SRV_POLLIN);
    CHECK(srv_watch_next(q,NULL)==SRV_ERR_FAULT);
    CHECK(srv_event_wait(q,&ready,1,0)==1);
    expect(q,dir,SRV_WATCH_CREATE,"batch");
    int status;
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(rmdir("batch")==0);
    expect(q,dir,SRV_WATCH_DELETE,"batch");
    CHECK(srv_watch_remove(q,dir)==0);
    puts("watch fork isolation, wake, copy retry and rmdir passed");

    int fd=open("payload",O_RDWR|O_CREAT|O_EXCL,0600);
    CHECK(fd>=0);
    long file=srv_watch_add(q,"payload",0);
    CHECK(file>0 && chmod("payload",0644)==0);
    expect(q,file,SRV_WATCH_CHANGE,"payload");
    for(unsigned i=0;i<SRV_WATCH_DEPTH+2;i++) CHECK(write(fd,"x",1)==1);
    for(unsigned i=0;i<SRV_WATCH_DEPTH;i++) expect(q,file,SRV_WATCH_CHANGE,"payload");
    expect(q,0,SRV_WATCH_OVERFLOW,"");
    CHECK(!srv_event_wait(q,&ready,1,0) && write(fd,"y",1)==1);
    expect(q,file,SRV_WATCH_CHANGE,"payload");
    CHECK(srv_watch_remove(q,file)==0 && close(fd)==0);
    CHECK(srv_event_close(q)==0);
    puts("watch metadata, overflow and recovery passed");
    return 0;
}
