#pragma once
#include "document_identity.h"
#ifdef __SRVROS__
namespace {
QString chooseDocument(QWidget *parent, const QString &current, bool save, DialogSelection &selection)
{
    const QString initial = current.isEmpty() ? QStringLiteral("/fat/tmp") : current;
    QFileDialog dialog(parent, {}, initial);
    dialog.setFileMode(save ? QFileDialog::AnyFile : QFileDialog::ExistingFile);
    dialog.setAcceptMode(save ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
    dialog.setOption(QFileDialog::DontConfirmOverwrite, save);
    // The public constructor initializes the directory only.
    if (!current.isEmpty()) dialog.selectFile(current);
    if (dialog.exec() != QDialog::Accepted) return {};
    const QStringList paths = dialog.selectedFiles();
    if (!selection.capture(dialog, paths, save ? SRV_DOCUMENT_SAVE_AS : SRV_DOCUMENT_OPEN))
        return {};
    return paths.first();
}
}
#else
#include "../wayland/document_picker.h"
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QStringListModel>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

namespace {
struct PickerEntries {
    QString folder;
    QStringList names;
};

void appendEntry(void *context, const char *entry)
{
    auto &items = *static_cast<PickerEntries *>(context);
    const QByteArray bytes(entry);
    if (!bytes.isValidUtf8()) return;
    QString name = QString::fromUtf8(bytes);
    if (QFileInfo(QDir(items.folder), name).isDir()) name += '/';
    items.names.append(name);
}

QString chooseDocument(QWidget *parent, const QString &current, bool save, DialogSelection &)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(save ? QObject::tr("Save As") : QObject::tr("Open"));
    dialog.resize(420, 240);
    QVBoxLayout layout(&dialog);
    QHBoxLayout row;
    QPushButton up(QObject::tr("&Up"));
    up.setAutoDefault(false);
    QLabel location;
    location.setTextFormat(Qt::PlainText);
    location.setMinimumWidth(0);
    location.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row.addWidget(&up);
    row.addWidget(&location, 1);
    layout.addLayout(&row);
    QStringListModel entries;
    QListView list;
    list.setModel(&entries);
    list.setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout.addWidget(&list, 1);
    QLineEdit name;
    name.setPlaceholderText(QObject::tr("File name or /fat/path"));
    layout.addWidget(&name);
    const auto submit = save ? QDialogButtonBox::Save : QDialogButtonBox::Open;
    QDialogButtonBox buttons(submit | QDialogButtonBox::Cancel);
    buttons.button(submit)->setDefault(true);
    layout.addWidget(&buttons);

    QString folder, result;
    auto browse = [&](const QString &dir) {
        PickerEntries items{dir, {}};
        if (picker_list(dir.toUtf8().constData(), &items, appendEntry)) {
            location.setText(QObject::tr("Cannot read this folder"));
            return;
        }
        folder = dir;
        items.names.sort();
        entries.setStringList(items.names);
        location.setText(location.fontMetrics().elidedText(dir, Qt::ElideLeft, 315));
        up.setEnabled(folder != QStringLiteral(PICKER_ROOT));
        name.clear();
        name.setFocus();
    };
    auto accept = [&] {
        if (name.text().isEmpty()) return;
        QString path = QDir::cleanPath(QDir(folder).absoluteFilePath(name.text()));
        if (!picker_location(path.toUtf8().constData())) {
            location.setText(QObject::tr("Choose a location on /fat."));
        } else if (QFileInfo(path).isDir()) {
            browse(path);
        } else {
            result = path;
            dialog.accept();
        }
    };
    QObject::connect(&up, &QPushButton::clicked, [&] { browse(QFileInfo(folder).absolutePath()); });
    QObject::connect(&list, &QListView::clicked, [&](const QModelIndex &index) {
        name.setText(index.data().toString());
    });
    QObject::connect(&list, &QListView::activated, [&](const QModelIndex &index) {
        name.setText(index.data().toString());
        accept();
    });
    QObject::connect(&buttons, &QDialogButtonBox::accepted, accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    browse(current.isEmpty() ? QDir(PICKER_START).absolutePath() : QFileInfo(current).absolutePath());
    if (folder.isEmpty()) browse(QStringLiteral(PICKER_ROOT));
    if (save && !current.isEmpty()) {
        name.setText(QFileInfo(current).fileName());
        name.selectAll();
    }
    name.setFocus();
    return dialog.exec() == QDialog::Accepted ? result : QString();
}
}
#endif
