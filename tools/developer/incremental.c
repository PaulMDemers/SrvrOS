/* Live kernel development in /build/sdk/kernel. The compiler and include
 * search paths are fixed for the session. Use content, not exFAT timestamps.
 * A missing or incomplete receipt always triggers a fresh compilation. */
#include <srvros/sha256.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef HOME_DIR
#define HOME_DIR "/out/srvros-work"
#endif
#ifndef COMPILER
#define COMPILER "/fat/bin/cc"
#endif

extern char **environ;
static char line[32768];
static unsigned char block[32768];
static unsigned char digest[2048][32];
static char paths[2048][256];
static unsigned used;

static int append(struct sha256_state *state, const char *path)
{
    unsigned i;
    for (i=0; i<used; i++) if (!strcmp(paths[i],path)) break;
    if (i==used) {
        if (i>=2048 || strlen(path)>=sizeof(paths[i])) return 0;
        FILE *f=fopen(path,"rb");
        if (!f) return 0;
        struct sha256_state file;
        sha256_start(&file);
        size_t n;
        while ((n=fread(block,1,sizeof block,f))) sha256_append(&file,block,n);
        int bad=ferror(f);
        if (fclose(f) || bad) return 0;
        sha256_finish(&file,digest[i]);
        strcpy(paths[used++],path);
    }
    sha256_append(state,(const uint8_t *)path,strlen(path)+1);
    sha256_append(state,digest[i],32);
    return 1;
}

/* TinyCC emits one rule per object. The source stager rejects whitespace in
 * names. Refuse any other make syntax, including escapes and continuations. */
static int signature(const char *source, const char *obj, const char *dep, uint8_t sum[32])
{
    FILE *f=fopen(dep,"r");
    if (!f) return 0;
    int ok=fgets(line,sizeof line,f) && strchr(line,'\n') && fgetc(f)==EOF && !ferror(f);
    if (fclose(f) || !ok || strpbrk(line,"\\$#\r\t")) return 0;
    size_t n=strlen(obj);
    if (strncmp(line,obj,n) || line[n]!=':' || line[n+1]!=' ') return 0;
    struct sha256_state hash;
    sha256_start(&hash);
    sha256_append(&hash,(const uint8_t *)line,strlen(line));
    if (!append(&hash,HOME_DIR "/incremental.c") ||
        !append(&hash,COMPILER) || !append(&hash,source)) return 0;
    char *state=NULL, *p=strtok_r(line+n+2," \n",&state);
    if (!p) return 0;
    for (;p;p=strtok_r(NULL," \n",&state)) if (!append(&hash,p)) return 0;
    /* Read the object last so a changed prerequisite cannot mask a missing
     * or independently rebuilt output. Never reuse an old output hash. */
    unsigned saved=used;
    if (!append(&hash,obj)) return 0;
    used=saved;
    sha256_finish(&hash,sum);
    return 1;
}

/* One file on exFAT, one entry per manifest index. The x86-64 format
 * stores no output paths. Check the entire snapshot before extracting
 * any files, then check individual receipts against the live SDK. */
#define MAX_UNITS 384
#define MAX_CACHE (32u * 1024 * 1024)
#define MAX_OBJECT (16u * 1024 * 1024)
#define CACHE HOME_DIR "/kernel.cache"
#define STAMP "obj/cache.sum"

struct record {
    uint32_t dep, obj;
    uint8_t receipt[32];
};
struct index_table {
    char magic[8];
    uint32_t count;
    struct record units[MAX_UNITS];
};
struct unit {
    char source[160], obj[48], dep[48], receipt[48];
    uint8_t sum[32];
};
static struct unit units[MAX_UNITS];
static unsigned total;

static int transfer(int fd, uint8_t *data, size_t size, int writing)
{
    while (size) {
        size_t chunk=size>32768 ? 32768 : size;
        ssize_t n=writing ? write(fd,data,chunk) : read(fd,data,chunk);
        if (n<=0) return 0;
        data+=n;
        size-=n;
    }
    return 1;
}

static size_t load(const char *path, uint8_t *data, size_t capacity)
{
    int fd=open(path,O_RDONLY);
    if (fd<0) return 0;
    struct stat st;
    int ok=!fstat(fd,&st) && st.st_size>0 && (size_t)st.st_size<=capacity &&
           transfer(fd,data,st.st_size,0);
    if (close(fd) || !ok) return 0;
    return st.st_size;
}

static int store(const char *path, uint8_t *data, size_t size)
{
    int fd=open(path,O_CREAT|O_TRUNC|O_WRONLY,0600);
    if (fd<0) return 0;
    int ok=transfer(fd,data,size,1);
    return !close(fd) && ok;
}

static int restore(uint8_t *data)
{
    size_t size=load(CACHE,data,MAX_CACHE);
    struct index_table *index=(struct index_table *)data;
    if (size<sizeof *index+32 || memcmp(index->magic,"SRVRKC01",8) ||
        index->count!=total) return 0;
    size-=32;
    uint8_t digest[32];
    sha256_digest(data,size,digest);
    if (memcmp(data+size,digest,32)) return 0;
    size_t pos=sizeof *index;
    for (unsigned i=0;i<total;i++) {
        struct record *r=&index->units[i];
        if (!r->dep || r->dep>=sizeof line || !r->obj || r->obj>MAX_OBJECT ||
            r->dep+r->obj>size-pos) return 0;
        pos+=r->dep+r->obj;
    }
    if (pos!=size) return 0;
    pos=sizeof *index;
    for (unsigned i=0;i<total;i++) {
        struct record *r=&index->units[i];
        struct unit *u=&units[i];
        if (!store(u->dep,data+pos,r->dep) || !store(u->obj,data+pos+r->dep,r->obj) ||
            !store(u->receipt,r->receipt,32)) return 0;
        pos+=r->dep+r->obj;
    }
    return 1;
}

