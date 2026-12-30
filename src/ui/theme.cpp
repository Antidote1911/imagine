#include "theme.h"

#include "menukeys.h"
#include "screenfit.h"

#include <QApplication>
#include <QKeySequence>
#include <QPalette>
#include <QMenu>
#include <QMenuBar>
#include <QProxyStyle>
#include <QScreen>
#include <QTimer>
#include <QToolTip>
#include <QString>
#include <QStyleFactory>
#include <QStyleOption>

#include <array>

// Couleurs de la palette sombre « Pro » de PhotoCraft (la plus sombre des quatre de Photoshop) : fond des
// panneaux 50, zone de travail 40, joints 30, champs 36 bordés de 74, accent bleu (55, 142, 240).
namespace theme {

QColor pathColor(const QColor& chosen)
{
    return chosen.isValid() ? chosen : QApplication::palette().color(QPalette::Active, QPalette::Highlight);
}

namespace {
// Les noms des touches de modification d'un raccourci déjà en toutes lettres, remis dans l'ordre
QString inOrder(const QString& native)
{
#ifndef Q_OS_MACOS
    static const QStringList names = [] {
        QStringList out;
        for (const auto m : {Qt::MetaModifier, Qt::AltModifier, Qt::ShiftModifier, Qt::ControlModifier}) out << QKeySequence(QKeyCombination(m, Qt::Key_F1)).toString(QKeySequence::NativeText).chopped(2);
        return out;
    }();
    if (native.contains(QLatin1String(", "))) return native;
    std::array<bool, 4> held{};
    QString key = native;
    for (int i = 0; i < names.size(); ++i)
        if (!held[size_t(i)] && key.size() > names[i].size() && key.startsWith(names[i])) {
            held[size_t(i)] = true;
            key.remove(0, names[i].size());
            i = -1;
        }
    for (int i = int(names.size()); i-- > 0;)
        if (held[size_t(i)]) key.prepend(names[i]);
    return key;
#else
    return native;
#endif
}

const QColor kWindow(50, 50, 50);
const QColor kBase(36, 36, 36);
const QColor kText(222, 222, 222);
const QColor kDim(128, 128, 128);
const QColor kAccent(55, 142, 240);
// Fusion, avec des menus qui défilent (flèches en haut et en bas) quand ils sont plus hauts que l'écran, comme
// Photoshop, au lieu de dépasser en bas
class MenuScrollStyle : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;
    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget, QStyleHintReturn* ret) const override
    {
        if (hint == SH_Menu_Scrollable) return 1;
        // Un clic sur la piste d'un curseur y amène la valeur, comme dans PhotoCraft
        if (hint == QStyle::SH_Slider_AbsoluteSetButtons) return Qt::LeftButton;
        // La liste d'une case d'outils s'ouvre après 0,15 s d'appui, comme dans Photoshop (PhotoCraft #4788)
        if (hint == SH_ToolButton_PopupDelay) return 150;
        // Les lettres des menus se soulignent quand le clavier peut servir (PhotoCraft #4988)
        if (hint == SH_UnderlineShortcut)
            if (const MenuKeys* keys = MenuKeys::of(widget)) return keys->underlines();
        return QProxyStyle::styleHint(hint, option, widget, ret);
    }
    void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const override
    {
        if (element == CE_MenuItem || element == CE_MenuBarItem)
            if (const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
                QStyleOptionMenuItem shown(*item);
                if (const qsizetype tab = item->text.indexOf(QLatin1Char('\t')); element == CE_MenuItem && tab >= 0)
                    shown.text = item->text.left(tab + 1) + inOrder(item->text.mid(tab + 1));
                if (const MenuKeys* keys = MenuKeys::of(widget); keys && keys->underlines()) {
                    const auto* menu = qobject_cast<const QMenu*>(widget);
                    const auto* bar = qobject_cast<const QMenuBar*>(widget);
                    const QAction* row = menu ? menu->actionAt(item->rect.center()) : bar ? bar->actionAt(item->rect.center()) : nullptr;
                    shown.text = MenuKeys::marked(shown.text, MenuKeys::letters(widget->actions()).value(row));
                }
                return QProxyStyle::drawControl(element, &shown, painter, widget);
            }
        QProxyStyle::drawControl(element, option, painter, widget);
    }
};

