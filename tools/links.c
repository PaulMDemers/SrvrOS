/* Public SDK and inotify ABI, including an open file with a retiring name. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if(!(x)) { printf("links failed line %d errno %d\n",__LINE__,errno);return 1; } } while(0)

int main(void) {
    int dir=open("/vol",O_RDONLY|O_DIRECTORY);
    CHECK(dir>=0);
    int file=openat(dir,"input",O_RDWR|O_CREAT|O_EXCL,0600);
    CHECK(file>=0 && write(file,"a",1)==1);
    CHECK(symlinkat("input",dir,"pointer")==0);
    char buf[16];
    CHECK(readlinkat(dir,"pointer",buf,3)==3 && !memcmp(buf,"inp",3));
    CHECK(openat(dir,"pointer",O_RDONLY|O_NOFOLLOW)<0 && errno==ELOOP);
    struct stat pointer,other;
    CHECK(linkat(dir,"pointer",dir,"other",0)==0);
    CHECK(fstatat(dir,"pointer",&pointer,AT_SYMLINK_NOFOLLOW)==0 && S_ISLNK(pointer.st_mode));
    CHECK(fstatat(dir,"other",&other,AT_SYMLINK_NOFOLLOW)==0 && other.st_nlink==2);
    CHECK(other.st_ino==pointer.st_ino && unlinkat(dir,"other",0)==0);
    CHECK(symlinkat("packages/price",dir,"dept")==0);
    CHECK(chdir("/vol/dept")==0);
    char cwd[64];
    CHECK(getcwd(cwd,sizeof(cwd)) && !strcmp(cwd,"/vol/packages/price"));
    CHECK(chdir("/vol/dept/..")==0 && getcwd(cwd,sizeof(cwd)) && !strcmp(cwd,"/vol/packages"));
    CHECK(chdir("/")==0 && unlinkat(dir,"dept",0)==0);
    int fd=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
    CHECK(fd>=0);
    unsigned mask=IN_MODIFY|IN_ATTRIB|IN_DELETE_SELF;
    int wd=inotify_add_watch(fd,"/vol/pointer",mask);
    CHECK(wd>0);
    int sym=inotify_add_watch(fd,"/vol/pointer",mask|IN_DONT_FOLLOW);
    CHECK(sym>0 && sym!=wd);
    CHECK(linkat(dir,"pointer",dir,"copy",AT_SYMLINK_FOLLOW)==0);
    CHECK(inotify_add_watch(fd,"/vol/copy",mask)==wd);
    CHECK(inotify_add_watch(fd,"/vol/copy",mask|IN_MASK_CREATE)<0 && errno==EEXIST);
    struct stat st;
    CHECK(fstat(file,&st)==0 && st.st_nlink==2);
    CHECK(unlinkat(dir,"input",0)==0);
    CHECK(fstat(file,&st)==0 && st.st_nlink==1);
    CHECK(write(file,"b",1)==1);
    CHECK(unlinkat(dir,"pointer",0)==0);
    CHECK(close(file)==0);
    file=openat(dir,"copy",O_RDONLY);
    CHECK(file>=0 && read(file,buf,2)==2 && !memcmp(buf,"ab",2));
    CHECK(unlinkat(dir,"copy",0)==0);
    CHECK(fstat(file,&st)==0 && st.st_nlink==0);
    CHECK(pread(file,buf,2,0)==2 && !memcmp(buf,"ab",2));
    CHECK(close(file)==0);
    struct inotify_event events[32];
    ssize_t bytes=read(fd,events,sizeof(events));
    CHECK(bytes>0 && bytes%sizeof(*events)==0);
    unsigned seen=0,link_seen=0;
    for(size_t i=0;i<(size_t)bytes/sizeof(*events);i++) {
        CHECK(!events[i].len);
        if(events[i].wd==wd) {
            if(events[i].mask&IN_DELETE_SELF) CHECK(seen&IN_MODIFY);
            seen|=events[i].mask;
        } else {
            CHECK(events[i].wd==sym);
            link_seen|=events[i].mask;
        }
    }
    CHECK(seen==(mask|IN_IGNORED));
    CHECK(link_seen==(IN_DELETE_SELF|IN_IGNORED));
    CHECK(close(fd)==0 && close(dir)==0);
    puts("link and inotify ABI verified");
    return 0;
}
