#include <srvros/console.h>
#include <srvros/initramfs.h>
#include <srvros/timer.h>
#include <srvros/vfs.h>
#include <srvros/heap.h>
#include <srvros/syscall_numbers.h>
#include <srvros/path_limits.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* CPU0 publication exclusion is separate from disk ownership. A writer can
 * yield inside a metadata/retire callback; the depth stays set until rollback
 * or publication finishes. Snapshot callers hold IF0 through proof and copy.
 * Writers also hold IF0 outside explicit backend service windows, preventing
 * a paused half-published node table from appearing quiescent. */
static uint64_t view_writers;
uint64_t vfs_view_write_begin(void) {
    uint64_t flags=0;
#ifndef SRVROS_EXFAT_HOST_TEST
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
#endif
    if(view_writers==UINT64_MAX)__builtin_trap();
    view_writers++;return flags;
}
void vfs_view_write_end(uint64_t flags) {
    if(!view_writers)__builtin_trap();
    view_writers--;
#ifndef SRVROS_EXFAT_HOST_TEST
    if(flags&(1ull<<9))__asm__ volatile ("sti" : : : "memory");
#else
    (void)flags;
#endif
}
bool vfs_view_snapshot_ready(void) { return !view_writers; }

/* Node addresses remain stable while capacity grows. Retain allocated blocks
 * until vfs_init: callers may still inspect an unregistered node's used flag. */
#define VFS_NODE_BLOCK 256
static struct vfs_node boot_nodes[VFS_NODE_BLOCK];
static struct vfs_node *node_blocks[VFS_MAX_NODES / VFS_NODE_BLOCK] = {boot_nodes};
static uint64_t node_capacity = VFS_NODE_BLOCK;
static uint64_t node_count;
/* Sorted slot IDs preserve enumeration order and make node_at constant-time. */
static uint32_t live_slots[VFS_MAX_NODES];
static struct vfs_node *node_slot(uint64_t i) {
    return &node_blocks[i / VFS_NODE_BLOCK][i % VFS_NODE_BLOCK];
}
static bool vfs_reserve_nodes_impl(uint64_t additional) {
    if(additional > VFS_MAX_NODES-node_count) return false;
    while(node_capacity-node_count < additional) {
        struct vfs_node *block=kcalloc(VFS_NODE_BLOCK,sizeof(*block));
        if(!block) return false;
        node_blocks[node_capacity/VFS_NODE_BLOCK]=block;
        node_capacity+=VFS_NODE_BLOCK;
    }
    return true;
}
static void publish_slot(uint64_t slot) {
    uint64_t at=node_count;
    while(at && live_slots[at-1]>slot) { live_slots[at]=live_slots[at-1];at--; }
    live_slots[at]=(uint32_t)slot;node_count++;
}
static void remove_slot(uint64_t slot) {
    for(uint64_t i=0;i<node_count;i++) if(live_slots[i]==slot) {
        for(uint64_t j=i+1;j<node_count;j++) live_slots[j-1]=live_slots[j];
        struct vfs_node *node=node_slot(slot);
        if(node->alias_next) {
            struct vfs_node *prev=node->alias_next;
            for(;;) {
                if(prev->metadata.nlink>1) prev->metadata.nlink--;
                if(prev->alias_next==node) break;
                prev=prev->alias_next;
            }
            prev->alias_next=prev==node->alias_next ? NULL : node->alias_next;
            node->alias_next=NULL;
        }
        node->used=false;node_count--;return;
    }
}
/* The boot archive has bounded paths and file count. Keep synthesized directory
 * names alive independently of the temporary prefix used while walking a path. */
#define VFS_BOOT_DIRECTORIES 256
#define VFS_BOOT_PATH 256
static char boot_directories[VFS_BOOT_DIRECTORIES][VFS_BOOT_PATH];
static unsigned boot_directory_count;
/* Boot images have no durable identities. Keep their generated IDs separate
 * from ordinary allocations while still checking every ID against live nodes. */
#define VFS_BOOT_INODE_BASE (UINT64_C(1) << 63)
static uint64_t next_inode = 1;
static uint64_t next_boot_inode = VFS_BOOT_INODE_BASE;
static vfs_metadata_changed_fn metadata_changed_callback;
static bool (*access_guard)(const char *path);
static vfs_links_fn follow_links;
static vfs_populate_fn populate_path;
void vfs_set_populator(vfs_populate_fn populate) { populate_path=populate; }
bool vfs_prepare_directory(const char *path) {
    return path && (!populate_path || populate_path(path,true));
}
static const char *(*stored_spelling)(const char *);
void vfs_set_spelling_resolver(const char *(*resolve)(const char *)) {
    stored_spelling=resolve;
}
static vfs_retire_fn retire_callback;
void vfs_set_retire_callback(vfs_retire_fn callback) { retire_callback = callback; }

