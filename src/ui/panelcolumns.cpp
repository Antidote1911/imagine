// Colonnes de panneaux : réduction en icônes et retour (double flèche en tête de colonne, comme Photoshop et
// PhotoCraft), panneaux rendus à une colonne d'icônes par glisser-déposer, et ce que les espaces de travail en
// gardent. Quatre colonnes d'icônes au plus : celle de « Les indispensables » et trois autres, vides et fermées au
// départ. Leurs panneaux ADS existent dès le lancement, pour qu'une disposition relue les retrouve.
#include "mainwindow.h"

#include "icons.h"
#include "panelicons.h"

#include <DockAreaTitleBar.h>
#include <DockAreaWidget.h>
#include <DockContainerWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <DockWidgetTab.h>
#include <FloatingDockContainer.h>

#include <QAbstractButton>
#include <QApplication>
#include <QCursor>
#include <QDataStream>
#include <QLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>

namespace {

constexpr int kHeaderHeight = 14; // comme la bande de tête d'une colonne d'icônes
constexpr const char* kReduced = "reducedFrom"; // hauteur d'un groupe avant « Réduire » ; absente : il est développé
constexpr const char* kFloated = "floated"; // fermé dans une fenêtre flottante : il s'y rouvre, et non en icône
constexpr const char* kPlacedApart = "placedApart"; // Glyphes a été ouvert hors de la colonne d'icônes

// Les groupes de départ de la colonne d'icônes de « Les indispensables »
const std::vector<QStringList>& homeGroups()
{
    static const std::vector<QStringList> groups{{QStringLiteral("navigator"), QStringLiteral("histogram"), QStringLiteral("info")},
                                                 {QStringLiteral("history"), QStringLiteral("actions"), QStringLiteral("layerComps")},
                                                 {QStringLiteral("brushSettings"), QStringLiteral("brushes")}};
    return groups;
}

QString iconOf(const QString& id)
{
    static const QHash<QString, QString> names{
        {QStringLiteral("color"), QStringLiteral("palette")},          {QStringLiteral("swatches"), QStringLiteral("grid-3x3")},
        {QStringLiteral("gradients"), QStringLiteral("gradient")},        {QStringLiteral("patterns"), QStringLiteral("grid-2x2")},
        {QStringLiteral("properties"), QStringLiteral("settings")},    {QStringLiteral("adjustments"), QStringLiteral("contrast")},
        {QStringLiteral("layers"), QStringLiteral("layers")},          {QStringLiteral("channels"), QStringLiteral("squares-intersect")},
        {QStringLiteral("paths"), QStringLiteral("pen-tool")},         {QStringLiteral("notes"), QStringLiteral("sticky-note")},
        {QStringLiteral("styles"), QStringLiteral("sparkles")},        {QStringLiteral("character"), QStringLiteral("type")},
        {QStringLiteral("paragraph"), QStringLiteral("pilcrow")},      {QStringLiteral("glyphs"), QStringLiteral("type-outline")},
        {QStringLiteral("characterStyles"), QStringLiteral("text-align-start")},
        {QStringLiteral("paragraphStyles"), QStringLiteral("justify-all")},
        {QStringLiteral("measurementLog"), QStringLiteral("ruler")},   {QStringLiteral("shapes"), QStringLiteral("shapes")},
        {QStringLiteral("cloneSource"), QStringLiteral("stamp")},      {QStringLiteral("toolPresets"), QStringLiteral("library")},
        {QStringLiteral("modifierKeys"), QStringLiteral("arrow-up")}};
    return names.value(id, QStringLiteral("app-window"));
}

// Ouvrir un panneau ADS sans le montrer à son ancienne place : il va être posé ailleurs
void openSilently(ads::CDockWidget* d)
{
    struct Opener : ads::CDockWidget {
        static void open(ads::CDockWidget* d) { (d->*(&Opener::setClosedState))(false); }
    };
    Opener::open(d);
    d->tabWidget()->show();
    const QSignalBlocker block(d->toggleViewAction());
    d->toggleViewAction()->setChecked(true);
}

// La colonne d'une zone : le plus grand bloc vertical de zones à côté des documents. Rien pour les documents, ni
// pour une rangée au-dessus ou au-dessous d'eux
QWidget* columnOf(ads::CDockAreaWidget* area)
{
    if (area->isCentralWidgetArea()) return nullptr;
    const auto holdsDocuments = [](const QWidget* w) {
        for (const ads::CDockAreaWidget* a : w->findChildren<ads::CDockAreaWidget*>())
            if (a->isCentralWidgetArea()) return true;
        return false;
    };
    QWidget* w = area;
    while (auto* split = qobject_cast<QSplitter*>(w->parentWidget())) {
        if (split->orientation() == Qt::Horizontal) return w;
        if (holdsDocuments(split)) return nullptr;
        w = split;
    }
    return nullptr;
}

// Les zones ouvertes d'une colonne, de haut en bas
std::vector<ads::CDockAreaWidget*> columnAreas(QWidget* column)
{
    std::vector<ads::CDockAreaWidget*> out;
    if (auto* area = qobject_cast<ads::CDockAreaWidget*>(column)) {
        if (!area->isHidden()) out.push_back(area);
    } else if (auto* split = qobject_cast<QSplitter*>(column)) {
        for (int i = 0; i < split->count(); ++i)
            for (ads::CDockAreaWidget* a : columnAreas(split->widget(i))) out.push_back(a);
    }
    return out;
}

// ADS donne la place en plus aux documents : à refaire après avoir déplacé une zone
void stretchDocuments(QSplitter* split)
{
    for (int i = 0; i < split->count(); ++i) {
        const auto* area = qobject_cast<ads::CDockAreaWidget*>(split->widget(i));
        bool documents = area && area->isCentralWidgetArea();
        for (const ads::CDockAreaWidget* a : split->widget(i)->findChildren<ads::CDockAreaWidget*>()) documents |= a->isCentralWidgetArea();
        split->setStretchFactor(i, documents ? 1 : 0);
    }
}

bool isReduced(const QWidget* area) { return area->property(kReduced).isValid(); }

// Les tailles d'un séparateur, par zone : poser une zone de plus en change l'ordre
QHash<QWidget*, int> widthsOf(const QSplitter* split)
{
    QHash<QWidget*, int> out;
    const QList<int> sizes = split->sizes();
    for (int i = 0; i < split->count(); ++i) out.insert(split->widget(i), sizes[i]);
    return out;
}

int documentsIndex(const QSplitter* split)
{
    for (int i = 0; i < split->count(); ++i) {
        if (const auto* area = qobject_cast<ads::CDockAreaWidget*>(split->widget(i)); area && area->isCentralWidgetArea()) return i;
        for (const ads::CDockAreaWidget* a : split->widget(i)->findChildren<ads::CDockAreaWidget*>())
            if (a->isCentralWidgetArea()) return i;
    }
    return -1;
}

void setWidths(QSplitter* split, const QHash<QWidget*, int>& widths)
{
    QList<int> sizes;
    int spare = 0; // une colonne d'icônes a une largeur fixe, mais le séparateur peut lui en compter plus
    for (int i = 0; i < split->count(); ++i) {
        const QWidget* w = split->widget(i);
        int size = std::max(0, widths.value(split->widget(i)));
        if (size > w->maximumWidth()) {
            spare += size - w->maximumWidth();
            size = w->maximumWidth();
        }
        sizes << size;
    }
    if (const int documents = documentsIndex(split); documents >= 0) sizes[documents] += spare;
    split->setSizes(sizes);
}

// À gauche des documents : d'après l'ordre des zones, connu avant leur mise en page
bool onLeft(QWidget* w)
{
    while (auto* split = qobject_cast<QSplitter*>(w->parentWidget())) {
        if (const int documents = documentsIndex(split); documents >= 0) return split->orientation() == Qt::Horizontal && split->indexOf(w) < documents;
        w = split;
    }
    return false;
}

// Bande de tête d'une colonne développée : la double flèche à son bord extérieur. Un double-clic sur la bande réduit
// aussi la colonne (PhotoCraft, dock_column/bar.rs)
class ColumnHeader : public QWidget {
public:
    ColumnHeader(ads::CDockAreaWidget* area, std::function<void()> collapse, std::function<void(QPoint)> menu)
        : QWidget(area), collapse_(std::move(collapse)), menu_(std::move(menu)), button_(new QToolButton(this))
    {
        setObjectName(QStringLiteral("columnHeader"));
        button_->setObjectName(QStringLiteral("collapseColumn"));
        button_->setToolTip(MainWindow::tr("Réduire en icônes"));
        button_->setAccessibleName(button_->toolTip());
        button_->setIconSize(QSize(12, 12));
        button_->setFixedSize(18, kHeaderHeight);
        button_->setFocusPolicy(Qt::NoFocus);
        button_->setStyleSheet(QStringLiteral("QToolButton { border: none; border-radius: 2px; padding: 0; } QToolButton:hover { background: #424242; }"));
        connect(button_, &QToolButton::clicked, this, [this] { collapse_(); });
        area->installEventFilter(this);
        setLeftSide(false);
    }
    void setLeftSide(bool left)
    {
        left_ = left;
        button_->setIcon(icons::get(left ? QStringLiteral("chevrons-left") : QStringLiteral("chevrons-right")));
        fit();
    }

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() == QEvent::Resize) fit();
        return false;
    }
    void paintEvent(QPaintEvent*) override { QPainter(this).fillRect(rect(), QColor(0x32, 0x32, 0x32)); }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) collapse_();
    }
    void contextMenuEvent(QContextMenuEvent* e) override { menu_(e->globalPos()); }

