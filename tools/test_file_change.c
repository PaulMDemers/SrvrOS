#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define SRVROS_SYSCALL_IO_HOST_TEST
#include "../kernel/src/arch/x86_64/syscall.c"
/* This fixture isolates publication, permission checks and usercopy.
 * Path translation is covered by test-vfs-namespace, test-process-output
 * and sysabi --namespace. */
int64_t process_resolve_storage_path(const char *path,char *out,uint64_t capacity) {
    if(strlen(path)>=capacity) return SRV_ERR_NAMETOOLONG;
    strcpy(out,path);return 0;
}
int64_t process_path_context(uint64_t operation,const char *path,char *out,uint64_t capacity) {
    assert(operation==SRV_PATH_RESOLVE_DIRECTORY || operation==SRV_PATH_RESOLVE);
    return process_resolve_storage_path(path,out,capacity);
}
int64_t vfs_namespace_system_path(const char *path,char *out,size_t capacity) {
    return process_resolve_storage_path(path,out,capacity);
}
int64_t vfs_namespace_nofollow(const char *path,char *out,size_t capacity) {
    return process_resolve_storage_path(path,out,capacity);
}
const struct vfs_node *vfs_link_node(const char *path) { (void)path;return NULL; }
bool vfs_namespace_system_protects(const char *path) { (void)path;return false; }
struct process_file *process_file_at(struct process *p,uint64_t fd) { (void)p;(void)fd;assert(0);return NULL; }
uint64_t process_fd_generation(struct process *p,uint64_t fd) { (void)p;(void)fd;assert(0);return UINT64_MAX; }
static struct vfs_node node={.used=true,.path="/fat/source/old",.type=VFS_NODE_FILE,.size=3,.metadata={.inode=71,.mtime=123,.mode=VFS_MODE_IFREG|0600,.uid=42,.gid=43}};
static int exists,busy,fail,calls,operation,reads,releases,read_fail,read_mismatch;static const void *invalid;
static struct process_credentials credentials;
static unsigned parent_checks;
static int64_t source_parent_result, destination_parent_result;

