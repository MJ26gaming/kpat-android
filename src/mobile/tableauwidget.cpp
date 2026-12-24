// SPDX-License-Identifier: GPL-2.0-or-later
#include "tableauwidget.h"
#include "cardstage.h"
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
        if (m_hint) {
            m_hint.reset();
            m_hintTicker.stop();
            update();
        }
    }

    void showHint(std::optional<TableauMove> move)
    {
        clearHint();
        if (move) {
            m_hint = move;
            m_hintElapsed = 0;
            m_hintTicker.start();
            update();
        }
    }

    // Moves the cards to where the game has already put them.
    void animateChange(bool reverse)
    {
        cancelPress();
        m_layout = boardLayout();
        auto change = m_stage.difference(m_layout.cards);
        change.reverse = reverse;
        change.travel = m_dropped ? Style::Drop : reverse ? Style::Undo : Style::Move;
        m_dropped = false;
        m_stage.change(m_layout.cards, change);
    }

    void animateDeal()
    {
        cancelPress();
        m_layout = boardLayout();
        const auto origin = m_layout.slotsByPile[Columns].topLeft();
        CardStage::Change change;
        change.reverse = true;
        int order = 0;
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < Columns; ++column) {
                if (row < m_layout.cards[column].size()) {
                    change.arrivals.append({{column, row}, {}, origin, order++ * Style::NewDealStagger, Style::NewDealTravel, true});
                }
            }
        }
        m_stage.change(m_layout.cards, change);
    }

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::Hide || event->type() == QEvent::WindowDeactivate) {
            cancelPress();
            m_stage.finish();
        } else if (event->type() == QEvent::Resize) {
            cancelPress();
            const auto previous = m_layout.slotsByPile[0].size();
            m_layout = boardLayout();
            if (m_stage.isMoving() && previous == m_layout.slotsByPile[0].size()) {
                m_stage.change(m_layout.cards, {});
            } else {
                m_stage.place(m_layout.cards, m_layout.slotsByPile[0].size());
            }
        }
        return QWidget::event(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QPainter painter(this);
        painter.setClipRect(event->rect());
        painter.fillRect(event->rect(), Style::Felt);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#80a993"), 1));
        for (int pile = 0; pile < Piles; ++pile) {
            const auto &slot = m_layout.slotsByPile[pile];
            painter.drawRoundedRect(slot, 3, 3);
            if ((HasStock && pile == Klondike::Stock) || pile >= Foundation) {
                painter.drawText(slot, Qt::AlignCenter, pile < Foundation ? QStringLiteral("↻")
                                                                          : QStringLiteral("♣♦♥♠").mid(pile - Foundation, 1));
            }
        }
        m_stage.paint(painter, [this](QPainter &under) {
            for (int pile = 0; m_dragging && pile < Piles; ++pile) {
                if (m_legal[pile]) {
                    under.setOpacity(pile == m_dropPile ? 1 : .38);
                    paintHighlight(under, endOf(pile), Style::Destination, pile == m_dropPile ? .8 : 0);
                }
            }
            under.setOpacity(1);
        });
        if (m_hint) {
            const bool draw = HasStock && m_hint->from == Klondike::Stock;
            const auto source = draw ? m_layout.slotsByPile[m_hint->from] : m_stage.restingRect({m_hint->from, m_hint->row});
            paintHighlight(painter, source, Style::Source, Style::pulse(m_hintElapsed));
            if (!draw) {
                paintHighlight(painter, endOf(m_hint->to), Style::Destination, Style::pulse(m_hintElapsed - Style::PulseOffset));
            }
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            clearHint();
            m_pressed = hit(event->position());
            m_origin = event->position();
            m_dropped = false;
            if (m_pressed.pile >= 0 && !(HasStock && m_pressed.pile == Klondike::Stock)
                && m_pressed.row >= std::max(0, m_game.position().movableFrom(m_pressed.pile))
                && m_pressed.row < m_game.position().piles[m_pressed.pile].size()) {
                m_stage.hold(m_pressed);
            }
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const auto point = event->position();
        m_stage.drag(point - m_origin);
        if (!m_dragging && m_stage.isHolding()
            && (point - m_origin).manhattanLength() >= QGuiApplication::styleHints()->startDragDistance()) {
            m_dragging = true;
            for (int pile = 0; pile < Piles; ++pile) {
                m_legal[pile] = m_game.position().canApply({m_pressed.pile, m_pressed.row, pile});
            }
        }
        if (m_dragging) {
            m_dropPile = hit(point).pile;
            if (m_dropPile < 0 || !m_legal[m_dropPile]) {
                // The finger may hold the stack near its edge.
                const int covered = hit({m_stage.heldRect().center().x(), point.y()}).pile;
                m_dropPile = covered >= 0 && m_legal[covered] ? covered : m_dropPile;
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || m_pressed.pile < 0) {
            return;
        }
        mouseMoveEvent(event);
        const auto from = m_pressed;
        const int destination = m_dropPile;
        const bool dragged = m_dragging;
        cancelPress();
        if (dragged) {
            if (destination >= 0 && destination != from.pile) {
                m_dropped = m_game.position().canApply({from.pile, from.row, destination});
                m_play({from.pile, from.row, destination});
            }
        } else if (hit(event->position()) == from) {
            if (HasStock && from.pile == Klondike::Stock) {
                m_play({Klondike::Stock, -1, Klondike::Waste});
            } else if (const auto move = m_game.position().preferredMove(from.pile, from.row)) {
                m_play(*move);
            } else if (from.row >= 0) {
                m_stage.shake(from);
            }
        }
    }

private:
    struct Layout {
        std::array<QRectF, Piles> slotsByPile;
        CardStage::Scene cards;
    };

    void cancelPress()
    {
        m_pressed = {};
        m_dragging = false;
        m_dropPile = -1;
        m_stage.release();
        update();
    }

    // The last card of a pile, or its empty slot.
    QRectF endOf(int pile) const
    {
        const auto &cards = m_layout.cards[pile];
        return cards.isEmpty() ? m_layout.slotsByPile[pile] : QRectF(cards.back().point, m_layout.slotsByPile[pile].size());
    }

    Layout boardLayout() const
    {
        Layout result;
        const qreal span = std::min(qreal(width() - 8), height() * 2.0);
        const qreal stride = span / Columns;
        const qreal left = (width() - span) / 2;
        const QSizeF card(std::max(qreal(1), stride - 4), stride * 1.32);
        const auto slot = [this, left, stride, card](int column, qreal y) {
            return QRectF(m_stage.aligned({left + column * stride + 2, y}), card);
        };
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
            QList<CardStage::Placed> pile;
            for (const auto value : cards) {
                pile.append({value, slot(column, y).topLeft()});
                y += step * (faceUp(value) ? .39 : .19);
            }
            result.cards.append(pile);
        }
        for (int pile = Columns; pile < Piles; ++pile) {
            QList<CardStage::Placed> cards;
            for (const auto value : m_game.position().piles[pile]) {
                cards.append({value, result.slotsByPile[pile].topLeft()});
            }
            result.cards.append(cards);
        }
        return result;
    }

    Spot hit(QPointF point) const
    {
        const auto &layout = m_layout;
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
            for (int row = int(layout.cards[pile].size()) - 1; row >= 0; --row) {
                if (QRectF(layout.cards[pile][row].point, layout.slotsByPile[pile].size()).adjusted(-2, 0, 2, 0).contains(point)) {
                    return {pile, row};
                }
            }
            return {pile, -1};
        }
        return {};
    }

    CardStage m_stage{this};
    Layout m_layout;
    const Game &m_game;
    std::function<void(TableauMove)> m_play;
    std::optional<TableauMove> m_hint;
    qreal m_hintElapsed = 0;
    FrameTicker m_hintTicker{[this](qreal elapsed) {
        m_hintElapsed += elapsed;
        if (m_hintElapsed > (Style::Pulses + 1) * Style::PulsePeriod + Style::PulseOffset) {
            m_hintTicker.stop();
        }
        update();
    }};
    std::array<bool, Piles> m_legal{};
    Spot m_pressed;
    QPointF m_origin;
    int m_dropPile = -1;
    bool m_dragging = false;
    bool m_dropped = false;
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
    m_status->setMinimumHeight(2 * m_status->fontMetrics().lineSpacing() + 4);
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
    connect(m_undo, &QPushButton::clicked, this, [this] { if (m_game.undo()) { refresh(); m_board->animateChange(true); } });
    connect(m_redo, &QPushButton::clicked, this, [this] { if (m_game.redo()) { refresh(); m_board->animateChange(true); } });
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
        m_board->animateChange(false);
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
