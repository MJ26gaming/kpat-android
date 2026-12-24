// SPDX-License-Identifier: GPL-2.0-or-later
#include "tableauwidget.h"
#include "cardpainting.h"
#include "gamebutton.h"
#include "sessionfile.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStyleHints>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>
#include <limits>
#include <type_traits>

namespace Mobile
{
namespace
{
constexpr int MaxDeal = std::numeric_limits<int>::max();

QPushButton *control(const QString &label, QWidget *parent)
{
    return new GameButton(label, parent);
}
}

template<class Game>
class TableauBoard final : public QWidget
{
public:
    static constexpr bool HasStock = std::is_same_v<Game, Klondike::Game>;
    static constexpr int Columns = HasStock ? Klondike::Columns : Freecell::Columns;
    static constexpr int Foundation = HasStock ? Klondike::Foundation : Freecell::Foundation;
    static constexpr int Piles = HasStock ? Klondike::Piles : Freecell::Piles;

    TableauBoard(const Game &game, std::function<void(TableauMove)> play, QWidget *parent)
        : QWidget(parent)
        , m_game(game)
        , m_play(std::move(play))
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        setMinimumHeight(122);
        setObjectName(QStringLiteral("tableauBoard"));
        setAccessibleName(HasStock ? tr("Klondike tableau, stock, waste and foundations")
                                   : tr("FreeCell tableau, reserve cells and foundations"));
    }

    void clearHint()
    {
        m_motion.clear();
        m_hint.reset();
        m_pressed = {};
        m_dragging = false;
        update();
    }

    void showHint(std::optional<TableauMove> move)
    {
        m_hint = move;
        update();
    }

