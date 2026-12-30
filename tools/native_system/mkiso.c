/* ISO 9660 / El Torito and raw UEFI USB writer for the Q35 live system.
 * Build the tar and its system volume directly at their final offsets.
 * Only the trusted staged inputs and the products of this build are read. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <srvros/sys.h>
#include <srvros/file_stream.h>

#ifdef SRVROS_SELFHOST
#define CAP (208u*1024*1024)
#else
#define CAP (128u*1024*1024)
#endif
#define BLOCK 2048
static unsigned char *image;
static unsigned offset;

static void fail(const char *reason) {
    fprintf(stderr,"image writer: %s\n",reason);
    exit(1);
}

static unsigned file_size(const char *path) {
    struct stat st;
    if (stat(path,&st) || (uint64_t)st.st_size > CAP) fail(path);
    return st.st_size;
}

static void load(const char *path, unsigned char *p, unsigned bytes) {
    int fd = open(path,O_RDONLY);
    if (fd < 0) fail(path);
    while (bytes) {
        long got = read(fd,p,bytes>65536 ? 65536 : bytes);
        if (got<=0) fail(path);
        p += got;
        bytes -= got;
    }
    if (close(fd)) fail(path);
}

static void le16(unsigned char *p, unsigned v) {
    p[0]=v; p[1]=v>>8;
}
static void le32(unsigned char *p, unsigned v) {
    le16(p,v); le16(p+2,v>>16);
}
static void be32(unsigned char *p, unsigned v) {
    p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v;
}
static void dual(unsigned char *p, unsigned v) {
    le32(p,v); be32(p+4,v);
}

#include "volume.h"

static unsigned char *reserve(unsigned bytes, unsigned align) {
    unsigned n = (bytes+align-1)/align*align;
    if (n>CAP-offset) fail("image too large");
    offset += n;
    return image+offset-n;
}

static void octal(unsigned char *p, int digits, unsigned v) {
    while (digits) {
        p[--digits]='0'+(v&7);
        v >>= 3;
    }
    if (v) fail("tar field overflow");
}

static void member(const char *name, const char *file, unsigned mode) {
    unsigned char *h = reserve(512,512);
    unsigned n;
    if (file) {
        n = file_size(file);
        load(file,reserve(n,512),n);
    } else {
        int workspace = !strcmp(name,"./build.exfat.prefix");
        unsigned capacity = workspace ? PREFIX_MAX : VOLUME;
        n = volume(reserve(capacity,512),workspace);
        /* The RAM disk driver restores the empty tail on each boot. */
        offset -= capacity-n;
    }
    strcpy((char *)h,name);
    octal(h+100,7,mode);
    octal(h+108,7,0);
    octal(h+116,7,0);
    octal(h+124,11,n);
    octal(h+136,11,0);
    memset(h+148,' ',8);
    h[156]='0';
    memcpy(h+257,"ustar\0" "00",8);
    unsigned sum=0;
    for (int i=0;i<512;i++) sum+=h[i];
    octal(h+148,6,sum);
    h[154]=0;

}

/* ISO directory records with Rock Ridge alternate names. */
static unsigned char *block(unsigned lba) { return image+BLOCK*lba; }
static unsigned used[24];
static void record(unsigned dir, const char *name, unsigned lba, unsigned bytes, int isdir) {
    unsigned char *p=block(dir)+used[dir];
    int dot = !name || !*name;
    unsigned len = dot ? 1 : strlen(name)+(isdir ? 0 : 2);
    unsigned size = (34+len)&~1u;
    dual(p+2,lba);
    dual(p+10,bytes);
    p[18]=126; p[19]=1; p[20]=1;
    p[25]=isdir ? 2 : 0;
    p[28]=p[31]=1;
    p[32]=len;
    if (dot) p[33]=name ? 1 : 0;
    else {
        for (unsigned i=0;name[i];i++) {
            char c=name[i];
            p[33+i]= c>='a' && c<='z' ? c-32 : c;
        }
        if (!isdir) memcpy(p+33+len-2,";1",2);
    }
    if (dir==21 && !name) {
        memcpy(p+size,"SP\7\1\xbe\xef\0",7);
        size+=7;
        memcpy(p+size,"ER\22\1\12\0\0\1RRIP_1991A",18);
        size+=18;
    }
    /* RRIP_1991A. RR flags advertise PX and (for named entries) NM.
     * Without explicit PX modes, Rock Ridge readers can default to 000. */
    memcpy(p+size,"RR\5\1",4);
    p[size+4]=dot ? 1 : 9;
    size+=5;
    memcpy(p+size,"PX",2);
    p[size+2]=36;
    p[size+3]=1;
    dual(p+size+4,isdir ? 040755 : 0100644);
    dual(p+size+12,isdir ? (lba==23 ? 2 : 3) : 1);
    size+=36;
    if (!dot) {
        unsigned n=strlen(name);
        memcpy(p+size,"NM",2);
        p[size+2]=5+n;
        p[size+3]=1;
        memcpy(p+size+5,name,n);
        size+=5+n;
    }
    size=(size+1)&~1u;
    if (size>255 || used[dir]+size>BLOCK) fail("ISO directory full");
    p[0]=size;
    used[dir]+=size;
}

