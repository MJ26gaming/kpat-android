// SPDX-License-Identifier: GPL-2.0-or-later
#include "spiderwidget.h"
#include "spiderboard.h"
#include "gamebutton.h"
#include "sessionfile.h"
#include "spidersolver.h"

#include <QActionGroup>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPromise>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>
#include <limits>

namespace Mobile
{
namespace
{
constexpr int MaxDeal = std::numeric_limits<int>::max();

GameButton *button(const QString &text, const QString &name, QWidget *parent)
{
    auto *control = new GameButton(text, parent);
    control->setObjectName(name);
    return control;
}

int randomDeal()
{
    return QRandomGenerator::global()->bounded(1, MaxDeal);
}

QString formattedTime(qint64 milliseconds)
{
    const auto seconds = milliseconds / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}
}

SpiderWidget::SpiderWidget(QAction *chooseGame, QString sessionPath, QWidget *parent)
    : QWidget(parent)
    , m_sessionPath(std::move(sessionPath))
    , m_game({randomDeal(), 1, false})
{
    load();
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(4);
    // The board uses the full width of the screen.
    layout->setContentsMargins(0, 6, 0, 6);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(6, 0, 6, 0);
    m_heading = new QLabel(this);
    m_heading->setObjectName(QStringLiteral("gameHeading"));
    header->addWidget(m_heading, 1);
    auto *settings = button(QStringLiteral("⋯"), QStringLiteral("settings"), this);
    settings->setAccessibleName(tr("Game settings"));
    settings->setMinimumWidth(44);
    header->addWidget(settings);
    layout->addLayout(header);

    auto *menu = new QMenu(settings);
    settings->setMenu(menu);
    auto *difficulty = menu->addMenu(tr("Difficulty"));
    auto *difficultyGroup = new QActionGroup(this);
    for (int suits = 1; suits <= 4; ++suits) {
        auto *action = difficulty->addAction(suits == 1 ? tr("1 suit") : tr("%1 suits").arg(suits));
        action->setCheckable(true);
        difficultyGroup->addAction(action);
        m_difficulty.append(action);
        connect(action, &QAction::triggered, this, [this, suits] {
            if (m_game.deal().suits != suits && confirmReplace()) {
                const auto deal = m_game.deal();
                newDeal(deal.number, suits, deal.faceUp);
            }
            refresh();
        });
    }
    m_faceUp = menu->addAction(tr("Face-up start"));
    m_faceUp->setCheckable(true);
    connect(m_faceUp, &QAction::triggered, this, [this](bool checked) {
        if (confirmReplace()) {
            const auto deal = m_game.deal();
            newDeal(deal.number, deal.suits, checked);
        }
        refresh();
    });
    menu->addAction(tr("Numbered deal…"), this, [this] {
        bool accepted = false;
        const auto deal = m_game.deal();
        const int number = QInputDialog::getInt(this, tr("Numbered deal"), tr("Deal number"), deal.number, 1, MaxDeal, 1, &accepted);
        if (accepted && confirmReplace()) {
            newDeal(number, deal.suits, deal.faceUp);
        }
    });
    menu->addAction(tr("Restart deal"), this, [this] {
        if (confirmReplace()) {
            m_game.restart();
            m_clock.invalidate();
            m_elapsedMs = 0;
            positionChanged();
            m_board->animateDeal();
        }
    });
    menu->addAction(tr("Statistics"), this, &SpiderWidget::showStatistics);
    menu->addSeparator();
    m_solve = menu->addAction(tr("Find solution"), this, &SpiderWidget::findSolution);
    m_solve->setObjectName(QStringLiteral("findSolution"));
    m_step = menu->addAction(tr("Play solution step"), this, [this] {
        if (!m_solution.isEmpty()) {
            play(m_solution.front());
        }
    });
    m_step->setObjectName(QStringLiteral("solutionStep"));

    m_completed = new QLabel(this);
    m_completed->setObjectName(QStringLiteral("completed"));
    m_stock = button({}, QStringLiteral("stock"), this);
    connect(m_stock, &QPushButton::clicked, this, [this] { play(Spider::Move::dealRow()); });
    m_board = new SpiderBoard(m_game, m_completed, m_stock, this);
    layout->addWidget(m_board, 1);
    connect(m_board, &SpiderBoard::moveRequested, this, &SpiderWidget::play);
    connect(m_board, &SpiderBoard::touched, this, &SpiderWidget::clearHint);
    connect(m_board, &SpiderBoard::invalidDestination, this, [this] {
        m_message = tr("That sequence cannot move there.");
        refreshStatus();
    });

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("status"));
    m_status->setAlignment(Qt::AlignCenter);
    m_status->setWordWrap(true);
    // Room for a hint, so that the board does not move when one appears.
    m_status->setMinimumHeight(2 * m_status->fontMetrics().lineSpacing() + 4);
    layout->addWidget(m_status);

