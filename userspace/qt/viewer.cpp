// Raster PNG viewer for the Qt media profile.
#include "platform.h"
#include "document_identity.h"
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMenuBar>
#include <QMimeData>
#include <QScrollArea>
#include <QStatusBar>
#ifdef __SRVROS__
#include <srvros/desk_clipboard_formats.h>
#include <QSocketNotifier>
#include "../wayland/document_drop.h"
#else
#define DESK_CLIP_PAYLOAD (256u * 1024u)
#endif

class Viewer final : public QMainWindow {
    QLabel *canvas = new QLabel;
    QScrollArea *scroll = new QScrollArea;
    QListWidget *files = new QListWidget;
    QImage source;
    QString name;
    int zoom = 100;

    void render(int percent)
    {
        if (source.isNull()) return;
        QSize size = percent ? source.size() * (percent / 100.0)
                             : source.size().scaled(scroll->viewport()->size(), Qt::KeepAspectRatio);
        size = size.expandedTo(QSize(1, 1));
        if (size.width() > 8192 || size.height() > 8192 || qint64(size.width()) * size.height() > 4194304) {
            statusBar()->showMessage(tr("Zoom limit reached"));
            return;
        }
        zoom = percent;
        canvas->setPixmap(QPixmap::fromImage(source.scaled(size, Qt::IgnoreAspectRatio,
                                                           Qt::SmoothTransformation)));
        canvas->resize(size);
        QString scale = zoom ? QString::number(zoom) + "%" : tr("Fit");
        setWindowTitle(tr("%1 %2 — Image Viewer").arg(name, scale));
        statusBar()->showMessage(tr("%1 × %2 pixels   %3").arg(source.width()).arg(source.height()).arg(scale));
    }

    void decode(QIODevice *device, const QString &label)
    {
        QImageReader reader(device, "png");
        reader.setAutoDetectImageFormat(false);
        const auto size = reader.size();
        if (size.isEmpty() || size.width() > 8192 || size.height() > 8192 ||
            qint64(size.width()) * size.height() > 4194304) {
            statusBar()->showMessage(tr("Invalid or oversized PNG"));
            return;
        }
        QImage image = reader.read();
        if (image.isNull()) {
            statusBar()->showMessage(tr("Cannot decode PNG"));
            return;
        }
        source = std::move(image);
        name = label;
        render(100);
    }

    void open(const QString &path, desk_file_identity identity)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024) {
            statusBar()->showMessage(tr("Cannot open image or file exceeds 8 MiB"));
            return;
        }
        if (!matchesDocument(file, identity)) {
            statusBar()->showMessage(tr("The selected file changed. Select it again."));
            return;
        }
        decode(&file, QFileInfo(path).fileName());
    }

    void setFiles(const QStringList &paths, desk_file_identity identity = {},
                  const QList<desk_file_identity> &identities = {})
    {
        if (paths.isEmpty()) return;
        files->clear();
        for (qsizetype i = 0; i < paths.size(); ++i) {
            const auto &path = paths[i];
            if (!identities.isEmpty()) identity = identities.at(i);
            auto *item = new QListWidgetItem(QFileInfo(path).fileName(), files);
            item->setData(Qt::UserRole, path);
            item->setData(Qt::UserRole + 1, qulonglong(identity.device));
            item->setData(Qt::UserRole + 2, qulonglong(identity.inode));
        }
        files->setVisible(paths.size() > 1);
        files->setCurrentRow(0);
    }

    void copy()
    {
        if (source.isNull()) return;
        QBuffer buffer;
        if (!buffer.open(QIODevice::WriteOnly) || !source.save(&buffer, "PNG")
            || buffer.size() > DESK_CLIP_PAYLOAD) {
            statusBar()->showMessage(tr("Cannot copy PNG within the clipboard limit"));
            return;
        }
        auto *mime = new QMimeData;
        mime->setData("image/png", buffer.data());
        QApplication::clipboard()->setMimeData(mime);
    }

    void paste()
    {
        const auto *mime = QApplication::clipboard()->mimeData();
        QByteArray png = mime ? mime->data("image/png") : QByteArray();
        if (png.isEmpty() || png.size() > DESK_CLIP_PAYLOAD) {
            statusBar()->showMessage(tr("No supported PNG on the clipboard"));
            return;
        }
        QBuffer buffer(&png);
        buffer.open(QIODevice::ReadOnly);
        decode(&buffer, tr("Clipboard"));
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QMainWindow::resizeEvent(event);
        if (!zoom) render(0);
    }