// Après l'ouverture d'un menu, un changement de thème ou de style (envoyé par X11 juste après l'affichage) fait
// reprendre au menu toute sa hauteur (QMenu::changeEvent), même s'il est plus haut que l'écran : il dépasse alors
// en bas. Un menu ouvert qui grandit ainsi est ramené dans l'écran ; ses flèches de défilement restent actives. À
// l'ouverture aussi : Qt laisse parfois dépasser de deux pixels un menu qui défile.
class MenuHeightGuard : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        const QEvent::Type type = event->type();
        if (type != QEvent::Resize && type != QEvent::Move && type != QEvent::Show) return false;
        auto* menu = qobject_cast<QMenu*>(watched);
        if (!menu) return false;
        fit(menu);
        // La position définitive n'est connue qu'après l'affichage (sans événement Move sous certains systèmes)
        if (type == QEvent::Show) QTimer::singleShot(0, menu, [menu] { fit(menu); });
        return false;
    }

private:
    static void fit(QMenu* menu)
    {
        if (!menu->isVisible() || !menu->screen()) return;
        const QRect screen = menu->screen()->availableGeometry();
        const int room = screen.bottom() + 1 - menu->y();
        if (room > 0 && menu->height() > room) menu->resize(menu->width(), room);
    }
};
} // namespace

QString shownKeys(const QKeySequence& keys) { return inOrder(keys.toString(QKeySequence::NativeText)); }

