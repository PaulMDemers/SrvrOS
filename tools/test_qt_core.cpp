// Exercise the Unix event loop primitives used by the Wayland platform plugin.
#include <QtCore/QCoreApplication>
#include <QtCore/QSocketNotifier>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

class Writer final : public QThread
{
public:
    Writer(int fd, const QByteArray &message) : fd(fd), message(message) {}

    bool sent = false;

private:
    void run() override
    {
        sent = write(fd, message.constData(), message.size()) == message.size();
    }

    int fd;
    QByteArray message;
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString greeting = QStringLiteral("Hello, SrvrOS — سلام");
    const QByteArray bytes = greeting.toUtf8();
    if (QString::fromUtf8(bytes) != greeting || bytes.size() >= 128)
        return 1;

    int ends[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends))
        return 2;

    Writer writer(ends[1], bytes);
    QSocketNotifier input(ends[0], QSocketNotifier::Read);
    QByteArray received;
    bool finished = false;
    // The queued event and socket readability may arrive in either order.
    auto complete = [&] {
        if (finished && received.size() >= bytes.size())
            QCoreApplication::exit(received == bytes ? 0 : 3);
    };
    QObject::connect(&writer, &QThread::finished, &app, [&] {
        finished = true;
        complete();
    }, Qt::QueuedConnection);
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&] {
        char data[128];
        ssize_t size = read(ends[0], data, sizeof(data));
        if (size <= 0) {
            QCoreApplication::exit(4);
            return;
        }
        received.append(data, size);
        complete();
    });
    QTimer::singleShot(10, &app, [&] { writer.start(); });
    QTimer::singleShot(3000, &app, [] { QCoreApplication::exit(5); });
    int result = app.exec();
    input.setEnabled(false);
    writer.wait();
    close(ends[0]);
    close(ends[1]);
    if (result)
        return result;
    if (!writer.sent || !finished || received != bytes)
        return 6;
    puts("qtcore: UTF-8, thread, timer and socket notifier passed");
    return 0;
}
