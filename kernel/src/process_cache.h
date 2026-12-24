#ifndef SRVROS_PROCESS_CACHE_H
#define SRVROS_PROCESS_CACHE_H
#include <srvros/process.h>

bool process_page_fault(uint64_t address,uint64_t error);
bool process_file_buffer(uint64_t start,uint64_t length);
bool process_file_prepare_buffer(uint64_t start,uint64_t length,bool write);
bool process_read_cached(uint64_t handle);
int64_t process_open_node(struct process *,const struct vfs_node *);
#endif