static void descriptors(void) {
    unsigned char *p=block(16);
    p[0]=1;
    memcpy(p+8,"SRVROS",6);
    memset(p+14,' ',58);
    memcpy(p+40,"SRVROS",6);
    dual(p+80,offset/BLOCK);
    p[120]=p[123]=p[124]=p[127]=1;
    p[129]=p[130]=8;
    dual(p+132,36);
    le32(p+140,19);
    be32(p+148,20);
    memcpy(p+156,block(21),34);
    p[156]=34;
    memset(p+190,' ',623);
    for (int i=813;i<881;i+=17) memset(p+i,'0',16);
    p[881]=1;
    memcpy(block(17)+7,"EL TORITO SPECIFICATION",23);
    le32(block(17)+71,24);
    block(18)[0]=255;
    for (int i=16;i<=18;i++) memcpy(block(i)+1,"CD001\1",6);
    for (int i=19;i<=20;i++) {
        unsigned char *t=block(i);
        t[0]=1; t[10]=4; t[22]=6;
        memcpy(t+18,"BOOT",4);
        memcpy(t+30,"LIMINE",6);
        int big=i-19;
        t[2+3*big]=21; t[12+3*big]=22; t[24+3*big]=23;
        t[6+big]=t[16+big]=1; t[28+big]=2;
    }
}

static void add_file(unsigned dir, const char *name, const char *path) {
    unsigned n=file_size(path);
    record(dir,name,offset/BLOCK,n,0);
    load(path,reserve(n,BLOCK),n);
}

#ifdef SRVROS_SELFHOST
#include "esp.h"
#endif

static void el_torito(void) {
    unsigned char *cat=block(24);
    cat[0]=1;
    le16(cat+28,0-1-0xaa55);
    le16(cat+30,0xaa55);
    cat[32]=0x88;
    cat[38]=4;
    le32(cat+40,25);
    record(21,"boot.catalog",24,BLOCK,0);
    unsigned char *cd=block(25);
    unsigned n=file_size("limine-bios-cd.bin");
    if (n<64 || n%4) fail("bad CD boot image");
    add_file(23,"limine-bios-cd.bin","limine-bios-cd.bin");
    uint32_t sum=0;
    for (unsigned i=64;i<n;i+=4)
        sum+=cd[i]+(cd[i+1]<<8)+(cd[i+2]<<16)+((uint32_t)cd[i+3]<<24);
    le32(cd+8,16);
    le32(cd+12,25);
    le32(cd+16,n);
    le32(cd+20,sum);
#ifdef SRVROS_SELFHOST
    efi_partition(cat);
#endif
}

static long stream(unsigned op, long handle, void *data, unsigned len,
                   const char *path, unsigned position) {
    struct srv_file_stream_request req={.version=SRV_FILE_STREAM_VERSION,
        .size=sizeof(req),.operation=op,.handle=handle,.buffer=(uintptr_t)data,.length=len};
    req.offset=position;
    req.path=(uintptr_t)path;
    if (op==SRV_FILE_STREAM_CREATE_APPEND) req.mode=0600;
    long result=srv_file_stream(&req);
    if (result<0) {
        fprintf(stderr,"stream op=%u result=%ld\n",op,result);
        fail("image stream");
    }
    return result;
}

#define IMAGE_DIR "/fat/sdk/system/"
#define CD_NAME "srvros.iso"
#define USB_NAME "srvros.img"
static void publish(const char *temp, const char *dest) {
    long h=stream(SRV_FILE_STREAM_CREATE_APPEND,0,NULL,0,temp,0);
    for (unsigned i=0;i<offset;) {
        unsigned n=offset-i;
        if (n>SRV_FILE_STREAM_CHUNK) n=SRV_FILE_STREAM_CHUNK;
        if (stream(SRV_FILE_STREAM_APPEND,h,image+i,n,NULL,0)!=n) fail("short append");
        i+=n;
    }
    stream(SRV_FILE_STREAM_SYNC,h,NULL,0,NULL,0);
    stream(SRV_FILE_STREAM_CLOSE,h,NULL,0,NULL,0);
    if (rename(temp,dest)) fail("rename");
}

#ifdef SRVROS_SELFHOST
/* Export an already completed image without rebuilding or replacing an
 * existing file. The user explicitly mounts a writable volume at /out. */