static bool streq(const char *a, const char *b);

static uint64_t metadata_time(void) {
    int64_t now = timer_realtime_us();
    /* Zero denotes unknown before a valid RTC seed; uptime is not a date. */
    return now >= 0 ? (uint64_t)now / 1000000 : 0;
}

static bool starts_with(const char *text, const char *prefix) {
    uint64_t i = 0;
    if (text == NULL || prefix == NULL) {
        return false;
    }
    while (prefix[i] != '\0') {
        if (text[i] != prefix[i]) {
            return false;
        }
        i++;
    }
    return true;
}

static bool executable_default_path(const char *path) {
    static const char apps[] = "/fat/apps/";
    if (starts_with(path, apps)) {
        const char *name = path + sizeof(apps) - 1;
        const char *end = name;
        while (*end && *end != '/') end++;
        /* Release images have no POSIX mode bits in their exFAT entries.
         * Apply the bin convention only inside system bundle executable trees. */
        return end - name > 4 && starts_with(end - 4, ".app/Contents/bin/");
    }
    return starts_with(path, "/fat/bin/") ||
        streq(path, "/init") ||
        streq(path, "/sh") ||
        streq(path, "/ls") ||
        streq(path, "/echo");
}

/* Persisted metadata and freshly imported files share one live identity space.
 * Never let an imported ID alias another node (including a different mount).
 * The bounded node table guarantees a free nonzero ID even after wraparound. */
static bool inode_in_use(uint64_t inode, const struct vfs_node *self) {
    for (uint64_t i = 0; i < node_capacity; i++) {
        if (node_slot(i)->used && node_slot(i) != self && node_slot(i)->metadata.inode == inode) return true;
    }
    return false;
}

static uint64_t allocate_inode(bool boot_image) {
    uint64_t *next = boot_image ? &next_boot_inode : &next_inode;
    uint64_t inode;
    do {
        if (boot_image && *next < VFS_BOOT_INODE_BASE) *next = VFS_BOOT_INODE_BASE;
        if (!boot_image && (!*next || *next >= VFS_BOOT_INODE_BASE)) *next = 1;
        inode = (*next)++;
    } while (inode_in_use(inode, NULL));
    return inode;
}

static void observe_inode(uint64_t inode) {
    /* Full-width saved IDs remain valid. They need not move the ordinary
     * allocation cursor into the region used for generated boot-image IDs. */
    if (inode >= next_inode && inode < VFS_BOOT_INODE_BASE) next_inode = inode + 1;
}

static struct vfs_metadata import_metadata(const struct vfs_metadata *metadata,
    const struct vfs_node *self) {
    struct vfs_metadata result = *metadata;
    if (!result.inode || ((!self || self->metadata.inode!=result.inode) &&
        inode_in_use(result.inode,self))) result.inode=allocate_inode(false);
    observe_inode(result.inode);
    return result;
}

static struct vfs_metadata default_metadata(const char *path, enum vfs_node_type type, bool boot_image) {
    uint64_t now = metadata_time();
    uint64_t permissions = type == VFS_NODE_DIRECTORY ? 0755 : 0644;
    if (type == VFS_NODE_FILE && executable_default_path(path)) {
        permissions = 0755;
    }
    return (struct vfs_metadata) {
        .inode = allocate_inode(boot_image),
        .mode = (type == VFS_NODE_DIRECTORY ? VFS_MODE_IFDIR : VFS_MODE_IFREG) | permissions,
        .nlink = type == VFS_NODE_DIRECTORY ? 2 : 1,
        .uid = 0,
        .gid = 0,
        .atime = now,
        .mtime = now,
        .ctime = now,
    };
}

static struct vfs_node *mutable_lookup(const char *path) {
    for (uint64_t i = 0; i < node_capacity; i++) {
        if (node_slot(i)->used && streq(node_slot(i)->path, path)) {
            return node_slot(i);
        }
    }
    return NULL;
}

static bool streq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) {
            return false;
        }
        a++;
        b++;
    }

    return *a == *b;
}

