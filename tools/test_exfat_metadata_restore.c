/* Production exFAT/VFS on disposable RAM media,not native acceptance. */
#include <srvros/initramfs.h>
#define main import_fixture_main
#include "test_exfat_import.c"
#undef main
static bool with_boot_archive;
static const struct initramfs_file boot_file = {
    .path = "/boot-dir/tool", .mode = 0755, .data = (const uint8_t *)"boot", .size = 4,
};
uint64_t initramfs_file_count(void){return with_boot_archive ? 1 : 0;}
const struct initramfs_file *initramfs_file_at(uint64_t i){return with_boot_archive && !i ? &boot_file : NULL;}
static char outside_names[1200][32];
static void outside_nodes(unsigned count){
 vfs_init();assert(count>=1 && count<=1200);
 for(unsigned i=1;i<count;i++){snprintf(outside_names[i],sizeof outside_names[i],"/outside-%u",i);assert(vfs_register_directory(outside_names[i]));}
 assert(vfs_count()==count);
}
static void auth_metadata_refusal(const char *sidecar) {
 outside_nodes(10);fixture(1100,true);
 if(sidecar) {
  assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_CLEAN));
  assert(fs_write_file("/vol/extra",NULL,0));
  assert(fs_write_file("/vol/.srvros/meta",(const uint8_t *)sidecar,strlen(sidecar)));
  assert(fs_unmount("/vol"));
 }
 uint8_t *before=malloc(BYTES);assert(before);memcpy(before,disk,BYTES);
 unsigned before_writes=writes,before_flushes=flushes;
 assert(!fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_AUTHENTICATED));
 assert(!vfs_lookup("/vol") && vfs_count()==10);
 assert(writes==before_writes && flushes==before_flushes && !memcmp(before,disk,BYTES));
 free(before);
}
/* Snapshot reads only retained mount/VFS state: never the backing medium. */
static void snapshot_no_io(struct srv_mount_snapshot *snapshot, uint64_t uid, uint64_t gid) {
 unsigned rd=reads,wr=writes,fl=flushes;
 memset(snapshot,0,sizeof(*snapshot));
 snapshot->version=SRV_MOUNT_SNAPSHOT_VERSION;
 assert(fs_mount_snapshot(snapshot,uid,gid)==0);
 assert(reads==rd && writes==wr && flushes==fl);
}
static const struct srv_mount_entry *snapshot_entry(const struct srv_mount_snapshot *snapshot,const char *path) {
 for(unsigned i=0;i<snapshot->count;i++)
  if(!strcmp(snapshot->entries[i].mount_path,path))return &snapshot->entries[i];
 return NULL;
}
static void snapshot_regression(void) {
 struct srv_mount_snapshot snapshot;
 vfs_namespace_system_reset();outside_nodes(1);
 snapshot_no_io(&snapshot,0,0);
 assert(snapshot.count==1 && snapshot_entry(&snapshot,"/") &&
        snapshot.entries[0].filesystem==SRV_MOUNT_VFS && !strcmp(snapshot.entries[0].root_path,"/") &&
        !strcmp(snapshot.entries[0].source,"srvros-vfs"));
 fixture(1100,true);assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_CLEAN));
 snapshot_no_io(&snapshot,0,0);
 const struct srv_mount_entry *entry=snapshot_entry(&snapshot,"/vol");
 assert(snapshot.count==2 && entry && entry->filesystem==SRV_MOUNT_EXFAT &&
        !strcmp(entry->root_path,"/") && !strcmp(entry->source,"import-test") &&
        !(entry->flags&SRV_MOUNT_PROJECTION));
 snapshot_no_io(&snapshot,42,43);
 assert(snapshot.count==1 && snapshot_entry(&snapshot,"/") && !snapshot_entry(&snapshot,"/vol"));
 assert(fs_unmount("/vol"));
 snapshot_no_io(&snapshot,0,0);assert(snapshot.count==1 && !snapshot_entry(&snapshot,"/vol"));

 outside_nodes(1);fixture(1100,true);assert(fs_mount_block(fs_driver_named("exfat"), "/fat",&device, FS_CLEAN));
 assert(fs_create_directory("/fat/bin") && fs_create_directory("/fat/var") &&
        fs_create_directory("/fat/home"));
 assert(exfat_sync_mount_metadata(&mounts[0]) && vfs_lookup("/fat/.srvros/meta"));
 const struct vfs_node *var=vfs_lookup("/fat/var");assert(var);
 struct vfs_metadata restricted=var->metadata;restricted.mode=(restricted.mode&VFS_MODE_IFMT)|0700;
 assert(vfs_set_metadata("/fat/var",&restricted));
 assert(vfs_namespace_system_activate());
 snapshot_no_io(&snapshot,0,0);
 assert(snapshot.count==6);
 const char *paths[]={"/bin","/usr","/var","/home"};
 const char *roots[]={"/bin","/","/var","/home"};
 for(unsigned i=0;i<4;i++) {
  entry=snapshot_entry(&snapshot,paths[i]);
  assert(entry && entry->filesystem==SRV_MOUNT_EXFAT && (entry->flags&SRV_MOUNT_PROJECTION) &&
         !strcmp(entry->root_path,roots[i]) && !strcmp(entry->source,"import-test"));
 }
 snapshot_no_io(&snapshot,42,43);
 assert(snapshot.count==5 && snapshot_entry(&snapshot,"/fat") && snapshot_entry(&snapshot,"/bin") &&
        snapshot_entry(&snapshot,"/usr") && snapshot_entry(&snapshot,"/home") && !snapshot_entry(&snapshot,"/var"));
 assert(fs_unmount("/fat"));
 snapshot_no_io(&snapshot,0,0);assert(snapshot.count==1 && snapshot_entry(&snapshot,"/"));
 vfs_namespace_system_reset();
}