private:
    void fit()
    {
        setGeometry(0, 0, parentWidget()->width(), kHeaderHeight);
        button_->move(left_ ? 0 : width() - button_->width(), 0);
    }
    std::function<void()> collapse_;
    std::function<void(QPoint)> menu_;
    QToolButton* button_;
    bool left_ = false;
};

} // namespace

const QStringList& MainWindow::iconPanels()
{
    static const QStringList ids = [] {
        QStringList all;
        for (const QStringList& g : homeGroups()) all << g;
        return all;
    }();
    return ids;
}

bool MainWindow::isIconsDock(const ads::CDockWidget* d) const
{
    for (const IconStrip& s : strips_)
        if (s.dock == d) return true;
    return false;
}

// Une colonne d'icônes de plus, vide. ADS la connaît, fermée, sauf si placed : elle va être posée tout de suite
MainWindow::IconStrip& MainWindow::addStrip(bool placed)
{
    auto* column = new PanelIcons;
    auto* d = new ads::CDockWidget(dm_, tr("Panneaux réduits"));
    d->setObjectName(QStringLiteral("panelIcons%1").arg(strips_.size() + 1));
    d->setWidget(column, ads::CDockWidget::ForceNoScrollArea);
    d->setFeatures(ads::CDockWidget::NoTab);
    if (!placed) {
        if (dm_->isVisible()) dm_->addDockWidget(ads::RightDockWidgetArea, d); // une fenêtre flottante paraîtrait un instant
        else dm_->addDockWidgetFloating(d);
        d->toggleView(false);
    }
    column->setDragEnabled(!workspaceLocked_);
    column->setAutoCollapse(prefs_.autoCollapseIconPanels);
    strips_.push_back({column, d, {}});
    connectStrip(strips_.size() - 1);
    return strips_.back();
}

void MainWindow::connectStrip(size_t i)
{
    PanelIcons* column = strips_[i].icons;
    connect(column, &PanelIcons::dragOut, this, [this, column](const QString& id, const QPoint& press) { dragIconPanel(column, id, press); });
    connect(column, &PanelIcons::expandRequested, this, [this, i] { QTimer::singleShot(0, this, [this, i] { expandStrip(static_cast<int>(i)); }); });
    connect(column, &PanelIcons::headerMenuRequested, this, [this, i](QPoint at) { columnMenu(at, tr("Développer les panneaux"), [this, i] { expandStrip(static_cast<int>(i)); }); });
    connect(column, &PanelIcons::iconMenuRequested, this, [this, i](const QString& id, QPoint at) { panelIconMenu(at, static_cast<int>(i), id); });
    connect(column, &PanelIcons::floatingDropped, this, [this, column](const QByteArray& data, QPoint at) {
        // Glisser mené par le compositeur (Wayland) : les données portent l'adresse de la fenêtre flottante
        qintptr address = 0;
        QDataStream(data) >> address;
        for (ads::CFloatingDockContainer* f : dm_->floatingWidgets())
            if (reinterpret_cast<qintptr>(f) == address)
                QTimer::singleShot(0, this, [this, f = QPointer(f), column, at] { if (f) dropOnIcons(f, column, at); });
    });
    connect(column, &PanelIcons::openChanged, this, [this, column](const QString& id) {
        if (!id.isEmpty()) // un seul volet ouvert à la fois
            for (const IconStrip& other : strips_)
                if (other.icons != column) other.icons->close();
        for (const QString& panel : column->allPanels()) updateIconPanelAction(panel);
    });
}

