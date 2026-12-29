#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define SRVROS_EXFAT_HOST_TEST
#include "../kernel/src/vfs.c"
static bool fail_alloc;
static unsigned fail_after, released;
void *kcalloc(size_t n,size_t size) {
    if (fail_alloc || (fail_after && !--fail_after)) return NULL;
    return calloc(n,size);
}
void kfree(void *p) { if (p) ++released; free(p); }
static int64_t wall=-1;
static unsigned notifications;
static bool fail_notification;
static const struct initramfs_file boot_files[]={
    {"/etc/motd",(const uint8_t *)"welcome",7,0640},{"/share/test/note",(const uint8_t *)"note",4,0600},
    {"/init",(const uint8_t *)"init",4,0755},{"/init/invalid",NULL,0,0},{"relative",NULL,0,0},
    {"/invalid/../x",NULL,0,0},{"/double//x",NULL,0,0}};
uint64_t initramfs_file_count(void) { return sizeof(boot_files)/sizeof(*boot_files); }
const struct initramfs_file *initramfs_file_at(uint64_t index) { return &boot_files[index]; }
int64_t timer_realtime_us(void) { return wall; }
void console_write(const char *s) { (void)s; }
void console_printf(const char *fmt,...) { (void)fmt; }
static bool read_test(const struct vfs_node *n,const uint8_t **data,uint64_t *size) {
    (void)n;*data=(const uint8_t *)"abc";*size=3;return true;
}
static bool changed(const char *path,const struct vfs_metadata *m) {
    assert(!vfs_view_snapshot_ready());
    assert(!strcmp(path,"/test") && m->mtime<=1792326900);notifications++;return !fail_notification;
}

/* Compare every chain with the independent enumeration and backing slots. */
static void check_path_index(void) {
    bool seen[VFS_MAX_NODES] = {false};
    uint64_t count = 0;
    for (unsigned b = 0; b < VFS_PATH_BUCKETS; b++) {
        for (uint16_t id = path_heads[b]; id; id = path_next[id-1]) {
            unsigned slot = id-1;
            assert(slot < node_capacity && !seen[slot]);
            seen[slot] = true;
            const struct vfs_node *n = node_slot(slot);
            assert(n->used && vfs_path_bucket(n->path) == b);
            assert(mutable_lookup(n->path) == n);
            count++;
        }
    }
    assert(count == vfs_count());
    for (uint64_t i = 0; i < node_capacity; i++) assert(node_slot(i)->used == seen[i]);
    for (uint64_t i = 0; i < count; i++) {
        assert(seen[live_slots[i]] && vfs_node_at(i) == node_slot(live_slots[i]));
        if (i) assert(live_slots[i-1] < live_slots[i]);
    }
}

