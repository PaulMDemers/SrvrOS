#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <stdint.h>
static void teardown_writeback_check(void);
static uint64_t process_test_irq_save(void);
static void process_test_irq_restore(uint64_t flags);
static uint64_t process_test_rflags(void);
#define SRVROS_PROCESS_IRQ_HOST_TEST
#define SRVROS_PROCESS_HOST_TEST
#define SRVROS_CACHE_HOST_TEST
#define SRVROS_CAPTURE_WRITE_CLOCK_HOST_TEST
#include "../kernel/src/process.c"
#include "test_process_isolation_stubs.inc"

static bool opening,fixture_exists,fail_delete,fail_delete_after,path_fixture,namespace_fixture;
static unsigned deletes;
static bool rename_fixture,rename_fail_after_publish;
static unsigned rename_calls;
static struct vfs_node rename_source,rename_target;
static char rename_path[160];
bool fs_can_replace_directory(const char *path) { (void)path;return false; }
bool fs_same_mount(const char *a,const char *b) {
    if(namespace_fixture) return path_under_prefix(a,"/fat") && path_under_prefix(b,"/fat");
    return !strncmp(a,"/test/",6) && !strncmp(b,"/test/",6);
}
bool fs_replace_file(const char *a,const char *b,bool *published) {
    assert(rename_fixture && !strcmp(a,rename_source.path) && !strcmp(b,rename_target.path));rename_calls++;
    strcpy(rename_path,b);rename_source.path=rename_path;rename_target.used=false;*published=true;
    return !rename_fail_after_publish;
}
bool fs_rename(const char *a,const char *b) { (void)a;(void)b;assert(0);return false; }
static struct vfs_node path_nodes[]={
    {.path="/",.type=VFS_NODE_DIRECTORY,.metadata={.inode=1}},
    {.path="/test",.type=VFS_NODE_DIRECTORY,.metadata={.inode=2}},
    {.path="/test/dir",.type=VFS_NODE_DIRECTORY,.metadata={.inode=3}},
    {.path="/test/dir/a",.type=VFS_NODE_FILE,.metadata={.inode=4}},
    {.path="/test/dir/sub",.type=VFS_NODE_DIRECTORY,.metadata={.inode=5}},
    {.path="/test/dir/sub/b",.type=VFS_NODE_FILE,.metadata={.inode=6}},
    {.path="/test/dir-elsewhere",.type=VFS_NODE_FILE,.metadata={.inode=7}},
};
static struct vfs_node namespace_nodes[]={
    {.used=true,.path="/",.type=VFS_NODE_DIRECTORY,.metadata={.inode=1}},
    {.used=true,.path="/fat",.type=VFS_NODE_DIRECTORY,.metadata={.inode=2}},
    {.used=true,.path="/fat/bin",.type=VFS_NODE_DIRECTORY,.metadata={.inode=3}},
    {.used=true,.path="/fat/var",.type=VFS_NODE_DIRECTORY,.metadata={.inode=4}},
    {.used=true,.path="/fat/home",.type=VFS_NODE_DIRECTORY,.metadata={.inode=5}},
    {.used=true,.path="/fat/home/note",.type=VFS_NODE_FILE,.metadata={.inode=6}},
};
uint64_t vfs_count(void) { return namespace_fixture?6:path_fixture?7:0; }
const struct vfs_node *vfs_node_at(uint64_t i) {
    if(namespace_fixture) return i<6?&namespace_nodes[i]:NULL;
    assert(path_fixture);return i<7?&path_nodes[i]:NULL;
}
const struct vfs_node *vfs_next_node(uint64_t *slot) {
    const struct vfs_node *node=vfs_node_at(*slot);
    if(node) (*slot)++;
    return node;
}
void vfs_set_retire_callback(vfs_retire_fn callback) { (void)callback; }
static unsigned view_depth;
static bool directory_atomic,view_blocked;
static struct process *current_subject;
bool vfs_view_snapshot_ready(void) {return !view_depth && !view_blocked;}
bool scheduler_io_process_atomic(void *p) { assert(p==current_subject && !(process_test_rflags()&(1ull<<9)));return directory_atomic;}
uint64_t vfs_view_write_begin(void) { view_depth++;return 0; }
void vfs_view_write_end(uint64_t flags) { (void)flags;assert(view_depth);view_depth--; }

static struct vfs_node fixture_node={.path="/test/output",.type=VFS_NODE_FILE};
static struct vfs_node dev_node={.used=true,.path="/dev",.type=VFS_NODE_DIRECTORY};
static struct vfs_node null_node={.used=true,.path="/dev/null",.type=VFS_NODE_NULL,.immutable=true,
    .metadata={.inode=9,.mode=VFS_MODE_IFCHR|0666,.nlink=1}};
static unsigned saves;
static struct process_pipe *legacy_retirement_watch;
static struct process *reentrant_close_process;
static int reentrant_close_fd = -1;
static unsigned reentrant_closes;
static bool fail_save,clean_refusal;
static bool fail_alloc;
static uint8_t saved[4096];
static size_t saved_size;
static struct process *current_subject;
static struct process_user_thread *current_worker;
static unsigned pipe_wait_mode;
static int message_replacement_fd;
static uint64_t wait_target_fd, wait_peer_fd, wait_replacement_fd;
static uint64_t wait_reused_pair[2];
void *scheduler_current_user_context(void) { return current_subject; }
void *scheduler_current_user_thread_context(void) { return current_worker; }
void net_process_wake(struct process *process) { (void)process; }
void keyboard_wake_waiters(void) {}
void scheduler_yield(void) { assert(0); }
void scheduler_wake_all(struct scheduler_wait_queue *queue) { (void)queue; }
__attribute__((noinline)) bool scheduler_wait(struct scheduler_wait_queue *queue, bool (*ready)(void *), void *arg) {
    (void)queue;
    if (ready == pipe_message_ready) {
        struct pipe_message_wait *wait = arg;
        if (pipe_wait_mode == 5) {
            assert(process_file_close(wait->process, wait->fd) == 0);
            assert(process_file_dup2(wait->process, (uint64_t)message_replacement_fd, wait->fd) == (int64_t)wait->fd);
        } else {
            assert(pipe_wait_mode == 6);
            assert(process_file_dup2(wait->process, 0, 1) == 1);
            struct process_pipe *pipe = pipe_message_current(wait);
            pipe->size = 0;
            pipe->read_pos = pipe->write_pos;
        }
        pipe_wait_mode = 0;
        return ready(arg);
    }
    if (pipe_wait_mode == 11) {
        assert(!ready(arg));
        struct srv_pipe_message message = {.fds = {(int32_t)wait_replacement_fd}, .count = 1};
        pipe_wait_mode = 0;
        assert(process_file_send_message(current_subject, wait_peer_fd,
            (const uint8_t *)"ready", 5, &message) == 5);
        return ready(arg);
    }
    if (pipe_wait_mode >= 7) {
        assert(!ready(arg));
        unsigned action = pipe_wait_mode;
        pipe_wait_mode = 0;
        if (action == 7) {
            assert(process_file_close(current_subject, wait_target_fd) == 0);
        } else if (action == 8) {
            assert(process_file_close(current_subject, wait_target_fd) == 0);
            assert(process_file_close(current_subject, wait_peer_fd) == 0);
            assert(process_file_pipe(current_subject, wait_reused_pair) == 0);
            assert(wait_reused_pair[0] == wait_target_fd);
            assert(process_file_pipe_write(current_subject, wait_reused_pair[1], (const uint8_t *)"B", 1) == 1);
        } else if (action == 9) {
            assert(process_file_dup2(current_subject, wait_replacement_fd, wait_target_fd) == (int64_t)wait_target_fd);
        } else {
            assert(action == 10);
            assert(process_file_close(current_subject, wait_target_fd) == 0);
            assert(process_file_close(current_subject, wait_peer_fd) == 0);
            assert(process_file_pipe(current_subject, wait_reused_pair) == 0);
            assert(wait_reused_pair[1] == wait_target_fd);
        }
        assert(ready(arg)); /* Retiring/replacing an FD wakes its waiter. */
        return true;
    }
    struct process_pipe *pipe = pipe_io_current((const struct pipe_io_wait *)arg);
    assert(pipe);
    if(ready==pipe_write_ready) assert(!ready(arg));
    if(pipe_wait_mode==1) { pipe->size=0;pipe->read_pos=pipe->write_pos; }
    else if(pipe_wait_mode==2) { memcpy(pipe->buffer,"ready",5);pipe->read_pos=0;pipe->write_pos=pipe->size=5; }
    else if(pipe_wait_mode==3) pipe->write_refs=0;
    else if(pipe_wait_mode==4) pipe->read_refs=0;
    else assert(0);
    pipe_wait_mode=0;return ready(arg);
}
void vfs_release_data(const struct vfs_node *node, const uint8_t *data) {
    if(node==&null_node) { assert(!data);return; }
    if(namespace_fixture) { assert(node==&namespace_nodes[5] && data==saved);return; }
    if(rename_fixture) { assert((node==&rename_source || node==&rename_target) && data);return; }
    assert(opening && node==&fixture_node && data==saved);
}
static bool refuse_net_hold;
static unsigned net_holds,net_closes;
int64_t net_hold(uint64_t handle) {
    assert(refuse_net_hold && handle==123);net_holds++;return -1;
}
int64_t net_close(uint64_t handle) {
    assert(refuse_net_hold && handle==123);net_closes++;return 0;
}
static unsigned live_rings;
static int ring_budget=-1;
uint64_t pmm_alloc_frames(uint64_t n) {
    assert(n==PIPE_FRAMES);
    if(!ring_budget)return 0;
    if(ring_budget>0)ring_budget--;
    live_rings++;
    return (uintptr_t)malloc(n*PAGE_SIZE);
}
void *pmm_phys_to_virt(uint64_t p) { return (void *)(uintptr_t)p; }
void pmm_free_frame_range(uint64_t p,uint64_t n) {
    assert(p && live_rings && n==PIPE_FRAMES);
    free((void *)(uintptr_t)p);live_rings--;
}
void *kmalloc(size_t size) { return fail_alloc ? NULL : malloc(size); }
void kfree(void *ptr) { free(ptr); }
bool fs_write_file(const char *path, const uint8_t *data, uint64_t size) {
    teardown_writeback_check();
    assert(!strcmp(path,"/test/output")); saves++;
    if (legacy_retirement_watch) assert(!legacy_retirement_watch->rights[0].used);
    if (reentrant_close_fd >= 0) {
        int fd = reentrant_close_fd;
        reentrant_close_fd = -1;
        reentrant_closes++;
        assert(process_file_close(reentrant_close_process, (uint64_t)fd) == 0);
    }
    if (fail_save) return false;
    assert(size<=sizeof(saved));if(size) memcpy(saved,data,size);saved_size=size;
    if(opening) fixture_exists=true;
    return true;
}
bool fs_write_file_retryable(const char *path,const uint8_t *data,uint64_t size,bool *retryable) {
    bool ok=fs_write_file(path,data,size);*retryable=!ok && clean_refusal;return ok;
}
bool fs_write_file_mode(const char *path,const uint8_t *data,uint64_t size,uint64_t mode) {
    bool created=!fixture_exists;bool ok=fs_write_file(path,data,size);
    if(ok && created && mode!=UINT64_MAX) fixture_node.metadata.mode=VFS_MODE_IFREG|(mode&07777);
    return ok;
}
const struct vfs_node *vfs_link_node(const char *path) { (void)path;return NULL; }
const struct vfs_node *vfs_lookup(const char *path) {
    if(namespace_fixture) {
        for(unsigned i=0;i<6;i++) if(namespace_nodes[i].used && !strcmp(path,namespace_nodes[i].path)) return &namespace_nodes[i];
        return NULL;
    }
    if(rename_fixture) {
        if(rename_source.used && !strcmp(path,rename_source.path)) return &rename_source;
        if(rename_target.used && !strcmp(path,rename_target.path)) return &rename_target;
        return NULL;
    }
    if(path_fixture) {
        if(!strcmp(path,dev_node.path)) return &dev_node;
        if(!strcmp(path,null_node.path)) return &null_node;
        for(unsigned i=0;i<7;i++) if(!strcmp(path,path_nodes[i].path)) return &path_nodes[i];
        if(!strcmp(path,"/test/output")) return &fixture_node;
        return NULL;
    }
    if(opening && !strcmp(path,"/")) return &path_nodes[0];
    if(opening && !strcmp(path,"/test")) return &path_nodes[1];
    assert(opening && !strcmp(path,"/test/output"));return fixture_exists?&fixture_node:NULL;
}
bool vfs_read_all(const struct vfs_node *node,const uint8_t **data,uint64_t *size) {
    if(namespace_fixture) { assert(node==&namespace_nodes[5]);*data=saved;*size=saved_size;return true; }
    assert(opening && node==&fixture_node);*data=saved;*size=saved_size;return true;
}
bool fs_delete_directory(const char *path) {
    assert(path_fixture && !strcmp(path, path_nodes[6].path));
    assert(!process_has_open_vfs_prefix(path));
    return !fail_delete;
}
bool fs_delete_file(const char *path) {
    assert(opening && !strcmp(path,"/test/output"));
    if(fail_delete) return false;
    fixture_exists=false;deletes++;return !fail_delete_after;
}
bool vfs_stat(const char *path,struct vfs_metadata *metadata,uint64_t *size,uint64_t *type) {
    assert(opening && !strcmp(path,"/test/output"));
    if(!fixture_exists) return false;
    if(metadata) *metadata=fixture_node.metadata;
    if(size) *size=saved_size;
    if(type) *type=VFS_NODE_FILE;
    return true;
}
static struct process subject;
static void setup(unsigned refs) {
    free(subject.mappings);subject.mappings=NULL;
    clear_process(&subject);memset(write_files,0,sizeof(write_files));
    saves=0;fail_save=false;saved_size=0;
    uint64_t handle=write_file_alloc();assert(handle==1);
    write_files[0].content=content_acquire(NULL,"/test/output",NULL,0);assert(write_files[0].content);
    write_files[0].content->owned=true;
    write_files[0].open_flags=SRV_OPEN_READ|SRV_OPEN_WRITE;
    write_files[0].refs=refs;strcpy(write_files[0].path,"/test/output");
    subject.files[3]=(struct process_file){.used=true,.type=PROCESS_FILE_VFS_WRITE,.handle=1};
    assert(process_file_dup2(&subject,3,1)==1);
}
static void reset_pipes(void) {
    for(unsigned i=0;i<PROCESS_MAX_PIPES;i++)
        if(pipes[i].physical)pmm_free_frame_range(pipes[i].physical,PIPE_FRAMES);
    memset(pipes,0,sizeof(pipes));first_pipe=0;
}

static void pipe_scale(void) {
    clear_process(&subject);reset_pipes();
    uint64_t pair[2];
    ring_budget=1;
    assert(process_file_pipe_pair(&subject,pair)==SRV_ERR_NFILE && !live_rings);
    ring_budget=-1;
    unsigned count=(PROCESS_MAX_OPEN_FILES-3)/2;
    for(unsigned i=0;i<count;i++) {
        assert(!process_file_pipe_pair(&subject,pair));
        assert(pair[0]==3+2*i && pair[1]==4+2*i);
    }
    assert(live_rings==count*2 && pair[1]>128);
    assert(process_file_pipe_pair(&subject,pair)==SRV_ERR_MFILE);
    for(unsigned fd=3;fd<3+count*2;fd++)assert(!process_file_close(&subject,fd));
    assert(!live_rings);
    puts("pipe-scale: PASS allocation rollback, high descriptors and ring reclamation");
}

