/* Live kernel development in /build/sdk/kernel. The compiler and include
 * search paths are fixed for the session. Use content, not exFAT timestamps.
 * A missing or incomplete receipt always triggers a fresh compilation. */
#include <srvros/sha256.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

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
    if (!append(&hash,"/out/srvros-work/incremental.c") ||
        !append(&hash,"/fat/bin/cc") || !append(&hash,source)) return 0;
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

static int build(const char *source, unsigned id)
{
    char obj[48],dep[48],receipt[48];
    snprintf(obj,sizeof obj,"obj/k%u.o",id);
    snprintf(dep,sizeof dep,"obj/k%u.d",id);
    snprintf(receipt,sizeof receipt,"obj/k%u.sum",id);
    uint8_t old[32],sum[32];
    FILE *f=fopen(receipt,"rb");
    if (f) {
        int valid=fread(old,1,sizeof old,f)==sizeof old && fgetc(f)==EOF && !ferror(f);
        if (fclose(f)) return -1;
        if (valid && signature(source,obj,dep,sum) && !memcmp(old,sum,sizeof old)) return 0;
        if (unlink(receipt)) return -1;
    }
    char *args[]={"/fat/bin/cc","-DSRVROS_SELFHOST","-mno-sse","-I.","-Ishared/include",
        "-Ikernel/include","-Iports/upstream/uacpi/include","-MD","-MF",dep,
        "-c","-o",obj,(char *)source,NULL};
    pid_t pid;
    int status;
    printf("CC %s\n",source);
    fflush(stdout);
    if (posix_spawn(&pid,args[0],NULL,NULL,args,environ) ||
        waitpid(pid,&status,0)!=pid || status || !signature(source,obj,dep,sum)) return -1;
    f=fopen(receipt,"wb");
    if (!f || fwrite(sum,1,sizeof sum,f)!=sizeof sum || fclose(f)) return -1;
    return 1;
}

int main(void)
{
    FILE *in=fopen("sources","r");
    if (!in) return 1;
    unsigned total=0, changed=0;
    char source[160];
    while (fgets(source,sizeof source,in)) {
        char *end=strchr(source,'\n');
        if (!end || end==source || total>=384) return 1;
        *end=0;
        int result=build(source,total++);
        if (result<0) {
            fprintf(stderr,"incremental build failed for %s\n",source);
            return 1;
        }
        changed+=result;
    }
    if (!total || ferror(in) || fclose(in)) return 1;
    printf("kernel compiled=%u reused=%u\n",changed,total-changed);
    return 0;
}
