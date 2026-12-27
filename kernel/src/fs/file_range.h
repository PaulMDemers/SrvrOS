#ifndef SRVROS_FILE_RANGE_H
#define SRVROS_FILE_RANGE_H
#include <srvros/vfs.h>

/* A sequential FAT cursor is a hint into the current extent chain. Reset on
 * truncation. The owning open content serializes access and pins the name. */
#define FILE_ANCHORS 256u
struct file_cursor {
    uint64_t index;
    uint32_t cluster, stride;
    uint32_t anchors[FILE_ANCHORS];
};
enum file_range_op { RANGE_READ, RANGE_WRITE, RANGE_SHRINK };
#if defined(SRVROS_PROCESS_HOST_TEST) && !defined(SRVROS_CACHE_HOST_TEST)
static inline bool exfat_range_supported(const struct vfs_node *n) { (void)n;return false; }
static inline uint64_t exfat_range_limit(const struct vfs_node *n) { (void)n;return 0; }
static inline int64_t exfat_range(const struct vfs_node *n,struct file_cursor *c,
    enum file_range_op op,uint64_t pos,void *data,uint64_t count) {
    (void)n;(void)c;(void)op;(void)pos;(void)data;(void)count;return -1;
}
#else
bool exfat_range_supported(const struct vfs_node *);
uint64_t exfat_range_limit(const struct vfs_node *);
int64_t exfat_range(const struct vfs_node *,struct file_cursor *,enum file_range_op,
    uint64_t pos,void *data,uint64_t count);
#endif
#endif
