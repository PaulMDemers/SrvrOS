/* Construct build.c command records and the live-system installation map. */
#define TLS "system/mbedtls/"
#define REPO_FLAGS "-I../kernel -Iuserspace/localauth/vendor -I../kernel/kernel/include -I" UP "zlib -DSRVPKG_TLS -Imbedtls/include"
static struct list commands,files;
static const char *zparts;

static void system_file(const char *path)
{
    char *dst=fmt("system/%s",path);
    if (!ends(path,".c")) copy(path,dst);
    else {
        readall(source(path),buf,FILE_LIMIT);
        prefix(dst,"#include \"compat.h\"\n");
    }
}

static void system_headers(const char *p)
{
    if (ends(p,".h") || ends(p,".inc") || starts(leaf(p),"LICENSE") ||
        starts(leaf(p),"LICENCE")) system_file(p);
}

static void program_file(const char *p)
{
    if (ends(p,".c")) system_file(p);
}

static void resource(const char *p)
{
    if (ends(p,".json") || ends(p,".png")) system_file(p);
}

static void install(const char *src,const char *dst)
{
    if (strlen(src)+strlen(dst)+2>=512 || strpbrk(src," \t\n") || strpbrk(dst," \t\n"))
        fail("invalid install path",dst);
    add(&files,"%s %s\n",src,dst);
}

static void command(const char *flags,const char *dst,const char *args)
{
    char *line=fmt("%s%s-o %s %s",flags,*flags?" ":"",dst,args);
    int n=1;
    for (char *p=line;*p;p++) if (*p==' ') n++;
    if (strlen(line)>=1023 || n>61) fail("command too long",dst);
    add(&commands,"%s\n",line);
}

static char *groups(const char *name,const char *flags,const char **paths,int n)
{
    char *result="";
    for (int i=0;i<n;i+=5) {
        char *part=fmt("obj/%s%d.o",name,i/5);
        char *args="";
        for (int j=i;j<n && j<i+5;j++) args=fmt("%s%s%s",args,j>i?" ":"",paths[j]);
        command(*flags?fmt("%s -r",flags):"-r",part,args);
        result=fmt("%s%s%s",result,i?" ":"",part);
    }
    return result;
}

static char *tls_objects(void)
{
    unpack("mbedtls/mbedtls-3.6.8.tar.bz2","bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b");
    extract("LICENSE",TLS "LICENSE");
    const char *make=NULL;
    for (unsigned i=0;i<entries;i++) {
        struct member *m=&members[i];
        if (!strcmp(m->name,"library/Makefile")) {
            if (m->size>=FILE_LIMIT) fail("oversize",m->name);
            memcpy(buf,m->data,m->size);
            buf[m->size]=0;
            make=fmt("%s",buf);
        } else if (ends(m->name,".h") && (starts(m->name,"include/") || starts(m->name,"library/")))
            save(fmt(TLS "%s",m->name),m->data,m->size);
    }
    if (!make) fail("missing Makefile","mbedtls");
    const char *cfg=TLS "include/mbedtls/mbedtls_config.h";
    const char *profile=text(PORT "mbedtls/profile.h");
    readall(cfg,buf,FILE_LIMIT);
    put(cfg,fmt("%s\n%s",buf,profile));
    const char *paths[150];
    int n=0;
    struct list script={0};
    add(&script,"set -e\n");
    WORDS(section,"CRYPTO X509 TLS") {
        char *s=strstr(make,fmt("OBJS_%s=",section));
        if (!s) fail("Mbed TLS section",section);
        s=strchr(s,'=')+1;
        char *end=strchr(s,'#');
        if (!end) fail("Mbed TLS object list",section);
        char saved=*end;
        *end=0;
        int start=n;
        WORDS(p,s) {
            if (!ends(p,".o")) continue;
            p[strlen(p)-2]=0;
            int skip=0;
            WORDS(omit,"aesni aesce padlock ecjpake lmots lms nist_kw timing memory_buffer_alloc "
                 "psa_its_file psa_crypto_storage x509_create x509_csr x509write x509write_crt "
                 "x509write_csr ssl_tls12_server ssl_tls13_server net_sockets ssl_cache ssl_cookie ssl_ticket")
                if (!strcmp(p,omit)) skip=1;
            if (skip) continue;
            if (n>=149) fail("too many TLS units",p);
            char *path=fmt("library/%s.c",p);
            extract(path,fmt(TLS "%s",path));
            paths[n++]=fmt("mbedtls/%s",path);
        }
        *end=saved;
        if (n==start) fail("empty Mbed TLS section",section);
        if (!strcmp(section,"CRYPTO")) {
            copy(PORT "mbedtls/srvr_platform.c",TLS "library/srvr_platform.c");
            paths[n++]="mbedtls/library/srvr_platform.c";
        }
        const char *lib=!strcmp(section,"CRYPTO")?"mbedcrypto":!strcmp(section,"X509")?"mbedx509":"mbedtls";
        add(&script,"echo MBEDTLS_BUILD_%s\n",section);
        for (int i=start;i<n;i++)
            add(&script,NETCC " -Iinclude -Ilibrary -c -o m%d.o %s\n",i,paths[i]+8);
        archive_units(&script,lib,"m",start,n,1);
    }
    add(&script,"echo MBEDTLS_LIBS_OK\n");
    put(TLS "build.sh",script.data);
    return groups("tls","-Imbedtls/include -Imbedtls/library",paths,n);
}

