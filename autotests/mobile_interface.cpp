// SPDX-License-Identifier: GPL-2.0-or-later
#include "tableauwidget.h"
#include "gamebutton.h"
#include "spiderboard.h"
#include "spiderwidget.h"

#include <QAction>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

using namespace Mobile;

class MobileInterfaceTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void buttonFeedback();
    void inputAndResume();
    void interruptSearch();
    void klondikeTouchAndResume();
};

void MobileInterfaceTest::buttonFeedback()
{
    QWidget window;
    GameButton control(QStringLiteral("Hint"), &window);
    control.setStyleSheet(QStringLiteral("QPushButton {border: 2px solid black; background: white;}"
                                         "QPushButton:focus {border-color: yellow;}"
                                         "QPushButton:pressed {background: green;}"));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto resting = control.grab().toImage();
    QTest::mousePress(&control, Qt::LeftButton);
    QVERIFY(control.isDown());
    QVERIFY(control.grab().toImage() != resting);
    QTest::mouseRelease(&control, Qt::LeftButton);
    QVERIFY(!control.isDown());
    QCOMPARE(control.grab().toImage(), resting);
    window.setAttribute(Qt::WA_KeyboardFocusChange);
    control.setFocus(Qt::TabFocusReason);
    QVERIFY(control.grab().toImage() != resting);
    QTest::mouseClick(&control, Qt::LeftButton);
    QCOMPARE(control.grab().toImage(), resting);
}

void MobileInterfaceTest::inputAndResume()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("spider.json"));
    const Spider::Game initial({24, 1, false});
    QFile session(path);
    QVERIFY(session.open(QIODevice::WriteOnly));
    const QJsonObject saved{{QStringLiteral("version"), 1}, {QStringLiteral("game"), initial.toJson()}};
    QVERIFY(session.write(QJsonDocument(saved).toJson()) > 0);
    session.close();

    QAction games(QStringLiteral("Games"));
    auto window = std::make_unique<SpiderWidget>(&games, path);
    window->resize(360, 780);
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window.get()));

    auto *board = window->findChild<SpiderBoard *>();
    auto *status = window->findChild<QLabel *>(QStringLiteral("status"));
    auto *undo = window->findChild<QPushButton *>(QStringLiteral("undo"));
    auto *redo = window->findChild<QPushButton *>(QStringLiteral("redo"));
    QVERIFY(board && status && undo && redo);
    QVERIFY(status->text().contains(QStringLiteral("Checking solvability")));

    const auto moves = initial.position().legalMoves();
    const auto action = std::find_if(moves.cbegin(), moves.cend(), [&](Spider::Move move) {
        return !move.isDeal() && move.row == initial.position().columns[move.source].size() - 1;
    });
    QVERIFY(action != moves.cend());
    const qreal columnWidth = (board->width() - 8) / 10.0;
    const auto columnCenter = [columnWidth](int column) { return qRound(4 + columnWidth * (column + .5)); };
    const QPoint source(columnCenter(action->source), 75);
    const QPoint destination(columnCenter(action->destination), board->height() - 16);

    auto *hint = window->findChild<QPushButton *>(QStringLiteral("hint"));
    QVERIFY(hint);
    QTest::mouseClick(hint, Qt::LeftButton);
    QVERIFY(status->text().contains(QStringLiteral("Hint")));

    // A single tap moves the card without a destination tap.
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(board, touch).press(0, source, board);
    QTest::touchEvent(board, touch).release(0, source, board);
    QTRY_VERIFY(status->text().contains(QStringLiteral("Moves 1")));
    QVERIFY(!status->text().contains(QStringLiteral("Hint")));
    const auto inFlight = board->grab().toImage();
    QTest::qWait(270);
    QVERIFY(board->grab().toImage() != inFlight);

    QTest::mouseClick(undo, Qt::LeftButton);
    QVERIFY(status->text().contains(QStringLiteral("Moves 0")));
    QTest::mouseClick(redo, Qt::LeftButton);
    QVERIFY(status->text().contains(QStringLiteral("Moves 1")));
    QTest::mouseClick(undo, Qt::LeftButton);

    // A drag can target open space below the destination stack.
    QTest::touchEvent(board, touch).press(0, source, board);
    QTest::touchEvent(board, touch).move(0, destination, board);
    QTest::touchEvent(board, touch).release(0, destination, board);
    QTRY_VERIFY(status->text().contains(QStringLiteral("Moves 1")));

    QTest::mouseClick(undo, Qt::LeftButton);
    window.reset();
    window = std::make_unique<SpiderWidget>(&games, path);
    undo = window->findChild<QPushButton *>(QStringLiteral("undo"));
    redo = window->findChild<QPushButton *>(QStringLiteral("redo"));
    QVERIFY(!undo->isEnabled());
    QVERIFY(redo->isEnabled());
    QTest::mouseClick(redo, Qt::LeftButton);
    status = window->findChild<QLabel *>(QStringLiteral("status"));
    QVERIFY(status->text().contains(QStringLiteral("Moves 1")));
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window.get()));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("Solvability unknown"))
                                 || status->text().contains(QStringLiteral("Solvable")), 7000);
    QTest::mouseClick(undo, Qt::LeftButton);
    QVERIFY(status->text().contains(QStringLiteral("Moves 0")));
    QVERIFY(status->text().contains(QStringLiteral("Checking solvability")));

    board = window->findChild<SpiderBoard *>();
    auto *stock = window->findChild<QPushButton *>(QStringLiteral("stock"));
    QVERIFY(board && stock);
    QTest::mouseClick(stock, Qt::LeftButton);
    QCOMPARE(stock->text(), QStringLiteral("Deal · 4"));
    const auto dealing = board->grab().toImage();
    QTest::qWait(120);
    const auto moving = board->grab().toImage();
    QVERIFY(moving != dealing);
    QTest::qWait(380);
    const auto settled = board->grab().toImage();
    QVERIFY(settled != moving);
    QTest::mouseClick(undo, Qt::LeftButton);
    QCOMPARE(stock->text(), QStringLiteral("Deal · 5"));
    QTest::qWait(80);
    QTest::mouseClick(redo, Qt::LeftButton);
    QTest::qWait(490);
    QCOMPARE(board->grab().toImage(), settled);
}