struct process *process_current(void) { return (struct process *)(uintptr_t)1; }
struct process_credentials process_get_credentials(const struct process *process) {
    assert(process==process_current());
    return credentials;
}
int64_t vfs_check_parent_access(const char *path, uint64_t uid, uint64_t gid, unsigned access) {
    assert(uid==1001 && gid==1002 && access==3);
    if(!strcmp(path,"/fat/source/old")) {
        assert(parent_checks==0);
        parent_checks++;
        return source_parent_result;
    }
    assert(!strcmp(path,"/fat/target/new") && parent_checks==1);
    parent_checks++;
    return destination_parent_result;
}
int64_t vfs_check_access(const char *path,uint64_t uid,uint64_t gid,unsigned access) {
    assert(!strcmp(path,"/fat/source/old") && uid==1001 && gid==1002 && access==4);
    assert(parent_checks++==0);
    return source_parent_result;
}
uint64_t process_creation_mode(const char *path,uint64_t mode) {
    assert(!strcmp(path,"/fat/target/new") && mode==(node.metadata.mode&0777));
    return mode&~0027ull;
}
bool fs_write_file_owned(const char *path,const uint8_t *data,uint64_t length,
                           uint64_t mode,uint64_t uid,uint64_t gid) {
    assert(uid==credentials.uid && gid==credentials.gid);
    assert(parent_checks==(uid?2:0));
    assert(mode==(node.metadata.mode&0750));
    return fs_write_file(path,data,length);
}
bool vmm_user_range_mapped(uint64_t address,uint64_t length,bool writable) { (void)length;(void)writable;return address && (const void *)address!=invalid; }
void *kmalloc(size_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
const struct vfs_node *vfs_lookup(const char *path) { if(!strcmp(path,"/fat/source/old")) return &node;if(!strcmp(path,"/fat/target/new") && exists) return &node;return NULL; }
bool process_has_open_vfs_prefix(const char *path) { (void)path;return busy; }
bool fs_rename(const char *old,const char *next) {
    assert(!strcmp(old,"/fat/source/old") && !strcmp(next,"/fat/target/new"));
    assert(!credentials.uid || parent_checks==2);
    calls++;
    operation=1;
    return !fail;
}
bool fs_delete_file(const char *path) { assert(!strcmp(path,"/fat/source/old"));calls++;operation=2;return !fail; }
int64_t process_unlink_file(const char *path) {
    assert(!strcmp(path,"/fat/source/old"));calls++;operation=5;return 0;
}
bool fs_delete_directory(const char *path) { assert(!strcmp(path,"/fat/source/old"));calls++;operation=4;return !fail; }
bool fs_write_file(const char *path,const uint8_t *data,uint64_t length) {
    assert(!strcmp(path,"/fat/target/new") && length==node.size);
    if(length==3) assert(!memcmp(data,"abc",3));else for(uint64_t i=0;i<length;i++) assert(data[i]==(uint8_t)(i*29));
    calls++;operation=3;return !fail;
}
bool vfs_read_all(const struct vfs_node *n,const uint8_t **data,uint64_t *size) {
    assert(n==&node);reads++;if(read_fail) return false;
    uint8_t *copy=malloc(n->size?n->size:1);assert(copy);
    if(n->size==3) memcpy(copy,"abc",3);else for(uint64_t i=0;i<n->size;i++) copy[i]=i*29;
    *data=copy;*size=n->size-read_mismatch;return true;
}
void vfs_release_data(const struct vfs_node *n,const uint8_t *data) { assert(n==&node);if(data) { releases++;free((void *)data); } }

static void test_unprivileged_file_change(struct srv_file_change request) {
    credentials=(struct process_credentials){.uid=1001,.gid=1002};
    node.size=request.expected_size;
    node.metadata.mode=VFS_MODE_IFREG|07777; /* executable, special bits and a different owner */
    int before_calls=calls, before_reads=reads;

    source_parent_result=SRV_ERR_ACCES;
    assert(syscall_file_change(&request)==SRV_ERR_ACCES);
    assert(parent_checks==1 && calls==before_calls);
    source_parent_result=0;
    parent_checks=0;
    destination_parent_result=SRV_ERR_ACCES;
    assert(syscall_file_change(&request)==SRV_ERR_ACCES);
    assert(parent_checks==2 && calls==before_calls);
    destination_parent_result=0;
    parent_checks=0;
    assert(syscall_file_change(&request)==0);
    assert(parent_checks==2 && calls==before_calls+1 && operation==1);

    struct srv_file_change cleanup=request;
    cleanup.operation=SRV_FILE_UNLINK;cleanup.destination=NULL;
    parent_checks=0;source_parent_result=SRV_ERR_ACCES;
    assert(syscall_file_change(&cleanup)==SRV_ERR_ACCES && parent_checks==1 && calls==before_calls+1);
    parent_checks=0;source_parent_result=0;
    assert(!syscall_file_change(&cleanup) && parent_checks==1 && operation==5 && calls==before_calls+2);
    parent_checks=0;
    before_calls=calls;
    request.operation=SRV_FILE_DELETE;
    assert(syscall_file_change(&request)==SRV_ERR_PERM);
    request.operation=SRV_FILE_COPY;
    request.length=3;
    request.data="abc";
    assert(syscall_file_change(&request)==SRV_ERR_PERM);
    request.operation=SRV_FILE_DUPLICATE;
    request.length=0;
    request.data=NULL;
    source_parent_result=SRV_ERR_ACCES;
    assert(syscall_file_change(&request)==SRV_ERR_ACCES && parent_checks==1);
    source_parent_result=0;parent_checks=0;
    destination_parent_result=SRV_ERR_ACCES;
    assert(syscall_file_change(&request)==SRV_ERR_ACCES && parent_checks==2);
    assert(calls==before_calls && reads==before_reads);
    destination_parent_result=0;parent_checks=0;
    assert(!syscall_file_change(&request) && operation==3 && parent_checks==2);
    assert(calls==before_calls+1 && reads==before_reads+1);
    parent_checks=0;before_calls=calls;before_reads=reads;

    node.type=VFS_NODE_DIRECTORY;
    request.expected_type=VFS_NODE_DIRECTORY;
    request.operation=SRV_FILE_RENAME;
    assert(syscall_file_change(&request)==SRV_ERR_PERM);
    request.operation=SRV_FILE_DELETE;
    assert(syscall_file_change(&request)==SRV_ERR_PERM);
    request.operation=SRV_FILE_COPY;
    assert(syscall_file_change(&request)==SRV_ERR_PERM);
    request.operation=SRV_FILE_DUPLICATE;
    assert(syscall_file_change(&request)==SRV_ERR_PERM);
    assert(parent_checks==0 && calls==before_calls && reads==before_reads);
}

int main(void) {
    struct srv_file_change publish={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(publish),
        .operation=SRV_FILE_PUBLISH,.path="/fat/target/new",.data=(const uint8_t *)"abc",.length=3};
    assert(!syscall_file_change(&publish) && calls==1);
    exists=1;
    assert(syscall_file_change(&publish)==SRV_FILE_EXISTS);
    publish.expected_inode=71;publish.expected_size=3;publish.expected_mtime=123;
    assert(syscall_file_change(&publish)==SRV_FILE_INVALID);
    publish.expected_device=2;
    assert(syscall_file_change(&publish)==SRV_FILE_CHANGED);
    publish.expected_device=1;
    /* Mutations between selection and overwrite confirmation. */
    exists=0;assert(syscall_file_change(&publish)==SRV_FILE_CHANGED);exists=1;
    node.metadata.inode++;assert(syscall_file_change(&publish)==SRV_FILE_CHANGED);node.metadata.inode--;
    node.size++;assert(syscall_file_change(&publish)==SRV_FILE_CHANGED);node.size--;
    node.metadata.mtime++;assert(syscall_file_change(&publish)==SRV_FILE_CHANGED);node.metadata.mtime--;
    assert(calls==1);
    publish.length=MAX_DOCUMENT_PUBLISH+1;
    assert(syscall_file_change(&publish)==SRV_FILE_LIMIT && calls==1);
    publish.length=3;
    assert(!syscall_file_change(&publish) && calls==2);
    static uint8_t large[MAX_DOCUMENT_PUBLISH];
    for(size_t i=0;i<sizeof(large);i++)large[i]=(uint8_t)(i*29);
    publish.data=large;publish.length=publish.expected_size=node.size=sizeof(large);
    assert(!syscall_file_change(&publish) && calls==3);
    node.size=3;
    /* Ctrl+S compares the raw bytes under the same gate as publication
     * and returns a snapshot of the committed file to its editor. */
    struct srv_document_snapshot receipt={0};
    struct srv_document_commit commit={.change=publish,.original="abd",.receipt=&receipt};
    commit.change.struct_size=sizeof(commit);
    commit.change.length=commit.change.expected_size=3;
    commit.change.data="abc";
    assert(syscall_file_change(&commit.change)==SRV_FILE_CHANGED && calls==3 && !receipt.identity.device);
    assert(reads==1 && releases==1);
    commit.original="abc";
    invalid=commit.original;
    assert(syscall_file_change(&commit.change)==SRV_ERR_FAULT && calls==3 && releases==2);
    invalid=&receipt;
    assert(syscall_file_change(&commit.change)==SRV_FILE_INVALID && calls==3 && reads==2);
    invalid=NULL;read_fail=1;
    assert(syscall_file_change(&commit.change)<0 && calls==3 && !receipt.identity.device);
    read_fail=0;
    assert(!syscall_file_change(&commit.change) && calls==4);
    assert(receipt.identity.device==1 && receipt.identity.inode==71 && receipt.modified==123 && receipt.size==3);
    assert(releases==3);
    credentials.uid=1001;credentials.gid=1002;
    source_parent_result=SRV_ERR_ACCES;
    commit.change.path="/fat/source/old";
    int before_denied=reads;
    assert(syscall_file_change(&commit.change)==SRV_ERR_ACCES && reads==before_denied && calls==4);
    assert(parent_checks==1);
    credentials=(struct process_credentials){0};
    parent_checks=source_parent_result=0;
    commit.change.path=publish.path;
    commit.original=large;
    node.size=commit.change.expected_size=sizeof(large);
    large[sizeof(large)-1]^=1;
    assert(syscall_file_change(&commit.change)==SRV_FILE_CHANGED && releases==4 && calls==4);
    large[sizeof(large)-1]^=1;
    node.size=commit.change.expected_size=3;
    commit.original="abc";
    commit.change.operation=SRV_FILE_DELETE;
    assert(syscall_file_change(&commit.change)==SRV_FILE_INVALID && calls==4);
    commit.change.operation=SRV_FILE_PUBLISH;
    commit.change.struct_size--;
    assert(syscall_file_change(&commit.change)==SRV_FILE_INVALID && calls==4);
    reads=releases=0;
    exists=calls=operation=0;
    struct srv_file_change q={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(q),.operation=SRV_FILE_RENAME,.expected_device=1,.expected_inode=71,.expected_size=3,.expected_mtime=123,.path="/fat/source/old",.destination="/fat/target/new"};
    const struct srv_file_change rename=q;
    assert(!syscall_file_change(&q) && calls==1 && operation==1);
    q.expected_device=0;assert(syscall_file_change(&q)==SRV_FILE_INVALID && calls==1);
    q.expected_device=2;
    for(unsigned op=SRV_FILE_RENAME;op<=SRV_FILE_UNLINK;op++) {
        struct srv_file_change stale=q;stale.operation=op;
        if(op==SRV_FILE_PUBLISH || op==SRV_FILE_UNLINK) stale.destination=NULL;
        if(op==SRV_FILE_COPY) {stale.data="abc";stale.length=3;}
        assert(syscall_file_change(&stale)==SRV_FILE_CHANGED && calls==1);
    }
    q.expected_device=1;
    q.expected_inode++;assert(syscall_file_change(&q)==SRV_FILE_CHANGED && calls==1);q.expected_inode--;
    q.expected_size++;assert(syscall_file_change(&q)==SRV_FILE_CHANGED);q.expected_size--;
    q.expected_mtime++;assert(syscall_file_change(&q)==SRV_FILE_CHANGED);q.expected_mtime--;
    exists=1;assert(syscall_file_change(&q)==SRV_FILE_EXISTS && calls==1);exists=0;
    busy=1;assert(syscall_file_change(&q)==SRV_FILE_BUSY && calls==1);busy=0;
    struct srv_file_change unlink_request=q;
    unlink_request.operation=SRV_FILE_UNLINK;unlink_request.destination=NULL;
    busy=1;assert(!syscall_file_change(&unlink_request) && operation==5);
    q.operation=SRV_FILE_DELETE;assert(syscall_file_change(&q)==SRV_FILE_BUSY);busy=0;
    q.operation=SRV_FILE_DELETE;assert(!syscall_file_change(&q) && operation==2);
    node.type=VFS_NODE_DIRECTORY;assert(syscall_file_change(&q)==SRV_FILE_CHANGED);q.expected_type=VFS_NODE_DIRECTORY;
    assert(!syscall_file_change(&q) && operation==4);q.operation=SRV_FILE_COPY;assert(syscall_file_change(&q)==SRV_FILE_LIMIT);
    node.type=VFS_NODE_FILE;q.expected_type=VFS_NODE_FILE;q.length=3;q.data="abc";assert(!syscall_file_change(&q) && operation==3);
    int previous=calls;invalid=q.data;assert(syscall_file_change(&q)<0 && calls==previous);invalid=NULL;
    q.length=MAX_SYSCALL_COPY+1;assert(syscall_file_change(&q)==SRV_FILE_LIMIT);q.length=3;
    fail=1;assert(syscall_file_change(&q)<0);q.abi_version=99;assert(syscall_file_change(&q)==SRV_FILE_INVALID);
    q.abi_version=SRV_ABI_VERSION;q.operation=99;assert(syscall_file_change(&q)==SRV_FILE_INVALID);
    fail=0;q.operation=SRV_FILE_DUPLICATE;q.data=NULL;q.length=0;
    assert(!syscall_file_change(&q) && reads==1 && releases==1);
    q.length=1;assert(syscall_file_change(&q)==SRV_FILE_INVALID);q.length=0;q.data="x";assert(syscall_file_change(&q)==SRV_FILE_INVALID);q.data=NULL;
    exists=1;assert(syscall_file_change(&q)==SRV_FILE_EXISTS && reads==1);exists=0;busy=1;assert(syscall_file_change(&q)==SRV_FILE_BUSY && reads==1);busy=0;
    read_fail=1;previous=calls;assert(syscall_file_change(&q)<0 && calls==previous && releases==1);read_fail=0;
    read_mismatch=1;assert(syscall_file_change(&q)<0 && calls==previous && releases==2);read_mismatch=0;
    fail=1;assert(syscall_file_change(&q)<0 && releases==3);fail=0;
    node.metadata.mode=VFS_MODE_IFREG|04775;
    node.size=q.expected_size=2*1024*1024+17;assert(!syscall_file_change(&q) && releases==4);
    node.size=q.expected_size=SRV_FILE_DUPLICATE_MAX;assert(!syscall_file_change(&q) && releases==5);
    q.expected_size=SRV_FILE_DUPLICATE_MAX+1;previous=reads;assert(syscall_file_change(&q)==SRV_FILE_LIMIT && reads==previous);
    node.metadata.mode=VFS_MODE_IFREG;
    node.size=q.expected_size=0;assert(!syscall_file_change(&q) && releases==6);
    q.expected_type=VFS_NODE_DIRECTORY;assert(syscall_file_change(&q)==SRV_FILE_LIMIT);
    assert(parent_checks==0);
    test_unprivileged_file_change(rename);
    puts("file-change: PASS copied ABI, stale identity/size/date/type, destination collision, "
         "open-file gate, cross-folder rename/delete/directory/copy, guarded max-size/empty snapshots, "
         "caller ownership, masked source access, cleanup and bounds, and non-root parent checks and operation refusals");
}
