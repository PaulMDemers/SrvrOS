/* Keep XZ Embedded's userspace configuration, mapping only the dictionary. */
#include <userspace/xz_config.h>

void *unpack_map(size_t size);
void unpack_unmap(void *ptr);
#undef vmalloc
#undef vfree
#define vmalloc(size) unpack_map(size)
#define vfree(ptr) unpack_unmap(ptr)