    void animateDeal()
    {
        const auto layout = boardLayout();
        const auto &piles = m_game.position().piles;
        const auto origin = layout.slotsByPile[Columns];
        int delay = 0;
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < Columns; ++column) {
                if (row < piles[column].size()) {
                    m_motion.add(piles[column][row], origin, layout.tableau[column][row], column, row, delay);
                    delay += HasStock ? 14 : 9;
                }
            }
        }
        m_motion.start(250);
    }

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::Hide || event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Resize) {
            m_motion.clear();
            m_dragging = false;
            m_pressed = {};
        }
        return QWidget::event(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        const auto layout = boardLayout();
        const auto &piles = m_game.position().piles;
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#145139"));
        painter.setRenderHint(QPainter::Antialiasing);
        for (int pile = 0; pile < Piles; ++pile) {
            const auto &cards = piles[pile];
            const auto slot = layout.slotsByPile[pile];
            const bool highlighted = m_hint
                && (pile == m_hint->to || (HasStock && pile == Klondike::Stock && pile == m_hint->from));
            painter.setPen(QPen(highlighted ? QColor("#f7d37a") : QColor("#80a993"), highlighted ? 2 : 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(slot, 3, 3);
            if (pile >= Columns) {
                int top = int(cards.size()) - 1;
                if (m_dragging && pile == m_pressed.pile) {
                    --top;
                }
                while (top >= 0 && m_motion.hides(pile, top)) {
                    --top;
                }
                if (top >= 0) {
                    m_cards.paint(painter, slot, cards[top], highlighted || (m_hint && m_hint->from == pile));
                } else if ((HasStock && pile == Klondike::Stock) || pile >= Foundation) {
                    const auto symbol = pile < Foundation ? QStringLiteral("↻")
                                                          : QStringLiteral("♣♦♥♠").mid(pile - Foundation, 1);
                    painter.drawText(slot, Qt::AlignCenter, symbol);
                }
                continue;
            }
            for (int row = 0; row < cards.size(); ++row) {
                if (m_motion.hides(pile, row) || (m_dragging && pile == m_pressed.pile && row >= m_pressed.row)) {
                    break;
                }
                const auto &rect = layout.tableau[pile][row];
                if (event->rect().intersects(rect.toAlignedRect().adjusted(-2, -2, 2, 2))) {
                    m_cards.paint(painter, rect, cards[row], m_hint && m_hint->from == pile && row >= m_hint->row);
                }
            }
        }
        m_motion.paint(painter, m_cards);
        if (m_dragging && m_pressed.pile >= 0) {
            const auto &cards = piles[m_pressed.pile];
            const auto size = layout.slotsByPile[0].size();
            QPointF origin = dragOrigin(size);
            for (int row = m_pressed.row; row < cards.size(); ++row) {
                m_cards.paint(painter, QRectF(origin, size), cards[row], true);
                origin.ry() += size.height() * .28;
            }
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            clearHint();
            m_pressed = hit(event->position());
            m_origin = event->position();
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_pressed.pile >= 0 && m_pressed.row >= m_game.position().movableFrom(m_pressed.pile)
            && m_pressed.row < m_game.position().piles[m_pressed.pile].size()
            && (event->position() - m_origin).manhattanLength() >= QGuiApplication::styleHints()->startDragDistance()) {
            m_dragging = true;
            m_pointer = event->position();
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        const auto from = m_pressed;
        const auto target = hit(event->position());
        const bool dragged = m_dragging;
        m_dragging = false;
        clearHint();
        if (from.pile < 0) {
            return;
        }
        if (dragged) {
            if (target.pile >= 0) {
                submit({from.pile, from.row, target.pile}, true);
            }
        } else if (from.pile == target.pile && from.row == target.row) {
            if (HasStock && from.pile == Klondike::Stock) {
                submit({Klondike::Stock, -1, Klondike::Waste}, false);
            } else if (const auto move = m_game.position().preferredMove(from.pile, from.row)) {
                submit(*move, false);
            }
        }
    }

private:
    struct Location {
        int pile = -1;
        int row = -1;
    };

    struct Layout {
        std::array<QRectF, Piles> slotsByPile;
        std::array<QList<QRectF>, Columns> tableau;
    };

    QPointF dragOrigin(QSizeF size) const
    {
        return m_pointer - QPointF(size.width() / 2, size.height() + 12);
    }

    void submit(TableauMove move, bool dragged)
    {
        const auto before = boardLayout();
        const auto &piles = m_game.position().piles;
        const bool draw = HasStock && move.from == Klondike::Stock;
        const bool recycle = draw && piles[move.from].isEmpty();
        const int count = draw ? 1 : int(piles[move.from].size()) - move.row;
        const int first = recycle ? 0 : int(piles[move.to].size());
        const int cursor = m_game.moveCount();
        m_play(move);
        if (m_game.moveCount() == cursor) {
            return;
        }
        const auto after = boardLayout();
        const auto size = before.slotsByPile[0].size();
        if (recycle) {
            std::swap(move.from, move.to);
        }
        const auto &cards = m_game.position().piles[move.to];
        for (int i = 0; i < count; ++i) {
            auto from = move.from < Columns ? before.tableau[move.from][move.row + i] : before.slotsByPile[move.from];
            if (dragged) {
                from.moveTopLeft(dragOrigin(size) + QPointF(0, i * size.height() * .28));
            }
            const auto to = move.to < Columns ? after.tableau[move.to][first + i] : after.slotsByPile[move.to];
            const int row = first + i;
            m_motion.add(recycle ? cards.back() : cards[row], from, to, move.to, row);
        }
        m_motion.start(dragged ? 140 : 210, dragged);
    }

    Layout boardLayout() const
    {
        Layout result;
        const qreal span = std::min(qreal(width() - 8), height() * 2.0);
        const qreal stride = span / Columns;
        const qreal left = (width() - span) / 2;
        const QSizeF card(std::max(qreal(1), stride - 4), stride * 1.32);
        const auto slot = [left, stride, card](int column, qreal y) { return QRectF({left + column * stride + 2, y}, card); };
        if constexpr (HasStock) {
            result.slotsByPile[Klondike::Stock] = slot(0, 4);
            result.slotsByPile[Klondike::Waste] = slot(1, 4);
        } else {
            for (int cell = 0; cell < 4; ++cell) {
                result.slotsByPile[Freecell::Reserve + cell] = slot(cell, 4);
            }
        }
        for (int suit = 0; suit < 4; ++suit) {
            result.slotsByPile[Foundation + suit] = slot(suit + Columns - 4, 4);
        }
        const qreal top = card.height() + 14;
        for (int column = 0; column < Columns; ++column) {
            result.slotsByPile[column] = slot(column, top);
            const auto &cards = m_game.position().piles[column];
            qreal spread = 0;
            for (int row = 0; row + 1 < cards.size(); ++row) {
                spread += faceUp(cards[row]) ? .39 : .19;
            }
            const qreal step = spread > 0 ? std::clamp((height() - top - card.height()) / spread, qreal(0), card.height()) : 0;
            qreal y = top;
            for (const auto value : cards) {
                result.tableau[column].append(slot(column, y));
                y += step * (faceUp(value) ? .39 : .19);
            }
        }
        return result;
    }

    Location hit(QPointF point) const
    {
        const auto layout = boardLayout();
        for (int pile = 0; pile < Piles; ++pile) {
            auto target = layout.slotsByPile[pile].adjusted(-2, 0, 2, 0);
            if (pile < Columns) {
                target.setBottom(height());
            }
            if (!target.contains(point)) {
                continue;
            }
            if (pile >= Columns) {
                return {pile, int(m_game.position().piles[pile].size()) - 1};
            }
            for (int row = int(layout.tableau[pile].size()) - 1; row >= 0; --row) {
                if (layout.tableau[pile][row].adjusted(-2, 0, 2, 0).contains(point)) {
                    return {pile, row};
                }
            }
            return {pile, -1};
        }
        return {};
    }

    CardPainter m_cards;
    CardMotion m_motion{this};
    const Game &m_game;
    std::function<void(TableauMove)> m_play;
    std::optional<TableauMove> m_hint;
    Location m_pressed;
    QPointF m_origin;
    QPointF m_pointer;
    bool m_dragging = false;
};

template<class Game>
TableauWidget<Game>::TableauWidget(QAction *chooseGame, QString sessionPath, QWidget *parent)
    : QWidget(parent)
    , m_path(std::move(sessionPath))
    , m_game(QRandomGenerator::global()->bounded(1, MaxDeal))
{
    QFile file(m_path);
    if (file.exists()) {
        auto loaded = file.open(QIODevice::ReadOnly) && file.size() <= 4 * 1024 * 1024
            ? Game::fromJson(QJsonDocument::fromJson(file.readAll()).object()) : std::nullopt;
        if (loaded) {
            m_game = std::move(*loaded);
        } else {
            file.close();
            m_canSave = setAsideSession(m_path);
            if (m_canSave) {
                m_notice = tr("Saved session was unreadable. Started a new deal.");
            }
        }
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);
    auto *header = new QHBoxLayout;
    m_heading = new QLabel(this);
    m_heading->setObjectName(QStringLiteral("gameHeading"));
    header->addWidget(m_heading, 1);
    auto *options = control(QStringLiteral("⋯"), this);
    options->setObjectName(QStringLiteral("settings"));
    options->setAccessibleName(tr("Game settings"));
    options->setMinimumWidth(44);
    auto *menu = new QMenu(options);
    options->setMenu(menu);
    menu->addAction(tr("Numbered deal…"), this, [this] {
        bool accepted;
        const int number = QInputDialog::getInt(this, tr("Numbered deal"), tr("Deal number"), m_game.number(), 1, MaxDeal, 1, &accepted);
        if (accepted) {
            newDeal(number);
        }
    });
    menu->addAction(tr("Restart deal"), this, [this] { newDeal(m_game.number()); });
    header->addWidget(options);
    layout->addLayout(header);

    m_board = new TableauBoard<Game>(m_game, [this](TableauMove move) { play(move); }, this);
    layout->addWidget(m_board, 1);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("status"));
    m_status->setAlignment(Qt::AlignCenter);
    m_status->setWordWrap(true);
    m_status->setMinimumHeight(36);
    layout->addWidget(m_status);

    auto *footer = new QHBoxLayout;
    footer->setSpacing(3);
    auto *games = control(chooseGame->text(), this);
    auto *fresh = control(tr("New"), this);
    m_undo = control(tr("Undo"), this);
    m_redo = control(tr("Redo"), this);
    auto *hint = control(tr("Hint"), this);
    connect(games, &QPushButton::clicked, chooseGame, &QAction::trigger);
    connect(fresh, &QPushButton::clicked, this, [this] { newDeal(QRandomGenerator::global()->bounded(1, MaxDeal)); });
    connect(m_undo, &QPushButton::clicked, this, [this] { if (m_game.undo()) refresh(); });
    connect(m_redo, &QPushButton::clicked, this, [this] { if (m_game.redo()) refresh(); });
    connect(hint, &QPushButton::clicked, this, [this] {
        const auto move = m_game.position().hint();
        refresh();
        m_board->showHint(move);
        if (TableauBoard<Game>::HasStock && move && move->from == Klondike::Stock) {
            m_status->setText(m_status->text() + tr(" · Tap stock"));
        } else if (!move && !m_game.position().won()) {
            m_status->setText(m_status->text() + tr(" · No useful move found"));
        }
    });
    for (auto *button : {games, fresh, m_undo, m_redo, hint}) {
        footer->addWidget(button, 1);
    }
    layout->addLayout(footer);
    refresh();
}

template<class Game>
void TableauWidget<Game>::play(TableauMove move)
{
    if (m_game.play(move)) {
        m_notice.clear();
        refresh();
    } else if (!TableauBoard<Game>::HasStock || move.from != Klondike::Stock) {
        m_status->setText(tr("That move is blocked."));
    }
}

template<class Game>
void TableauWidget<Game>::newDeal(int number)
{
    if ((m_game.canUndo() || m_game.canRedo()) && !m_game.position().won()
        && QMessageBox::question(this, tr("Replace current progress?"), tr("Your moves in this deal will be cleared."),
                                 QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    m_game = Game(number);
    m_notice.clear();
    refresh();
    m_board->animateDeal();
}

template<class Game>
void TableauWidget<Game>::refresh()
{
    m_heading->setText((TableauBoard<Game>::HasStock ? tr("Klondike · Draw one · #%1")
                                                     : tr("FreeCell · #%1")).arg(m_game.number()));
    m_undo->setEnabled(m_game.canUndo());
    m_redo->setEnabled(m_game.canRedo());
    m_board->clearHint();
    const bool saved = save();
    auto status = tr("Moves %1").arg(m_game.moveCount());
    if (m_game.position().won()) {
        status += tr(" · Deal won");
    }
    if (!m_canSave) {
        status += tr(" · Saved session unreadable");
    } else if (!saved) {
        status += tr(" · Could not save");
    }
    if (!m_notice.isEmpty()) {
        status += QLatin1Char('\n') + m_notice;
    }
    m_status->setText(status);
}

template<class Game>
bool TableauWidget<Game>::save() const
{
    if (!m_canSave) {
        return false;
    }
    const auto data = QJsonDocument(m_game.toJson()).toJson(QJsonDocument::Compact);
    QSaveFile file(m_path);
    return QDir().mkpath(QFileInfo(m_path).absolutePath()) && file.open(QIODevice::WriteOnly)
        && file.write(data) == data.size() && file.commit();
}
template class TableauWidget<Klondike::Game>;
template class TableauWidget<Freecell::Game>;
}
