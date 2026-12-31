/* Portable profiles operate on provisioner-controlled homes or one slot owned
 * by the current account. Binding numbers are metadata. Recovery resumes a
 * journal-owned new home. Guest exFAT flushes are checked. Recovery assumes
 * a single writer and a filesystem that survives the interruption. */
#include <srvros/desktop_preferences.h>
#include <srvros/desktop_wallpaper.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <stdbool.h>
#ifdef SRVROS_PROFILE_HOST_TEST
#include <signal.h>
#endif
#include <srvros/profile_session.h>
#include <srvros/profile_limits.h>
#include <srvros/profile_preferences.h>
#ifndef SRVROS_PROFILE_HOST_TEST
#include <srvros/sys.h>
#endif
#include "cJSON.h"
#include "codec.h"
#include "memory.h"
#include "stream.h"
#define MAX_FILES 64
#define PATH_CAP 256
#define FORMAT "org.srvros.portable-profile"
#define ACCOUNT_SELECTION_FORMAT "srvros-account-selection-v1"
#define PENDING ".profile-import-pending"
#define SCRATCH ".profile-copy-temp"
static void fail(const char *why){fprintf(stderr,"profile: %s\n",why);exit(1);}
static void require(int yes,const char *why){if(!yes)fail(why);}
static struct {
    char destination[PATH_CAP];
    char alias[32];
    unsigned uid,gid;
} account_import;

static unsigned binding_limit(void) {
    return account_import.uid ? UINT32_MAX-1u : 2147483647u;
}
static void *allocate(size_t n){void *p=malloc(n);require(p!=NULL,"out of memory");return p;}
static void path_join(char out[PATH_CAP],const char *a,const char *b){int n=snprintf(out,PATH_CAP,"%s/%s",a,b);require(n>=0&&n<160,"expanded path exceeds guest limit");}
static int exists(const char *path){struct stat st;int r=lstat(path,&st);if(!r)return 1;require(errno==ENOENT,"cannot determine path state");return 0;}
static void parents(const char *path){char copy[PATH_CAP];require(strlen(path)<sizeof(copy),"path too long");strcpy(copy,path);for(char *p=copy+1;*p;p++)if(*p=='/'){*p=0;struct stat st;require(!lstat(copy,&st)&&S_ISDIR(st.st_mode),"non-directory or linked ancestor");*p='/';}}
static unsigned char *read_file(const char *path,size_t limit,size_t *length){
    parents(path);int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);require(fd>=0,"cannot open regular file");
    struct stat before,after;require(!fstat(fd,&before)&&S_ISREG(before.st_mode)&&before.st_nlink==1&&before.st_size>=0&&(uint64_t)before.st_size<=limit,"invalid file type, links or size");
    size_t n=(size_t)before.st_size,done=0;unsigned char *p=allocate(n+1);
    while(done<n){ssize_t r=read(fd,p+done,n-done);if(r<0&&errno==EINTR)continue;require(r>0,"incomplete file read");done+=(size_t)r;}
    unsigned char extra;require(read(fd,&extra,1)==0&&!fstat(fd,&after)&&after.st_size==before.st_size&&after.st_dev==before.st_dev&&after.st_ino==before.st_ino&&after.st_mtime==before.st_mtime,"file changed during read");require(!close(fd),"read close failed");p[n]=0;*length=n;return p;
}
static void flush_all(void){
#ifdef SRVROS_PROFILE_HOST_TEST
    /* Individual files/directories are fsynced below on the host. */
#else
    /* The account transaction uses the file, directory, and exFAT mutation
     * barriers above each publication step. Global sync remains privileged. */
    if(!account_import.uid)require(srv_sync()==0,"filesystem flush failed; retain journal and recover");
#endif
}
static void flush_dir(const char *path){int fd=open(path,O_RDONLY|O_DIRECTORY);require(fd>=0,"cannot open directory for flush");int r=fsync(fd),c=close(fd);require(!r&&!c,"directory flush failed");}
static void write_new(const char *path,const void *data,size_t n){parents(path);int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);require(fd>=0,"destination exists or cannot create");size_t done=0;while(done<n){ssize_t r=write(fd,(const char *)data+done,n-done);if(r<0&&errno==EINTR)continue;require(r>0,"write failed; retain journal and recover");done+=(size_t)r;}int r=fsync(fd),c=close(fd);require(!r&&!c,"file flush failed; retain journal and recover");}
static void checkpoint(const char *name){flush_all();const char *s=getenv("SRVROS_PROFILE_STOP_AFTER");if(s&&!strcmp(s,name)){profile_memory_report(name);fprintf(stderr,"profile: checkpoint %s\n",name);fflush(stderr);_exit(86);}}
/* Pre-parse strict JSON grammar: cJSON intentionally accepts several numeric
 * extensions. All schema strings are ASCII; escapes must decode non-NUL ASCII.
 * Integer-only tokens also preserve bool/int and 1.0/1 distinctions. */
