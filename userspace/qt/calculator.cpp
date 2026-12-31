// Launch the pinned Qt Widgets Calculator example on the SrvrOS Wayland seat.
#include "platform.h"
#include "calculator.h"
#include <QApplication>
#include <QLayout>
#include <QToolButton>

int main(int argc, char **argv)
{
    if (!prepareWayland()) return 1;
    QApplication app(argc, argv);
    Calculator calculator;
    // The desktop assigns the initial window size and owns resizing.
    calculator.layout()->setSizeConstraint(QLayout::SetDefaultConstraint);
    calculator.resize(480, 360);
    // Give desktop keyboard users the same actions as the example's buttons.
    for (auto *key : calculator.findChildren<QToolButton *>()) {
        const auto label = key->text();
        if (label.size() == 1 && label.at(0).isDigit())
            key->setShortcut(QKeySequence(label));
        else if (label == "Clear All") key->setShortcut(QKeySequence(Qt::Key_Escape));
        else if (label == "Backspace") key->setShortcut(QKeySequence(Qt::Key_Backspace));
        else if (label == "=") key->setShortcut(QKeySequence(Qt::Key_Return));
        else if (label == "+") key->setShortcut(QKeySequence(Qt::Key_Plus));
        else if (label == "-") key->setShortcut(QKeySequence(Qt::Key_Minus));
        else if (label == "×") key->setShortcut(QKeySequence(Qt::Key_Asterisk));
        else if (label == "÷") key->setShortcut(QKeySequence(Qt::Key_Slash));
        else if (label == ".") key->setShortcut(QKeySequence(Qt::Key_Period));
    }
    calculator.show();
    return app.exec();
}