static int save(uint8_t *data)
{
    struct index_table *index=(struct index_table *)data;
    memset(index,0,sizeof *index);
    memcpy(index->magic,"SRVRKC01",8);
    index->count=total;
    size_t pos=sizeof *index;
    for (unsigned i=0;i<total;i++) {
        struct unit *u=&units[i];
        struct record *r=&index->units[i];
        memcpy(r->receipt,u->sum,32);
        r->dep=load(u->dep,data+pos,MAX_CACHE-32-pos);
        if (!r->dep || r->dep>=sizeof line) return 0;
        pos+=r->dep;
        r->obj=load(u->obj,data+pos,MAX_CACHE-32-pos);
        if (!r->obj || r->obj>MAX_OBJECT) return 0;
        pos+=r->obj;
    }
    sha256_digest(data,pos,data+pos);
    char tmp[]=CACHE ".XXXXXX";
    int fd=mkstemp(tmp);
    if (fd<0) return 0;
    int ok=transfer(fd,data,pos+32,1) && !fsync(fd);
    if (close(fd) || !ok || rename(tmp,CACHE)) {
        unlink(tmp);
        return 0;
    }
    return 1;
}

static int launch(char **args)
{
    pid_t pid;
    int status;
    fflush(stdout);
    return !posix_spawn(&pid,args[0],NULL,NULL,args,environ) &&
           waitpid(pid,&status,0)==pid && status==0;
}

static int build(struct unit *u, int clean)
{
    uint8_t old[32];
    if (!clean && load(u->receipt,old,sizeof old)==sizeof old &&
        signature(u->source,u->obj,u->dep,u->sum) && !memcmp(old,u->sum,32)) return 0;
    if ((!access(u->receipt,F_OK) && unlink(u->receipt)) ||
        (!access(u->dep,F_OK) && unlink(u->dep)) ||
        (!access(u->obj,F_OK) && unlink(u->obj))) return -1;
    char *args[]={COMPILER,"-DSRVROS_SELFHOST","-mno-sse","-I.","-Ishared/include",
        "-Ikernel/include","-Iports/upstream/uacpi/include","-MD","-MF",u->dep,
        "-c","-o",u->obj,u->source,NULL};
    printf("CC %s\n",u->source);
    if (!launch(args) || !signature(u->source,u->obj,u->dep,u->sum) ||
        !store(u->receipt,u->sum,32)) return -1;
    return 1;
}

static int manifest(void)
{
    FILE *in=fopen("sources","r");
    if (!in) return 0;
    char source[160];
    while (fgets(source,sizeof source,in)) {
        char *end=strchr(source,'\n');
        if (!end || end==source || total>=MAX_UNITS) {
            fclose(in);
            return 0;
        }
        *end=0;
        struct unit *u=&units[total];
        strcpy(u->source,source);
        snprintf(u->obj,sizeof u->obj,"obj/k%u.o",total);
        snprintf(u->dep,sizeof u->dep,"obj/k%u.d",total);
        snprintf(u->receipt,sizeof u->receipt,"obj/k%u.sum",total++);
    }
    int ok=total && !ferror(in);
    return !fclose(in) && ok;
}

static int snapshot(int writing)
{
    uint8_t *data=mmap(NULL,MAX_CACHE,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if (data==MAP_FAILED) return 0;
    int ok=writing ? save(data) : restore(data);
    munmap(data,MAX_CACHE);
    return ok;
}

int main(int argc, char **argv)
{
    int clean=argc==2 && !strcmp(argv[1],"clean");
    if (argc!=1 && !clean) return 2;
    if (!manifest()) return 1;
    int restored=0;
    if (!clean && access(units[0].receipt,F_OK) && !access(CACHE,F_OK)) {
        unlink(STAMP);
        restored=snapshot(0);
        puts(restored ? "kernel cache restored" : "kernel cache ignored");
    }
    struct sha256_state hash;
    sha256_start(&hash);
    unsigned changed=0;
    for (unsigned i=0;i<total;i++) {
        int result=build(&units[i],clean);
        if (result<0) {
            fprintf(stderr,"incremental build failed for %s\n",units[i].source);
            return 1;
        }
        changed+=result;
        sha256_append(&hash,units[i].sum,32);
    }
    printf("kernel compiled=%u reused=%u\n",changed,total-changed);
    char *args[]={"./kbuild","link",NULL};
    if (!launch(args)) return 1;

    /* Remember the last published set in RAM. A failed link or cache
     * write must still be retried on a subsequent all-hit build. */
    uint8_t key[32],previous[32];
    sha256_finish(&hash,key);
    if (!changed && restored) {
        store(STAMP,key,32);
    } else if (clean || access(CACHE,F_OK) || load(STAMP,previous,32)!=32 ||
               memcmp(previous,key,32)) {
        if (snapshot(1)) {
            store(STAMP,key,32);
            puts("kernel cache saved");
        } else {
            fprintf(stderr,"kernel cache save failed; keeping RAM outputs\n");
        }
    }
    return 0;
}
