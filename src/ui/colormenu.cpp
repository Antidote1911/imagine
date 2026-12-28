#include "colormenu.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QSet>
#include <QStyleOptionMenuItem>
#include <QTimer>

#include <iterator>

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
        revealed_ = false;
        for (QAction* a : actions()) putAway(a, false);
    });
}

void ColorMenu::putAway(QAction* action, bool away)
{
    static constexpr const char* kAway = "imagineAway";
    if (away == action->property(kAway).toBool() || (away && !action->isVisible())) return;
    action->setProperty(kAway, away);
    action->setVisible(!away && !action->property(kAbsent).toBool());
}

QStringList ColorMenu::colorNames()
{
    return {tr("Aucune"), tr("Rouge"), tr("Orange"), tr("Jaune"), tr("Vert"), tr("Bleu"), tr("Violet"), tr("Gris"),
            tr("Vert d'eau"), tr("Indigo"), tr("Magenta"), tr("Fuchsia")};
}

QColor ColorMenu::color(int index)
{
    static const QColor colors[] = {QColor(), QColor(0xe0, 0x4a, 0x4a), QColor(0xe8, 0x8a, 0x2e), QColor(0xe6, 0xcc, 0x3a),
                                    QColor(0x5c, 0xb8, 0x5c), QColor(0x4a, 0x86, 0xd8), QColor(0x9c, 0x6a, 0xd0), QColor(0x8c, 0x8c, 0x8c),
                                    QColor(0x3c, 0xaa, 0xa0), QColor(0x46, 0x4b, 0xc8), QColor(0xc8, 0x3c, 0x7d), QColor(0xb4, 0x3c, 0xb4)};
    return index > 0 && index < static_cast<int>(std::size(colors)) ? colors[index] : QColor();
}

QColor ColorMenu::swatch(int index)
{
    static const QColor colors[] = {QColor(), QColor(243, 197, 198), QColor(243, 223, 197), QColor(237, 243, 197), QColor(198, 243, 197), QColor(197, 217, 243),
                                    QColor(218, 197, 243), QColor(221, 221, 221), QColor(205, 255, 252), QColor(183, 185, 247), QColor(233, 161, 193), QColor(221, 172, 221)};
    return index > 0 && index < static_cast<int>(std::size(colors)) ? colors[index] : QColor();
}

// Photoshop n'offre pas de masquer ces commandes ; leur couleur se choisit (PhotoCraft #14335)
bool ColorMenu::hideable(const QString& id)
{
    static const QSet<QString> kept{QStringLiteral("file.close"), QStringLiteral("file.save"), QStringLiteral("file.saveAs"), QStringLiteral("file.saveACopy"),
                                    QStringLiteral("file.exit"), QStringLiteral("file.openRecent.clear"), QStringLiteral("edit.menus"),
                                    QStringLiteral("File > Open Recent")}; // Effacer la liste partirait avec lui (#14338)
    return !kept.contains(id);
}

const QList<int>& ColorMenu::colorOrder()
{
    static const QList<int> order{0, 1, 2, 3, 4, 8, 5, 9, 10, 11, 6, 7};
    return order;
}

void ColorMenu::prepare()
{
    // Les commandes masquées, puis « Afficher tous les éléments de menu » s'il y en a
    if (auto* parent = qobject_cast<ColorMenu*>(parentWidget()); parent && parent->revealed_) revealed_ = true;
    bool hidden = false;
    for (QAction* a : actions()) {
        if (a == showAll_ || a == showAllSeparator_) continue;
        // Les actions masquées par le document ou par un préréglage supprimé gardent leur visibilité.
        if (a->property(kHidden).toBool() && !a->property(kAbsent).toBool()) {
            putAway(a, !revealed_);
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
        putAway(a, false);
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

void ColorMenu::initStyleOption(QStyleOptionMenuItem* option, const QAction* action) const
{
    QMenu::initStyleOption(option, action);
    if (!option->checked || !action->property(kDash).toBool()) return;
    // Changer seulement le dessin de la case, sans décocher la commande ni toucher à son raccourci.
    static const QIcon dash(QStringLiteral(":/theme/minus.svg"));
    option->checked = false;
    option->icon = dash;
}

void ColorMenu::paintEvent(QPaintEvent* e)
{
    QMenu::paintEvent(e);
    if (!showColors) return; // PhotoCraft #25065
    QPainter p(this);
    for (QAction* a : actions()) {
        const int c = a->property(kColor).toInt();
        if (c <= 0 || !a->isVisible()) continue;
        QColor tint = color(c);
        tint.setAlpha(90); // le fond teinté, le texte reste lisible
        p.fillRect(actionGeometry(a), tint);
    }
}