static void pipe_close_admission(void) {
    clear_process(&subject);reset_pipes();uint64_t fds[2];
    assert(!process_file_pipe(&subject,fds));int64_t result=123;
    assert(!process_file_try_close_pipe(NULL,3,&result) && result==123);
    assert(!process_file_try_close_pipe(&subject,99,&result) && result==123);
    assert(!process_file_try_close_pipe(&subject,3,NULL));
    struct process_file original=subject.files[3];
    const enum process_file_type rejected[]={PROCESS_FILE_STDIO,PROCESS_FILE_VFS,PROCESS_FILE_VFS_WRITE,
        PROCESS_FILE_PIPE_DUPLEX,PROCESS_FILE_PTY_MASTER,PROCESS_FILE_PTY_SLAVE,
        PROCESS_FILE_UNIX_LISTENER,PROCESS_FILE_NET_CONNECTION};
    for(unsigned n=0;n<sizeof(rejected)/sizeof(*rejected);n++) {
        subject.files[3].type=rejected[n];struct process_file before=subject.files[3];
        assert(!process_file_try_close_pipe(&subject,3,&result) && result==123);
        assert(!memcmp(&before,&subject.files[3],sizeof(before)));
    }
    subject.files[3]=original;subject.files[3].handle=PROCESS_MAX_PIPES+1;
    assert(!process_file_try_close_pipe(&subject,3,&result));subject.files[3]=original;
    pipes[0].read_refs=0;assert(!process_file_try_close_pipe(&subject,3,&result));pipes[0].read_refs=1;
    pipes[0].refs=0;assert(!process_file_try_close_pipe(&subject,3,&result));pipes[0].refs=2;
    for(unsigned n=0;n<PROCESS_PIPE_RIGHTS_QUEUE;n++) {
        pipes[0].rights[n].used=true;static struct process_pipe before;before=pipes[0];
        uint64_t generation=subject.file_generations[3];
        assert(!process_file_try_close_pipe(&subject,3,&result));
        assert(!process_file_try_close_pipe(&subject,4,&result));
        assert(result==123 && !memcmp(&before,&pipes[0],sizeof(before)) &&
            !memcmp(&original,&subject.files[3],sizeof(original)) && subject.file_generations[3]==generation);
        pipes[0].rights[n].used=false;
    }
    assert(process_file_dup(&subject,4)==5 && pipes[0].refs==3 && pipes[0].write_refs==2);
    uint64_t generation=subject.file_generations[4];
    assert(process_file_try_close_pipe(&subject,4,&result) && result==0);
    assert(!subject.files[4].used && subject.file_generations[4]==generation+1 && pipes[0].write_refs==1);
    assert(process_file_pipe_write(&subject,5,(const uint8_t *)"abc",3)==3);
    assert(process_file_try_close_pipe(&subject,5,&result) && pipes[0].write_refs==0);
    uint8_t bytes[3];assert(process_file_pipe_read(&subject,3,bytes,3)==3 && !memcmp(bytes,"abc",3));
    assert(process_file_pipe_read(&subject,3,bytes,3)==0); /* EOF after final writer. */
    assert(process_file_try_close_pipe(&subject,3,&result) && !pipes[0].used);
    assert(!process_file_try_close_pipe(&subject,3,&result));
    puts("pipe-close: PASS types/rights/reference refusal without mutation, aliases, generation, buffered EOF and final release");
}
static void pipe_regression(void) {
    clear_process(&subject);reset_pipes();uint64_t fds[2];
    assert(!process_file_pipe(&subject,fds) && fds[0]==3 && fds[1]==4);
    assert(!process_file_set_flags(&subject,3,SRV_FD_NONBLOCK));assert(!process_file_set_flags(&subject,4,SRV_FD_NONBLOCK));
    assert(process_file_pipe_io_safe(&subject,3,SRV_PIPE_BUF,false));
    assert(process_file_pipe_io_safe(&subject,4,SRV_PIPE_BUF,true));
    assert(!process_file_pipe_io_safe(&subject,3,SRV_PIPE_BUF+1,false));
    assert(!process_file_pipe_io_safe(&subject,4,SRV_PIPE_BUF+1,true));
    assert(!process_file_pipe_io_safe(&subject,3,1,true));
    assert(!process_file_pipe_io_safe(&subject,4,1,false));
    assert(!process_file_pipe_io_safe(&subject,99,1,false));
    pipes[0].read_refs=0;assert(!process_file_pipe_io_safe(&subject,4,1,true));pipes[0].read_refs=1;
    pipes[0].rights[0].used=true;
    assert(!process_file_pipe_io_safe(&subject,3,1,false));
    assert(process_file_pipe_io_safe(&subject,4,1,true));pipes[0].rights[0].used=false;
    assert(!process_file_set_flags(&subject,3,0));assert(!process_file_pipe_io_safe(&subject,3,1,false));
    assert(!process_file_set_flags(&subject,3,SRV_FD_NONBLOCK));
    subject.files[5]=(struct process_file){.used=true,.type=PROCESS_FILE_PIPE_DUPLEX,.handle=1,.aux_handle=1};
    assert(process_file_pipe_io_safe(&subject,5,1,false) && process_file_pipe_io_safe(&subject,5,1,true));
    subject.files[5].aux_handle=PROCESS_MAX_PIPES+1;
    assert(!process_file_pipe_io_safe(&subject,5,1,true));
    subject.files[5].type=PROCESS_FILE_PTY_MASTER;
    assert(!process_file_pipe_io_safe(&subject,5,1,false));
    subject.files[5]=(struct process_file){0};
    pipes[0].write_refs=0;assert(process_file_pipe_io_safe(&subject,3,1,false));pipes[0].write_refs=1;
    static uint8_t input[PROCESS_PIPE_CAPACITY+512],output[PROCESS_PIPE_CAPACITY+512],model[PROCESS_PIPE_CAPACITY];
    size_t size=0;unsigned seed=12345,sequence=0;
    for(unsigned iteration=0;iteration<20000;iteration++) {
        seed=seed*1664525+1013904223;size_t request=seed%(PROCESS_PIPE_CAPACITY+113);
        if(seed&0x10000) {
            for(size_t i=0;i<request;i++) input[i]=(uint8_t)(sequence+i);
            size_t expected=PROCESS_PIPE_CAPACITY-size;if(expected>request) expected=request;
            if(request<=SRV_PIPE_BUF && expected<request) expected=0;
            assert(process_file_pipe_io_safe(&subject,4,request,true)==(request<=SRV_PIPE_BUF));
            long result=process_file_pipe_write(&subject,4,input,request);
            assert(result==(request && !expected?SRV_ERR_AGAIN:(long)expected));
            memcpy(model+size,input,expected);size+=expected;sequence+=expected;
        } else {
            memset(output,0xa7,sizeof(output));size_t expected=request<size?request:size;
            assert(process_file_pipe_io_safe(&subject,3,request,false)==(request<=SRV_PIPE_BUF));
            long result=process_file_pipe_read(&subject,3,output,request);
            assert(result==(request && !expected?SRV_ERR_AGAIN:(long)expected));
            assert(!memcmp(output,model,expected));for(size_t i=expected;i<sizeof(output);i++) assert(output[i]==0xa7);
            memmove(model,model+expected,size-expected);size-=expected;
        }
        assert(pipes[0].size==size && pipes[0].read_pos<PROCESS_PIPE_CAPACITY && pipes[0].write_pos<PROCESS_PIPE_CAPACITY);
    }
    if(size) assert(process_file_pipe_read(&subject,3,output,size)==(long)size && !memcmp(output,model,size));
    /* Rights offsets still follow consumed bytes across a wrapped bulk read. */
    assert(process_file_pipe_write(&subject,4,input,200)==200);pipes[0].rights[0]=(struct process_pipe_rights){.used=true,.offset=100};
    assert(process_file_pipe_read(&subject,3,output,100)==100 && pipes[0].rights[0].used && !pipes[0].rights[0].offset);
    assert(process_file_pipe_read(&subject,3,output,100)==100 && !pipes[0].rights[0].used);
    /* A partial free region must not admit an atomic write. The wait predicate
     * tests the requested size, not merely whether any byte fits. */
    assert(process_file_pipe_write(&subject,4,input,PROCESS_PIPE_CAPACITY-20)==PROCESS_PIPE_CAPACITY-20);
    assert(process_file_pipe_write(&subject,4,input,SRV_PIPE_BUF)==SRV_ERR_AGAIN);
    assert(!process_file_set_flags(&subject,3,0));assert(!process_file_set_flags(&subject,4,0));
    /* Per-call nonblocking never changes the blocking file description. */
    assert(process_file_pipe_write_mode(&subject,4,input,SRV_PIPE_BUF,true)==SRV_ERR_AGAIN);
    assert(!subject.files[3].flags && !subject.files[4].flags);
    pipe_wait_mode=1;
    assert(process_file_pipe_write(&subject,4,input,SRV_PIPE_BUF)==SRV_PIPE_BUF && !pipe_wait_mode);
    assert(process_file_pipe_read(&subject,3,output,PROCESS_PIPE_CAPACITY)==SRV_PIPE_BUF);
    pipe_wait_mode=1;assert(process_file_pipe_write(&subject,4,input,PROCESS_PIPE_CAPACITY+17)==PROCESS_PIPE_CAPACITY+17 && !pipe_wait_mode);
    assert(process_file_pipe_read(&subject,3,output,100)==17);
    assert(process_file_pipe_read_mode(&subject,3,output,100,true)==SRV_ERR_AGAIN);
    assert(!subject.files[3].flags && !subject.files[4].flags);
    pipe_wait_mode=2;assert(process_file_pipe_read(&subject,3,output,100)==5 && !memcmp(output,"ready",5));
    pipe_wait_mode=3;assert(process_file_pipe_read(&subject,3,output,100)==0);
    pipes[0].write_refs=1;assert(process_file_pipe_write(&subject,4,input,PROCESS_PIPE_CAPACITY)==PROCESS_PIPE_CAPACITY);
    subject.signal_ignore_mask=1ull<<SRV_SIGNAL_PIPE;
    pipe_wait_mode=4;assert(process_file_pipe_write(&subject,4,input,10)==SRV_ERR_PIPE);
    assert(process_file_close(&subject,3)==0 && process_file_close(&subject,4)==0 && !pipes[0].used);
}
static bool mapping_copyout_fail(void *context, const uint8_t *first, uint64_t first_len,
    const uint8_t *second, uint64_t second_len) {
    (void)context; (void)first; (void)first_len; (void)second; (void)second_len;
    return false;
}
static bool mapping_copyin_prefix(void *context, uint64_t offset, uint8_t *first,
    uint64_t first_len, uint8_t *second, uint64_t second_len) {
    (void)context;
    if (offset) return false;
    memset(first, 'x', first_len); memset(second, 'x', second_len); return true;
}
static void pipe_mapping_commit_regression(void) {
    clear_process(&subject); reset_pipes();
    uint64_t carrier[2], payload[2];
    assert(process_file_pipe_pair(&subject, carrier) == 0);
    assert(process_file_pipe(&subject, payload) == 0);
    current_subject = &subject;
    wait_peer_fd = carrier[0]; wait_replacement_fd = payload[1]; pipe_wait_mode = 11;
    assert(process_file_pipe_read_checked(&subject, carrier[1], 5, false,
        mapping_copyout_fail, NULL) == SRV_ERR_FAULT);
    struct process_pipe *pipe = pipe_at(subject.files[carrier[1]].handle);
    assert(!pipe_wait_mode && pipe && pipe->size == 5 && pipe->rights[0].used);
    struct srv_pipe_message received = {.count = 1};
    uint8_t output[5];
    assert(process_file_recv_message_checked(&subject, carrier[1], output, sizeof(output),
        &received, NULL, NULL) == 5);
    assert(!memcmp(output, "ready", 5) && received.count == 1);
    assert(process_file_pipe_write(&subject, received.fds[0], (const uint8_t *)"x", 1) == 1);
    uint8_t byte;
    assert(process_file_pipe_read(&subject, payload[0], &byte, 1) == 1 && byte == 'x');
    assert(process_file_close(&subject, received.fds[0]) == 0);
    assert(process_file_close(&subject, carrier[0]) == 0 && process_file_close(&subject, carrier[1]) == 0);
    pipe_wait_mode = 1;
    assert(process_file_pipe_write_checked(&subject, payload[1], PROCESS_PIPE_CAPACITY + 1, false,
        mapping_copyin_prefix, NULL) == PROCESS_PIPE_CAPACITY);
    assert(!pipe_wait_mode && pipe_at(subject.files[payload[1]].handle)->size == 0);
    assert(process_file_close(&subject, payload[0]) == 0 && process_file_close(&subject, payload[1]) == 0);
}
static void snapshot_read_regression(void) {
    static uint8_t data[32777],out[16386];
    for(unsigned i=0;i<sizeof(data);i++)data[i]=(uint8_t)(i*37);
    clear_process(&subject);memset(read_files,0,sizeof(read_files));
    static struct process_file_content content;
    content=(struct process_file_content){.refs=1,.data=data,.size=sizeof(data)};
    read_files[0]=(struct process_read_file){.used=true,.refs=2,.content=&content};
    subject.files[3]=(struct process_file){.used=true,.type=PROCESS_FILE_VFS,.handle=1};
    subject.files[4]=subject.files[3];
    memset(out,0xa5,sizeof(out));
    assert(process_file_read(&subject,3,out+1,16384)==16384);
    assert(out[0]==0xa5 && out[16385]==0xa5 && !memcmp(out+1,data,16384));
    assert(process_file_read(&subject,4,out+1,16384)==16384);
    assert(!memcmp(out+1,data+16384,16384) && read_files[0].offset==32768);
    read_file_close(1);assert(read_files[0].used && read_files[0].refs==1);
    assert(process_file_read(&subject,4,out+1,16384)==9 && !memcmp(out+1,data+32768,9));
    assert(!process_file_read(&subject,4,out+1,16384));
    read_files[0].offset=UINT64_MAX;assert(!process_file_read(&subject,4,out+1,16));
    read_files[0].used=false;assert(process_file_read(&subject,4,out+1,16)==-1);
    assert(process_file_read(&subject,5,out+1,16)==-1);
    memset(read_files,0,sizeof(read_files));clear_process(&subject);
}
#include "test_process_cache.inc"
static void large_file_regression(void) {
    setup(1);opening=fixture_exists=true;
    const uint64_t offset=17ull*1024*1024;
    subject.fsize_limit.current=offset+2;
    assert(process_file_write(&subject,3,(const uint8_t *)"A",1)==1);
    assert(process_file_pwrite(&subject,3,(const uint8_t *)"BCDE",4,offset)==2);
    struct process_file_content *content=write_files[0].content;
    assert(content->paged && content->size==offset+2 && write_files[0].offset==1);
    const uint8_t *data=content->data;
    subject.fsize_limit.current=UINT64_MAX;
    fail_alloc=true;
    assert(process_file_truncate(&subject,3,offset+2+PAGE_SIZE)==SRV_ERR_NOMEM);
    fail_alloc=false;
    assert(content->data==data && content->size==offset+2 && write_files[0].offset==1);
    assert(data[0]=='A' && !data[1] && !data[offset-1] && !memcmp(data+offset,"BC",2));
    assert(!process_file_truncate(&subject,3,0));
    assert(!process_file_close(&subject,3) && !process_file_close(&subject,1));
    opening=false;
    puts("process-large-file: PASS promotion, zero fill, short write at RLIMIT_FSIZE and failed growth");
}
static void large_write_regression(void) {
    setup(1);opening=fixture_exists=true;
    const uint64_t boundary=16u*1024*1024;
    const uint8_t marker[]="ELF";
    uint8_t data[5]={0};
    assert(process_file_pwrite(&subject,3,marker,3,boundary)==3);
    assert(process_file_pread(&subject,1,data,5,boundary-2)==5);
    assert(!memcmp(data,"\0\0ELF",5));
    /* Old data and uninitialized slack must never appear as a sparse gap. */
    assert(process_file_truncate(&subject,3,27u*1024*1024)==0);
    assert(process_file_pread(&subject,1,data,5,27u*1024*1024-5)==5);
    assert(!memcmp(data,"\0\0\0\0\0",5));
    fail_alloc=true;
    assert(process_file_pwrite(&subject,1,marker,3,32u*1024*1024)==SRV_ERR_NOMEM);
    fail_alloc=false;
    assert(write_files[0].content->size==27u*1024*1024);
    assert(process_file_pread(&subject,1,data,5,boundary-2)==5 && !memcmp(data,"\0\0ELF",5));
    assert(process_file_truncate(&subject,3,1)==0);
    assert(process_file_pwrite(&subject,3,marker,3,boundary+3)==3);
    assert(process_file_pread(&subject,1,data,5,boundary)==5 && !memcmp(data,"\0\0\0EL",5));
    assert(process_file_truncate(&subject,3,1)==0);
    assert(process_file_close(&subject,3)==0 && process_file_close(&subject,1)==0);
    opening=false;clear_process(&subject);
}
static void positional_regression(void) {
    large_write_regression();
    setup(2);
    write_files[0].open_flags=SRV_OPEN_READ|SRV_OPEN_WRITE|SRV_OPEN_APPEND;
    subject.files[4]=subject.files[3];
    assert(process_file_write(&subject,3,(const uint8_t *)"hello",5)==5);
    assert(process_file_pwrite(&subject,4,(const uint8_t *)"H",1,0)==1);
    assert(write_files[0].offset==5 && write_files[0].content->size==5);
    uint8_t out[16];memset(out,0xa7,sizeof(out));
    assert(process_file_pread(&subject,4,out,10,0)==5 && !memcmp(out,"Hello",5));
    assert(out[5]==0xa7 && write_files[0].offset==5);
    assert(process_file_pwrite(&subject,1,(const uint8_t *)"!",1,8)==1);
    assert(write_files[0].offset==5 && write_files[0].content->size==9);
    assert(process_file_pread(&subject,3,out,9,0)==9);
    assert(out[5]==0 && out[6]==0 && out[7]==0 && out[8]=='!');
    assert(process_file_pread(&subject,3,out,1,INT64_MAX)==0);
    assert(process_file_pread(&subject,3,out,UINT64_MAX,0)==SRV_ERR_INVAL);
    assert(process_file_pread(&subject,3,out,1,-1)==SRV_ERR_INVAL);
    assert(process_file_pread(&subject,3,NULL,0,0)==0);
    assert(process_file_pwrite(&subject,3,NULL,0,INT64_MAX)==0);
    assert(process_file_pwrite(&subject,3,out,1,INT64_MAX)==SRV_ERR_FBIG);
    assert(process_file_pread(&subject,3,NULL,1,0)==SRV_ERR_FAULT);
    assert(process_file_pwrite(&subject,3,NULL,1,0)==SRV_ERR_FAULT);
    assert(process_file_pwrite(&subject,40,out,1,0)==SRV_ERR_BADF);
    assert(process_file_pread(&subject,0,out,1,0)==SRV_ERR_SPIPE);
    uint64_t old_capacity=write_files[0].content->capacity;
    fail_alloc=true;
    assert(process_file_pwrite(&subject,3,out,1,(int64_t)old_capacity)==SRV_ERR_NOMEM);
    fail_alloc=false;
    assert(write_files[0].content->capacity==old_capacity && write_files[0].content->size==9 &&
        write_files[0].offset==5 && write_files[0].content->dirty && !write_files[0].content->failed);
    write_files[0].open_flags=SRV_OPEN_WRITE;
    assert(process_file_pread(&subject,3,out,1,0)==SRV_ERR_BADF);
    subject.files[5]=(struct process_file){.used=true,.type=PROCESS_FILE_PIPE_READ};
    assert(process_file_pread(&subject,5,out,1,0)==SRV_ERR_SPIPE);
    assert(process_file_pwrite(&subject,5,out,1,0)==SRV_ERR_SPIPE);
    subject.files[5].used=false;
    assert(process_file_close(&subject,3)==0 && process_file_close(&subject,4)==0 && process_file_close(&subject,1)==0);
    assert(saved_size==9 && !memcmp(saved,"Hello\0\0\0!",9));
    clear_process(&subject);
}
static void targeted_signal_regression(void) {
    clear_process(&subject);subject.active=true;current_subject=&subject;
    uint64_t bit=1ull<<SRV_SIGNAL_USR1;
    subject.main_signal_mask=bit;
    for(unsigned i=0;i<2;i++) subject.user_threads[i]=(struct process_user_thread){
        .used=true,.active=true,.tid=10+i,.owner=&subject,.signal_mask=bit};
    assert(process_signal_config_current(SRV_SIGNAL_USR1,SRV_SIGNAL_CATCH));
    assert(process_thread_signal(10,SRV_SIGNAL_USR1)==0);
    assert(!process_signal_pending_mask_current());
    current_worker=&subject.user_threads[1];assert(!process_signal_pending_mask_current());
    current_worker=&subject.user_threads[0];assert(process_signal_pending_mask_current()==bit);
    assert(!process_signal_pending_current());
    assert(process_signal_consume_current(bit)==SRV_SIGNAL_USR1);
    assert(!process_signal_consume_current(bit));
    assert(process_queue_signal(&subject,SRV_SIGNAL_USR1));
    assert(process_thread_signal(10,SRV_SIGNAL_USR1)==0);
    assert(process_signal_consume_current(bit)==SRV_SIGNAL_USR1);
    assert(subject.pending_signals==bit); /* Targeted delivery leaves process delivery pending. */
    current_worker=&subject.user_threads[1];assert(process_signal_consume_current(bit)==SRV_SIGNAL_USR1);
    assert(process_thread_signal(1,SRV_SIGNAL_USR1)==0);
    assert(!process_signal_pending_mask_current());
    current_worker=NULL;assert(process_signal_pending_mask_current()==bit);
    assert(process_signal_mask_current(SRV_SIGNAL_UNBLOCK,bit,NULL));assert(process_signal_pending_current());
    assert(process_signal_poll_current()==SRV_SIGNAL_USR1);
    assert(process_thread_signal(10,SRV_SIGNAL_USR1)==0);
    assert(process_thread_signal(11,SRV_SIGNAL_USR1)==0);
    assert(process_signal_config_current(SRV_SIGNAL_USR1,SRV_SIGNAL_IGNORE));
    assert(!subject.user_threads[0].pending_signals && !subject.user_threads[1].pending_signals);
    subject.user_threads[0].active=false;
    assert(process_thread_signal(10,0)==0 && process_thread_signal(10,9)==0 && !subject.killed);
    subject.user_threads[0].used=false;assert(process_thread_signal(10,0)==SRV_ERR_SRCH);
    assert(process_thread_signal(11,64)==SRV_ERR_INVAL);
    assert(!process_thread_signal(11,SRV_SIGNAL_STOP) && subject.job_stop==SRV_SIGNAL_STOP);
    assert(!process_thread_signal(11,SRV_SIGNAL_CONT) && !subject.job_stop && subject.continued_pending);
    assert(process_signal_config_current(SRV_SIGNAL_USR1,SRV_SIGNAL_DEFAULT));
    subject.main_signal_mask=bit;subject.user_threads[1].signal_mask=0;
    assert(process_queue_signal(&subject,SRV_SIGNAL_USR1) && subject.killed);
    current_subject=NULL;current_worker=NULL;
    puts("process-output-host: targeted signal queues, masks, shared consumption, ignored/zombie delivery PASS");
}
void scheduler_account_now(void) {}
bool timer_reference_ready(void) { return true; }
static void cpu_usage_regression(void) {
    clear_process(&subject);subject.allocated=true;current_subject=&subject;current_worker=NULL;
    subject.user_threads[0].owner=&subject;
    process_account_cpu(&subject,NULL,true,100);process_account_cpu(&subject,NULL,false,25);
    process_account_cpu(&subject,&subject.user_threads[0],true,300);
    process_account_cpu(&subject,&subject.user_threads[0],false,50);
    subject.peak_mapped_bytes=8192;struct srv_usage usage;
    assert(!process_usage(SRV_USAGE_SELF,&usage) && usage.user_us==400 && usage.system_us==75 && usage.peak_mapped_bytes==8192);
    assert(!process_usage(SRV_USAGE_THREAD,&usage) && usage.user_us==100 && usage.system_us==25);
    current_worker=&subject.user_threads[0];
    assert(!process_usage(SRV_USAGE_THREAD,&usage) && usage.user_us==300 && usage.system_us==50);
    static struct process child;memset(&child,0,sizeof(child));child.user_us=600;child.system_us=70;
    child.child_user_us=100;child.child_system_us=10;child.peak_mapped_bytes=4096;child.child_peak_bytes=16384;
    process_account_child(&subject,&child);
    assert(!process_usage(SRV_USAGE_CHILDREN,&usage) && usage.user_us==700 && usage.system_us==80 && usage.peak_mapped_bytes==16384);
    assert(process_usage(7,&usage)==SRV_ERR_INVAL && process_usage(0,NULL)==SRV_ERR_INVAL);
    current_subject=NULL;current_worker=NULL;
    puts("process-usage: PASS process/main/worker isolation and reaped descendant accumulation");
}
static void open_flags_regression(void) {
    clear_process(&subject);memset(write_files,0,sizeof(write_files));
    opening=fixture_exists=true;memcpy(saved,"seed",4);saved_size=4;saves=0;
    assert(process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE|SRV_OPEN_CREATE|SRV_OPEN_EXCL)==SRV_ERR_EXIST && saves==0);
    fixture_node.immutable=true;
    assert(process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE)==SRV_ERR_ACCES);
    assert(process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE|SRV_OPEN_TRUNC)==SRV_ERR_ACCES && !saves);
    fixture_node.immutable=false;
    for(unsigned i=0;i<FILE_RESERVE;i++)assert(write_file_alloc()==i+1);
    fail_alloc=true;
    assert(process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE)==SRV_ERR_NOMEM);
    fail_alloc=false;
    for(unsigned i=FILE_RESERVE;i<PROCESS_MAX_WRITE_FILES;i++)assert(write_file_alloc()==i+1);
    assert(process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE)==SRV_ERR_NFILE);
    for(unsigned i=0;i<PROCESS_MAX_WRITE_FILES;i++)write_file_free(i+1);
    for(unsigned i=0;i<FILE_RESERVE;i++) read_files[i].used=true;
    fail_alloc=true;
    assert(process_file_alloc(&subject,&fixture_node,saved,saved_size)==SRV_ERR_NOMEM);
    fail_alloc=false;
    for(unsigned i=FILE_RESERVE;i<PROCESS_MAX_READ_FILES;i++) {
        extra_reads[i-FILE_RESERVE]=calloc(1,sizeof(*read_slot(i)));
        read_slot(i)->used=true;
    }
    assert(process_file_alloc(&subject,&fixture_node,saved,saved_size)==SRV_ERR_NFILE);
    for(unsigned i=0;i<PROCESS_MAX_READ_FILES;i++)read_free_slot(i);
    for(unsigned i=0;i<PROCESS_MAX_OPEN_FILES;i++) subject.files[i].used=true;
    assert(process_file_alloc(&subject,&fixture_node,saved,saved_size)==SRV_ERR_MFILE);
    clear_process(&subject);
    long fd=process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE);assert(fd==3);
    uint8_t byte;assert(process_file_read(&subject,fd,&byte,1)<0);
    assert(process_file_write(&subject,fd,(const uint8_t *)"X",1)==1 && process_file_close(&subject,fd)==0);
    assert(saved_size==4 && !memcmp(saved,"Xeed",4));
    fd=process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE|SRV_OPEN_APPEND|SRV_OPEN_CLOEXEC);
    assert(fd==3 && process_file_seek(&subject,fd,0,0)==0);
    assert(process_file_write(&subject,fd,(const uint8_t *)"Y",1)==1);
    long alias=process_file_dup(&subject,fd);assert(alias==4);
    assert(process_file_get_flags(&subject,alias)==(SRV_FD_WRITE|SRV_FD_APPEND));
    assert(process_file_set_flags(&subject,alias,SRV_FD_NONBLOCK)==0);
    assert(process_file_get_flags(&subject,fd)==(SRV_FD_WRITE|SRV_FD_NONBLOCK));
    assert(process_file_get_fd_flags(&subject,fd)==SRV_FD_CLOEXEC);
    assert(process_file_seek(&subject,fd,0,0)==0 && process_file_write(&subject,fd,(const uint8_t *)"Z",1)==1);
    struct process_write_file *write=write_file_at(subject.files[3].handle);fail_alloc=true;
    write->offset=write->content->capacity;
    assert(process_file_write(&subject,fd,(const uint8_t *)"!",1)==SRV_ERR_NOMEM && !write->content->failed);
    assert(process_file_truncate(&subject,fd,write->content->capacity+1)==SRV_ERR_NOMEM && !write->content->failed && write->content->size==5);
    fail_alloc=false;
    assert(process_file_close(&subject,alias)==0 && process_file_close(&subject,fd)==0);
    assert(saved_size==5 && !memcmp(saved,"ZeedY",5));
    fd=process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE|SRV_OPEN_TRUNC|SRV_OPEN_APPEND);
    assert(fd==3 && process_file_seek(&subject,fd,0,1)==0);
    assert(process_file_write(&subject,fd,(const uint8_t *)"T",1)==1 && process_file_close(&subject,fd)==0 && saved_size==1 && saved[0]=='T');
    fixture_exists=false;
    fd=process_file_open_write(&subject,"/test/output",SRV_OPEN_READ|SRV_OPEN_CREATE|SRV_OPEN_EXCL);
    assert(fd==3 && fixture_exists && !saved_size);
    assert(process_file_read(&subject,fd,&byte,1)==0 && process_file_write(&subject,fd,&byte,1)<0);
    assert(process_file_truncate(&subject,fd,1)==SRV_ERR_BADF);
    assert(process_file_pwrite(&subject,fd,&byte,1,0)==SRV_ERR_BADF && process_file_close(&subject,fd)==0);
    opening=false;
    puts("process-open: PASS offset/access/append flags, exclusive refusal, readonly create, failed-write preservation");
}
static void coherence_regression(void) {
    clear_process(&subject);memset(read_files,0,sizeof(read_files));memset(write_files,0,sizeof(write_files));
    opening=fixture_exists=true;memcpy(saved,"seed",4);saved_size=4;saves=0;
    int reader=process_file_alloc(&subject,&fixture_node,saved,saved_size);
    assert(reader==3);
    fail_alloc=true;
    assert(process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE)==SRV_ERR_NOMEM);
    fail_alloc=false;
    unsigned char out[16];assert(process_file_pread(&subject,reader,out,4,0)==4 && !memcmp(out,"seed",4));
    int first=process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE);
    int second=process_file_open_write(&subject,"/test/output",SRV_OPEN_READ|SRV_OPEN_WRITE);
    assert(first==4 && second==5 && process_file_write(&subject,first,(const uint8_t *)"ONE",3)==3);
    assert(process_file_pread(&subject,reader,out,4,0)==4 && !memcmp(out,"ONEd",4));
    assert(process_file_pwrite(&subject,second,(const uint8_t *)"two",3,4)==3);
    uint64_t size=0;assert(process_open_file_size("/test/output",&size) && size==7);
    assert(process_file_seek(&subject,first,0,1)==3 && process_file_seek(&subject,second,0,1)==0);
    assert(process_file_truncate(&subject,second,2)==0);
    assert(process_file_pread(&subject,reader,out,16,0)==2 && !memcmp(out,"ON",2));
    assert(process_file_truncate(&subject,first,5)==0);
    assert(process_file_pread(&subject,second,out,16,0)==5 && !memcmp(out,"ON\0\0\0",5));
    assert(process_file_flush(&subject,reader)==0 && saved_size==5 && !memcmp(saved,out,5));
    int third=process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE|SRV_OPEN_TRUNC);
    assert(third==6 && process_file_pread(&subject,reader,out,1,0)==0);
    assert(process_file_write(&subject,first,(const uint8_t *)"X",1)==1);
    assert(process_file_close(&subject,second)==0 && process_file_close(&subject,third)==0 && process_file_close(&subject,first)==0);
    assert(saved_size==4 && !memcmp(saved,"\0\0\0X",4));
    assert(process_file_pread(&subject,reader,out,16,0)==4 && !memcmp(saved,out,4));
    assert(process_file_seek(&subject,reader,99,0)==99 && process_file_read(&subject,reader,out,1)==0);
    assert(process_file_seek(&subject,reader,INT64_MAX,1)==SRV_ERR_OVERFLOW);
    assert(process_file_close(&subject,reader)==0 && !content_find("/test/output"));
    opening=false;
    puts("process-content: PASS independent opens, reader promotion, OOM preservation, truncate/offset/flush/close lifetime");
}
static void writeback_retry_regression(void) {
    clear_process(&subject);opening=fixture_exists=true;
    memcpy(saved,"seed",4);saved_size=4;saves=0;
    int reader=process_file_alloc(&subject,&fixture_node,saved,saved_size);
    int first=process_file_open_write(&subject,"/test/output",SRV_OPEN_READ|SRV_OPEN_WRITE);
    int second=process_file_open_write(&subject,"/test/output",SRV_OPEN_READ|SRV_OPEN_WRITE);
    int alias=process_file_dup_min(&subject,first,10,false);assert(alias==10);
    assert(process_file_write(&subject,first,(const uint8_t *)"NEW",3)==3);
    fail_save=clean_refusal=true;
    assert(process_file_flush(&subject,reader)==SRV_ERR_IO && saves==1);
    struct process_file_content *content=content_find("/test/output");
    assert(content && content->dirty && !content->failed);
    assert(process_file_poll(&subject,alias,SRV_POLLOUT)==SRV_POLLOUT);
    assert(process_file_flush(&subject,alias)==SRV_ERR_IO && saves==2);
    uint8_t data[4];assert(process_file_pread(&subject,second,data,4,0)==4 && !memcmp(data,"NEWd",4));
    assert(saved_size==4 && !memcmp(saved,"seed",4));
    assert(process_file_seek(&subject,alias,0,1)==3 && process_file_seek(&subject,second,0,1)==0);
    assert(process_file_sync_all()==-1 && saves==3); /* Once per content, not open. */
    fail_save=clean_refusal=false;
    assert(process_file_sync_all()==0 && saves==4 && !content->dirty);
    assert(saved_size==4 && !memcmp(saved,"NEWd",4));
    assert(!process_file_close(&subject,alias) && !process_file_close(&subject,first));
    assert(!process_file_close(&subject,second) && !process_file_close(&subject,reader));
    assert(!content_find("/test/output") && saves==4);opening=false;

    clear_process(&subject);opening=fixture_exists=true;
    memcpy(saved,"seed",4);saved_size=4;saves=0;
    reader=process_file_alloc(&subject,&fixture_node,saved,saved_size);
    first=process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE);
    assert(process_file_write(&subject,first,(const uint8_t *)"only",4)==4);
    fail_save=clean_refusal=true;
    assert(process_file_close(&subject,first)==SRV_ERR_IO);
    unsigned before=saves;
    assert(process_file_sync_all()==-1 && saves==before+1);
    fail_save=clean_refusal=false;
    assert(process_file_sync_all()==0 && saved_size==4 && !memcmp(saved,"only",4));
    assert(!process_file_close(&subject,reader));opening=false;

    setup(1);assert(process_file_write(&subject,3,(const uint8_t *)"bad",3)==3);
    fail_save=true;
    assert(process_file_flush(&subject,3)==SRV_ERR_IO && saves==1);
    assert(process_file_poll(&subject,3,SRV_POLLOUT)==SRV_POLLERR);
    fail_save=false;assert(process_file_flush(&subject,3)==SRV_ERR_IO && saves==1);
    assert(finish_process_files(&subject,0)==1 && saves==1);
    setup(1);assert(process_file_write(&subject,3,(const uint8_t *)"full",4)==4);
    fail_save=clean_refusal=true;
    assert(finish_process_files(&subject,0)==1 && !content_find("/test/output"));
    fail_save=clean_refusal=false;
    puts("process-writeback: PASS clean refusal preserves shared data/offsets and permits retry; uncertain failure sticks; exit still reports errors");
}
static void null_device_regression(void) {
    static struct process child;
    clear_process(&subject);clear_process(&child);
    path_fixture=true;saves=0;
    uint8_t byte=42;
    assert(process_file_open_flags(&subject,"/dev/null/",SRV_OPEN_READ)==SRV_ERR_NOTDIR);
    assert(process_file_open_flags(&subject,"/dev/null",SRV_OPEN_READ|SRV_OPEN_DIRECTORY)==SRV_ERR_NOTDIR);
    assert(process_file_open_flags(&subject,"/dev/null",SRV_OPEN_CREATE|SRV_OPEN_WRITE|SRV_OPEN_EXCL)==SRV_ERR_EXIST);
    assert(process_file_open_flags(&subject,"/dev/missing",SRV_OPEN_READ)==SRV_ERR_NOENT);
    assert(process_file_open_flags(&subject,"/dev/null",SRV_OPEN_READ|SRV_OPEN_TRUNC)==SRV_ERR_INVAL);
    int input=process_file_open_flags(&subject,"/dev/./null",SRV_OPEN_READ);
    assert(input==3 && process_file_write(&subject,input,&byte,1)==SRV_ERR_BADF);
    assert(process_file_dup2(&subject,input,0)==0 && !process_file_close(&subject,input));
    assert(!process_stdin_read(&subject,&byte,1) && byte==42);
    assert(process_set_stdout_redirect(&subject,"/dev/null",false));
    assert(process_set_stdout_redirect(&subject,"/dev/null",true));
    assert(process_file_get_flags(&subject,1)==(SRV_FD_WRITE|SRV_FD_APPEND));
    assert(process_file_read(&subject,1,&byte,1)==SRV_ERR_BADF);
    int fd=process_file_open_flags(&subject,"/dev/null",SRV_OPEN_READ|SRV_OPEN_WRITE|SRV_OPEN_CLOEXEC);
    assert(fd==3 && process_file_dup2(&subject,fd,2)==2);
    assert(!process_file_get_fd_flags(&subject,2) && process_file_get_fd_flags(&subject,3)==SRV_FD_CLOEXEC);
    assert(!process_inherit_files(&child,&subject));
    close_cloexec_files(&child);
    assert(!child.files[3].used && subject.files[3].used);
    assert(!process_file_set_flags(&child,2,SRV_FD_NONBLOCK));
    assert(process_file_get_flags(&subject,3)==(SRV_FD_READ|SRV_FD_WRITE|SRV_FD_NONBLOCK));
    assert(process_file_get_flags(&subject,1)==(SRV_FD_WRITE|SRV_FD_APPEND));
    assert(!finish_process_files(&subject,0));
    child.fsize_limit.current=0;
    assert(!process_stdin_read(&child,&byte,1) && byte==42);
    assert(process_output_write(&child,1,&byte,1)==1);
    assert(process_file_pwrite(&child,2,&byte,1,INT64_MAX)==1);
    assert(!process_file_pread(&child,2,&byte,1,123) && byte==42);
    assert(!process_file_seek(&child,2,123,0) && process_file_seek(&child,2,0,3)==SRV_ERR_INVAL);
    assert(!process_file_write(&child,2,NULL,0) && process_file_write(&child,2,NULL,1)==SRV_ERR_FAULT);
    assert(process_file_poll(&child,2,SRV_POLLIN|SRV_POLLOUT)==(SRV_POLLIN|SRV_POLLOUT));
    assert(process_file_truncate(&child,2,5)<0);
    struct vfs_metadata metadata;uint64_t size,type;
    assert(!process_file_stat(&child,2,NULL,&metadata,&size,&type));
    assert(!size && metadata.inode==9 && metadata.mode==(VFS_MODE_IFCHR|0666) && type==VFS_NODE_NULL);
    assert(!content_find("/dev/null") && !finish_process_files(&child,0) && !saves);
    for(unsigned i=0;i<PROCESS_MAX_READ_FILES;i++) assert(!read_slot(i) || !read_slot(i)->used);
    path_fixture=false;
    puts("process-null: PASS EOF, redirects, access, dup2, inheritance, CLOEXEC, stat and no storage");
}
static void inheritance_exit_regression(void) {
    static struct process child;
    /* Actual table inheritance, both exit orders, clean and sticky failures. */
    for(unsigned parent_first=0;parent_first<2;parent_first++) {
        for(unsigned hard=0;hard<2;hard++) {
            setup(1);clear_process(&child);
            assert(!process_inherit_files(&child,&subject) && write_files[0].refs==4);
            assert(process_file_write(&child,1,(const uint8_t *)"child",5)==5);
            assert(process_file_seek(&subject,3,0,1)==5);
            struct process *first=parent_first?&subject:&child;
            struct process *survivor=parent_first?&child:&subject;
            fail_save=true;clean_refusal=!hard;
            assert(finish_process_files(first,0)==1 && saves==1 && write_files[0].refs==2);
            struct process_file_content *content=content_find("/test/output");
            assert(content && content->dirty && content->failed==(bool)hard);
            uint8_t data[5];
            assert(process_file_pread(survivor,3,data,5,0)==5 && !memcmp(data,"child",5));
            assert(process_file_poll(survivor,3,SRV_POLLOUT)==(hard?SRV_POLLERR:SRV_POLLOUT));
            fail_save=false;
            assert(process_file_flush(survivor,3)==(hard?SRV_ERR_IO:0));
            assert(saves==(hard?1U:2U));
            if(!hard) assert(saved_size==5 && !memcmp(saved,"child",5));
            assert(finish_process_files(survivor,7)==7); /* Explicit status wins. */
            assert(!content_find("/test/output") && !write_files[0].used);
            clean_refusal=false;
        }
        /* A nonstandard inherited descriptor remains buffered until last close. */
        setup(1);assert(!process_file_close(&subject,1));clear_process(&child);
        assert(!process_inherit_files(&child,&subject));
        assert(process_file_write(&child,3,(const uint8_t *)"last",4)==4);
        struct process *first=parent_first?&subject:&child;
        struct process *last=parent_first?&child:&subject;
        fail_save=true;
        assert(finish_process_files(first,0)==0 && saves==0 && write_files[0].refs==1);
        assert(finish_process_files(last,0)==1 && saves==1 && !content_find("/test/output"));
        fail_save=false;
    }

    /* CLOEXEC is per descriptor; closing a child alias must not flush a parent. */
    setup(1);clear_process(&child);
    assert(!process_file_set_fd_flags(&subject,3,SRV_FD_CLOEXEC));
    assert(!process_inherit_files(&child,&subject));
    assert(process_file_write(&child,3,(const uint8_t *)"keep",4)==4);
    close_cloexec_files(&child);
    assert(!child.files[3].used && subject.files[3].used && saves==0);
    assert(process_file_get_fd_flags(&subject,3)==SRV_FD_CLOEXEC);
    assert(process_file_dup2(&child,1,3)==3 && !process_file_get_fd_flags(&child,3));
    assert(process_file_seek(&child,3,0,1)==4);
    assert(cleanup_process_files(&child) && saves==0 && write_files[0].refs==2);
    assert(!finish_process_files(&subject,0) && saves==1);

    /* A later clone failure rolls back acquired refs without publishing dirty data. */
    setup(1);clear_process(&child);
    assert(process_file_write(&subject,3,(const uint8_t *)"stay",4)==4);
    subject.files[20]=(struct process_file){.used=true,.type=PROCESS_FILE_NET_CONNECTION,.handle=123};
    refuse_net_hold=true;net_holds=net_closes=0;
    assert(!process_configure_stdio_fds(&child,&subject,1,3,20));
    assert(net_holds==1 && !net_closes && write_files[0].refs==2 && !saves);
    for(unsigned i=0;i<3;i++) assert(child.files[i].type==PROCESS_FILE_STDIO);
    net_holds=0;
    assert(process_inherit_files(&child,&subject)==SRV_ERR_NOMEM);
    assert(net_holds==1 && !child.files[20].used && write_files[0].refs==4);
    assert(cleanup_process_files(&child) && write_files[0].refs==2 && !saves && !net_closes);
    assert(!process_file_close(&subject,20) && net_closes==1);refuse_net_hold=false;
    assert(!finish_process_files(&subject,0) && saves==1 && saved_size==4 && !memcmp(saved,"stay",4));

    /* A child retaining only a reader owns the pending content after parent exit. */
    for(unsigned hard=0;hard<2;hard++) {
        clear_process(&subject);clear_process(&child);opening=fixture_exists=true;
        memcpy(saved,"seed",4);saved_size=4;saves=0;
        int reader=process_file_alloc(&subject,&fixture_node,saved,saved_size);
        int writer=process_file_open_write(&subject,"/test/output",SRV_OPEN_WRITE);
        assert(!process_inherit_files(&child,&subject));
        assert(!process_file_close(&child,writer));
        assert(process_file_write(&subject,writer,(const uint8_t *)"live",4)==4);
        fail_save=true;clean_refusal=!hard;
        assert(finish_process_files(&subject,0)==1 && saves==1);
        assert(!write_files[0].used && content_find("/test/output"));
        uint8_t data[4];assert(process_file_read(&child,reader,data,4)==4 && !memcmp(data,"live",4));
        fail_save=false;
        assert(process_file_sync_all()==(hard?-1:0) && saves==(hard?1U:2U));
        assert(finish_process_files(&child,0)==(hard?1U:0U));
        assert(!content_find("/test/output"));opening=clean_refusal=false;
    }
    puts("process-inheritance: PASS shared offsets, both exit orders, clean/sticky errors, CLOEXEC/reuse, partial clone rollback and reader-only survivors");
}
static void orphan_io_failure_regression(void) {
    clear_process(&subject);opening=fixture_exists=true;
    struct vfs_inode_space space={.device=77};
    fixture_node.space=&space;
    fixture_node.metadata=(struct vfs_metadata){.inode=41,.mode=VFS_MODE_IFREG|0600,.nlink=1};
    memcpy(saved,"seed",4);saved_size=4;
    int reader=process_file_alloc(&subject,&fixture_node,saved,saved_size);assert(reader>=0);
    fail_delete_after=true;assert(process_unlink_file("/test/output")==SRV_ERR_IO);fail_delete_after=false;
    assert(!fixture_exists && !content_find("/test/output"));
    struct vfs_metadata metadata;uint64_t size,type;
    fixture_node.space=NULL;
    uint64_t device;
    assert(!process_file_stat(&subject,reader,&device,&metadata,&size,&type) &&
           device==77 && metadata.inode==41 && !metadata.nlink && size==4);
    assert(!process_file_close(&subject,reader));opening=false;
    puts("process-unlink: PASS post-removal I/O failure retains orphan identity");
}
static void orphan_lock_regression(void) {
    clear_process(&subject);subject.pid=100;
    opening=fixture_exists=true;fixture_node.metadata=(struct vfs_metadata){.inode=42,.mode=VFS_MODE_IFREG|0600,.nlink=1};
    memcpy(saved,"seed",4);saved_size=4;deletes=0;
    int reader=process_file_alloc(&subject,&fixture_node,saved,saved_size);
    fail_alloc=true;assert(process_unlink_file("/test/output")==SRV_ERR_NOMEM && !deletes);fail_alloc=false;
    fail_delete=true;assert(process_unlink_file("/test/output")==SRV_ERR_IO && !deletes);fail_delete=false;
    int writer=process_file_open_write(&subject,"/test/output",SRV_OPEN_READ|SRV_OPEN_WRITE);
    struct process other=subject;other.pid=101;
    struct srv_flock lock={.type=SRV_F_WRLCK,.start=0,.len=100};
    assert(!process_file_set_lock(&subject,writer,&lock,false));
    lock.type=SRV_F_UNLCK;lock.start=40;lock.len=20;
    assert(!process_file_set_lock(&subject,writer,&lock,false));
    lock=(struct srv_flock){.type=SRV_F_WRLCK,.start=20,.len=1};
    assert(!process_file_get_lock(&other,reader,&lock) && lock.type==SRV_F_WRLCK && lock.start==0 && lock.len==40 && lock.pid==100);
    lock=(struct srv_flock){.type=SRV_F_WRLCK,.start=45,.len=1};
    assert(!process_file_get_lock(&other,reader,&lock) && lock.type==SRV_F_UNLCK);
    lock=(struct srv_flock){.type=SRV_F_WRLCK,.start=70,.len=1};
    assert(!process_file_get_lock(&other,reader,&lock) && lock.start==60 && lock.len==40);
    assert(!process_unlink_file("/test/output") && deletes==1 && !content_find("/test/output"));
    struct vfs_metadata metadata;uint64_t size,type;
    assert(!process_file_stat(&subject,reader,NULL,&metadata,&size,&type) && metadata.inode==42 && !metadata.nlink && size==4);
    int replacement=process_file_open_write(&subject,"/test/output",SRV_OPEN_CREATE|SRV_OPEN_WRITE);
    assert(replacement>=0 && process_file_write(&subject,replacement,(const uint8_t *)"new",3)==3);
    lock=(struct srv_flock){.type=SRV_F_WRLCK,.start=0,.len=1};
    other.files[replacement]=subject.files[replacement];
    assert(!process_file_get_lock(&other,replacement,&lock) && lock.type==SRV_F_UNLCK);
    assert(process_file_write(&subject,writer,(const uint8_t *)"old!",4)==4 && !process_file_close(&subject,writer));
    uint8_t data[4];assert(process_file_pread(&subject,reader,data,4,0)==4 && !memcmp(data,"old!",4));
    assert(!process_file_close(&subject,reader) && !process_file_close(&subject,replacement));
    assert(saved_size==3 && !memcmp(saved,"new",3));
    /* A table-full split must leave every existing range unchanged. */
    static struct process_file_content identities[PROCESS_MAX_FILE_LOCKS];
    memset(file_locks,0,sizeof(file_locks));
    for(unsigned i=0;i<PROCESS_MAX_FILE_LOCKS;i++) assert(!file_lock_update(i+1,&identities[i],0,100,SRV_F_WRLCK));
    struct process_file_lock before[PROCESS_MAX_FILE_LOCKS];memcpy(before,file_locks,sizeof(before));
    assert(file_lock_update(1,&identities[0],40,60,SRV_F_UNLCK)==SRV_ERR_NOLCK && !memcmp(before,file_locks,sizeof(before)));
    memset(file_locks,0,sizeof(file_locks));opening=false;
    puts("process-orphan: PASS unlink rollback, retained inode/locks, pathname reuse isolation, last-close and lock split exhaustion");
}
static void path_context_regression(void) {
    clear_process(&subject);current_subject=&subject;path_fixture=true;
    for(unsigned i=0;i<7;i++) path_nodes[i].used=true;
    char out[160]="unchanged";
    assert(!process_path_context(SRV_PATH_GETCWD,NULL,out,sizeof(out)) && !strcmp(out,"/"));
    assert(!process_path_context(SRV_PATH_CHDIR,"/test/dir",NULL,0));
    assert(!process_path_context(SRV_PATH_RESOLVE_DIRECTORY,"../new///",out,sizeof(out)) && !strcmp(out,"/test/new"));
    assert(process_path_context(SRV_PATH_RESOLVE_DIRECTORY,"../new/.",out,sizeof(out))==SRV_ERR_NOENT);
    assert(process_path_context(SRV_PATH_RESOLVE,"../new/",out,sizeof(out))==SRV_ERR_NOENT);
    assert(process_umask(0077)==0 && process_creation_mode("/test/output",06777)==06700 && process_umask(0)==0077);
    subject.desktop_creation_defaults=true;
    subject.creation_mask=0077;
    strcpy(subject.local_name.name,"alpha");
    assert(process_creation_mode("/fat/shared/alpha/sub/doc",0666)==0644);
    assert(process_creation_mode("/fat/shared/alpha/sub",0777)==0755);
    assert(process_creation_mode("/fat/shared/alpha/private",0600)==0600);
    assert(process_creation_mode("/fat/shared/alpha2/doc",0666)==0600);
    assert(process_creation_mode("/fat/shared-old/alpha/doc",0666)==0600);
    assert(process_creation_mode("/fat/home/local-alpha/doc",0666)==0600);
    assert(process_umask(0077)==0077 && process_creation_mode("/fat/shared/alpha/doc",0666)==0600);
    process_umask(0);
    subject.local_name=(struct srv_process_local_name){0};
    assert(!process_path_context(SRV_PATH_RESOLVE,"../output",out,sizeof(out)) && !strcmp(out,"/test/output"));
    assert(process_path_context(SRV_PATH_RESOLVE,"../output/..",out,sizeof(out))==SRV_ERR_NOTDIR);
    assert(process_path_context(SRV_PATH_RESOLVE,"../absent/..",out,sizeof(out))==SRV_ERR_NOENT);
    /* deskfs passes its immutable raw path to OPEN_MODE without a preliminary
     * PATH_CONTEXT call. The production open must retain the same traversal
     * checks, including components which would disappear during dot folding. */
    assert(process_file_open_flags(&subject,"/test/output/..",SRV_OPEN_READ|SRV_OPEN_DIRECTORY|SRV_OPEN_CLOEXEC)==SRV_ERR_NOTDIR);
    assert(process_file_open_flags(&subject,"/test/absent/..",SRV_OPEN_READ|SRV_OPEN_DIRECTORY|SRV_OPEN_CLOEXEC)==SRV_ERR_NOENT);
    assert(process_file_open_flags(&subject,"../output/..",SRV_OPEN_READ|SRV_OPEN_DIRECTORY|SRV_OPEN_CLOEXEC)==SRV_ERR_NOTDIR);
    long checked_open=process_file_open_flags(&subject,"../dir",SRV_OPEN_READ|SRV_OPEN_DIRECTORY|SRV_OPEN_CLOEXEC);
    assert(checked_open>=0 && process_file_get_fd_flags(&subject,checked_open)==SRV_FD_CLOEXEC);
    assert(!process_file_close(&subject,checked_open));
    assert(process_path_context(SRV_PATH_CHDIR,"/test/output",NULL,0)==SRV_ERR_NOTDIR);
    assert(process_path_context(SRV_PATH_CHDIR,"",NULL,0)==SRV_ERR_NOENT);
    assert(process_path_context(SRV_PATH_CHDIR,NULL,NULL,0)==SRV_ERR_FAULT);
    strcpy(out,"unchanged");
    assert(process_path_context(SRV_PATH_GETCWD,NULL,out,3)==SRV_ERR_RANGE && !strcmp(out,"unchanged"));
    assert(!process_path_context(SRV_PATH_RESOLVE,"../../../../new",out,sizeof(out)) && !strcmp(out,"/new"));
    char huge[SRV_NAME_MAX+2];memset(huge,'a',sizeof(huge)-1);huge[sizeof(huge)-1]=0;
    assert(process_path_context(SRV_PATH_RESOLVE,huge,out,sizeof(out))==SRV_ERR_NAMETOOLONG);
    assert(!process_path_context(SRV_PATH_GETCWD,NULL,out,sizeof(out)) && !strcmp(out,"/test/dir"));
    long fd=process_file_alloc(&subject,&path_nodes[2],NULL,0);assert(fd==3);
    assert(process_has_open_vfs_prefix("/test/dir"));
    /* Foreign-commit admission advances the real live cookie, never a cache.
     * A rejected publication/scheduler/descriptor proof changes no output. */
    for(unsigned i=0;i<7;i++)path_nodes[i].used=true;
    struct srv_dirent_info admitted[2];memset(admitted,0xa5,sizeof(admitted));
    unsigned char unchanged[sizeof(admitted)];memcpy(unchanged,admitted,sizeof(admitted));
    int64_t result=99;directory_atomic=true;view_blocked=true;
    assert(!process_directory_try_read_info(fd,admitted,sizeof(admitted),&result) && result==99);
    assert(!memcmp(admitted,unchanged,sizeof(admitted)) && read_file_at(subject.files[fd].handle)->offset==0);
    view_blocked=false;directory_atomic=false;
    assert(!process_directory_try_read_info(fd,admitted,sizeof(admitted),&result));
    directory_atomic=true;
    assert(process_directory_try_read_info(fd,admitted,sizeof(admitted),&result) && result==2);
    assert(!strcmp(admitted[0].entry.name,".") && !strcmp(admitted[1].entry.name,".."));
    path_nodes[3].size=123;path_nodes[3].metadata.mtime=789;
    struct process_file_content *snapshot_live=content_acquire(&path_nodes[3],path_nodes[3].path,NULL,456);assert(snapshot_live);
    assert(process_directory_try_read_info(fd,admitted,sizeof(admitted),&result) && result==2);
    assert(admitted[0].device==vfs_node_device(&path_nodes[3]) && admitted[0].device);
    assert(!strcmp(admitted[0].entry.name,"a") && admitted[0].size==456 && admitted[0].modified==789);
    assert(!content_release(snapshot_live));path_nodes[3].size=path_nodes[3].metadata.mtime=0;
    assert(process_directory_try_read_info(fd,admitted,sizeof(admitted),&result) && result==0);
    assert(!process_directory_try_read_info(fd,admitted,sizeof(admitted)-1,&result));
    assert(!process_directory_try_read_info(99,admitted,sizeof(admitted),&result));
    assert(process_file_seek(&subject,fd,0,0)==0);
    long alias=process_file_dup(&subject,fd);assert(alias==4);
    result=99;assert(!process_directory_try_read_info(fd,admitted,sizeof(admitted),&result) && result==99);
    assert(read_file_at(subject.files[fd].handle)->offset==0);directory_atomic=false;

    struct srv_dirent entry;
    assert(process_directory(SRV_DIRECTORY_READ,fd,&entry,sizeof(entry))==1 && !strcmp(entry.name,".") && entry.inode==3);
    assert(process_directory(SRV_DIRECTORY_READ,alias,&entry,sizeof(entry))==1 && !strcmp(entry.name,"..") && entry.inode==2);
    assert(process_directory(SRV_DIRECTORY_READ,fd,&entry,sizeof(entry))==1 && !strcmp(entry.name,"a") && entry.inode==4);
    assert(process_directory(SRV_DIRECTORY_READ,fd,&entry,sizeof(entry))==1 && !strcmp(entry.name,"sub") && entry.inode==5);
    assert(process_directory(SRV_DIRECTORY_READ,fd,&entry,sizeof(entry))==0);
    struct srv_dirent_info batch[SRV_DIRECTORY_BATCH_MAX];
    assert(process_directory(SRV_DIRECTORY_READ_INFO,fd,batch,sizeof(batch))==0);
    assert(process_file_seek(&subject,alias,0,0)==0);
    uint64_t invalid_caps[]={0,sizeof(batch)+sizeof(batch[0]),sizeof(batch[0])-1,UINT64_MAX};
    for(unsigned i=0;i<sizeof(invalid_caps)/sizeof(*invalid_caps);i++)assert(process_directory(SRV_DIRECTORY_READ_INFO,fd,batch,invalid_caps[i])==SRV_ERR_INVAL);
    assert(process_directory(SRV_DIRECTORY_READ_INFO,fd,NULL,sizeof(batch))==SRV_ERR_INVAL);
    assert(process_directory(SRV_DIRECTORY_READ_INFO,99,batch,sizeof(batch))==SRV_ERR_BADF);
    assert(process_directory(SRV_DIRECTORY_READ_INFO,fd,batch,2*sizeof(batch[0]))==2);
    assert(!strcmp(batch[0].entry.name,".") && !strcmp(batch[1].entry.name,".."));
    path_nodes[3].size=12;path_nodes[3].metadata.mtime=456;
    struct process_file_content *live=content_acquire(&path_nodes[3],path_nodes[3].path,NULL,77);assert(live);
    assert(process_directory(SRV_DIRECTORY_READ_INFO,alias,batch,sizeof(batch))==2);
    assert(!strcmp(batch[0].entry.name,"a") && batch[0].entry.inode==4 && batch[0].size==77 && batch[0].modified==456);
    assert(!strcmp(batch[1].entry.name,"sub") && batch[1].entry.type==VFS_NODE_DIRECTORY);
    /* Actual kernel implementation: a short batch reaches shared-cookie EOF. */
    assert(process_directory(SRV_DIRECTORY_READ_INFO,fd,batch,sizeof(batch))==0);

    assert(process_directory(SRV_DIRECTORY_READ,fd,&entry,sizeof(entry))==0);
    assert(!content_release(live));path_nodes[3].size=0;path_nodes[3].metadata.mtime=0;
    assert(process_file_read(&subject,fd,(uint8_t *)out,1)==SRV_ERR_ISDIR);
    assert(process_file_pread(&subject,fd,(uint8_t *)out,1,0)==SRV_ERR_ISDIR);
    assert(process_file_seek(&subject,alias,0,0)==0);
    assert(process_directory(SRV_DIRECTORY_READ,fd,&entry,sizeof(entry))==1 && !strcmp(entry.name,"."));
    assert(!process_directory(SRV_DIRECTORY_CHDIR,fd,NULL,0));
    assert(!process_file_close(&subject,fd) && !process_file_close(&subject,alias));
    assert(!process_has_open_vfs_prefix("/test/dir"));

    /* A failed rmdir restores the open directory. A successful removal
     * preserves fstat but never traverses a replacement at the old name. */
    struct vfs_node *empty=&path_nodes[6];
    empty->type=VFS_NODE_DIRECTORY;
    empty->metadata=(struct vfs_metadata){.inode=7,.mode=VFS_MODE_IFDIR|0755,.nlink=2};
    fd=process_file_alloc(&subject,empty,NULL,0);
    assert(fd>=3);
    fail_delete=true;
    assert(process_remove_empty_directory(empty->path)==SRV_ERR_IO);
    fail_delete=false;
    assert(process_has_open_vfs_prefix(empty->path));
    assert(!process_directory(SRV_DIRECTORY_PATH,fd,out,sizeof(out)));
    assert(!process_remove_empty_directory(empty->path));
    empty->metadata.inode=8;
    assert(!process_has_open_vfs_prefix(empty->path));
    assert(process_directory(SRV_DIRECTORY_READ,fd,&entry,sizeof(entry))==0);
    assert(process_directory(SRV_DIRECTORY_READ_INFO,fd,batch,sizeof(batch))==0);
    assert(process_directory(SRV_DIRECTORY_PATH,fd,out,sizeof(out))==SRV_ERR_NOENT);
    assert(process_directory(SRV_DIRECTORY_CHDIR,fd,NULL,0)==SRV_ERR_NOENT);
    struct vfs_metadata orphan;
    uint64_t orphan_size,orphan_type;
    assert(!process_file_stat(&subject,fd,NULL,&orphan,&orphan_size,&orphan_type));
    assert(orphan.inode==7 && !orphan.nlink && orphan_type==VFS_NODE_DIRECTORY);
    assert(!process_file_close(&subject,fd));
    empty->type=VFS_NODE_FILE;
    empty->metadata=(struct vfs_metadata){.inode=7};
    path_fixture=false;current_subject=NULL;
    puts("process-cwd: PASS checked traversal, errors and unchanged state on failure");
}
static void namespace_process_regression(void) {
    namespace_fixture=true;clear_process(&subject);current_subject=&subject;
    assert(vfs_namespace_system_activate());
    char oversized[SRV_NAME_MAX+2];memset(oversized,'x',sizeof(oversized));oversized[sizeof(oversized)-1]=0;
    char path[160];
    assert(process_file_open_flags(&subject,oversized,SRV_OPEN_READ)==SRV_ERR_NAMETOOLONG);
    assert(!process_path_context(SRV_PATH_CHDIR,"/home",NULL,0));
    assert(!strcmp(subject.cwd,"/home") && !strcmp(subject.cwd_storage,"/fat/home"));
    assert(!process_resolve_storage_path("note",path,sizeof(path)) && !strcmp(path,"/fat/home/note"));
    assert(!process_path_context(SRV_PATH_RESOLVE,"../bin",path,sizeof(path)) && !strcmp(path,"/bin"));
    long dir=process_file_open_flags(&subject,"/home",SRV_OPEN_READ|SRV_OPEN_DIRECTORY);
    assert(dir>=0 && !process_directory(SRV_DIRECTORY_PATH,dir,path,sizeof(path)) && !strcmp(path,"/home"));
    struct srv_dirent entry;
    assert(process_directory(SRV_DIRECTORY_READ,dir,&entry,sizeof(entry))==1 && !strcmp(entry.name,".") && entry.inode==5);
    assert(process_directory(SRV_DIRECTORY_READ,dir,&entry,sizeof(entry))==1 && !strcmp(entry.name,"..") && entry.inode==1);
    assert(process_directory(SRV_DIRECTORY_READ,dir,&entry,sizeof(entry))==1 && !strcmp(entry.name,"note"));
    assert(process_has_open_vfs_prefix("/fat/home"));
    long a=process_file_open_flags(&subject,"/home/note",SRV_OPEN_READ);
    long b=process_file_open_flags(&subject,"/fat/home/note",SRV_OPEN_READ);
    assert(a>=0 && b>=0 && read_file_at(subject.files[a].handle)->content==read_file_at(subject.files[b].handle)->content);
    struct process_file_content *shared=read_file_at(subject.files[a].handle)->content;
    assert(!file_lock_update(123,shared,0,10,SRV_F_WRLCK));subject.pid=321;
    struct srv_flock conflict={.type=SRV_F_WRLCK,.start=0,.len=1};
    assert(!process_file_get_lock(&subject,b,&conflict) && conflict.type==SRV_F_WRLCK && conflict.pid==123);
    file_lock_release_path(123,shared);
    assert(process_rename_file("/fat/home/note","/fat/home")==SRV_ERR_ISDIR);
    assert(process_rename_file("/fat/home","/fat/home/note")==SRV_ERR_NOTDIR);
    assert(process_rename_file("/fat/home","/fat/home/cycle")==SRV_ERR_INVAL);
    assert(process_rename_file("/fat/home","/fat/other")==SRV_ERR_BUSY);
    assert(!process_file_close(&subject,a) && !process_file_close(&subject,b));
    assert(!process_file_close(&subject,dir));
    long root=process_file_open_flags(&subject,"/",SRV_OPEN_READ|SRV_OPEN_DIRECTORY);
    assert(root>=0);unsigned seen=0;
    while(process_directory(SRV_DIRECTORY_READ,root,&entry,sizeof(entry))>0) {
        if(!strcmp(entry.name,"home")) seen|=1;
        if(!strcmp(entry.name,"usr")) seen|=2;
        if(!strcmp(entry.name,"bin")) seen|=4;
        if(!strcmp(entry.name,"var")) seen|=8;
    }
    assert(seen==15 && !process_file_close(&subject,root));
    /* A stale logical alias must not erase the retained backing busy guard. */
    processes[0].allocated=true;
    copy_process_path(processes[0].cwd,sizeof(processes[0].cwd),subject.cwd);
    copy_process_path(processes[0].cwd_storage,sizeof(processes[0].cwd_storage),subject.cwd_storage);
    vfs_namespace_system_reset();
    assert(process_has_open_vfs_prefix("/fat/home"));
    processes[0].allocated=false;
    assert(!process_path_context(SRV_PATH_CHDIR,"/",NULL,0));
    namespace_fixture=false;current_subject=NULL;
    puts("process-namespace: PASS logical cwd, dirfd and shared storage identity");
}
static void rename_failure_regression(void) {
    for(unsigned post_error=0;post_error<2;post_error++) {
        rename_fixture=true;rename_fail_after_publish=post_error;rename_calls=0;
        rename_source=(struct vfs_node){.used=true,.path="/test/source",.type=VFS_NODE_FILE,.metadata={.inode=51,.nlink=1}};
        rename_target=(struct vfs_node){.used=true,.path="/test/target",.type=VFS_NODE_FILE,.metadata={.inode=52,.nlink=1}};
        struct process_file_content *source=content_acquire(&rename_source,rename_source.path,(const uint8_t *)"source",6);
        struct process_file_content *target=content_acquire(&rename_target,rename_target.path,(const uint8_t *)"target",6);
        assert(source && target);fail_alloc=true;
        assert(process_rename_file("/test/source","/test/target")==SRV_ERR_NOMEM && !rename_calls);
        assert(vfs_lookup("/test/source")==&rename_source && vfs_lookup("/test/target")==&rename_target);
        fail_alloc=false;
        assert(process_rename_file("/test/source","/test/target")== (post_error?SRV_ERR_IO:0) && rename_calls==1);
        assert(content_find("/test/target")==source && !content_find("/test/source"));
        assert(source->node==&rename_source && !source->unlinked && !memcmp(source->data,"source",6));
        assert(target->unlinked && !target->node && !target->orphan_metadata.nlink && target->orphan_metadata.inode==52);
        assert(!memcmp(target->data,"target",6) && !content_release(target) && !content_release(source));
        rename_fixture=false;
    }
    puts("process-rename: PASS OOM preserves names and post-publication EIO reconciles open identities");
}
static void descriptor_regression(void) {
    clear_process(&subject);reset_pipes();
    uint64_t a[2],b[2];uint8_t byte;
    assert(!process_file_pipe(&subject,a) && a[0]==3 && a[1]==4);
    assert(process_file_dup2(&subject,4,1)==1 && !process_file_close(&subject,4));
    assert(!process_file_pipe(&subject,b) && b[0]==4 && b[1]==5);
    assert(process_output_write(&subject,1,(const uint8_t *)"a",1)==1);
    assert(process_file_pipe_read(&subject,3,&byte,1)==1 && byte=='a');
    assert(process_file_dup2(&subject,1,0)==0);
    assert(process_file_get_flags(&subject,0)==SRV_FD_WRITE);
    assert(process_apply_stdio_fds(&subject,-1,2,1));
    assert(process_fd_is_console(&subject,1,false) && !process_fd_is_console(&subject,2,false));
    assert(process_output_write(&subject,2,(const uint8_t *)"b",1)==1);
    assert(process_file_pipe_read(&subject,3,&byte,1)==1 && byte=='b');
    assert(!process_file_set_fd_flags(&subject,2,SRV_FD_CLOEXEC));
    close_cloexec_files(&subject);
    assert(!process_file_at(&subject,2) && process_file_get_fd_flags(&subject,2)==SRV_ERR_BADF);
    assert(process_file_dup2(&subject,2,2)==SRV_ERR_BADF);
    assert(process_file_dup2(&subject,99,1)==SRV_ERR_BADF && process_fd_is_console(&subject,1,false));
    assert(!process_file_close(&subject,0));
    assert(process_file_dup(&subject,1)==0 && process_fd_is_console(&subject,0,false));
    assert(process_file_pipe_read(&subject,3,&byte,1)==0);
    assert(cleanup_process_files(&subject));
    for(unsigned i=0;i<PROCESS_MAX_PIPES;i++) assert(!pipes[i].used);
    clear_process(&subject);
}
uint16_t net_poll_events(uint64_t handle,uint16_t events) { (void)handle;(void)events;assert(0);return 0; }
static void watch_regression(void) {
    clear_process(&subject);uint64_t fds[2],g;
    assert(!process_file_pty_pair(&subject,fds));
    assert(process_file_watch_capture(&subject,fds[0],SRV_POLLIN,&g)<0); /* Must be nonblocking. */
    assert(!process_file_set_flags(&subject,fds[0],SRV_FD_NONBLOCK));
    assert(!process_file_watch_capture(&subject,fds[0],SRV_POLLOUT,&g));
    assert(process_file_watch_poll(&subject,fds[0],SRV_POLLOUT,g,false)==SRV_POLLOUT);
    assert(!process_file_watch_poll(&subject,fds[0],SRV_POLLOUT,g,true));
    assert(process_file_watch_capture(&subject,fds[0],SRV_POLLNVAL,&g)<0);
    assert(process_file_dup2(&subject,fds[0],8)==8);
    assert(!process_file_watch_capture(&subject,8,SRV_POLLIN,&g));
    assert(process_file_dup2(&subject,fds[0],8)==8); /* Even same endpoint has a new binding. */
    assert(process_file_watch_poll(&subject,8,SRV_POLLIN,g,true)==SRV_POLLNVAL);
    assert(!process_file_watch_capture(&subject,8,SRV_POLLIN,&g));
    assert(!process_file_close(&subject,8) && process_file_dup2(&subject,fds[0],8)==8);
    assert(process_file_watch_poll(&subject,8,SRV_POLLIN,g,false)==SRV_POLLNVAL);
    subject.file_generations[8]=UINT64_MAX-1;
    assert(!process_file_watch_capture(&subject,8,SRV_POLLIN,&g));
    assert(!process_file_close(&subject,8) && process_file_dup2(&subject,fds[0],8)==8);
    assert(subject.file_generations[8]==UINT64_MAX && process_file_watch_capture(&subject,8,SRV_POLLIN,&g)<0);
    assert(!process_file_close(&subject,8));
    assert(!process_file_close(&subject,fds[0]) && !process_file_close(&subject,fds[1]));
    assert(!process_file_pipe(&subject,fds));
    assert(!process_file_set_flags(&subject,fds[0],SRV_FD_NONBLOCK));
    assert(!process_file_watch_capture(&subject,fds[0],SRV_POLLIN,&g));
    assert(!process_file_watch_poll(&subject,fds[0],SRV_POLLIN,g,false));
    assert(process_file_watch_capture(&subject,fds[0],SRV_POLLOUT,&g)<0);
    assert(!process_file_close(&subject,fds[1]));
    assert(process_file_watch_poll(&subject,fds[0],SRV_POLLIN,g,false)&SRV_POLLHUP);
    assert(!process_file_close(&subject,fds[0]));
    subject.files[3]=(struct process_file){.used=true,.type=PROCESS_FILE_NET_CONNECTION};
    assert(process_file_watch_capture(&subject,3,SRV_POLLIN,&g)<0);
    subject.files[3]=(struct process_file){0};
    puts("process-watch: PASS pipe/PTY readiness, ownership deferral, close/dup2 ABA and generation exhaustion");
}
static int64_t process_file_recv_message(struct process *process, uint64_t fd,
    uint8_t *buffer, uint64_t length, struct srv_pipe_message *message) {
    return process_file_recv_message_checked(process, fd, buffer, length, message, NULL, NULL);
}

