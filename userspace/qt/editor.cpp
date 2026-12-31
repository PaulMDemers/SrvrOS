// A small raster Qt editor for the private Wayland session.
#include "platform.h"
#include "document_identity.h"
#include "document_picker.h"
#ifdef __SRVROS__
#include "../wayland/document_drop.h"
#include <srvros/document_state.h>
#include <QtCore/QSocketNotifier>
#endif
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <QtGui/QCloseEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QTextCursor>
#include <QtGui/QTextDocument>
#include <QtWidgets/QApplication>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QStatusBar>

#if !QT_CONFIG(draganddrop)
// The reduced native Qt build has no QDrag. Keep a local text copy gesture
// in the editor until the platform plugin can initiate Wayland drags.
class EditorText final : public QPlainTextEdit {
public:
    using QPlainTextEdit::QPlainTextEdit;
private:
    QPoint origin;
    bool pending = false, dragging = false;
    int revision = 0;

    void cancelDrag()
    {
        pending = dragging = false;
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        cancelDrag();
        const auto selected = textCursor();
        origin = event->position().toPoint();
        const int pos = cursorForPosition(origin).position();
        if (event->button() == Qt::LeftButton && !event->modifiers() &&
            pos >= selected.selectionStart() && pos < selected.selectionEnd()) {
            pending = true;
            revision = document()->revision();
            event->accept();
            return;
        }
        QPlainTextEdit::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!pending) return QPlainTextEdit::mouseMoveEvent(event);
        dragging |= (event->position().toPoint() - origin).manhattanLength() >= QApplication::startDragDistance();
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!pending || event->button() != Qt::LeftButton) return QPlainTextEdit::mouseReleaseEvent(event);
        const QPoint point = event->position().toPoint();
        const bool copy = dragging;
        cancelDrag();
        event->accept();
        if (!viewport()->rect().contains(point) || document()->revision() != revision) return;
        QTextCursor target = cursorForPosition(point);
        if (copy) {
            const auto selected = textCursor();
            if (!selected.hasSelection() || (target.position() >= selected.selectionStart() &&
                                              target.position() <= selected.selectionEnd())) return;
            target.insertText(selected.selectedText());
        }
        setTextCursor(target);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (pending) {
            cancelDrag();
            if (event->key() == Qt::Key_Escape) { event->accept(); return; }
        }
        QPlainTextEdit::keyPressEvent(event);
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        cancelDrag();
        QPlainTextEdit::focusOutEvent(event);
    }
};
#else
using EditorText = QPlainTextEdit;
#endif

class Editor final : public QMainWindow {
#ifdef __SRVROS__
    editor_drop drop{};
    srv_document_state state{};
#endif
    static constexpr int maxBytes = 1024 * 1024;
    QPlainTextEdit *text = new EditorText(this);
    QLabel *position = new QLabel(this);
    QString path, search;
    bool crlf = false, bom = false;

    void updateTitle()
    {
        QString name = path.isEmpty() ? tr("Untitled") : QFileInfo(path).fileName();
        setWindowTitle((text->document()->isModified() ? QStringLiteral("*") : QString()) +
                       name + tr(" — Text Editor"));
    }

    void updatePosition()
    {
        auto cursor = text->textCursor();
        position->setText(tr("Ln %1   Col %2    UTF-8   ").arg(cursor.blockNumber() + 1)
                          .arg(cursor.positionInBlock() + 1));
    }

    QString askPath(bool saveAs, DialogSelection &selection)
    {
        QString name = chooseDocument(this, path, saveAs, selection);
        text->setFocus();
        return name;
    }

