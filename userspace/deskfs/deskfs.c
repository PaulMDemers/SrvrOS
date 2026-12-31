#include <srvros/desktop_file.h>
#include <srvros/sys.h>
#include <dirent.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <signal.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include "content.h"

_Static_assert(DESK_FILE_COPY_BYTES==SRV_FILE_DUPLICATE_MAX,"worker/kernel duplicate limit");
static unsigned char input[DESK_FILE_BYTES];
static _Alignas(struct desk_file_entry) unsigned char output[DESK_FILE_BYTES];
static int transfer(int fd,void *buffer,size_t length,int writing) {
    char *p=buffer;
    while(length) { long n=writing?srv_write(fd,p,length):srv_read(fd,p,length);if(n<=0) return -1;p+=n;length-=n; }
    return 0;
}
static bool same_snapshot(const struct stat *a,const struct stat *b) {
    return a->st_dev==b->st_dev && a->st_ino==b->st_ino && a->st_size==b->st_size &&
           a->st_mtime==b->st_mtime && (a->st_mode&S_IFMT)==(b->st_mode&S_IFMT);
}
static unsigned read_file(const char *path,unsigned char *data,uint32_t *length,struct stat *named,
                          struct desk_file_identity expected) {
    struct stat st;
    if(stat(path,named)) return errno==ENOENT?DESK_FILE_NOT_FOUND:DESK_FILE_IO;
    if((expected.device || expected.inode) &&
       (named->st_dev!=expected.device || named->st_ino!=expected.inode))return DESK_FILE_CHANGED;
    /* open currently folds read failures into ENOENT. An existing directory
     * entry must never be mistaken for a missing file after a data I/O error. */
    int fd=open(path,O_RDONLY);if(fd<0) return DESK_FILE_IO;
    if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<0 || (uint64_t)st.st_size>DESK_FILE_BYTES) {
        close(fd);return DESK_FILE_TOO_LARGE;
    }
    if(!same_snapshot(named,&st)) { close(fd);return DESK_FILE_CHANGED; }
    *length=0;
    while(*length<(uint32_t)st.st_size) {
        ssize_t n=read(fd,data+*length,(size_t)st.st_size-*length);
        if(n<=0) { close(fd);return DESK_FILE_IO; } *length+=n;
    }
    bool stable=!fstat(fd,&st) && same_snapshot(named,&st) && !stat(path,&st) && same_snapshot(named,&st);
    if(close(fd)) return DESK_FILE_IO;
    return stable?DESK_FILE_OK:DESK_FILE_CHANGED;
}
/* Copies verify bounded streams, independently of the editor's 64 KiB buffer.
 * Opening a source fd takes a stable read snapshot; close it before invoking the
 * guarded namespace operation, which rejects open-file conflicts. */