// À la fin de createDocks : les colonnes de réserve, et les panneaux ordinaires qui peuvent s'y ranger
void MainWindow::createIconStrips()
{
    strips_.push_back({panelIcons_, iconsDock_, {}});
    connectStrip(0);
    while (strips_.size() < 4) addStrip();
    for (auto it = docks_.cbegin(); it != docks_.cend(); ++it) {
        const QString id = it.key();
        connect(it.value(), &ads::CDockWidget::viewToggled, this, [this, id, d = it.value()](bool open) {
            if (open) d->setProperty(kPlacedApart, true);
            if (open && d->dockAreaWidget()) reduceGroup(d->dockAreaWidget(), false);
            // Fermé, un panneau sorti de sa colonne d'icônes quitte l'espace de travail (Photoshop) : Fenêtre l'y ramène
            if (!open && !columnBusy_ && !dm_->isRestoringState()) d->setProperty(kFloated, d->dockContainer() && d->dockContainer()->isFloating());
            const IconStrip* own = nullptr;
            for (const IconStrip& s : strips_)
                if (!open && !columnBusy_ && !dm_->isRestoringState() && s.icons->isDetached(id)) own = &s;
            syncIconPanel(id);
            if (!own) return;
            own->icons->closePanels({id});
            if (own->icons->shown().isEmpty()) own->dock->toggleView(false);
            updateIconPanelAction(id);
        });
        if (iconPanels().contains(id)) continue;
        // La commande du menu Fenêtre est l'action d'ADS : pour un panneau réduit, elle ouvre ou referme son volet
        QAction* a = it.value()->toggleViewAction();
        disconnect(a, nullptr, it.value(), nullptr);
        connect(a, &QAction::triggered, this, [this, id] { togglePanel(id); });
    }
    // ADS annonce ainsi le glisser d'un onglet ou d'un groupe
    struct DragStart : QObject {
        MainWindow* w;
        explicit DragStart(MainWindow* m) : QObject(m), w(m) {}
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() == static_cast<QEvent::Type>(ads::internal::DockedWidgetDragStartEvent)) w->trackPanelDrag(nullptr);
            return false;
        }
    };
    auto* start = new DragStart(this);
    // Un clic droit sur l'onglet d'un panneau : le menu court, à la place de celui d'ADS. Sur le vide de la rangée d'onglets,
    // celui de l'onglet de devant (PhotoCraft #27814) ; les boutons de la rangée n'en ont pas
    struct TabMenu : QObject {
        MainWindow* w;
        explicit TabMenu(MainWindow* m) : QObject(m), w(m) {}
        bool eventFilter(QObject* tab, QEvent* e) override
        {
            if (e->type() != QEvent::ContextMenu) return false;
            const auto* menu = static_cast<QContextMenuEvent*>(e);
            if (const auto* row = qobject_cast<ads::CDockAreaTitleBar*>(tab)) {
                ads::CDockWidget* front = row->dockAreaWidget()->currentDockWidget();
                if (front && !qobject_cast<QAbstractButton*>(row->childAt(menu->pos()))) w->panelTabMenu(menu->globalPos(), front);
                return true;
            }
            for (ads::CDockWidget* d : std::as_const(w->docks_))
                if (d->tabWidget() == tab) {
                    w->panelTabMenu(menu->globalPos(), d);
                    return true;
                }
            return false;
        }
    };
    auto* tabMenu = new TabMenu(this);
    for (ads::CDockWidget* d : std::as_const(docks_)) {
        d->installEventFilter(start);
        d->tabWidget()->installEventFilter(tabMenu);
    }
    for (ads::CDockContainerWidget* c : dm_->dockContainers())
        for (int i = 0; i < c->dockAreaCount(); ++i) {
            c->dockArea(i)->installEventFilter(start);
            c->dockArea(i)->titleBar()->installEventFilter(tabMenu);
        }
    connect(dm_, &ads::CDockManager::dockAreaCreated, start, [start, tabMenu](ads::CDockAreaWidget* area) {
        area->installEventFilter(start);
        area->titleBar()->installEventFilter(tabMenu);
    });
    columnsTimer_ = new QTimer(this);
    columnsTimer_->setSingleShot(true);
    columnsTimer_->setInterval(0);
    connect(columnsTimer_, &QTimer::timeout, this, &MainWindow::refreshColumns);
    const auto later = [this] { columnsTimer_->start(); };
    connect(dm_, &ads::CDockManager::dockAreasAdded, this, later);
    connect(dm_, &ads::CDockManager::dockAreasRemoved, this, later);
    connect(dm_, &ads::CDockManager::dockAreaViewToggled, this, later);
    connect(dm_, &ads::CDockManager::stateRestored, this, later);
    later();
}

// La colonne d'icônes où le panneau id est réduit ; aucune s'il est ouvert ou fermé
MainWindow::IconStrip* MainWindow::stripOf(const QString& id)
{
    for (IconStrip& s : strips_)
        if (s.icons->contains(id) && !s.icons->isDetached(id)) return &s;
    return nullptr;
}

void MainWindow::closeFlyouts()
{
    for (const IconStrip& s : strips_) s.icons->close();
}

// Dans « Les indispensables », Glyphes reçoit à sa première ouverture sa propre icône, sous les autres ; ailleurs, ou une fois
// posé à part, il s'ouvre où il était (PhotoCraft #30298)
void MainWindow::giveIconToGlyphs(const QString& id)
{
    ads::CDockWidget* d = docks_.value(id);
    if (id != QLatin1String("glyphs") || workspace_ != QLatin1String("essentials") || !d->isClosed() || d->property(kPlacedApart).toBool() ||
        (d->dockContainer() && !d->dockContainer()->isFloating())) return;
    if (std::ranges::any_of(strips_, [&](const IconStrip& s) { return s.icons->contains(id); })) return;
    const PanelIcons::Panel panel = stripPanel(id);
    panel.content->hide();
    panelIcons_->addGroup({panel});
}

void MainWindow::showPanel(const QString& id)
{
    ads::CDockWidget* d = docks_.value(id);
    if (!d) return;
    giveIconToGlyphs(id);
    bringDocksBack();
    IconStrip* s = stripOf(id);
    // Flottant quand on l'a fermé, il revient à sa dernière place (Photoshop), sauf si son icône a reparu entre-temps
    if (s && !s->icons->isRevealed(id) && d->property(kFloated).toBool() && d->dockContainer() && d->dockContainer()->isFloating()) s = nullptr;
    if (s) {
        // Dans une colonne : son icône reparaît si son groupe ou la colonne étaient masqués, puis le volet s'ouvre à
        // côté d'elle (PhotoCraft : le panneau d'une colonne d'icônes s'ouvre dans son volet)
        s->icons->reveal(id);
        showStrip(*s);
        s->icons->open(id);
    } else {
        d->toggleView(true);
        // Ouvert mais pas à l'écran : sa fenêtre flottante est remontrée, son onglet mis devant
        if (ads::CDockContainerWidget* c = d->dockContainer(); c && c->floatingWidget()) c->floatingWidget()->show();
        d->setAsCurrentTab();
        d->raise();
        if (d->dockAreaWidget()) reduceGroup(d->dockAreaWidget(), false);
    }
    updateIconPanelAction(id);
}

void MainWindow::togglePanel(const QString& id)
{
    ads::CDockWidget* d = docks_.value(id);
    if (!d) return;
    if (!docksShown() && !edgeShown_[0] && !edgeShown_[1]) { // masqué par Tab ou le plein écran : montré, même s'il est ouvert
        showPanel(id);
        return;
    }
    giveIconToGlyphs(id);
    if (IconStrip* s = stripOf(id)) {
        if (s->icons->isRevealed(id) && !s->dock->isClosed()) s->icons->toggle(id);
        else showPanel(id);
    } else if (!d->isClosed() && d->dockAreaWidget() && isReduced(d->dockAreaWidget())) {
        showPanel(id); // son groupe réduit se développe, au lieu de se fermer
    } else if (!iconPanels().contains(id)) {
        d->toggleView(d->isClosed());
    } else if (d->isCurrentTab() && d->isVisible()) {
        d->toggleView(false);
    } else {
        showPanel(id);
    }
    updateIconPanelAction(id);
}