public:
    explicit Viewer(const QStringList &paths, desk_file_identity identity)
    {
        resize(480, 320);
        setWindowTitle(tr("Image Viewer"));
        setCentralWidget(new QWidget);
        auto *layout = new QHBoxLayout(centralWidget());
        layout->setContentsMargins(0, 0, 0, 0);
        files->setMaximumWidth(150);
        files->hide();
        layout->addWidget(files);
        layout->addWidget(scroll);
        scroll->setAlignment(Qt::AlignCenter);
        scroll->setWidget(canvas);
        canvas->setText(tr("Open a PNG or paste an image"));
        canvas->adjustSize();
        connect(files, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
            if (item) open(item->data(Qt::UserRole).toString(),
                           {item->data(Qt::UserRole + 1).toULongLong(), item->data(Qt::UserRole + 2).toULongLong()});
        });
        auto *file = menuBar()->addMenu(tr("&File"));
        file->addAction(tr("&Open…"), QKeySequence::Open, this, [this] {
            QFileDialog dialog(this, tr("Open images"), QStringLiteral("/fat/tmp"), tr("PNG images (*.png)"));
            dialog.setFileMode(QFileDialog::ExistingFiles);
            if (dialog.exec() != QDialog::Accepted) return;
            const auto paths = dialog.selectedFiles();
            QList<desk_file_identity> identities;
#ifdef __SRVROS__
            DialogSelection selection;
            if (!selection.capture(dialog, paths, SRV_DOCUMENT_OPEN_MANY)) {
                statusBar()->showMessage(tr("Select the images again."));
                return;
            }
            for (qsizetype i = 0; i < paths.size(); ++i)
                identities.append(selection.checked.snapshots[i].identity);
#endif
            setFiles(paths, {}, identities);
        });
        file->addAction(tr("&Close"), QKeySequence::Close, this, &QWidget::close);
        auto *edit = menuBar()->addMenu(tr("&Edit"));
        edit->addAction(tr("&Copy"), QKeySequence::Copy, this, &Viewer::copy);
        edit->addAction(tr("&Paste"), QKeySequence::Paste, this, &Viewer::paste);
        auto *view = menuBar()->addMenu(tr("&View"));
        view->addAction(tr("Zoom &in"), QKeySequence::ZoomIn, this,
                        [this] { render(qMin(800, zoom ? zoom * 2 : 200)); });
        view->addAction(tr("Zoom &out"), QKeySequence::ZoomOut, this,
                        [this] { render(qMax(12, zoom ? zoom / 2 : 50)); });
        view->addAction(tr("&Actual size"), QKeySequence(Qt::CTRL | Qt::Key_1), this, [this] { render(100); });
        view->addAction(tr("&Fit"), QKeySequence(Qt::CTRL | Qt::Key_0), this, [this] { render(0); });
#ifdef __SRVROS__
        const int fd = editor_drop_fd();
        if (fd >= 0) {
            auto *watch = new QSocketNotifier(fd, QSocketNotifier::Read, this);
            connect(watch, &QSocketNotifier::activated, this, [this, watch, fd, drop = editor_drop{}]() mutable {
                int ready = editor_drop_read(&drop, fd);
                if (ready < 0) watch->setEnabled(false);
                if (ready == 1) setFiles({QString::fromUtf8(drop.document.path)}, drop.document.identity);
            });
        }
#endif
        setFiles(paths, identity);
    }
};

int main(int argc, char **argv)
{
    if (!prepareWayland()) return 1;
    QApplication app(argc, argv);
    desk_file_identity identity{};
    if (argc == 2 && desk_identity_parse(std::getenv(DESK_DOCUMENT_ID_ENV), &identity)) return 1;
    Viewer viewer(app.arguments().mid(1), identity);
    viewer.show();
    return app.exec();
}