static void boot_image_identity_regression(void) {
    outside_nodes(1);
    fixture(1100, true);
    uint8_t *boot_image = malloc(BYTES);
    uint8_t *usb_before = malloc(BYTES);
    assert(boot_image && usb_before);
    memcpy(boot_image, disk, BYTES);
    struct block_device boot = device;
    boot.name = "embedded-exfat";
    boot.write = NULL;
    boot.flush = NULL;
    system_backend = &boot;
    system_bytes = boot_image;

    assert(fs_mount_block(fs_driver_named("exfat"), "/work", &device, FS_NORMAL));
    const struct vfs_metadata home_root = vfs_lookup("/work")->metadata;
    const struct vfs_metadata home_file = vfs_lookup("/work/source")->metadata;
    assert(exfat_sync_mount_metadata(&mounts[0]) && fs_unmount("/work"));
    memcpy(usb_before, disk, BYTES);
    unsigned prior_writes = writes, prior_flushes = flushes;

    with_boot_archive = true;
    /* A clean RAM device and the workspace can both own inode 1. */
    vfs_init();
    boot.write = block_write;
    boot.flush = flush;
    assert(fs_mount_block(fs_driver_named("exfat"), "/fat", &boot, FS_CLEAN));
    assert(fs_is_writable("/fat") && vfs_lookup("/fat")->metadata.inode == home_root.inode);
    assert(fs_mount_block(fs_driver_named("exfat"), "/work", &device, FS_NORMAL));
    assert(fs_is_writable("/work"));
    assert(vfs_lookup("/work")->space->device != vfs_lookup("/fat")->space->device);
    assert(vfs_lookup("/work")->metadata.inode == home_root.inode);
    assert(fs_unmount("/work") && fs_unmount("/fat"));
    /* The compiler USB also uses writable RAM. Changes to the set of
     * boot files (including newly created logs) must not consume saved IDs. */
    uint8_t *ram_image = malloc(BYTES);
    assert(ram_image);
    system_bytes = memcpy(ram_image, boot_image, BYTES);
    vfs_init();
    assert(fs_mount_block(fs_driver_named("exfat"), "/fat", &boot, FS_VOLATILE_BOOT));
    assert(fs_is_writable("/fat") && fs_write_file("/fat/log", NULL, 0));
    assert(vfs_lookup("/fat")->metadata.inode >> 63);
    assert(vfs_lookup("/fat/source")->metadata.inode >> 63);
    assert(vfs_lookup("/fat/log")->metadata.inode >> 63);
    assert(fs_mount_block(fs_driver_named("exfat"), "/work", &device, FS_NORMAL));
    assert(fs_is_writable("/work"));
    assert(!memcmp(&vfs_lookup("/work")->metadata, &home_root, sizeof home_root));
    assert(!memcmp(&vfs_lookup("/work/source")->metadata, &home_file, sizeof home_file));
    assert(fs_unmount("/work") && fs_unmount("/fat"));
    system_bytes = boot_image;
    free(ram_image);
    boot.write = NULL;
    boot.flush = NULL;
    assert(!fs_mount_block(fs_driver_named("exfat"), "/fat", &boot, FS_VOLATILE_BOOT));

    vfs_init();
    assert(fs_mount_block(fs_driver_named("exfat"), "/fat", &boot, FS_NORMAL));
    assert(vfs_lookup("/fat")->metadata.inode == home_root.inode);
    assert(vfs_lookup("/fat/source")->metadata.inode == home_file.inode);
    assert(fs_mount_block(fs_driver_named("exfat"), "/work", &device, FS_NORMAL) && fs_is_writable("/work"));
    assert(fs_unmount("/work") && fs_unmount("/fat"));

    vfs_init();
    assert(fs_mount_block(fs_driver_named("exfat"), "/fat", &boot, FS_BOOT_IMAGE));
    const char *boot_paths[] = {"/fat", "/fat/source", "/boot-dir", "/boot-dir/tool"};
    uint64_t boot_ids[4];
    for (unsigned i = 0; i < 4; i++) {
        const struct vfs_node *node = vfs_lookup(boot_paths[i]);
        assert(node && (node->metadata.inode >> 63));
        boot_ids[i] = node->metadata.inode;
        for (unsigned j = 0; j < i; j++) assert(boot_ids[j] != boot_ids[i]);
    }
    assert(fs_mount_block(fs_driver_named("exfat"), "/work", &device, FS_NORMAL) && fs_is_writable("/work"));
    const struct vfs_node *root = vfs_lookup("/work");
    const struct vfs_node *file = vfs_lookup("/work/source");
    assert(root && !memcmp(&root->metadata, &home_root, sizeof home_root));
    assert(file && !memcmp(&file->metadata, &home_file, sizeof home_file));
    struct vfs_metadata_restore collision = {file, home_file};
    collision.metadata.inode = boot_ids[1];
    assert(vfs_restore_metadata("/work", &collision, 1) && file->metadata.inode == boot_ids[1]);
    collision.metadata = home_file;
    assert(vfs_restore_metadata("/work", &collision, 1));
    assert(!memcmp(&file->metadata, &home_file, sizeof home_file));
    for (unsigned i = 0; i < 4; i++)
        assert(vfs_lookup(boot_paths[i])->metadata.inode == boot_ids[i]);

    assert(fs_unmount("/work") && fs_unmount("/fat"));
    assert(writes == prior_writes && flushes == prior_flushes && !memcmp(disk, usb_before, BYTES));
    with_boot_archive = false;
    system_backend = NULL;
    system_bytes = NULL;
    free(usb_before);
    free(boot_image);
    puts("exfat-boot-inodes: PASS independent low and high IDs, dual-mount exact restore, USB bytes unchanged");
}