struct test_rights_output { int32_t *fds; uint64_t *flags; bool reject; };
static bool test_rights_copyout(void *context, const int32_t *fds, uint64_t count, uint64_t flags) {
    struct test_rights_output *out = context;
    if (out->reject) return false;
    if (count) memcpy(out->fds, fds, count * sizeof(*fds));
    if (out->flags) *out->flags = flags;
    return true;
}

static int64_t process_file_recv_rights(struct process *process, uint64_t fd,
    int32_t *fds, uint64_t capacity, uint64_t *flags) {
    struct test_rights_output out = {fds, flags, false};
    return process_file_recv_rights_checked(process, fd, capacity, test_rights_copyout, &out);
}

static bool reject_message_copyout(void *context, const void *data, uint64_t length,
    const struct srv_pipe_message *message) {
    (void)context; (void)data; (void)length; (void)message;
    return false;
}

static void message_rights_regression(void) {
    clear_process(&subject);
    reset_pipes();
    uint64_t pair[2];
    assert(process_file_pipe_pair(&subject, pair) == 0);
    uint64_t send_fd = pair[0], recv_fd = pair[1];
    struct process_pipe *pipe = pipe_at(subject.files[send_fd].aux_handle);
    assert(pipe);
    struct srv_pipe_message plain = {0};
    struct srv_pipe_message send_rights = {.fds = {1}, .count = 1};
    struct srv_pipe_message recv = {.count = SRV_RIGHTS_MAX};
    uint8_t out[32] = {0};
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"abc", 3, &plain) == 3);
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"def", 3, &send_rights) == 3);
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"ghi", 3, &send_rights) == 3);
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 3);
    assert(!memcmp(out, "abc", 3) && recv.count == 0);
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX, .flags = SRV_PIPE_MSG_PEEK | SRV_PIPE_MSG_CLOEXEC};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 3);
    assert(!memcmp(out, "def", 3) && recv.count == 1 && process_file_get_fd_flags(&subject, recv.fds[0]) == SRV_FD_CLOEXEC);
    assert(process_file_close(&subject, recv.fds[0]) == 0);
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    fail_alloc = true;
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == SRV_ERR_NOMEM);
    assert(pipe->size == 6 && pipe->rights[0].used);
    fail_alloc = false;
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message_checked(&subject, recv_fd, out, sizeof(out), &recv, reject_message_copyout, NULL) == SRV_ERR_FAULT);
    assert(pipe->size == 6 && pipe->rights[0].used && !pipe->rights[0].offset);
    recv = (struct srv_pipe_message){.count = 0};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 3);
    assert(!memcmp(out, "def", 3) && recv.count == 0 && (recv.flags & SRV_PIPE_MSG_CTRUNC));
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 3);
    assert(!memcmp(out, "ghi", 3) && recv.count == 1);
    assert(process_file_close(&subject, recv.fds[0]) == 0);
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX, .flags = SRV_PIPE_MSG_DONTWAIT};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == SRV_ERR_AGAIN);
    /* Old senders can queue multiple records before producing one byte. */
    int32_t old_fd = 1;
    assert(process_file_send_rights(&subject, send_fd, &old_fd, 1) == 0);
    assert(process_file_send_rights(&subject, send_fd, &old_fd, 1) == 0);
    assert(process_file_pipe_write(&subject, send_fd, (const uint8_t *)"L", 1) == 1);
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX, .flags = SRV_PIPE_MSG_PEEK};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 1);
    assert(out[0] == 'L' && recv.count == 2 && pipe->rights[0].used && pipe->rights[1].used);
    assert(process_file_close(&subject, recv.fds[0]) == 0);
    assert(process_file_close(&subject, recv.fds[1]) == 0);
    recv = (struct srv_pipe_message){.count = 1};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 1);
    assert(out[0] == 'L' && recv.count == 1 && (recv.flags & SRV_PIPE_MSG_CTRUNC));
    assert(process_file_close(&subject, recv.fds[0]) == 0 && !pipe->rights[0].used);

    /* Predicate observes the waiting thread, even from another context. */
    struct process_user_thread *waiting_thread = &subject.user_threads[0];
    waiting_thread->used = true; waiting_thread->owner = &subject;
    struct pipe_message_wait wait = {
        .process = &subject,
        .fd = recv_fd,
        .generation = subject.file_generations[recv_fd],
        .handle = subject.files[recv_fd].handle,
        .thread = waiting_thread,
    };
    waiting_thread->pending_signals = 1ull << SRV_SIGNAL_WINCH;
    waiting_thread->signal_mask = 0;
    assert(pipe_message_ready(&wait));
    waiting_thread->signal_mask = 1ull << SRV_SIGNAL_WINCH;
    assert(!pipe_message_ready(&wait));
    waiting_thread->used = false; waiting_thread->pending_signals = 0;

    /* Discarding the last queued reference retires its pipe after commit. */
    uint64_t carried[2];
    assert(process_file_pipe(&subject, carried) == 0);
    struct process_pipe *carried_pipe = pipe_at(subject.files[carried[1]].handle);
    struct srv_pipe_message carry = {.count = 1};
    carry.fds[0] = (int32_t)carried[1];
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"r", 1, &carry) == 1);
    assert(process_file_close(&subject, carried[0]) == 0);
    assert(process_file_close(&subject, carried[1]) == 0 && carried_pipe->used);
    recv = (struct srv_pipe_message){.count = 0};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 1);
    assert((recv.flags & SRV_PIPE_MSG_CTRUNC) && !carried_pipe->used && !pipe->rights[0].used);

    assert(process_file_pipe(&subject, carried) == 0);
    carried_pipe = pipe_at(subject.files[carried[1]].handle);
    carry.fds[0] = (int32_t)carried[1];
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"s", 1, &carry) == 1);
    assert(process_file_close(&subject, carried[0]) == 0);
    assert(process_file_close(&subject, carried[1]) == 0 && carried_pipe->used);
    struct test_rights_output discard = {NULL, NULL, false};
    assert(process_file_recv_rights_checked(&subject, recv_fd, 0, test_rights_copyout, &discard) == 0);
    assert(!carried_pipe->used && !pipe->rights[0].used && pipe->size == 1);
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 1 && out[0] == 's');

    /* A bounded partial write commits rights with the first available byte. */
    pipe->size = PROCESS_PIPE_CAPACITY - 1;
    send_rights.flags = SRV_PIPE_MSG_DONTWAIT;
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"xy", 2, &send_rights) == 1);
    assert(pipe->rights[0].used && pipe->rights[0].offset == PROCESS_PIPE_CAPACITY - 1);
    uint8_t drain[SRV_PIPE_BUF];
    while (pipe->size) {
        uint64_t chunk = pipe->size < sizeof(drain) ? pipe->size : sizeof(drain);
        assert(process_file_pipe_read(&subject, recv_fd, drain, chunk) == (int64_t)chunk);
    }
    assert(!pipe->rights[0].used);
    send_rights.flags = 0;

    /* Exhaustion must not consume bytes or install a subset of rights. */
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"z", 1, &send_rights) == 1);
    int fillers[PROCESS_MAX_OPEN_FILES]; unsigned filler_count = 0;
    int64_t filler;
    while ((filler = process_file_dup_min(&subject, 1, 0, false)) >= 0) fillers[filler_count++] = (int)filler;
    assert(filler == SRV_ERR_MFILE);
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == SRV_ERR_MFILE);
    assert(pipe->size == 1 && pipe->rights[0].used);
    assert(process_file_close(&subject, fillers[--filler_count]) == 0);
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 1 && recv.count == 1);
    assert(process_file_close(&subject, recv.fds[0]) == 0);
    while (filler_count) assert(process_file_close(&subject, fillers[--filler_count]) == 0);

    send_rights.flags = SRV_PIPE_MSG_DONTWAIT;
    for (unsigned i = 0; i < PROCESS_PIPE_RIGHTS_QUEUE; i++)
        assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"q", 1, &send_rights) == 1);
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"x", 1, &send_rights) == SRV_ERR_AGAIN);
    assert(pipe->size == PROCESS_PIPE_RIGHTS_QUEUE);
    int32_t legacy_fd; uint64_t legacy_flags;
    struct test_rights_output rejected = {&legacy_fd, &legacy_flags, true};
    fail_alloc = true;
    assert(process_file_recv_rights_checked(&subject, recv_fd, 1, test_rights_copyout, &rejected) == SRV_ERR_NOMEM);
    fail_alloc = false;
    assert(process_file_recv_rights_checked(&subject, recv_fd, 1, test_rights_copyout, &rejected) == SRV_ERR_FAULT);
    assert(pipe->rights[0].used && pipe->size == PROCESS_PIPE_RIGHTS_QUEUE);
    assert(process_file_recv_rights(&subject, recv_fd, &legacy_fd, 1, &legacy_flags) == 1);
    assert(process_file_close(&subject, (uint64_t)legacy_fd) == 0);
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"q", 1, &send_rights) == 1);
    /* The raw receiver consumed rights only; its associated byte is a prefix. */
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 1 && recv.count == 0);
    for (unsigned i = 0; i < PROCESS_PIPE_RIGHTS_QUEUE; i++) {
        recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
        assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 1 && recv.count == 1);
        assert(process_file_close(&subject, recv.fds[0]) == 0);
    }

    pipe->size = PROCESS_PIPE_CAPACITY;
    send_rights.flags = SRV_PIPE_MSG_DONTWAIT;
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"x", 1, &send_rights) == SRV_ERR_AGAIN);
    assert(!pipe->rights[0].used);
    pipe->size = 0;
    int64_t alias = process_file_dup_min(&subject, send_fd, 0, false);
    assert(alias >= 0);
    pipe->size = PROCESS_PIPE_CAPACITY;
    send_rights.flags = 0;
    message_replacement_fd = (int)alias; pipe_wait_mode = 5;
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"x", 1, &send_rights) == SRV_ERR_BADF);
    assert(!pipe_wait_mode && !pipe->rights[0].used && pipe->size == PROCESS_PIPE_CAPACITY);
    pipe_wait_mode = 6;
    assert(process_file_send_message(&subject, send_fd, (const uint8_t *)"x", 1, &send_rights) == SRV_ERR_BADF);
    assert(!pipe_wait_mode && !pipe->rights[0].used && pipe->size == 0);
    pipe->size = 0;
    assert(process_file_close(&subject, (uint64_t)alias) == 0);
    alias = process_file_dup_min(&subject, recv_fd, 0, false);
    assert(alias >= 0);
    message_replacement_fd = (int)alias; pipe_wait_mode = 5;
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == SRV_ERR_BADF);
    assert(!pipe_wait_mode && pipe->size == 0);
    assert(process_file_close(&subject, (uint64_t)alias) == 0);
    assert(process_file_close(&subject, send_fd) == 0);
    recv = (struct srv_pipe_message){.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message(&subject, recv_fd, out, sizeof(out), &recv) == 0 && recv.count == 0);
    subject.active = true;
    subject.signal_catch_mask = 1ull << SRV_SIGNAL_PIPE;
    struct srv_pipe_message nosignal = {.flags = SRV_PIPE_MSG_NOSIGNAL};
    assert(process_file_send_message(&subject, recv_fd, (const uint8_t *)"x", 1, &nosignal) == SRV_ERR_PIPE);
    assert(!(subject.pending_signals & (1ull << SRV_SIGNAL_PIPE)));
    nosignal.flags = 0;
    assert(process_file_send_message(&subject, recv_fd, (const uint8_t *)"x", 1, &nosignal) == SRV_ERR_PIPE);
    assert(subject.pending_signals & (1ull << SRV_SIGNAL_PIPE));
    assert(process_file_close(&subject, recv_fd) == 0);
}

