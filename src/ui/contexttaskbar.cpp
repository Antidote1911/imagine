#include "contexttaskbar.h"

#include "icons.h"

#include <QAction>
#include <QBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QToolButton>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr int kGap = 12;   // entre l'ancre et la barre
constexpr int kMargin = 6; // entre la barre et les bords de la vue

} // namespace

ContextTaskBar::Place& ContextTaskBar::sharedPlace()
{
    static Place place;
    return place;
}

ContextTaskBar::ContextTaskBar(const QString& name, QWidget* parent) : QFrame(parent), name_(name), place_(sharedPlace())
{
    setObjectName(name);
    setAccessibleName(tr("Barre des tâches contextuelle"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral("#%1 { background: #2b2b2f; border: 1px solid #45454b; border-radius: 6px; } #%1 QToolButton { color: #e8e8ea; }").arg(name));
    setCursor(Qt::ArrowCursor);
    body_ = new QHBoxLayout(this);
    body_->setContentsMargins(4, 4, 6, 4);
    body_->setSpacing(4);
    // La poignée : glisser pour déplacer la barre
    auto* grip = new QLabel;
    grip->setObjectName(name + QStringLiteral("Grip"));
    grip->setPixmap(icons::get(QStringLiteral("grip-vertical")).pixmap(16, 16));
    grip->setToolTip(tr("Déplacer la barre"));
    grip->setCursor(Qt::SizeAllCursor);
    grip->installEventFilter(this);
    grip_ = grip;
    body_->addWidget(grip);
}

QToolButton* ContextTaskBar::iconButton(const char* icon, const QString& tip)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setAutoRaise(true);
    b->setFixedSize(28, 26);
    return b;
}

QToolButton* ContextTaskBar::textButton(const QString& text, const char* icon)
{
    auto* b = new QToolButton;
    b->setText(text);
    if (icon) {
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    }
    b->setAutoRaise(true);
    b->setFixedHeight(26);
    return b;
}

QFrame* ContextTaskBar::divider()
{
    auto* f = new QFrame;
    f->setFrameShape(QFrame::VLine);
    f->setFixedWidth(9);
    f->setStyleSheet(QStringLiteral("color: #4a4a4f;"));
    return f;
}

QToolButton* ContextTaskBar::commandButton(QAction* a, const char* icon, const QString& tip)
{
    QToolButton* b = icon ? iconButton(icon, tip) : textButton(tip);
    if (!a) {
        b->setEnabled(false); // pas encore fait : présent et grisé
        return b;
    }
    b->setEnabled(a->isEnabled());
    connect(a, &QAction::changed, b, [b, a] { b->setEnabled(a->isEnabled()); });
    connect(b, &QToolButton::clicked, a, &QAction::trigger);
    return b;
}

QToolButton* ContextTaskBar::menuButton(const char* icon, const QString& tip, const QList<QAction*>& actions, QWidget* owner)
{
    QToolButton* b = iconButton(icon, tip);
    b->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(owner);
    for (QAction* a : actions) {
        if (!a) {
            menu->addSeparator();
            continue;
        }
        menu->addAction(a);
    }
    b->setMenu(menu);
    return b;
}

void ContextTaskBar::addMore(const QList<QAction*>& rows, const QList<QAction*>& leading)
{
    QToolButton* more = iconButton("ellipsis", tr("Plus d'options"));
    more->setObjectName(name_ + QStringLiteral("More"));
    more->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(more);
    menu->setObjectName(name_ + QStringLiteral("Menu"));
    if (!leading.isEmpty()) {
        menu->addActions(leading);
        menu->addSeparator();
    }
    menu->addAction(icons::get(QStringLiteral("eye-off")), tr("Masquer la barre"), this, &ContextTaskBar::hideRequested);
    QAction* reset = menu->addAction(icons::get(QStringLiteral("rotate-ccw")), tr("Réinitialiser la position de la barre"), this, &ContextTaskBar::resetPosition);
    QAction* pin = menu->addAction(icons::get(QStringLiteral("pin")), tr("Épingler la position de la barre"));
    pin->setCheckable(true);
    connect(pin, &QAction::triggered, this, [this](bool on) { setPinned(on); });
    if (!rows.isEmpty()) {
        menu->addSeparator();
        for (QAction* a : rows) {
            if (a) menu->addAction(a);
            else menu->addSeparator();
        }
    }
    connect(menu, &QMenu::aboutToShow, this, [this, reset, pin] {
        reset->setEnabled(moved());
        const QSignalBlocker b(pin);
        pin->setChecked(place_.pinned);
    });
    more->setMenu(menu);
    body_->addWidget(more);
}