static void trust(void)
{
    const char *bundle="initramfs/etc/ssl/certs/ca-certificates.crt";
    const char *notice=text("initramfs/etc/ssl/NOTICE");
    const char *digest=strstr(notice,"\nSHA-256\n");
    if (!digest || strlen(digest+9)!=65) fail("missing trust digest",bundle);
    char expected[65];
    memcpy(expected,digest+9,64);
    expected[64]=0;
    size_t n=readall(source(bundle),buf,FILE_LIMIT);
    check_digest(bundle,buf,n,expected);
    if (strstr(buf,"PRIVATE KEY") || !strstr(buf,"BEGIN CERTIFICATE")) fail("trust bundle",bundle);
    save(fmt("system/%s",bundle),buf,n);
    system_file("initramfs/etc/ssl/NOTICE");
    system_file("initramfs/etc/ssl/MPL-2.0.txt");
    WORDS(pin,"initramfs/etc/ssl/ca-update.conf initramfs/etc/srvpkg-system.pub initramfs/etc/srvpkg-system.conf") {
        struct stat st;
        if (!lstat(source(pin),&st) || errno != ENOENT)
            fail("policy-enabled build requires explicit review",pin);
    }
    put("system/ca-refresh.svc","command=/fat/bin/ca-refresh\nprocess=ca-refresh\n"
        "log=/fat/var/log/ca-refresh.log\nenabled=false\nrestart=always\nmax_log=16384\n");
    install("ca-refresh.svc","etc/services/ca-refresh.svc");
    put("system/system-update.svc","command=/fat/bin/system-update\nprocess=system-update\n"
        "log=/fat/var/log/system-update.log\nenabled=false\nrestart=always\nmax_log=16384\n");
    install("system-update.svc","etc/services/system-update.svc");
}

static const char *package_objects(const char **paths, int n)
{
    system_file("userspace/srvpkg/vendor/monocypher-ed25519.c");
    system_file("userspace/localauth/vendor/monocypher.c");
    walk("userspace/localauth/vendor",1,system_headers);
    paths[n++]="userspace/srvpkg/vendor/monocypher-ed25519.c";
    paths[n++]="userspace/localauth/vendor/monocypher.c";
    paths[n++]="../kernel/kernel/src/sha256.c";
    trust();
    char *objects=groups("repo",REPO_FLAGS,paths,n);
    char *extra=fmt("%s %s %s",zparts,objects,tls_objects());
    system_file("userspace/ca-refresh/main.c");
    command(REPO_FLAGS,"bin/ca-refresh",fmt("userspace/ca-refresh/main.c %s",extra));
    install("bin/ca-refresh","bin/ca-refresh");
    system_file("userspace/system-update/main.c");
    command(REPO_FLAGS,"bin/system-update",fmt("userspace/system-update/main.c %s",extra));
    install("bin/system-update","bin/system-update");
    return extra;
}

#include <cJSON.h>