static void legacy_retirement_writeback_regression(void) {
    setup(1);
    uint64_t pair[2];
    assert(process_file_pipe_pair(&subject, pair) == 0);
    legacy_retirement_watch = pipe_at(subject.files[pair[0]].aux_handle);
    struct srv_pipe_message sent = {.fds = {3}, .count = 1};
    assert(process_file_send_message(&subject, pair[0], (const uint8_t *)"w", 1, &sent) == 1);
    write_files[0].content->dirty = true;
    assert(process_file_close(&subject, 3) == 0 && process_file_close(&subject, 1) == 0);
    assert(saves == 0 && legacy_retirement_watch->rights[0].used);
    struct test_rights_output discard = {NULL, NULL, false};
    assert(process_file_recv_rights_checked(&subject, pair[1], 0, test_rights_copyout, &discard) == 0);
    assert(saves == 1 && !legacy_retirement_watch->rights[0].used);
    legacy_retirement_watch = NULL;
    assert(process_file_close(&subject, pair[0]) == 0 && process_file_close(&subject, pair[1]) == 0);
}

/* Each case uses public process APIs to create the graph; descriptor counts
 * and pipe/listener liveness are checked immediately at the close boundary. */
static void cycle_fixture_reset(void) {
    clear_process(&subject);
    reset_pipes();
    memset(unix_listeners, 0, sizeof(unix_listeners));
}

