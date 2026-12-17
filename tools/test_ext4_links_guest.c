/* Exercise the real libc and path context ABI on the read-only USB image. */
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <srvros/sys.h>

int main(void) {
    struct stat st;
    char buf[128]={0};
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
    srv_puts("ext4 libc links PASS\n");
    return 0;
}
