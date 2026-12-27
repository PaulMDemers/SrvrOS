// A single raster window. No moc, Qt Quick, OpenGL or custom platform plugin.
#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

#include "platform.h"

int main(int argc, char **argv)
{
    if (!prepareWayland()) return 1;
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
