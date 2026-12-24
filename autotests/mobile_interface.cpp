// SPDX-License-Identifier: GPL-2.0-or-later
#include "tableauwidget.h"
#include "gamebutton.h"
#include "spiderboard.h"
#include "spidersolver.h"
#include "spiderwidget.h"

#include <QAction>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScreen>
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
    void unreadableSession();
    void reuseSolution();
    void continuousMotion();
    void dragFollowsFinger();
    void stationaryHints();
    void tableauMotion();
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
    const qreal columnWidth = (board->width() - 6) / 10.0;
    const auto columnCenter = [columnWidth](int column) { return qRound(3 + columnWidth * (column + .5)); };
    const QPoint source = board->cardRect(action->source, action->row).center().toPoint();
    const QPoint destination(columnCenter(action->destination), board->height() - 80);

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
    QTRY_VERIFY(!board->stage().isMoving());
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
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("Solvable")), 7000);
    QTest::mouseClick(undo, Qt::LeftButton);
    QVERIFY(status->text().contains(QStringLiteral("Moves 0")));
    QVERIFY(status->text().contains(QStringLiteral("Solvable")));

    board = window->findChild<SpiderBoard *>();
    auto *stock = window->findChild<QPushButton *>(QStringLiteral("stock"));
    QVERIFY(board && stock);
    // The button lies on the board, which handles touches itself.
    QTest::touchEvent(stock, touch).press(0, stock->rect().center(), stock);
    QTest::touchEvent(stock, touch).release(0, stock->rect().center(), stock);
    QTRY_COMPARE(stock->text(), QStringLiteral("Deal · 4"));
    const auto dealing = board->grab().toImage();
    QTest::qWait(120);
    const auto moving = board->grab().toImage();
    QVERIFY(moving != dealing);
    QTRY_VERIFY(!board->stage().isMoving());
    const auto settled = board->grab().toImage();
    QVERIFY(settled != moving);
    QTest::mouseClick(undo, Qt::LeftButton);
    QCOMPARE(stock->text(), QStringLiteral("Deal · 5"));
    QTest::qWait(80);
    QTest::mouseClick(redo, Qt::LeftButton);
    QTRY_VERIFY(!board->stage().isMoving());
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

void MobileInterfaceTest::unreadableSession()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QAction games(QStringLiteral("Games"));
    const auto write = [](const QString &path, const QByteArray &data) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    const auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };

    const auto klondike = directory.filePath(QStringLiteral("klondike.json"));
    QVERIFY(write(klondike, "{bad"));
    {
        KlondikeWidget window(&games, klondike);
        QVERIFY(window.findChild<QLabel *>(QStringLiteral("status"))->text().contains(QStringLiteral("unreadable")));
    }
    QCOMPARE(read(klondike + QStringLiteral(".bad")), QByteArray("{bad"));
    QVERIFY(Klondike::Game::fromJson(QJsonDocument::fromJson(read(klondike)).object()));

    // The journal is invalid, but the statistics are still good.
    const auto spider = directory.filePath(QStringLiteral("spider.json"));
    const QByteArray damaged(R"({"version":1,"game":{},"statistics":{"1-0":{"played":7,"won":3}}})");
    QVERIFY(write(spider, damaged));
    {
        SpiderWidget window(&games, spider);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.findChild<QLabel *>(QStringLiteral("status"))->text().contains(QStringLiteral("unreadable")));
    }
    QCOMPARE(read(spider + QStringLiteral(".bad")), damaged);
    const auto session = QJsonDocument::fromJson(read(spider)).object();
    QVERIFY(Spider::Game::fromJson(session.value(QStringLiteral("game")).toObject()));
    const auto counts = session.value(QStringLiteral("statistics")).toObject().value(QStringLiteral("1-0")).toObject();
    QCOMPARE(counts.value(QStringLiteral("played")).toInt(), 7);
    QCOMPARE(counts.value(QStringLiteral("won")).toInt(), 3);
}

