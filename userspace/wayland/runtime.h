#ifndef SRVROS_WAYLAND_RUNTIME_H
#define SRVROS_WAYLAND_RUNTIME_H

#include <sys/types.h>

struct runtime {
    char path[224];
    int directory, lease;
};

int runtime_create(struct runtime *runtime);
int runtime_record(struct runtime *runtime, pid_t child);
int runtime_remove(struct runtime *runtime);

#endif
