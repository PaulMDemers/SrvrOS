#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define SRVROS_SYSCALL_IO_HOST_TEST
#include "../kernel/src/arch/x86_64/syscall.c"
/* This fixture isolates publication/usercopy; real path translation is covered
 * by test-vfs-namespace, test-process-output and sysabi --namespace. */
int64_t process_resolve_storage_path(const char *path,char *out,uint64_t capacity) {
    if(strlen(path)>=capacity) return SRV_ERR_NAMETOOLONG;
    strcpy(out,path);return 0;
}
static unsigned resolution_failure;
int64_t process_path_context(uint64_t operation,const char *path,char *out,uint64_t capacity) {
    assert(operation==SRV_PATH_RESOLVE_DIRECTORY);
    if(resolution_failure==1)return SRV_ERR_NOENT;
    return process_resolve_storage_path(path,out,capacity);
}
int64_t vfs_namespace_system_path(const char *path,char *out,size_t capacity) {
    if(resolution_failure==2)return SRV_ERR_AGAIN;
    return process_resolve_storage_path(!strcmp(path,"/Home/test")?"/fat/test":path,out,capacity);
}
struct process_file *process_file_at(struct process *p,uint64_t fd) { (void)p;(void)fd;assert(0);return NULL; }
uint64_t process_fd_generation(struct process *p,uint64_t fd) { (void)p;(void)fd;assert(0);return UINT64_MAX; }
static int allocation_failure,write_failure,calls,allocations,frees;
static const void *invalid;
static bool open_path;
static bool existing, denied;
static struct process_credentials credentials;
struct process *process_current(void) { return NULL; }
struct process_credentials process_get_credentials(const struct process *p) { (void)p;return credentials; }
const struct vfs_node *vfs_lookup(const char *path) {
    static const struct vfs_node node;
    assert(!strcmp(path,"/fat/test"));
    return existing?&node:NULL;
}
int64_t vfs_check_access(const char *path,uint64_t uid,uint64_t gid,unsigned access) {
    assert(existing && !strcmp(path,"/fat/test") && uid==1001 && gid==1002 && access==2);
    return denied?SRV_ERR_ACCES:0;
}
int64_t vfs_check_parent_access(const char *path,uint64_t uid,uint64_t gid,unsigned access) {
    assert(!existing && !strcmp(path,"/fat/test") && uid==1001 && gid==1002 && access==3);
    return denied?SRV_ERR_ACCES:0;
}
uint64_t process_creation_mode(const char *storage_path,uint64_t mode) { assert(!strcmp(storage_path,"/fat/test") && mode==0666);return 0600; }
bool process_has_open_vfs_prefix(const char *path) { assert(!strcmp(path,"/fat/test"));return open_path; }
static unsigned char saved[32];static size_t saved_length;
bool vmm_user_range_mapped(uint64_t address,uint64_t length,bool writable) {
    (void)length;(void)writable;return address && (const void *)address!=invalid;
}
void *kmalloc(size_t length) { if(allocation_failure) return NULL;allocations++;return malloc(length); }
void kfree(void *p) { if(p) frees++;free(p); }
bool exfat_write_file(const char *path,const uint8_t *data,uint64_t length) {
    assert(!strcmp(path,"/fat/test") && length<=sizeof(saved));calls++;
    if(write_failure) return false;
    if(length) memcpy(saved,data,length);
    saved_length=length;return true;
}
bool exfat_write_file_owned(const char *path,const uint8_t *data,uint64_t length,
                            uint64_t mode,uint64_t uid,uint64_t gid) {
    assert(mode==0600 && uid==1001 && gid==1002);
    return exfat_write_file(path,data,length);
}
static void vectors(void) {
    char storage[SRV_EXEC_BYTES_MAX];const char *values[MAX_EXEC_ARGS];
    uint64_t used=0,budget=32,count=99;
    char *input[]={"abc","xyz",NULL};
    assert(!copy_user_string_vector(input,storage,&used,&budget,values,MAX_EXEC_ARGS,&count));
    assert(count==2 && used==8 && budget==8 && !strcmp(values[0],"abc") && !strcmp(values[1],"xyz"));
    used=0;budget=23;
    assert(copy_user_string_vector(input,storage,&used,&budget,values,MAX_EXEC_ARGS,&count)==SRV_ERR_2BIG);
    used=0;budget=100;invalid=input[0];
    assert(copy_user_string_vector(input,storage,&used,&budget,values,MAX_EXEC_ARGS,&count)==SRV_ERR_FAULT);invalid=NULL;
    used=0;budget=100;invalid=input;
    assert(copy_user_string_vector(input,storage,&used,&budget,values,MAX_EXEC_ARGS,&count)==SRV_ERR_FAULT);invalid=NULL;
    char *too_many[MAX_EXEC_ARGS+2];for(unsigned i=0;i<MAX_EXEC_ARGS+1;i++) too_many[i]="";too_many[MAX_EXEC_ARGS+1]=NULL;
    used=0;budget=SRV_EXEC_BYTES_MAX;
    assert(copy_user_string_vector(too_many,storage,&used,&budget,values,MAX_EXEC_ARGS,&count)==SRV_ERR_2BIG);
}
int main(void) {
    vectors();
    const char *path="/fat/test";unsigned char content[]={1,2,3,4};
    assert(syscall_fs_write(path,content,4)==4 && calls==1 && saved_length==4 && !memcmp(saved,content,4));
    char resolved[MAX_PATH_LENGTH];
    resolution_failure=1;assert(copy_storage_path(path,resolved,sizeof(resolved),true)==SRV_ERR_NOENT);
    resolution_failure=2;assert(copy_storage_path(path,resolved,sizeof(resolved),true)==SRV_ERR_AGAIN);resolution_failure=0;
    assert(!copy_storage_path("/Home/test",resolved,sizeof(resolved),true) && !strcmp(resolved,"/fat/test"));
    open_path=true;assert(syscall_fs_write(path,content,4)==SRV_ERR_AGAIN && calls==1);open_path=false;
    allocation_failure=1;assert(syscall_fs_write(path,content,4)<0 && calls==1);allocation_failure=0;
    invalid=content;assert(syscall_fs_write(path,content,4)<0 && calls==1);invalid=NULL;
    assert(syscall_fs_write(NULL,content,4)<0 && calls==1);
    assert(syscall_fs_write(path,content,MAX_SYSCALL_COPY+1)<0 && calls==1);
    char long_path[MAX_PATH_LENGTH];memset(long_path,'a',sizeof(long_path));assert(syscall_fs_write(long_path,content,4)<0 && calls==1);
    write_failure=1;assert(syscall_fs_write(path,content,2)<0 && saved_length==4);write_failure=0;
    assert(syscall_fs_write(path,NULL,0)==0 && saved_length==0 && calls==3);
    credentials=(struct process_credentials){.uid=1001,.gid=1002};
    denied=true;
    assert(syscall_fs_write(path,content,4)==SRV_ERR_ACCES && calls==3);
    existing=true;
    assert(syscall_fs_write(path,content,4)==SRV_ERR_ACCES && calls==3);
    denied=false;
    assert(syscall_fs_write(path,content,4)==4 && calls==4);
    existing=false;
    assert(syscall_fs_write(path,NULL,0)==0 && calls==5);
    assert(allocations==frees);
    puts("syscall-replace: PASS single publication, live-open refusal, copied snapshot, empty file, invalid/oversize buffer, allocation and filesystem failures");
}
