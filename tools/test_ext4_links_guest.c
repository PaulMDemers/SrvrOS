/* Exercise the real libc and path context ABI on disposable USB images. */
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <srvros/sys.h>

static int output(void) {
    struct srv_file_stream_request r={.version=SRV_FILE_STREAM_VERSION,.size=sizeof(r),
        .operation=SRV_FILE_STREAM_CREATE_APPEND,.path=(uintptr_t)"/vol/stream.bin",.mode=0644};
    long token=srv_file_stream(&r);
    if(token<=0) return 22;
    r.handle=token;r.path=r.mode=0;r.operation=SRV_FILE_STREAM_APPEND;
    r.buffer=(uintptr_t)"first";r.length=5;
    if(srv_file_stream(&r)!=5) return 23;
    r.buffer=(uintptr_t)" second";r.length=7;
    if(srv_file_stream(&r)!=7) return 24;
    r.buffer=r.length=0;r.operation=SRV_FILE_STREAM_SYNC;
    if(srv_file_stream(&r)) return 25;
    r.operation=SRV_FILE_STREAM_CLOSE;
    if(srv_file_stream(&r)) return 26;
    srv_puts("volume stream append PASS\n");
    return 0;
}

int main(int argc,char **argv) {
    if(argc==2 && !strcmp(argv[1],"append")) return output();
    struct stat st;
    char buf[128]={0};
    if(symlink("target","/unsupported-link")!=-1 || errno!=ENOSYS) return 21;
    if(stat("/vol/short",&st) || !S_ISREG(st.st_mode) || st.st_size!=5) return 1;
    if(lstat("/vol/short",&st) || !S_ISLNK(st.st_mode) || st.st_size!=5) return 2;
    if(lstat("/vol/loose",&st) || !S_ISLNK(st.st_mode) || !stat("/vol/loose",&st)) return 3;
    if(lstat("/vol/index/entry",&st) || !S_ISREG(st.st_mode)) return 4;
    if(readlink("/vol/indir/up",buf,sizeof buf)!=8 || memcmp(buf,"../Hello",8)) return 5;
    if(readlink("/vol/short",buf,3)!=3 || memcmp(buf,"HelH",4)) return 6;
    if(readlink("/vol/loop",buf,sizeof buf)!=4 || memcmp(buf,"loop",4)) return 7;
    if(readlink("/vol/long",buf,sizeof buf)!=85 || memcmp(buf+80,"Hello",5)) return 8;
    if(readlink("/vol/Hello",buf,sizeof buf)!=-1 || errno!=EINVAL) return 9;
    if(readlink("/vol/loose",buf,sizeof buf)!=7 || memcmp(buf,"missing",7)) return 12;
    DIR *dir=opendir("/vol/indir");
    if(!dir) return 10;
    int seen=0;
    struct dirent *e;
    while((e=readdir(dir))) {
        if(!strcmp(e->d_name,"entry") && e->d_type==DT_REG) seen|=1;
        if(!strcmp(e->d_name,"up") && e->d_type==DT_LNK) seen|=2;
    }
    if(closedir(dir) || seen!=3) return 11;
    struct srv_file_stream_request request={.version=SRV_FILE_STREAM_VERSION,.size=sizeof(request),
        .operation=SRV_FILE_STREAM_OPEN_READ,.path=(uintptr_t)"/vol/short"};
    long token=srv_file_stream(&request);
    if(token<=0) return 18;
    request.path=0;request.handle=token;request.operation=SRV_FILE_STREAM_PREAD;
    request.buffer=(uintptr_t)buf;request.length=sizeof buf;request.offset=1;
    if(srv_file_stream(&request)!=4 || memcmp(buf,"ello",4)) return 19;
    request.operation=SRV_FILE_STREAM_CLOSE;request.buffer=request.length=request.offset=0;
    if(srv_file_stream(&request)) return 20;
    if(argc==2 && !strcmp(argv[1],"write")) {
        if(symlink("../Hello","/vol/index/newlink")) return 13;
        if(rename("/vol/index/newlink","/vol/index/alias")) return 14;
        if(readlink("/vol/index/alias",buf,sizeof buf)!=8 || memcmp(buf,"../Hello",8)) return 15;
        if(unlink("/vol/short") || unlink("/vol/loose") || unlink("/vol/loop")) return 16;
        if(!lstat("/vol/short",&st) || stat("/vol/Hello",&st) || st.st_size!=5) return 17;
        srv_puts("ext4 libc mutations PASS\n");
        return 0;
    }
    srv_puts("ext4 libc links PASS\n");
    return 0;
}
