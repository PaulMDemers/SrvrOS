/* Keep the network port in sync with ports/srvros/{git,curl,mbedtls}.
 * Bound compiler batches and archive updates to fit the live shell. */
#define GIT "system/git/"
#define CURL "system/curl/"
#ifdef SRVRPORTS_GIT
#define NETCC "/build/portkit-bin/cc"
#define NETAR "/fat/bin/ar"
#define GIT_RUNTIME " /build/devkit-alloc.o /build/devkit-stdio.o"
#else
#define NETCC "/build/sdk/net/cc"
#define NETAR "/build/sdk/ar/ar"
#define GIT_RUNTIME ""
#endif
#include "git-lists.h"

static void archive_units(struct list *script,const char *lib,const char *prefix,int start,int end,int step)
{
    for (int i=start;i<end;) {
        add(script,NETAR " rcs lib%s.a",lib);
        for (int j=0;j<12 && i<end;j++,i+=step) add(script," %s%d.o",prefix,i);
        add(script,"\n");
    }
}

static void prepare_curl(void)
{
    unpack("curl/curl-8.24.0.tar.xz","fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174");
    extract("COPYING",CURL "COPYING");
    for (unsigned i=0;i<entries;i++) {
        struct member *m=&members[i];
        int library_header=ends(m->name,".h") &&
            (starts(m->name,"include/curl/") || starts(m->name,"lib/"));
        int command_input=starts(m->name,"src/") && (ends(m->name,".c") || ends(m->name,".h")) &&
            strcmp(m->name,"src/curlinfo.c") && strcmp(m->name,"src/tool_hugehelp.c");
        if (library_header || command_input)
            save(fmt(CURL "%s",m->name),m->data,m->size);
    }
    struct list script={0};
    add(&script,"set -e");
    int n=0;
    WORDS(unit,text(PORT "curl/units.txt")) {
        extract(fmt("lib/%s",unit),fmt(CURL "lib/%s",unit));
        if (!(n%6)) add(&script,"\n" NETCC " -DHAVE_CONFIG_H -DBUILDING_LIBCURL -DCURL_STATICLIB"
                        " -Iinclude -Ilib -I../mbedtls/include -r -o curl%d.o",n);
        add(&script," lib/%s",unit);
        n++;
    }
    add(&script,"\n");
    archive_units(&script,"curl","curl",0,n,6);
    add(&script,"echo LIBCURL_OK\n");
    put(CURL "build.sh",script.data);
    apply_patch(PORT "curl/srvros.patch",CURL);
    copy(PORT "curl/curl_config.h",CURL "lib/curl_config.h");
    copy(PORT "curl/cli/main.c",CURL "main.c");
    copy(PORT "curl/cli/build.sh",CURL "cli.sh");
}

static void git_zlib(const char *path)
{
    if (ends(path,".h") || !strcmp(leaf(path),"LICENSE"))
        copy(path,fmt(GIT "zlib/%s",leaf(path)));
}

static int git_groups(struct list *script,const char *src,int n,const char *dst,int batch)
{
    int count=0;
    for (int i=0;i<n;i++) {
        if (!(i%batch)) add(script,"$cc -r -o %s%d.o",dst,count++);
        add(script," %s%d.o",src,i);
        if ((i+1)%batch==0 || i+1==n) add(script,"\n");
    }
    return count;
}