// Montre une colonne d'icônes fermée ; sans place connue, à droite des documents
void MainWindow::showStrip(IconStrip& strip)
{
    if (!strip.dock->isClosed()) return;
    const ads::CDockContainerWidget* c = strip.dock->dockAreaWidget() ? strip.dock->dockContainer() : nullptr;
    if (!c || (c->isFloating() && !strip.memo.contains(QStringLiteral("floating")))) {
        openSilently(strip.dock);
        dm_->addDockWidget(ads::RightDockWidgetArea, strip.dock, dm_->centralWidget()->dockAreaWidget());
    } else {
        strip.dock->toggleView(true);
    }
    fitIconColumn();
}

// Le contenu d'un panneau rejoint la colonne d'icônes ; le panneau ADS garde une page vide
PanelIcons::Panel MainWindow::stripPanel(const QString& id)
{
    for (const IconStrip& s : strips_)
        if (s.icons->contains(id)) {
            const bool detached = s.icons->isDetached(id);
            PanelIcons::Panel p = s.icons->remove(id);
            if (detached) setIconDockContent(docks_[id], nullptr);
            return p;
        }
    ads::CDockWidget* d = docks_[id];
    PanelIcons::Panel p{id, d->windowTitle(), iconOf(id), d->widget()};
    setIconDockContent(d, nullptr);
    return p;
}

// Les panneaux ouverts d'une zone, dans l'ordre de leurs onglets
QStringList MainWindow::openPanels(const ads::CDockAreaWidget* area) const
{
    QStringList ids;
    for (const ads::CDockWidget* d : area->openedDockWidgets())
        if (docks_.value(d->objectName()) == d) ids << d->objectName();
    return ids;
}

// Les groupes de ces zones, à réduire en icônes, et dans memo de quoi les développer comme avant
std::vector<QStringList> MainWindow::groupsToReduce(const std::vector<ads::CDockAreaWidget*>& areas, QVariantMap& memo)
{
    std::vector<QStringList> groups;
    QStringList current;
    QVariantList heights;
    for (ads::CDockAreaWidget* a : areas) reduceGroup(a, false);
    for (ads::CDockAreaWidget* a : areas) {
        const QStringList ids = openPanels(a);
        if (ids.isEmpty()) continue;
        groups.push_back(ids);
        current << (a->currentDockWidget() ? a->currentDockWidget()->objectName() : ids.first());
        heights << a->height();
    }
    memo = {{QStringLiteral("heights"), heights}, {QStringLiteral("current"), current}};
    return groups;
}

// Une fenêtre flottante réduite en icônes garde sa place à l'écran, et sa taille pour quand on la développe (PhotoCraft #27828)
void MainWindow::collapseFloating(ads::CFloatingDockContainer* floating)
{
    const QList<ads::CDockAreaWidget*> opened = floating->dockContainer()->openedDockAreas();
    QVariantMap memo;
    const std::vector<QStringList> groups = groupsToReduce({opened.cbegin(), opened.cend()}, memo);
    if (groups.empty()) return;
    memo.insert(QStringLiteral("width"), opened.first()->width());
    memo.insert(QStringLiteral("floating"), floating->size());
    closeFlyouts();
    IconStrip* strip = nullptr; // pas la première : elle est celle des panneaux de départ
    for (size_t i = 1; i < strips_.size() && !strip; ++i)
        if (strips_[i].dock->isClosed()) strip = &strips_[i];
    if (!strip) strip = &addStrip(true);
    columnBusy_ = true;
    strip->icons->setShown({});
    strip->memo = memo;
    for (const QStringList& ids : groups) {
        std::vector<PanelIcons::Panel> panels;
        for (const QString& id : ids) panels.push_back(stripPanel(id));
        strip->icons->addGroup(panels);
    }
    openSilently(strip->dock);
    dm_->addDockWidget(ads::LeftDockWidgetArea, strip->dock, opened.first())->show();
    for (const QStringList& ids : groups)
        for (const QString& id : ids) docks_[id]->toggleView(false);
    columnBusy_ = false;
    fitIconColumn();
    // Une fois la mise en page refaite : les panneaux partis comptent encore dans la taille minimale de la fenêtre
    QTimer::singleShot(0, floating, [this, floating, icons = strip->icons] {
        if (icons->flyout() || icons->window() != floating) return;
        fitIconColumn();
        floating->resize(floating->width(), icons->sizeHint().height() + floating->height() - floating->dockContainer()->height());
    });
    for (const QStringList& ids : groups)
        for (const QString& id : ids) updateIconPanelAction(id);
    refreshColumns();
}

void MainWindow::collapseColumn(QWidget* column)
{
    auto* split = qobject_cast<QSplitter*>(column->parentWidget());
    if (!split || strips_.empty()) return;
    QVariantMap memo;
    const std::vector<QStringList> groups = groupsToReduce(columnAreas(column), memo);
    if (groups.empty()) return;
    closeFlyouts();
    IconStrip* strip = nullptr;
    for (IconStrip& s : strips_)
        if (!strip && s.dock->isClosed()) strip = &s;
    if (!strip) strip = &addStrip(true); // toutes les colonnes servent déjà
    dm_->setUpdatesEnabled(false);
    columnBusy_ = true;
    QHash<QWidget*, int> widths = widthsOf(split);
    const int documents = documentsIndex(split), width = column->width();
    strip->icons->setShown({}); // les groupes masqués de cette colonne le restent
    memo.insert(QStringLiteral("width"), width);
    strip->memo = memo;
    for (const QStringList& ids : groups) {
        std::vector<PanelIcons::Panel> panels;
        for (const QString& id : ids) panels.push_back(stripPanel(id));
        strip->icons->addGroup(panels);
    }
    openSilently(strip->dock);
    ads::CDockAreaWidget* beside = nullptr; // une zone voisine, pour que la colonne d'icônes entre dans ce séparateur
    for (int i = 0; i < split->count() && !beside; ++i) {
        beside = qobject_cast<ads::CDockAreaWidget*>(split->widget(i));
        if (beside && beside == strip->dock->dockAreaWidget()) beside = nullptr; // sa propre zone disparaît en la quittant
    }
    // Avec un panneau sous les documents (Montage), leur zone n'est plus dans ce séparateur : celui du cadre se passe de voisine
    if (!beside && split->parentWidget() != dm_) beside = dm_->centralWidget()->dockAreaWidget();
    ads::CDockAreaWidget* area = dm_->addDockWidget(ads::RightDockWidgetArea, strip->dock, beside);
    const int from = split->indexOf(area), to = split->indexOf(column);
    split->insertWidget(from >= 0 && from < to ? to - 1 : to, area);
    area->show();
    stretchDocuments(split);
    for (const QStringList& ids : groups)
        for (const QString& id : ids) docks_[id]->toggleView(false);
    columnBusy_ = false;
    fitIconColumn();
    // La largeur libérée revient aux documents, les autres colonnes gardent la leur
    if (documents >= 0) {
        widths[column] = 0;
        widths[strip->dock->dockAreaWidget()] = strip->icons->width();
        widths[split->widget(documentsIndex(split))] += width - strip->icons->width();
        setWidths(split, widths);
    }
    for (const QStringList& ids : groups)
        for (const QString& id : ids) updateIconPanelAction(id);
    dm_->setUpdatesEnabled(true);
    refreshColumns();
}