void MobileInterfaceTest::reuseSolution()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("spider.json"));
    QFile session(path);
    QVERIFY(session.open(QIODevice::WriteOnly));
    const QJsonObject saved{{QStringLiteral("version"), 1}, {QStringLiteral("game"), Spider::Game({24, 1, false}).toJson()}};
    QVERIFY(session.write(QJsonDocument(saved).toJson()) > 0);
    session.close();

    QAction games(QStringLiteral("Games"));
    SpiderWidget window(&games, path);
    window.resize(360, 780);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *status = window.findChild<QLabel *>(QStringLiteral("status"));
    auto *undo = window.findChild<QPushButton *>(QStringLiteral("undo"));
    auto *redo = window.findChild<QPushButton *>(QStringLiteral("redo"));
    auto *hint = window.findChild<QPushButton *>(QStringLiteral("hint"));
    auto *stock = window.findChild<QPushButton *>(QStringLiteral("stock"));
    auto *step = window.findChild<QAction *>(QStringLiteral("solutionStep"));
    QVERIFY(status && undo && redo && hint && stock && step);
    const auto shows = [status](const char *text) { return status->text().contains(QLatin1String(text)); };
    QTRY_VERIFY_WITH_TIMEOUT(shows("Solvable"), 7000);

    // The event loop does not run between these clicks, so no search can
    // supply the results.
    hint->click();
    const auto first = status->text().section(QStringLiteral("Column"), 1);
    QVERIFY(shows("Solution") && !first.isEmpty());
    for (int i = 0; i < 3; ++i) {
        step->trigger();
    }
    for (int i = 0; i < 3; ++i) {
        undo->click();
        QVERIFY(shows("Solvable"));
    }
    QVERIFY(shows("Moves 0"));
    redo->click();
    QVERIFY(shows("Moves 1") && shows("Solvable"));

    // A hint looks for a win that starts with some other move.
    undo->click();
    hint->click();
    QVERIFY(shows("Looking for another move"));
    QTRY_VERIFY_WITH_TIMEOUT(shows("Solution"), 7000);
    QVERIFY(status->text().section(QStringLiteral("Column"), 1) != first);

    // Moving on abandons that search.
    redo->click();
    undo->click();
    hint->click();
    redo->click();
    QVERIFY(!shows("Looking for another move"));

    // Leaving the solution needs a new search. Undoing that must not
    // bring back a solution for another position.
    stock->click();
    QVERIFY(shows("Checking solvability"));
    undo->click();
    QVERIFY(shows("Checking solvability"));
    QTRY_VERIFY_WITH_TIMEOUT(shows("Solvable"), 7000);

    // The path stays valid through to the win, and back from it.
    for (int i = 0; i < 230 && step->isEnabled(); ++i) {
        step->trigger();
    }
    QVERIFY(shows("Deal won"));
    undo->click();
    QVERIFY(shows("Solvable"));
    hint->click();
    QTRY_VERIFY_WITH_TIMEOUT(shows("Solution"), 7000);
    redo->click();
    QVERIFY(shows("Deal won"));
}

namespace
{
bool writeSession(const QString &path, const Spider::Game &game)
{
    QFile file(path);
    const auto data = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("game"), game.toJson()}}).toJson();
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

int cardsOnBoard(const Spider::Position &position)
{
    int count = 0;
    for (const auto &column : position.columns) {
        count += int(column.size());
    }
    return count;
}

// The tableau without the controls below it, which change at once.
QImage tableau(SpiderBoard *board)
{
    return board->grab(QRect(0, 0, board->width(), board->height() - 80)).toImage();
}
}