    auto *controls = new QHBoxLayout;
    controls->setSpacing(3);
    controls->setContentsMargins(6, 0, 6, 0);
    auto *games = button(chooseGame->text(), QStringLiteral("games"), this);
    connect(games, &QPushButton::clicked, chooseGame, &QAction::trigger);
    auto *newButton = button(tr("New"), QStringLiteral("newDeal"), this);
    connect(newButton, &QPushButton::clicked, this, [this] {
        if (confirmReplace()) {
            const auto deal = m_game.deal();
            newDeal(randomDeal(), deal.suits, deal.faceUp);
        }
    });
    m_undo = button(tr("Undo"), QStringLiteral("undo"), this);
    connect(m_undo, &QPushButton::clicked, this, [this] {
        const auto before = m_game.position();
        const auto move = m_game.lastMove();
        if (move && m_game.undo()) {
            // The undone move leads back to a position known to be winnable.
            QList<Spider::Move> solution;
            if (before.won() || !m_solution.isEmpty()) {
                solution = m_solution;
                solution.prepend(*move);
            }
            positionChanged(std::move(solution));
            m_board->animateMove(before, *move, SpiderBoard::Direction::Undo);
        }
    });
    m_redo = button(tr("Redo"), QStringLiteral("redo"), this);
    connect(m_redo, &QPushButton::clicked, this, [this] {
        const auto before = m_game.position();
        if (m_game.redo()) {
            checkWin();
            positionChanged(solutionAfter(*m_game.lastMove()));
            m_board->animateMove(before, *m_game.lastMove(), SpiderBoard::Direction::Redo);
        }
    });
    m_hint = button(tr("Hint"), QStringLiteral("hint"), this);
    connect(m_hint, &QPushButton::clicked, this, &SpiderWidget::showHint);
    for (QPushButton *control : std::initializer_list<QPushButton *>{games, newButton, m_undo, m_redo, m_hint}) {
        controls->addWidget(control, 1);
    }
    layout->addLayout(controls);

    m_solverDelay.setSingleShot(true);
    m_solverDelay.setInterval(750);
    connect(&m_solverDelay, &QTimer::timeout, this, &SpiderWidget::startSearch);
    connect(&m_solver, &QFutureWatcherBase::finished, this, &SpiderWidget::finishSearch);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        m_active = state == Qt::ApplicationActive;
        updateClock();
        if (!m_active) {
            m_board->resetInteraction();
            cancelSearch();
            refresh();
            save();
        } else {
            scheduleSearch();
        }
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, &SpiderWidget::save);
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] {
        refreshStatus();
        if (m_clock.isValid() && elapsed() - m_lastSavedElapsed >= 10000) {
            save();
        }
    });
    timer->start(1000);
    m_active = qApp->applicationState() == Qt::ApplicationActive;
    refresh();
}

SpiderWidget::~SpiderWidget()
{
    // The task owns its position and never refers back to this widget.
    cancelSearch();
}

void SpiderWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    scheduleSearch();
    refresh();
    updateClock();
    save();
}

void SpiderWidget::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    updateClock();
    cancelSearch();
    refresh();
    save();
}

void SpiderWidget::newDeal(int number, int suits, bool faceUp)
{
    m_game = Spider::Game({number, suits, faceUp});
    m_clock.invalidate();
    m_elapsedMs = 0;
    m_attemptStarted = false;
    m_winRecorded = false;
    positionChanged();
    m_board->animateDeal();
}