static const struct vfs_node *retiring;
static void retiring_path(const char *path, bool prefix) {
    assert(!vfs_view_snapshot_ready());
    assert(vfs_lookup(prefix ? "/new/file" : path) == retiring);
    check_path_index();
    retiring = NULL;
}
static bool populate_once(const char *path, bool children) {
    assert(!children && !strcmp(path, "/lazy"));
    assert(vfs_lookup("/init"));
    return vfs_register_file("/lazy", 3, NULL, read_test);
}
static const char *stored_name(const char *path) {
    return !strcmp(path, "/LAZY") ? "/lazy" : NULL;
}
static const char *resolve_link(const char *path, bool final) {
    if (!strcmp(path, "/link") && final) {
        const struct vfs_node *link = vfs_link_node(path);
        assert(link);
        return link->private_data;
    }
    return path;
}
static void test_path_index(void) {
    vfs_init();
    assert(vfs_count() == 7 && !vfs_lookup("/scale/5999"));
    check_path_index();

    assert(vfs_ascii_name_conflicts("/ETC/MotD", NULL));
    assert(!vfs_lookup("/ETC/MotD"));
    assert(!vfs_ascii_name_conflicts("/etc/MOTD", "/etc/motd"));
    assert(vfs_register_directory("/ETC/MOTD"));
    assert(vfs_ascii_name_conflicts("/etc/motd", "/etc/motd"));
    assert(vfs_unregister_path("/ETC/MOTD"));
    assert(!vfs_ascii_name_conflicts("/etc/motd", "/etc/motd"));

    /* Build a genuine collision chain. Remove its middle, reuse the slot,
     * then replace its head with another element of the same chain. */
    char names[3][32] = {{"/collision/0"}};
    unsigned found = 1;
    for (unsigned i = 1; found < 3 && i < 1000000; i++) {
        snprintf(names[found], sizeof(names[found]), "/collision/%u", i);
        if (vfs_path_bucket(names[found]) == vfs_path_bucket(names[0])) found++;
    }
    assert(found == 3);
    for (unsigned i = 0; i < 3; i++) assert(vfs_register_file(names[i], i, NULL, read_test));
    const struct vfs_node *first = vfs_lookup(names[0]), *middle = vfs_lookup(names[1]);
    const struct vfs_node *last = vfs_lookup(names[2]);
    assert(first && middle && last && first != middle && last != middle && first != last);
    assert(vfs_unregister_path(names[1]) && !vfs_lookup(names[1]));
    assert(vfs_lookup(names[0]) == first && vfs_lookup(names[2]) == last);
    assert(vfs_register_file(names[1], 4, NULL, read_test));
    assert(vfs_lookup(names[1]) == middle && middle->size == 4);
    vfs_set_retire_callback(retiring_path);
    retiring = middle;
    assert(vfs_replace_file_path(names[0], names[1], names[0], sizeof(names[0])));
    assert(!retiring && !middle->used && vfs_lookup(names[1]) == first);
    assert(!vfs_lookup("/collision/0") && vfs_lookup(names[2]) == last);
    check_path_index();

    /* Match FAT/ext2's borrowed subtree rewrite under the view lock. */
    char root[32] = "/old", leaf[32] = "/old/file";
    assert(vfs_register_directory(root) && vfs_register_file(leaf, 1, NULL, read_test));
    assert(vfs_register_directory("/newer"));
    const struct vfs_node *original = vfs_lookup(leaf);
    uint64_t flags = vfs_view_write_begin();
    strcpy(root, "/new");
    strcpy(leaf, "/new/file");
    vfs_reindex_borrowed_paths();
    vfs_view_write_end(flags);
    assert(!vfs_lookup("/old") && !vfs_lookup("/old/file") && vfs_lookup(leaf) == original);
    retiring = original;
    assert(vfs_unregister_prefix("/new") == 2 && !retiring);
    assert(!vfs_lookup(leaf) && vfs_lookup("/newer"));
    vfs_set_retire_callback(NULL);

    vfs_set_populator(populate_once);
    const struct vfs_node *lazy = vfs_lookup("/lazy");
    assert(lazy && vfs_lookup("/lazy") == lazy);
    vfs_set_populator(NULL);
    vfs_set_spelling_resolver(stored_name);
    assert(vfs_lookup("/LAZY") == lazy);
    assert(vfs_register_directory("/LAZY") && vfs_lookup("/LAZY") != lazy);
    assert(vfs_register_readonly_symlink("/link", "/lazy", 5));
    vfs_set_link_resolver(resolve_link);
    assert(vfs_lookup("/link") == lazy && vfs_link_node("/link") != lazy);
    check_path_index();
    uint64_t old = vfs_count();
    assert(vfs_unregister_prefix("/") == old && !vfs_count());
    check_path_index();
    vfs_init();
    check_path_index();
}

static void test_null_device(void) {
    vfs_init();
    uint64_t before=vfs_count(), type, size;
    struct vfs_metadata metadata;
    assert(vfs_register_null_device() && vfs_count()==before+2);
    assert(!vfs_register_null_device() && vfs_count()==before+2);
    assert(vfs_stat("/dev/null",&metadata,&size,&type));
    assert(!size && type==VFS_NODE_NULL && metadata.mode==(VFS_MODE_IFCHR|0666));
    assert(metadata.inode && metadata.nlink==1 && metadata.inode!=vfs_lookup("/dev")->metadata.inode);
    assert(!vfs_check_access("/dev/null",100,100,6));
    assert(vfs_check_access("/dev/null",100,100,1)==SRV_ERR_ACCES);
    assert(vfs_check_access("/dev/null/child",100,100,0)==SRV_ERR_NOTDIR);
    assert(!vfs_register_file("/dev/null",3,NULL,read_test));
    assert(!vfs_chmod("/dev/null",0700) && !vfs_update_file_size("/dev/null",1));
    assert(vfs_lookup("/dev/null")->metadata.mode==metadata.mode);
    check_path_index();
    vfs_init();
    assert(vfs_register_boot_directory("/dev") && vfs_register_file("/dev/null",3,NULL,read_test));
    assert(!vfs_register_null_device() && vfs_lookup("/dev/null")->type==VFS_NODE_FILE);
    puts("vfs-null: PASS device identity, permissions, immutable metadata and collision refusal");
}