static unsigned file_checksum(const char *path,uint64_t *length,uint32_t *checksum,const struct desk_file_change *expected) {
    struct stat st;if(stat(path,&st)) return errno==ENOENT?DESK_FILE_NOT_FOUND:DESK_FILE_IO;
    if(!S_ISREG(st.st_mode) || st.st_size<0 || (uint64_t)st.st_size>DESK_FILE_COPY_BYTES) return DESK_FILE_TOO_LARGE;
    if(expected && (st.st_dev!=expected->device || st.st_ino!=expected->inode ||
       (uint64_t)st.st_size!=expected->size || (uint64_t)st.st_mtime!=expected->modified)) return DESK_FILE_CHANGED;
    struct stat named=st;
    int fd=open(path,O_RDONLY);if(fd<0) return DESK_FILE_IO;
    unsigned result=DESK_FILE_OK;uint64_t total=0;uint32_t crc=~0u;
    if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<0 || (uint64_t)st.st_size>DESK_FILE_COPY_BYTES) result=DESK_FILE_IO;
    if(!result && !same_snapshot(&named,&st)) result=DESK_FILE_CHANGED;
    while(!result && total<(uint64_t)st.st_size) {
        size_t bytes=(uint64_t)st.st_size-total;if(bytes>sizeof(output)) bytes=sizeof(output);
        ssize_t n=read(fd,output,bytes);
        if(n<=0 || (size_t)n>bytes) result=DESK_FILE_IO;
        else { crc=desk_file_crc_update(crc,output,(uint32_t)n);total+=n; }
    }
    if(!result && (fstat(fd,&st) || !same_snapshot(&named,&st) || stat(path,&st) || !same_snapshot(&named,&st)))
        result=DESK_FILE_CHANGED;
    if(close(fd)) result=DESK_FILE_IO;
    if(!result) { *length=total;*checksum=~crc; }return result;
}
static bool storage_change_committed(void) {
    /* exFAT commits each successful mutation to its volume. Only a privileged
     * worker can request the existing additional system-wide flush. */
    return geteuid()!=0 || srv_sync()==0;
}
static unsigned change_file(const struct desk_file_request *q) {
    struct desk_file_change change;memcpy(&change,input,sizeof(change));
    if(!change.device || !change.inode || change.directory>1 || change.reserved || !memchr(change.destination,0,sizeof(change.destination)) ||
        (q->operation!=DESK_FILE_DELETE && change.destination[0]!='/')) return DESK_FILE_INVALID;
    struct srv_file_change request={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(request),
        .operation=q->operation==DESK_FILE_RENAME?SRV_FILE_RENAME:q->operation==DESK_FILE_DELETE?SRV_FILE_DELETE:SRV_FILE_DUPLICATE,
        .expected_device=change.device,.expected_inode=change.inode,.expected_size=change.size,.expected_mtime=change.modified,.expected_type=change.directory,
        .path=q->path,.destination=change.destination};
    uint32_t expected_crc=0;
    if(q->operation==DESK_FILE_COPY) {
        if(change.directory || change.size>DESK_FILE_COPY_BYTES) return DESK_FILE_TOO_LARGE;
        uint64_t length=0;unsigned status=file_checksum(q->path,&length,&expected_crc,&change);if(status) return status;
        if(length!=change.size) return DESK_FILE_CHANGED;
    }
    long result=srv_file_change(&request);
    if(result==SRV_FILE_CHANGED) return DESK_FILE_CHANGED;
    if(result==SRV_FILE_EXISTS) return DESK_FILE_EXISTS;
    if(result==SRV_FILE_BUSY) return DESK_FILE_BUSY;
    if(result==SRV_FILE_LIMIT) return DESK_FILE_TOO_LARGE;
    if(result==SRV_FILE_INVALID) return DESK_FILE_INVALID;
    if(result || !storage_change_committed()) return DESK_FILE_IO;
    struct stat st;
    if(q->operation==DESK_FILE_DELETE) return stat(q->path,&st)<0 && errno==ENOENT?DESK_FILE_OK:DESK_FILE_IO;
    if(stat(change.destination,&st) || (uint64_t)st.st_size!=change.size || !!S_ISDIR(st.st_mode)!=!!change.directory) return DESK_FILE_IO;
    if(q->operation==DESK_FILE_RENAME && (st.st_dev!=change.device || st.st_ino!=change.inode ||
        !(stat(q->path,&st)<0 && errno==ENOENT))) return DESK_FILE_IO;
    if(q->operation==DESK_FILE_COPY) {
        uint32_t crc=0;uint64_t length=0;
        if(file_checksum(change.destination,&length,&crc,NULL) || length!=change.size || crc!=expected_crc) return DESK_FILE_IO;
    }
    return DESK_FILE_OK;
}
static int same_document(const struct stat *st, const struct desk_file_entry *entry) {
    return S_ISREG(st->st_mode) && st->st_dev==entry->device && (uint64_t)st->st_ino == entry->inode &&
           (uint64_t)st->st_size == entry->size && (uint64_t)st->st_mtime == entry->modified;
}

static void identify(const struct desk_file_request *q, struct desk_file_response *r) {
    unsigned attempts = CONTENT_FILES, remaining = CONTENT_BATCH_LIMIT;
    r->count = q->length / sizeof(struct desk_file_entry);
    r->length = r->count * sizeof(struct desk_file_type);
    memset(output, 0, r->length);
    for (unsigned i = 0; i < r->count && attempts && remaining; ++i) {
        struct desk_file_entry entry;
        memcpy(&entry, input + i * sizeof(entry), sizeof(entry));
        if (entry.directory || entry.reserved || !entry.device || !entry.inode || !entry.size ||
            entry.size > CONTENT_FILE_LIMIT || entry.size > remaining ||
            !entry.name[0] || entry.name[0] == '.' || !memchr(entry.name, 0, sizeof(entry.name)) ||
            strchr(entry.name, '/')) continue;
        char path[DESK_FILE_PATH];
        int n = snprintf(path, sizeof(path), "%s%s%s", q->path, !strcmp(q->path, "/") ? "" : "/", entry.name);
        if (n < 0 || (size_t)n >= sizeof(path)) continue;
        --attempts;
        struct stat st;
        if (lstat(path, &st) || !same_document(&st, &entry)) continue;
        remaining -= (unsigned)entry.size;
        int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
        if (fd < 0) continue;
        unsigned char sample[CONTENT_SAMPLE + 1];
        size_t want = entry.size < CONTENT_SAMPLE ? (size_t)entry.size : CONTENT_SAMPLE;
        int valid = !fstat(fd, &st) && same_document(&st, &entry) &&
                    read(fd, sample, want) == (ssize_t)want;
        if (close(fd) || !valid || lstat(path,&st) || !same_document(&st,&entry)) continue;
        sample[want] = 0;
        const char *mime = content_type(sample, want, want == entry.size);
        if (mime && strlen(mime) < sizeof(struct desk_file_type))
            strcpy((char *)output + i * sizeof(struct desk_file_type), mime);
    }
}