static void paired_sidecar_regression(void) {
    outside_nodes(1);
    fixture(1100, true);
    struct block_device parent = device, system = device;
    parent.block_count++;
    system.backing = &parent;
    system.backing_offset = SECTOR;
    system.name = "system";
    system_backend = &system;
    system_bytes = malloc(BYTES);
    uint8_t *saved = malloc(BYTES);
    assert(system_bytes && saved);
    memcpy(system_bytes, disk, BYTES);
    const struct fs_driver *driver = fs_driver_named("exfat");
    assert(fs_mount_block(driver, "/fat", &system, FS_INSTALLED));
    assert(fs_mount_block(driver, "/work", &device, FS_NORMAL));
    assert(fs_is_writable("/work"));
    const struct vfs_metadata root = vfs_lookup("/work")->metadata;
    const struct vfs_metadata file = vfs_lookup("/work/source")->metadata;
    assert(exfat_sync_mount_metadata(find_mount_for_path("/work")));
    assert(fs_unmount("/work"));
    memcpy(saved, disk, BYTES);

    /* Grow the system while the paired workspace is absent. The new file
     * has its own saved ID, but the sidecar directory and file have none. */
    assert(fs_write_file("/fat/added", (const uint8_t *)"new", 3));
    const struct vfs_metadata added = vfs_lookup("/fat/added")->metadata;
    assert(vfs_lookup("/fat/.srvros")->metadata.inode >> 63);
    assert(vfs_lookup("/fat/.srvros/meta")->metadata.inode >> 63);
    assert(added.inode != root.inode && added.inode != file.inode);
    assert(fs_unmount("/fat"));
    unsigned wr = writes, fl = flushes, sw = system_writes, sf = system_flushes;
    vfs_init();
    assert(fs_mount_block(driver, "/fat", &system, FS_INSTALLED_AUTH));
    assert(fs_mount_block(driver, "/work", &device, FS_NORMAL));
    assert(fs_is_writable("/work"));
    assert(!memcmp(&root, &vfs_lookup("/work")->metadata, sizeof root));
    assert(!memcmp(&file, &vfs_lookup("/work/source")->metadata, sizeof file));
    assert(!memcmp(&added, &vfs_lookup("/fat/added")->metadata, sizeof added));
    assert(vfs_lookup("/fat/.srvros")->metadata.inode >> 63);
    assert(vfs_lookup("/fat/.srvros/meta")->metadata.inode >> 63);
    assert(!(added.inode >> 63));
    assert(wr == writes && fl == flushes && sw == system_writes && sf == system_flushes);
    assert(!memcmp(saved, disk, BYTES));
    /* An ordinary prefix lookalike must keep a persistent ID. Updating the
     * sidecar through meta.tmp must leave a boot-local replacement. */
    assert(fs_write_file("/work/.srvros-other", (const uint8_t *)"ok", 2));
    uint64_t new_id = vfs_lookup("/work/.srvros-other")->metadata.inode;
    assert(new_id && !(new_id >> 63));
    assert(vfs_lookup("/work/.srvros/meta")->metadata.inode >> 63);
    assert(!vfs_lookup("/work/.srvros/meta.tmp"));
    assert(fs_unmount("/work"));
    assert(fs_mount_block(driver, "/work", &device, FS_NORMAL) && fs_is_writable("/work"));
    assert(vfs_lookup("/work/.srvros-other")->metadata.inode == new_id);
    assert(fs_unmount("/work") && fs_unmount("/fat"));

    /* Reverse discovery order. Both sidecars own identical saved numbers.
     * A rename reimports metadata and must not renumber either volume. */
    vfs_init();
    assert(fs_mount_block(driver, "/work", &device, FS_AUTHENTICATED));
    assert(fs_mount_block(driver, "/fat", &system, FS_INSTALLED_AUTH));
    const struct vfs_node *a = vfs_lookup("/work/source"), *b = vfs_lookup("/fat/source");
    assert(a && b && a->metadata.inode == b->metadata.inode && a->metadata.inode == file.inode);
    assert(a->space->device > 1 && b->space->device > 1 && a->space->device != b->space->device);
    uint64_t workspace_device = a->space->device;
    assert(!vfs_bind_file_alias("/work/source", "/fat/source", 2));
    assert(!fs_rename("/work/source", "/fat/source"));
    assert(fs_rename("/work/source", "/work/moved"));
    assert(vfs_lookup("/work/moved")->metadata.inode == file.inode);
    assert(vfs_lookup("/work/moved")->space->device == workspace_device);
    assert(fs_write_file("/work/moved", (const uint8_t *)"work", 4));
    assert(fs_write_file("/fat/source", (const uint8_t *)"system", 6));
    assert(fs_unmount("/work") && fs_unmount("/fat"));
    assert(fs_mount_block(driver, "/fat", &system, FS_INSTALLED_AUTH));
    assert(fs_mount_block(driver, "/work", &device, FS_AUTHENTICATED));
    a = vfs_lookup("/work/moved");
    b = vfs_lookup("/fat/source");
    assert(a && b && a->space->device != workspace_device && a->space != b->space);
    assert(a->metadata.inode == file.inode && b->metadata.inode == file.inode);
    const uint8_t *bytes;
    uint64_t size;
    assert(vfs_read_all(a, &bytes, &size) && size == 4 && !memcmp(bytes, "work", 4));
    vfs_release_data(a, bytes);
    assert(vfs_read_all(b, &bytes, &size) && size == 6 && !memcmp(bytes, "system", 6));
    vfs_release_data(b, bytes);
    assert(fs_unmount("/work") && fs_unmount("/fat"));
    free(saved);
    free(system_bytes);
    system_backend = NULL;
    system_bytes = NULL;
    puts("exfat-paired: PASS system growth, exact workspace IDs and writable remount");
}