static bool path_under_prefix(const char *path, const char *prefix) {
    if (path == NULL || prefix == NULL || prefix[0] == '\0') {
        return false;
    }

    if (prefix[0] == '/' && prefix[1] == '\0') return path[0] == '/';
    uint64_t i = 0;
    while (prefix[i] != '\0') {
        if (path[i] != prefix[i]) {
            return false;
        }
        i++;
    }
    return path[i] == '\0' || path[i] == '/';
}

static bool initramfs_read_all(const struct vfs_node *node, const uint8_t **data, uint64_t *size) {
    if (node == NULL || node->type != VFS_NODE_FILE || data == NULL || size == NULL) {
        return false;
    }

    const struct initramfs_file *file = node->private_data;
    *data = file->data;
    *size = file->size;
    return true;
}

bool vfs_register_file(const char *path, uint64_t size, const void *private_data, vfs_read_all_fn read_all) {
    return vfs_register_file_with_release(path, size, private_data, read_all, NULL);
}

bool vfs_register_directory(const char *path) {
    return vfs_register_directory_with_metadata(path, NULL);
}

static bool vfs_register_directory_with_metadata_impl(const char *path,
    const struct vfs_metadata *metadata, bool boot_image) {
    if (path == NULL) {
        return false;
    }

    for (uint64_t i = 0; i < node_capacity; i++) {
        if (node_slot(i)->used && streq(node_slot(i)->path, path)) {
            if (metadata != NULL) {
                node_slot(i)->metadata = import_metadata(metadata, node_slot(i));
            }
            return true;
        }
    }

    if (!vfs_reserve_nodes(1)) {
        return false;
    }

    for (uint64_t i = 0; i < node_capacity; i++) {
        if (!node_slot(i)->used) {
            (*node_slot(i)) = (struct vfs_node) {
                .used = true,
                .path = path,
                .type = VFS_NODE_DIRECTORY,
                .size = 0,
                .metadata = metadata != NULL ? import_metadata(metadata, NULL) : default_metadata(path, VFS_NODE_DIRECTORY, boot_image),
                .private_data = NULL,
                .read_all = NULL,
                .release_data = NULL,
            };
            publish_slot(i);
            return true;
        }
    }
    return false;
}

bool vfs_register_file_with_release(const char *path,
    uint64_t size,
    const void *private_data,
    vfs_read_all_fn read_all,
    vfs_release_data_fn release_data) {
    return vfs_register_file_with_metadata(path, size, private_data, read_all, release_data, NULL);
}

static bool vfs_register_file_with_metadata_impl(const char *path,
    uint64_t size,
    const void *private_data,
    vfs_read_all_fn read_all,
    vfs_release_data_fn release_data,
    const struct vfs_metadata *metadata, bool boot_image, bool link) {
    if (path == NULL || (!link && read_all == NULL)) {
        return false;
    }

    struct vfs_node *existing = mutable_lookup(path);
    if (existing != NULL) {
        if (link || existing->immutable || existing->type != VFS_NODE_FILE) {
            return false;
        }
        existing->size = size;
        existing->private_data = private_data;
        existing->read_all = read_all;
        existing->release_data = release_data;
        if (metadata != NULL) {
            existing->metadata = import_metadata(metadata, existing);
        }
        return true;
    }

    if (!vfs_reserve_nodes(1)) {
        return false;
    }

    for (uint64_t i = 0; i < node_capacity; i++) {
        if (!node_slot(i)->used) {
            (*node_slot(i)) = (struct vfs_node) {
                .used = true,
                .path = path,
                .type = link?VFS_NODE_SYMLINK:VFS_NODE_FILE,
                .immutable = link,
                .size = size,
                .metadata = metadata != NULL ? import_metadata(metadata, NULL) : default_metadata(path, VFS_NODE_FILE, boot_image),
                .private_data = private_data,
                .read_all = read_all,
                .release_data = release_data,
            };
            publish_slot(i);
            return true;
        }
    }
    return false;
}

