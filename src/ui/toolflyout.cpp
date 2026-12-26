#include "toolflyout.h"

#include <QAction>
#include <QApplication>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QScreen>
#include <QToolButton>
#include <QToolTip>

ToolFlyout::ToolFlyout(QWidget* parent) : QFrame(parent, Qt::ToolTip | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("toolFlyout"));
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    setFrameShape(QFrame::StyledPanel);
    away_.setSingleShot(true);
    away_.setInterval(kLeaveDelay);
    connect(&away_, &QTimer::timeout, this, [this] { close(); });
}

void ToolFlyout::enter(QToolButton* button, QMenu* menu)
{
    if (button == openedBy()) {
        away_.stop();
        return;
    }
    // Rien sous une boîte ou un menu, dans une fenêtre inactive, ni pendant un geste
    if (!menu || button == closed_ || !button->isEnabled() || !button->isActiveWindow() || QApplication::activeModalWidget() ||
        QApplication::activePopupWidget() || QGuiApplication::mouseButtons() != Qt::NoButton) {
        if (button != closed_) close();
        return;
    }
    close();
    closed_ = nullptr;
    qDeleteAll(findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly));
    delete layout();
    auto* grid = new QGridLayout(this);
    grid->setContentsMargins(3, 3, 3, 3);
    grid->setSpacing(0);
    int row = 0;
    for (QAction* action : menu->actions()) {
        if (action->isSeparator()) {
            if (!action->text().isEmpty()) grid->addWidget(new QLabel(action->text()), row++, 0, 1, 2);
            continue;
        }
        const QString name = action->text().section(QLatin1Char('\t'), 0, 0), keys = action->text().section(QLatin1Char('\t'), 1);
        auto* entry = new QToolButton;
        entry->setIcon(action->icon());
        entry->setText(name);
        entry->setAccessibleName(name);
        entry->setToolTip(menu->toolTipsVisible() ? action->toolTip() : QString());
        entry->setEnabled(action->isEnabled());
        entry->setCheckable(action->isCheckable());
        entry->setChecked(action->isChecked());
        entry->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        entry->setAutoRaise(true);
        entry->setFocusPolicy(Qt::NoFocus);
        entry->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(entry, &QToolButton::clicked, this, [this, action = QPointer(action)] {
            close(true);
            if (action) action->trigger();
        });
        grid->addWidget(entry, row, 0);
        if (!keys.isEmpty()) grid->addWidget(new QLabel(keys), row, 1);
        ++row;
    }
    button_ = button;
    adjustSize();
    // À droite du bouton, ou à gauche quand l'écran manque
    const QRect of(button->mapToGlobal(QPoint()), button->size());
    QPoint at = of.topRight() + QPoint(1, 0);
    if (const QScreen* screen = button->screen()) {
        const QRect all = screen->availableGeometry();
        if (at.x() + width() > all.right()) at.setX(of.left() - width());
        at.setY(std::max(all.top(), std::min(at.y(), all.bottom() - height() + 1)));
    }
    move(at);
    QToolTip::hideText(); // le volet tient lieu de carte pour le bouton
    show();
    qApp->installEventFilter(this);
}

void ToolFlyout::leave(QToolButton* button)
{
    if (button == closed_) closed_ = nullptr;
    if (button == openedBy()) away_.start();
}

void ToolFlyout::close(bool untilLeave)
{
    if (untilLeave) closed_ = button_;
    hide();
}

void ToolFlyout::hideEvent(QHideEvent* event)
{
    away_.stop();
    qApp->removeEventFilter(this);
    QFrame::hideEvent(event);
}

bool ToolFlyout::event(QEvent* event)
{
    if (event->type() == QEvent::Enter) away_.stop();
    else if (event->type() == QEvent::Leave && isVisible()) away_.start();
    return QFrame::event(event);
}

bool ToolFlyout::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress:
        // Un appui ailleurs le ferme et fait son effet ; sur le bouton, il ne revient qu'après une sortie
        if (auto* w = qobject_cast<QWidget*>(watched); w && w->window() != this) close(w == button_);
        break;
    case QEvent::ShortcutOverride:
        if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            event->accept();
            return true;
        }
        break;
    case QEvent::KeyPress:
        if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            close(true);
            return true;
        }
        break;
    case QEvent::WindowDeactivate:
    case QEvent::Hide:
        if (button_ && watched == (event->type() == QEvent::Hide ? static_cast<QObject*>(button_) : button_->window())) close();
        break;
    case QEvent::ApplicationDeactivate: close(); break;
    default: break;
    }
    return false;
}
