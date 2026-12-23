// SPDX-License-Identifier: GPL-2.0-or-later
#include <QApplication>
#include <QLabel>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QLabel screen(QStringLiteral("Qt Widgets is running"));
    screen.setAlignment(Qt::AlignCenter);
    screen.resize(320, 480);
    screen.show();
    return app.exec();
}