void MainWindow::expandStrip(int index)
{
    IconStrip& strip = strips_[static_cast<size_t>(index)];
    ads::CDockAreaWidget* own = strip.dock->dockAreaWidget();
    if (strip.dock->isClosed() || !own) return;
    const QStringList shown = strip.icons->shown();
    std::vector<QStringList> groups;
    for (const QStringList& g : strip.icons->groups()) {
        QStringList ids;
        for (const QString& id : g)
            if (shown.contains(id)) ids << id;
        if (!ids.isEmpty()) groups.push_back(ids);
    }
    if (groups.empty()) return;
    strip.icons->close();
    dm_->setUpdatesEnabled(false);
    columnBusy_ = true;
    const QStringList current = strip.memo.value(QStringLiteral("current")).toStringList();
    const QVariantList heights = strip.memo.value(QStringLiteral("heights")).toList();
    const int width = std::max(250, strip.memo.value(QStringLiteral("width"), 270).toInt());
    auto* split = qobject_cast<QSplitter*>(own->parentWidget());
    QHash<QWidget*, int> widths = split ? widthsOf(split) : QHash<QWidget*, int>{};
    ads::CDockAreaWidget* area = nullptr;
    QList<int> rows;
    for (const QStringList& ids : groups) {
        ads::CDockAreaWidget* group = nullptr;
        for (const QString& id : ids) {
            ads::CDockWidget* d = docks_[id];
            setIconDockContent(d, iconPanels().contains(id) ? strip.icons->take(id) : strip.icons->remove(id).content);
            openSilently(d);
            if (group) dm_->addDockWidgetTabToArea(d, group);
            else group = dm_->addDockWidget(area ? ads::BottomDockWidgetArea : ads::RightDockWidgetArea, d, area ? area : own);
        }
        ads::CDockWidget* front = docks_[ids.first()];
        for (const QString& id : ids)
            if (current.contains(id)) front = docks_[id];
        front->setAsCurrentTab();
        // Une hauteur par groupe, celle d'avant la réduction si la colonne n'a pas changé
        rows << (heights.size() == static_cast<qsizetype>(groups.size()) ? heights[static_cast<qsizetype>(rows.size())].toInt() : 100);
        area = group;
    }
    strip.dock->toggleView(false);
    columnBusy_ = false;
    if (ads::CFloatingDockContainer* floating = area->dockContainer()->floatingWidget()) {
        if (QLayoutItem* all = area->dockContainer()->layout()->itemAt(0)) all->setAlignment({}); // voir fitIconColumn
        if (const QSize before = strip.memo.value(QStringLiteral("floating")).toSize(); before.isValid()) floating->resize(before);
    }
    if (auto* column = qobject_cast<QSplitter*>(area->parentWidget()); column && column->orientation() == Qt::Vertical && column->count() == rows.size())
        column->setSizes(rows);
    if (split) {
        stretchDocuments(split);
        const int documents = documentsIndex(split);
        QWidget* column = area->parentWidget() == split ? static_cast<QWidget*>(area) : area->parentWidget();
        if (split->orientation() == Qt::Horizontal && split->indexOf(column) >= 0 && documents >= 0) {
            widths[column] = width;
            widths[split->widget(documents)] += widths[own] - width;
            widths[own] = 0;
            setWidths(split, widths);
        }
    }
    for (const QStringList& ids : groups)
        for (const QString& id : ids) updateIconPanelAction(id);
    dm_->setUpdatesEnabled(true);
    refreshColumns();
}

void MainWindow::columnMenu(QPoint at, const QString& label, const std::function<void()>& run)
{
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("columnMenu"));
    menu.addAction(label, this, [this, run] { QTimer::singleShot(0, this, run); });
    menu.addSeparator();
    addColumnRows(menu);
    menu.exec(at);
}

// Un clic droit sur l'onglet d'un panneau : le menu court de Photoshop (PhotoCraft #11405). « Réduire en icônes » n'y est que dans
// une fenêtre flottante (PhotoCraft #27828) ou une colonne : une rangée au-dessus ou au-dessous des documents n'en est pas une (PhotoCraft #28301). Le reste est au menu du panneau. Un onglet
// en arrière-plan le reste, et n'a pas « Réduire », qui porte sur le panneau de devant (PhotoCraft #27813).
void MainWindow::panelTabMenu(QPoint at, ads::CDockWidget* panel)
{
    ads::CDockAreaWidget* area = panel->dockAreaWidget();
    if (!area) return;
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("panelTabMenu"));
    // Une fois le menu fermé : l'onglet cliqué s'en va
    const auto close = [this](const QList<ads::CDockWidget*>& panels) {
        QTimer::singleShot(0, this, [panels] {
            for (ads::CDockWidget* d : panels) d->toggleView(false);
        });
    };
    menu.addAction(tr("Fermer"), this, [close, panel] { close({panel}); });
    menu.addAction(tr("Fermer le groupe d'onglets"), this, [close, panels = area->openedDockWidgets()] { close(panels); });
    if (panel == area->currentDockWidget()) {
        QAction* reduce = menu.addAction(tr("Réduire"), this, [this, area = QPointer(area)](bool on) { if (area) reduceGroup(area, on); });
        reduce->setCheckable(true);
        reduce->setChecked(isReduced(area));
    }
    menu.addSeparator();
    if (ads::CFloatingDockContainer* floating = area->dockContainer()->floatingWidget()) {
        menu.addAction(tr("Réduire en icônes"), this, [this, floating = QPointer(floating)] {
            QTimer::singleShot(0, this, [this, floating] { if (floating) collapseFloating(floating); });
        });
    } else if (area->dockContainer() == dm_) {
        if (QWidget* column = columnOf(area))
            menu.addAction(tr("Réduire en icônes"), this, [this, column = QPointer(column)] {
                QTimer::singleShot(0, this, [this, column] { if (column) collapseColumn(column); });
            });
    }
    addColumnRows(menu);
    menu.exec(at);
}

// Un clic droit sur l'icône d'un panneau réduit : le fermer, seul ou avec son groupe, ou développer la colonne (PhotoCraft #11405)
void MainWindow::panelIconMenu(QPoint at, int index, const QString& id)
{
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("panelIconMenu"));
    const auto close = [this, index](const QStringList& ids) {
        const IconStrip& strip = strips_[static_cast<size_t>(index)];
        strip.icons->closePanels(ids);
        if (strip.icons->shown().isEmpty()) strip.dock->toggleView(false);
        for (const QString& panel : ids) updateIconPanelAction(panel);
    };
    QStringList group{id};
    for (const QStringList& ids : strips_[static_cast<size_t>(index)].icons->groups())
        if (ids.contains(id)) group = ids;
    menu.addAction(tr("Fermer"), this, [close, id] { close({id}); });
    menu.addAction(tr("Fermer le groupe d'onglets"), this, [close, group] { close(group); });
    menu.addSeparator();
    menu.addAction(tr("Développer les panneaux"), this, [this, index] { QTimer::singleShot(0, this, [this, index] { expandStrip(index); }); });
    addColumnRows(menu);
    menu.exec(at);
}

