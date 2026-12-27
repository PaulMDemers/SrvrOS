static void prefix(const char *dst,const char *before)
{
    size_t n=strlen(before),size=strlen(buf);
    if (n+size>=FILE_LIMIT) fail("source size",dst);
    memmove(buf+n,buf,size+1);
    memcpy(buf,before,n);
    save(dst,buf,size+n);
}

static void header(const char *path)
{
    const char *name=strstr(path,"/include/");
    if (!name || !ends(path,".h")) fail("SDK header",path);
    copy(path,name+1);
}

/* TinyCC buffers unsized initializer lists. Count actual font bytes so
 * the self-built compiler can parse these arrays in a single pass. */
static void fonts(void)
{
    char *s=buf;
    int found=0;
    while ((s=strstr(s,"static const uint8_t alpha_"))) {
        char *start=strstr(s,"[] = {");
        if (!start || start>strchr(s,'\n')) fail("font declaration",s);
        char *p=start+6;
        unsigned count=0;
        while (*p && *p!='}') {
            if (*p>='0' && *p<='9') {
                count++;
                do p++; while (*p>='0' && *p<='9');
            } else if (*p && strchr(", \n\t\r",*p)) p++;
            else fail("font byte",s);
        }
        if (!*p || !count) fail("font table",s);
        char *size=fmt("%u",count);
        size_t n=strlen(size);
        if (strlen(buf)+n>=FILE_LIMIT) fail("font size",s);
        memmove(start+1+n,start+1,strlen(start+1)+1);
        memcpy(start+1,size,n);
        s=p+n;
        found++;
    }
    if (!found) fail("missing font tables","render");
}

static const char *group;
static void runtime_file(const char *path)
{
    if (!ends(path,".c") && !ends(path,".inc") && !ends(path,".S") && !ends(path,".h")) return;
    if (!strcmp(group,"lib") && (ends(path,"/desk_render.c") || ends(path,"/desk_font.c"))) return;
    char *dst=fmt("bootstrap/%s/%s",group,leaf(path));
    readall(source(path),buf,FILE_LIMIT);
    if (system_gcc) { put(dst,buf); return; }
    if (ends(path,"/desk_font.c") || ends(path,"/desk_font_2x.inc")) fonts();
    prefix(dst,ends(path,".c")?"#include \"compat.h\"\n":"");
}

/* Build the small command-line runtime from the same sorted batches as
 * libc. A mixed batch may contain package or desktop code. Recompile only
 * its selected units rather than pulling their neighbours into init. */
static const char *base_objects="../bootstrap/crt.o";

static int base_unit(const char *path)
{
    const char *name=leaf(path);
    return starts(name,"posix_") || !strcmp(name,"mem.c") || !strcmp(name,"sys.c") ||
        !strcmp(name,"signal_runtime.c") || !strcmp(name,"newlib_syscalls.c") || !strcmp(name,"mouse.c");
}

static void base_group(const char *object,char **files,int n)
{
    int whole=1;
    for (int i=0;i<n;i++) if (!base_unit(files[i])) whole=0;
    if (whole) base_objects=fmt("%s ../bootstrap/%s",base_objects,object);
    else for (int i=0;i<n;i++) if (base_unit(files[i]))
        base_objects=fmt("%s ../%s",base_objects,files[i]);
}

#define SEED "\t$(CC_PREFIX)cc -I../include "
static void bootstrap_group(struct list *mk, const char *target, const char *dir)
{
    char *files[128];
    int n=units(files,128,fmt("bootstrap/%s/",dir),".c");
    if (!n) fail("missing runtime",dir);
    add(mk,"build-%s:\n",target);
    for (int i=0;i<n;i+=7) {
        const char *object=fmt("%s%s.o",target,n>7?fmt("%d",i/7):"");
        int count=n-i<7?n-i:7;
        if (!strcmp(target,"libc")) base_group(object,files+i,count);
        add(mk,SEED "-I. -r -o %s",object);
        for (int j=i;j<i+count;j++) add(mk," %s",files[j]+10);
        add(mk,"\n");
    }
    if (n>7) {
        add(mk,SEED "-r -o %s.o",target);
        for (int j=0;j<n;j+=7) add(mk," %s%d.o",target,j/7);
        add(mk,"\n");
    }
}

