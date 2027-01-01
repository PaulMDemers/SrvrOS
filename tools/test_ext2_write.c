/* Writable tests only operate on disposable regular-file images. */
#define process_has_open_vfs_prefix fixture_busy
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#undef process_has_open_vfs_prefix
static const char *busy;
bool process_has_open_vfs_prefix(const char *path) {
    size_t n=strlen(path);
    return busy && !strncmp(path,busy,n) && (!busy[n] || busy[n]=='/');
}
#include <srvros/fs_driver.h>
#include <srvros/mount_snapshot.h>

static const uint8_t payload[]="replacement payload";
static const char *large="/vol/folder/moved file";
static void moves(struct block_device *d,const struct fs_driver *driver) {
    const struct vfs_node *root=vfs_lookup("/vol/nested");
    const struct vfs_node *leaf=vfs_lookup("/vol/nested/Long name.txt");
    assert(root && leaf && fs_can_replace_directory("/vol"));
    uint64_t inode=leaf->metadata.inode;
    bool published=true;
    assert(!fs_replace_file("/vol/data","/vol/missing",&published) && !published);
    assert(!fs_replace_file("/vol/nested","/vol/lost+found",&published) && !published);
    assert(fs_replace_file("/vol/Hello","/vol/nested/link",&published) && !published);
    assert(fs_rename("/vol/nested","/vol/nested"));
    assert(!fs_rename("/vol/nested","/vol/nested/loop"));
    assert(!fs_rename("/vol/nested","/vol/hello"));
    assert(!fs_rename("/vol/data","/vol/nested"));
    assert(!fs_rename("/vol","/vol/new"));
    assert(!fs_rename("/vol/nested","/vol"));
    assert(!fs_rename("/vol/lost+found","/vol/nested"));
    busy="/vol/nested/empty";
    assert(!fs_rename("/vol/nested","/vol/nested/tree"));
    busy="/vol/hello";
    assert(!fs_replace_file("/vol/data","/vol/hello",&published) && !published);
    busy=NULL;
    assert(!writes && !flushes);
    const struct vfs_node *original=vfs_lookup("/vol/Hello");
    assert(original->metadata.inode==vfs_lookup("/vol/nested/link")->metadata.inode);
    assert(fs_hardlink("/vol/Hello","/vol/extra")==0);
    const struct vfs_node *alias=vfs_lookup("/vol/extra");
    assert(alias && original->metadata.inode==alias->metadata.inode);
    assert(original->metadata.nlink==3 && alias->metadata.nlink==3);
    assert(fs_delete_file("/vol/extra") && original->metadata.nlink==2);
    assert(fs_create_directory("/vol/archive"));
    assert(fs_create_directory("/vol/archive/old"));
    assert(fs_create_directory("/vol/nested/sub"));
    assert(fs_write_file("/vol/nested/sub/item",payload,sizeof payload-1));
    assert(fs_rename(root->path,"/vol/archive/longer name"));
    assert(!vfs_lookup("/vol/nested") && vfs_lookup("/vol/archive/longer name")==root);
    assert(fs_rename(root->path,"/vol/archive/old"));
    assert(fs_create_directory("/vol/new"));
    assert(fs_rename(root->path,"/vol/new"));
    assert(fs_rename("/vol/new","/vol/archive/tree"));
    assert(vfs_lookup("/vol/archive/tree/Long name.txt")==leaf && leaf->metadata.inode==inode);
    equal("/vol/archive/tree/sub/item",payload,sizeof payload-1);
    assert(fs_write_file("/vol/archive/tree/sub/item",payload,sizeof payload-1));
    assert(fs_create_directory("/vol/empty"));
    assert(fs_rename(root->path,"/vol/empty"));
    assert(fs_rename(root->path,"/vol/archive/tree"));
    assert(!fs_rename("/vol/archive/tree","/vol/archive"));
    assert(!fs_rename("/vol/archive","/vol/archive/tree/sub"));

    /* A replaced hard link must not lose the other name. */
    const struct vfs_node *source=vfs_lookup("/vol/hello");
    assert(fs_replace_file(source->path,vfs_lookup("/vol/Hello")->path,&published) && published);
    assert(vfs_lookup("/vol/Hello")==source && !vfs_lookup("/vol/hello"));
    equal("/vol/archive/tree/link",(const uint8_t *)"hello",5);
    equal("/vol/Hello",(const uint8_t *)"lower",5);
    assert(fs_write_file("/vol/archive/tree/link",payload,sizeof payload-1));
    struct fs_info before,after;
    assert(fs_statfs("/vol",&before));
    assert(fs_rename("/vol/archive/tree/sub/item","/vol/data"));
    assert(fs_statfs("/vol",&after) && after.blocks_free>before.blocks_free &&
           after.files+1==before.files);
    equal("/vol/data",payload,sizeof payload-1);
    assert(fs_delete_directory("/vol/archive/tree/sub"));

    /* Destination would fit, but a descendant would exceed SRV_PATH_MAX. */
    char prefix[SRV_PATH_MAX]="/vol";
    for(unsigned i=0;i<4;i++) {
        unsigned pos=strlen(prefix);
        prefix[pos]='/';
        memset(prefix+pos+1,'a'+i,250);
        prefix[pos+251]=0;
        assert(fs_create_directory(prefix));
    }
    strcat(prefix,"/dest");
    unsigned prior=writes;
    assert(!fs_rename(root->path,prefix) && writes==prior && fs_is_writable("/vol"));
    assert(fs_unmount("/vol"));
    assert(fs_mount_block(driver,"/vol",d,FS_REQUIRE_WRITE));
    assert(!vfs_lookup("/vol/nested") && !vfs_lookup("/vol/archive/old"));
    equal("/vol/archive/tree/Long name.txt",(const uint8_t *)"nested",6);
    equal("/vol/archive/tree/link",payload,sizeof payload-1);
    equal("/vol/data",payload,sizeof payload-1);
    equal("/vol/Hello",(const uint8_t *)"lower",5);
}

