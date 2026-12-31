#pragma once
#include "../../shared/include/srvros/document_identity.h"
#include <QtCore/QFile>
#include <sys/stat.h>
#include <cstdlib>

static inline bool matchesDocument(QFile &file, desk_file_identity expected)
{
    if (!expected.device && !expected.inode) return true;
    struct stat st;
    return desk_identity_valid(expected) && file.handle() >= 0 &&
           !fstat(file.handle(), &st) && S_ISREG(st.st_mode) &&
           st.st_dev == expected.device && st.st_ino == expected.inode;
}
