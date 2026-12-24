// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "spidergame.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QJsonObject>
#include <QTimer>
#include <QWidget>

class QAction;
class QLabel;
class QPushButton;

namespace Mobile
{
class GameButton;
class SpiderBoard;

class SpiderWidget final : public QWidget
{
    Q_OBJECT

public:
    SpiderWidget(QAction *chooseGame, QString sessionPath, QWidget *parent = nullptr);

    ~SpiderWidget() override;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void newDeal(int number, int suits, bool faceUp);
    bool confirmReplace();
    void play(Spider::Move move);
    // Pass the winning path from the new position when it is already known.
    void positionChanged(QList<Spider::Move> solution = {});
    QList<Spider::Move> solutionAfter(Spider::Move move) const;
    void showHint();
    void clearHint();
    void presentMove(Spider::Move move, const QString &description);
    void findSolution();
    void finishSearch();
    void scheduleSearch();
    void startSearch();
    void cancelSearch();
    QString solvabilityText() const;
    void showStatistics();

    QString variantKey() const;
    void countAttempt();
    void checkWin();
    qint64 elapsed() const;
    void updateClock();
    void refresh();
    void refreshStatus();
    void load();
    void save();

    QString m_sessionPath;
    Spider::Game m_game;
    SpiderBoard *m_board;
    QLabel *m_heading;
    QLabel *m_completed;
    QLabel *m_status;
    GameButton *m_stock;
    QPushButton *m_undo;
    QPushButton *m_redo;
    QPushButton *m_hint;
    QAction *m_faceUp;
    QAction *m_solve;
    QAction *m_step;
    QList<QAction *> m_difficulty;
    QString m_message;
    QString m_saveError;

    qint64 m_elapsedMs = 0;
    qint64 m_lastSavedElapsed = 0;
    QElapsedTimer m_clock;
    QJsonObject m_stats;
    bool m_attemptStarted = false;
    bool m_winRecorded = false;
    bool m_active = false;
    bool m_canSave = true;
    enum class Solvability { Checking, Solvable, Unknown, NoMoves, Won };
    Solvability m_solvability = Solvability::Checking;
    QTimer m_solverDelay;
    bool m_showSolution = false;
    QFutureWatcher<std::optional<QList<Spider::Move>>> m_solver;
    bool m_searchPending = false;
    bool m_deepSearch = false;
    // Search for a solution that does not start with the undone move.
    bool m_findAlternative = false;
    bool m_undoneMoveNeeded = false;
    bool m_acceptSearchResult = false;
    QList<Spider::Move> m_solution;
};
}