void MainWindow::addColumnRows(QMenu& menu)
{
    QAction* a = menu.addAction(tr("Réduire automatiquement les panneaux d'icônes"), this, [this](bool on) {
        prefs_.autoCollapseIconPanels = on;
        prefs_.save();
        for (const IconStrip& s : strips_) s.icons->setAutoCollapse(on);
    });
    a->setCheckable(true);
    a->setChecked(prefs_.autoCollapseIconPanels);
    QAction* show = menu.addAction(tr("Afficher automatiquement les panneaux masqués"), this, [this](bool on) {
        prefs_.autoShowHiddenPanels = on;
        prefs_.save();
        if (chromeAltered_) updateChrome();
    });
    show->setCheckable(true);
    show->setChecked(prefs_.autoShowHiddenPanels);
    // Les Préférences s'ouvrent à la page des deux réglages d'au-dessus (PhotoCraft #27840)
    menu.addAction(tr("Options d'interface…"), this, [this] {
        QTimer::singleShot(0, this, [this] { openPreferences(int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.workspace")))); });
    });
}

// Des panneaux ouverts sont-ils ancrés de ce côté des documents ?
bool MainWindow::hasColumns(bool left) const
{
    for (ads::CDockAreaWidget* a : dm_->openedDockAreas())
        if (!a->isCentralWidgetArea() && onLeft(a) == left) return true;
    return false;
}

// Après un changement des zones : la bande de tête est sur la zone du haut de chaque colonne, et le sens des doubles
// flèches suit le côté de la fenêtre
void MainWindow::refreshColumns()
{
    if (!dm_->centralWidget()->dockAreaWidget()) return;
    for (const IconStrip& s : strips_)
        if (s.dock->dockAreaWidget()) s.icons->setLeftSide(s.dock->dockContainer()->isFloating() || onLeft(s.dock->dockAreaWidget()));
    for (ads::CDockAreaWidget* area : dm_->findChildren<ads::CDockAreaWidget*>()) {
        QWidget* column = area->isHidden() || (area->currentDockWidget() && isIconsDock(area->currentDockWidget())) ? nullptr : columnOf(area);
        bool top = false;
        if (column)
            if (const auto areas = columnAreas(column); !areas.empty()) top = areas.front() == area;
        auto* header = static_cast<ColumnHeader*>(area->findChild<QWidget*>(QStringLiteral("columnHeader"), Qt::FindDirectChildrenOnly));
        if (top && !header) {
            const auto collapse = [this, area] {
                if (QWidget* c = columnOf(area)) QTimer::singleShot(0, this, [this, c = QPointer(c)] { if (c) collapseColumn(c); });
            };
            header = new ColumnHeader(area, collapse, [this, collapse](QPoint at) { columnMenu(at, tr("Réduire en icônes"), collapse); });
        }
        if (header) {
            header->setVisible(top);
            if (top) header->setLeftSide(onLeft(column));
        }
        area->layout()->setContentsMargins(0, top ? kHeaderHeight : 0, 0, 0);
        // ADS ne compte pas la bande de tête dans la hauteur minimale : dans une fenêtre basse, le bas du panneau était coupé
        if (!isReduced(area)) area->setMinimumHeight(top ? area->minimumSizeHint().height() + kHeaderHeight : 0);
    }
    fitReducedGroups();
    watchBottomRows();
}

// Le bord haut des rangées de panneaux placées sous les documents les redimensionne toutes, à proportion de leur hauteur du début
// du glisser, chacune dans ses limites (PhotoCraft #28300). Le séparateur, lui, ne changerait que la première.
void MainWindow::watchBottomRows()
{
    struct Rows : QObject {
        QSplitter* split;
        QList<int> start;
        explicit Rows(QSplitter* s) : QObject(s), split(s)
        {
            setObjectName(QStringLiteral("bottomRows"));
            QObject::connect(s, &QSplitter::splitterMoved, this, [this](int, int index) { share(index); });
        }
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() == QEvent::MouseButtonPress) start = split->sizes();
            return false;
        }
        void share(int index)
        {
            const int documents = documentsIndex(split);
            if (documents < 0 || index <= documents) return;
            for (int i = documents + 1; i < index; ++i)
                if (!split->widget(i)->isHidden()) return; // la barre entre deux rangées : ces deux-là seulement
            QList<int> sizes = split->sizes(), rows;
            const QList<int>& before = start.size() == sizes.size() ? start : sizes;
            int room = 0;
            for (int i = index; i < split->count(); ++i)
                if (!split->widget(i)->isHidden()) {
                    rows << i;
                    room += sizes[i];
                }
            if (rows.size() < 2) return;
            // Une rangée arrêtée par sa limite laisse le reste aux autres
            for (bool stopped = true; stopped && !rows.isEmpty();) {
                stopped = false;
                qint64 total = 0;
                for (int i : std::as_const(rows)) total += std::max(1, before[i]);
                int left = room;
                for (int i : std::as_const(rows)) {
                    const QWidget* w = split->widget(i);
                    const int want = i == rows.last() ? left : static_cast<int>(room * std::max(1, before[i]) / total);
                    const int kept = std::max(std::min(want, w->maximumHeight()), std::max(w->minimumHeight(), w->minimumSizeHint().height()));
                    sizes[i] = kept;
                    left -= kept;
                    if (kept == want) continue;
                    room -= kept;
                    rows.removeOne(i);
                    stopped = true;
                    break;
                }
            }
            split->setSizes(sizes);
        }
    };
    for (QSplitter* split : dm_->findChildren<QSplitter*>()) {
        if (split->orientation() != Qt::Vertical || documentsIndex(split) < 0) continue;
        auto* rows = static_cast<Rows*>(split->findChild<QObject*>(QStringLiteral("bottomRows"), Qt::FindDirectChildrenOnly));
        if (!rows) rows = new Rows(split);
        for (int i = 1; i < split->count(); ++i) split->handle(i)->installEventFilter(rows);
    }
}

// ADS n'a pas de zone réduite à ses onglets : le panneau de devant est caché, et la hauteur de la zone tenue par
// fitReducedGroups. Un clic sur un onglet du groupe, ou le menu Fenêtre, le développe
void MainWindow::reduceGroup(ads::CDockAreaWidget* area, bool on)
{
    ads::CDockWidget* front = area->currentDockWidget();
    if (isReduced(area) == on || !front || area->isCentralWidgetArea() || isIconsDock(front)) return;
    const auto place = [area](Qt::Alignment at) {
        area->layout()->setAlignment(area->titleBar(), at);
        area->titleBar()->updateGeometry(); // sa hauteur maximale, que l'alignement change, est en mémoire dans la mise en page
    };
    ads::CFloatingDockContainer* floating = area->dockContainer() ? area->dockContainer()->floatingWidget() : nullptr;
    if (floating && area->dockContainer()->openedDockAreas().size() > 1) floating = nullptr; // sa fenêtre porte d'autres groupes
    if (on) {
        area->setProperty(kReduced, area->height());
        const int window = floating ? floating->height() - area->height() : 0;
        front->hide();
        place(Qt::AlignTop); // en haut de la place qui reste, s'il n'a pas de voisin à qui la donner
        fitReducedGroups();
        if (floating) floating->resize(floating->width(), window + area->minimumHeight());
        // Un onglet cliqué, ou un autre panneau passé devant : le groupe se développe
        const auto open = [this, area] { reduceGroup(area, false); };
        connect(area, &ads::CDockAreaWidget::currentChanged, this, open);
        connect(area, &ads::CDockAreaWidget::tabBarClicked, this, open);
        return;
    }
    const int height = area->property(kReduced).toInt();
    area->setProperty(kReduced, QVariant());
    disconnect(area, &ads::CDockAreaWidget::currentChanged, this, nullptr);
    disconnect(area, &ads::CDockAreaWidget::tabBarClicked, this, nullptr);
    place({});
    area->setMinimumHeight(0);
    area->setMaximumHeight(QWIDGETSIZE_MAX);
    front->show();
    if (floating) floating->resize(floating->width(), floating->height() - area->height() + height);
    if (auto* split = qobject_cast<QSplitter*>(area->parentWidget()); split && split->orientation() == Qt::Vertical && !floating) {
        // Sa hauteur d'avant, prise à ses voisins développés
        QList<int> sizes = split->sizes();
        const int at = split->indexOf(area);
        int others = 0;
        for (int i = 0; i < split->count(); ++i)
            if (i != at && !isReduced(split->widget(i))) others += sizes[i];
        const int more = std::min(height - sizes[at], others);
        if (more > 0) {
            for (int i = 0; i < split->count(); ++i)
                if (i != at && !isReduced(split->widget(i))) sizes[i] -= static_cast<int>(static_cast<qint64>(more) * sizes[i] / others);
            sizes[at] += more;
            split->setSizes(sizes);
        }
    }
    fitReducedGroups();
}

// Dans une colonne, un groupe réduit n'occupe que ses onglets ; sans voisin développé, le dernier garde la place vide
void MainWindow::fitReducedGroups()
{
    struct Resized : QObject {
        MainWindow* w;
        Resized(MainWindow* m, QWidget* split) : QObject(split), w(m) { setObjectName(QStringLiteral("reducedGroups")), split->installEventFilter(this); }
        bool eventFilter(QObject*, QEvent* e) override
        {
            // Le séparateur refait ses parts sans connaître la hauteur maximale d'une zone
            if (e->type() == QEvent::Resize || e->type() == QEvent::LayoutRequest) w->columnsTimer_->start();
            return false;
        }
    };
    QSet<QSplitter*> splits;
    for (ads::CDockContainerWidget* c : dm_->dockContainers())
        for (int i = 0; i < c->dockAreaCount(); ++i)
            if (auto* split = qobject_cast<QSplitter*>(c->dockArea(i)->parentWidget()); split && isReduced(c->dockArea(i))) splits << split;
    for (QSplitter* split : std::as_const(splits)) {
        const bool column = split->orientation() == Qt::Vertical;
        bool open = false;
        int last = -1;
        for (int i = 0; i < split->count(); ++i) {
            if (split->widget(i)->isHidden()) continue;
            open |= !isReduced(split->widget(i));
            last = i;
        }
        QList<int> sizes = split->sizes();
        int total = 0, fixed = 0, flexible = 0;
        QSet<int> tight;
        for (int i = 0; i < split->count(); ++i) {
            total += sizes[i];
            auto* area = qobject_cast<ads::CDockAreaWidget*>(split->widget(i));
            if (area && isReduced(area)) {
                const int height = area->layout()->contentsMargins().top() + 2 * area->frameWidth() + area->titleBar()->sizeHint().height();
                const bool alone = !column || (!open && i == last);
                area->setMinimumHeight(height);
                area->setMaximumHeight(alone ? QWIDGETSIZE_MAX : height);
                if (!alone && !area->isHidden()) {
                    tight << i;
                    fixed += height;
                    sizes[i] = height;
                    continue;
                }
            }
            flexible += sizes[i];
        }
        if (!column) continue;
        if (!split->findChild<QObject*>(QStringLiteral("reducedGroups"), Qt::FindDirectChildrenOnly)) new Resized(this, split);
        if (flexible > 0)
            for (int i = 0; i < split->count(); ++i)
                if (!tight.contains(i)) sizes[i] = static_cast<int>(static_cast<qint64>(total - fixed) * sizes[i] / flexible);
        if (sizes != split->sizes()) split->setSizes(sizes);
    }
}

// Des panneaux sont tirés à la souris : leur fenêtre flottante, ou un onglet, une barre d'onglets ou une icône (floating
// est alors nul tant qu'ADS n'a que son aperçu). Au-dessus d'une colonne d'icônes, le trait bleu montre où ils iront ;
// au relâchement, ils y entrent
void MainWindow::trackPanelDrag(ads::CFloatingDockContainer* floating)
{
    struct Watch : QObject {
        MainWindow* w;
        QPointer<ads::CFloatingDockContainer> floating;
        QSet<QObject*> before; // les fenêtres flottantes d'avant : ADS crée celle d'un onglet en finissant son glisser
        Watch(MainWindow* m, ads::CFloatingDockContainer* f) : QObject(m), w(m), floating(f)
        {
            for (ads::CFloatingDockContainer* o : m->dm_->floatingWidgets()) before.insert(o);
            qApp->installEventFilter(this);
        }
        void mark(QPoint at) const
        {
            const PanelIcons* column = w->iconColumnAt(at);
            for (const IconStrip& s : w->strips_)
                if (s.icons == column) s.icons->showMark(at);
                else s.icons->hideMark();
        }
        void drop(PanelIcons* column, QPoint at)
        {
            ads::CFloatingDockContainer* f = floating;
            if (!f)
                for (ads::CFloatingDockContainer* o : w->dm_->floatingWidgets())
                    if (!before.contains(o)) f = o;
            if (f) w->dropOnIcons(f, column, at);
        }
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() == QEvent::MouseMove) {
                mark(static_cast<QMouseEvent*>(e)->globalPosition().toPoint());
                return false;
            }
            const bool release = e->type() == QEvent::MouseButtonRelease;
            const bool escape = e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape;
            if (!release && !escape) return false;
            qApp->removeEventFilter(this);
            for (const IconStrip& s : w->strips_) s.icons->hideMark();
            w->panelDrag_ = nullptr;
            const QPoint at = release ? static_cast<QMouseEvent*>(e)->globalPosition().toPoint() : QPoint();
            PanelIcons* column = release ? w->iconColumnAt(at) : nullptr;
            // Après ADS, qui finit d'abord son glisser
            QTimer::singleShot(0, this, [this, column, at] {
                if (column) drop(column, at);
                deleteLater();
            });
            return false;
        }
    };
    if (panelDrag_) return;
    auto* watch = new Watch(this, floating);
    panelDrag_ = watch;
    watch->mark(QCursor::pos());
}