int main(void) {
    test_null_device();
    assert(vfs_view_snapshot_ready());
    uint64_t outer=vfs_view_write_begin(),inner=vfs_view_write_begin();
    assert(!vfs_view_snapshot_ready());vfs_view_write_end(inner);
    assert(!vfs_view_snapshot_ready());vfs_view_write_end(outer);assert(vfs_view_snapshot_ready());
    vfs_init();assert(vfs_count()==7);
    uint64_t capacity=node_capacity;
    unsigned before_release=released;
    fail_after=3;
    assert(!vfs_reserve_nodes(3*VFS_NODE_BLOCK));
    assert(released==before_release+2 && node_capacity==capacity && vfs_count()==7);
    assert(!node_blocks[1] && !node_blocks[2]);
    check_path_index();
    const char *folders[]={"/","/etc","/share","/share/test"};
    for(unsigned i=0;i<4;i++) { struct vfs_metadata m;uint64_t type,size;
        assert(vfs_stat(folders[i],&m,&size,&type) && type==VFS_NODE_DIRECTORY && m.inode && !size && !m.mtime);
    }
    assert((vfs_lookup("/init")->metadata.mode&0777)==0755 && (vfs_lookup("/etc/motd")->metadata.mode&0777)==0640);
    assert(!vfs_lookup("/init/invalid") && !vfs_lookup("relative") && !vfs_lookup("/invalid") && !vfs_lookup("/double"));
    const struct vfs_node *motd=vfs_lookup("/etc/motd");const uint8_t *bytes;uint64_t length;
    assert(motd && vfs_read_all(motd,&bytes,&length) && length==7 && !memcmp(bytes,"welcome",7));
    assert(vfs_register_file("/early",3,NULL,read_test));
    const struct vfs_node *early=vfs_lookup("/early");assert(early && !early->metadata.mtime);
    wall=1792326896123456LL;assert(vfs_register_file("/test",3,NULL,read_test));
    const struct vfs_node *file=vfs_lookup("/test");assert(file);
    assert(file->metadata.atime==1792326896 && file->metadata.mtime==1792326896 && file->metadata.ctime==1792326896);
    vfs_set_metadata_changed_callback(changed);
    wall+=1000000;const uint8_t *data;uint64_t size;
    assert(vfs_read_all(file,&data,&size));assert(file->metadata.atime==1792326897 && file->metadata.mtime==1792326896);
    wall+=1000000;assert(vfs_update_file_size("/test",8));
    assert(file->metadata.mtime==1792326898 && file->metadata.ctime==1792326898 && notifications==1);
    wall+=1000000;assert(vfs_chmod("/test",0600));assert(file->metadata.ctime==1792326899 && file->metadata.mtime==1792326898);
    wall+=1000000;assert(vfs_utime("/test",1000,2000));
    assert(file->metadata.atime==1000 && file->metadata.mtime==2000 && file->metadata.ctime==1792326900 && notifications==3);
    assert(vfs_utime("/test",SRV_TIME_OMIT,SRV_TIME_NOW));
    assert(file->metadata.atime==1000 && file->metadata.mtime==1792326900 && notifications==4);
    assert(vfs_utime("/test",SRV_TIME_OMIT,SRV_TIME_OMIT) && notifications==4);
    assert(vfs_utime("/test",1000,2000));
    struct vfs_metadata orphan=file->metadata;
    vfs_metadata_utime(&orphan,SRV_TIME_NOW,SRV_TIME_OMIT);
    assert(orphan.atime==1792326900 && orphan.mtime==2000);
    struct vfs_metadata persisted=file->metadata;
    assert(vfs_register_file_with_metadata("/imported",3,NULL,read_test,NULL,&persisted));
    assert(vfs_lookup("/imported")->metadata.mtime==2000);
    wall=-1;assert(vfs_register_directory("/unknown"));assert(!vfs_lookup("/unknown")->metadata.ctime);
    /* Persisted IDs can collide with files imported from Linux or with another
     * persisted record. Attributes survive; aliases must never reach a picker. */
    struct vfs_metadata rollback=file->metadata;
    fail_notification=true;
    assert(!vfs_chmod("/test",0777) && !memcmp(&rollback,&file->metadata,sizeof(rollback)) && vfs_view_snapshot_ready());
    assert(!vfs_utime("/test",1,2) && !memcmp(&rollback,&file->metadata,sizeof(rollback)) && vfs_view_snapshot_ready());
    fail_notification=false;
    vfs_set_metadata_changed_callback(NULL);
    struct vfs_metadata saved = file->metadata;
    saved.inode = early->metadata.inode;
    assert(vfs_set_metadata("/test", &saved));
    assert(file->metadata.inode != early->metadata.inode);
    assert(file->metadata.mode == saved.mode && file->metadata.mtime == saved.mtime);
    assert(vfs_register_directory_with_metadata("/collision-dir", &saved));
    assert(vfs_register_file_with_metadata("/collision-file",3,NULL,read_test,NULL,&saved));
    assert(vfs_register_directory_with_metadata("/collision-dir", &saved));
    assert(vfs_register_file_with_metadata("/collision-file",3,NULL,read_test,NULL,&saved));
    saved.inode = 100000;
    assert(vfs_set_metadata("/test", &saved) && file->metadata.inode == 100000);
    assert(vfs_set_metadata("/test", &saved) && file->metadata.inode == 100000);
    assert(vfs_register_directory("/after-import"));
    assert(vfs_lookup("/after-import")->metadata.inode > 100000);
    saved.inode = UINT64_MAX;
    assert(vfs_set_metadata("/test", &saved));
    assert(vfs_register_directory("/after-wrap"));
    saved.inode = 0;assert(vfs_set_metadata("/test", &saved));
    for(uint64_t i=0;i<vfs_count();i++) {
        const struct vfs_node *a=vfs_node_at(i);assert(a && a->metadata.inode);
        for(uint64_t j=0;j<i;j++) assert(a->metadata.inode!=vfs_node_at(j)->metadata.inode);
    }
    /* Replacement publishes without allocating and keeps the source node/inode. */
    static char replacement_path[32]="/replace-source";
    assert(vfs_register_file(replacement_path,3,NULL,read_test));
    assert(vfs_register_file("/replace-target",3,NULL,read_test));
    const struct vfs_node *replacement=vfs_lookup(replacement_path);uint64_t replacement_inode=replacement->metadata.inode;
    uint64_t before_replace=vfs_count();fail_alloc=true;
    assert(!vfs_replace_file_path("/replace-source","/replace-target",replacement_path,2));
    assert(vfs_lookup("/replace-source")==replacement && vfs_count()==before_replace);
    assert(vfs_replace_file_path("/replace-source","/replace-target",replacement_path,sizeof(replacement_path)));
    assert(!vfs_lookup("/replace-source") && vfs_lookup("/replace-target")==replacement &&
        replacement->metadata.inode==replacement_inode && vfs_count()==before_replace-1);
    fail_alloc=false;
    /* Cross the previous 4096-node ceiling without moving referenced nodes. */
    static char names[6000][32];
    const struct vfs_node *retained=file;
    uint64_t old_count=vfs_count();
    for(unsigned i=0;i<6000;i++) {
        snprintf(names[i],sizeof(names[i]),"/scale/%u",i);
        assert(vfs_register_file(names[i],3,NULL,read_test));
    }
    assert(vfs_lookup("/test")==retained && vfs_count()==old_count+6000);
    check_path_index();
    for(uint64_t i=0;i<vfs_count();i++) assert(vfs_node_at(i) && vfs_node_at(i)->used);
    assert(!vfs_node_at(vfs_count()));
    /* A reader paused after entry 1 must still reach every later odd
     * entry when another thread removes earlier and intervening slots. */
    uint64_t cookie=0;
    const struct vfs_node *item;
    do { item=vfs_next_node(&cookie);assert(item); } while(strcmp(item->path,names[1]));
    for(unsigned i=0;i<6000;i+=2) assert(vfs_unregister_path(names[i]));
    for(unsigned i=3;i<6000;i+=2) {
        item=vfs_next_node(&cookie);
        assert(item && !strcmp(item->path,names[i]));
    }
    cookie=VFS_MAX_NODES;
    assert(!vfs_next_node(&cookie));
    check_path_index();
    for(unsigned i=0;i<6000;i+=2) assert(vfs_register_file(names[i],3,NULL,read_test));
    assert(vfs_lookup("/test")==retained);
    fail_alloc=true;assert(!vfs_reserve_nodes(vfs_free_nodes()));
    check_path_index();
    assert(vfs_lookup("/test")==retained && vfs_count()==old_count+6000);
    fail_alloc=false;assert(!vfs_reserve_nodes(UINT64_MAX));
    assert(vfs_unregister_prefix("/scale")==6000 && vfs_count()==old_count);
    check_path_index();
    assert(vfs_lookup("/test")==retained);
    assert(vfs_view_snapshot_ready());
    test_path_index();
    puts("vfs-path-index: PASS collisions, slot reuse, replacement, subtree moves, prefix retirement, callbacks, lookup fallbacks and reset");
    puts("vfs-time: PASS boot root/parent directories, conflicting paths, UTC create/read/write/change timestamps, explicit utime, imported metadata and unavailable-clock sentinel");
}