static bool boot_parents(const char *path) {
    if(path == NULL || path[0] != '/' || !path[1]) return false;
    char prefix[VFS_BOOT_PATH];unsigned length=0;
    while(path[length]) {
        if(length+1>=sizeof(prefix)) return false;
        prefix[length]=path[length];length++;
    }
    prefix[length]=0;
    unsigned component=1;
    for(unsigned i=1;i<=length;i++) if(!prefix[i] || prefix[i]=='/') {
        unsigned count=i-component;
        if(!count || (count==1 && prefix[component]=='.') ||
           (count==2 && prefix[component]=='.' && prefix[component+1]=='.')) return false;
        component=i+1;
    }
    for(unsigned i=1;i<length;i++) {
        if(prefix[i]!='/') continue;
        if(prefix[i-1]=='/' || i+1==length) return false;
        prefix[i]=0;
        const struct vfs_node *node=vfs_lookup(prefix);
        if(node && node->type!=VFS_NODE_DIRECTORY) return false;
        if(!node) {
            if(boot_directory_count==VFS_BOOT_DIRECTORIES) return false;
            char *name=boot_directories[boot_directory_count];
            for(unsigned j=0;j<=i;j++) name[j]=prefix[j];
            if(!vfs_register_boot_directory(name)) return false;
            boot_directory_count++;
        }
        prefix[i]='/';
    }
    const struct vfs_node *existing=vfs_lookup(path);
    return !existing || existing->type==VFS_NODE_FILE;
}

static void vfs_init_impl(void) {
    if (retire_callback) retire_callback("/", true);
    retire_callback = NULL;
    node_count = 0;
    next_inode = 1;
    next_boot_inode = VFS_BOOT_INODE_BASE;
    boot_directory_count = 0;
    metadata_changed_callback = NULL;
    access_guard = NULL;
    stored_spelling = NULL;
    populate_path = NULL;
    follow_links = NULL;
    for(uint64_t i=1;i<node_capacity/VFS_NODE_BLOCK;i++) {
        kfree(node_blocks[i]);node_blocks[i]=NULL;
    }
    node_capacity=VFS_NODE_BLOCK;
    for(uint64_t i=0;i<VFS_NODE_BLOCK;i++) boot_nodes[i].used=false;

    (void)vfs_register_directory("/");
    uint64_t skipped=0;
    for (uint64_t i = 0; i < initramfs_file_count() && node_count < VFS_MAX_NODES; i++) {
        const struct initramfs_file *file = initramfs_file_at(i);
        if(!file || !boot_parents(file->path)) { skipped++;continue; }
        struct vfs_metadata metadata=default_metadata(file->path,VFS_NODE_FILE,true);
        metadata.mode=VFS_MODE_IFREG|file->mode;
        if(!vfs_register_file_with_metadata(file->path,file->size,file,initramfs_read_all,NULL,&metadata)) skipped++;
    }

    console_printf("vfs: mounted initramfs nodes=%u skipped=%u\n", node_count, skipped);
}

uint64_t vfs_count(void) {
    return node_count;
}

uint64_t vfs_free_nodes(void) {
    return VFS_MAX_NODES - node_count;
}

const struct vfs_node *vfs_node_at(uint64_t index) {
    return index < node_count ? node_slot(live_slots[index]) : NULL;
}

const struct vfs_node *vfs_next_node(uint64_t *slot) {
    uint64_t next=*slot;
    if(next>=node_capacity) return NULL;
    if(!node_slot(next)->used) {
        /* Unregister compacts live_slots, even for a different directory.
         * Skip holes without scanning the high-water mark on every EOF. */
        uint64_t lo=0,hi=node_count;
        while(lo<hi) {
            uint64_t mid=lo+(hi-lo)/2;
            if(live_slots[mid]<next) lo=mid+1;
            else hi=mid;
        }
        if(lo==node_count) return NULL;
        next=live_slots[lo];
    }
    *slot=next+1;
    return node_slot(next);
}

void vfs_set_link_resolver(vfs_links_fn resolve) { follow_links=resolve; }
const char *vfs_follow_links(const char *path) {
    const char *target=path && follow_links?follow_links(path,true):path;
    return target && *target?target:NULL;
}
const struct vfs_node *vfs_link_node(const char *path) {
    const struct vfs_node *node=path?mutable_lookup(path):NULL;
    return node && node->type==VFS_NODE_SYMLINK?node:NULL;
}
const struct vfs_node *vfs_lookup(const char *path) {
    if(!path) return NULL;
    const struct vfs_node *node=mutable_lookup(path);
    if(!node || node->type==VFS_NODE_SYMLINK) {
        const char *target=vfs_follow_links(path);
        if(!target) return NULL;
        if(target!=path) node=mutable_lookup(target);
        if(node && node->type==VFS_NODE_SYMLINK) return NULL;
    }
    if(!node && populate_path && populate_path(path,false)) node=mutable_lookup(path);
    if(node || !stored_spelling) return node;
    const char *name=stored_spelling(path);
    return name?mutable_lookup(name):NULL;
}