PanelIcons* MainWindow::iconColumnAt(QPoint global) const
{
    for (const IconStrip& s : strips_)
        if (s.icons->isVisible() && s.icons->rect().contains(s.icons->mapFromGlobal(global))) return s.icons;
    return nullptr;
}

void MainWindow::dropOnIcons(ads::CFloatingDockContainer* floating, PanelIcons* column, QPoint global)
{
    std::vector<QStringList> groups;
    for (ads::CDockAreaWidget* a : floating->dockContainer()->openedDockAreas())
        if (const QStringList ids = openPanels(a); !ids.isEmpty()) groups.push_back(ids);
    if (groups.empty()) return;
    PanelIcons::Place place = column->placeAt(global);
    columnBusy_ = true;
    for (const QStringList& ids : groups) {
        std::vector<PanelIcons::Panel> panels;
        for (const QString& id : ids) {
            // La place compte les panneaux sortis de cette colonne : la leur s'en va quand ils changent de place
            const auto before = column->groups();
            panels.push_back(stripPanel(id));
            for (size_t g = 0; g < before.size(); ++g) {
                const qsizetype i = before[g].indexOf(id);
                if (i < 0) continue;
                if (before[g].size() == 1) {
                    if (static_cast<int>(g) == place.group) place.newGroup = true;
                    if (static_cast<int>(g) < place.group) --place.group;
                } else if (static_cast<int>(g) == place.group && i < place.index) {
                    --place.index;
                }
            }
        }
        column->insert(place, panels);
        if (place.newGroup) ++place.group; // les groupes suivants, au-dessous
        else place.index += static_cast<int>(panels.size());
    }
    for (const QStringList& ids : groups)
        for (const QString& id : ids) docks_[id]->toggleView(false);
    columnBusy_ = false;
    for (const QStringList& ids : groups)
        for (const QString& id : ids) updateIconPanelAction(id);
    closeEmptyStrips();
    activateWindow();
}