void MobileInterfaceTest::continuousMotion()
{
    // Play a whole game in the board alone, often interrupting the cards.
    Spider::Game game({24, 1, false});
    QWidget window;
    auto *completed = new QLabel(QStringLiteral("Runs"), &window);
    auto *stock = new GameButton(QStringLiteral("Deal"), &window);
    auto *board = new SpiderBoard(game, completed, stock, &window);
    board->resize(360, 640);
    window.resize(360, 640);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto solution = Spider::solve(game.position(), {}, false, {});
    QVERIFY(solution && !solution->isEmpty());

    // Whatever moves, the first frame must show exactly what was visible.
    int step = 0;
    const auto change = [&](SpiderBoard::Direction direction, Spider::Move move) {
        const auto before = game.position();
        const auto seen = tableau(board);
        const bool resting = !board->stage().isMoving();
        QVERIFY(direction == SpiderBoard::Direction::Play ? game.play(move) : direction == SpiderBoard::Direction::Undo ? game.undo() : game.redo());
        board->animateMove(before, move, direction);
        if (resting) {
            QVERIFY2(tableau(board) == seen, qPrintable(QStringLiteral("step %1").arg(step)));
        }
        // No card may be drawn twice.
        QVERIFY(board->stage().visibleCount() <= 104);
        ++step;
    };
    const auto settle = [&] {
        QTRY_VERIFY(!board->stage().isMoving());
        QCOMPARE(board->stage().visibleCount(), cardsOnBoard(game.position()));
        // Partial updates must not leave parts of moving cards behind.
        QTest::qWait(20);
        QVERIFY(window.screen()->grabWindow(window.winId()).toImage().convertToFormat(QImage::Format_RGB32)
                == window.grab().toImage().convertToFormat(QImage::Format_RGB32));
        for (int column = 0; column < Spider::ColumnCount; ++column) {
            for (int row = 0; row < game.position().columns[column].size(); ++row) {
                QCOMPARE(*board->stage().visiblePoint({column, row}), board->cardRect(column, row).topLeft());
            }
        }
    };
    for (int i = 0; i < solution->size(); ++i) {
        const auto move = solution->at(i);
        change(SpiderBoard::Direction::Play, move);
        if (i % 4 == 1) {
            QTest::qWait(i % 7 * 16);
            change(SpiderBoard::Direction::Undo, move);
            QTest::qWait(i % 5 * 16);
            change(SpiderBoard::Direction::Redo, move);
        }
        if (i % 3 == 0) {
            settle();
        }
        if (QTest::currentTestFailed()) {
            return;
        }
    }
    settle();
    QVERIFY(game.position().won());
    for (int i = int(solution->size()) - 1; i >= 0 && !QTest::currentTestFailed(); --i) {
        change(SpiderBoard::Direction::Undo, solution->at(i));
        if (i % 6 == 0) {
            settle();
        }
    }
    QCOMPARE(game.position(), Spider::Game({24, 1, false}).position());
}

void MobileInterfaceTest::dragFollowsFinger()
{
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("spider.json"));
    const Spider::Game initial({24, 1, false});
    QVERIFY(writeSession(path, initial));
    QAction games(QStringLiteral("Games"));
    SpiderWidget window(&games, path);
    window.resize(360, 780);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *board = window.findChild<SpiderBoard *>();
    auto *status = window.findChild<QLabel *>(QStringLiteral("status"));
    const int row = int(initial.position().columns[0].size()) - 1;
    const auto home = board->cardRect(0, row);
    const QPoint grip = home.center().toPoint() + QPoint(7, 9);

    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(board, touch).press(0, grip, board);
    QCOMPARE(*board->stage().visiblePoint({0, row}), home.topLeft());
    for (const QPoint offset : {QPoint(3, 2), QPoint(40, 60), QPoint(4, 250)}) {
        QTest::touchEvent(board, touch).move(0, grip + offset, board);
        QCOMPARE(*board->stage().visiblePoint({0, row}), home.topLeft() + offset);
    }
    // Over its own column it cannot be dropped. It returns from there.
    QTest::touchEvent(board, touch).release(0, grip + QPoint(4, 250), board);
    QCOMPARE(*board->stage().visiblePoint({0, row}), home.topLeft() + QPointF(4, 250));
    QVERIFY(board->stage().isMoving());
    // Catching a card on its way back does not make it jump.
    QTest::qWait(40);
    const auto caught = *board->stage().visiblePoint({0, row});
    QTest::touchEvent(board, touch).press(0, grip, board);
    QCOMPARE(*board->stage().visiblePoint({0, row}), caught);
    QTest::touchEvent(board, touch).release(0, grip + QPoint(0, 200), board);
    QTRY_VERIFY(!board->stage().isMoving());
    QCOMPARE(*board->stage().visiblePoint({0, row}), home.topLeft());
    QVERIFY(status->text().contains(QStringLiteral("Moves 0")));
}