/* Caller holds namespace admission for the entire check and ensuing operation. */
static int64_t check_access(const char *path, uint64_t uid, uint64_t gid,
    unsigned access, bool parent) {
    if (!path || path[0] != '/' || (access & ~7u)) return SRV_ERR_INVAL;
    char prefix[SRV_PATH_MAX];
    uint64_t len=0;
    while (path[len]) {
        if (len+1 >= sizeof(prefix)) return SRV_ERR_INVAL;
        prefix[len]=path[len]; len++;
    }
    prefix[len]='\0';
    if (!len || (len>1 && prefix[len-1]=='/')) return SRV_ERR_INVAL;
    for (uint64_t i=1;i<len;i++) {
        if ((prefix[i]=='/' && prefix[i-1]=='/') ||
            (prefix[i]=='.' && (i==1 || prefix[i-1]=='/') &&
             (prefix[i+1]=='/' || prefix[i+1]=='\0' ||
              (prefix[i+1]=='.' && (prefix[i+2]=='/' || prefix[i+2]=='\0')))))
            return SRV_ERR_INVAL;
    }
    if(uid && access_guard && !access_guard(path)) return SRV_ERR_ACCES;
    if (parent && len>1) {
        while (len>1 && prefix[len-1]!='/') len--;
        len = len>1 ? len-1 : 1;
        prefix[len]='\0';
    }
    for (uint64_t end=1;;) {
        char saved=prefix[end]; prefix[end]='\0';
        const struct vfs_node *node=vfs_lookup(prefix);
        prefix[end]=saved;
        if (!node) return SRV_ERR_NOENT;
        bool leaf=end==len;
        if ((!leaf || parent) && node->type!=VFS_NODE_DIRECTORY) return SRV_ERR_NOTDIR;
        unsigned requested=leaf ? access : 1u;
        unsigned shift=uid==node->metadata.uid ? 6 : gid==node->metadata.gid ? 3 : 0;
        if (uid && (((node->metadata.mode >> shift) & requested) != requested)) return SRV_ERR_ACCES;
        if (leaf) return 0;
        end++;
        while (end<len && prefix[end]!='/') end++;
    }
}
int64_t vfs_check_access(const char *path,uint64_t uid,uint64_t gid,unsigned access) {
    return check_access(path,uid,gid,access,false);
}
int64_t vfs_check_parent_access(const char *path,uint64_t uid,uint64_t gid,unsigned access) {
    return check_access(path,uid,gid,access,true);
}

static void vfs_note_read_impl(const struct vfs_node *node) {
    if(node && node->used)((struct vfs_node *)node)->metadata.atime=metadata_time();
}

bool vfs_read_all(const struct vfs_node *node, const uint8_t **data, uint64_t *size) {
    if (node == NULL || !node->used || node->type != VFS_NODE_FILE || node->read_all == NULL) {
        return false;
    }

    bool ok = node->read_all(node, data, size);
    if (ok) {
        vfs_note_read(node);
    }
    return ok;
}

void vfs_release_data(const struct vfs_node *node, const uint8_t *data) {
    if (node != NULL && data != NULL && node->release_data != NULL) {
        node->release_data(node, data);
    }
}

void vfs_set_metadata_changed_callback(vfs_metadata_changed_fn callback) {
    metadata_changed_callback = callback;
}

void vfs_set_access_guard(bool (*guard)(const char *path)) {
    access_guard=guard;
}

static bool notify_metadata_changed(const struct vfs_node *node) {
    return metadata_changed_callback == NULL || node == NULL ||
        metadata_changed_callback(node->path, &node->metadata);
}

static bool vfs_update_file_size_impl(const char *path, uint64_t size) {
    struct vfs_node *node = mutable_lookup(path);
    if (node == NULL || node->immutable) {
        return false;
    }

    node->size = size;
    node->metadata.mtime = metadata_time();
    node->metadata.ctime = node->metadata.mtime;
    return notify_metadata_changed(node);
}