static void exercise(struct block_device *d,const struct fs_driver *driver) {
    struct fs_info info;
    assert(fs_statfs("/vol",&info) && info.blocks_available && info.blocks_free==info.blocks_available);
    struct srv_mount_snapshot snap={.version=SRV_MOUNT_SNAPSHOT_VERSION};
    assert(!fs_mount_snapshot(&snap,0,0) && snap.count==2 &&
           snap.entries[1].filesystem==driver->filesystem && !snap.entries[1].flags);
    assert(!fs_write_file("/vol/nested/../bad",NULL,0));
    assert(!fs_write_file_owned("/vol/bad",NULL,0,0644,1000,1000));
    assert(!fs_write_file("/vol/nested",NULL,0));
    assert(!fs_delete_directory("/vol/nested") && !fs_delete_directory("/vol"));
    assert(!fs_rename("/vol/data","/vol/nested"));
    assert(!fs_rename("/vol/nested","/vol/nested/tree"));
    bool retry=false;
    assert(!fs_write_file_retryable("/vol/data",payload,info.blocks_free*info.block_size+1,&retry) && retry);
    assert(!writes && !flushes);
    fail_alloc_at=alloc_calls+1;
    assert(!fs_write_file("/vol/new",payload,sizeof payload-1) && fs_is_writable("/vol"));
    fail_alloc_at=0;
    assert(!writes && !flushes);
    assert(fs_create_directory("/vol/folder"));
    assert(fs_write_file("/vol/folder/a",NULL,0));
    assert(fs_rename("/vol/folder/a","/vol/folder/empty"));
    assert(!vfs_lookup("/vol/folder/a"));
    assert(fs_create_directory("/vol/folder/sub"));
    assert(fs_write_file("/vol/folder/sub/New file",payload,sizeof payload-1));
    assert(!fs_delete_directory("/vol/folder/sub"));
    assert(fs_delete_file("/vol/folder/sub/New file"));
    struct fs_info after;
    assert(fs_statfs("/vol",&after) && after.files==info.files+1);
    assert(fs_delete_directory("/vol/folder/sub"));
    assert(fs_statfs("/vol",&after) && after.files==info.files+1);
    assert(fs_write_file("/vol/Hello",payload,sizeof payload-1));
    equal("/vol/nested/link",payload,sizeof payload-1);
    equal("/vol/hello",(const uint8_t *)"lower",5);
    assert(fs_delete_file("/vol/Hello"));
    assert(fs_statfs("/vol",&after) && after.files==info.files);
    equal("/vol/nested/link",payload,sizeof payload-1);
    assert(fs_write_file("/vol/sparse",NULL,0));
    assert(fs_write_file("/vol/data",payload,sizeof payload-1));
    assert(fs_write_file("/vol/nested/empty",payload,sizeof payload-1));
    unsigned n=5*1024*1024+37;
    uint8_t *big=malloc(n);
    assert(big);
    for(unsigned i=0;i<n;i++) big[i]=(i*19+5)&255;
    assert(fs_write_file("/vol/big",big,n));
    assert(fs_rename("/vol/big",large));
    assert(!vfs_lookup("/vol/big"));
    equal(large,big,n);
    char path[256];
    for(unsigned i=0;i<24;i++) {
        snprintf(path,sizeof path,"/vol/folder/%03u-%0180u",i,i);
        assert(fs_write_file(path,NULL,0));
    }
    assert(fs_unmount("/vol"));
    assert(fs_mount_block(driver,"/vol",d,FS_REQUIRE_WRITE));
    equal(large,big,n);
    equal("/vol/sparse",NULL,0);
    equal("/vol/folder/empty",NULL,0);
    equal("/vol/nested/link",payload,sizeof payload-1);
    assert(!vfs_lookup("/vol/folder/sub") && !vfs_lookup("/vol/Hello"));
    assert(fs_write_file("/vol/reuse",big,n));
    assert(fs_delete_file("/vol/reuse"));
    free(big);
}