struct lexer{const unsigned char *s;size_t n,i;unsigned nodes;};
static void ws(struct lexer *l){while(l->i<l->n&&strchr(" \t\r\n",l->s[l->i])&&l->s[l->i])l->i++;}
static unsigned hexval(unsigned c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;fail("invalid JSON escape");return 0;}
static void string_token(struct lexer *l){require(l->i<l->n&&l->s[l->i++]=='"',"expected JSON string");while(l->i<l->n){unsigned c=l->s[l->i++];if(c=='"')return;require(c>=32&&c<127,"invalid JSON string");if(c=='\\'){require(l->i<l->n,"truncated JSON escape");c=l->s[l->i++];if(c=='u'){require(l->i+4<=l->n,"truncated unicode escape");unsigned v=0;for(unsigned k=0;k<4;k++)v=v*16+hexval(l->s[l->i++]);require(v>0&&v<128,"unsupported JSON character");}else require(c&&strchr("\"\\/bfnrt",c)!=NULL,"invalid JSON escape");}}fail("unterminated JSON string");}
static void value_token(struct lexer *l,unsigned depth){ws(l);require(++l->nodes<=600,"too many JSON nodes");require(l->i<l->n&&depth<=8,"truncated or deeply nested JSON");unsigned c=l->s[l->i];if(c=='"'){string_token(l);return;}if(c=='{'||c=='['){l->i++;ws(l);unsigned end=c=='{'?'}':']';if(l->i<l->n&&l->s[l->i]==end){l->i++;return;}for(;;){if(c=='{'){string_token(l);ws(l);require(l->i<l->n&&l->s[l->i++]==':',"invalid JSON object");}value_token(l,depth+1);ws(l);require(l->i<l->n,"truncated JSON container");unsigned sep=l->s[l->i++];if(sep==end)return;require(sep==',',"invalid JSON separator");ws(l);}}
    size_t start=l->i;if(c=='-')l->i++;require(l->i<l->n&&l->s[l->i]>='0'&&l->s[l->i]<='9',"only integer JSON values supported");if(l->s[l->i]=='0')l->i++;else while(l->i<l->n&&l->s[l->i]>='0'&&l->s[l->i]<='9')l->i++;require(l->i-start<=20,"integer exceeds limit");
}
static void unique(cJSON *j){require(cJSON_GetArraySize(j)<=64,"too many JSON container entries");for(cJSON *a=j->child;a;a=a->next){if(cJSON_IsObject(j))for(cJSON *b=j->child;b!=a;b=b->next)require(strcmp(a->string,b->string)!=0,"duplicate JSON key");unique(a);}}
static cJSON *parse(const unsigned char *bytes,size_t n){require(n<=PROFILE_STREAM_META,"JSON too large");struct lexer l={bytes,n,0,0};value_token(&l,1);ws(&l);require(l.i==n,"trailing or invalid JSON");cJSON *j=cJSON_ParseWithLength((const char *)bytes,n+1);require(j!=NULL,"invalid JSON");unique(j);return j;}
static cJSON *get(cJSON *j,const char *key){cJSON *v=cJSON_GetObjectItemCaseSensitive(j,key);require(v!=NULL,"missing JSON field");return v;}
static const char *str(cJSON *v){require(cJSON_IsString(v)&&v->valuestring,"expected string");return v->valuestring;}
static unsigned number(cJSON *j,unsigned max){require(cJSON_IsNumber(j)&&j->valuedouble>=0&&j->valuedouble<=max,"integer outside range");unsigned n=(unsigned)j->valuedouble;require(j->valuedouble==n,"expected integer");return n;}
static void fields(cJSON *j,const char *const *keys,unsigned count){require(cJSON_IsObject(j)&&cJSON_GetArraySize(j)==(int)count,"unexpected JSON fields");for(unsigned i=0;i<count;i++)get(j,keys[i]);}
static void identity(cJSON *j){const char *keys[]={"id","display_name"};fields(j,keys,2);require(srv_profile_session_id_valid(str(get(j,"id"))),"invalid UUIDv4");const char *s=str(get(j,"display_name"));size_t n=strlen(s);require(n&&n<=64&&s[0]!=' '&&s[n-1]!=' ',"invalid display name");for(size_t i=0;i<n;i++)require(s[i]>=32&&s[i]<=126&&s[i]!='/'&&s[i]!='\\',"invalid display name");}
static void preferences(cJSON *j) {
    require(cJSON_IsObject(j),"preferences must be object");
    unsigned mode=DESK_WALLPAPER_PICTURE,slideshow=0,daylight=0;
    for(cJSON *v=j->child;v;v=v->next) {
        const char *key=v->string;
        if(!strcmp(key,"text_size")) {
            unsigned n=number(v,20);
            require(n==16 || n==20,"invalid text size");
        } else if(!strcmp(key,"clock_flags")) number(v,3);
        else if(!strcmp(key,"cursor_icon")) number(v,DESK_CURSOR_ICON_COUNT-1);
        else if(!strcmp(key,"cursor_scale")) {
            unsigned n=number(v,DESK_CURSOR_SCALE_MAX);
            require(n>=DESK_CURSOR_SCALE_MIN && n%DESK_CURSOR_SCALE_STEP==0,"invalid cursor scale");
        } else if(!strcmp(key,"image_wallpaper")) {
            unsigned n=number(v,DESK_WALLPAPER_CUSTOM_FIRST+DESK_WALLPAPER_CUSTOM_COUNT-1);
            require(n<=DESK_WALLPAPER_GENERATED_COUNT || desk_wallpaper_is_custom(n),"invalid wallpaper image");
        } else if(!strcmp(key,"wallpaper_layout")) number(v,DESK_WALLPAPER_LAYOUT_COUNT-1);
        else if(!strcmp(key,"wallpaper_mode")) mode=number(v,DESK_WALLPAPER_MODE_COUNT-1);
        else if(!strcmp(key,"slideshow_mask")) slideshow=number(v,DESK_WALLPAPER_IMAGE_MASK);
        else if(!strcmp(key,"slideshow_minutes")) require(desk_wallpaper_interval_valid(number(v,1440)),"invalid slideshow interval");
        else if(!strcmp(key,"daylight_wallpaper")) daylight=number(v,DESK_WALLPAPER_GENERATED_COUNT);
        else {
            require(!strcmp(key,"wallpaper") || !strcmp(key,"theme_accent") ||
                !strcmp(key,"glass_level") || !strcmp(key,"theme_style"),"unknown portable preference");
            number(v,2);
        }
    }
    require(mode!=DESK_WALLPAPER_SLIDESHOW || desk_wallpaper_slideshow_ready(slideshow),"slideshow requires two images");
    require(mode!=DESK_WALLPAPER_DAYLIGHT || daylight,"Daylight requires a design");
}
static int alnum_ascii(char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9');}
static char lower_ascii(char c){return c>='A'&&c<='Z'?c+32:c;}
static void document_path(const char *s){require(strlen(s)<=160&&!strncmp(s,"Documents/",10)&&s[10],"invalid Documents path");const char *p=s;for(;;){const char *end=strchr(p,'/');size_t n=end?(size_t)(end-p):strlen(p);require(n&&n<=64&&alnum_ascii(*p)&&p[n-1]!=' '&&p[n-1]!='.',"invalid document component");for(size_t i=0;i<n;i++)require(alnum_ascii(p[i])||strchr(" _-.",p[i]),"invalid document character");if(!end)break;p=end+1;}}
static void collision(const char *a,const char *b){size_t i=0;while(a[i]&&b[i]&&lower_ascii(a[i])==lower_ascii(b[i]))i++;require(!((!a[i]&&(!b[i]||b[i]=='/'))||(!b[i]&&a[i]=='/')),"document file/directory or duplicate collision");/* Every shared folded directory prefix must preserve case. */
    for(size_t k=0;k<i;k++)if(a[k]=='/'||b[k]=='/')require(!memcmp(a,b,k),"document directory case collision");}
struct bundle{cJSON *json;unsigned count;size_t total;const char *paths[MAX_FILES];size_t sizes[MAX_FILES];int has_source;profile_stream_handle fd;uint64_t offsets[MAX_FILES],source_size;char hashes[MAX_FILES][65],source_hash[65];struct profile_stream_info source_stat;};
static int stream_info_regular(const struct profile_stream_info *s){return S_ISREG(s->mode)&&s->nlink==1;}
static void stream_stable(struct bundle *b){
    struct profile_stream_info st;require(!profile_stream_stat(b->fd,&st)&&stream_info_regular(&st)&&st.size==b->source_stat.size&&st.inode==b->source_stat.inode&&st.dev==b->source_stat.dev&&st.mtime==b->source_stat.mtime&&st.ctime==b->source_stat.ctime,"bundle changed while reading");
}
static void stream_full_check(struct bundle *b){char hash[65];stream_stable(b);require(!profile_stream_hash(b->fd,0,b->source_size,hash)&&!strcmp(hash,b->source_hash),"bundle changed while reading");stream_stable(b);}
static struct bundle stream_open(const char *path,const char *expected){
    struct bundle b={0};unsigned char header[24];parents(path);b.fd=profile_stream_open_read(path);require(b.fd>=0,"cannot open bundle stream");
    require(!profile_stream_stat(b.fd,&b.source_stat)&&stream_info_regular(&b.source_stat)&&b.source_stat.size>=24&&b.source_stat.size<=24u+PROFILE_STREAM_META+PROFILE_STREAM_TOTAL,"invalid bundle file");
    b.source_size=(uint64_t)b.source_stat.size;char initial_hash[65];require(!profile_stream_hash(b.fd,0,b.source_size,initial_hash),"bundle read failed");size_t header_read=0;while(header_read<sizeof(header)){int64_t r=profile_stream_pread(b.fd,header+header_read,sizeof(header)-header_read,header_read);if(r<0&&errno==EINTR)continue;require(r>0,"truncated bundle header");header_read+=(size_t)r;}require(!memcmp(header,PROFILE_STREAM_MAGIC,16),"invalid bundle header");
    uint32_t n=(uint32_t)header[16]|((uint32_t)header[17]<<8)|((uint32_t)header[18]<<16)|((uint32_t)header[19]<<24);
    require(n&&n<=PROFILE_STREAM_META&&!header[20]&&!header[21]&&!header[22]&&!header[23]&&(uint64_t)n+24<=b.source_size,"invalid bundle framing");
    unsigned char *metadata=allocate((size_t)n+1);size_t got=0;while(got<n){int64_t r=profile_stream_pread(b.fd,metadata+got,n-got,24+got);if(r<0&&errno==EINTR)continue;require(r>0,"truncated manifest");got+=(size_t)r;}metadata[n]=0;b.json=parse(metadata,n);free(metadata);
    const char *keys[]={"format","schema_version","profile","preferences","documents"};fields(b.json,keys,5);require(!strcmp(str(get(b.json,"format")),FORMAT)&&number(get(b.json,"schema_version"),2)==2,"unsupported bundle schema");identity(get(b.json,"profile"));preferences(get(b.json,"preferences"));
    cJSON *docs=get(b.json,"documents");require(cJSON_IsArray(docs)&&cJSON_GetArraySize(docs)<=MAX_FILES,"too many documents");uint64_t offset=24u+n;
    for(cJSON *d=docs->child;d;d=d->next){const char *dk[]={"path","size","sha256"};fields(d,dk,3);unsigned i=b.count++;b.paths[i]=str(get(d,"path"));document_path(b.paths[i]);for(unsigned j=0;j<i;j++)collision(b.paths[j],b.paths[i]);
        b.sizes[i]=number(get(d,"size"),PROFILE_STREAM_FILE);b.total+=b.sizes[i];require(b.total<=PROFILE_STREAM_TOTAL&&offset+b.sizes[i]<=b.source_size,"invalid document extent");b.offsets[i]=offset;offset+=b.sizes[i];const char *h=str(get(d,"sha256"));require(strlen(h)==64,"invalid digest");for(unsigned k=0;k<64;k++)require((h[k]>='0'&&h[k]<='9')||(h[k]>='a'&&h[k]<='f'),"invalid digest");memcpy(b.hashes[i],h,65);
        char actual[65];require(!profile_stream_hash(b.fd,b.offsets[i],b.sizes[i],actual)&&!strcmp(actual,b.hashes[i]),"document SHA256 mismatch");}
    require(offset==b.source_size,"trailing bundle data");require(!profile_stream_hash(b.fd,0,b.source_size,b.source_hash)&&!strcmp(initial_hash,b.source_hash),"bundle changed while reading");stream_stable(&b);if(expected)require(!strcmp(b.source_hash,expected),"bundle changed since review");b.has_source=1;return b;
}
static char *json_text(cJSON *j){char *p=cJSON_PrintUnformatted(j);require(p!=NULL,"out of memory");return p;}
static cJSON *object(void){cJSON *j=cJSON_CreateObject();require(j!=NULL,"out of memory");return j;}
static void addstr(cJSON *j,const char *key,const char *value){require(cJSON_AddStringToObject(j,key,value)!=NULL,"out of memory");}
static void addnum(cJSON *j,const char *key,unsigned n){require(cJSON_AddNumberToObject(j,key,n)!=NULL,"out of memory");}
static void attach(cJSON *j,const char *key,cJSON *v){require(v&&cJSON_AddItemToObject(j,key,v),"out of memory");}
static cJSON *read_json(const char *path,size_t limit){size_t n;unsigned char *p=read_file(path,limit,&n);cJSON *j=parse(p,n);free(p);return j;}
static void absolute_path(char out[PATH_CAP],const char *input){if(input[0]=='/'){require(strlen(input)<160,"absolute path too long");strcpy(out,input);}else{char cwd[PATH_CAP];require(getcwd(cwd,sizeof(cwd))!=NULL,"cannot resolve current directory");path_join(out,cwd,input);}require(srv_profile_home_valid(out),"path must be canonical absolute ASCII");}
static const char *init_account_profile(void) {
    const char *home=getenv("HOME");
    require(srv_profile_home_valid(home) && strlen(home)<=95,"invalid account home");
#ifndef SRVROS_PROFILE_HOST_TEST
    require(!strncmp(home,"/fat/home/",10) && !strchr(home+10,'/'),"account home must be on the installed volume");
    struct stat parent;
    require(!lstat("/fat/home",&parent) && S_ISDIR(parent.st_mode) && !parent.st_uid &&
        !(parent.st_mode&0022),"untrusted installed home directory");
#endif
    const char *leaf=strrchr(home,'/')+1;
    require(!strncmp(leaf,"local-",6),"invalid account home name");
    const char *alias=leaf+6;
    size_t length=strlen(alias);
    require(length && length<sizeof(account_import.alias) && *alias>='a' && *alias<='z',"invalid account name");
    for(size_t i=0;i<length;i++) {
        char c=alias[i];
        require((c>='a'&&c<='z') || (c>='0'&&c<='9') || c=='_' || c=='-',"invalid account name");
    }
    unsigned uid=getuid(),gid=getgid();
    struct stat directory;
    parents(home);
    require(uid && gid && uid<UINT32_MAX && gid<UINT32_MAX && geteuid()==uid && getegid()==gid &&
        !lstat(home,&directory) && S_ISDIR(directory.st_mode) && directory.st_uid==uid &&
        directory.st_gid==gid && (directory.st_mode&07777)==0700,"account home is not private and owned by the current user");
    path_join(account_import.destination,home,"portable-profile");
    strcpy(account_import.alias,alias);
    account_import.uid=uid;
    account_import.gid=gid;
    return home;
}
static void home_valid(const char *home){require(srv_profile_home_valid(home)&&strlen(home)<=95,"invalid profile home");
    if(account_import.uid)require(!strcmp(home,account_import.destination),"profile does not belong to the current account");
#ifndef SRVROS_PROFILE_HOST_TEST
    else require(!strncmp(home,"/fat/home/",10)&&!strchr(home+10,'/'),"HOME must be /fat/home/SLOT");
#endif
    const char *leaf=strrchr(home,'/');require(leaf&&leaf[1],"profile home requires a slot");for(leaf++;*leaf;leaf++)require(alnum_ascii(*leaf)||*leaf=='_'||*leaf=='-',"invalid profile slot");parents(home);
}
static unsigned binding_number(const char *s){require(s&&*s,"missing binding number");uint64_t n=0;for(;*s;s++){require(*s>='0'&&*s<='9',"invalid binding number");n=n*10+(unsigned)(*s-'0');require(n<=binding_limit(),"binding number too large");}require(n>0,"binding number must be positive");return(unsigned)n;}
static void binding_valid(cJSON *j){const char *keys[]={"alias","uid","gid"};fields(j,keys,3);const char *s=str(get(j,"alias"));size_t n=strlen(s);require(n&&n<=32&&s[0]>='a'&&s[0]<='z',"invalid local alias");for(size_t i=0;i<n;i++)require((s[i]>='a'&&s[i]<='z')||(s[i]>='0'&&s[i]<='9')||s[i]=='_'||s[i]=='-',"invalid local alias");unsigned uid=number(get(j,"uid"),binding_limit()),gid=number(get(j,"gid"),binding_limit());require(uid&&gid,"invalid local binding");if(account_import.uid)require(uid==account_import.uid&&gid==account_import.gid&&!strcmp(s,account_import.alias),"profile binding does not match the current account");}
static void marker_read(const char *home,char id[37]){char path[PATH_CAP];path_join(path,home,"profile.id");size_t n;unsigned char *p=read_file(path,80,&n);require(n==55&&!memcmp(p,"srvros-profile-v1\n",18)&&p[54]=='\n',"invalid profile marker");memcpy(id,p+18,36);id[36]=0;free(p);require(srv_profile_session_id_valid(id),"invalid marker UUID");}
static struct dirent *read_entry(DIR *dir){errno=0;struct dirent *entry=readdir(dir);require(entry!=NULL||errno==0,"directory enumeration failed");return entry;}
static void journal_fields(cJSON *j){
    const char *keys[]={"format","home","bundle","sha256","binding","profile_id","selection"};
    const char *format=str(get(j,"format"));bool selected=!strcmp(format,ACCOUNT_SELECTION_FORMAT);
    fields(j,keys,selected?7:6);
    require((selected || !strcmp(format,"srvros-profile-create-v1") || !strcmp(format,"srvros-profile-import-v2")) &&
        srv_profile_session_id_valid(str(get(j,"profile_id"))),"invalid journal schema");
    binding_valid(get(j,"binding"));
}
static void binding_collisions(const char *home,const char *id,cJSON *binding){char parent[PATH_CAP];strcpy(parent,home);char *leaf=strrchr(parent,'/');*leaf=0;const char *slot=strrchr(home,'/')+1;DIR *dir=opendir(parent);require(dir!=NULL,"cannot inspect destination bindings");struct dirent *e;while((e=read_entry(dir))){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;size_t n=strlen(slot);if(strlen(e->d_name)==n){int same=1;for(size_t i=0;i<n;i++)if(lower_ascii(e->d_name[i])!=lower_ascii(slot[i]))same=0;require(!same||!strcmp(e->d_name,slot),"destination slot case collision");}if(account_import.uid)continue;char other[PATH_CAP],path[PATH_CAP];path_join(other,parent,e->d_name);if(!strcmp(other,home))continue;struct stat st;require(!lstat(other,&st),"cannot inspect sibling");if(!S_ISDIR(st.st_mode)){size_t len=strlen(e->d_name);static const char suffix[]=".profile-import.json";if(len>sizeof(suffix)-1&&!strcmp(e->d_name+len-(sizeof(suffix)-1),suffix)){char own[PATH_CAP];snprintf(own,sizeof(own),"%s.profile-import.json",home);if(strcmp(other,own)){cJSON *pending=read_json(other,4096);journal_fields(pending);cJSON *old=get(pending,"binding");require(strcmp(str(get(pending,"profile_id")),id)!=0,"profile UUID reserved by pending import");require(strcmp(str(get(old,"alias")),str(get(binding,"alias")))!=0,"alias reserved by pending import");require(number(get(old,"uid"),2147483647)!=number(get(binding,"uid"),2147483647),"UID reserved by pending import");cJSON_Delete(pending);}}continue;}
        path_join(path,other,"profile.id");if(exists(path)){char old[37];marker_read(other,old);require(strcmp(old,id)!=0,"profile UUID already exists");}
        path_join(path,other,"profile-local.json");if(exists(path)){cJSON *old=read_json(path,4096);binding_valid(old);require(strcmp(str(get(old,"alias")),str(get(binding,"alias")))!=0,"local alias already exists");require(number(get(old,"uid"),2147483647)!=number(get(binding,"uid"),2147483647),"local UID already exists");cJSON_Delete(old);}
    }require(!closedir(dir),"cannot close directory");}
struct expected_file{char path[161];const unsigned char *data;size_t length;int stream_index;};
struct transaction{struct bundle bundle;cJSON *binding;char home[PATH_CAP],journal[PATH_CAP],parent[PATH_CAP];struct expected_file files[MAX_FILES+5];unsigned count;};
static void expect(struct transaction *t,const char *relative,const void *data,size_t length){require(t->count<MAX_FILES+5,"too many manifest entries");struct expected_file *f=&t->files[t->count++];require(strlen(relative)<sizeof(f->path),"manifest path too long");strcpy(f->path,relative);f->data=data;f->length=length;f->stream_index=-1;char full[PATH_CAP];path_join(full,t->home,relative);}
static void expect_json(struct transaction *t,const char *relative,cJSON *j){char *p=json_text(j);expect(t,relative,p,strlen(p));}
static void manifest(struct transaction *t,cJSON *journal){
    expect_json(t,"identity.json",get(t->bundle.json,"profile"));expect_json(t,"profile-local.json",t->binding);expect_json(t,".config/srvros/portable.json",get(t->bundle.json,"preferences"));
    for(unsigned i=0;i<t->bundle.count;i++){char full[PATH_CAP];path_join(full,t->home,t->bundle.paths[i]);const char *slash=strrchr(full,'/');require((size_t)(slash-full)+40<160,"document parent leaves insufficient save space");expect(t,t->bundle.paths[i],NULL,t->bundle.sizes[i]);t->files[t->count-1].stream_index=(int)i;}
    char *marker=allocate(56);snprintf(marker,56,"srvros-profile-v1\n%s\n",str(get(get(t->bundle.json,"profile"),"id")));expect(t,"profile.id",marker,55);
    char *encoded=json_text(journal),*pending=allocate(66);profile_sha256(encoded,strlen(encoded),pending);free(encoded);pending[64]='\n';pending[65]=0;expect(t,PENDING,pending,65);
}
static int expected_dir(struct transaction *t,const char *relative){static const char *dirs[]={"Documents",".config",".config/srvros",".local",".local/share",".cache"};for(unsigned i=0;i<6;i++)if(!strcmp(relative,dirs[i]))return 1;size_t n=strlen(relative);for(unsigned i=0;i<t->count;i++)if(!strncmp(t->files[i].path,relative,n)&&t->files[i].path[n]=='/')return 1;return 0;}
static int expected_index(struct transaction *t,const char *relative){for(unsigned i=0;i<t->count;i++)if(!strcmp(t->files[i].path,relative))return(int)i;return -1;}
static void verify_stream_file(const char *path,uint64_t size,const char *expected_hash,const struct profile_stream_info *created){
    parents(path);profile_stream_handle fd=profile_stream_open_read(path);struct profile_stream_info st;char hash[65];
    require(fd>=0&&!profile_stream_stat(fd,&st)&&stream_info_regular(&st)&&st.size==size&&
        (!created||(st.dev==created->dev&&st.inode==created->inode))&&
        !profile_stream_hash(fd,0,size,hash)&&!strcmp(hash,expected_hash)&&!profile_stream_close(fd),"file readback or identity verification failed");
}
static void verify_file(struct transaction *t,const char *path,const struct expected_file *f){if(f->stream_index>=0){verify_stream_file(path,f->length,t->bundle.hashes[f->stream_index],NULL);return;}size_t n;unsigned char *p=read_file(path,f->length,&n);require(n==f->length&&!memcmp(p,f->data,n),"existing file differs from journal; refusing recovery");free(p);}
/* Read the entire existing tree before changing anything. Unknown files, links,
 * wrong-case paths and mismatched final files are never removed or overwritten. */
static void verify_tree(struct transaction *t,const char *relative,unsigned depth,unsigned *entries){require(depth<=80,"unexpected directory depth");char base[PATH_CAP];if(*relative)path_join(base,t->home,relative);else strcpy(base,t->home);DIR *dir=opendir(base);require(dir!=NULL,"cannot inspect transaction home");struct dirent *e;while((e=read_entry(dir))){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;require(++*entries<=5200,"too many transaction entries");char rel[PATH_CAP],full[PATH_CAP];if(*relative)path_join(rel,relative,e->d_name);else{require(strlen(e->d_name)<sizeof(rel),"entry name too long");strcpy(rel,e->d_name);}path_join(full,t->home,rel);struct stat st;require(!lstat(full,&st),"cannot inspect transaction entry");if(S_ISDIR(st.st_mode)){require(expected_dir(t,rel),"unowned directory in transaction home");verify_tree(t,rel,depth+1,entries);}else{require(S_ISREG(st.st_mode)&&st.st_nlink==1,"unowned linked or special transaction entry");if(!strcmp(rel,SCRATCH)){require(st.st_size>=0&&(uint64_t)st.st_size<=PROFILE_STREAM_FILE,"invalid transaction scratch");continue;}int i=expected_index(t,rel);require(i>=0,"unowned file in transaction home");verify_file(t,full,&t->files[i]);}}require(!closedir(dir),"cannot close transaction directory");}
static void ensure_dir(const char *path){struct stat st;if(!lstat(path,&st)){require(S_ISDIR(st.st_mode),"required directory is not directory");return;}require(errno==ENOENT&&!mkdir(path,0700),"cannot create directory");}
static void directories(struct transaction *t){static const char *dirs[]={"Documents",".config",".config/srvros",".local",".local/share",".cache"};char path[PATH_CAP];for(unsigned i=0;i<6;i++){path_join(path,t->home,dirs[i]);ensure_dir(path);}for(unsigned i=0;i<t->bundle.count;i++){path_join(path,t->home,t->bundle.paths[i]);for(char *p=path+strlen(t->home)+1;*p;p++)if(*p=='/'){*p=0;ensure_dir(path);*p='/';}}}
static void install_file(struct transaction *t,unsigned i){
    char final[PATH_CAP],scratch[PATH_CAP];path_join(final,t->home,t->files[i].path);
    if(exists(final)){verify_file(t,final,&t->files[i]);return;}
    path_join(scratch,t->home,SCRATCH);
    if(t->files[i].stream_index>=0){
        unsigned index=(unsigned)t->files[i].stream_index;parents(scratch);profile_stream_handle fd=profile_stream_open_new(scratch);
        require(fd>=0,"cannot create scratch");flush_dir(t->home);char hash[65];struct profile_stream_info created;
        require(!profile_stream_copy(t->bundle.fd,t->bundle.offsets[index],t->files[i].length,fd,hash,fd)&&!strcmp(hash,t->bundle.hashes[index]),"source changed or scratch write failed");
        require(!profile_stream_sync(fd)&&!profile_stream_stat(fd,&created)&&stream_info_regular(&created)&&created.inode&&created.size==t->files[i].length&&!profile_stream_close(fd),"scratch flush or stat failed");
        verify_stream_file(scratch,t->files[i].length,t->bundle.hashes[index],&created);
#ifdef SRVROS_PROFILE_HOST_TEST
        if(getenv("SRVROS_PROFILE_TEST_SCRATCH_PAUSE"))raise(SIGSTOP);
#endif
        require(!profile_stream_publish(scratch,final,&created),"cannot publish transaction file");
        flush_dir(t->home);char parent[PATH_CAP];strcpy(parent,final);*strrchr(parent,'/')=0;flush_dir(parent);
        verify_stream_file(final,t->files[i].length,t->bundle.hashes[index],&created);
    }else {
        write_new(scratch,t->files[i].data,t->files[i].length);
        require(!exists(final),"destination appeared during import");require(!rename(scratch,final),"cannot publish transaction file");flush_dir(t->home);
    }
}
/* Read-only preflight shared by recovery and the startup chooser. */
static int transaction_ready(struct transaction *t,int recovering){
    char pending[PATH_CAP],idpath[PATH_CAP],scratch[PATH_CAP];path_join(pending,t->home,PENDING);path_join(idpath,t->home,"profile.id");path_join(scratch,t->home,SCRATCH);
    if(exists(t->home)){require(recovering,"destination home already exists");struct stat st;require(!lstat(t->home,&st)&&S_ISDIR(st.st_mode),"transaction home not directory");unsigned entries=0;verify_tree(t,"",0,&entries);
        /* Before the pending marker exists, a scratch name cannot prove that
         * this home was created by the transaction. Preserve ambiguous data. */
        require(!exists(scratch)||exists(pending),"scratch without pending marker; inspect manually");
        if(exists(idpath)&&!exists(pending)){/* Already published; reconcile without rewriting any content. */require(!exists(scratch),"unexpected scratch in published profile");static const char *dirs[]={"Documents",".config/srvros",".local/share",".cache"};for(unsigned k=0;k<4;k++){char p[PATH_CAP];struct stat st;path_join(p,t->home,dirs[k]);require(!lstat(p,&st)&&S_ISDIR(st.st_mode),"incomplete published profile directories");}for(unsigned i=0;i+1<t->count;i++){char p[PATH_CAP];path_join(p,t->home,t->files[i].path);verify_file(t,p,&t->files[i]);}return 1;}
    }
    return 0;
}
static void run_transaction(struct transaction *t,int recovering){
    char pending[PATH_CAP],idpath[PATH_CAP],scratch[PATH_CAP];path_join(pending,t->home,PENDING);path_join(idpath,t->home,"profile.id");path_join(scratch,t->home,SCRATCH);
    if(transaction_ready(t,recovering)){
        require(!unlink(t->journal),"cannot remove completed journal");flush_dir(t->parent);puts("profile: already committed; journal reconciled");return;
    }
    if(!exists(t->home))require(!mkdir(t->home,0700),"cannot create destination home");
    /* Only this reserved root scratch belongs to the transaction. It may contain
     * a partial interrupted write; final files must always match in full. */
    if(exists(scratch))require(!unlink(scratch),"cannot discard interrupted scratch");
    install_file(t,t->count-1);directories(t);flush_dir(t->home);checkpoint("directories");
    for(unsigned i=0;i<t->count-2;i++){install_file(t,i);if(i>=3)checkpoint("document");}
    install_file(t,t->count-2);checkpoint("identity");flush_dir(t->home);checkpoint("commit-ready");
    if(t->bundle.has_source)stream_full_check(&t->bundle);
    require(!unlink(pending),"cannot publish profile; run recover");flush_dir(t->home);checkpoint("published");require(!unlink(t->journal),"profile published; run recover to reconcile journal");flush_dir(t->parent);flush_all();printf("profile: imported %s into %s\n",str(get(get(t->bundle.json,"profile"),"id")),t->home);
}
static void transaction_paths(struct transaction *t,const char *home){home_valid(home);strcpy(t->home,home);int n=snprintf(t->journal,sizeof(t->journal),"%s.profile-import.json",home);require(n>0&&n<160,"journal path too long");strcpy(t->parent,home);*strrchr(t->parent,'/')=0;}
/* The creation journal freezes the six portable values from desk_preferences_default.
 * Its inline bundle is self-contained and passes the creation metadata validator. */
static void create_defaults(cJSON *prefs){const char *keys[]={"text_size","clock_flags","wallpaper","theme_accent","glass_level","theme_style"};unsigned values[]={16,3,0,0,1,0};fields(prefs,keys,6);for(unsigned i=0;i<6;i++)require(number(get(prefs,keys[i]),20)==values[i],"invalid creation defaults");}
static cJSON *create_bundle(const char *id,const char *name){cJSON *j=object(),*who=object(),*prefs=object();addstr(j,"format",FORMAT);addnum(j,"schema_version",2);addstr(who,"id",id);addstr(who,"display_name",name);attach(j,"profile",who);addnum(prefs,"text_size",16);addnum(prefs,"clock_flags",3);addnum(prefs,"wallpaper",0);addnum(prefs,"theme_accent",0);addnum(prefs,"glass_level",1);addnum(prefs,"theme_style",0);attach(j,"preferences",prefs);attach(j,"documents",cJSON_CreateArray());return j;}
static struct bundle validate_creation(cJSON *j,const char *expected){struct bundle b={0};b.json=j;const char *keys[]={"format","schema_version","profile","preferences","documents"};fields(j,keys,5);require(!strcmp(str(get(j,"format")),FORMAT)&&number(get(j,"schema_version"),2)==2,"invalid creation schema");identity(get(j,"profile"));preferences(get(j,"preferences"));require(cJSON_IsArray(get(j,"documents"))&&cJSON_GetArraySize(get(j,"documents"))==0,"creation bundle must be empty");create_defaults(get(j,"preferences"));char *text=json_text(j),hash[65];profile_sha256(text,strlen(text),hash);free(text);require(!strcmp(hash,expected),"creation bundle hash mismatch");return b;}
/* The bitmap indexes the verified manifest in its original order. Record the
 * selection alongside the complete source digest so recovery copies the same bytes. */
static void select_account_items(struct bundle *bundle,const char *selection,char reviewed[65]){
    require(account_import.uid && strlen(selection)==17 && (selection[0]=='0' || selection[0]=='1'),
        "invalid account selection");
    uint64_t selected=0;
    for(unsigned i=1;i<17;i++) {
        char c=selection[i];
        require((c>='0'&&c<='9') || (c>='a'&&c<='f'),"invalid document bitmap");
        selected=(selected<<4)|(unsigned)(c<='9'?c-'0':c-'a'+10);
    }
    unsigned count=bundle->count;
    require(count==64 || !(selected>>count),"selection references an unknown document");
    bool settings=selection[0]=='1';
    require(selected || (settings && cJSON_GetArraySize(get(bundle->json,"preferences"))),
        "choose at least one document or preference");
    if(!settings)require(cJSON_ReplaceItemInObjectCaseSensitive(bundle->json,"preferences",object()),
        "cannot omit portable preferences");
    else {
        cJSON *preferences=get(bundle->json,"preferences");
        cJSON *image=cJSON_GetObjectItemCaseSensitive(preferences,"image_wallpaper");
        if(image && desk_wallpaper_is_custom((unsigned)image->valuedouble))
            cJSON_DeleteItemFromObjectCaseSensitive(preferences,"image_wallpaper");
    }
    bundle->count=0;bundle->total=0;
    for(unsigned i=0;i<count;i++)if(selected&(UINT64_C(1)<<i)) {
        unsigned to=bundle->count++;
        bundle->paths[to]=bundle->paths[i];
        bundle->sizes[to]=bundle->sizes[i];
        bundle->offsets[to]=bundle->offsets[i];
        if(to!=i)memcpy(bundle->hashes[to],bundle->hashes[i],sizeof(bundle->hashes[to]));
        bundle->total+=bundle->sizes[to];
    }
    if(reviewed) {
        struct profile_sha256_ctx hash;
        static const char domain[]=ACCOUNT_SELECTION_FORMAT "\n";
        profile_sha256_init(&hash);
        profile_sha256_update(&hash,domain,sizeof(domain)-1);
        profile_sha256_update(&hash,bundle->source_hash,64);
        profile_sha256_update(&hash,selection,17);
        profile_sha256_final(&hash,reviewed);
    }
}
static void import_profile(const char *bundle_path,const char *home,const char *alias,const char *uid,const char *gid,const char *expected,const char *selection){
    struct transaction t={0};transaction_paths(&t,home);char source[PATH_CAP];absolute_path(source,bundle_path);
    t.bundle=stream_open(source,selection?NULL:expected);const char *source_hash=t.bundle.source_hash;
    if(selection){char reviewed[65];select_account_items(&t.bundle,selection,reviewed);require(!strcmp(reviewed,expected),"bundle or selection changed since review");}
    t.binding=object();addstr(t.binding,"alias",alias);addnum(t.binding,"uid",binding_number(uid));addnum(t.binding,"gid",binding_number(gid));binding_valid(t.binding);
    require(!exists(home)&&!exists(t.journal),"destination or pending journal exists; use recover");binding_collisions(home,str(get(get(t.bundle.json,"profile"),"id")),t.binding);
    cJSON *journal=object();addstr(journal,"format",selection?ACCOUNT_SELECTION_FORMAT:"srvros-profile-import-v2");addstr(journal,"home",home);addstr(journal,"profile_id",str(get(get(t.bundle.json,"profile"),"id")));addstr(journal,"bundle",source);addstr(journal,"sha256",source_hash);attach(journal,"binding",cJSON_Duplicate(t.binding,1));
    if(selection)addstr(journal,"selection",selection);
    manifest(&t,journal);char *text=json_text(journal);require(strlen(text)<=4096,"journal too large");write_new(t.journal,text,strlen(text));flush_dir(t.parent);checkpoint("journal");run_transaction(&t,0);
}
static void recover_profile(const char *home,int check_only){
    struct transaction t={0};transaction_paths(&t,home);require(exists(t.journal),"no pending journal; existing profile left unchanged");cJSON *j=read_json(t.journal,4096);journal_fields(j);require(!strcmp(str(get(j,"home")),home),"invalid journal identity or destination");
    if(!strcmp(str(get(j,"format")),"srvros-profile-create-v1")){t.bundle=validate_creation(get(j,"bundle"),str(get(j,"sha256")));}
    else{const char *source=str(get(j,"bundle"));require(source[0]=='/'&&srv_profile_home_valid(source)&&strlen(source)<160,"invalid journal bundle path");t.bundle=stream_open(source,str(get(j,"sha256")));
        if(!strcmp(str(get(j,"format")),ACCOUNT_SELECTION_FORMAT))select_account_items(&t.bundle,str(get(j,"selection")),NULL);}
    require(!strcmp(str(get(j,"profile_id")),str(get(get(t.bundle.json,"profile"),"id"))),"journal profile ID mismatch");t.binding=get(j,"binding");binding_valid(t.binding);manifest(&t,j);
    /* Even a blocked transaction can identify an ambiguous duplicate. The
     * exit status, never this validated identity frame, establishes eligibility. */
    if(check_only){
        cJSON *who=get(t.bundle.json,"profile");
        printf("srvros-profile-recovery-v1\n%s\n%s\n",str(get(who,"id")),str(get(who,"display_name")));
        require(!fflush(stdout),"cannot report recovery identity");
    }
    binding_collisions(home,str(get(get(t.bundle.json,"profile"),"id")),t.binding);
    if(check_only){(void)transaction_ready(&t,1);return;}
    run_transaction(&t,1);
}
/* Scan every sibling's metadata without modifying ambiguous entries. IDs outside
 * the bounded allocation window still participate in normal collision checks. */
static int suffix_folded(const char *name,const char *suffix){size_t n=strlen(name),m=strlen(suffix);if(n<=m)return 0;name+=n-m;while(*suffix)if(lower_ascii(*name++)!=lower_ascii(*suffix++))return 0;return 1;}
static void reserve_numbers(const char *home,unsigned *uid,unsigned *gid,unsigned requested_uid){
    unsigned char *used_uid=allocate(65536),*used_gid=allocate(65536);memset(used_uid,0,65536);memset(used_gid,0,65536);char parent[PATH_CAP];strcpy(parent,home);*strrchr(parent,'/')=0;
    DIR *dir=opendir(parent);require(dir!=NULL,"cannot inspect destination bindings");struct dirent *e;unsigned entries=0,candidates=0;char slots[SRV_PROFILE_CHOOSER_MAX][160];
    while((e=read_entry(dir))){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;require(++entries<=4096,"too many destination entries");char path[PATH_CAP],other[PATH_CAP];path_join(other,parent,e->d_name);struct stat st;require(!lstat(other,&st),"cannot inspect sibling");cJSON *binding=NULL,*holder=NULL;
        /* Match chooser discovery, including blocked and case-conflicting journals. */
        int journal=suffix_folded(e->d_name,".profile-import.json"),candidate=journal;char slot[160];require(strlen(e->d_name)<sizeof(slot),"entry exceeds profile path limits");strcpy(slot,e->d_name);if(journal)slot[strlen(slot)-strlen(".profile-import.json")]=0;
        if(!journal&&(S_ISDIR(st.st_mode)||S_ISLNK(st.st_mode))){static const char *markers[]={"profile.id",".profile-import-pending","identity.json"};for(unsigned k=0;k<3;k++){path_join(path,other,markers[k]);struct stat marker;if(!lstat(path,&marker)||errno!=ENOENT){candidate=1;break;}}}
        if(candidate){unsigned k;for(k=0;k<candidates;k++)if(!strcmp(slots[k],slot))break;if(k==candidates){require(candidates<SRV_PROFILE_CHOOSER_MAX-1,"profile chooser capacity reached");strcpy(slots[candidates++],slot);}}

        if(S_ISDIR(st.st_mode)){path_join(path,other,"profile-local.json");if(exists(path)){holder=read_json(path,4096);binding=holder;binding_valid(binding);}}
        else{size_t len=strlen(e->d_name);static const char suffix[]=".profile-import.json";if(len>sizeof(suffix)-1&&!strcmp(e->d_name+len-(sizeof(suffix)-1),suffix)){holder=read_json(other,4096);journal_fields(holder);binding=get(holder,"binding");}}
        if(binding){unsigned u=number(get(binding,"uid"),2147483647),g=number(get(binding,"gid"),2147483647);if(u>=1000&&u<66536)used_uid[u-1000]=1;if(g>=1000&&g<66536)used_gid[g-1000]=1;require(!requested_uid||u!=requested_uid,"local UID already reserved");cJSON_Delete(holder);}
    }require(!closedir(dir),"cannot close directory");unsigned u=0,g=0;while(u<65536&&used_uid[u])u++;while(g<65536&&used_gid[g])g++;require(u<65536&&g<65536,"no available local binding");*uid=u+1000;*gid=g+1000;free(used_uid);free(used_gid);
}
static cJSON *review_data(const char *operation,const char *hash,struct bundle *b,const char *home,cJSON *binding){
    cJSON *out=object();addstr(out,"format","srvros-profile-review-v1");addstr(out,"operation",operation);addstr(out,"sha256",hash);attach(out,"profile",cJSON_Duplicate(get(b->json,"profile"),1));attach(out,"preferences",cJSON_Duplicate(get(b->json,"preferences"),1));addnum(out,"bytes",(unsigned)b->total);cJSON *docs=cJSON_CreateArray();attach(out,"documents",docs);
    for(unsigned i=0;i<b->count;i++){cJSON *d=object();addstr(d,"path",b->paths[i]);addnum(d,"size",(unsigned)b->sizes[i]);require(cJSON_AddItemToArray(docs,d),"out of memory");}
    if(home){cJSON *dest=object();addstr(dest,"home",home);addstr(dest,"alias",str(get(binding,"alias")));addnum(dest,"uid",number(get(binding,"uid"),binding_limit()));addnum(dest,"gid",number(get(binding,"gid"),binding_limit()));attach(out,"destination",dest);}return out;
}
static void review_output(const char *operation,const char *hash,struct bundle *b,const char *home,cJSON *binding) {
    puts(json_text(review_data(operation,hash,b,home,binding)));
}
static profile_stream_handle open_document(const char *home,const char *path,struct profile_stream_info *st){char full[PATH_CAP];path_join(full,home,path);parents(full);profile_stream_handle fd=profile_stream_open_read(full);require(fd>=0&&!profile_stream_stat(fd,st)&&stream_info_regular(st)&&st->size<=PROFILE_STREAM_FILE,"invalid document stream");return fd;}
struct export_source {const char *path;profile_stream_handle fd;struct profile_stream_info initial;};
static void stable_document(const char *home,const char *path,const struct export_source *source){
    struct profile_stream_info current;struct stat named;char full[PATH_CAP];path_join(full,home,path);
    require(!profile_stream_stat(source->fd,&current)&&!lstat(full,&named)&&stream_info_regular(&current)&&S_ISREG(named.st_mode)&&named.st_nlink==1&&
        current.size==source->initial.size&&current.inode==source->initial.inode&&current.dev==source->initial.dev&&current.mtime==source->initial.mtime&&current.ctime==source->initial.ctime&&
        (uint64_t)named.st_ino==current.inode&&(uint64_t)named.st_dev==current.dev&&(uint64_t)named.st_size==current.size&&(uint64_t)named.st_mtime==current.mtime&&(uint64_t)named.st_ctime==current.ctime,"source changed during export");
}
static void close_sources(struct export_source *sources,unsigned count){for(unsigned i=0;i<count;i++)require(!profile_stream_close(sources[i].fd),"source close failed");}
static void stream_output_bytes(profile_stream_handle fd,const void *data,size_t size,struct profile_sha256_ctx *hash){
    profile_sha256_update(hash,data,size);if(fd<0)return;size_t done=0;while(done<size){int64_t n=profile_stream_write(fd,(const char *)data+done,size-done);if(n<0&&errno==EINTR)continue;require(n>0,"export write failed");done+=(size_t)n;}
}
static void stream_export_header(const char *metadata,unsigned char header[24]){
    size_t n=strlen(metadata);require(n<=PROFILE_STREAM_META,"manifest too large");memset(header,0,24);memcpy(header,PROFILE_STREAM_MAGIC,16);for(unsigned i=0;i<4;i++)header[16+i]=(unsigned char)(n>>(8*i));
}
static void stream_export_pass(const char *home,struct bundle *b,struct export_source *sources,const char *metadata,profile_stream_handle out,char result[65]){
    unsigned char header[24];stream_export_header(metadata,header);
    struct profile_sha256_ctx whole;profile_sha256_init(&whole);stream_output_bytes(out,header,24,&whole);stream_output_bytes(out,metadata,strlen(metadata),&whole);
    for(unsigned i=0;i<b->count;i++){char hash[65];stable_document(home,sources[i].path,&sources[i]);require(!profile_stream_append(sources[i].fd,0,b->sizes[i],out,hash,&whole)&&!strcmp(hash,b->hashes[i]),"source changed since review");stable_document(home,sources[i].path,&sources[i]);}
    profile_sha256_final(&whole,result);
}
static void stream_export_verify(const char *home,struct bundle *b,struct export_source *sources){
    for(unsigned i=0;i<b->count;i++){char hash[65];stable_document(home,sources[i].path,&sources[i]);require(!profile_stream_hash(sources[i].fd,0,b->sizes[i],hash)&&!strcmp(hash,b->hashes[i]),"source changed during export");stable_document(home,sources[i].path,&sources[i]);}
}
static void new_uuid(char out[37]);
static cJSON *export_identity(const char *home) {
    char path[PATH_CAP],id[37];
    path_join(path,home,PENDING);
    require(!exists(path),"profile import pending; run recover");
    marker_read(home,id);
    path_join(path,home,"identity.json");
    if(exists(path)) {
        cJSON *who=read_json(path,4096);
        identity(who);
        require(!strcmp(str(get(who,"id")),id),"identity metadata does not match marker");
        return who;
    }
    cJSON *who=object();addstr(who,"id",id);addstr(who,"display_name","Portable profile");
    return who;
}
static bool account_export_has_import(void) {
    char path[PATH_CAP];
    path_join(path,account_import.destination,PENDING);
    if(exists(path))return false;
    int n=snprintf(path,sizeof(path),"%s.profile-import.json",account_import.destination);
    require(n>0 && n<160,"journal path too long");
    if(exists(path))return false;
    path_join(path,account_import.destination,"profile.id");
    return exists(path);
}
static struct desk_preferences account_saved_preferences(const char *home,const void *overlay_bytes,size_t overlay_length) {
    struct desk_preferences saved=desk_preferences_default();
    char path[PATH_CAP];
    path_join(path,home,"desktop.conf");
    if(exists(path)) {
        size_t length;unsigned char *data=read_file(path,512,&length);
        require(!desk_preferences_decode(&saved,data,length),"invalid saved desktop settings");
        free(data);
    }
    if(overlay_bytes) {
        struct desk_preferences overlay;
        require(!srv_profile_preferences_decode(&overlay,overlay_bytes,overlay_length),"invalid imported desktop settings");
        unsigned supplied=srv_profile_preferences_supplied(overlay_bytes,overlay_length);
        require(!supplied || !desk_preferences_merge(&saved,&overlay,supplied),"cannot combine saved desktop settings");
    }
    return saved;
}
static cJSON *complete_preferences(struct desk_preferences saved) {
    char json[512];
    int length=srv_profile_preferences_encode(&saved,json,sizeof(json));
    require(length>0,"cannot export saved desktop settings");
    cJSON *prefs=parse((unsigned char *)json,(size_t)length);
    /* A backup includes defaults, since omitted keys preserve the recipient's values. */
    if(!cJSON_GetObjectItemCaseSensitive(prefs,"image_wallpaper"))addnum(prefs,"image_wallpaper",saved.image_wallpaper);
    if(!cJSON_GetObjectItemCaseSensitive(prefs,"wallpaper_layout"))addnum(prefs,"wallpaper_layout",saved.wallpaper_layout);
    if(!cJSON_GetObjectItemCaseSensitive(prefs,"wallpaper_mode"))addnum(prefs,"wallpaper_mode",saved.wallpaper_mode);
    if(!cJSON_GetObjectItemCaseSensitive(prefs,"slideshow_mask"))addnum(prefs,"slideshow_mask",saved.slideshow_mask);
    if(!cJSON_GetObjectItemCaseSensitive(prefs,"slideshow_minutes"))addnum(prefs,"slideshow_minutes",saved.slideshow_minutes);
    if(!cJSON_GetObjectItemCaseSensitive(prefs,"daylight_wallpaper"))addnum(prefs,"daylight_wallpaper",saved.daylight_wallpaper);
    return prefs;
}
static cJSON *account_export_preferences(const char *home,bool imported) {
    unsigned char *data=NULL;size_t length=0;
    if(imported) {
        char path[PATH_CAP];path_join(path,account_import.destination,".config/srvros/portable.json");
        data=read_file(path,4096,&length);
    }
    struct desk_preferences saved=account_saved_preferences(home,data,length);
    free(data);
    if(desk_wallpaper_is_custom(saved.image_wallpaper))saved.image_wallpaper=0;
    saved.slideshow_mask &= DESK_WALLPAPER_BUILTIN_MASK;
    if(saved.wallpaper_mode==DESK_WALLPAPER_SLIDESHOW && !desk_wallpaper_slideshow_ready(saved.slideshow_mask))
        saved.wallpaper_mode=DESK_WALLPAPER_PICTURE;
    return complete_preferences(saved);
}
static void stream_export(const char *home,const char *output,int count,char **paths,const char *expected,const char *reviewed_id){
    bool signed_in=account_import.uid!=0;
    if(!signed_in)home_valid(home);
    bool imported=signed_in && account_export_has_import();
    struct bundle b={0};
    require(count<=MAX_FILES,"too many documents");
    for(int i=0;i<count;i++){
        static const char imported_prefix[]="portable-profile/";
        const char *path=paths[i];
        if(signed_in && !strncmp(path,imported_prefix,sizeof(imported_prefix)-1)) {
            require(imported,"imported documents require a completed profile");
            path+=sizeof(imported_prefix)-1;
        }
        document_path(path);
        for(int k=0;k<i;k++)collision(b.paths[k],path);
        b.paths[i]=path;
    }
    cJSON *who,*prefs;
    if(signed_in) {
        if(imported)who=export_identity(account_import.destination);
        else {
            char id[37];
            if(reviewed_id) {
                require(srv_profile_session_id_valid(reviewed_id),"invalid reviewed profile identity");
                strcpy(id,reviewed_id);
            } else new_uuid(id);
            who=object();addstr(who,"id",id);addstr(who,"display_name",account_import.alias);
        }
        if(reviewed_id)require(!strcmp(str(get(who,"id")),reviewed_id),"profile identity changed since review");
        prefs=account_export_preferences(home,imported);
    } else {
        char path[PATH_CAP];
        who=export_identity(home);
        path_join(path,home,".config/srvros/portable.json");prefs=read_json(path,4096);
    }
    preferences(prefs);
    cJSON *wallpaper=cJSON_GetObjectItemCaseSensitive(prefs,"image_wallpaper");
    if(wallpaper && desk_wallpaper_is_custom((unsigned)wallpaper->valuedouble))
        cJSON_DeleteItemFromObjectCaseSensitive(prefs,"image_wallpaper");
    cJSON *mask=cJSON_GetObjectItemCaseSensitive(prefs,"slideshow_mask");
    if(mask) {
        unsigned builtin=(unsigned)mask->valuedouble & DESK_WALLPAPER_BUILTIN_MASK;
        cJSON_SetNumberValue(mask,builtin);
        cJSON *mode=cJSON_GetObjectItemCaseSensitive(prefs,"wallpaper_mode");
        if(mode && mode->valueint==DESK_WALLPAPER_SLIDESHOW && !desk_wallpaper_slideshow_ready(builtin))
            cJSON_SetNumberValue(mode,DESK_WALLPAPER_PICTURE);
    }
    cJSON *j=object();addstr(j,"format",FORMAT);addnum(j,"schema_version",2);attach(j,"profile",who);attach(j,"preferences",prefs);cJSON *docs=cJSON_CreateArray();attach(j,"documents",docs);b.json=j;struct export_source sources[MAX_FILES];
    /* 64 sources plus stdout/stderr and the output fit SRV_OPEN_MAX=67. */
#ifdef SRVROS_PROFILE_HOST_TEST
    if(count==MAX_FILES)require(!close(0),"cannot release unused input descriptor");
#endif
    for(int i=0;i<count;i++){unsigned k=b.count++;sources[k].path=paths[i];sources[k].fd=open_document(home,paths[i],&sources[k].initial);b.sizes[k]=(size_t)sources[k].initial.size;b.total+=b.sizes[k];require(b.total<=PROFILE_STREAM_TOTAL,"aggregate size exceeds limit");require(!profile_stream_hash(sources[k].fd,0,b.sizes[k],b.hashes[k]),"source read failed");stable_document(home,sources[k].path,&sources[k]);cJSON *d=object();addstr(d,"path",b.paths[k]);addnum(d,"size",(unsigned)b.sizes[k]);addstr(d,"sha256",b.hashes[k]);require(cJSON_AddItemToArray(docs,d),"out of memory");}
    char *metadata=json_text(j),hash[65];stream_export_pass(home,&b,sources,metadata,-1,hash);stream_export_verify(home,&b,sources);
    if(!output){close_sources(sources,b.count);review_output("export",hash,&b,NULL,NULL);return;}
    if(expected)require(!strcmp(hash,expected),"source changed since review");
    char absolute[PATH_CAP];
    absolute_path(absolute,output);parents(absolute);
    profile_stream_handle fd=profile_stream_open_new(absolute);
    require(fd>=0,"destination exists or cannot create");
    const char *stop=getenv("SRVROS_PROFILE_STOP_AFTER");
    if(stop&&!strcmp(stop,"export-partial")){unsigned char header[24];struct profile_sha256_ctx ignored;profile_sha256_init(&ignored);stream_export_header(metadata,header);stream_output_bytes(fd,header,24,&ignored);stream_output_bytes(fd,metadata,strlen(metadata),&ignored);require(!profile_stream_sync(fd)&&!profile_stream_close(fd),"export flush failed");close_sources(sources,b.count);char parent[PATH_CAP];strcpy(parent,absolute);*strrchr(parent,'/')=0;flush_dir(*parent?parent:"/");checkpoint("export-partial");}
#ifdef SRVROS_PROFILE_HOST_TEST
    if(getenv("SRVROS_PROFILE_TEST_EXPORT_PAUSE"))raise(SIGSTOP);
#endif
    char written[65];stream_export_pass(home,&b,sources,metadata,fd,written);require(!strcmp(written,hash),"source changed during export");stream_export_verify(home,&b,sources);struct profile_stream_info created;uint64_t output_size=24u+strlen(metadata)+b.total;require(!profile_stream_sync(fd)&&!profile_stream_stat(fd,&created)&&stream_info_regular(&created)&&created.inode&&created.size==output_size&&!profile_stream_close(fd),"export flush or stat failed");
#ifdef SRVROS_PROFILE_HOST_TEST
    if(getenv("SRVROS_PROFILE_TEST_OUTPUT_PAUSE"))raise(SIGSTOP);
#endif
    verify_stream_file(absolute,output_size,hash,&created);close_sources(sources,b.count);char parent[PATH_CAP];strcpy(parent,absolute);*strrchr(parent,'/')=0;flush_dir(*parent?parent:"/");flush_all();puts("profile: exported");
}
#include "restore.inc"

static void preview_import(const char *source,const char *home,const char *alias,const char *selection,const char *expected){
    struct transaction t={0};transaction_paths(&t,home);char absolute[PATH_CAP],reviewed[65];absolute_path(absolute,source);t.bundle=stream_open(absolute,expected);const char *hash=t.bundle.source_hash;
    if(account_import.uid && account_export_has_import()) {
        if(selection)review_restore(&t.bundle,selection,NULL);
        else {
            cJSON *out=review_data("import",hash,&t.bundle,home,restore_binding());
            require(cJSON_AddBoolToObject(out,"restore",1)!=NULL,"out of memory");
            puts(json_text(out));
        }
        return;
    }
    if(selection){select_account_items(&t.bundle,selection,reviewed);hash=reviewed;}
    require(!exists(home)&&!exists(t.journal),"destination or pending journal exists; use recover");
    unsigned uid=account_import.uid,gid=account_import.gid;if(!uid)reserve_numbers(home,&uid,&gid,0);t.binding=object();addstr(t.binding,"alias",alias);addnum(t.binding,"uid",uid);addnum(t.binding,"gid",gid);binding_valid(t.binding);binding_collisions(home,str(get(get(t.bundle.json,"profile"),"id")),t.binding);manifest(&t,object());review_output("import",hash,&t.bundle,home,t.binding);
}
static void reviewed_import(const char *source,const char *home,const char *alias,const char *uid,const char *gid,const char *hash){unsigned u,g;home_valid(home);reserve_numbers(home,&u,&g,binding_number(uid));import_profile(source,home,alias,uid,gid,hash,NULL);}

static void new_uuid(char out[37]){unsigned char bytes[16];long n;
#ifdef SRVROS_PROFILE_HOST_TEST
    const char *fault=getenv("SRVROS_PROFILE_TEST_RANDOM");if(fault&&!strcmp(fault,"error"))n=-1;else if(fault&&!strcmp(fault,"short"))n=15;else{int fd=open("/dev/urandom",O_RDONLY);require(fd>=0,"random source unavailable");n=read(fd,bytes,sizeof(bytes));require(!close(fd),"random source close failed");}
#else
    n=srv_random(bytes,sizeof(bytes),0);
#endif
    require(n==(long)sizeof(bytes),"random source failed or returned short data");bytes[6]=(bytes[6]&15)|0x40;bytes[8]=(bytes[8]&63)|0x80;
    snprintf(out,37,"%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",bytes[0],bytes[1],bytes[2],bytes[3],bytes[4],bytes[5],bytes[6],bytes[7],bytes[8],bytes[9],bytes[10],bytes[11],bytes[12],bytes[13],bytes[14],bytes[15]);
}
static void creation_preflight(struct transaction *t,const char *home,const char *alias,unsigned uid,unsigned gid,const char *id){transaction_paths(t,home);require(!exists(home)&&!exists(t->journal),"destination or pending journal exists; use recover");t->binding=object();addstr(t->binding,"alias",alias);addnum(t->binding,"uid",uid);addnum(t->binding,"gid",gid);binding_valid(t->binding);binding_collisions(home,id,t->binding);}
static void preview_create(const char *home,const char *alias,const char *name){struct transaction t={0};home_valid(home);unsigned uid,gid;reserve_numbers(home,&uid,&gid,0);char id[37];new_uuid(id);cJSON *j=create_bundle(id,name);char *text=json_text(j),hash[65];profile_sha256(text,strlen(text),hash);free(text);t.bundle=validate_creation(j,hash);creation_preflight(&t,home,alias,uid,gid,id);manifest(&t,object());review_output("create",hash,&t.bundle,home,t.binding);}
static void reviewed_create(const char *home,const char *alias,const char *name,const char *uid_arg,const char *gid_arg,const char *id,const char *hash){struct transaction t={0};unsigned uid=binding_number(uid_arg),gid=binding_number(gid_arg),unused_uid,unused_gid;home_valid(home);reserve_numbers(home,&unused_uid,&unused_gid,uid);cJSON *bundle=create_bundle(id,name);t.bundle=validate_creation(bundle,hash);creation_preflight(&t,home,alias,uid,gid,id);cJSON *journal=object();addstr(journal,"format","srvros-profile-create-v1");addstr(journal,"home",home);addstr(journal,"profile_id",id);attach(journal,"bundle",cJSON_Duplicate(bundle,1));addstr(journal,"sha256",hash);attach(journal,"binding",cJSON_Duplicate(t.binding,1));manifest(&t,journal);char *text=json_text(journal);require(strlen(text)<=4096,"journal too large");write_new(t.journal,text,strlen(text));flush_dir(t.parent);checkpoint("journal");run_transaction(&t,0);}
static void inspect_profile(const char *source){struct bundle b=stream_open(source,NULL);cJSON *out=object();attach(out,"profile",cJSON_Duplicate(get(b.json,"profile"),1));attach(out,"preferences",cJSON_Duplicate(get(b.json,"preferences"),1));addnum(out,"bytes",(unsigned)b.total);cJSON *docs=cJSON_CreateArray();attach(out,"documents",docs);for(unsigned i=0;i<b.count;i++)require(cJSON_AddItemToArray(docs,cJSON_CreateString(b.paths[i])),"out of memory");addstr(out,"authentication","not provided; confirm bundle source before import");char *s=json_text(out);puts(s);}
static void activate_profile(const char *home){home_valid(home);char path[PATH_CAP],id[37];path_join(path,home,PENDING);require(!exists(path),"profile import pending; run recover");marker_read(home,id);path_join(path,home,".config/srvros/portable.json");cJSON *prefs=read_json(path,4096);preferences(prefs);struct srv_profile_session session;struct srv_profile_environment env;require(srv_profile_session_init(&session,home,id)&&srv_profile_environment_init(&env,&session,"/fat/bin:/bin"),"invalid activation environment");char arg[128];int n=snprintf(arg,sizeof(arg),"--profile=%s",home);require(n>0&&(size_t)n<sizeof(arg),"activation argument too long");char *args[]={"/fat/bin/deskd",arg,"--apps-trace",NULL};execve(args[0],args,env.envp);fail("cannot execute deskd");}
static void memory_at_exit(void){profile_memory_report("exit");}
int main(int argc,char **argv){
    profile_memory_init();atexit(memory_at_exit);
    if((argc==3&&!strcmp(argv[1],"preview-account-import")) ||
       (argc==5&&!strcmp(argv[1],"preview-account-selection"))) {
        init_account_profile();
        preview_import(argv[2],account_import.destination,account_import.alias,
            argc==5?argv[3]:NULL,argc==5?argv[4]:NULL);
    } else if((argc==4&&!strcmp(argv[1],"account-import-reviewed")) ||
              (argc==5&&!strcmp(argv[1],"account-import-selection"))) {
        init_account_profile();
        char uid[16],gid[16];
        snprintf(uid,sizeof(uid),"%u",account_import.uid);
        snprintf(gid,sizeof(gid),"%u",account_import.gid);
        if(argc==5 && account_export_has_import()) {
            char source[PATH_CAP];absolute_path(source,argv[2]);
            struct bundle bundle=stream_open(source,NULL);
            review_restore(&bundle,argv[3],argv[4]);
        } else import_profile(argv[2],account_import.destination,account_import.alias,uid,gid,argv[argc-1],
            argc==5?argv[3]:NULL);
    } else if(argc==2&&(!strcmp(argv[1],"account-recover") || !strcmp(argv[1],"check-account-recover"))) {
        init_account_profile();
        bool check=!strcmp(argv[1],"check-account-recover");
        if(!recover_restore(check))recover_profile(account_import.destination,check);
    } else if((argc==2&&!strcmp(argv[1],"preview-account-rollback")) ||
              (argc==3&&!strcmp(argv[1],"account-rollback-reviewed"))) {
        init_account_profile();
        review_rollback(argc==3?argv[2]:NULL);
    } else if((argc==2&&!strcmp(argv[1],"account-history")) ||
              (argc==3&&!strcmp(argv[1],"account-discard-history"))) {
        init_account_profile();
        account_history(argc==3?argv[2]:NULL);
    } else if(argc>=2&&!strcmp(argv[1],"preview-account-export")) {
        const char *home=init_account_profile();
        stream_export(home,NULL,argc-2,argv+2,NULL,NULL);
    } else if(argc>=5&&!strcmp(argv[1],"account-export-reviewed")) {
        const char *home=init_account_profile();
        stream_export(home,argv[2],argc-5,argv+5,argv[4],argv[3]);
    } else if(argc>=4&&!strcmp(argv[1],"export"))stream_export(argv[2],argv[3],argc-4,argv+4,NULL,NULL);
    else if(argc>=3&&!strcmp(argv[1],"preview-export"))stream_export(argv[2],NULL,argc-3,argv+3,NULL,NULL);
    else if(argc>=5&&!strcmp(argv[1],"export-reviewed"))stream_export(argv[2],argv[3],argc-5,argv+5,argv[4],NULL);
    else if(argc==5&&!strcmp(argv[1],"preview-import"))preview_import(argv[2],argv[3],argv[4],NULL,NULL);
    else if(argc==8&&!strcmp(argv[1],"import-reviewed"))reviewed_import(argv[2],argv[3],argv[4],argv[5],argv[6],argv[7]);
    else if(argc==5&&!strcmp(argv[1],"preview-create"))preview_create(argv[2],argv[3],argv[4]);
    else if(argc==9&&!strcmp(argv[1],"create-reviewed"))reviewed_create(argv[2],argv[3],argv[4],argv[5],argv[6],argv[7],argv[8]);
    else if(argc==3&&!strcmp(argv[1],"inspect"))inspect_profile(argv[2]);
    else if(argc==7&&!strcmp(argv[1],"import"))import_profile(argv[2],argv[3],argv[4],argv[5],argv[6],NULL,NULL);
    else if(argc==3&&!strcmp(argv[1],"recover"))recover_profile(argv[2],0);
    else if(argc==3&&!strcmp(argv[1],"check-recover"))recover_profile(argv[2],1);
    else if(argc==3&&!strcmp(argv[1],"activate"))activate_profile(argv[2]);
    else fail("usage: profile export HOME OUTPUT [Documents/FILE ...] | inspect BUNDLE | import BUNDLE HOME ALIAS UID GID | recover HOME | activate HOME | preview-account-import BUNDLE | account-import-reviewed BUNDLE HASH | account-recover | check-account-recover | preview-account-export [DOCUMENT ...] | account-export-reviewed OUTPUT UUID SHA256 [DOCUMENT ...]");
    return 0;
}
