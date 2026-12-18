#include "colormenu.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QTimer>

void ColorMenuBar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && event->modifiers().testFlag(Qt::ControlModifier))
        if (QAction* action = actionAt(event->position().toPoint()); action && action->isEnabled())
            if (auto* menu = qobject_cast<ColorMenu*>(action->menu())) menu->revealForOpening();
    QMenuBar::mousePressEvent(event);
}

ColorMenu::ColorMenu(const QString& title, QWidget* parent) : QMenu(title, parent)
{
    connect(this, &QMenu::aboutToShow, this, &ColorMenu::prepare);
    connect(this, &QMenu::aboutToHide, this, [this] {
        if (!revealed_) return;
        // Refermé : les commandes masquées le redeviennent
        revealed_ = false;
        for (QAction* a : actions())
            if (a->property(kHidden).toBool()) a->setVisible(false);
    });
}

QStringList ColorMenu::colorNames()
{
    return {tr("Aucune"), tr("Rouge"), tr("Orange"), tr("Jaune"), tr("Vert"), tr("Bleu"), tr("Violet"), tr("Gris")};
}

QColor ColorMenu::color(int index)
{
    static const QColor colors[] = {QColor(), QColor(0xe0, 0x4a, 0x4a), QColor(0xe8, 0x8a, 0x2e), QColor(0xe6, 0xcc, 0x3a),
                                    QColor(0x5c, 0xb8, 0x5c), QColor(0x4a, 0x86, 0xd8), QColor(0x9c, 0x6a, 0xd0), QColor(0x8c, 0x8c, 0x8c)};
    return index > 0 && index < 8 ? colors[index] : QColor();
}

void ColorMenu::prepare()
{
    // Les commandes masquées, puis « Afficher tous les éléments de menu » s'il y en a
    if (auto* parent = qobject_cast<ColorMenu*>(parentWidget()); parent && parent->revealed_) revealed_ = true;
    bool hidden = false;
    for (QAction* a : actions()) {
        if (a == showAll_ || a == showAllSeparator_) continue;
        // Les actions masquées par le document ou par un préréglage supprimé gardent leur visibilité.
        if (a->property(kHidden).toBool()) {
            a->setVisible(revealed_);
            hidden = true;
        }
    }
    if (hidden && !showAll_) {
        showAllSeparator_ = addSeparator();
        showAll_ = addAction(tr("Afficher tous les éléments de menu"));
        connect(showAll_, &QAction::triggered, this, &ColorMenu::revealAll);
    }
    if (showAll_) {
        showAll_->setVisible(hidden && !revealed_);
        showAllSeparator_->setVisible(hidden && !revealed_);
    }
}

void ColorMenu::revealForOpening()
{
    revealed_ = true;
    for (QAction* a : actions())
        if (a->property(kHidden).toBool()) a->setVisible(true);
    if (showAll_) {
        showAll_->setVisible(false);
        showAllSeparator_->setVisible(false);
    }
}

void ColorMenu::revealAll()
{
    // Même depuis un sous-menu, rouvrir le menu de la barre et transmettre le choix à ses sous-menus.
    auto* top = this;
    while (auto* parent = qobject_cast<ColorMenu*>(top->parentWidget())) top = parent;
    top->revealForOpening();
    QTimer::singleShot(0, top, [top, at = top->pos()] {
        if (top->revealed_ && !top->isVisible()) top->popup(at);
    });
}

void ColorMenu::paintEvent(QPaintEvent* e)
{
    QMenu::paintEvent(e);
    QPainter p(this);
    for (QAction* a : actions()) {
        const int c = a->property(kColor).toInt();
        if (c <= 0 || !a->isVisible()) continue;
        QColor tint = color(c);
        tint.setAlpha(90); // le fond teinté, le texte reste lisible
        p.fillRect(actionGeometry(a), tint);
    }
}
