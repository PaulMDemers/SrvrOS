/* Only unpack named regular files from the digest-pinned release tarballs.
 * No paths from an archive are ever used to create links or special files. */
static char *tar;
static struct member {
    const char *name;
    char *data;
    size_t size;
} members[6000];
static unsigned entries;

static void check_digest(const char *path, const void *data, size_t n, const char *expected)
{
    unsigned char hash[32];
    char hex[65];
    sha256_digest(data,n,hash);
    for (int i=0; i<32; i++) snprintf(hex+2*i,3,"%02x",(unsigned)hash[i]);
    if (strcmp(hex,expected)) fail("wrong SHA-256",path);
}

static void unpack(const char *file, const char *digest)
{
    static char *packed;
    if (!tar) {
        tar=space(56*MB);
        packed=space(10*MB);
    }
    printf("Unpacking %s\n",file);
    unsigned n=readall(source(fmt(UP "%s",file)),packed,10*MB);
    check_digest(file,packed,n,digest);
    unsigned size=56*MB;
    if (ends(file,".bz2")) {
        if (BZ2_bzBuffToBuffDecompress(tar,&size,packed,n,0,0)!=BZ_OK)
            fail("bzip2",file);
    } else if (ends(file,".xz")) {
        xz_crc32_init();
        xz_crc64_init();
        struct xz_dec *d=xz_dec_init(XZ_SINGLE,0);
        struct xz_buf b={(void *)packed,0,n,(void *)tar,0,size};
        if (!d || xz_dec_run(d,&b)!=XZ_STREAM_END || b.in_pos!=n) fail("xz",file);
        xz_dec_end(d);
        size=b.out_pos;
    } else {
        z_stream z={0};
        z.next_in=(void *)packed;
        z.avail_in=n;
        z.next_out=(void *)tar;
        z.avail_out=size;
        if (inflateInit2(&z,31)!=Z_OK || inflate(&z,Z_FINISH)!=Z_STREAM_END ||
            z.avail_in || inflateEnd(&z)!=Z_OK) fail("gzip",file);
        size=z.total_out;
    }
    entries=0;
    for (unsigned off=0; off+512<=size && tar[off];) {
        char *h=tar+off;
        unsigned long len=strtoul(h+124,NULL,8);
        off+=512;
        if (len>size-off) fail("tar size",file);
        if (h[156]=='0' || !h[156]) {
            char name[257];
            size_t base=0;
            if (h[345] && !memcmp(h+257,"ustar",5)) {
                memcpy(name,h+345,155);
                name[155]=0;
                base=strlen(name);
                name[base++]='/';
            }
            memcpy(name+base,h,100);
            name[base+100]=0;
            char *p=strchr(name,'/');
            if (!p || *name=='/' || starts(name,"../") || strstr(name,"/../") ||
                ends(name,"/..") || entries==COUNT(members)) fail("tar member",name);
            struct member *m=&members[entries++];
            m->name=fmt("%s",p+1);
            m->data=tar+off;
            m->size=len;
        }
        off+=(len+511)&~511UL;
    }
    if (!entries) fail("empty tar",file);
}

static void extract(const char *path, const char *dst)
{
    for (unsigned i=0; i<entries; i++) if (!strcmp(path,members[i].name)) {
        save(dst,members[i].data,members[i].size);
        return;
    }
    fail("archive input missing",path);
}

static const char *nextline(const char *p)
{
    const char *end=strchr(p,'\n');
    if (!end) fail("truncated patch",p);
    return end+1;
}

static const char *patch_target(const char *root, const char *path)
{
    if (!strcmp(root,"bios/")) {
        if (starts(path,"common/")) path+=7;
        else if (!strcmp(path,"tools/limlzpack.c")) return "i386/limlzpack.c";
        else if (!strcmp(path,"stage1/cd/bootsect.asm")) return "bios/bootsect.asm";
        if (starts(path,"./")) path+=2;
    }
    return fmt("%s%s",root,path);
}

/* Ports carry ordinary unified diffs, including repeated file sections.
 * Require exact old text at the specified line, without patch fuzz. */
static void apply_patch(const char *file, const char *root)
{
    const char *p=text(file);
    while (*p) {
        if (!starts(p,"--- a/")) fail("bad patch",file);
        p=nextline(p);
        if (!starts(p,"+++ b/")) fail("bad patch target",file);
        const char *end=nextline(p);
        char path[256];
        size_t len=end-p-7;
        if (!len || len>=sizeof(path)) fail("bad patch name",file);
        memcpy(path,p+6,len);
        path[len]=0;
        const char *dst=patch_target(root,path);
        if (!known(dst)) fail("missing patch target",dst);
        readall(dst,buf,FILE_LIMIT);
        p=end;
        unsigned line=1;
        char *s=buf, *w=scratch;
        if (!starts(p,"@@ -")) fail("missing hunk",dst);
        while (starts(p,"@@ -")) {
            unsigned at=strtoul(p+4,NULL,10);
            if (at<line) fail("overlapping patch",dst);
            p=nextline(p);
            while (line<at) {
                size_t n=nextline(s)-s;
                if (w+n>=scratch+FILE_LIMIT) fail("patch overflow",dst);
                memcpy(w,s,n);
                w+=n; s+=n; line++;
            }
            while (*p && !starts(p,"@@ ") && !starts(p,"--- ")) {
                char op=*p++;
                if (op!=' ' && op!='-' && op!='+') fail("bad patch line",dst);
                size_t n=nextline(p)-p;
                if (op!='+') {
                    if (strncmp(p,s,n)) {
                        fprintf(stderr,"Mismatch at line %u\n",line);
                        fail("patch context",dst);
                    }
                    s+=n; line++;
                }
                if (op!='-') {
                    if (w+n>=scratch+FILE_LIMIT) fail("patch overflow",dst);
                    memcpy(w,p,n);
                    w+=n;
                }
                p+=n;
            }
        }
        if (w+strlen(s)>=scratch+FILE_LIMIT) fail("patch overflow",dst);
        strcpy(w,s);
        put(dst,scratch);
    }
}