static void cycle_writer_only(void) {
    cycle_fixture_reset();
    uint64_t pair[2];
    assert(process_file_pipe(&subject, pair) == 0);
    struct process_pipe *pipe = pipe_at(subject.files[pair[0]].handle);
    int32_t reader = (int32_t)pair[0];
    assert(process_file_send_rights(&subject, pair[1], &reader, 1) == 0);
    assert(process_file_close(&subject, pair[0]) == 0);
    /* The surviving writer cannot receive the queued reader reference. */
    assert(pipe->used && pipe->read_refs == 0 && !pipe->rights[0].used);
    assert(process_file_poll(&subject, pair[1], SRV_POLLOUT) & SRV_POLLERR);
    assert(process_file_close(&subject, pair[1]) == 0 && !pipe->used);
}

static void cycle_direct(void) {
    cycle_fixture_reset();
    uint64_t pair[2];
    assert(process_file_pipe_pair(&subject, pair) == 0);
    struct process_pipe *ab = pipe_at(subject.files[pair[0]].aux_handle);
    struct process_pipe *ba = pipe_at(subject.files[pair[0]].handle);
    struct srv_pipe_message msg = {.fds = {(int32_t)pair[1]}, .count = 1};
    assert(process_file_send_message(&subject, pair[0], (const uint8_t *)"x", 1, &msg) == 1);
    assert(process_file_close(&subject, pair[1]) == 0);
    assert(ab->used && ab->read_refs == 0 && !ab->rights[0].used);
    assert(ba->write_refs == 0);
    uint8_t byte = 0;
    assert(process_file_pipe_read(&subject, pair[0], &byte, 1) == 0);
    assert(process_file_close(&subject, pair[0]) == 0);
    assert(!ab->used && !ba->used);
}

