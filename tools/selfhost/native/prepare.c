/* Build the source SDK directly from trusted checkouts. Run once per live
 * boot. The seed SDK is never a source of files for the new manifest. */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <srvros/sha256.h>
#include <zlib.h>
#include <bzlib.h>
#include <xz.h>

#define NATIVE "tools/selfhost/native/"
#define PORT "ports/srvros/"
#define UP "ports/upstream/"
#define MB (1024u*1024)
#define FILE_LIMIT (3*MB)
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
static const char *os, *out, *deps;
#ifdef SRVROS_SYSTEM_GCC
#define system_gcc 1
#else
#define system_gcc 0
#endif
static char *buf, *scratch;
static char *names[4500];
static int total;

static void fail(const char *reason, const char *name)
{
    fprintf(stderr,"prepare: %s (%s)\n",reason,name);
    exit(1);
}

static void *space(size_t size)
{
    void *p = mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if (p == MAP_FAILED) fail("out of memory","mmap");
    return p;
}

/* Names and short recipe fragments live until staging completes. */
static char *fmt(const char *format, ...)
{
    static char *pool;
    static size_t left;
    va_list ap;
    if (!pool) pool = space(left = 16*MB);
    va_start(ap, format);
    int n = vsnprintf(pool,left,format,ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= left) fail("name space exhausted",format);
    char *s = pool;
    pool += n+1;
    left -= n+1;
    return s;
}

static int starts(const char *s, const char *prefix)
{
    return !strncmp(s,prefix,strlen(prefix));
}

static int ends(const char *s, const char *suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && !strcmp(s+n-m,suffix);
}

static const char *leaf(const char *s)
{
    const char *slash = strrchr(s,'/');
    return slash ? slash+1 : s;
}

static const char *source(const char *path)
{
    return fmt("%s/%s",starts(path,"ports/") ? out : os,path);
}

static size_t readall(const char *path, char *data, size_t max)
{
    int fd = open(path,O_RDONLY);
    if (fd < 0) fail("cannot open",path);
    size_t n = 0;
    while (n < max) {
        ssize_t r = read(fd,data+n,max-n > 65536 ? 65536 : max-n);
        if (r < 0) fail("read",path);
        if (!r) break;
        n += r;
    }
    if (close(fd) || n >= max) fail("bad input size",path);
    data[n] = 0;
    return n;
}

static char *text(const char *path)
{
    readall(source(path),buf,FILE_LIMIT);
    return fmt("%s",buf);
}

static void directory(const char *path)
{
    if (mkdir(path,0755) && errno != EEXIST) fail("mkdir",path);
}

static int known(const char *name)
{
    for (int i=0; i<total; i++) if (!strcmp(name,names[i])) return 1;
    return 0;
}

static void save(const char *name, const char *data, size_t n)
{
    if (!*name || *name=='/' || strstr(name,"..") || strpbrk(name," \t\n\r") ||
        strlen(name)>240 || n>=FILE_LIMIT || (n>=4 && !memcmp(data,"\177ELF",4)))
        fail("invalid SDK file",name);
    if (!known(name)) {
        if (total >= (int)COUNT(names)) fail("too many SDK inputs",name);
        names[total++] = fmt("%s",name);
        if (!(total%250)) printf("Native sources %d\n",total);
    }
    int fd = open(name,O_WRONLY|O_TRUNC|O_CREAT,0644);
    if (fd<0 && errno==ENOENT) {
        char *p = fmt("%s",name);
        for (char *q=p; *q; q++) if (*q=='/') {
            *q=0;
            directory(p);
            *q='/';
        }
        fd=open(name,O_WRONLY|O_TRUNC|O_CREAT,0644);
    }
    if (fd<0) fail("create",name);
    while (n) {
        ssize_t w=write(fd,data,n>65536 ? 65536 : n);
        if (w<=0) fail("write",name);
        data+=w;
        n-=w;
    }
    if (close(fd)) fail("close",name);
}

static void put(const char *dst, const char *s)
{
    save(dst,s,strlen(s));
}

static void copy(const char *path, const char *dst)
{
    size_t n=readall(source(path),buf,FILE_LIMIT);
    save(dst,buf,n);
}

static void clone_file(const char *src, const char *dst)
{
    if (!known(src)) fail("missing staged source",src);
    size_t n=readall(src,buf,FILE_LIMIT);
    save(dst,buf,n);
}

static void replace(const char *from, const char *to)
{
    char *p=strstr(buf,from);
    if (!p || strlen(buf)+strlen(to)>=FILE_LIMIT) fail("unexpected source",from);
    memmove(p+strlen(to),p+strlen(from),strlen(p+strlen(from))+1);
    memcpy(p,to,strlen(to));
}

static void edit(const char *name, const char *from, const char *to)
{
    if (!known(name)) fail("missing edit target",name);
    readall(name,buf,FILE_LIMIT);
    replace(from,to);
    put(name,buf);
}

