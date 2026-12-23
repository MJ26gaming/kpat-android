// SPDX-License-Identifier: GPL-2.0-or-later
#include "spiderwidget.h"
#include "tableauwidget.h"

#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QPixmap>
#include <QInputDialog>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <array>
#include <cstdlib>

namespace
{
struct GameEntry {
    QString id;
    QString name;
    QWidget *(*create)(QAction *, QString, QWidget *);
};

template<class Game>
QWidget *makeGame(QAction *chooseGame, QString savePath, QWidget *parent)
{
    return new Game(chooseGame, std::move(savePath), parent);
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("KPat"));
    app.setApplicationName(QStringLiteral("KPat Mobile"));
    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(QStringLiteral(R"(
        QStackedWidget, SpiderWidget { background: #145139; }
        QLabel#gameHeading, QLabel#completed, QLabel#status { color: #fffdf6; }
        QLabel#gameHeading { font-weight: bold; }
        QPushButton {
            color: #ffffff;
            background: #19392c;
            border: 1px solid #7b9e90;
            border-radius: 4px;
            padding: 0 6px;
        }
        QPushButton:pressed { background: #305f4b; }
        QPushButton:disabled { color: #a5b7af; border-color: #557467; }
        QPushButton:focus { border-color: #f7d37a; }
        QPushButton#settings::menu-indicator { image: none; width: 0; }
    )"));

    const std::array games{
        GameEntry{QStringLiteral("spider"), QObject::tr("Spider"), makeGame<Mobile::SpiderWidget>},
        GameEntry{QStringLiteral("klondike"), QObject::tr("Klondike"), makeGame<Mobile::KlondikeWidget>},
        GameEntry{QStringLiteral("freecell"), QObject::tr("FreeCell"), makeGame<Mobile::FreecellWidget>},
    };
    QSettings settings;
    const auto saveDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QStackedWidget window;
    window.setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea);
    window.setWindowTitle(app.applicationName());
    window.resize(360, 780);

#ifndef Q_OS_ANDROID
    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption preview(QStringLiteral("preview"), QObject::tr("Save a PNG of the mobile window and exit."), QStringLiteral("file"));
    const QCommandLineOption landscape(QStringLiteral("landscape"), QObject::tr("Use landscape dimensions."));
    const QCommandLineOption gameOption(QStringLiteral("game"), QObject::tr("Open a game by ID."), QStringLiteral("id"));
    parser.addOption(gameOption);
    parser.addOption(preview);
    parser.addOption(landscape);
    parser.process(app);
    if (parser.isSet(landscape)) {
        window.resize(780, 360);
    } else if (parser.isSet(preview)) {
        window.resize(360, 780);
    }
#endif

    QAction chooseGame(QObject::tr("Games"), &window);
    QStringList gameNames;
    int current = 0;
    auto savedId = settings.value(QStringLiteral("selectedGame")).toString();
#ifndef Q_OS_ANDROID
    if (parser.isSet(gameOption)) {
        savedId = parser.value(gameOption);
        if (std::none_of(games.begin(), games.end(), [&savedId](const auto &game) { return game.id == savedId; })) {
            qCritical("Unknown game ID.");
            return EXIT_FAILURE;
        }
    }
#endif
    for (const auto &game : games) {
        if (game.id == savedId) {
            current = window.count();
        }
        gameNames.append(game.name);
        window.addWidget(game.create(&chooseGame, QDir(saveDir).filePath(game.id + QStringLiteral(".json")), &window));
    }

    window.setCurrentIndex(current);
    QObject::connect(&chooseGame, &QAction::triggered, &window, [&] {
        QInputDialog dialog(&window);
        dialog.setWindowTitle(QObject::tr("Select a game"));
        dialog.setLabelText(QObject::tr("Game"));
        dialog.setComboBoxItems(gameNames);
        dialog.setOption(QInputDialog::UseListViewForComboBoxItems);
        dialog.setTextValue(gameNames[window.currentIndex()]);
        if (dialog.exec() == QDialog::Accepted) {
            const int index = gameNames.indexOf(dialog.textValue());
            if (index >= 0) {
                window.setCurrentIndex(index);
                settings.setValue(QStringLiteral("selectedGame"), games[index].id);
            }
        }
    });
    window.show();
#ifndef Q_OS_ANDROID
    if (parser.isSet(preview)) {
        QTimer::singleShot(0, &window, [&] {
            app.exit(window.grab().save(parser.value(preview)) ? EXIT_SUCCESS : EXIT_FAILURE);
        });
    }
#endif
    return app.exec();
}