void MobileInterfaceTest::interruptSearch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QAction games(QStringLiteral("Games"));
    auto window = std::make_unique<SpiderWidget>(&games, directory.filePath(QStringLiteral("cancel.json")));
    window->resize(360, 780);
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window.get()));
    auto *solve = window->findChild<QAction *>(QStringLiteral("findSolution"));
    auto *stock = window->findChild<QPushButton *>(QStringLiteral("stock"));
    auto *undo = window->findChild<QPushButton *>(QStringLiteral("undo"));
    auto *redo = window->findChild<QPushButton *>(QStringLiteral("redo"));
    auto *status = window->findChild<QLabel *>(QStringLiteral("status"));
    QVERIFY(solve && stock && undo && redo && status);
    solve->trigger();
    QTest::qWait(5);
    stock->click();
    undo->click();
    redo->click();
    QTest::qWait(100);
    QVERIFY(status->text().contains(QStringLiteral("Moves 1")));
    QVERIFY(status->text().contains(QStringLiteral("Checking solvability")));
    solve->trigger();
    QTest::qWait(5);
    window.reset();
}

void MobileInterfaceTest::klondikeTouchAndResume()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QAction games(QStringLiteral("Games"));
    const auto path = directory.filePath(QStringLiteral("klondike.json"));
    {
        KlondikeWidget window(&games, path);
        window.resize(360, 780);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *board = window.findChild<QWidget *>(QStringLiteral("tableauBoard"));
        QVERIFY(board);
        auto *touch = QTest::createTouchDevice();
        const QPoint stock(25, 25);
        QTest::touchEvent(board, touch).press(0, stock, board);
        QTest::touchEvent(board, touch).release(0, stock, board);
        auto *status = window.findChild<QLabel *>(QStringLiteral("status"));
        QTRY_VERIFY(status->text().contains(QStringLiteral("Moves 1")));
    }

    KlondikeWidget resumed(&games, path);
    auto *status = resumed.findChild<QLabel *>(QStringLiteral("status"));
    QVERIFY(status->text().contains(QStringLiteral("Moves 1")));
}
QTEST_MAIN(MobileInterfaceTest)
#include "mobile_interface.moc"