static void cycle_indirect(void) {
    cycle_fixture_reset();
    uint64_t a[2], b[2];
    assert(process_file_pipe_pair(&subject, a) == 0);
    assert(process_file_pipe_pair(&subject, b) == 0);
    struct process_pipe *ab = pipe_at(subject.files[a[0]].aux_handle);
    struct process_pipe *ba = pipe_at(subject.files[b[0]].aux_handle);
    struct process_pipe *ar = pipe_at(subject.files[a[0]].handle);
    struct process_pipe *br = pipe_at(subject.files[b[0]].handle);
    struct srv_pipe_message into_a = {.fds = {(int32_t)b[1]}, .count = 1};
    struct srv_pipe_message into_b = {.fds = {(int32_t)a[1]}, .count = 1};
    assert(process_file_send_message(&subject, a[0], (const uint8_t *)"a", 1, &into_a) == 1);
    assert(process_file_send_message(&subject, b[0], (const uint8_t *)"b", 1, &into_b) == 1);
    assert(process_file_close(&subject, a[1]) == 0);
    assert(process_file_close(&subject, b[1]) == 0);
    assert(ab->read_refs == 0 && ba->read_refs == 0);
    assert(!ab->rights[0].used && !ba->rights[0].used);
    assert(process_file_close(&subject, a[0]) == 0);
    assert(process_file_close(&subject, b[0]) == 0);
    assert(!ab->used && !ba->used && !ar->used && !br->used);
}

static void cycle_mixed(void) {
    cycle_fixture_reset();
    uint64_t plain[2], socket[2];
    assert(process_file_pipe(&subject, plain) == 0);
    assert(process_file_pipe_pair(&subject, socket) == 0);
    struct process_pipe *p = pipe_at(subject.files[plain[0]].handle);
    struct process_pipe *q = pipe_at(subject.files[socket[0]].aux_handle);
    struct process_pipe *reverse = pipe_at(subject.files[socket[0]].handle);
    int32_t endpoint = (int32_t)socket[1];
    assert(process_file_send_rights(&subject, plain[1], &endpoint, 1) == 0);
    struct srv_pipe_message message = {.fds = {(int32_t)plain[0]}, .count = 1};
    assert(process_file_send_message(&subject, socket[0], (const uint8_t *)"m", 1, &message) == 1);
    assert(process_file_close(&subject, plain[0]) == 0);
    assert(process_file_close(&subject, socket[1]) == 0);
    assert(p->read_refs == 0 && q->read_refs == 0);
    assert(!p->rights[0].used && !q->rights[0].used);
    assert(process_file_close(&subject, plain[1]) == 0);
    assert(process_file_close(&subject, socket[0]) == 0);
    assert(!p->used && !q->used && !reverse->used);
}