    bool save(bool saveAs = false)
    {
        DialogSelection selection;
        const bool choose = saveAs || path.isEmpty();
        QString name = choose ? askPath(true, selection) : path;
        if (name.isEmpty()) return false;
        name = QFileInfo(name).absoluteFilePath();
#ifdef __SRVROS__
        const bool replace = choose && selection.checked.snapshots[0].identity.device;
#else
        const bool replace = name != path && QFileInfo::exists(name);
#endif
        if (replace &&
            QMessageBox::question(this, tr("Replace file?"), tr("Replace the existing file?"),
                                  QMessageBox::Yes | QMessageBox::Cancel,
                                  QMessageBox::Cancel) != QMessageBox::Yes) return false;

        QByteArray data = text->toPlainText().toUtf8();
        if (crlf) data.replace("\n", "\r\n");
        if (bom) data.prepend("\xef\xbb\xbf");
        if (data.size() > maxBytes || data.contains('\0')) {
            QMessageBox::warning(this, tr("Cannot save"), tr("Use plain text up to 1 MiB without NUL bytes."));
            return false;
        }
#ifdef __SRVROS__
        if (srv_document_save(&state, name.toUtf8().constData(), choose ? &selection.checked : nullptr,
                              data.constData(), size_t(data.size()))) {
            QMessageBox::warning(this, tr("Cannot save"),
                tr("The file changed or could not be saved. Use Save As to keep your edits."));
            return false;
        }
#else
        {
            QSaveFile file(name);
            if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
                QMessageBox::warning(this, tr("Cannot save"), file.errorString());
                return false;
            }
        }
#endif
        path = name;
        text->document()->setModified(false);
        updateTitle();
        statusBar()->showMessage(tr("Saved"), 2500);
        return true;
    }

    bool mayReplace()
    {
        if (!text->document()->isModified()) return true;
        auto choice = QMessageBox::warning(this, tr("Unsaved changes"), tr("Save your changes?"),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        return choice == QMessageBox::Discard || (choice == QMessageBox::Save && save());
    }

    void load(bool fresh, QString name = {}, desk_file_identity expected = {})
    {
        if (!mayReplace()) return;
        QByteArray data;
        if (!fresh) {
            if (name.isEmpty()) {
                DialogSelection selection;
                name = askPath(false, selection);
#ifdef __SRVROS__
                expected = selection.checked.snapshots[0].identity;
#endif
            }
            if (name.isEmpty()) return;
            name = QFileInfo(name).absoluteFilePath();
            QFile file(name);
            if (!QFileInfo(name).isFile() || !file.open(QIODevice::ReadOnly)) {
                QMessageBox::warning(this, tr("Cannot open"), tr("Choose a readable file."));
                return;
            }
#ifdef __SRVROS__
            srv_document_snapshot before{};
            if (srv_document_begin_read(file.handle(), expected, &before)) {
#else
            if (!matchesDocument(file, expected)) {
#endif
                QMessageBox::warning(this, tr("Cannot open"), tr("The selected file changed. Select it again."));
                return;
            }
            data = file.read(maxBytes + 1);
            if (file.error() != QFileDevice::NoError || data.size() > maxBytes ||
                data.contains('\0') || !data.isValidUtf8()) {
                QMessageBox::warning(this, tr("Cannot open"), tr("Choose a UTF-8 text file up to 1 MiB."));
                return;
            }
#ifdef __SRVROS__
            if (srv_document_finish_read(&state, name.toUtf8().constData(), file.handle(), &before,
                                         data.constData(), size_t(data.size()))) {
                QMessageBox::warning(this, tr("Cannot open"), tr("Could not verify the file. Open it again."));
                return;
            }
#endif
        }
#ifdef __SRVROS__
        if (fresh) srv_document_reset(&state);
#endif
        path = name;
        bom = data.startsWith("\xef\xbb\xbf");
        crlf = data.contains("\r\n");
        text->setPlainText(QString::fromUtf8(data));
        text->document()->setModified(false);
        updateTitle();
        text->setFocus();
    }

    void find(bool prompt)
    {
        if (prompt || search.isEmpty()) {
            bool ok = false;
            QString query = QInputDialog::getText(this, tr("Find"), tr("Find text"),
                                                  QLineEdit::Normal, search, &ok);
            text->setFocus();
            if (!ok || query.isEmpty()) return;
            search = query;
        }
        if (text->find(search)) return;
        auto match = text->document()->find(search);
        if (!match.isNull()) text->setTextCursor(match);
        else statusBar()->showMessage(tr("No matches"), 3000);
    }

    void closeEvent(QCloseEvent *event) override
    {
        if (mayReplace()) event->accept();
        else event->ignore();
    }

public:
#ifdef __SRVROS__
    ~Editor() override { srv_document_reset(&state); }
#endif
    explicit Editor(const QString &document, desk_file_identity identity)
    {
        resize(640, 420);
        setCentralWidget(text);
        text->setPlaceholderText(tr("Start typing or open a text file…"));
        text->document()->setDocumentMargin(12);
        text->document()->setModified(false);
        QFont mono(QStringLiteral("DejaVu Sans Mono"));
        mono.setPixelSize(16);
        text->setFont(mono);
        text->setTabStopDistance(text->fontMetrics().horizontalAdvance(' ') * 4);
        statusBar()->setSizeGripEnabled(false);
        statusBar()->addPermanentWidget(position);
        connect(text, &QPlainTextEdit::cursorPositionChanged, this, &Editor::updatePosition);
        connect(text, &QPlainTextEdit::modificationChanged, this, &Editor::updateTitle);
        auto *file = menuBar()->addMenu(tr("&File"));
        file->addAction(tr("&New"), QKeySequence::New, this, [this] { load(true); });
        file->addAction(tr("&Open…"), QKeySequence::Open, this, [this] { load(false); });
        file->addAction(tr("&Save"), QKeySequence::Save, this, [this] { save(); });
        file->addAction(tr("Save &As…"), QKeySequence::SaveAs, this, [this] { save(true); });
        file->addSeparator();
        file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);
        auto *edit = menuBar()->addMenu(tr("&Edit"));
        edit->addAction(tr("&Undo"), QKeySequence::Undo, text, &QPlainTextEdit::undo);
        edit->addAction(tr("&Redo"), QKeySequence::Redo, text, &QPlainTextEdit::redo);
        edit->addSeparator();
        edit->addAction(tr("Cu&t"), QKeySequence::Cut, text, &QPlainTextEdit::cut);
        edit->addAction(tr("&Copy"), QKeySequence::Copy, text, &QPlainTextEdit::copy);
        edit->addAction(tr("&Paste"), QKeySequence::Paste, text, &QPlainTextEdit::paste);
        edit->addAction(tr("Select &All"), QKeySequence::SelectAll, text, &QPlainTextEdit::selectAll);
        edit->addSeparator();
        edit->addAction(tr("&Find…"), QKeySequence::Find, this, [this] { find(true); });
        edit->addAction(tr("Find &Next"), QKeySequence::FindNext, this, [this] { find(false); });
        auto *view = menuBar()->addMenu(tr("&View"));
        view->addAction(tr("&Full Screen"), QKeySequence(Qt::Key_F11), this, [this] {
            setWindowState(windowState() ^ Qt::WindowFullScreen);
        });
        updatePosition();
        updateTitle();
        text->setFocus();
#ifdef __SRVROS__
        const int sizes = editor_channel_fd(EDITOR_SIZE_ENV);
        if (sizes >= 0) {
            auto *watch = new QSocketNotifier(sizes, QSocketNotifier::Read, this);
            connect(watch, &QSocketNotifier::activated, this, [this, watch, sizes] {
                int size = editor_text_size(sizes);
                if (size < 0) watch->setEnabled(false);
                if (size <= 0 || size == text->font().pixelSize()) return;
                QFont font = QApplication::font();
                font.setPixelSize(size);
                QApplication::setFont(font);
                QFont mono = text->font();
                mono.setPixelSize(size);
                text->setFont(mono);
                text->setTabStopDistance(text->fontMetrics().horizontalAdvance(' ') * 4);
            });
        }
        const int fd = editor_drop_fd();
        if (fd >= 0) {
            auto *watch = new QSocketNotifier(fd, QSocketNotifier::Read, this);
            connect(watch, &QSocketNotifier::activated, this, [this, watch, fd] {
                int ready = editor_drop_read(&drop, fd);
                if (ready < 0) watch->setEnabled(false);
                if (ready == 1 && !QApplication::activeModalWidget() && !QApplication::activePopupWidget())
                    load(false, QString::fromUtf8(drop.document.path), drop.document.identity);
            });
        }
#endif
        // Present the parent before a failed open can create a modal dialog.
        if (!document.isEmpty())
            QTimer::singleShot(0, this, [this, document, identity] { load(false, document, identity); });
    }
};

int main(int argc, char **argv)
{
    if (!prepareWayland()) return 1;
    QApplication app(argc, argv);
    desk_file_identity identity{};
    if (argc == 2 && desk_identity_parse(std::getenv(DESK_DOCUMENT_ID_ENV), &identity)) return 1;
    Editor window(argc == 2 ? QString::fromUtf8(argv[1]) : QString(), identity);
    window.show();
    return app.exec();
}
