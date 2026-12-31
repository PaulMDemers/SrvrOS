#pragma once
#include "../../shared/include/srvros/document_identity.h"
#include <QtCore/QFile>
#include <sys/stat.h>
#include <cstdlib>

#ifdef __SRVROS__
#include <srvros/document_selection.h>
#include <QtWidgets/QFileDialog>
#include <QtCore/QVariant>

struct DialogSelection {
    srv_document_selection checked{};

    bool capture(const QFileDialog &dialog, const QStringList &paths, unsigned mode)
    {
        const auto bytes = dialog.property(SRV_DOCUMENT_SELECTION_KEY).toByteArray();
        if (bytes.size() != qsizetype(sizeof(checked))) return false;
        memcpy(&checked, bytes.constData(), sizeof(checked));
        if (paths.isEmpty() || paths.size() != checked.result.count) return false;
        for (qsizetype i = 0; i < paths.size(); ++i) {
            if (!srv_document_matches(&checked, mode, unsigned(i), paths[i].toUtf8().constData()))
                return false;
        }
        return true;
    }
};
#else
struct DialogSelection {};
#endif

static inline bool matchesDocument(QFile &file, desk_file_identity expected)
{
    if (!expected.device && !expected.inode) return true;
    struct stat st;
    return desk_identity_valid(expected) && file.handle() >= 0 &&
           !fstat(file.handle(), &st) && S_ISREG(st.st_mode) &&
           st.st_dev == expected.device && st.st_ino == expected.inode;
}