void apply(QApplication& app)
{
    static MenuHeightGuard* guard = nullptr;
    if (!guard) {
        guard = new MenuHeightGuard(&app);
        app.installEventFilter(guard);
        screenfit::install(&app);
    }
    app.setStyle(new MenuScrollStyle(QStyleFactory::create(QStringLiteral("Fusion"))));
    QPalette p;
    p.setColor(QPalette::Window, kWindow);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, kBase);
    p.setColor(QPalette::AlternateBase, kWindow);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Button, kWindow);
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::ToolTipBase, kWindow);
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::PlaceholderText, kDim);
    p.setColor(QPalette::Highlight, kAccent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, kAccent);
    p.setColor(QPalette::Light, QColor(66, 66, 66));
    p.setColor(QPalette::Midlight, QColor(60, 60, 60));
    p.setColor(QPalette::Mid, QColor(40, 40, 40));
    p.setColor(QPalette::Dark, QColor(30, 30, 30));
    p.setColor(QPalette::Shadow, QColor(20, 20, 20));
    for (QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, kDim);
    app.setPalette(p);
    // Le thème du bureau donne aux bulles leur propre palette (texte noir sous GTK) : celle d'Imagine la remplace
    QPalette tip = p;
    for (QPalette::ColorGroup g : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        tip.setColor(g, QPalette::ToolTipBase, kWindow);
        tip.setColor(g, QPalette::ToolTipText, kText);
        tip.setColor(g, QPalette::Window, kWindow);
        tip.setColor(g, QPalette::WindowText, kText);
    }
    QToolTip::setPalette(tip);
    app.setStyleSheet(QStringLiteral(
        // Bulles d'aide : texte clair sur fond sombre, quelles que soient les couleurs du thème du bureau (GTK…)
        "QToolTip { color: #dedede; background-color: #323232; border: 1px solid #4a4a4a; padding: 3px; }"
        "QToolBar { background: #323232; border: none; spacing: 2px; padding: 3px; }" // opaque : posée sur l'image quand elle flotte
        "QToolBar QToolButton { padding: 5px 8px; border-radius: 4px; }"
        "QToolBar #patternStampOptions QToolButton { padding: 5px 2px; }"
        "QToolBar QToolButton:hover { background: #424242; }"
        "#toolFlyout QToolButton:pressed { background: #424242; }"
        "QToolBar QToolButton:checked { background: #378ef0; color: white; }"
        "QStatusBar { background: #323232; }"
        "QStatusBar QLabel { color: #b2b2b2; padding: 0 8px; }"
        "QSplitter::handle { background: #262626; }"
        // Champs plats, comme PhotoCraft : fond 36, bord 74 d'un pixel, coins de 4 px, flèche Lucide
        "QComboBox, QLineEdit, QAbstractSpinBox { background: #242424; color: #dedede; border: 1px solid #4a4a4a;"
        " border-radius: 4px; padding: 2px 6px; min-height: 18px; selection-background-color: #378ef0; }"
        "QComboBox:hover, QLineEdit:hover, QAbstractSpinBox:hover { border-color: #5e5e5e; }"
        "QComboBox:focus, QLineEdit:focus, QAbstractSpinBox:focus { border-color: #378ef0; }"
        "QComboBox:disabled, QLineEdit:disabled, QAbstractSpinBox:disabled { color: #808080; border-color: #3a3a3a; }"
        "QComboBox { padding-right: 20px; }"
        "QComboBox::drop-down { border: none; width: 20px; subcontrol-origin: padding; subcontrol-position: center right; }"
        "QComboBox::down-arrow { image: url(:/theme/chevron-down.svg); width: 12px; height: 12px; }"
        "QComboBox::down-arrow:disabled { image: none; }"
        "QComboBox QAbstractItemView { background: #323232; border: 1px solid #1e1e1e; outline: none;"
        " selection-background-color: #378ef0; selection-color: white; }"
        "QAbstractSpinBox { padding-right: 16px; }"
        "QAbstractSpinBox[buttonSymbols=\"NoButtons\"] { padding-right: 6px; }" // pas de flèches : toute la place au nombre
        "QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { border: none; width: 14px;"
        " subcontrol-origin: border; }"
        "QAbstractSpinBox::up-button { subcontrol-position: top right; margin: 1px 2px 0 0; }"
        "QAbstractSpinBox::down-button { subcontrol-position: bottom right; margin: 0 2px 1px 0; }"
        "QAbstractSpinBox::up-arrow { image: url(:/theme/chevron-up.svg); width: 9px; height: 9px; }"
        "QAbstractSpinBox::down-arrow { image: url(:/theme/chevron-down.svg); width: 9px; height: 9px; }"
        "QAbstractSpinBox::up-arrow:disabled, QAbstractSpinBox::down-arrow:disabled { image: none; }"
        "QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover { background: #3a3a3a; }"
        // Menus
        "QMenuBar { background: transparent; }"
        "QMenuBar::item { background: transparent; padding: 4px 8px; border-radius: 4px; }"
        "QMenuBar::item:selected { background: #424242; }"
        "QMenu { background: #323232; border: 1px solid #1e1e1e; padding: 4px 0; }"
        "QMenu::item { padding: 4px 24px 4px 24px; }"
        "QMenu::icon { padding-left: 5px; }" // pas collée au bord du menu
        "QMenu::item:selected { background: #378ef0; color: white; }"
        "QMenu::item:disabled { color: #808080; background: transparent; }"
        "QMenu::separator { height: 1px; background: #1e1e1e; margin: 4px 0; }"
        // Onglets des documents, comme PhotoCraft : bande 30, onglet actif 55, croix discrète
        "QTabWidget::pane { border: none; }"
        "QTabBar { qproperty-drawBase: 0; background: #262626; }"
        "QTabBar::tab { background: #262626; color: #b2b2b2; padding: 5px 10px 5px 12px; border: none;"
        " margin-right: 1px; }"
        "QTabBar::tab:selected { background: #373737; color: #dedede; }"
        "QTabBar::tab:hover:!selected { background: #2a2a2a; }"
        "QTabBar::close-button { image: url(:/theme/x.svg); subcontrol-position: right; width: 12px; height: 12px;"
        " margin-left: 4px; }"
        "QTabBar::close-button:hover { image: url(:/theme/x-hover.svg); }"));
}

QString dockStyleSheet()
{
    return QStringLiteral(
        "ads--CDockAreaWidget { background: #323232; }"
        // Onglets des panneaux comme Photoshop et PhotoCraft : bande 30, onglet actif de la couleur du panneau
        "ads--CDockAreaTitleBar { background: #262626; border: none; }"
        "ads--CDockWidgetTab { background: #262626; padding: 0 8px; border: none; }"
        "ads--CDockWidgetTab[activeTab=\"true\"] { background: #323232; }"
        "ads--CDockWidgetTab QLabel { color: #808080; }"
        "ads--CDockWidgetTab[activeTab=\"true\"] QLabel { color: #dedede; }"
        "ads--CDockWidget { background: #323232; border: none; }"
        "ads--CDockContainerWidget > QSplitter { padding: 0; }"
        "ads--CDockContainerWidget ads--CDockSplitter::handle { background: #262626; }"
        "ads--CDockContainerWidget ads--CDockSplitter::handle:hover { background: #378ef0; }");
}

} // namespace theme