static void driver_regression(void) {
 outside_nodes(1);fixture(1100,true);
 unsigned wr=writes,fl=flushes;
 const struct fs_driver *driver=fs_driver_named("exfat");
 assert(driver && fs_probe(&device)==driver);
 fail_read_offset=3;assert(!fs_probe(&device));
 disk[3]^=1;assert(!fs_probe(&device));
 assert(fs_mount_request(NULL,"/vol",&device)==driver);
 assert(!fs_is_writable("/vol") && fs_unmount("/vol"));
 disk[3]^=1;
 assert(fs_mount_request("exfat","/vol",&device)==driver);
 unsigned rd=reads;
 assert(!fs_mount_request(NULL,"/alias",&device) && reads==rd);
 struct fs_volume volume;
 assert(fs_mount_at(0,&volume)==driver && volume.ready && volume.writable);
 assert(!strcmp(volume.path,"/vol") && volume.allocation_unit==SECTOR);
 assert(driver->check_print && driver->check_print("/vol"));
 assert(fs_unmount("/vol") && !fs_mount_at(0,&volume));
 assert(fs_mount_image(driver,"/vol",disk,sizeof disk));
 assert(!fs_is_writable("/vol") && !fs_write_file("/vol/extra",NULL,0));
 struct fs_info info;
 assert(fs_statfs("/vol/source",&info) && !strcmp(info.filesystem,"exfat"));
 assert(fs_stream_for("/vol/source")==driver->streams);
 assert(fs_unmount("/vol") && !fs_stream_for("/vol/source"));
 assert(wr==writes && fl==flushes);
}