// Une colonne d'icônes de réserve disparaît avec sa dernière icône
void MainWindow::closeEmptyStrips()
{
    for (size_t i = 1; i < strips_.size(); ++i)
        if (!strips_[i].dock->isClosed() && strips_[i].icons->shown().isEmpty()) strips_[i].dock->toggleView(false);
}

// Le contenu des colonnes d'icônes, pour les espaces de travail et le prochain lancement
QVariantList MainWindow::captureIconColumns() const
{
    QVariantList out;
    for (const IconStrip& s : strips_) {
        QVariantList groups;
        for (const QStringList& g : s.icons->groups()) groups << QVariant(g);
        out << QVariantMap{{QStringLiteral("groups"), groups}, {QStringLiteral("memo"), s.memo}, {QStringLiteral("closed"), s.icons->closedPanels()}};
    }
    // Avec la première colonne, les groupes réduits : leur panneau de devant et leur hauteur développée
    QVariantMap reduced;
    for (const ads::CDockWidget* d : docks_)
        if (const auto* area = d->dockAreaWidget(); area && !d->isClosed() && area->currentDockWidget() == d && isReduced(area)) reduced.insert(d->objectName(), area->property(kReduced));
    QStringList floated; // et les panneaux fermés dans une fenêtre flottante
    for (const ads::CDockWidget* d : docks_)
        if (d->isClosed() && d->property(kFloated).toBool()) floated << d->objectName();
    if (!out.isEmpty() && !(reduced.isEmpty() && floated.isEmpty())) {
        QVariantMap first = out.first().toMap();
        if (!reduced.isEmpty()) first.insert(QStringLiteral("reduced"), reduced);
        if (!floated.isEmpty()) first.insert(QStringLiteral("floated"), floated);
        out.first() = first;
    }
    return out;
}

// À appeler après syncIconPanels et PanelIcons::setShown, qui remontre les groupes entiers : les icônes fermées une à une le restent
void MainWindow::closeSavedIcons(const QVariantList& state)
{
    for (size_t i = 0; i < strips_.size(); ++i) {
        const QStringList ids = state.value(static_cast<qsizetype>(i)).toMap().value(QStringLiteral("closed")).toStringList();
        if (ids.isEmpty()) continue;
        strips_[i].icons->closePanels(ids);
        for (const QString& id : ids)
            if (docks_.contains(id)) updateIconPanelAction(id);
    }
    const QVariantMap reduced = state.value(0).toMap().value(QStringLiteral("reduced")).toMap();
    for (auto it = reduced.cbegin(); it != reduced.cend(); ++it) {
        const ads::CDockWidget* d = docks_.value(it.key());
        ads::CDockAreaWidget* area = d && !d->isClosed() ? d->dockAreaWidget() : nullptr;
        if (!area || area->currentDockWidget() != d) continue;
        reduceGroup(area, true);
        area->setProperty(kReduced, it.value());
    }
}

// À appeler avant dm_->restoreState : chaque panneau réduit va dans sa colonne. Une liste vide (disposition gardée
// avant les colonnes de réserve, espace prédéfini) donne la colonne de départ. Ensuite syncIconPanels en sort les
// panneaux que la disposition montre ouverts
void MainWindow::restoreIconColumns(const QVariantList& state)
{
    closeFlyouts();
    docks_[QStringLiteral("glyphs")]->setProperty(kPlacedApart, false);
    const QStringList floated = state.value(0).toMap().value(QStringLiteral("floated")).toStringList();
    for (ads::CDockWidget* d : std::as_const(docks_)) d->setProperty(kFloated, floated.contains(d->objectName()));
    while (strips_.size() < static_cast<size_t>(std::min(state.size(), docks_.size()))) addStrip(); // avant que ADS relise leurs places
    std::vector<std::vector<QStringList>> wanted(strips_.size());
    QSet<QString> used;
    for (size_t i = 0; i < strips_.size(); ++i) {
        const QVariantMap m = state.value(static_cast<qsizetype>(i)).toMap();
        strips_[i].memo = m.value(QStringLiteral("memo")).toMap();
        for (const QVariant& g : m.value(QStringLiteral("groups")).toList()) {
            QStringList ids;
            for (const QString& id : g.toStringList())
                if (docks_.contains(id) && !used.contains(id)) {
                    used.insert(id);
                    ids << id;
                }
            if (!ids.isEmpty()) wanted[i].push_back(ids);
        }
    }
    for (const QStringList& g : homeGroups()) {
        QStringList ids;
        for (const QString& id : g)
            if (!used.contains(id)) ids << id;
        if (!ids.isEmpty()) wanted[0].push_back(ids);
    }
    const auto same = [&] {
        for (size_t i = 0; i < strips_.size(); ++i)
            if (strips_[i].icons->groups() != wanted[i]) return false;
        return true;
    };
    if (same()) return;
    columnBusy_ = true;
    QHash<QString, PanelIcons::Panel> panels;
    for (const IconStrip& s : strips_)
        for (const QString& id : s.icons->allPanels()) panels.insert(id, stripPanel(id));
    for (size_t i = 0; i < strips_.size(); ++i)
        for (const QStringList& ids : wanted[i]) {
            std::vector<PanelIcons::Panel> group;
            for (const QString& id : ids) {
                group.push_back(panels.contains(id) ? panels.take(id) : stripPanel(id));
                group.back().content->hide();
            }
            strips_[i].icons->addGroup(group);
        }
    for (auto it = panels.cbegin(); it != panels.cend(); ++it) setIconDockContent(docks_[it.key()], it->content); // redevenus ordinaires
    columnBusy_ = false;
}
