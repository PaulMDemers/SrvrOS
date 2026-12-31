#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdlib.h>
#include <fcntl.h>
#include <stdarg.h>
#include <unistd.h>
static unsigned legacy_directory_opens,native_directory_opens;
static uid_t worker_uid;
static uid_t worker_geteuid(void) { return worker_uid; }
static int fail_directory_open;
static int worker_posix_open(const char *path,int flags,...) {
    mode_t mode=0;
    if(flags&O_CREAT) {va_list args;va_start(args,flags);mode=(mode_t)va_arg(args,int);va_end(args);}
    legacy_directory_opens+=(flags&O_DIRECTORY)!=0;
    return open(path,flags,mode);
}
#define open worker_posix_open
#define geteuid worker_geteuid
#define main deskfs_guest_main
#include "../userspace/deskfs/deskfs.c"
#undef main
#undef open
#undef geteuid
long srv_open_mode(const char *path,uint64_t flags) {
    /* The real worker must enter the atomic resolver/open contract directly;
     * a separate libc path resolver can lose the next quiescent storage turn. */
    assert(flags==(SRV_OPEN_READ|SRV_OPEN_DIRECTORY|SRV_OPEN_CLOEXEC));
    native_directory_opens++;
    if(fail_directory_open)return SRV_ERR_IO;
    return open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
}
static int write_failure,sync_failure,writes,corrupt_copy;
static unsigned batch_calls,synthetic_entries,synthetic_at,synthetic_failure,synthetic_malformed;
static DIR *listing_dir;
long srv_directory(uint64_t operation,int fd,void *buffer,size_t capacity) {
    assert(operation==SRV_DIRECTORY_READ_INFO && capacity==SRV_DIRECTORY_BATCH_MAX*sizeof(struct srv_dirent_info));
    batch_calls++;struct srv_dirent_info *out=buffer;unsigned count=0;
    if(synthetic_entries) {
        if(synthetic_malformed==1)return SRV_DIRECTORY_BATCH_MAX+1;
        if(synthetic_failure && batch_calls==synthetic_failure)return SRV_ERR_IO;
        while(count<SRV_DIRECTORY_BATCH_MAX && synthetic_at<synthetic_entries) {
            out[count]=(struct srv_dirent_info){.device=12,.entry={.inode=synthetic_at+100,.type=synthetic_at%2},.size=synthetic_at*5,.modified=1234};
            snprintf(out[count].entry.name,sizeof(out[count].entry.name),"entry-%03u",synthetic_at++);count++;
        }
        if(count && synthetic_malformed==2)memset(out[0].entry.name,'x',sizeof(out[0].entry.name));
        if(count && synthetic_malformed==3)out[0].entry.type=3;
        return count;
    }
    if(!listing_dir){listing_dir=fdopendir(dup(fd));assert(listing_dir);}
    while(count<SRV_DIRECTORY_BATCH_MAX) {
        errno=0;struct dirent *entry=readdir(listing_dir);
        if(!entry){assert(!errno);assert(!closedir(listing_dir));listing_dir=NULL;break;}
        struct stat st;assert(!fstatat(fd,entry->d_name,&st,0));
        out[count]=(struct srv_dirent_info){.device=st.st_dev,.entry={.inode=st.st_ino,.type=S_ISDIR(st.st_mode)},.size=st.st_size,.modified=st.st_mtime};
        strcpy(out[count++].entry.name,entry->d_name);
    }
    return count;
}