bool vfs_stat(const char *path, struct vfs_metadata *metadata_out, uint64_t *size_out, uint64_t *type_out) {
    const struct vfs_node *node = vfs_lookup(path);
    if (node == NULL) {
        return false;
    }
    if (metadata_out != NULL) {
        *metadata_out = node->metadata;
    }
    if (size_out != NULL) {
        *size_out = node->size;
    }
    if (type_out != NULL) {
        *type_out = (uint64_t)node->type;
    }
    return true;
}

static bool vfs_set_metadata_impl(const char *path, const struct vfs_metadata *metadata) {
    struct vfs_node *node = mutable_lookup(path);
    if (node == NULL || node->immutable || metadata == NULL) {
        return false;
    }
    node->metadata = import_metadata(metadata, node);
    return true;
}

/* Restore an immutable sidecar batch. Ordinary import_metadata cannot distinguish
 * another same-mount provisional ID from a permanent outside identity. */
bool vfs_restore_metadata(const char *prefix,
    const struct vfs_metadata_restore *entries, uint64_t count) {
    if (!prefix || prefix[0] != '/' || !prefix[1] ||
        (count && !entries) || count > node_count) return false;
    const struct vfs_node *root = vfs_lookup(prefix);
    if (!root || root->type != VFS_NODE_DIRECTORY) return false;
    uintptr_t begin = (uintptr_t)entries;
    if (count > (UINTPTR_MAX - begin) / sizeof(*entries)) return false;
    uintptr_t end = begin + count * sizeof(*entries);
    for (uint64_t i = 0; i < node_count; i++) {
        const struct vfs_node *n = vfs_node_at(i);
        uintptr_t address = (uintptr_t)n;
        if (count && begin < address + sizeof(*n) && address < end) return false;
    }
    for (uint64_t i = 0; i < count; i++) {
        const struct vfs_node *target = entries[i].node;
        bool found = false;
        for (uint64_t j = 0; j < node_count; j++)
            if (vfs_node_at(j) == target) { found = true; break; }
        if (!found || !path_under_prefix(target->path, prefix) ||
            !entries[i].metadata.inode || (entries[i].metadata.mode & ~0177777ull) ||
            entries[i].metadata.nlink != (target->type == VFS_NODE_DIRECTORY ? 2u : 1u) ||
            (entries[i].metadata.mode & VFS_MODE_IFMT) !=
                (target->type == VFS_NODE_DIRECTORY ? VFS_MODE_IFDIR : VFS_MODE_IFREG))
            return false;
        for (uint64_t j = 0; j < i; j++)
            if (entries[j].node == target ||
                entries[j].metadata.inode == entries[i].metadata.inode) return false;
        for (uint64_t j = 0; j < node_count; j++) {
            const struct vfs_node *n = vfs_node_at(j);
            if (n->metadata.inode == entries[i].metadata.inode &&
                !path_under_prefix(n->path, prefix)) return false;
        }
    }
    /* Validation established a permutation/displacement inside this unpublished
     * subtree. No allocation, callback or fallible operation follows. */
    for (uint64_t i = 0; i < count; i++) {
        struct vfs_node *target = (struct vfs_node *)entries[i].node;
        uint64_t wanted = entries[i].metadata.inode;
        for (uint64_t j = 0; j < node_count; j++) {
            struct vfs_node *n = node_slot(live_slots[j]);
            if (n != target && n->metadata.inode == wanted) {
                n->metadata.inode = target->metadata.inode;
                break;
            }
        }
        target->metadata = entries[i].metadata;
        observe_inode(wanted);
    }
    return true;
}

static bool vfs_chmod_impl(const char *path, uint64_t mode) {
    struct vfs_node *node = mutable_lookup(path);
    if (node == NULL) {
        return false;
    }
    struct vfs_metadata before = node->metadata;
    node->metadata.mode = (node->metadata.mode & VFS_MODE_IFMT) | (mode & 07777);
    node->metadata.ctime = metadata_time();
    if (notify_metadata_changed(node)) return true;
    /* Restore live state only: a backend failure may have changed media and
     * the backend owns quarantine rather than promising a durable rollback. */
    node->metadata = before;
    return false;
}

static bool vfs_chown_impl(const char *path, uint64_t uid, uint64_t gid) {
    struct vfs_node *node=mutable_lookup(path);
    if (!node) return false;
    struct vfs_metadata before=node->metadata;
    node->metadata.uid=uid; node->metadata.gid=gid; node->metadata.ctime=metadata_time();
    if (notify_metadata_changed(node)) return true;
    node->metadata=before; return false;
}