static void cycle_live_alias(void) {
    cycle_fixture_reset();
    uint64_t pair[2];
    assert(process_file_pipe_pair(&subject, pair) == 0);
    struct process_pipe *pipe = pipe_at(subject.files[pair[0]].aux_handle);
    int64_t alias = process_file_dup(&subject, pair[1]);
    assert(alias >= 0);
    struct srv_pipe_message sent = {.fds = {(int32_t)pair[1]}, .count = 1};
    assert(process_file_send_message(&subject, pair[0], (const uint8_t *)"v", 1, &sent) == 1);
    assert(process_file_close(&subject, pair[1]) == 0);
    assert(pipe->rights[0].used && pipe->size == 1);
    uint8_t data = 0;
    struct srv_pipe_message received = {.count = SRV_RIGHTS_MAX};
    assert(process_file_recv_message(&subject, (uint64_t)alias, &data, 1, &received) == 1);
    assert(data == 'v' && received.count == 1 && !pipe->rights[0].used);
    assert(process_file_close(&subject, received.fds[0]) == 0);
    assert(process_file_close(&subject, (uint64_t)alias) == 0);
    assert(process_file_close(&subject, pair[0]) == 0 && !pipe->used);
}

static void cycle_listener(bool keep_alias) {
    cycle_fixture_reset();
    int64_t listener = process_unix_bind(&subject, "/cycle-listener");
    assert(listener >= 0 && process_unix_listen(&subject, (uint64_t)listener, 1) == 0);
    struct process_unix_listener *slot = unix_listener_at(subject.files[listener].handle);
    int64_t alias = keep_alias ? process_file_dup(&subject, (uint64_t)listener) : -1;
    if (keep_alias) assert(alias >= 0);
    int64_t client = process_unix_connect(&subject, "/cycle-listener");
    assert(client >= 0);
    struct process_pipe *pipe = pipe_at(subject.files[client].aux_handle);
    struct srv_pipe_message sent = {.fds = {(int32_t)listener}, .count = 1};
    assert(process_file_send_message(&subject, (uint64_t)client, (const uint8_t *)"l", 1, &sent) == 1);
    assert(process_file_close(&subject, (uint64_t)listener) == 0);
    if (keep_alias) {
        assert(slot->used && pipe->rights[0].used);
        int64_t server = process_unix_accept(&subject, (uint64_t)alias);
        assert(server >= 0);
        uint8_t byte = 0;
        struct srv_pipe_message recv = {.count = SRV_RIGHTS_MAX};
        assert(process_file_recv_message(&subject, (uint64_t)server, &byte, 1, &recv) == 1);
        assert(byte == 'l' && recv.count == 1);
        assert(process_file_close(&subject, recv.fds[0]) == 0);
        assert(process_file_close(&subject, (uint64_t)server) == 0);
        assert(process_file_close(&subject, (uint64_t)alias) == 0);
    } else {
        assert(!slot->used && pipe->read_refs == 0 && !pipe->rights[0].used);
    }
    assert(process_file_close(&subject, (uint64_t)client) == 0 && !pipe->used);
}

/* A reachable queued reader roots the inner cycle until control truncation
 * discards that last outside reference during receive. */
static void cycle_receive_discard(void) {
    cycle_fixture_reset();
    uint64_t inner[2], outer[2];
    assert(process_file_pipe_pair(&subject, inner) == 0);
    assert(process_file_pipe_pair(&subject, outer) == 0);
    struct process_pipe *inner_pipe = pipe_at(subject.files[inner[0]].aux_handle);
    struct srv_pipe_message self = {.fds = {(int32_t)inner[1]}, .count = 1};
    assert(process_file_send_message(&subject, inner[0], (const uint8_t *)"i", 1, &self) == 1);
    assert(process_file_send_message(&subject, outer[0], (const uint8_t *)"o", 1, &self) == 1);
    assert(process_file_close(&subject, inner[1]) == 0);
    assert(inner_pipe->rights[0].used && inner_pipe->read_refs != 0);
    uint8_t byte = 0;
    struct srv_pipe_message recv = {.count = 0};
    assert(process_file_recv_message(&subject, outer[1], &byte, 1, &recv) == 1);
    assert(byte == 'o' && (recv.flags & SRV_PIPE_MSG_CTRUNC));
    assert(inner_pipe->read_refs == 0 && !inner_pipe->rights[0].used);
    assert(process_file_close(&subject, inner[0]) == 0 && !inner_pipe->used);
    assert(process_file_close(&subject, outer[0]) == 0);
    assert(process_file_close(&subject, outer[1]) == 0);
}

static void cycle_final_file(void) {
    setup(1);
    reset_pipes();
    assert(process_file_write(&subject, 3, (const uint8_t *)"z", 1) == 1);
    uint64_t pair[2];
    assert(process_file_pipe_pair(&subject, pair) == 0);
    struct process_pipe *pipe = pipe_at(subject.files[pair[0]].aux_handle);
    struct srv_pipe_message msg = {.fds = {(int32_t)pair[1], 3}, .count = 2};
    assert(process_file_send_message(&subject, pair[0], (const uint8_t *)"x", 1, &msg) == 1);
    assert(process_file_close(&subject, 1) == 0);
    assert(process_file_close(&subject, 3) == 0 && saves == 0);
    assert(process_file_close(&subject, pair[1]) == 0);
    assert(saves == 1 && !pipe->rights[0].used);
    assert(process_file_close(&subject, pair[0]) == 0 && !pipe->used);
}

/* Final writeback reenters descriptor close while a discarded rights record
 * owns both a live reader and a dirty file. Another cycle becomes unreachable
 * inside that callback; its collection must not be dropped or double-run. */
static void cycle_reentrant_writeback(bool retire) {
    setup(1);
    reset_pipes();
    assert(process_file_write(&subject, 3, (const uint8_t *)"z", 1) == 1);
    uint64_t carrier[2], live[2], nested[2];
    assert(process_file_pipe_pair(&subject, carrier) == 0);
    assert(process_file_pipe_pair(&subject, live) == 0);
    assert(process_file_pipe_pair(&subject, nested) == 0);
    struct process_pipe *carrier_pipe = pipe_at(subject.files[carrier[0]].aux_handle);
    struct process_pipe *nested_in = pipe_at(subject.files[nested[0]].aux_handle);
    struct process_pipe *nested_back = pipe_at(subject.files[nested[0]].handle);
    struct srv_pipe_message self = {.fds = {(int32_t)nested[1]}, .count = 1};
    assert(process_file_send_message(&subject, nested[0], (const uint8_t *)"n", 1, &self) == 1);
    int32_t rights[] = {(int32_t)live[1], 3};
    if (retire) {
        assert(process_file_send_rights(&subject, carrier[0], rights, 2) == 0);
        assert(process_file_pipe_write(&subject, carrier[0], (const uint8_t *)"c", 1) == 1);
    } else {
        struct srv_pipe_message message = {.fds = {rights[0], rights[1]}, .count = 2};
        assert(process_file_send_message(&subject, carrier[0], (const uint8_t *)"c", 1, &message) == 1);
    }
    assert(process_file_close(&subject, 1) == 0);
    assert(process_file_close(&subject, 3) == 0 && saves == 0);
    legacy_retirement_watch = carrier_pipe;
    reentrant_close_process = &subject;
    reentrant_close_fd = (int)nested[1];
    reentrant_closes = 0;
    if (retire) {
        assert(process_file_close(&subject, carrier[1]) == 0);
    } else {
        uint8_t byte = 0;
        assert(process_file_pipe_read(&subject, carrier[1], &byte, 1) == 1 && byte == 'c');
    }
    legacy_retirement_watch = NULL;
    reentrant_close_process = NULL;
    assert(reentrant_close_fd == -1 && reentrant_closes == 1 && saves == 1);
    assert(!carrier_pipe->rights[0].used);
    assert(nested_in->read_refs == 0 && !nested_in->rights[0].used && nested_back->write_refs == 0);
    uint8_t byte = 0;
    assert(process_file_pipe_read(&subject, nested[0], &byte, 1) == 0);
    assert(process_file_pipe_write(&subject, live[0], (const uint8_t *)"v", 1) == 1);
    assert(process_file_pipe_read(&subject, live[1], &byte, 1) == 1 && byte == 'v');
    assert(process_file_close(&subject, nested[0]) == 0);
    assert(!nested_in->used && !nested_back->used);
    assert(process_file_close(&subject, live[0]) == 0);
    assert(process_file_close(&subject, live[1]) == 0);
    assert(process_file_close(&subject, carrier[0]) == 0);
    if (!retire) assert(process_file_close(&subject, carrier[1]) == 0);
    assert(!carrier_pipe->used && saves == 1);
}

/* A real inherited reader remains a root after the parent exits. Once the
 * child exits without receiving the message, the witness sees immediate EOF. */
static void cycle_inherited_reader(void) {
    static struct process child, observer;
    cycle_fixture_reset();
    clear_process(&child);
    clear_process(&observer);
    uint64_t pair[2], witness[2];
    assert(process_file_pipe_pair(&subject, pair) == 0);
    assert(process_file_pipe(&subject, witness) == 0);
    struct process_pipe *incoming = pipe_at(subject.files[pair[0]].aux_handle);
    struct process_pipe *reverse = pipe_at(subject.files[pair[0]].handle);
    struct process_pipe *witness_pipe = pipe_at(subject.files[witness[0]].handle);
    struct srv_pipe_message sent = {
        .fds = {(int32_t)pair[1], (int32_t)witness[1]}, .count = 2
    };
    assert(process_file_send_message(&subject, pair[0], (const uint8_t *)"i", 1, &sent) == 1);
    assert(process_inherit_files(&child, &subject) == 0);
    assert(process_file_dup_into(&observer, &subject.files[witness[0]], 3) == 3);
    assert(process_file_close(&child, pair[0]) == 0);
    assert(process_file_close(&child, witness[1]) == 0);
    assert(finish_process_files(&subject, 0) == 0);
    assert(incoming->used && incoming->rights[0].used && witness_pipe->write_refs == 1);
    assert(finish_process_files(&child, 0) == 0);
    assert(!incoming->used && !reverse->used && witness_pipe->write_refs == 0);
    uint8_t byte = 0;
    assert(process_file_pipe_read(&observer, 3, &byte, 1) == 0);
    assert(process_file_close(&observer, 3) == 0 && !witness_pipe->used);
}

/* Fault-injected wakeups exercise descriptor retirement while an ordinary
 * blocking pipe operation is parked, including a partially completed write. */
static void pipe_wait_reuse_regression(void) {
    uint64_t pair[2], replacement[2];
    uint8_t byte = 0;
    struct process *old_current = current_subject;
    current_subject = &subject;

    cycle_fixture_reset();
    assert(process_file_pipe(&subject, pair) == 0);
    wait_target_fd = pair[0];
    pipe_wait_mode = 7;
    assert(process_file_pipe_read(&subject, pair[0], &byte, 1) == SRV_ERR_BADF);
    assert(!pipe_wait_mode && process_file_at(&subject, pair[1]) != NULL);
    assert(process_file_close(&subject, pair[1]) == 0);

    cycle_fixture_reset();
    assert(process_file_pipe(&subject, pair) == 0);
    uint64_t original_handle = subject.files[pair[0]].handle;
    wait_target_fd = pair[0];
    wait_peer_fd = pair[1];
    pipe_wait_mode = 8;
    assert(process_file_pipe_read(&subject, pair[0], &byte, 1) == SRV_ERR_BADF);
    assert(subject.files[wait_reused_pair[0]].handle == original_handle);
    assert(process_file_pipe_read(&subject, wait_reused_pair[0], &byte, 1) == 1 && byte == 'B');
    assert(process_file_close(&subject, wait_reused_pair[0]) == 0);
    assert(process_file_close(&subject, wait_reused_pair[1]) == 0);

    cycle_fixture_reset();
    assert(process_file_pipe(&subject, pair) == 0);
    int64_t alias = process_file_dup(&subject, pair[0]);
    assert(alias >= 0 && process_file_pipe(&subject, replacement) == 0);
    assert(process_file_pipe_write(&subject, replacement[1], (const uint8_t *)"B", 1) == 1);
    wait_target_fd = pair[0];
    wait_replacement_fd = replacement[0];
    pipe_wait_mode = 9;
    assert(process_file_pipe_read(&subject, pair[0], &byte, 1) == SRV_ERR_BADF);
    assert(process_file_pipe_read(&subject, pair[0], &byte, 1) == 1 && byte == 'B');
    assert(process_file_close(&subject, pair[0]) == 0);
    assert(process_file_close(&subject, pair[1]) == 0);
    assert(process_file_close(&subject, (uint64_t)alias) == 0);
    assert(process_file_close(&subject, replacement[0]) == 0);
    assert(process_file_close(&subject, replacement[1]) == 0);

    cycle_fixture_reset();
    assert(process_file_pipe(&subject, pair) == 0);
    pipe_at(subject.files[pair[0]].handle)->size = PROCESS_PIPE_CAPACITY;
    wait_target_fd = pair[1];
    pipe_wait_mode = 7;
    assert(process_file_pipe_write(&subject, pair[1], (const uint8_t *)"x", 1) == SRV_ERR_BADF);
    assert(process_file_close(&subject, pair[0]) == 0);

    for (unsigned partial = 0; partial < 2; partial++) {
        cycle_fixture_reset();
        assert(process_file_pipe(&subject, pair) == 0);
        struct process_pipe *original = pipe_at(subject.files[pair[0]].handle);
        static uint8_t data[PROCESS_PIPE_CAPACITY + 1];
        memset(data, 'w', sizeof(data));
        if (!partial) original->size = PROCESS_PIPE_CAPACITY;
        wait_target_fd = pair[1];
        wait_peer_fd = pair[0];
        pipe_wait_mode = 10;
        int64_t result = process_file_pipe_write(&subject, pair[1], data,
            partial ? sizeof(data) : 1);
        assert(result == (partial ? PROCESS_PIPE_CAPACITY : SRV_ERR_BADF));
        assert(pipe_at(subject.files[wait_reused_pair[0]].handle)->size == 0);
        assert(process_file_close(&subject, wait_reused_pair[0]) == 0);
        assert(process_file_close(&subject, wait_reused_pair[1]) == 0);
    }

    for (unsigned partial = 0; partial < 2; partial++) {
        cycle_fixture_reset();
        assert(process_file_pipe(&subject, pair) == 0);
        alias = process_file_dup(&subject, pair[1]);
        assert(alias >= 0 && process_file_pipe(&subject, replacement) == 0);
        struct process_pipe *original = pipe_at(subject.files[pair[0]].handle);
        struct process_pipe *new_pipe = pipe_at(subject.files[replacement[0]].handle);
        static uint8_t data[PROCESS_PIPE_CAPACITY + 1];
        memset(data, 'w', sizeof(data));
        if (!partial) original->size = PROCESS_PIPE_CAPACITY;
        wait_target_fd = pair[1];
        wait_replacement_fd = replacement[1];
        pipe_wait_mode = 9;
        int64_t result = process_file_pipe_write(&subject, pair[1], data,
            partial ? sizeof(data) : 1);
        assert(result == (partial ? PROCESS_PIPE_CAPACITY : SRV_ERR_BADF));
        assert(new_pipe->size == 0);
        if (partial) {
            assert(original->size == PROCESS_PIPE_CAPACITY && original->buffer[0] == 'w');
        }
        assert(process_file_close(&subject, pair[0]) == 0);
        assert(process_file_close(&subject, pair[1]) == 0);
        assert(process_file_close(&subject, (uint64_t)alias) == 0);
        assert(process_file_close(&subject, replacement[0]) == 0);
        assert(process_file_close(&subject, replacement[1]) == 0);
    }
    current_subject = old_current;
    puts("pipe wait: PASS close, slot reuse, replacement and partial write");
}

/* Independently compute graph reachability. Each vertex's queued writer
 * controls EOF on its witness pipe, providing an external reclamation check. */
static void cycle_graph_oracle(void) {
    unsigned cases = 0;
    for (unsigned graph = 0; graph < 512; graph++) {
        for (unsigned roots = 0; roots < 8; roots++) {
            clear_process(&subject);
            uint64_t pair[3][2], witness[3][2];
            for (unsigned i = 0; i < 3; i++) {
                assert(process_file_pipe_pair(&subject, pair[i]) == 0);
                assert(process_file_pipe(&subject, witness[i]) == 0);
            }
            for (unsigned i = 0; i < 3; i++) {
                struct srv_pipe_message record = {.count = 1, .fds = {(int32_t)witness[i][1]}};
                for (unsigned j = 0; j < 3; j++) {
                    if (graph & (1u << (3 * i + j))) record.fds[record.count++] = (int32_t)pair[j][1];
                }
                assert(process_file_send_message(&subject, pair[i][0], (const uint8_t *)"x", 1, &record) == 1);
            }
            unsigned reachable = roots;
            for (unsigned step = 0; step < 3; step++)
                for (unsigned i = 0; i < 3; i++)
                    if (reachable & (1u << i)) reachable |= (graph >> (3 * i)) & 7u;
            for (unsigned i = 0; i < 3; i++) {
                assert(process_file_close(&subject, pair[i][0]) == 0);
                assert(process_file_close(&subject, witness[i][1]) == 0);
                if (!(roots & (1u << i))) assert(process_file_close(&subject, pair[i][1]) == 0);
            }
            for (unsigned i = 0; i < 3; i++) {
                struct process_pipe *pipe = pipe_at(subject.files[witness[i][0]].handle);
                bool expected = (reachable & (1u << i)) != 0;
                if (!pipe || (pipe->write_refs != 0) != expected) {
                    fprintf(stderr, "pipe graph mismatch graph=%u roots=%u vertex=%u expected=%u writers=%llu\n",
                        graph, roots, i, (unsigned)expected,
                        pipe ? (unsigned long long)pipe->write_refs : 0);
                    assert(0);
                }
            }
            for (unsigned i = 0; i < 3; i++) {
                if (roots & (1u << i)) assert(process_file_close(&subject, pair[i][1]) == 0);
                assert(process_file_close(&subject, witness[i][0]) == 0);
            }
            for (unsigned i = 0; i < PROCESS_MAX_PIPES; i++) assert(!pipes[i].used);
            cases++;
        }
    }
    printf("pipe graph oracle: %u graph/root combinations PASS\n", cases);
}