static void export_image(const char *src, const char *dest, const char *format) {
    static unsigned char buffer[SRV_FILE_STREAM_CHUNK];
    unsigned n=file_size(src);
    long in=stream(SRV_FILE_STREAM_OPEN_READ,0,NULL,0,src,0);
    long out=stream(SRV_FILE_STREAM_CREATE_APPEND,0,NULL,0,dest,0);
    for (unsigned i=0;i<n;) {
        unsigned count=n-i;
        if (count>sizeof buffer) count=sizeof buffer;
        if (stream(SRV_FILE_STREAM_PREAD,in,buffer,count,NULL,i)!=count ||
            stream(SRV_FILE_STREAM_APPEND,out,buffer,count,NULL,0)!=count)
            fail("incomplete export");
        i+=count;
    }
    stream(SRV_FILE_STREAM_SYNC,out,NULL,0,NULL,0);
    stream(SRV_FILE_STREAM_CLOSE,out,NULL,0,NULL,0);
    stream(SRV_FILE_STREAM_CLOSE,in,NULL,0,NULL,0);
    printf("%s exported %u bytes\n",format,n);
}
#endif

static void initramfs(void) {
    member("./README","initramfs/README",0644);
    member("./etc/motd","initramfs/etc/motd",0644);
#ifdef SRVROS_SELFHOST
    member("./etc/ssl/certs/ca-certificates.crt","initramfs/etc/ssl/certs/ca-certificates.crt",0444);
    member("./etc/ssl/NOTICE","initramfs/etc/ssl/NOTICE",0444);
    member("./etc/ssl/MPL-2.0.txt","initramfs/etc/ssl/MPL-2.0.txt",0444);
#ifdef SRVROS_CA_POLICY
    member("./etc/ssl/ca-update.conf","initramfs/etc/ssl/ca-update.conf",0444);
#endif
#ifdef SRVROS_SYSTEM_PUBLISHER
    member("./etc/srvpkg-system.pub","initramfs/etc/srvpkg-system.pub",0444);
#endif
#ifdef SRVROS_SYSTEM_REPOSITORY
    member("./etc/srvpkg-system.conf","initramfs/etc/srvpkg-system.conf",0444);
#endif
#endif
    member("./init","bin/init",0755);
    member("./sh","bin/sh",0755);
    member("./srvros.exfat",NULL,0644);
#ifdef SRVROS_SELFHOST
    member("./build.exfat.prefix",NULL,0644);
#ifdef SRVROS_SYSTEM_GCC
    /* Propagate the optional local C++ compiler seed for the next bootstrap. */
    if (!access("/clang.tar.xz", F_OK))
        member("./clang.tar.xz","/clang.tar.xz",0444);
#endif
#endif
    reserve(1024,512);
}

#ifdef SRVROS_SELFHOST
#include "usb.h"
#endif

int main(int argc, char **argv) {
#ifdef SRVROS_SELFHOST
    if (argc==2 && !strcmp(argv[1],"export")) {
        export_image(IMAGE_DIR CD_NAME,"/out/" CD_NAME,"ISO");
        return 0;
    }
    if (argc==2 && !strcmp(argv[1],"export-usb")) {
        export_image(IMAGE_DIR USB_NAME,"/out/" USB_NAME,"USB");
        return 0;
    }
#else
    (void)argv;
#endif
    int usb = argc==2 && !strcmp(argv[1],"usb");
    if (argc!=1 && !usb) return 2;
    image=mmap(NULL,CAP,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if (image==MAP_FAILED) fail("mmap");
#ifdef SRVROS_SELFHOST
    if (usb) {
        build_usb();
        printf("USB writing %u bytes\n",offset);
        fflush(stdout);
        publish(IMAGE_DIR USB_NAME ".tmp",IMAGE_DIR USB_NAME);
        puts("USB complete");
        return 0;
    }
#else
    if (usb) return 2;
#endif
    offset=25*BLOCK;
    for (unsigned i=21;i<=23;i++) {
        record(i,NULL,i,BLOCK,1);
        record(i,"",i==21 ? 21 : i-1,BLOCK,1);
    }
    record(21,"boot",22,BLOCK,1);
    record(22,"limine",23,BLOCK,1);
    el_torito();
    add_file(23,"limine-bios.sys","limine-bios.sys");
    add_file(23,"limine.conf","limine.conf");
    add_file(22,"srvros.elf","../kernel/srvros.elf");
    unsigned start=offset;
    initramfs();
    record(22,"initramfs.tar",start/BLOCK,offset-start,0);
    offset=(offset+BLOCK-1)/BLOCK*BLOCK;
    /* Leave read-ahead space past the last member for BIOS CD reads. */
    reserve(150*BLOCK,BLOCK);
    descriptors();
    printf("ISO writing %u bytes\n",offset);
    fflush(stdout);
    publish(IMAGE_DIR CD_NAME ".tmp",IMAGE_DIR CD_NAME);
    puts("ISO complete");
    return 0;
}