int main(void){
 driver_regression();
 boot_image_identity_regression();
 paired_sidecar_regression();
 snapshot_regression();
 auth_metadata_refusal(NULL);
 auth_metadata_refusal("SRVROSMETA1\n/vol\t60000\t16877\t2\t0\t0\t1\t2\t3\n");
 auth_metadata_refusal("SRVROSMETA1\n/vol\t60000\t16877\t2\t0\t0\t1\t2\t3\n"
  "/vol/source\t60001\t33188\t1\t0\t0\t1\t2\t3\n"
  "/vol/source\t60002\t33188\t1\t0\t0\t1\t2\t3\n");
 outside_nodes(10);fixture(1100,true);assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_CLEAN));
 assert(fs_write_file("/vol/extra",(const uint8_t *)"payload",7));
 const char *paths[]={"/vol","/vol/source","/vol/extra"};struct vfs_metadata_restore saved[3];
 for(unsigned i=0;i<3;i++){
  saved[i].node=vfs_lookup(paths[i]);saved[i].metadata=saved[i].node->metadata;
  saved[i].metadata.inode=1000+i;saved[i].metadata.uid=42;saved[i].metadata.gid=43;
  saved[i].metadata.atime=100;saved[i].metadata.mtime=200;saved[i].metadata.ctime=300;
 }
 assert(vfs_restore_metadata("/vol",saved,3));assert(exfat_sync_mount_metadata(&mounts[0]));assert(fs_unmount("/vol"));
 const unsigned counts[]={998,997,100,998};
 for(unsigned round=0;round<4;round++){
  outside_nodes(counts[round]);unsigned wr=writes,fl=flushes;
  assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_AUTHENTICATED));assert(writes==wr && flushes==fl);
  for(unsigned i=0;i<3;i++){const struct vfs_node *n=vfs_lookup(paths[i]);assert(n && !memcmp(&n->metadata,&saved[i].metadata,sizeof n->metadata));}
  assert(exfat_sync_mount_metadata(&mounts[0]));
  for(unsigned i=0;i<3;i++)assert(!memcmp(&vfs_lookup(paths[i])->metadata,&saved[i].metadata,sizeof saved[i].metadata));
  const struct vfs_node *meta=vfs_lookup("/vol/.srvros/meta");const uint8_t *raw;uint64_t length;
  assert(vfs_read_all(meta,&raw,&length));wr=writes;fail_allocation=allocations+1;
  assert(!parse_metadata_records(&mounts[0],raw,length,strlen("SRVROSMETA1\n"),false));fail_allocation=0;
  for(unsigned i=0;i<3;i++)assert(!memcmp(&vfs_lookup(paths[i])->metadata,&saved[i].metadata,sizeof saved[i].metadata));
  live_reference=true;assert(!parse_metadata_records(&mounts[0],raw,length,strlen("SRVROSMETA1\n"),false));live_reference=false;
  assert(writes==wr);vfs_release_data(meta,raw);assert(fs_unmount("/vol"));
 }
 outside_nodes(1001);uint8_t *before=malloc(BYTES);assert(before);memcpy(before,disk,BYTES);unsigned wr=writes;
 assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_CLEAN) && fs_is_writable("/vol"));
 assert(vfs_lookup("/vol")->metadata.inode==vfs_lookup("/outside-999")->metadata.inode);
 assert(vfs_lookup("/vol")->space->device!=vfs_lookup("/outside-999")->space->device);
 assert(writes==wr && !memcmp(before,disk,BYTES));assert(fs_unmount("/vol"));free(before);
 /* Existing malformed main sidecar stays read-only and byte-preserved. */
 outside_nodes(10);fixture(1100,true);assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_NORMAL));
 assert(fs_write_file("/vol/extra",NULL,0));
 const char malformed[]="SRVROSMETA1\n/vol/source\tbad\n";
 assert(fs_write_file("/vol/.srvros/meta",(const uint8_t *)malformed,sizeof malformed-1));assert(fs_unmount("/vol"));
 outside_nodes(10);before=malloc(BYTES);assert(before);memcpy(before,disk,BYTES);wr=writes;
 assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_NORMAL));assert(!fs_is_writable("/vol"));
 assert(!fs_write_file("/vol/new",NULL,0) && writes==wr && !memcmp(before,disk,BYTES));assert(fs_unmount("/vol"));free(before);
 /* Duplicate persisted IDs are invalid even if both paths are live. */
 outside_nodes(10);fixture(1100,true);assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_NORMAL));assert(fs_write_file("/vol/extra",NULL,0));
 const char duplicate[]="SRVROSMETA1\n/vol/source\t50000\t33188\t1\t0\t0\t1\t2\t3\n/vol/extra\t50000\t33188\t1\t0\t0\t1\t2\t3\n";
 assert(fs_write_file("/vol/.srvros/meta",(const uint8_t *)duplicate,sizeof duplicate-1));assert(fs_unmount("/vol"));
 outside_nodes(10);before=malloc(BYTES);assert(before);memcpy(before,disk,BYTES);wr=writes;
 assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_NORMAL));assert(!fs_is_writable("/vol"));
 assert(!fs_write_file("/vol/new",NULL,0) && writes==wr && !memcmp(before,disk,BYTES));assert(fs_unmount("/vol"));free(before);
 /* No sidecar is still a fresh writable volume. A later valid sidecar apply
  * allocation failure must never overwrite it with current defaults. */
 outside_nodes(10);fixture(1100,true);assert(fs_mount_block(fs_driver_named("exfat"), "/vol",&device, FS_NORMAL));assert(fs_is_writable("/vol"));
 assert(fs_write_file("/vol/extra",NULL,0));before=malloc(BYTES);assert(before);memcpy(before,disk,BYTES);wr=writes;
 fail_allocation=allocations+2;assert(!load_mount_metadata(&mounts[0],EXFAT_ADMIT_LEGACY));fail_allocation=0;
 assert(!fs_is_writable("/vol") && !fs_write_file("/vol/new",NULL,0) && writes==wr && !memcmp(before,disk,BYTES));assert(fs_unmount("/vol"));free(before);
 puts("exfat-metadata-restore: PASS strict admission, no-write refusals, sync/remount, allocation and identity checks");return 0;
}