long srv_fs_replace(const char *path,const void *data,size_t length) {
    writes++;if(write_failure) return -1;
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0600);if(fd<0) return -1;
    ssize_t n=write(fd,data,length);if(close(fd)) return -1;return n;
}
long srv_sync(void) { return sync_failure?-1:0; }
long srv_file_change(const struct srv_file_change *q) {
    struct stat st;
    if(q->operation==SRV_FILE_PUBLISH && !q->expected_inode) {
        if(!stat(q->path,&st)) return SRV_FILE_EXISTS;
        return srv_fs_replace(q->path,q->data,q->length)==(long)q->length?0:-1;
    }
    if(stat(q->path,&st) || st.st_dev!=q->expected_device || (uint64_t)st.st_ino!=q->expected_inode || (uint64_t)st.st_size!=q->expected_size ||
        (uint64_t)st.st_mtime!=q->expected_mtime || !!S_ISDIR(st.st_mode)!=!!q->expected_type) return SRV_FILE_CHANGED;
    if(q->operation==SRV_FILE_PUBLISH) return srv_fs_replace(q->path,q->data,q->length)==(long)q->length?0:-1;
    if(q->operation!=SRV_FILE_DELETE && !stat(q->destination,&st)) return SRV_FILE_EXISTS;
    if(q->operation==SRV_FILE_DELETE) return q->expected_type?rmdir(q->path):unlink(q->path);
    if(q->operation==SRV_FILE_RENAME) return rename(q->path,q->destination);
    int fd=open(q->destination,O_WRONLY|O_CREAT|O_EXCL,0600);if(fd<0) return -1;
    assert(q->operation==SRV_FILE_DUPLICATE && !q->data && !q->length);
    int source=open(q->path,O_RDONLY);assert(source>=0);unsigned char buffer[4096];ssize_t n;int result=0;
    while((n=read(source,buffer,sizeof(buffer)))>0) { if(corrupt_copy) buffer[0]^=1;if(write(fd,buffer,n)!=n) result=-1; }
    if(n<0) result=-1;
    if(close(source)) result=-1;
    if(close(fd)) result=-1;
    return result;
}
static void test_content(const char *dir) {
#define SAMPLE(text) content_type((const unsigned char *)(text), sizeof(text) - 1, 1)
    assert(!strcmp(SAMPLE("GIF89a"), "image/gif"));
    assert(!strcmp(SAMPLE("\xff\xd8\xff"), "image/jpeg"));
    assert(!strcmp(SAMPLE("RIFF\0\0\0\0WEBP"), "image/webp"));
    assert(!strcmp(SAMPLE("RIFF\0\0\0\0WAVE"), "audio/wav"));
    assert(!strcmp(SAMPLE("%PDF-1.7"), "application/pdf"));
    assert(!strcmp(SAMPLE("PK\003\004"), "application/zip"));
    assert(!strcmp(SAMPLE("\x1f\x8b\x08"), "application/gzip"));
    assert(!strcmp(SAMPLE("<?xml version='1.0'?>\n<svg width='1'>"), "image/svg+xml"));
    assert(!strcmp(SAMPLE("\xef\xbb\xbf <!DOCTYPE html>"), "text/html"));
    assert(!strcmp(SAMPLE("π and café\n"), "text/plain"));
    assert(!SAMPLE("\x89PNG") && !SAMPLE("\xf0\x9f") && !SAMPLE("abc\0def") && !SAMPLE(""));
    assert(!content_type((const unsigned char *)"text", 4, 0));
    unsigned char prefix[CONTENT_SAMPLE + 1];
    memset(prefix, 'x', CONTENT_SAMPLE);
    prefix[CONTENT_SAMPLE] = 0;
    assert(!content_type(prefix, CONTENT_SAMPLE, 0));
    prefix[8] = ' ';
    prefix[30] = '\n';
    assert(!strcmp(content_type(prefix, CONTENT_SAMPLE, 0), "text/plain"));
    prefix[100] = 0;
    assert(!content_type(prefix, CONTENT_SAMPLE, 0));
#undef SAMPLE
    assert(!desk_file_payload_valid(DESK_FILE_IDENTIFY, 0, 0));
    assert(!desk_file_payload_valid(DESK_FILE_IDENTIFY, sizeof(struct desk_file_entry) - 1, 0));
    assert(!desk_file_payload_valid(DESK_FILE_IDENTIFY, sizeof(struct desk_file_entry), 1));
    assert(!desk_file_payload_valid(DESK_FILE_IDENTIFY, (DESK_FILE_ENTRIES + 1) * sizeof(struct desk_file_entry), 0));

    char path[DESK_FILE_PATH], link[DESK_FILE_PATH];
    snprintf(path, sizeof(path), "%s/wrong.txt", dir);
    snprintf(link, sizeof(link), "%s/alias", dir);
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(fd >= 0 && write(fd, "\x89PNG\r\n\x1a\n", 8) == 8);
    assert(!ftruncate(fd, DESK_FILE_BYTES + 1) && !close(fd));
    assert(!symlink(path, link));
    struct stat st;
    assert(!stat(path, &st));
    struct desk_file_entry entry = {.name = "wrong.txt", .device = st.st_dev, .inode = st.st_ino,
                                    .modified = st.st_mtime, .size = st.st_size};
    struct desk_file_entry batch[CONTENT_FILES+1];
    for (unsigned i = 0; i <= CONTENT_FILES; ++i) batch[i] = entry;
    struct desk_file_request q = {.operation = DESK_FILE_IDENTIFY, .length = sizeof(batch)};
    strcpy(q.path, dir);
    struct desk_file_response r;
    assert(desk_file_payload_valid(q.operation, q.length, 0));
    memcpy(input, batch, sizeof(batch));
    perform(&q, &r);
    struct desk_file_type hints[CONTENT_FILES+1];
    assert(!r.status && r.count == CONTENT_FILES+1 && r.length == sizeof(hints));
    assert(r.crc == desk_file_crc(output, r.length));
    memcpy(hints, output, sizeof(hints));
    assert(!strcmp(hints[0].mime, "image/png") && !strcmp(hints[CONTENT_FILES-1].mime, "image/png"));
    assert(!hints[CONTENT_FILES].mime[0]);

    strcpy(batch[0].name, "alias");
    batch[1].device++;
    batch[2].size++;
    batch[3].modified++;
    batch[4].directory = 1;
    strcpy(batch[5].name, "../wrong.txt");
    memset(batch[6].name, 'x', sizeof(batch[6].name));
    q.length = 8 * sizeof(entry);
    memcpy(input, batch, q.length);
    perform(&q, &r);
    assert(!r.status && r.count == 8);
    memcpy(hints, output, r.length);
    for (int i = 0; i < 7; ++i) assert(!hints[i].mime[0]);
    assert(!strcmp(hints[7].mime, "image/png"));
    assert(!unlink(link));

    assert(!truncate(path, CONTENT_FILE_LIMIT) && !stat(path, &st));
    for (unsigned i = 0; i < 8; ++i) {
        batch[i] = entry;
        batch[i].size = st.st_size;
        batch[i].modified = st.st_mtime;
    }
    memcpy(input, batch, q.length);
    perform(&q, &r);
    memcpy(hints, output, r.length);
    assert(!strcmp(hints[3].mime, "image/png") && !hints[4].mime[0]);
    assert(!truncate(path, CONTENT_FILE_LIMIT+1) && !stat(path, &st));
    entry.size = st.st_size;
    entry.modified = st.st_mtime;
    memcpy(input, &entry, sizeof(entry));
    q.length = sizeof(entry);
    perform(&q, &r);
    assert(!r.status && r.count == 1 && !output[0]);
    assert(!unlink(path));
}