static void prepare_git(void)
{
    unpack("git/git-2.56.1.tar.xz","f0b0bf89264b9bd2e1c640363e7529643989da76281600473c50745cd34a607f");
    git_commands();
    git_names(1);
    git_names(0);
    extract("version-def.h.in",GIT "version-def.h");
    edit(GIT "version-def.h","@GIT_VERSION@","2.56.1.srvros");
    edit(GIT "version-def.h","@GIT_USER_AGENT@","git/2.56.1.srvros");
    edit(GIT "version-def.h","@GIT_BUILT_FROM_COMMIT@","");
    WORDS(p,"COPYING sha1dc/LICENSE.txt compat/regex/regcomp.c compat/regex/regex_internal.c compat/regex/regexec.c")
        extract(p,fmt(GIT "%s",p));

    struct list sources={0},script={0};
    add(&sources,"git\ncommon-main\n");
    WORDS(cmd,"add apply blame branch cat-file checkout commit config diff diff-files diff-index diff-tree "
          "fmt-merge-msg grep hash-object log ls-files ls-tree merge merge-base merge-file merge-recursive "
          "mv notes stripspace read-tree reset rev-list rev-parse rm shortlog show-ref tag update-index "
          "update-ref write-tree init-db pack-objects index-pack")
        add(&sources,"builtin/%s\n",cmd);
    WORDS(unit,"compat/basename compat/strlcpy compat/qsort_s compat/strcasestr compat/regex/regex "
          "sha1dc_git sha1dc/sha1 sha1dc/ubc_check sha256/block/sha256")
        add(&sources,"%s\n",unit);
    LINES(line,git_text("Makefile")) {
        if (!starts(line,"LIB_OBJS += ") || !ends(line,".o")) continue;
        line[strlen(line)-2]=0;
        add(&sources,"%s\n",line+12);
    }
    add(&sources,"compat/stub/procinfo\n");
    for (unsigned i=0;i<entries;i++) {
        struct member *m=&members[i];
        if (!ends(m->name,".h")) continue;
        const char *slash=strchr(m->name,'/');
        if (slash) {
            char dir[128]="\n";
            size_t n=slash-m->name+1;
            if (n>=sizeof(dir)-1) fail("Git directory",m->name);
            memcpy(dir+1,m->name,n);
            if (!strstr(sources.data,dir)) continue;
        }
        save(fmt(GIT "%s",m->name),m->data,m->size);
    }
    WORDS(unit,sources.data) extract(fmt("%s.c",unit),fmt(GIT "%s.c",unit));
    apply_patch(NATIVE "git.patch",GIT);
    copy(PORT "git/modern.h",GIT "srvr-config.h");
    copy(PORT "git/srvr-https.h",GIT "srvr-https.h");
    copy(PORT "git/srvr-https.c",GIT "srvr-https.c");
    edit(GIT "srvr-https.c","/devkit/sdk/certs.pem","/etc/ssl/certs/ca-certificates.crt");
    add(&sources,"srvr-https\n");

    add(&script,"set -e\ncc=" NETCC "\nar=" NETAR "\n");
    int units=0,objects=0;
    char *args="";
    WORDS(unit,sources.data) {
        int https=!strcmp(unit,"srvr-https");
        args=fmt("%s %s.c",args,unit);
        if (++units%5==0 || https) {
            add(&script,"$cc -I. -Izlib%s -r -o git%d.o%s\n",https?" -I../curl/include":"",objects++,args);
            args="";
        }
    }
    walk(UP "zlib",0,git_zlib);
    WORDS(z,"adler32 crc32 deflate inffast inflate inftrees trees zutil compress uncompr") {
        copy(fmt(UP "zlib/%s.c",z),fmt(GIT "zlib/%s.c",z));
        add(&script,"$cc -Izlib -c -o zlib/%s.o zlib/%s.c\n",z,z);
        args=fmt("%s zlib/%s.o",args,z);
    }
    add(&script,"$ar rcs libz.a%s\n",args);
    int groups=git_groups(&script,"git",objects,"group",9);
    int combined=git_groups(&script,"group",groups,"combined",7);
    add(&script,"$cc -o git");
    for (int i=0;i<combined;i++) add(&script," combined%d.o",i);
    add(&script," ../curl/libcurl.a ../mbedtls/libmbedtls.a ../mbedtls/libmbedx509.a "
        "../mbedtls/libmbedcrypto.a libz.a" GIT_RUNTIME "\n./git --version\n");
    put(GIT "build.sh",script.data);
}

static void prepare_network(void)
{
    copy("tools/selfhost/network.sh","net/build.sh");
    copy("tools/devkit/heap.inc","net/devkit_heap.inc");
    copy("tools/devkit/lock.h","net/devkit_lock.h");
    clone_file("bootstrap/lib/posix_file.c","net/posix_file.c");
    edit("net/posix_file.c","/devkit/.null-","/fat/tmp/.null-");
    readall(TCC "cc.c",buf,FILE_LIMIT);
    prefix("net/driver.c","#define SDK \"/build/sdk\"\n#define SRVROS_ARCHIVES\n#define SRVROS_DEVKIT\n");
    for (int i=0;i<2;i++) edit("net/driver.c","SDK \"/lib/libc.a\"","SDK \"/net/libc.a\"");
    prepare_curl();
    prepare_git();
}