/* Six commits. The directory becomes journaled, is revoked, and its block
 * is reused as regular file data before the first checkpoint. */
static bool batch(void) {
    return fs_create_directory("/vol/tmp") &&
        fs_write_file("/vol/tmp/item",NULL,0) &&
        fs_delete_file("/vol/tmp/item") &&
        fs_delete_directory("/vol/tmp") &&
        fs_write_file("/vol/reused",payload,sizeof payload-1) &&
        fs_rename("/vol/hello","/vol/data");
}

int main(int argc,char **argv) {
    assert(argc>=5 && argc<=7);
    const char *mode=argv[2],*op=argv[4];
    char indexed[300];
    snprintf(indexed,sizeof indexed,"/vol/index/split-%0240u",1u);
    bool pending_usb=!strcmp(mode,"pending-usb");
    bool ro=pending_usb || !strcmp(mode,"read");
    bool hard=!strcmp(op,"large-hard");
    const char *target=hard?"/vol/Hello":"/vol/large";
    unsigned length=argc==7?strtoul(argv[6],NULL,10):0;
    uint8_t *pattern=NULL;
    if(length) {
        pattern=malloc(length);
        assert(pattern && length>=4);
        for(unsigned i=0;i<length;i++) pattern[i]=(uint8_t)(i*17+3);
        for(unsigned i=0;i<=length-4;i+=1024) {
            memcpy(pattern+i,"\xc0\x3b\x39\x98",4);
            if(length-i>=8) {
                pattern[i+4]=(uint8_t)(i>>10);
                pattern[i+5]=(uint8_t)(i>>18);
            }
        }
    }
    fd=open(argv[1],ro?O_RDONLY:O_RDWR);
    struct stat st;
    assert(fd>=0 && !fstat(fd,&st) && S_ISREG(st.st_mode));
    struct block_device d={.used=true,.name="ext2-test",.block_size=512,.block_count=st.st_size/512,
        .read=block_read,.write=block_write,.flush=flush};
    const struct fs_driver *driver=fs_driver_named(argc>=6?argv[5]:"ext2");
    assert(driver && vfs_register_directory("/"));
    if(!strcmp(op,"links") || !strcmp(op,"indexed-link"))
        assert(vfs_reserve_nodes(1024)); /* Capacity survives unmount. */
    if(!strcmp(op,"many")) assert(vfs_reserve_nodes(4096));
    if(!strcmp(op,"packages")) assert(vfs_reserve_nodes(5000));
    uint64_t base=live_bytes;
    if(!strcmp(mode,"orphan-ro")) {
        assert(!fs_mount_block(driver,"/vol",&d,FS_NORMAL) && !writes && !flushes && live_bytes==base);
        assert(!fs_mount_block(driver,"/vol",&d,FS_REMOVABLE) && !writes && !flushes && live_bytes==base);
        close(fd);return 0;
    }
    d.flush=NULL;
    assert(!fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
    d.flush=flush;
    bool replay=!strncmp(mode,"replay-",7);
    if(replay) mode+=7;
    unsigned at=strtoul(argv[3],NULL,10);
    if(!strcmp(mode,"write")) fail_at=at;
    if(!strcmp(mode,"flush")) fail_flush_at=at;
    if(!strcmp(mode,"cut")) crash_at=at;
    if(!strcmp(mode,"flush-cut")) crash_flush_at=at;
    if(!strcmp(mode,"tear")) tear_at=at;
    bool ok=fs_mount_block(driver,"/vol",&d,pending_usb?FS_REMOVABLE:ro?FS_NORMAL:FS_REQUIRE_WRITE);
    if(ro && !ok) {
        uint8_t incompat;
        /* The Python harness checks the ext4 flag and the separate
         * checksum sector after each injected interruption. */
        assert(!writes && !flushes);
        assert(driver->filesystem==SRV_MOUNT_EXT4 ||
               (driver->filesystem==SRV_MOUNT_EXT3 && pread(fd,&incompat,1,1120)==1 && (incompat&4)));
        printf("2 ");
    } else if(replay && at) {
        assert(!ok && failed);
    } else if(ro || replay) {
        assert(ok && fs_is_writable("/vol")==!ro);
        if(ro) assert(!writes && !flushes);
        unsigned after;
        if(length) {
            const struct vfs_node *node=vfs_lookup(target);
            after=node && node->size==length;
            if(after) equal(target,pattern,length);
            else assert(hard || !node);
            if(hard) equal("/vol/nested/link",after?pattern:(const uint8_t *)"hello",after?length:5);
        } else if(!strcmp(op,"indexed-link")) {
            after=vfs_link_node(indexed)!=NULL;
            equal("/vol/index/entry",(const uint8_t *)"indexed",7);
            if(after) equal(indexed,(const uint8_t *)"hello",5);
        } else if(!strcmp(op,"external")) {
            equal("/vol/hello",(const uint8_t *)"other",5);
            after=1;
        } else if(!strcmp(op,"batch")) {
            bool reused=vfs_lookup("/vol/reused")!=NULL;
            bool moved=!vfs_lookup("/vol/hello");
            assert(!moved || reused);
            if(reused) {
                assert(!vfs_lookup("/vol/tmp"));
                equal("/vol/reused",payload,sizeof payload-1);
            }
            equal(moved?"/vol/data":"/vol/hello",(const uint8_t *)"lower",5);
            after=moved?6:reused?5:vfs_lookup("/vol/tmp/item")?2:vfs_lookup("/vol/tmp")?1:0;
        } else if(!strcmp(op,"tree") || !strcmp(op,"dir-replace")) {
            after=!vfs_lookup("/vol/nested");
            const char *dest=!strcmp(op,"tree")?"/vol/lost+found/moved/link":"/vol/lost+found/link";
            assert(!!vfs_lookup(dest)==after);
            equal(after?dest:"/vol/nested/link",(const uint8_t *)"hello",5);
        } else if(!strcmp(op,"create") || !strcmp(op,"mkdir")) {
            after=vfs_lookup("/vol/new")!=NULL;
            if(after && !strcmp(op,"create")) equal("/vol/new",payload,sizeof payload-1);
        } else if(!strcmp(op,"overwrite")) {
            after=vfs_lookup("/vol/hello")->size==sizeof payload-1;
            if(after) equal("/vol/hello",payload,sizeof payload-1);
            else equal("/vol/hello",(const uint8_t *)"lower",5);
        } else {
            after=!vfs_lookup("/vol/hello");
            if(!strcmp(op,"move")) assert(!!vfs_lookup("/vol/nested/moved")==after);
            if(!after || strcmp(op,"unlink"))
                equal(!after?"/vol/hello":!strcmp(op,"move")?"/vol/nested/moved":"/vol/data",
                      (const uint8_t *)"lower",5);
        }
        if(!hard || !after) equal("/vol/Hello",(const uint8_t *)"hello",5);
        assert(fs_unmount("/vol"));
        printf("%u ",after);
    } else if(!strcmp(mode,"reject")) {
        assert(!ok && !writes && !flushes);
    } else {
        assert(ok && fs_is_writable("/vol") && !writes && !flushes);
        if(!strcmp(op,"batch")) {
            bool done=batch();
            if(!done) assert(failed && !fs_is_writable("/vol"));
            if(!fs_unmount("/vol")) {
                assert(failed && !fs_is_writable("/vol"));
                assert(fs_unmount("/vol"));
            }
            assert(failed==!!at);
        } else if(!strcmp(op,"packages")) {
            assert(vfs_lookup("/vol/p16/f255"));
            assert(fs_write_file("/vol/new",payload,sizeof payload-1));
            assert(!fs_hardlink("/vol/new","/vol/alias"));
            assert(fs_unmount("/vol") && fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
            equal("/vol/alias",payload,sizeof payload-1);
            assert(fs_delete_file("/vol/new"));
            equal("/vol/alias",payload,sizeof payload-1);
        } else if(!strcmp(mode,"permissions")) {
            const struct fs_stream_ops *ops=fs_stream_for("/vol/Hello");
            int64_t h=ops->open_read("/vol/Hello");
            assert(h>0 && ops->busy("/vol/nested/link",false));
            assert(!fs_write_file("/vol/nested/link",NULL,0));
            assert(!fs_delete_file("/vol/Hello") && !fs_unmount("/vol"));
            assert(!vfs_chmod("/vol/Hello",0777) && !writes && !ops->close(h));
            assert(vfs_chmod("/vol/nested/link",0640));
            assert(vfs_chown("/vol/Hello",70000,80000));
            assert(vfs_utime("/vol/nested/link",1700000001,1700000002));
            assert(vfs_chmod("/vol/nested",0750));
            for(unsigned pass=0;pass<2;pass++) {
                const struct vfs_node *a=vfs_lookup("/vol/Hello"),*b=vfs_lookup("/vol/nested/link");
                assert(a && b && a->metadata.uid==70000 && b->metadata.gid==80000);
                assert((a->metadata.mode&0777)==0640 && (b->metadata.mode&0777)==0640);
                assert(a->metadata.atime==1700000001 && b->metadata.mtime==1700000002);
                assert((vfs_lookup("/vol/nested")->metadata.mode&0777)==0750);
                if(!pass) assert(fs_unmount("/vol") && fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
            }
        } else if(!strcmp(mode,"range")) {
            const struct fs_stream_ops *ops=fs_stream_for("/vol/huge");
            int64_t h=ops->open_read("/vol/huge");
            unsigned end=65*1024*1024;
            uint8_t buf[12];
            assert(h>0 && ops->pread(h,buf,12,end-4)==8);
            assert(!memcmp(buf,"\0\0\0\0tail",8));
            assert(!ops->close(h) && !writes && !flushes);
        } else if(!strcmp(mode,"grow-index")) {
            char path[300],to[300];
            for(unsigned i=0;i<520;i++) {
                snprintf(path,sizeof path,"/vol/index/%03u-%0240u",i,i);
                assert(fs_symlink("../Hello",path));
                if(i%5==0) {
                    snprintf(to,sizeof to,"/vol/index/renamed-%0235u",i);
                    assert(fs_rename(path,to));
                }
            }
            assert(fs_create_directory("/vol/index/sub"));
            assert(fs_rename("/vol/index","/vol/nested/moved"));
            assert(fs_unmount("/vol"));
            assert(fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
            equal("/vol/nested/moved/entry",(const uint8_t *)"indexed",7);
            for(unsigned i=0;i<520;i++) {
                if(i%5) snprintf(path,sizeof path,"/vol/nested/moved/%03u-%0240u",i,i);
                else snprintf(path,sizeof path,"/vol/nested/moved/renamed-%0235u",i);
                assert(vfs_link_node(path));
            }
        } else if(!strcmp(mode,"links")) {
            equal("/vol/short",(const uint8_t *)"hello",5);
            equal("/vol/long",(const uint8_t *)"hello",5);
            equal("/vol/indir/up",(const uint8_t *)"hello",5);
            assert(!fs_write_file("/vol/short",NULL,0));
            assert(!fs_symlink("missing","/vol/short"));
            assert(fs_symlink("../Hello","/vol/index/alias"));
            assert(fs_symlink("./././././././././././././././././././././././././././././././Hello","/vol/created"));
            assert(fs_rename("/vol/index/alias","/vol/index/moved"));
            assert(fs_delete_file("/vol/short"));
            assert(fs_delete_file("/vol/long"));
            assert(fs_rename("/vol/created","/vol/loose"));
            uint64_t original=vfs_lookup("/vol/Hello")->metadata.mtime;
            assert(vfs_utime("/vol/loose",123455,123456));
            assert(vfs_link_node("/vol/loose")->metadata.mtime==123456);
            assert(vfs_lookup("/vol/Hello")->metadata.mtime==original);
            assert(fs_write_file("/vol/index/new",payload,sizeof payload-1));
            assert(fs_unmount("/vol"));
            assert(fs_mount_block(driver,"/vol",&d,FS_REQUIRE_WRITE));
            assert(!vfs_link_node("/vol/short") && !vfs_link_node("/vol/long"));
            equal("/vol/loose",(const uint8_t *)"hello",5);
            assert(vfs_link_node("/vol/loose")->metadata.atime==123455);
            assert(vfs_link_node("/vol/loose")->metadata.mtime==123456);
            assert(vfs_lookup("/vol/Hello")->metadata.mtime==original);
            equal("/vol/indir/moved",(const uint8_t *)"hello",5);
            equal("/vol/index/new",payload,sizeof payload-1);
            equal("/vol/index/entry",(const uint8_t *)"indexed",7);
        } else if(!strcmp(mode,"exercise")) exercise(&d,driver);
        else if(!strcmp(mode,"moves")) moves(&d,driver);
        else if(!strcmp(mode,"full")) {
            assert(!fs_rename("/vol/hello","/vol/new") && !writes && !flushes);
        } else if(!strcmp(mode,"protected")) {
            assert(!fs_rename("/vol/hello","/vol/data"));
            assert(!fs_rename("/vol/data","/vol/hello"));
            assert(!fs_write_file("/vol/data",payload,sizeof payload-1));
            assert(!fs_delete_file("/vol/data") && !writes && !flushes);
        } else {
            bool changed;
            if(!strcmp(mode,"capacity") && at) fail_alloc_at=alloc_calls+at;
            if(!strcmp(op,"metadata-chain"))
                assert(fs_write_file("/vol/other",payload,sizeof payload-1));
            if(length) {
                if(!strcmp(op,"large-chain")) {
                    assert(fs_write_file(target,pattern,length/2));
                    assert(fs_write_file("/vol/hello",payload,sizeof payload-1));
                }
                changed=fs_write_file(target,pattern,length);
                if(changed) {
                    equal(target,pattern,length);
                    if(hard) equal("/vol/nested/link",pattern,length);
                }
            } else if(!strcmp(op,"full-data")) {
                struct fs_info info;
                assert(fs_statfs("/vol",&info));
                unsigned n=info.block_size*64;
                uint8_t *data=malloc(n);
                assert(data);
                for(unsigned i=0;i<n;i++) data[i]=(uint8_t)(i*17+3);
                memcpy(data,"\xc0\x3b\x39\x98",4);
                changed=fs_write_file("/vol/large",data,n);
                if(changed) equal("/vol/large",data,n);
                free(data);
            } else if(!strcmp(op,"mkdir")) changed=fs_create_directory("/vol/new");
            else if(!strcmp(op,"move")) changed=fs_rename("/vol/hello","/vol/nested/moved");
            else if(!strcmp(op,"indexed-link")) changed=fs_symlink("../Hello",indexed);
            else if(!strcmp(op,"tree")) changed=fs_rename("/vol/nested","/vol/lost+found/moved");
            else if(!strcmp(op,"dir-replace")) changed=fs_rename("/vol/nested","/vol/lost+found");
            else if(!strcmp(op,"replace") || !strcmp(op,"metadata-chain")) {
                bool published=false;
                changed=fs_replace_file("/vol/hello","/vol/data",&published);
                assert(changed==published);
            }
            else if(!strcmp(op,"unlink")) changed=fs_delete_file("/vol/hello");
            else if(!strcmp(op,"create")) changed=fs_write_file("/vol/new",payload,sizeof payload-1);
            else changed=fs_write_file("/vol/hello",payload,sizeof payload-1);
            if(!strcmp(mode,"capacity")) {
                assert(!at || alloc_calls==fail_alloc_at);
                assert(!changed && !writes && !flushes && !fs_is_writable("/vol"));
            } else if(!at) assert(changed);
            else {
                assert(!changed && !fs_is_writable("/vol"));
                assert(!fs_write_file("/vol/new",NULL,0));
                const uint8_t *data;uint64_t size;
                assert(!vfs_read_all(vfs_lookup("/vol/data"),&data,&size));
            }
        }
        if(strcmp(op,"batch")) assert(fs_unmount("/vol"));
    }
    assert(!io_depth && block_claim_available(&d,NULL) && !vfs_lookup("/vol") && live_bytes==base);
    printf("%u %u\n",writes,flushes);
    free(pattern);
    close(fd);
}