bool SpiderWidget::confirmReplace()
{
    return !m_attemptStarted || m_game.position().won() || (!m_game.canUndo() && !m_game.canRedo())
        || QMessageBox::question(this, tr("Replace current progress?"), tr("Your moves in this deal will be cleared."),
                                 QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes;
}

void SpiderWidget::play(Spider::Move move)
{
    const auto before = m_game.position();
    if (!m_game.play(move)) {
        m_message = move.isDeal() ? tr("Fill every column before dealing.") : tr("That sequence cannot move there.");
        refreshStatus();
        return;
    }
    countAttempt();
    checkWin();
    positionChanged(solutionAfter(move));
    m_board->animateMove(before, move);
}

QList<Spider::Move> SpiderWidget::solutionAfter(Spider::Move move) const
{
    return !m_solution.isEmpty() && m_solution.front() == move ? m_solution.sliced(1) : QList<Spider::Move>{};
}

void SpiderWidget::positionChanged(QList<Spider::Move> solution)
{
    cancelSearch();
    m_solution = std::move(solution);
    m_undoneMoveNeeded = false;
    m_solvability = m_solution.isEmpty() ? Solvability::Checking : Solvability::Solvable;
    scheduleSearch();
    m_message.clear();
    m_board->resetInteraction();
    m_stock->setHinted(false);
    updateClock();
    refresh();
    save();
}

void SpiderWidget::clearHint()
{
    if (m_board->shownHint()) {
        m_board->clearHint();
        m_stock->setHinted(false);
        m_message.clear();
        refreshStatus();
    }
}

void SpiderWidget::showHint()
{
    clearHint();
    const auto undone = m_game.undoneMove();
    if (!m_solution.isEmpty() && undone == m_solution.front() && !m_undoneMoveNeeded) {
        m_findAlternative = true;
        startSearch();
        m_message = tr("Looking for another move…");
        refreshStatus();
    } else if (!m_solution.isEmpty()) {
        presentMove(m_solution.front(), tr("Solution · %1 steps left").arg(m_solution.size()));
    } else if (const auto move = Spider::hint(m_game.position(), undone)) {
        presentMove(*move, tr("Hint"));
    } else {
        m_board->resetInteraction();
        m_message = tr("No useful move found.");
        refreshStatus();
    }
}

void SpiderWidget::presentMove(Spider::Move move, const QString &description)
{
    if (!m_game.position().canApply(move)) {
        return;
    }
    m_board->showHint(move);
    // The stock itself is the hint for a deal.
    m_stock->setHinted(move.isDeal());
    m_message = move.isDeal() ? tr("%1 · Deal a row").arg(description)
                              : tr("%1 · Column %2 → %3").arg(description).arg(move.source + 1).arg(move.destination + 1);
    refreshStatus();
}

void SpiderWidget::findSolution()
{
    if (!m_solution.isEmpty()) {
        presentMove(m_solution.front(), tr("Solution · %1 steps left").arg(m_solution.size()));
        return;
    }
    m_showSolution = true;
    m_solvability = Solvability::Checking;
    m_solverDelay.stop();
    startSearch();
}

void SpiderWidget::scheduleSearch()
{
    if (m_solvability != Solvability::Checking) {
        return;
    }
    const auto &position = m_game.position();
    if (position.won()) {
        m_solvability = Solvability::Won;
    } else if (position.legalMoves().isEmpty()) {
        m_solvability = Solvability::NoMoves;
    } else if (m_active && isVisible() && !m_searchPending && !m_solverDelay.isActive()) {
        m_solverDelay.start();
    }
}

void SpiderWidget::startSearch()
{
    if (!m_active || !isVisible() || m_searchPending) {
        refresh();
        return;
    }
    m_searchPending = true;
    m_acceptSearchResult = true;
    m_deepSearch = m_showSolution;
    const auto avoid = m_findAlternative ? m_game.undoneMove() : std::nullopt;
    m_solver.setFuture(QtConcurrent::run([deep = m_deepSearch, avoid](QPromise<std::optional<QList<Spider::Move>>> &promise, Spider::Position position) {
        auto result = Spider::solve(position, [&promise] { return promise.isCanceled(); }, deep, avoid);
        if (!promise.isCanceled()) {
            promise.addResult(std::move(result));
        }
    }, m_game.position()));
    refresh();
}

void SpiderWidget::finishSearch()
{
    m_searchPending = false;
    if (!m_acceptSearchResult || m_solver.isCanceled()) {
        if (m_findAlternative) {
            // Requested while an obsolete search was still stopping.
            startSearch();
            return;
        }
        scheduleSearch();
        refresh();
        return;
    }
    const auto result = m_solver.future().result();
    if (m_findAlternative) {
        m_findAlternative = false;
        if (result && !result->isEmpty()) {
            m_solution = *result;
        } else {
            m_undoneMoveNeeded = true;
        }
        presentMove(m_solution.front(), tr("Solution · %1 steps left").arg(m_solution.size()));
        refresh();
        return;
    }
    if (result && !result->isEmpty()) {
        m_solution = *result;
        m_solvability = Solvability::Solvable;
        if (m_showSolution) {
            presentMove(m_solution.front(), tr("Solution · %1 steps left").arg(m_solution.size()));
        }
    } else if (m_showSolution && !m_deepSearch) {
        // Find solution was requested while the background check ran.
        startSearch();
        return;
    } else {
        m_solvability = Solvability::Unknown;
    }
    m_showSolution = false;
    refresh();
}

void SpiderWidget::cancelSearch()
{
    m_solverDelay.stop();
    m_showSolution = false;
    if (m_findAlternative) {
        m_findAlternative = false;
        m_message.clear();
    }
    m_acceptSearchResult = false;
    if (m_searchPending) {
        m_solver.cancel();
    }
}

QString SpiderWidget::solvabilityText() const
{
    switch (m_solvability) {
    case Solvability::Checking:
        return tr("Checking solvability…");
    case Solvability::Solvable:
        return tr("Solvable");
    case Solvability::Unknown:
        return tr("Solvability unknown");
    case Solvability::NoMoves:
        return tr("Unsolvable · no legal moves");
    case Solvability::Won:
        return tr("Deal won");
    }
    Q_UNREACHABLE_RETURN(QString());
}

QString SpiderWidget::variantKey() const
{
    const auto deal = m_game.deal();
    return QStringLiteral("%1-%2").arg(deal.suits).arg(deal.faceUp ? 1 : 0);
}

void SpiderWidget::countAttempt()
{
    if (!m_attemptStarted) {
        auto counts = m_stats.value(variantKey()).toObject();
        counts.insert(QStringLiteral("played"), counts.value(QStringLiteral("played")).toInteger() + 1);
        m_stats.insert(variantKey(), counts);
        m_attemptStarted = true;
    }
}

void SpiderWidget::checkWin()
{
    if (m_game.position().won() && !m_winRecorded) {
        auto counts = m_stats.value(variantKey()).toObject();
        counts.insert(QStringLiteral("won"), counts.value(QStringLiteral("won")).toInteger() + 1);
        m_stats.insert(variantKey(), counts);
        m_winRecorded = true;
    }
}

void SpiderWidget::showStatistics()
{
    const auto counts = m_stats.value(variantKey()).toObject();
    const auto deal = m_game.deal();
    QMessageBox::information(this, tr("Spider statistics"),
                             tr("%1 · %2\n\nPlayed %3\nWon %4")
                                 .arg(deal.suits == 1 ? tr("1 suit") : tr("%1 suits").arg(deal.suits),
                                      deal.faceUp ? tr("Face-up start") : tr("Face-down start"))
                                 .arg(counts.value(QStringLiteral("played")).toInteger())
                                 .arg(counts.value(QStringLiteral("won")).toInteger()));
}

qint64 SpiderWidget::elapsed() const
{
    return m_elapsedMs + (m_clock.isValid() ? m_clock.elapsed() : 0);
}

void SpiderWidget::updateClock()
{
    const bool running = m_active && isVisible() && m_attemptStarted && !m_game.position().won();
    if (running && !m_clock.isValid()) {
        m_clock.start();
    } else if (!running && m_clock.isValid()) {
        m_elapsedMs += m_clock.elapsed();
        m_clock.invalidate();
    }
}

void SpiderWidget::refresh()
{
    const auto deal = m_game.deal();
    const auto &position = m_game.position();
    const int remaining = int(position.stock.size()) / Spider::ColumnCount;
    const auto suits = deal.suits == 1 ? tr("1 suit") : tr("%1 suits").arg(deal.suits);
    m_heading->setText(tr("Spider · %1 · #%2").arg(suits).arg(deal.number));
    auto completed = tr("Runs %1/8").arg(position.completed.size());
    if (!position.completed.isEmpty()) {
        completed += QStringLiteral("   ");
        const auto symbols = QStringLiteral("♣♦♥♠");
        for (const auto suit : position.completed) {
            completed += symbols[int(suit)];
        }
    }
    m_completed->setText(completed);
    m_stock->setText(tr("Deal · %1").arg(remaining));
    m_stock->setEnabled(remaining > 0);
    m_undo->setEnabled(m_game.canUndo());
    m_redo->setEnabled(m_game.canRedo());
    m_hint->setEnabled(!position.won());
    m_difficulty[deal.suits - 1]->setChecked(true);
    m_faceUp->setChecked(deal.faceUp);
    m_solve->setEnabled(!position.won() && m_solvability != Solvability::NoMoves);
    m_step->setEnabled(!m_solution.isEmpty());
    refreshStatus();
}

void SpiderWidget::refreshStatus()
{
    const auto status = m_saveError.isEmpty() ? m_message : m_saveError;
    const auto summary = tr("Moves %1  ·  %2  ·  %3").arg(m_game.moveCount()).arg(formattedTime(elapsed()), solvabilityText());
    m_status->setText(status.isEmpty() ? summary : QStringLiteral("%1\n%2").arg(summary, status));
}

void SpiderWidget::load()
{
    QFile file(m_sessionPath);
    if (!file.exists()) {
        return;
    }
    if (file.open(QIODevice::ReadOnly) && file.size() <= 4 * 1024 * 1024) {
        const auto session = QJsonDocument::fromJson(file.readAll()).object();
        if (session.value(QStringLiteral("version")).toInt() == 1) {
            // Statistics remain valid even if the move journal does not replay.
            m_stats = session.value(QStringLiteral("statistics")).toObject();
            if (auto game = Spider::Game::fromJson(session.value(QStringLiteral("game")).toObject())) {
                m_game = std::move(*game);
                m_elapsedMs = std::clamp(session.value(QStringLiteral("elapsedMs")).toInteger(), qint64(0), qint64(1) << 50);
                m_attemptStarted = session.value(QStringLiteral("started")).toBool();
                m_winRecorded = session.value(QStringLiteral("won")).toBool();
                m_lastSavedElapsed = m_elapsedMs;
                return;
            }
        }
    }
    file.close();
    if (setAsideSession(m_sessionPath)) {
        m_message = tr("Saved session was unreadable. Started a new deal.");
    } else {
        m_saveError = tr("Saved session unreadable. Saving paused.");
        m_canSave = false;
    }
}

void SpiderWidget::save()
{
    if (!m_canSave) {
        return;
    }
    const qint64 now = elapsed();
    const QJsonObject session{
        {QStringLiteral("version"), 1},
        {QStringLiteral("game"), m_game.toJson()},
        {QStringLiteral("elapsedMs"), now},
        {QStringLiteral("started"), m_attemptStarted},
        {QStringLiteral("won"), m_winRecorded},
        {QStringLiteral("statistics"), m_stats},
    };
    const auto data = QJsonDocument(session).toJson(QJsonDocument::Compact);
    QSaveFile file(m_sessionPath);
    if (QDir().mkpath(QFileInfo(file.fileName()).absolutePath()) && file.open(QIODevice::WriteOnly)
        && file.write(data) == data.size() && file.commit()) {
        m_lastSavedElapsed = now;
        m_saveError.clear();
    } else {
        m_saveError = tr("Could not save this session.");
    }
    refreshStatus();
}
}