static void perform(const struct desk_file_request *q,struct desk_file_response *r) {
    *r=(struct desk_file_response){.magic=DESK_FILE_MAGIC,.id=q->id};
    if(q->operation==DESK_FILE_IDENTIFY) identify(q,r);
    else if(q->operation==DESK_FILE_READ) {
        struct stat st;
        r->status=read_file(q->path,output,&r->length,&st,q->expected);
        if(!r->status) r->identity=(struct desk_file_identity){st.st_dev,st.st_ino};
    } else if(q->operation==DESK_FILE_WRITE) {
        struct stat st;
        uint32_t bytes=0;
        unsigned status=read_file(q->path,output,&bytes,&st,(struct desk_file_identity){0});
        struct srv_file_change publish={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(publish),
            .operation=SRV_FILE_PUBLISH,.path=q->path,.data=input,.length=q->length};
        if(q->flags&DESK_FILE_EXPECT_EXISTING) {
            if(status || !q->expected.device || !q->expected.inode || st.st_dev!=q->expected.device ||
               st.st_ino!=q->expected.inode || desk_file_crc(output,bytes)!=q->expected_crc)
                r->status=DESK_FILE_CHANGED;
            else {
                publish.expected_device=st.st_dev;publish.expected_inode=st.st_ino;
                publish.expected_size=st.st_size;publish.expected_mtime=st.st_mtime;
            }
        } else if((q->expected.device || q->expected.inode) &&
                  (status || st.st_dev!=q->expected.device || st.st_ino!=q->expected.inode)) {
            r->status=DESK_FILE_CHANGED;
        } else if(!status) {
            r->identity=(struct desk_file_identity){st.st_dev,st.st_ino};
            r->existing_crc=desk_file_crc(output,bytes);r->status=DESK_FILE_EXISTS;
        } else if(status!=DESK_FILE_NOT_FOUND) r->status=status;
        if(!r->status) {
            long result=srv_file_change(&publish);
            if(result==SRV_FILE_CHANGED || result==SRV_FILE_EXISTS) r->status=DESK_FILE_CHANGED;
            else if(result || !storage_change_committed() ||
                    read_file(q->path,output,&bytes,&st,(struct desk_file_identity){0})!=DESK_FILE_OK ||
                    (publish.expected_device && (st.st_dev!=publish.expected_device || st.st_ino!=publish.expected_inode)) ||
                    bytes!=q->length || memcmp(output,input,bytes)) r->status=DESK_FILE_IO;
            else r->identity=(struct desk_file_identity){st.st_dev,st.st_ino};
        }
    } else if(q->operation==DESK_FILE_MKDIR) {
        if(mkdir(q->path,0755)) r->status=DESK_FILE_IO;
        else if(!storage_change_committed()) r->status=DESK_FILE_IO;
    } else if(q->operation==DESK_FILE_LIST) {
        /* OPEN_MODE resolves every component and publishes the directory fd
         * under one filesystem admission. POSIX open would first run a
         * separate PATH_CONTEXT lookup, then repeat it in OPEN_MODE; another
         * screenshot/commit can interpose between those two gated calls. The
         * protocol already owns an absolute, terminated path. Keep resolution,
         * O_DIRECTORY and CLOEXEC checks in the existing kernel operation. */
        int fd=srv_open_mode(q->path,SRV_OPEN_READ|SRV_OPEN_DIRECTORY|SRV_OPEN_CLOEXEC);
        if(fd<0)r->status=DESK_FILE_IO;
        else {
            if(q->expected.device || q->expected.inode) {
                struct stat directory;
                if(fstat(fd,&directory) || directory.st_dev!=q->expected.device || directory.st_ino!=q->expected.inode) {
                    close(fd);r->status=DESK_FILE_CHANGED;return;
                }
            }
            struct desk_file_entry *entries=(struct desk_file_entry *)output;
            struct srv_dirent_info batch[SRV_DIRECTORY_BATCH_MAX];int done=0;
            uint32_t skip=q->flags==DESK_FILE_LIST_PAGE?q->list_offset:0;
            while(!done) {
                long count=srv_directory(SRV_DIRECTORY_READ_INFO,fd,batch,sizeof(batch));
                if(count<0 || count>SRV_DIRECTORY_BATCH_MAX){r->status=DESK_FILE_IO;break;}
                /* READ_INFO fills the supplied batch or reaches EOF. A short
                 * terminal batch needs no second gated syscall just to learn
                 * EOF again; accepted entries still undergo every check below. */
                done=count<SRV_DIRECTORY_BATCH_MAX;
                for(long i=0;i<count;i++) {
                    const struct srv_dirent_info *info=&batch[i];const struct srv_dirent *entry=&info->entry;
                    if(!memchr(entry->name,0,sizeof(entry->name)) || entry->type>2){r->status=DESK_FILE_IO;done=1;break;}
                    if(!strcmp(entry->name,".") || !strcmp(entry->name,".."))continue;
                    char path[DESK_FILE_PATH];int n=snprintf(path,sizeof(path),"%s%s%s",q->path,!strcmp(q->path,"/")?"":"/",entry->name);
                    if(n<0 || (size_t)n>=sizeof(path)){r->truncated=1;continue;}
                    size_t len=strlen(entry->name);
                    if(len>=sizeof(entries[0].name)){r->truncated=1;continue;}
                    struct desk_file_entry item={.directory=entry->type==1,.size=info->size,
                        .inode=entry->inode,.device=info->device,.modified=info->modified};
                    if(!item.device || !item.inode){r->status=DESK_FILE_IO;done=1;break;}
                    if(entry->type==2) {
                        /* Only show links whose resolved target is accessible.
                         * Preserve the name so opening it uses normal lookup. */
                        struct stat st;
                        if(stat(path,&st) || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode)))continue;
                        item.directory=S_ISDIR(st.st_mode)?1:0;
                        item.size=st.st_size;item.modified=st.st_mtime;
                        item.device=st.st_dev;item.inode=st.st_ino;
                    }
                    if(skip){skip--;continue;}
                    if(r->count==DESK_FILE_ENTRIES){r->truncated=1;done=1;break;}
                    memcpy(item.name,entry->name,len);
                    entries[r->count++]=item;
                }
            }
            if(close(fd))r->status=DESK_FILE_IO;
            r->length=r->count*sizeof(*entries);
        }
    } else if(q->operation==DESK_FILE_STAT) {
        struct desk_file_probe probe;memcpy(&probe,input,sizeof(probe));struct stat st;
        if(!!probe.device!=!!probe.inode) r->status=DESK_FILE_INVALID;
        else if(stat(q->path,&st)) r->status=errno==ENOENT?DESK_FILE_NOT_FOUND:DESK_FILE_IO;
        else if(probe.inode && (probe.device!=st.st_dev || probe.inode!=(uint64_t)st.st_ino)) r->status=DESK_FILE_CHANGED;
        else if(st.st_size<0) r->status=DESK_FILE_INVALID;
        else {
            struct desk_file_info info={.device=st.st_dev,.inode=st.st_ino,.size=st.st_size,.modified=st.st_mtime,
                .kind=S_ISREG(st.st_mode)?DESK_FILE_KIND_FILE:S_ISDIR(st.st_mode)?DESK_FILE_KIND_FOLDER:DESK_FILE_KIND_OTHER,
                .permissions=st.st_mode&0777};
            memcpy(output,&info,sizeof(info));r->length=sizeof(info);
        }
    } else if(q->operation>=DESK_FILE_RENAME && q->operation<=DESK_FILE_COPY) r->status=change_file(q);
    else r->status=DESK_FILE_INVALID;
    if(r->status) r->length=r->count=0;
    r->crc=desk_file_crc(output,r->length);
}
int main(void) {
    srv_signal_config(SIGPIPE,SRV_SIGNAL_IGNORE);
    for(;;) {
        struct desk_file_request q;
        if(transfer(0,&q,sizeof(q),0)) return 0;
        if(q.magic!=DESK_FILE_MAGIC || q.length>DESK_FILE_BYTES || q.path[0]!='/' ||
           !memchr(q.path,0,sizeof(q.path)) || !desk_file_payload_valid(q.operation,q.length,q.flags)) return 1;
        if(q.length && transfer(0,input,q.length,0)) return 1;
        struct desk_file_response r;perform(&q,&r);
        if(transfer(1,&r,sizeof(r),1) || (r.length && transfer(1,output,r.length,1))) return 0;
    }
}