void MobileInterfaceTest::stationaryHints()
{
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("spider.json"));
    Spider::Game game({24, 1, false});
    QVERIFY(writeSession(path, game));
    QAction games(QStringLiteral("Games"));
    {
        SpiderWidget window(&games, path);
        window.resize(360, 780);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *board = window.findChild<SpiderBoard *>();
        auto *status = window.findChild<QLabel *>(QStringLiteral("status"));
        auto *hint = window.findChild<QPushButton *>(QStringLiteral("hint"));
        auto *stock = static_cast<GameButton *>(window.findChild<QPushButton *>(QStringLiteral("stock")));
        const auto plain = tableau(board);
        hint->click();
        QVERIFY(board->shownHint() && !board->shownHint()->isDeal() && !stock->isHinted());
        const auto first = tableau(board);
        QVERIFY(first != plain);
        QTest::qWait(300);
        QVERIFY(tableau(board) != first);
        QVERIFY(!board->stage().isMoving());
        QVERIFY(status->text().contains(QStringLiteral("Moves 0")));
        // Touching the board clears it, even where there is no card.
        QTest::mouseClick(board, Qt::LeftButton, {}, QPoint(180, 450));
        QVERIFY(!board->shownHint());
        QVERIFY(!status->text().contains(QStringLiteral("Column")));
        QCOMPARE(tableau(board), plain);
    }

    // Go to where the solution deals.
    const auto solution = Spider::solve(game.position(), {}, false, {});
    QVERIFY(solution);
    for (const auto move : *solution) {
        if (move.isDeal()) {
            break;
        }
        QVERIFY(game.play(move));
    }
    QVERIFY(writeSession(path, game));
    SpiderWidget window(&games, path);
    window.resize(360, 780);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *board = window.findChild<SpiderBoard *>();
    auto *status = window.findChild<QLabel *>(QStringLiteral("status"));
    auto *hint = window.findChild<QPushButton *>(QStringLiteral("hint"));
    auto *undo = window.findChild<QPushButton *>(QStringLiteral("undo"));
    auto *step = window.findChild<QAction *>(QStringLiteral("solutionStep"));
    auto *stock = static_cast<GameButton *>(window.findChild<QPushButton *>(QStringLiteral("stock")));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("Solvable")), 7000);
    // A new search may play other moves before it deals.
    for (int i = 0; i < 99; ++i) {
        hint->click();
        QVERIFY(board->shownHint());
        if (board->shownHint()->isDeal()) {
            break;
        }
        step->trigger();
        QVERIFY(!board->shownHint());
    }
    QVERIFY(board->shownHint()->isDeal());
    QVERIFY(stock->isHinted());
    const auto text = stock->text();
    const auto moves = status->text().section(QStringLiteral("·"), 0, 0);
    QTRY_VERIFY(!board->stage().isMoving());
    const int visible = board->stage().visibleCount();
    QTest::qWait(300);
    QCOMPARE(stock->text(), text);
    QCOMPARE(status->text().section(QStringLiteral("·"), 0, 0), moves);
    QCOMPARE(board->stage().visibleCount(), visible);
    stock->click();
    QVERIFY(!stock->isHinted() && stock->text() != text);
    undo->click();
    QVERIFY(!stock->isHinted());
}

template<class Widget>
static void tapAround(const QString &path)
{
    QAction games(QStringLiteral("Games"));
    Widget window(&games, path);
    window.resize(360, 780);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *board = window.template findChild<QWidget *>(QStringLiteral("tableauBoard"));
    QList<QPushButton *> steps;
    for (auto *button : window.template findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("Undo") || button->text() == QStringLiteral("Redo") || button->text() == QStringLiteral("Hint")) {
            steps.append(button);
        }
    }
    QCOMPARE(steps.size(), 3);
    QRandomGenerator random(7);
    const auto anywhere = [&] { return QPoint(random.bounded(board->width()), random.bounded(300)); };
    for (int i = 0; i < 240; ++i) {
        const int action = random.bounded(10);
        if (action < 5) {
            QTest::mouseClick(board, Qt::LeftButton, {}, i % 3 ? anywhere() : QPoint(25, 25));
        } else if (action < 7) {
            QTest::mousePress(board, Qt::LeftButton, {}, anywhere());
            QTest::mouseMove(board, anywhere());
            QTest::mouseRelease(board, Qt::LeftButton, {}, anywhere());
        } else {
            steps[action - 7]->click();
        }
        QTest::qWait(random.bounded(40));
        if (i % 20 == 19) {
            // Long enough for any movement and for the highlight to stop.
            QTest::mouseClick(board, Qt::LeftButton, {}, QPoint(2, board->height() - 2));
            QTest::qWait(450);
            QVERIFY(window.screen()->grabWindow(window.winId()).toImage().convertToFormat(QImage::Format_RGB32)
                    == window.grab().toImage().convertToFormat(QImage::Format_RGB32));
        }
    }
}

void MobileInterfaceTest::tableauMotion()
{
    QTemporaryDir directory;
    tapAround<KlondikeWidget>(directory.filePath(QStringLiteral("klondike.json")));
    if (!QTest::currentTestFailed()) {
        tapAround<FreecellWidget>(directory.filePath(QStringLiteral("freecell.json")));
    }
}

QTEST_MAIN(MobileInterfaceTest)
#include "mobile_interface.moc"