static void bundles(const char *root,const char *program)
{
    const char *dir=fmt("%s/bundle",root);
    if (access(source(dir),F_OK)) return;
    walk(dir,0,resource);
    char *list[32];
    int n=units(list,32,fmt("system/%s/",dir),".json");
    for (int i=0;i<n;i++) {
        readall(list[i],buf,FILE_LIMIT);
        cJSON *app=cJSON_Parse(buf);
        const char *name=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(app,"name"));
        const char *entry=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(app,"entry"));
        if (!name || !entry || !starts(entry,"bin/") || strchr(entry+4,'/') ||
            strchr(name,'/') || strstr(entry,"..") || strstr(name,"..")) fail("bad bundle",list[i]);
        if (!strcmp(program,"desknet")) name="Network";
        if (!strcmp(program,"deskfind")) name="Find";
        char *dst=fmt("apps/%s.app/Contents/",name);
        install(list[i]+7,fmt("%smanifest.json",dst));
        install(fmt("bin/%s",program),fmt("%s%s",dst,entry));
        if (!strcmp(program,"desksketch")) {
            char *welcome=fmt("%s/welcome.txt",dir);
            system_file(welcome);
            install(welcome,fmt("%sresources/welcome.txt",dst));
        }
        cJSON_Delete(app);
    }
}

static void program(const char *name,int gui)
{
    const char *root=fmt("userspace/%s",name);
    if (access(source(root),F_OK)) root=fmt("userspace/apps/%s",name);
    walk(root,1,system_headers);
    walk(root,0,program_file);
    char *sources[64];
    const char *paths[68];
    int count=units(sources,64,fmt("system/%s/",root),".c"),n=0;
    const char *flags="",*extra="";
    for (int i=0;i<count;i++) {
        char *path=sources[i]+7;
        if (!strcmp(path,"userspace/apps/deskfind/worker.c")) {
            command("","bin/deskfind-worker",path);
            install("bin/deskfind-worker","bin/deskfind-worker");
        } else if (strcmp(path,"userspace/srvpkg/main.c") && strcmp(path,"userspace/srvpkg/review.c"))
            paths[n++]=path;
    }
    if (!strcmp(name,"httpget")) {
        paths[n++]="userspace/wifihttpprobe/http_exact.c";
        system_file(paths[n-1]);
    }
    if (!strcmp(name,"sh")) {
        flags="-I" UP "linenoise";
        paths[n++]=PORT "linenoise.c";
        system_file(paths[n-1]);
    }
    if (!strcmp(name,"deskd") || !strcmp(name,"deskprofiles") || !strcmp(name,"profile")) {
        flags="-I" UP "cjson";
        extra="obj/json.o";
    }
    if (!strcmp(name,"srvpkg")) {
        extra=package_objects(paths,n);
        flags=REPO_FLAGS;
        paths[0]="userspace/srvpkg/main.c";
        paths[1]="userspace/srvpkg/review.c";
        n=2;
    }
    if (!n) fail("empty program",name);
    const char *args=paths[0];
    if (n>1) {
        args=groups(name,flags,paths,n);
        flags="";
    }
    if (!gui && strcmp(name,"srvapp") && strcmp(name,"clear") && strcmp(name,"sh")) {
        flags=*flags?fmt("%s -nostdlib",flags):"-nostdlib";
        extra="obj/base.o";
    }
    char *bin=fmt("bin/%s",name);
    command(flags,bin,*extra?fmt("%s %s",args,extra):args);
    if (strcmp(name,"init")) install(bin,bin);
    bundles(root,name);
}