int main(void) {
    char dir[]="/tmp/srvros-deskfs-test-XXXXXX";assert(mkdtemp(dir));
    struct desk_file_request q={.magic=DESK_FILE_MAGIC,.id=31,.operation=DESK_FILE_WRITE,.length=5};
    snprintf(q.path,sizeof(q.path),"%s/document",dir);memcpy(input,"hello",5);
    struct desk_file_response r;perform(&q,&r);
    assert(r.magic==DESK_FILE_MAGIC && r.id==31 && !r.status && writes==1 && !r.length);
    perform(&q,&r);assert(r.status==DESK_FILE_EXISTS && writes==1 && r.existing_crc==desk_file_crc("hello",5));
    q.expected=r.identity;q.expected.device++;
    perform(&q,&r);assert(r.status==DESK_FILE_CHANGED && writes==1);
    q.expected.device--;perform(&q,&r);assert(r.status==DESK_FILE_EXISTS);
    q.flags=DESK_FILE_EXPECT_EXISTING;q.expected_crc=r.existing_crc;q.expected=r.identity;
    assert(q.expected.device && q.expected.inode);
    q.expected.device++;perform(&q,&r);assert(r.status==DESK_FILE_CHANGED && writes==1);q.expected.device--;
    memcpy(input,"world",5);perform(&q,&r);assert(!r.status && writes==2);
    perform(&q,&r);assert(r.status==DESK_FILE_CHANGED && writes==2);
    q.operation=DESK_FILE_READ;q.length=0;q.expected.device++;perform(&q,&r);
    assert(r.status==DESK_FILE_CHANGED && !r.length && !r.identity.inode);
    q.expected.device--;perform(&q,&r);
    assert(!r.status && r.length==5 && !memcmp(output,"world",5) && r.crc==desk_file_crc(output,5));
    q.operation=DESK_FILE_WRITE;q.expected_crc=r.crc;q.length=0;perform(&q,&r);
    assert(!r.status && writes==3);q.operation=DESK_FILE_READ;perform(&q,&r);assert(!r.status && !r.length);
    q.operation=DESK_FILE_WRITE;q.expected_crc=0;q.length=5;write_failure=1;perform(&q,&r);assert(r.status==DESK_FILE_IO);
    write_failure=0;sync_failure=1;perform(&q,&r);assert(r.status==DESK_FILE_IO);
    worker_uid=1001;q.expected_crc=desk_file_crc(input,q.length);
    perform(&q,&r);assert(!r.status);
    worker_uid=0;sync_failure=0;
    q.operation=DESK_FILE_MKDIR;snprintf(q.path,sizeof(q.path),"%s/folder",dir);perform(&q,&r);assert(!r.status);
    struct stat root;assert(!stat(dir,&root));
    q.expected=(struct desk_file_identity){root.st_dev,root.st_ino};
    q.operation=DESK_FILE_LIST;strcpy(q.path,dir);perform(&q,&r);
    assert(!r.status && r.count==2 && r.length==2*sizeof(struct desk_file_entry) && !r.truncated);
    struct desk_file_entry *entries=(void *)output;int file=0,folder=0;
    for(unsigned i=0;i<r.count;i++) {
        if(!strcmp(entries[i].name,"document")) { assert(!entries[i].directory && entries[i].size==5);file++; }
        if(!strcmp(entries[i].name,"folder")) { assert(entries[i].directory);folder++; }
    }
    assert(file==1 && folder==1);
    assert(batch_calls==1 && !listing_dir); /* short batch already reached EOF */
    assert(native_directory_opens==1 && !legacy_directory_opens);
    q.expected.device++;perform(&q,&r);
    assert(r.status==DESK_FILE_CHANGED && !r.count && !r.length && batch_calls==1);
    q.expected=(struct desk_file_identity){0};
    fail_directory_open=1;batch_calls=0;perform(&q,&r);
    assert(r.status==DESK_FILE_IO && !r.count && !r.length && !batch_calls && !listing_dir);
    fail_directory_open=0;
    /* Error paths never fold a regular-file/.. into an accepted directory or
     * fabricate a listing for a missing prefix; the raw path reaches open. */
    snprintf(q.path,sizeof(q.path),"%s/document/..",dir);perform(&q,&r);
    assert(r.status==DESK_FILE_IO && !r.count && !r.length && !batch_calls);
    snprintf(q.path,sizeof(q.path),"%s/absent/..",dir);perform(&q,&r);
    assert(r.status==DESK_FILE_IO && !r.count && !r.length && !batch_calls);
    strcpy(q.path,dir);
    /* A directory syscall may wait a complete storage turn. Never issue an
     * avoidable EOF-only turn after a short batch; full batches still need the
     * next call to distinguish EOF from more entries. */
    const unsigned boundary_sizes[]={1,15,16,17,31,32,33,DESK_FILE_ENTRIES};
    for(unsigned n=0;n<sizeof(boundary_sizes)/sizeof(*boundary_sizes);n++) {
        synthetic_entries=boundary_sizes[n];synthetic_at=batch_calls=0;
        perform(&q,&r);
        unsigned expected=synthetic_entries/SRV_DIRECTORY_BATCH_MAX+1;
        assert(!r.status && r.count==synthetic_entries && !r.truncated);
        assert(batch_calls==expected);
        for(unsigned i=0;i<r.count;i++)assert(entries[i].inode==i+100);
    }

    /* A populated listing takes bounded metadata batches, not one gate wait
     * for each readdir and another for stat. Preserve all fields and limits. */
    synthetic_entries=130;synthetic_at=batch_calls=0;perform(&q,&r);
    assert(!r.status && r.count==130 && batch_calls==9 && !r.truncated);
    for(unsigned i=0;i<r.count;i++)assert(entries[i].inode==i+100 && entries[i].directory==i%2 && entries[i].size==i*5 && entries[i].modified==1234);
    synthetic_entries=DESK_FILE_ENTRIES+1;synthetic_at=batch_calls=0;perform(&q,&r);
    assert(!r.status && r.count==DESK_FILE_ENTRIES && r.truncated && batch_calls==17);
    q.flags=DESK_FILE_LIST_PAGE;q.list_offset=DESK_FILE_ENTRIES;
    synthetic_at=batch_calls=0;perform(&q,&r);
    assert(!r.status && r.count==1 && !r.truncated && entries[0].inode==100+DESK_FILE_ENTRIES);
    synthetic_entries=2*DESK_FILE_ENTRIES+2;synthetic_at=batch_calls=0;perform(&q,&r);
    assert(!r.status && r.count==DESK_FILE_ENTRIES && r.truncated);
    for(unsigned i=0;i<r.count;i++)assert(entries[i].inode==100+DESK_FILE_ENTRIES+i);
    q.list_offset=UINT32_MAX;synthetic_at=batch_calls=0;perform(&q,&r);
    assert(!r.status && !r.count && !r.truncated);
    q.flags=0;q.list_offset=0;
    synthetic_entries=130;synthetic_at=batch_calls=0;synthetic_failure=2;perform(&q,&r);
    assert(r.status==DESK_FILE_IO && !r.count && !r.length && batch_calls==2);
    synthetic_failure=0;
    for(synthetic_malformed=1;synthetic_malformed<=3;synthetic_malformed++) {
        synthetic_at=batch_calls=0;perform(&q,&r);assert(r.status==DESK_FILE_IO && !r.count && !r.length);
    }
    synthetic_entries=synthetic_malformed=0;
    q.operation=DESK_FILE_READ;perform(&q,&r);assert(r.status==DESK_FILE_TOO_LARGE);
    snprintf(q.path,sizeof(q.path),"%s/document",dir);int fd=open(q.path,O_WRONLY);
    assert(fd>=0 && !ftruncate(fd,DESK_FILE_BYTES+1) && !close(fd));perform(&q,&r);assert(r.status==DESK_FILE_TOO_LARGE);
    assert(!unlink(q.path));perform(&q,&r);assert(r.status==DESK_FILE_NOT_FOUND);q.operation=DESK_FILE_WRITE;q.flags=DESK_FILE_EXPECT_EXISTING;
    perform(&q,&r);assert(r.status==DESK_FILE_CHANGED);
    /* Metadata reads do not load contents and accept files beyond editor limits. */
    q.operation=DESK_FILE_STAT;q.length=sizeof(struct desk_file_probe);q.flags=0;
    struct desk_file_probe probe={0};memcpy(input,&probe,sizeof(probe));perform(&q,&r);assert(r.status==DESK_FILE_NOT_FOUND && !r.length);
    snprintf(q.path,sizeof(q.path),"%s/large",dir);fd=open(q.path,O_WRONLY|O_CREAT,0600);assert(fd>=0 && !ftruncate(fd,1000000) && !close(fd));
    perform(&q,&r);assert(!r.status && r.length==sizeof(struct desk_file_info) && !r.count && r.crc==desk_file_crc(output,r.length));
    struct desk_file_info info;memcpy(&info,output,sizeof(info));assert(info.size==1000000 && info.kind==DESK_FILE_KIND_FILE && info.permissions==0600);
    probe.device=info.device;probe.inode=info.inode+1;memcpy(input,&probe,sizeof(probe));perform(&q,&r);assert(r.status==DESK_FILE_CHANGED && !r.length);
    probe.inode=info.inode;probe.device++;memcpy(input,&probe,sizeof(probe));perform(&q,&r);assert(r.status==DESK_FILE_CHANGED);
    probe.device=info.device;memcpy(input,&probe,sizeof(probe));perform(&q,&r);assert(!r.status);assert(!unlink(q.path));
    strcpy(q.path,dir);probe.device=probe.inode=0;memcpy(input,&probe,sizeof(probe));perform(&q,&r);memcpy(&info,output,sizeof(info));assert(!r.status && info.kind==DESK_FILE_KIND_FOLDER);
    /* Duplicate/rename/delete retain identity guards and verify the result. */
    snprintf(q.path,sizeof(q.path),"%s/source.txt",dir);fd=open(q.path,O_WRONLY|O_CREAT,0600);assert(fd>=0 && write(fd,"copy me",7)==7 && !close(fd));
    struct stat st;assert(!stat(q.path,&st));
    struct desk_file_change change={.device=st.st_dev,.inode=st.st_ino,.size=st.st_size,.modified=st.st_mtime};
    snprintf(change.destination,sizeof(change.destination),"%s/copy.txt",dir);memcpy(input,&change,sizeof(change));
    q.operation=DESK_FILE_COPY;q.length=sizeof(change);q.flags=0;perform(&q,&r);assert(!r.status);
    perform(&q,&r);assert(r.status==DESK_FILE_EXISTS);
    snprintf(change.destination,sizeof(change.destination),"%s/renamed.txt",dir);change.inode++;memcpy(input,&change,sizeof(change));
    q.operation=DESK_FILE_RENAME;perform(&q,&r);assert(r.status==DESK_FILE_CHANGED);change.inode--;memcpy(input,&change,sizeof(change));
    perform(&q,&r);assert(!r.status && stat(q.path,&st)<0);
    strcpy(q.path,change.destination);q.operation=DESK_FILE_DELETE;perform(&q,&r);assert(!r.status && stat(q.path,&st)<0);
    snprintf(q.path,sizeof(q.path),"%s/copy.txt",dir);assert(!unlink(q.path));
    snprintf(q.path,sizeof(q.path),"%s/large-source.bmp",dir);fd=open(q.path,O_WRONLY|O_CREAT|O_EXCL,0600);assert(fd>=0);
    unsigned char block[4096];for(unsigned i=0;i<sizeof(block);i++) block[i]=(i*29+i/71)&255;
    for(unsigned i=0;i<257;i++) assert(write(fd,block,sizeof(block))==sizeof(block));
    assert(!close(fd) && !stat(q.path,&st));
    change=(struct desk_file_change){.device=st.st_dev,.inode=st.st_ino,.size=st.st_size,.modified=st.st_mtime};snprintf(change.destination,sizeof(change.destination),"%s/large-copy.bmp",dir);
    q.operation=DESK_FILE_COPY;q.length=sizeof(change);memcpy(input,&change,sizeof(change));perform(&q,&r);assert(!r.status);
    uint64_t copied_length;uint32_t copied_crc;assert(!file_checksum(change.destination,&copied_length,&copied_crc,NULL) && copied_length==sizeof(block)*257);
    perform(&q,&r);assert(r.status==DESK_FILE_EXISTS);assert(!unlink(change.destination));
    corrupt_copy=1;perform(&q,&r);assert(r.status==DESK_FILE_IO);corrupt_copy=0;assert(!unlink(change.destination));
    change.size=DESK_FILE_COPY_BYTES+1;memcpy(input,&change,sizeof(change));perform(&q,&r);assert(r.status==DESK_FILE_TOO_LARGE);assert(!unlink(q.path));
    test_content(dir);
    snprintf(q.path,sizeof(q.path),"%s/folder",dir);assert(!rmdir(q.path));assert(!rmdir(dir));
    assert(!legacy_directory_opens && native_directory_opens>1);
    puts("deskfs: PASS bounded content detection, atomic native directory-open admission, prefix/error refusal, create, guarded overwrite, changed/missing files, empty save, readback, write/sync failure, listing, mkdir, size limits, guarded large duplicate/rename/delete, streamed verification and corruption rejection");
}