void vfs_metadata_utime(struct vfs_metadata *metadata,uint64_t atime,uint64_t mtime) {
    if(atime==SRV_TIME_OMIT && mtime==SRV_TIME_OMIT) return;
    uint64_t now=metadata_time();
    if(atime!=SRV_TIME_OMIT) metadata->atime=atime==SRV_TIME_NOW?now:atime;
    if(mtime!=SRV_TIME_OMIT) metadata->mtime=mtime==SRV_TIME_NOW?now:mtime;
    metadata->ctime=now;
}
static bool vfs_utime_impl(const char *path, uint64_t atime, uint64_t mtime) {
    struct vfs_node *node = mutable_lookup(path);
    if (node == NULL) {
        return false;
    }
    if(atime==SRV_TIME_OMIT && mtime==SRV_TIME_OMIT) return true;
    struct vfs_metadata before = node->metadata;
    vfs_metadata_utime(&node->metadata,atime,mtime);
    if (notify_metadata_changed(node)) return true;
    node->metadata = before;
    return false;
}

static bool vfs_replace_file_path_impl(const char *old_path, const char *new_path,
    char *storage, uint64_t capacity) {
    if(!old_path || !new_path || !storage || !capacity) return false;
    struct vfs_node *source=mutable_lookup(old_path), *target=mutable_lookup(new_path);
    if(!source || !target || source==target || source->type!=VFS_NODE_FILE ||
        target->type!=VFS_NODE_FILE) return false;
    uint64_t length=0;while(length<capacity && new_path[length]) length++;
    if(length==capacity) return false;
    if(!vfs_unregister_path(new_path)) return false;
    for(uint64_t i=0;i<=length;i++) storage[i]=new_path[i];
    source->path=storage;
    source->metadata.ctime=metadata_time();
    return true;
}

static bool vfs_unregister_path_impl(const char *path) {
    if (path == NULL) {
        return false;
    }

    for (uint64_t i = 0; i < node_capacity; i++) {
        if (node_slot(i)->used && streq(node_slot(i)->path, path)) {
            if (retire_callback) retire_callback(path, false);
            remove_slot(i);
            return true;
        }
    }
    return false;
}

static uint64_t vfs_unregister_prefix_impl(const char *prefix) {
    if (!prefix) return 0;
    /* Notify only if something will actually retire. */
    if (retire_callback) {
        for (uint64_t i=0;i<node_count;i++) {
            if (path_under_prefix(node_slot(live_slots[i])->path,prefix)) {
                retire_callback(prefix, true); break;
            }
        }
    }
    uint64_t kept=0,old=node_count;
    for(uint64_t i=0;i<old;i++) {
        struct vfs_node *node=node_slot(live_slots[i]);
        if(path_under_prefix(node->path,prefix)) node->used=false;
        else live_slots[kept++]=live_slots[i];
    }
    node_count=kept;
    return old-kept;
}

bool vfs_reserve_nodes(uint64_t additional) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_reserve_nodes_impl(additional);
    vfs_view_write_end(flags);return result;
}

bool vfs_register_directory_with_metadata(const char *path, const struct vfs_metadata *metadata) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_register_directory_with_metadata_impl(path,metadata,false);
    vfs_view_write_end(flags);return result;
}

bool vfs_register_file_with_metadata(const char *path, uint64_t size, const void *private_data, vfs_read_all_fn read_all, vfs_release_data_fn release_data, const struct vfs_metadata *metadata) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_register_file_with_metadata_impl(path,size,private_data,read_all,release_data,metadata,false,false);
    vfs_view_write_end(flags);return result;
}

bool vfs_bind_file_alias(const char *path,const char *existing,uint64_t links) {
    uint64_t flags=vfs_view_write_begin();
    struct vfs_node *node=mutable_lookup(path),*source=mutable_lookup(existing);
    bool ok=node && source && node!=source && !node->alias_next && links>=2 &&
        node->type==source->type && (node->type==VFS_NODE_FILE || node->type==VFS_NODE_SYMLINK) &&
        node->immutable==source->immutable && node->read_all==source->read_all;
    if(ok) {
        node->metadata.inode=source->metadata.inode;
        node->metadata.nlink=links;
        node->alias_next=source->alias_next?source->alias_next:source;
        source->alias_next=node;
        for(struct vfs_node *a=node->alias_next;a!=node;a=a->alias_next) a->metadata.nlink=links;
    }
    vfs_view_write_end(flags);
    return ok;
}