static void library(struct list *mk, const char *lib, const char *groups)
{
    char *objs[256],*steps[300];
    int n=0,k=0;
    WORDS(g,groups) {
        char *files[128];
        int m=units(files,128,fmt("bootstrap/%s/",g),".c");
        if (m+n>256) fail("library too large",lib);
        for (int j=0;j<m;j++) {
            char *stem=fmt("%s",leaf(files[j]));
            *strrchr(stem,'.')=0;
            objs[n]=fmt("%c_%s.o",*g,stem);
            steps[k++]=fmt("$(CC) -I../bootstrap -c -o %s ../%s",objs[n++],files[j]);
        }
    }
    for (int i=0;i<n;i+=7) {
        char *s=fmt("$(AR) rcs lib%s.a",lib);
        for (int j=i;j<i+7 && j<n;j++) s=fmt("%s %s",s,objs[j]);
        steps[k++]=s;
    }
    steps[k++]=fmt("%s lib%s.a",system_gcc ? "/fat/bin/ranlib" : "../ar/ranlib",lib);
    for (int i=0;i<k;i++) {
        if (!(i%24)) add(mk,"build-%s-%d:%s\n",lib,i,i?fmt(" build-%s-%d",lib,i-24):"");
        if (strlen(steps[i])>219) fail("make command too long",steps[i]);
        add(mk,"\t%s\n",steps[i]);
    }
    add(mk,"lib%s: build-%s-%d\n",lib,lib,((k-1)/24)*24);
}

static void prepare_runtime(void)
{
    WORDS(p,"userspace/lib/include shared/include userspace/widgets/include") walk(p,1,header);
    copy("userspace/lib/crt0.S","bootstrap/crt0.S");
    copy("tools/selfhost/workcc.c","bootstrap/workcc.c");
    copy(PORT "tinycc/bootstrap/abi.S","bootstrap/abi.S");
    copy(PORT "tinycc/bootstrap/compat.h","bootstrap/compat.h");
    group="lib"; walk("userspace/lib/src",0,runtime_file);
    group="desktop"; walk("userspace/desktop_runtime",0,runtime_file);
    group="render"; walk("userspace/widgets/render",0,runtime_file);
    group="widgets"; walk("userspace/widgets/src",0,runtime_file);

    struct list mk={0},libs={0};
    add(&mk,"# Generated source lists for SrvrOS make.\nall: compiler\nbuild-crt:\n"
        SEED "-I. -r -o crt.o crt0.S abi.S lib/setjmp.S lib/signal_info_trampoline.S tinycc/va_list.c tinycc/libtcc1.c\n");
    bootstrap_group(&mk,"libc","lib");
    WORDS(g,"desktop render widgets") bootstrap_group(&mk,g,g);
    add(&mk,"runtime: build-crt build-libc build-desktop build-render build-widgets\n"
        SEED "-r -o runtime.o crt.o libc.o desktop.o render.o widgets.o\ncompiler: runtime\n"
        SEED "-DSRVROS_BOOTSTRAP -c -o driver.o tinycc/cc.c\n");
    const char *cc=TCC_UNITS "x86_64-gen x86_64-link i386-asm tccasm";
    WORDS(p,cc) add(&mk,SEED "-c -o tinycc/%s.o tinycc/%s.c\n",p,p);
    add(&mk,SEED "-r -o libtcc.o");
    WORDS(p,cc) add(&mk," tinycc/%s.o",p);
    add(&mk,"\n" SEED "-nostdlib -o cc driver.o libtcc.o runtime.o\n\t./cc --version\n");
    put("bootstrap/Makefile",mk.data);
    /* These archives also serve the onboard TinyCC linker. Keep the
     * zero-initialized TLS template in .tbss and use the sibling loader
     * that does not depend on the host SDK's C++ destructor runtime. */
    if (system_gcc) add(&libs,"CC = " CC " -fno-function-sections -fno-data-sections "
        "-DSRVROS_BOOTSTRAP_LOADER\nAR = /fat/bin/ar\nall: libc libsrvrui\n");
    else add(&libs,"CC = ../bootstrap/seedcc\nAR = ../ar/ar\nall: libc libsrvrui\n");
    library(&libs,"c","lib");
    library(&libs,"srvrui","desktop render widgets");
    put("lib/Makefile",libs.data);
}
