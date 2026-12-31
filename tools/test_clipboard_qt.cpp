#ifdef __SRVROS__
#include "../userspace/qt/platform.h"
#endif
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QUrl>
#include <QTimer>
#include <QLineEdit>
#include <QBuffer>
#include <QImage>
#include <cstdio>

int main(int argc, char **argv) {
#ifdef __SRVROS__
    if (!prepareWayland()) return 1;
#endif
    QApplication app(argc, argv);
    QLineEdit window;
    window.setWindowTitle("Qt clipboard");
    window.resize(320, 200);
    window.show();
    QByteArray received;
    auto exchange = [&](bool copy) {
        QClipboard *board = app.clipboard();
        if (copy) {
            auto *data = new QMimeData;
            data->setText("café");
            data->setHtml("<b>café</b>");
            data->setUrls({QUrl("file:///fat/a%20b")});
#if defined(__SRVROS__) && defined(QT_NO_IMAGEFORMAT_PNG)
            // The base native profile has no PNG decoder. Return GTK's exact bytes.
            data->setData("image/png", received);
#else
            QImage image(2, 2, QImage::Format_RGB32);
            image.fill(0xff233445);
            image.setPixel(1, 1, 0xffabcdef);
            QBuffer png;
            if (!png.open(QIODevice::WriteOnly) || !image.save(&png, "PNG")) qFatal("PNG encode failed");
            data->setData("image/png", png.data());
            fprintf(stderr, "Qt encoded PNG\n");
#endif
            board->setMimeData(data);
        } else {
            auto *data = board->mimeData();
            if (!data || data->text() != "café" || data->html() != "<b>café</b>"
                || data->urls() != QList<QUrl>{QUrl("file:///fat/a%20b")}) qFatal("Bad clipboard data");
            received = data->data("image/png");
            if (!received.startsWith("\x89PNG") || received.size() < 40) qFatal("Missing PNG");
#ifndef QT_NO_IMAGEFORMAT_PNG
            auto image = QImage::fromData(received, "PNG");
            if (image.size()!=QSize(2,2) || image.pixel(0,0)!=0xff233445) qFatal("Bad PNG");
#endif
            fprintf(stderr, "Qt received all formats\n");
        }
    };
#ifdef __SRVROS__
    QObject::connect(&window, &QLineEdit::textEdited, [&](const QString &str) {
        const bool copy = str == "c";
        const bool paste = str == "p";
        window.clear();
        if (copy || paste) exchange(copy);
    });
#else
    QTimer::singleShot(650, [&] {
        if (window.text() != "é") qFatal("Expected extended layout text");
        exchange(QByteArray(argv[1]) == "copy");
    });
    QTimer::singleShot(1500, &app, &QApplication::quit);
#endif
    return app.exec();
}