static int cmp(const void *a, const void *b)
{
    return strcmp(*(char *const *)a,*(char *const *)b);
}

/* Sort by path component so a directory precedes its sibling with
 * an extension (e.g. efi/ before efi.h), independent of readdir order. */
static int path_order(const void *a, const void *b)
{
    const unsigned char *p=*(unsigned char *const *)a;
    const unsigned char *q=*(unsigned char *const *)b;
    while (*p && *p==*q) { p++; q++; }
    return (*p=='/'?1:*p)-(*q=='/'?1:*q);
}

static void walk(const char *path, int recursive, void (*visit)(const char *))
{
    DIR *d=opendir(source(path));
    if (!d) fail("opendir",path);
    struct dirent *e;
    while ((e=readdir(d))) {
        if (e->d_name[0]=='.') continue;
        char *child=fmt("%s/%s",path,e->d_name);
        if (e->d_type==DT_DIR) {
            if (recursive) walk(child,1,visit);
        } else if (e->d_type==DT_REG) visit(child);
        else fail("unexpected file type",child);
    }
    closedir(d);
}

#define WORDS(v,s) for(char *v##_state=NULL,*v=strtok_r(fmt("%s",s)," \t\r\n",&v##_state); v; v=strtok_r(NULL," \t\r\n",&v##_state))

/* Accumulate manifests in memory to avoid a filesystem write per line. */
struct list { char *data; size_t len; };
static void add(struct list *l,const char *format,...)
{
    va_list ap;
    if (!l->data) l->data=space(MB);
    va_start(ap,format);
    int n=vsnprintf(l->data+l->len,MB-l->len,format,ap);
    va_end(ap);
    if (n<0 || (size_t)n>=MB-l->len) fail("recipe too long",format);
    l->len+=n;
}

#include "archive.h"
#include "toolchain.h"
static void prefix(const char *,const char *);
#include "kernel.h"
#include "runtime.h"
#include "https.h"
#include "system.h"

int main(int argc, char **argv)
{
    if (argc!=5) return 2;
    os=argv[1];
    out=argv[2];
    deps=argv[3];
    if (chdir(argv[4])) fail("chdir",argv[4]);
    buf=space(FILE_LIMIT);
    scratch=space(FILE_LIMIT);
#ifdef SRVRPORTS_GIT
    /* Reuse the live image's source selections and patch validation.
     * The package has its own empty work directory and uses the live SDK. */
    tls_objects();
    prepare_curl();
    prepare_git();
    puts("GIT_SOURCES_READY");
    return 0;
#endif
    if (!access("bootstrap/cc",F_OK)) fail("start a fresh live session","bootstrap/cc");
    WORDS(p,"answer.s check.c check.sh rebuild.sh toolchain.sh")
        copy(fmt("tools/selfhost/%s",p),p);
    prepare_tools();
    prepare_kernel();
    prepare_runtime();
    prepare_system();
    prepare_network();
    edit("kernel/kernel/src/main.c","console_write(\"srvros: boot complete",
         fmt("console_write(\"srvros: native %s kernel\\n\");\n        console_write(\"srvros: boot complete",
             system_gcc ? "GCC 14" : "TinyCC"));
    if (system_gcc) {
        edit("uefi/limits.h","#include <stdint.h>","#include <stdint.h>\n#define ULONG_MAX UINT64_MAX");
        edit("system/userspace/init/init.c","static int system_main(void) {",
             "static int system_main(void) {\n    write_text(\"init: guest-built GCC system\\n\");");
        copy(PORT "gcc/driver.c","bootstrap/driver.c");
        copy("userspace/app.ld","lib/app.ld");
        edit("lib/app.ld","0x500000","0x1000000");
        edit("lib/app.ld","    tls PT_TLS FLAGS(4);",
             "    tls PT_TLS FLAGS(4);\n    stack PT_GNU_STACK FLAGS(6);");
        copy(NATIVE "gcc.sh","gcc.sh");
        copy(NATIVE "gcc-tools.sh","gcc-tools.sh");
    } else {
        apply_patch(NATIVE "tinycc.patch","");
    }
    apply_patch(NATIVE "image.patch","");
    if (system_gcc)
        edit("system/Makefile","-DSRVROS_SELFHOST","-DSRVROS_SELFHOST -DSRVROS_SYSTEM_GCC");
    directory("kernel/obj");
    directory("system/obj");
    directory("system/bin");
    put("system/inputs","");
    qsort(names,total,sizeof(names[0]),path_order);
    struct list inputs={0};
    for (int i=0; i<total; i++) add(&inputs,"../%s sdk/%s\n",names[i],names[i]);
    put("system/inputs",inputs.data);
    printf("NATIVE_SDK_READY %d files\n",total);
    return 0;
}
