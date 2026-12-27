/* One process per interruption and mount. Share only the disposable image. */
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#include <srvros/fs_driver.h>

static const char *src="/vol/Original long file.txt",*dst="/vol/NEST/Existing target.txt";
static char expanded[300]="/vol/NEST/";
static const char *moved="/vol/NEST/New long name.txt";
static const char *tree="/vol/Source tree",*empty="/vol/NEST/Empty tree";
static const uint8_t payload[]="source contents";

static bool operation(const char *op) {
    if(!strcmp(op,"rename") || !strcmp(op,"growth")) return fs_rename(src,moved);
    if(!strcmp(op,"replace")) {
        bool published=false;
        bool ok=fs_replace_file(src,dst,&published);
        assert(ok==published);
        return ok;
    }
    if(!strcmp(op,"move")) return fs_rename(tree,empty);
    if(!strcmp(op,"mkdir")) return fs_create_directory("/vol/New folder");
    if(!strcmp(op,"delete")) return fs_delete_file(src);
    assert(!strcmp(op,"write"));
    return fs_write_file(dst,payload,sizeof payload-1);
}

static bool state(const char *op) {
    bool source=vfs_lookup(src)!=NULL,after=false;
    equal("/vol/ANCHOR.TXT",(const uint8_t *)"anchor",6);
    if(source) equal(src,payload,sizeof payload-1);
    bool replaced=!strcmp(op,"replace") && !source;
    if(!strcmp(op,"write")) replaced=vfs_lookup(dst)->size==sizeof payload-1;
    if(replaced) equal(dst,payload,sizeof payload-1);
    else equal(dst,(const uint8_t *)"old",3);
    if(!strcmp(op,"rename") || !strcmp(op,"growth")) {
        after=!source;
        assert((vfs_lookup(moved)!=NULL)==after);
        if(after) equal(moved,payload,sizeof payload-1);
    } else if(!strcmp(op,"replace") || !strcmp(op,"delete")) after=!source;
    else {
        assert(source);
        if(!strcmp(op,"move")) {
            after=!vfs_lookup(tree);
            assert(vfs_lookup(empty));
            assert((vfs_lookup("/vol/NEST/Empty tree/Child.txt")!=NULL)==after);
            equal(after?"/vol/NEST/Empty tree/Child.txt":"/vol/Source tree/Child.txt",payload,sizeof payload-1);
        } else if(!strcmp(op,"mkdir")) after=vfs_lookup("/vol/New folder")!=NULL;
        else after=replaced;
    }
    return after;
}

int main(int argc,char **argv) {
    assert(argc==7 || argc==8);
    const char *mode=argv[3],*op=argv[4],*fault=argv[5];
    unsigned at=strtoul(argv[6],NULL,10);
    if(!strcmp(op,"growth")) {
        memset(expanded+strlen(expanded),'x',255);
        moved=expanded;
    }
    bool ro=!strcmp(mode,"read");
    fd=open(argv[1],ro?O_RDONLY:O_RDWR);
    struct stat st;
    assert(fd>=0 && fstat(fd,&st)==0 && S_ISREG(st.st_mode));
    unsigned block=argc==8?strtoul(argv[7],NULL,10):512;
    assert(block && !(st.st_size%block));
    struct block_device d={.used=true,.name="test",.block_size=block,.block_count=st.st_size/block,
        .read=block_read,.write=ro?NULL:block_write,.flush=ro?NULL:flush};
    const struct fs_driver *driver=fs_driver_named(argv[2]);
    assert(driver && vfs_register_directory("/"));
    if(!strcmp(fault,"cut")) crash_at=at;
    if(!strcmp(fault,"flush-cut")) crash_flush_at=at;
    if(!strcmp(fault,"tear")) tear_at=at;
    if(!strcmp(fault,"write")) fail_at=at;
    if(!strcmp(fault,"flush")) fail_flush_at=at;
    bool automatic=!strcmp(mode,"pending-usb");
    bool admitted=fs_mount_block(driver,"/vol",&d,automatic?FS_REMOVABLE:ro?FS_NORMAL:FS_REQUIRE_WRITE);
    bool after=false;
    if(!strcmp(mode,"reject")) assert(!admitted && !writes && !flushes);
    else if(!admitted) assert(!strcmp(mode,"recover") && at && failed);
    else {
        if(!strcmp(mode,"full")) {
            assert(!state(op) && !operation(op) && !writes && !flushes);
        } else if(!strcmp(mode,"txn")) {
            assert(!writes && !flushes && !state(op));
            bool ok=operation(op);
            if(at) assert(!ok && !fs_is_writable("/vol"));
            else assert(ok && state(op));
        } else {
            assert(!at);
            after=state(op);
            if(ro || automatic) assert(!writes && !flushes && !fs_is_writable("/vol"));
        }
        assert(fs_unmount("/vol"));
    }
    assert(!vfs_lookup("/vol") && block_claim_available(&d,NULL) && !io_depth);
    close(fd);
    printf("%u %u %u\n",writes,flushes,after);
}