static bool null_read_all(const struct vfs_node *node, const uint8_t **data, uint64_t *size) {
    (void)node;
    *data = NULL;
    *size = 0;
    return true;
}

/* Register at boot, outside the initramfs. No writable backing file is
 * needed, and reads, redirections and stat all resolve the same node. */
bool vfs_register_null_device(void) {
    if (!vfs_register_directory("/dev")) return false;
    uint64_t flags = vfs_view_write_begin();
    struct vfs_metadata metadata = {.mode = VFS_MODE_IFCHR | 0666, .nlink = 1};
    bool ok = !mutable_lookup("/dev/null") && vfs_register_file_with_metadata_impl(
        "/dev/null", 0, NULL, null_read_all, NULL, &metadata, false, false);
    if (ok) mutable_lookup("/dev/null")->immutable = true;
    vfs_view_write_end(flags);
    return ok;
}

bool vfs_register_readonly_file(const char *path,uint64_t size,const void *private_data,
    vfs_read_all_fn read_all,vfs_release_data_fn release_data) {
    uint64_t flags=vfs_view_write_begin();
    struct vfs_metadata metadata={.mode=VFS_MODE_IFREG|0444,.nlink=1};
    bool ok=path && !mutable_lookup(path) && vfs_register_file_with_metadata_impl(
        path,size,private_data,read_all,release_data,&metadata,false,false);
    if(ok) mutable_lookup(path)->immutable=true;
    vfs_view_write_end(flags);
    return ok;
}

bool vfs_register_readonly_symlink(const char *path,const char *target,uint64_t size) {
    const struct vfs_metadata metadata={.mode=VFS_MODE_IFLNK|0777,.nlink=1};
    uint64_t flags=vfs_view_write_begin();
    bool ok=target && size && vfs_register_file_with_metadata_impl(
        path,size,target,NULL,NULL,&metadata,false,true);
    vfs_view_write_end(flags);
    return ok;
}

bool vfs_register_boot_directory(const char *path) {
    uint64_t flags = vfs_view_write_begin();
    bool result = vfs_register_directory_with_metadata_impl(path, NULL, true);
    vfs_view_write_end(flags);
    return result;
}

bool vfs_register_boot_file(const char *path, uint64_t size, const void *private_data,
    vfs_read_all_fn read_all, vfs_release_data_fn release_data) {
    uint64_t flags = vfs_view_write_begin();
    bool result = vfs_register_file_with_metadata_impl(path, size, private_data, read_all,
        release_data, NULL, true,false);
    vfs_view_write_end(flags);
    return result;
}

void vfs_init(void) {
    uint64_t flags=vfs_view_write_begin();
    vfs_init_impl();
    vfs_view_write_end(flags);
}

void vfs_note_read(const struct vfs_node *node) {
    uint64_t flags=vfs_view_write_begin();
    vfs_note_read_impl(node);
    vfs_view_write_end(flags);
}

bool vfs_update_file_size(const char *path, uint64_t size) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_update_file_size_impl(path,size);
    vfs_view_write_end(flags);return result;
}

bool vfs_set_metadata(const char *path, const struct vfs_metadata *metadata) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_set_metadata_impl(path,metadata);
    vfs_view_write_end(flags);return result;
}

bool vfs_chown(const char *path,uint64_t uid,uint64_t gid) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_chown_impl(path,uid,gid);
    vfs_view_write_end(flags); return result;
}
bool vfs_chmod(const char *path, uint64_t mode) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_chmod_impl(path,mode);
    vfs_view_write_end(flags);return result;
}

bool vfs_utime(const char *path, uint64_t atime, uint64_t mtime) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_utime_impl(path,atime,mtime);
    vfs_view_write_end(flags);return result;
}

bool vfs_replace_file_path(const char *old_path, const char *new_path, char *storage, uint64_t capacity) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_replace_file_path_impl(old_path,new_path,storage,capacity);
    vfs_view_write_end(flags);return result;
}

bool vfs_unregister_path(const char *path) {
    uint64_t flags=vfs_view_write_begin();
    bool result=vfs_unregister_path_impl(path);
    vfs_view_write_end(flags);return result;
}

uint64_t vfs_unregister_prefix(const char *prefix) {
    uint64_t flags=vfs_view_write_begin();
    uint64_t result=vfs_unregister_prefix_impl(prefix);
    vfs_view_write_end(flags);return result;
}
