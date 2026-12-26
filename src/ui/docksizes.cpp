#include "docksizes.h"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <FloatingDockContainer.h>

#include <QApplication>
#include <QDataStream>
#include <QSplitter>
#include <QTimer>

#include <algorithm>
#include <optional>

namespace {

constexpr int kSideWidth = 238; // à côté des documents (PhotoCraft registry::SIDE_WIDTH)

// Sous les documents, onglets compris ; vide : la part qu'ADS donne
std::optional<int> rowHeight(const ads::CDockAreaWidget* area)
{
    int height = 0;
    for (const ads::CDockWidget* d : area->dockWidgets()) {
        if (d->isClosed()) continue;
        const QString id = d->objectName();
        if (id == QLatin1String("timeline")) height = std::max(height, 154);
        else if (id == QLatin1String("paths") || id == QLatin1String("channels")) height = std::max(height, 140);
        else return std::nullopt;
    }
    return height > 0 ? std::optional(height) : std::nullopt;
}

// Les tailles d'un séparateur, avec celle que garde un panneau fermé (QSplitter::sizes() en dit 0)
QList<int> keptSizes(const QSplitter* splitter)
{
    QDataStream in(splitter->saveState());
    qint32 marker = 0, version = 0;
    QList<int> kept, sizes = splitter->sizes();
    in >> marker >> version >> kept;
    if (in.status() == QDataStream::Ok && kept.size() == sizes.size())
        for (qsizetype i = 0; i < sizes.size(); ++i)
            if (sizes[i] == 0) sizes[i] = kept[i];
    return sizes;
}

QSplitter* splitterOf(const QWidget* w)
{
    for (QWidget* p = w->parentWidget(); p; p = p->parentWidget())
        if (auto* s = qobject_cast<QSplitter*>(p)) return s;
    return nullptr;
}

} // namespace

DockSizes::DockSizes(ads::CDockManager* manager) : QObject(manager), manager_(manager)
{
    connect(manager, &ads::CDockContainerWidget::dockAreasAdded, this, &DockSizes::placed);
    // Après le départ du panneau tiré, les colonnes restantes ont pris leur place
    connect(manager, &ads::CDockManager::floatingWidgetCreated, this, [this](ads::CFloatingDockContainer* f) {
        QTimer::singleShot(0, this, [this, f = QPointer<ads::CFloatingDockContainer>(f)] {
            const auto floats = floats_; // la fenêtre qui vient de naître n'a pas encore de largeur à elle
            note();
            floats_ = floats;
        });
    });
    qApp->installEventFilter(this);
    note();
}

bool DockSizes::eventFilter(QObject* watched, QEvent* event)
{
    // Avant chaque geste qui peut déplacer un panneau
    if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::NonClientAreaMouseButtonPress) && watched->isWidgetType()) note();
    return false;
}

void DockSizes::note()
{
    docked_.clear();
    sizes_.clear();
    floats_.clear();
    for (auto* area : manager_->findChildren<ads::CDockAreaWidget*>()) {
        if (area->dockContainer() != manager_) continue;
        docked_.emplace_back(area);
        const QWidget* w = area;
        for (QSplitter* s = splitterOf(w); s && manager_->isAncestorOf(s); w = s, s = splitterOf(s))
            if (const int i = s->indexOf(const_cast<QWidget*>(w)); i >= 0 && s->sizes()[i] > 0) sizes_[w] = s->sizes()[i];
    }
    for (const auto* window : manager_->floatingWidgets())
        for (const auto* panel : window->dockWidgets()) floats_[panel] = window->width();
}

void DockSizes::placed()
{
    if (manager_->isRestoringState()) return void(QTimer::singleShot(0, this, &DockSizes::note));
    std::vector<ads::CDockAreaWidget*> fresh;
    for (auto* area : manager_->findChildren<ads::CDockAreaWidget*>())
        if (area->dockContainer() == manager_ && std::ranges::find(docked_, area, [](const auto& p) { return p.data(); }) == docked_.end()) fresh.push_back(area);
    if (fresh.empty()) return;
    // Une colonne d'icônes a sa propre largeur
    const auto docks = fresh.front()->dockWidgets();
    if (docks.isEmpty() || docks.front()->features().testFlag(ads::CDockWidget::NoTab)) return;
    int floated = 0;
    for (const auto* area : fresh)
        for (const auto* panel : area->dockWidgets()) floated = std::max(floated, floats_.value(panel));
    std::vector<QPointer<ads::CDockAreaWidget>> kept(fresh.begin(), fresh.end());
    QTimer::singleShot(0, this, [this, kept, floated] { // la mise en page d'ADS est alors faite
        std::vector<ads::CDockAreaWidget*> fresh;
        for (const auto& area : kept)
            if (area && area->dockContainer() == manager_) fresh.push_back(area);
        if (!fresh.empty()) fit(fresh.front(), fresh, floated);
        note();
    });
}

void DockSizes::fit(ads::CDockAreaWidget* area, const std::vector<ads::CDockAreaWidget*>& fresh, int floated)
{
    const ads::CDockWidget* documents = manager_->centralWidget();
    if (!documents || !documents->dockAreaWidget()) return;
    const QWidget* central = documents->dockAreaWidget();
    // La branche de la mise en page que ce panneau a prise, à côté de celle des documents
    QWidget* branch = area;
    QSplitter* s = splitterOf(area);
    while (s && !s->isAncestorOf(central)) branch = s, s = splitterOf(s);
    if (!s) return;
    for (const auto* one : branch->findChildren<ads::CDockAreaWidget*>()) // rangé contre un autre panneau : ADS partage leur place
        if (std::ranges::find(fresh, one) == fresh.end()) return;
    const int at = s->indexOf(branch);
    int middle = -1;
    for (int i = 0; i < s->count(); ++i)
        if (s->widget(i) == central || s->widget(i)->isAncestorOf(central)) middle = i;
    if (at < 0 || middle < 0 || at == middle) return;
    const bool beside = s->orientation() == Qt::Horizontal;
    const std::optional<int> wanted = beside ? floated > 0 ? floated : kSideWidth : at > middle ? rowHeight(area) : std::nullopt;
    if (!wanted) return;
    QList<int> sizes = keptSizes(s);
    int total = 0;
    for (int i = 0; i < s->count(); ++i)
        if (!s->widget(i)->isHidden()) total += s->sizes()[i];
    const QSize least = branch->minimumSizeHint().expandedTo(branch->minimumSize());
    sizes[at] = std::max(*wanted, beside ? least.width() : least.height());
    int others = 0;
    for (int i = 0; i < s->count(); ++i) {
        if (i == middle || s->widget(i)->isHidden()) continue;
        if (i != at) sizes[i] = sizes_.value(s->widget(i), sizes[i]);
        others += sizes[i];
    }
    const QSize room = s->widget(middle)->minimumSizeHint();
    sizes[middle] = std::max(beside ? room.width() : room.height(), total - others);
    s->setSizes(sizes);
}