static bool cycle_regression(const char *name) {
    bool matched = false;
#define RUN_CYCLE(case_name, expression) do { \
    if (!name || !strcmp(name, case_name)) { matched = true; expression; } \
} while (0)
    RUN_CYCLE("writer", cycle_writer_only());
    RUN_CYCLE("direct", cycle_direct());
    RUN_CYCLE("indirect", cycle_indirect());
    RUN_CYCLE("mixed", cycle_mixed());
    RUN_CYCLE("alias", cycle_live_alias());
    RUN_CYCLE("listener", cycle_listener(false));
    RUN_CYCLE("listener-live", cycle_listener(true));
    RUN_CYCLE("discard", cycle_receive_discard());
    RUN_CYCLE("file", cycle_final_file());
    RUN_CYCLE("reentrant-read", cycle_reentrant_writeback(false));
    RUN_CYCLE("reentrant-retire", cycle_reentrant_writeback(true));
    RUN_CYCLE("graph", cycle_graph_oracle());
    RUN_CYCLE("wait", pipe_wait_reuse_regression());
    RUN_CYCLE("inheritance", cycle_inherited_reader());
#undef RUN_CYCLE
    return matched;
}

#include "test_process_teardown.inc"

uint64_t capture_write_test_clock(void) {static uint64_t now=10;return ++now;}
static void capture_write_identity_regression(void) {
    clear_process(&subject);subject.allocated=true;subject.active=true;subject.pid=7001;current_subject=&subject;current_worker=NULL;
    strcpy(subject.executable_path,"/fat/bin/shotworker");assert(!process_capture_write_clock());
    assert(process_capture_write_timing_enable() && !process_capture_write_timing_enable());
    strcpy(subject.executable_path,"/fat/bin/shotworker-other");assert(!process_capture_write_clock());
    strcpy(subject.executable_path,"/fat/bin/shotworker");subject.active=false;assert(!process_capture_write_clock());
    subject.active=true;subject.allocated=false;assert(!process_capture_write_clock());subject.allocated=true;
    uint64_t start=process_capture_write_begin();assert(start);
    process_capture_write_record(CAP_WRITE_GATE,start);process_capture_write_result(start,64,64);
    struct capture_write_snapshot snap;process_capture_write_snapshot(&snap);
    assert(snap.enabled && snap.records[0].pid==7001 && snap.records[0].calls==1 && snap.records[0].attempts==1 && snap.records[0].bytes==64 && !snap.records[0].invalid);
    current_subject=NULL;capture_writes=(struct capture_write_snapshot){0};clear_process(&subject);
    puts("capture-write-identity: PASS opt-in once, exact immutable executable, active/allocated identity, copied per-PID accounting; no admission change");
}
int main(int argc, char **argv) {
    if(argc==2 && !strcmp(argv[1],"teardown")) { teardown_regression();return 0; }
    pipe_scale();
    pipe_mapping_commit_regression();
    if (argc > 1) {
        if (argc == 2 && cycle_regression(argv[1])) return 0;
        fprintf(stderr, "unknown process-output cycle case\n");
        return 2;
    }
    clear_process(&subject);current_subject=&subject;subject.pid=7001;
    assert(process_priority(0,0,0)==20);
    assert(process_priority(7001,1,-1)==19 && process_niceness(&subject)==-1);
    assert(process_priority(-1,0,0)==SRV_ERR_SRCH);
    assert(process_priority(0,1,20)==SRV_ERR_INVAL);
    subject.credentials.uid=1000;
    assert(process_priority(0,1,19)==39);
    assert(process_priority(0,1,18)==SRV_ERR_ACCES && process_priority(0,0,0)==39);
    clear_process(&subject);current_subject=NULL;
    capture_write_identity_regression();
    null_device_regression();
    watch_regression();
    rename_failure_regression();
    orphan_io_failure_regression();
    path_context_regression();
    namespace_process_regression();
    descriptor_regression();
    positional_regression();
    large_file_regression();
    cache_regression();
    demand_regression();
    snapshot_read_regression();
    pipe_close_admission();
    pipe_regression();
    setup(2); /* Parent retains a duplicate until wait returns. */
    for(unsigned i=0;i<1000;i++) assert(process_output_write(&subject,1,(const uint8_t *)"x",1)==1);
    assert(saves==0 && write_files[0].content->size==1000);
    assert(finish_process_files(&subject,0)==0);
    assert(saves==1 && saved_size==1000 && write_files[0].refs==1);
    for(unsigned i=0;i<1000;i++)assert(saved[i]=='x');
    assert(write_file_close(1)==0 && saves==1);
    setup(1);assert(process_output_write(&subject,1,(const uint8_t *)"first",5)==5);
    assert(process_file_flush(&subject,1)==0 && saves==1 && saved_size==5);
    assert(process_file_dup2(&subject,3,2)==2);
    assert(process_output_write(&subject,2,(const uint8_t *)"second",6)==6);
    assert(finish_process_files(&subject,0)==0 && saves==2 && saved_size==11);
    assert(!memcmp(saved,"firstsecond",11));
    setup(2);assert(process_output_write(&subject,1,(const uint8_t *)"bad",3)==3);
    fail_save=true;assert(finish_process_files(&subject,0)==1);assert(write_file_close(1)==SRV_ERR_IO);
    setup(1);assert(process_output_write(&subject,1,(const uint8_t *)"bad",3)==3);
    fail_save=true;assert(finish_process_files(&subject,7)==7);
    setup(1);assert(process_output_write(&subject,1,(const uint8_t *)"bad",3)==3);
    assert(process_file_close(&subject,1)==0);fail_save=true;
    assert(finish_process_files(&subject,0)==1); /* Last-close failure too. */
    setup(1);assert(process_file_write(&subject,3,(const uint8_t *)"bad",3)==3);
    assert(process_file_seek(&subject,3,-1,0)==SRV_ERR_INVAL);
    assert(process_file_seek(&subject,3,0,99)==SRV_ERR_INVAL);
    assert(process_file_seek(&subject,3,0,1)==3);
    assert(process_file_seek(&subject,3,INT64_MAX,1)==SRV_ERR_OVERFLOW);
    assert(process_file_seek(&subject,99,0,0)==SRV_ERR_BADF);
    assert(process_file_seek(&subject,0,0,0)==SRV_ERR_SPIPE);
    assert(process_file_close(&subject,1)==0);fail_save=true;
    assert(process_file_flush(&subject,3)==SRV_ERR_IO);
    assert(process_file_close(&subject,3)==SRV_ERR_IO);
    assert(process_file_close(&subject,3)==SRV_ERR_BADF && !subject.files[3].used);
    setup(1);assert(process_file_dup2(&subject,3,0)==0);
    assert(process_input_write(&subject,(const uint8_t *)"stdin",5)==5 && saves==0);
    assert(process_file_flush(&subject,0)==0 && saves==1);
    assert(finish_process_files(&subject,0)==0 && saves==1);
    clear_process(&subject);
    assert(process_fd_is_console(&subject,0,true) && process_fd_is_console(&subject,1,false));
    assert(!process_fd_is_console(&subject,0,false) && !process_fd_is_console(&subject,1,true));
    assert(!process_fd_is_console(&subject,3,false));
    subject.files[3]=(struct process_file){.used=true,.type=PROCESS_FILE_STDIO,.handle=1};
    assert(process_fd_is_console(&subject,3,false));
    assert(process_file_close(&subject,1)==0);
    /* A duplicate owns its endpoint even after the source descriptor closes. */
    assert(!process_fd_is_console(&subject,1,false) && process_fd_is_console(&subject,3,false));
    assert(process_file_dup2(&subject,3,1)==1);
    assert(process_fd_is_console(&subject,1,false));
    assert(process_output_write(&subject,1,(const uint8_t *)"tty",3)==-2);
    reset_pipes();assert(pipe_alloc()==1);
    subject.files[3]=(struct process_file){.used=true,.type=PROCESS_FILE_PIPE_WRITE,.handle=1};
    assert(process_file_dup2(&subject,3,1)==1);
    assert(!process_fd_is_console(&subject,1,false) && !process_fd_is_console(&subject,3,false));
    assert(process_output_write(&subject,1,(const uint8_t *)"pipe",4)==4);
    assert(pipes[0].size==4 && !memcmp(pipes[0].buffer,"pipe",4));
    assert(finish_process_files(&subject,0)==0 && pipes[0].write_refs==0);
    /* PTY duplicates retain endpoints; stdio resolves to the slave and
     * last-master close queues HUP only for its own terminal session. */
    clear_process(&subject);uint64_t fds[2];
    assert(process_file_pty_pair(&subject,fds)==0 && fds[0]==3 && fds[1]==4);
    uint64_t handle=process_tty_handle(&subject,3);assert(handle && process_tty_handle(&subject,4)==handle);
    assert(process_file_dup2(&subject,4,0)==0 && process_file_dup2(&subject,4,1)==1);
    assert(process_tty_handle(&subject,0)==handle && process_tty_handle(&subject,1)==handle);
    assert(!process_fd_is_console(&subject,0,true) && !process_fd_is_console(&subject,1,false));
    assert(!process_file_set_flags(&subject,3,SRV_FD_NONBLOCK));assert(!process_file_set_flags(&subject,4,SRV_FD_NONBLOCK));
    uint8_t buffer[32];assert(pty_read(handle,true,buffer,sizeof(buffer),true)==SRV_ERR_AGAIN);
    assert(pty_write(handle,true,(const uint8_t *)"line\n",5,true)==5);
    assert(pty_read(handle,false,buffer,sizeof(buffer),true)==5 && !memcmp(buffer,"line\n",5));
    assert(process_output_write(&subject,1,(const uint8_t *)"out\n",4)==4);
    assert(pty_read(handle,true,buffer,sizeof(buffer),true)==11 && !memcmp(buffer,"line\r\nout\r\n",11));
    assert(process_file_flush(&subject,1)==0);
    struct process_file copy={0};assert(process_file_clone_entry(&copy,&subject.files[3]));
    processes[0]=(struct process){.allocated=true,.active=true,.pid=101,.signal_catch_mask=(1ull<<SRV_SIGNAL_INT)|(1ull<<SRV_SIGNAL_HUP),.controlling_tty=handle,.process_group=101};
    processes[1]=(struct process){.allocated=true,.active=true,.pid=102,.controlling_tty=handle+256,.process_group=102};
    assert(process_tty_set_group(&subject,4,101) && !process_tty_set_group(&subject,4,102));
    assert(pty_write(handle,true,(const uint8_t *)"\003",1,true)==1);
    assert(processes[0].pending_signals&(1ull<<SRV_SIGNAL_INT));
    assert(!processes[1].pending_signals);
    processes[1].process_group=101; /* Matching numeric group still cannot cross PTYs. */
    process_tty_signal(handle,SRV_SIGNAL_INT);assert(!processes[1].killed);
    assert(process_file_close(&subject,3)==0 && !pty_state(handle)->master_closed);
    process_file_release_entry(&copy);
    assert(pty_state(handle)->master_closed && (processes[0].pending_signals&(1ull<<SRV_SIGNAL_HUP)));
    assert(!processes[1].pending_signals);
    assert(process_file_close(&subject,0)==0 && process_file_close(&subject,1)==0);
    assert(process_file_close(&subject,4)==0 && !pty_state(handle));
    assert(process_file_pty_pair(&subject,fds)==0 && process_tty_handle(&subject,fds[0])!=handle);
    assert(process_file_close(&subject,fds[0])==0 && process_file_close(&subject,fds[1])==0);
    memset(processes,0,sizeof(processes));
    /* An orphaned stopped group gets HUP then CONT. Stop signals
     * cannot strand it afterwards, even when the last parent left. */
    struct process *leader=&processes[0],*member=&processes[1];
    *leader=(struct process){.allocated=true,.active=true,.pid=301,.session_id=301,.process_group=301};
    *member=(struct process){.allocated=true,.active=true,.pid=302,.session_id=301,.parent_pid=301,
        .process_group=302,.signal_catch_mask=1ull<<SRV_SIGNAL_HUP};
    assert(process_queue_signal(member,SRV_SIGNAL_TSTP) && member->stop_pending);
    job_leave_session(leader);
    assert(!member->job_stop && member->continued_pending && !member->stop_pending);
    assert(member->pending_signals==(1ull<<SRV_SIGNAL_HUP));
    leader->active=false;
    assert(process_queue_signal(member,SRV_SIGNAL_TTIN) && !member->job_stop);
    assert(process_queue_signal(member,SRV_SIGNAL_STOP) && member->job_stop==SRV_SIGNAL_STOP);
    member->main_signal_mask=1ull<<SRV_SIGNAL_CONT;
    assert(process_queue_signal(member,SRV_SIGNAL_CONT) && !member->job_stop);
    assert(member->pending_signals&(1ull<<SRV_SIGNAL_CONT));
    assert(process_queue_signal(member,SRV_SIGNAL_TTOU) && !(member->pending_signals&(1ull<<SRV_SIGNAL_CONT)));
    memset(processes,0,sizeof(processes));
    current_subject=&subject;subject.main_signal_mask=1ull<<SRV_SIGNAL_WINCH;
    subject.pending_signals=1ull<<SRV_SIGNAL_WINCH;subject.killed=false;
    assert(!process_signal_pending_current());
    assert(process_signal_mask_current(SRV_SIGNAL_UNBLOCK,1ull<<SRV_SIGNAL_WINCH,NULL));
    assert(!subject.killed && !subject.pending_signals);
    subject.signal_catch_mask=1ull<<SRV_SIGNAL_WINCH;subject.main_signal_mask=1ull<<SRV_SIGNAL_WINCH;
    subject.pending_signals=1ull<<SRV_SIGNAL_WINCH;
    assert(process_signal_mask_current(SRV_SIGNAL_UNBLOCK,1ull<<SRV_SIGNAL_WINCH,NULL));
    assert(process_signal_pending_current() && !subject.killed);
    for(unsigned signal=0;signal<2;signal++) {
        uint64_t bit=1ull<<(signal?SRV_SIGNAL_WINCH:SRV_SIGNAL_CHLD);
        subject.signal_catch_mask=0;subject.main_signal_mask=bit;
        subject.pending_signals=bit;subject.main_pending_signals=bit;
        assert(process_signal_mask_current(SRV_SIGNAL_UNBLOCK,bit,NULL));
        assert(!process_signal_pending_current() && !process_signal_pending_mask_current());
        subject.signal_catch_mask=bit;subject.main_signal_mask=bit;
        subject.pending_signals=bit;subject.main_pending_signals=bit;
        subject.user_threads[0].pending_signals=bit;
        assert(process_signal_config_current(signal?SRV_SIGNAL_WINCH:SRV_SIGNAL_CHLD,SRV_SIGNAL_DEFAULT));
        assert(!process_signal_pending_mask_current() && !subject.user_threads[0].pending_signals);
    }
    current_subject=NULL;
    clear_process(&subject);
    assert(process_file_dup_min(&subject,1,32,true)==32);
    assert(process_file_get_fd_flags(&subject,32)==SRV_FD_CLOEXEC);
    assert(process_file_dup_min(&subject,1,32,false)==33);
    assert(process_file_get_fd_flags(&subject,33)==0);
    for(unsigned i=3;i<32;i++) assert(!subject.files[i].used);
    assert(process_file_dup3(&subject,0,33,SRV_FD_CLOEXEC)==33);
    assert(subject.files[33].handle==0 && process_file_get_fd_flags(&subject,33)==SRV_FD_CLOEXEC);
    assert(process_file_dup3(&subject,99,33,0)==SRV_ERR_BADF && subject.files[33].handle==0);
    assert(process_file_dup3(&subject,33,33,0)==SRV_ERR_INVAL);
    assert(process_file_dup3(&subject,1,33,SRV_FD_NONBLOCK)==SRV_ERR_INVAL);
    assert(process_file_dup_min(&subject,1,PROCESS_MAX_OPEN_FILES,false)==SRV_ERR_INVAL);
    assert(process_file_dup2(&subject,1,33)==33 && !process_file_get_fd_flags(&subject,33));
    for(unsigned i=3;i<PROCESS_MAX_OPEN_FILES;i++) if(!subject.files[i].used)
        assert(process_file_dup_min(&subject,1,i,true)==i);
    assert(process_file_dup_min(&subject,1,0,false)==SRV_ERR_MFILE);
    assert(cleanup_process_files(&subject));
    message_rights_regression();
    assert(cycle_regression(NULL));
    legacy_retirement_writeback_regression();
    targeted_signal_regression();
    cpu_usage_regression();
    open_flags_regression();
    coherence_regression();
    writeback_retry_regression();
    inheritance_exit_regression();
    orphan_lock_regression();
    puts("process-output-host: PASS (20,000 pipe reference transfers, wrap/backpressure/EOF/rights, 1000 small writes batched, parent duplicate, explicit flush, stderr alias, exit errors, PTY inheritance/refcounts/session signals and stale handles)");
}
