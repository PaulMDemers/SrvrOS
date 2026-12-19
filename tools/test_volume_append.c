/* Real drivers and VFS. Never run on a device or an existing user file. */
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#include <srvros/fs_driver.h>
#include <srvros/syscall_numbers.h>
static uint8_t bytes[SRV_FILE_STREAM_CHUNK];
static unsigned char pattern(unsigned i) { return (i*13+(i>>12)+37)&255; }

int main(int argc,char **argv) {
    assert(argc==6);
    const char *path="/vol/stream.bin",*type=argv[2],*mode=argv[3];
    unsigned size=strtoul(argv[4],NULL,10),fault=strtoul(argv[5],NULL,10);
    fd=open(argv[1],O_RDWR);
    struct stat st;
    assert(fd>=0 && !fstat(fd,&st) && S_ISREG(st.st_mode));
    struct block_device d={.used=true,.name="append",.block_size=512,.block_count=st.st_size/512,
        .read=block_read,.write=block_write,.flush=flush};
    const struct fs_driver *driver=fs_driver_named(type);
    assert(driver && vfs_register_directory("/"));
    uint64_t base=live_bytes;
    if(strcmp(mode,"recover")) {
        assert(fs_mount_block(driver,"/vol",&d,FS_NORMAL));
        const struct fs_stream_ops *ro=fs_stream_for(path);
        assert(ro && ro->create(path,0644,0,0)<0 && !writes && !flushes);
        assert(fs_unmount("/vol"));
    }
    assert(fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
    const struct fs_stream_ops *ops=fs_stream_for(path);
    assert(ops && ops->create && ops->append);
    if(strcmp(mode,"recover")) {
        uint64_t start=live_bytes;
        peak_bytes=start;
        bool ext=type[0]=='e';
        int64_t token=ops->create(path,0640,ext?70000:0,ext?80000:0);
        assert(token>0 && ops->create(path,0644,0,0)==SRV_ERR_EXIST);
        assert(ops->open_read(path)<0 && ops->pread(token,bytes,1,0)==SRV_ERR_BADF);
        assert(!fs_unmount("/vol") && !fs_delete_file(path) && !fs_write_file(path,NULL,0));
        assert(!fs_rename(path,"/vol/new") && !ops->append(token,NULL,0));
        assert(ops->append(token,bytes,sizeof bytes+1)==SRV_ERR_INVAL);
        if(!ext) assert(ops->create("/vol/STREAM.BIN",0644,0,0)==SRV_ERR_EXIST);
        const struct vfs_node *node=vfs_lookup(path);
        assert(node);
        uint64_t identity=node->metadata.inode;
        unsigned pos=0;
        while(pos<size) {
            unsigned n=pos==0 && strcmp(mode,"full")?8197:sizeof bytes;
            if(pos==8197 && size>1024*1024) n=sizeof bytes-pos;
            if(n>size-pos) n=size-pos;
            for(unsigned i=0;i<n;i++) bytes[i]=pattern(pos+i);
            if(pos==8197) {
                writes=flushes=0;
                if(!strcmp(mode,"cut")) crash_flush_at=fault;
                if(!strcmp(mode,"fail")) fail_at=fault;
            }
            int64_t rc=ops->append(token,bytes,n);
            if(!strcmp(mode,"full")) {
                assert(rc==SRV_ERR_NOSPC && !ops->sync(token) && !ops->close(token));
                assert(!node->size && fs_unmount("/vol"));
                close(fd);return 0;
            }
            if(failed) {
                assert(rc==SRV_ERR_IO && ops->append(token,NULL,0)==SRV_ERR_IO);
                assert(ops->sync(token)==SRV_ERR_IO && ops->close(token)==SRV_ERR_IO);
                assert(fs_unmount("/vol"));
                close(fd);return 0;
            }
            assert(rc==n);
            pos+=n;
            struct srv_file_stream_stat info;
            assert(!ops->stat(token,&info) && info.size==pos && info.inode==identity);
        }
        assert(strcmp(mode,"fail") && strcmp(mode,"cut"));
        assert(!ops->sync(token) && !ops->close(token) && ops->append(token,NULL,0)==SRV_ERR_BADF);
        printf("%u %u %llu\n",writes,flushes,(unsigned long long)(peak_bytes-start));
        assert(fs_unmount("/vol") && fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
    }
    int64_t token=ops->open_read(path);
    struct srv_file_stream_stat info;
    assert(token>0 && !ops->stat(token,&info));
    assert(info.size==size || (!strcmp(mode,"recover") && info.size==8197));
    if(type[0]=='e') assert(info.uid==70000 && info.gid==80000 && (info.mode&0777)==0640);
    for(unsigned pos=0;pos<info.size;) {
        unsigned n=info.size-pos;
        if(n>sizeof bytes) n=sizeof bytes;
        assert(ops->pread(token,bytes,n,pos)==n);
        for(unsigned i=0;i<n;i++) assert(bytes[i]==pattern(pos+i));
        pos+=n;
    }
    assert(!ops->close(token) && fs_unmount("/vol") && !io_depth && live_bytes==base);
    close(fd);
}