QPoint ContextTaskBar::unmoved() const
{
    const QSize s = size();
    QPoint p(align_ == Align::Center ? static_cast<int>(std::lround(anchor_.center().x() - s.width() / 2.0)) : static_cast<int>(std::lround(anchor_.left())),
             static_cast<int>(std::lround(anchor_.bottom())) + kGap);
    // Au-dessus quand la place manque en bas
    if (p.y() + s.height() > view_.y() + view_.height() - kMargin && anchor_.top() - kGap - s.height() >= view_.y() + kMargin)
        p.setY(static_cast<int>(std::lround(anchor_.top())) - kGap - s.height());
    return p;
}

void ContextTaskBar::apply()
{
    const QSize s = size();
    QPoint p = place_.pinned && place_.at ? view_.topLeft() + *place_.at : unmoved() + (!place_.pinned && place_.offset ? *place_.offset : QPoint());
    // Toujours dans la vue, les bords gauche et haut d'abord
    p.setX(view_.x() + std::clamp(p.x() - view_.x(), kMargin, std::max(kMargin, view_.width() - s.width() - kMargin)));
    p.setY(view_.y() + std::clamp(p.y() - view_.y(), kMargin, std::max(kMargin, view_.height() - s.height() - kMargin)));
    if (pos() != p) move(p);
}

void ContextTaskBar::place(QRectF anchor, QRect view, const QString& context, Align align)
{
    if (context != place_.context) {
        place_.context = context;
        if (!place_.pinned) place_.offset.reset(); // un autre contexte : la barre revient à sa place
    }
    anchor_ = anchor;
    view_ = view;
    align_ = align;
    const QSize s = sizeHint().expandedTo(minimumSizeHint());
    if (size() != s) resize(s);
    apply();
}

void ContextTaskBar::setPinned(bool on)
{
    if (on == place_.pinned) return;
    place_.pinned = on;
    if (on) {
        place_.at = pos() - view_.topLeft(); // épinglée là où elle est
    } else {
        // Désépinglée : elle suit de nouveau son ancre, depuis là où elle est
        place_.at.reset();
        const QPoint d = pos() - unmoved();
        place_.offset = d.isNull() ? std::nullopt : std::optional<QPoint>(d);
    }
    emit placed();
}

void ContextTaskBar::resetPosition()
{
    place_.at.reset();
    place_.offset.reset();
    const bool pinned = std::exchange(place_.pinned, false);
    apply();
    if (pinned) emit placed();
}

void ContextTaskBar::dragTo(QPoint p)
{
    if (place_.pinned) place_.at = p - view_.topLeft();
    else place_.offset = p - unmoved();
    apply();
}

bool ContextTaskBar::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == grip_) {
        if (e->type() == QEvent::MouseButtonPress) {
            auto* m = static_cast<QMouseEvent*>(e);
            if (m->button() == Qt::LeftButton) {
                dragging_ = true;
                dragStart_ = m->globalPosition().toPoint();
                dragOrigin_ = pos();
                return true;
            }
        } else if (e->type() == QEvent::MouseMove && dragging_) {
            const QPoint d = static_cast<QMouseEvent*>(e)->globalPosition().toPoint() - dragStart_;
            if (!d.isNull()) dragTo(dragOrigin_ + d); // un appui sans glisser ne change rien
            return true;
        } else if (e->type() == QEvent::MouseButtonRelease && dragging_) {
            dragging_ = false;
            if (place_.pinned && pos() != dragOrigin_) emit placed();
            return true;
        }
    }
    return QFrame::eventFilter(watched, e);
}

QToolButton* CommandTaskBar::addCommand(QAction* a, const char* icon, const QString& tip, bool withText)
{
    QToolButton* b = withText ? textButton(tip, icon) : commandButton(nullptr, icon, tip);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    if (a) {
        b->setEnabled(a->isEnabled());
        connect(a, &QAction::changed, b, [b, a] { b->setEnabled(a->isEnabled()); });
        connect(b, &QToolButton::clicked, a, &QAction::trigger);
    } else {
        b->setEnabled(false);
    }
    body()->addWidget(b);
    return b;
}

QToolButton* CommandTaskBar::addText(const QString& text, const QString& objectName, const char* icon)
{
    QToolButton* b = textButton(text, icon);
    b->setObjectName(objectName);
    body()->addWidget(b);
    return b;
}

QToolButton* CommandTaskBar::addMenu(const char* icon, const QString& tip, const QList<QAction*>& actions)
{
    QToolButton* b = menuButton(icon, tip, actions, this);
    body()->addWidget(b);
    return b;
}

void CommandTaskBar::addWidget(QWidget* w)
{
    body()->addWidget(w);
}