static void prepare_system(void)
{
    printf("Preparing userspace\n");
    WORDS(p,"Makefile build.c expr.h esp.h usb.h limine.conf mkiso.c volume.h")
        copy(fmt("tools/native_system/%s",p),fmt("system/%s",p));
    copy(PORT "tinycc/bootstrap/compat.h","system/compat.h");
    edit("system/compat.h","unsigned long keys[256];","unsigned long keys[256]; unsigned timing_lane;");
    readall("system/compat.h",buf,FILE_LIMIT);
    put("system/compat.h",fmt("%s\n#define __builtin_nanf(x) ((float)__builtin_nan(x))\n",buf));

    add(&commands,"-I../bootstrap -r -o obj/base.o ../bootstrap/crt.o");
    for (int i=3;i<=8;i++) add(&commands," ../bootstrap/libc%d.o",i);
    add(&commands," ../bootstrap/lib/mem.c ../bootstrap/lib/sys.c ../bootstrap/lib/signal_runtime.c\n");
    system_file(UP "stb/stb_image.h");
    walk("userspace/wifihttpprobe",1,system_headers);
    walk(UP "linenoise",1,system_headers);
    system_file("userspace/playwav/io_stress_volume.h");
    walk(UP "cjson",1,system_headers);
    system_file(UP "cjson/cJSON.c");
    command("-c","obj/json.o",UP "cjson/cJSON.c");
    walk(UP "zlib",0,system_headers);
    const char *z[6];
    int nz=0;
    WORDS(p,"adler32 crc32 inffast inflate inftrees zutil") {
        z[nz]=fmt(UP "zlib/%s.c",p);
        system_file(z[nz++]);
    }
    zparts=groups("z","",z,nz);
    WORDS(p,"init arp diff expr mktemp patch sh svscan webd uname ls cat echo pwd make cp mkdir rm mv cmp env printf "
          "basename chmod clear cut date dd df dirname du ed false find grep head host hostname "
          "httpget id ifconfig install kill more netstat ping ps readlink realpath "
          "route sed seq sleep sort stat tail tar tee touch tr true uniq uptime wc which whoami write xargs yes posixutils srvapp")
        program(p,0);
    WORDS(p,"profile imageworker shotworker playwav deskd deskclient deskfs deskio desktools deskterm deskview "
          "deskhelp deskclock desksketch desknet deskfind deskprofiles srvpkg") program(p,1);
    WORDS(p,"[ cksum comm file hexdump join ln nice nohup od paste split strings stty sum sync test time timeout tty")
        install("bin/posixutils",fmt("bin/%s",p));
    install("../uefi/COPYING","licenses/PicoEFI");
    install("../nasm/LICENSE","licenses/NASM");
    system_file("initramfs/README");
    system_file("initramfs/etc/motd");
    WORDS(p,"etc/init.sh etc/profile etc/resolv.conf etc/services/webd.svc www/index.html") {
        copy(fmt("tools/native_system/root/%s",p),fmt("system/%s",leaf(p)));
        install(leaf(p),p);
    }
    char *items[384];
    int n=units(items,384,"include/",".h");
    for (int i=0;i<n;i++) install(fmt("../%s",items[i]),fmt("sdk/%s",items[i]));
    WORDS(p,"cc as ld") install("../bootstrap/livecc",fmt("bin/%s",p));
    install("../ar/livear","bin/ar");
    install("../ar/liveranlib","bin/ranlib");
    install("../gmake/gmake","bin/gmake");
    install("../gmake/COPYING","licenses/GNU-Make");
    install("../bootstrap/crt.o","sdk/lib/crt.o");
    install("../lib/libc.a","sdk/lib/libc.a");
    install("../lib/libsrvrui.a","sdk/lib/libsrvrui.a");
    WORDS(p,"nm size readelf strip objcopy") install("../elftools/elftools",fmt("bin/%s",p));
    install("../elftools/objdump","bin/objdump");
    install("../COPYING","sdk/COPYING");
    install("LICENSE","licenses/Limine");
    walk("assets/wallpapers",1,resource);
    n=units(items,384,"system/assets/wallpapers/",".png");
    for (int i=0;i<n;i++) install(items[i]+7,items[i]+14);
    install("../kernel/LICENSE-limine-protocol","licenses/Limine-protocol");
    install("../kernel/" UP "uacpi/LICENSE","licenses/uACPI");
    install("userspace/localauth/vendor/LICENCE.md","licenses/Monocypher");
    install(UP "stb/stb_image.h","licenses/stb_image.h");
    system_file("userspace/lib/assets/fonts/LICENSE-DejaVu.txt");
    install("userspace/lib/assets/fonts/LICENSE-DejaVu.txt","licenses/DejaVu");
    copy("LICENSE","system/LICENSE-SrvrOS");
    install("LICENSE-SrvrOS","licenses/SrvrOS");
    install("mbedtls/LICENSE","licenses/mbedtls");
    WORDS(p,"cjson linenoise zlib") install(fmt(UP "%s/LICENSE",p),fmt("licenses/%s",p));
    install("git/git","bin/git");
    install("git/COPYING","licenses/Git");
    install("git/sha1dc/LICENSE.txt","licenses/sha1dc");
    install("curl/curl","bin/curl");
    install("curl/COPYING","licenses/curl");
    put("system/commands",commands.data);
    put("system/files",files.data);
}
