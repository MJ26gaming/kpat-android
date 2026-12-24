// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "klondikegame.h"
#include "freecellgame.h"
#include <QWidget>

class QAction;
class QLabel;
class QPushButton;

namespace Mobile
{
template<class Game>
class TableauBoard;

template<class Game>
class TableauWidget final : public QWidget
{
public:
    TableauWidget(QAction *chooseGame, QString sessionPath, QWidget *parent = nullptr);

private:
    void play(TableauMove move);
    void newDeal(int number);
    void refresh();
    bool save() const;

    QString m_path;
    QString m_notice;
    Game m_game;
    TableauBoard<Game> *m_board;
    QLabel *m_heading;
    QLabel *m_status;
    QPushButton *m_undo;
    QPushButton *m_redo;
    bool m_canSave = true;
};

using KlondikeWidget = TableauWidget<Klondike::Game>;
using FreecellWidget = TableauWidget<Freecell::Game>;
}
