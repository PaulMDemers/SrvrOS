/* Exercise the production dispatcher independently of any on-disk format. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/block.h>
#include <srvros/fs_driver.h>
#include <srvros/vfs.h>

static bool (*access_hook)(const char *);
static vfs_metadata_changed_fn metadata_hook;
void vfs_set_access_guard(bool (*guard)(const char *)) { access_hook=guard; }
void vfs_set_metadata_changed_callback(vfs_metadata_changed_fn fn) { metadata_hook=fn; }
static bool allow(const char *path) { return !strcmp(path,"/vol/x"); }
static bool persist(const char *path,const struct vfs_metadata *metadata) {
    return allow(path) && metadata->uid==4;
}
static struct fs_volume volumes[]={
    {"/vol","one",true,true}, {"/volume","two",true,true},
    {"/pending","three",false,false}, {"/ro","four",true,false}
};
static bool volume(unsigned i,struct fs_volume *out) {
    assert(i<4);
    *out=volumes[i];
    return true;
}
static bool other_volume(unsigned i,struct fs_volume *out) {
    assert(!i);
    *out=(struct fs_volume){"/other/fs","other",true,true};
    return true;
}
static struct block_device device;
static enum fs_probe_result a,b;
static unsigned mounts,writes,renames;
static enum fs_probe_result first(struct block_device *d) { assert(d==&device);return a; }
static enum fs_probe_result second(struct block_device *d) { assert(d==&device);return b; }
static bool mount_fixture(const char *path,struct block_device *d,enum fs_admission policy) {
    assert(!strcmp(path,"/new") && d==&device);
    mounts++;
    return policy==FS_CLEAN;
}
static bool write_fixture(const char *path,const uint8_t *data,uint64_t n,uint64_t mode,
                          uint64_t uid,uint64_t gid,bool *retryable) {
    assert(!strcmp(path,"/vol/x") && !data && !n);
    writes++;
    if(retryable) { *retryable=true;return false; }
    assert(mode==0640 && uid==4 && gid==5);
    return true;
}
static bool rename_fixture(const char *from,const char *to) {
    assert(!strcmp(from,"/vol/x") && !strcmp(to,"/vol/y"));
    renames++;
    return true;
}
static bool replace_fixture(const char *from,const char *to,bool *published) {
    *published=rename_fixture(from,to);
    return false; /* Media failure after publication. */
}
static bool busy(const char *path,bool tree) { return tree && !strcmp(path,"/"); }
static const struct fs_stream_ops streams={.busy=busy};
static const struct fs_driver alpha={
    .name="alpha",.slots=4,.volume=volume,.probe=first,.mount=mount_fixture,
    .local_access=allow,.metadata_changed=persist,
    .write=write_fixture,.rename=rename_fixture,.replace=replace_fixture
};
static const struct fs_driver beta={
    .name="beta",.slots=1,.volume=other_volume,.probe=second,.mount=mount_fixture,
    .streams=&streams
};
const struct fs_driver *const fs_drivers[]={&alpha,&beta,NULL};

int main(void) {
    fs_bind_vfs();
    struct vfs_metadata metadata={.uid=4};
    assert(access_hook("/") && metadata_hook("/",&metadata));
    assert(access_hook("/vol/x") && metadata_hook("/vol/x",&metadata));
    assert(!access_hook("/pending") && !metadata_hook("/pending",&metadata));
    assert(!access_hook("/other/fs/x") && !metadata_hook("/other/fs/x",&metadata));
    assert(fs_driver_named("alpha")==&alpha && fs_driver_named("beta")==&beta);
    assert(!fs_driver_named("") && !fs_driver_named(NULL));
    assert(!fs_probe(&device));
    b=FS_MATCH;assert(fs_probe(&device)==&beta);
    a=FS_MATCH;assert(!fs_probe(&device));
    b=FS_PROBE_ERROR;assert(!fs_probe(&device));
    b=FS_NO_MATCH;assert(fs_probe(&device)==&alpha);
    assert(!mounts && !writes);
    const char *bad[]={NULL,"","/","rel","/a/","/a/./x","/a//x","/a/..","/vol",
                       "/vol/nested","/pending","/other","/other/fs/nested"};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++)
        assert(!fs_mount_block(&alpha,bad[i],&device,FS_NORMAL));
    struct fs_driver copy=alpha;
    assert(!fs_mount_block(&copy,"/new",&device,FS_NORMAL));
    assert(!fs_mount_block(&alpha,"/new",&device,(enum fs_admission)-1));
    assert(!mounts);
    assert(!fs_mount_block(&alpha,"/new",&device,FS_AUTHENTICATED) && mounts==1);
    assert(fs_mount_block(&beta,"/new",&device,FS_CLEAN) && mounts==2);
    assert(fs_is_writable("/vol") && !fs_is_writable("/vol/x"));
    assert(!fs_is_writable("/pending") && !fs_same_mount("/pending","/pending/x"));
    assert(!fs_same_mount("/vol/x","/volume/x") && !fs_same_mount("/vol","/vol2"));
    assert(!fs_rename("/vol/x","/volume/y") && !fs_rename("/vol/x","/other/fs/y"));
    bool published=true,retry=true;
    assert(!fs_replace_file("/vol/x","/volume/y",&published) && !published && !renames);
    assert(!fs_write_file_retryable("/ro/x",NULL,0,&retry) && !retry);
    assert(!fs_write_file("/other/fs/x",NULL,0) && !writes);
    assert(fs_write_file_owned("/vol/x",NULL,0,0640,4,5));
    assert(!fs_write_file_retryable("/vol/x",NULL,0,&retry) && retry && writes==2);
    assert(fs_rename("/vol/x","/vol/y"));
    assert(!fs_replace_file("/vol/x","/vol/y",&published) && published && renames==2);
    assert(fs_stream_for("/other/fs/x")==&streams && !fs_stream_for("/vol/x"));
    assert(fs_stream_busy("/",true) && !fs_stream_busy("/",false));
    volumes[0].writable=false;
    assert(!fs_rename("/vol/x","/vol/y") && renames==2);
    volumes[0].ready=false;
    assert(!fs_same_mount("/vol/x","/vol/y"));
    puts("filesystem dispatch: PASS");
}
