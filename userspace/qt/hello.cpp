// A single raster window. No moc, Qt Quick, OpenGL or custom platform plugin.
#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

#if defined(__SRVROS__)
#include <QtCore/QtPlugin>
#include <srvros/app_bundle.h>

Q_IMPORT_PLUGIN(QWaylandIntegrationPlugin)
Q_IMPORT_PLUGIN(QWaylandXdgShellIntegrationPlugin)
#endif

int main(int argc, char **argv)
{
#if defined(__SRVROS__)
    // The bridge supplies WAYLAND_SOCKET and the app bundle root.
    const QByteArray root = qgetenv(SRV_BUNDLE_ROOT_ENV);
    if (root.isEmpty() || qgetenv("WAYLAND_SOCKET").isEmpty())
        return 1;
    qputenv("QT_QPA_PLATFORM", "wayland");
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "xdg-shell");
    qputenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1");
    qputenv("QT_STYLE_OVERRIDE", "Fusion");
    qputenv("QT_QPA_FONTDIR", root + "/Contents/resources");
#endif
    QApplication app(argc, argv);
    QWidget window;
    window.setWindowTitle(QStringLiteral("Hello Qt"));
    window.resize(480, 320);
    QVBoxLayout layout(&window);
    layout.setContentsMargins(40, 32, 40, 32);
    layout.setSpacing(12);
    QLabel heading(QStringLiteral("Hello, SrvrOS"));
    QFont font = heading.font();
    font.setPixelSize(30);
    font.setBold(true);
    heading.setFont(font);
    heading.setTextFormat(Qt::PlainText);
    QLabel prompt(QStringLiteral("Who would you like to greet?"));
    QLineEdit name;
    name.setPlaceholderText(QStringLiteral("Enter a name"));
    name.setMaxLength(24);
    name.setMinimumHeight(38);
    QPushButton greet(QStringLiteral("Say hello"));
    greet.setMinimumHeight(40);
    layout.addStretch();
    layout.addWidget(&heading);
    layout.addWidget(&prompt);
    layout.addWidget(&name);
    layout.addWidget(&greet);
    layout.addStretch();

    auto update = [&] {
        QString text = name.text().trimmed();
        if (text.isEmpty()) text = QStringLiteral("SrvrOS");
        heading.setText(QStringLiteral("Hello, ") + text);
        window.setWindowTitle(heading.text());
    };
    QObject::connect(&greet, &QPushButton::clicked, &window, update);
    QObject::connect(&name, &QLineEdit::returnPressed, &window, update);
    window.show();
    name.setFocus();
    return app.exec();
}
