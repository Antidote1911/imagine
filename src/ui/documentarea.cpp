#include "documentarea.h"

#include "icons.h"

#include <QHash>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSizeGrip>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace {
// Grands onglets : la hauteur d'une barre de titre (PhotoCraft, size.bar.tab_large)
const QString kLargeTabs = QStringLiteral("QTabBar::tab { padding: 9px 14px 9px 16px; }");
} // namespace

// Page d'onglet : accueille la vue du document quand elle est en onglet
class DocumentArea::Page : public QWidget {
public:
    explicit Page(QWidget* view) : view(view)
    {
        auto* l = new QVBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(view);
    }
    QPointer<QWidget> view;
};

// Fenêtre flottante dans la zone des documents : barre de titre (déplacement, fermeture), poignée de redimensionnement
class DocumentArea::FloatFrame : public QFrame {
public:
    FloatFrame(DocumentArea* area, QWidget* view) : QFrame(area), area(area), view(view)
    {
        setObjectName(QStringLiteral("floatingDocument"));
        setWindowFlags(Qt::SubWindow); // la poignée redimensionne ce cadre, pas la fenêtre
        setFrameShape(QFrame::Box);
        setStyleSheet(QStringLiteral("#floatingDocument { border: 1px solid #1e1e1e; background: #282828; }"
                                     "#floatingTitle { background: #3a3a3a; }"));
        auto* l = new QVBoxLayout(this);
        l->setContentsMargins(1, 1, 1, 1);
        l->setSpacing(0);
        bar = new QWidget;
        bar->setObjectName(QStringLiteral("floatingTitle"));
        bar->setAttribute(Qt::WA_StyledBackground);
        bar->setFixedHeight(24);
        auto* bl = new QHBoxLayout(bar);
        bl->setContentsMargins(8, 0, 2, 0);
        title = new QLabel;
        bl->addWidget(title, 1);
        close = new QToolButton;
        close->setObjectName(QStringLiteral("floatingClose"));
        close->setIcon(icons::get(QStringLiteral("x")));
        close->setIconSize({12, 12});
        close->setAutoRaise(true);
        close->setToolTip(tr("Fermer"));
        bl->addWidget(close);
        l->addWidget(bar);
        l->addWidget(view, 1);
        auto* grip = new QSizeGrip(this);
        auto* gl = new QHBoxLayout;
        gl->setContentsMargins(0, 0, 0, 0);
        gl->addStretch();
        gl->addWidget(grip);
        l->addLayout(gl);
        bar->installEventFilter(this);
        title->installEventFilter(this);
        setMinimumSize(160, 120);
    }
    bool eventFilter(QObject*, QEvent* e) override
    {
        // Déplacement par la barre de titre, sans sortir de la zone des documents
        if (e->type() == QEvent::MouseButtonPress) {
            auto* m = static_cast<QMouseEvent*>(e);
            if (m->button() != Qt::LeftButton) return false;
            grab = m->globalPosition().toPoint() - pos();
            start = pos();
            dragging = true;
            raise();
            return false;
        }
        if (e->type() == QEvent::MouseMove && dragging) {
            const QPoint at = static_cast<QMouseEvent*>(e)->globalPosition().toPoint();
            place(at - grab);
            area->showDropMark(area->slotAt(at));
            return true;
        }
        if (e->type() == QEvent::MouseButtonRelease && std::exchange(dragging, false)) {
            // Lâchée sur une barre d'onglets, elle s'y ancre (PhotoCraft #16415) ; un simple clic n'ancre rien
            area->showDropMark({});
            const QPoint at = static_cast<QMouseEvent*>(e)->globalPosition().toPoint();
            if (pos() != start && view && area->slotAt(at).bar) area->dropDocument(view, at);
        }
        return false;
    }
    void place(QPoint p) // la barre de titre reste dans la zone des documents
    {
        const QRect r = area->rect();
        p.setX(std::clamp(p.x(), std::min(r.left() - width() + 60, r.right() - 60), r.right() - 60));
        p.setY(std::clamp(p.y(), r.top(), std::max(r.top(), r.bottom() - bar->height())));
        move(p);
    }
    DocumentArea* area;
    QPointer<QWidget> view;
    QWidget* bar = nullptr;
    QLabel* title = nullptr;
    QToolButton* close = nullptr;
    QPoint grab, start;
    bool dragging = false;
};

DocumentArea::DocumentArea(QWidget* parent) : QWidget(parent)
{
    tabs_ = new QTabWidget;
    tabs_->setObjectName(QStringLiteral("documentTabs"));
    tabs_->setDocumentMode(true);
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    welcome_ = new QLabel(tr("Créez un document (Ctrl+N), ouvrez une image (Ctrl+O)\nou déposez un fichier dans la fenêtre."));
    welcome_->setAlignment(Qt::AlignCenter);
    welcome_->setEnabled(false);
    tiles_ = new QWidget;
    tiles_->setObjectName(QStringLiteral("documentTiles"));
    auto* tl = new QVBoxLayout(tiles_);
    tl->setContentsMargins(0, 0, 0, 0);
    stack_ = new QStackedWidget;
    stack_->addWidget(welcome_);
    stack_->addWidget(tabs_);
    stack_->addWidget(tiles_);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(stack_);
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) {
        // Le document actif se montre là où il est : dans son cadre, ou sa fenêtre flottante au premier plan
        QWidget* view = documentAt(index);
        if (!view || rebuilding_) return;
        for (QTabWidget* pane : panes_)
            if (pane->indexOf(view) >= 0) pane->setCurrentWidget(view);
        if (QWidget* f = floatingFrame(view)) f->raise();
        showBehindFloat();
    });
    connect(tabs_, &QTabWidget::tabCloseRequested, this, &DocumentArea::closeRequested);
    qApp->installEventFilter(this); // un clic dans une vue la rend active
    showCurrent();
}

void DocumentArea::setLargeTabs(bool on)
{
    if (std::exchange(largeTabs_, on) == on) return;
    tabs_->tabBar()->setStyleSheet(on ? kLargeTabs : QString());
    for (auto* p : panes_) p->tabBar()->setStyleSheet(on ? kLargeTabs : QString());
}

QWidget* DocumentArea::documentAt(int index) const
{
    auto* page = static_cast<Page*>(tabs_->widget(index));
    return page ? page->view.data() : nullptr;
}

int DocumentArea::indexOf(const QWidget* view) const
{
    if (!view) return -1;
    for (int i = 0; i < tabs_->count(); ++i)
        if (documentAt(i) == view) return i;
    return -1;
}

int DocumentArea::count() const
{
    return tabs_->count();
}

int DocumentArea::frameCount() const
{
    return static_cast<int>(panes_.size());
}

bool DocumentArea::isFloating(const QWidget* view) const
{
    return floatingFrame(view) != nullptr;
}

QWidget* DocumentArea::floatingFrame(const QWidget* view) const
{
    for (const QPointer<FloatFrame>& f : floats_)
        if (f && f->view == view) return f;
    return nullptr;
}

void DocumentArea::addDocument(QWidget* view, const QWidget* after)
{
    const QWidget* current = after ? after : documentAt(tabs_->currentIndex());
    const int index = tabs_->insertTab(after ? indexOf(after) + 1 : tabs_->count(), new Page(view), QString());
    // En mosaïque, le nouveau document rejoint le cadre du document actif (le premier cadre sinon)
    if (!panes_.empty()) {
        QTabWidget* target = panes_.front();
        for (QTabWidget* pane : panes_)
            if (current && pane->indexOf(const_cast<QWidget*>(current)) >= 0) target = pane;
        target->insertTab(after ? target->indexOf(const_cast<QWidget*>(after)) + 1 : target->count(), view, QString());
    }
    tabs_->setCurrentIndex(index);
    showCurrent();
}

void DocumentArea::removeDocument(int index)
{
    auto* page = static_cast<Page*>(tabs_->widget(index));
    if (!page) return;
    QWidget* view = page->view;
    bool emptyPane = false;
    for (QTabWidget* pane : panes_)
        if (const int i = pane->indexOf(view); i >= 0) {
            pane->removeTab(i);
            emptyPane = emptyPane || pane->count() == 0;
        }
    for (QPointer<FloatFrame>& f : floats_)
        if (f && f->view == view) {
            f->hide();
            f->deleteLater();
            f = nullptr;
        }
    std::erase_if(floats_, [](const QPointer<FloatFrame>& f) { return !f; });
    tabs_->removeTab(index);
    if (view) {
        view->hide();
        view->setParent(nullptr);
        // La vue sort aussitôt des documents de la fenêtre. La page reste son propriétaire
        // jusqu'à la suppression différée, même si la fenêtre est détruite avant le prochain
        // tour de boucle. La vue ne doit jamais survivre aux outils de cette fenêtre.
        connect(page, &QObject::destroyed, view, [view] { delete view; });
    }
    page->deleteLater();
    // Les onglets restants peuvent tous être masqués (fenêtres flottantes) : la barre ne choisit alors aucun document
    if (tabs_->currentIndex() < 0 && tabs_->count() > 0) tabs_->setCurrentIndex(std::min(index, tabs_->count() - 1));
    if (emptyPane && customTiles_) dropEmptyPanes();
    else if (emptyPane) buildTiles();
    showCurrent();
}

void DocumentArea::dropEmptyPanes()
{
    for (QTabWidget* pane : std::vector(panes_)) {
        if (pane->count() > 0) continue;
        std::erase(panes_, pane);
        QWidget* gone = pane;
        // Un séparateur qui ne sépare plus rien s'en va avec lui
        while (auto* s = qobject_cast<QSplitter*>(gone->parentWidget())) {
            if (s->count() > 1) break;
            gone = s;
        }
        gone->hide();
        gone->setParent(nullptr);
        gone->deleteLater();
    }
    if (panes_.size() > 1) return;
    // Un seul cadre : de simples onglets, dans son ordre
    int to = 0;
    for (QTabWidget* pane : panes_)
        for (int i = 0; i < pane->count(); ++i)
            if (const int from = indexOf(pane->widget(i)); from >= 0) {
                if (from != to) tabs_->tabBar()->moveTab(from, to);
                ++to;
            }
    layout_ = Layout::Tabs;
    buildTiles();
}

DocumentArea::Slot DocumentArea::slotAt(QPoint global) const
{
    const auto in = [global](QTabWidget* t) -> Slot {
        const QTabBar* bar = t->tabBar();
        // Toute la largeur du cadre, à la hauteur de sa barre
        const int height = bar->isVisible() && bar->height() > 0 ? bar->height() : 30;
        if (!QRect(0, 0, t->width(), height).contains(t->mapFromGlobal(global))) return {};
        const QPoint p(bar->mapFromGlobal(global).x(), bar->height() / 2);
        const int i = bar->tabAt(p);
        return {t, i < 0 ? t->count() : i + (p.x() > bar->tabRect(i).center().x())};
    };
    if (panes_.empty()) return tabs_->count() > 0 ? in(tabs_) : Slot{};
    for (QTabWidget* pane : panes_)
        if (const Slot s = in(pane); s.bar) return s;
    return {};
}

void DocumentArea::removeFrame(QWidget* view)
{
    for (QPointer<FloatFrame>& f : floats_)
        if (f && f->view == view) {
            f->hide();
            f->deleteLater();
            f = nullptr;
        }
    std::erase_if(floats_, [](const QPointer<FloatFrame>& f) { return !f; });
}

void DocumentArea::dropDocument(QWidget* view, QPoint global)
{
    const int from = indexOf(view);
    if (from < 0) return;
    const Slot slot = slotAt(global);
    const bool floating = isFloating(view);
    if (!slot.bar) {
        customTiles_ = !panes_.empty(); // les autres documents restent dans leurs cadres
        floatDocument(view);
        // Le pointeur tient la barre de titre
        if (auto* f = static_cast<FloatFrame*>(floatingFrame(view)); f && !floating) f->place(mapFromGlobal(global) - QPoint(std::min(60, f->width() / 2), f->bar->height() / 2));
    } else if (slot.bar == tabs_) {
        dock(view); // la vue sort de sa fenêtre
        removeFrame(view);
        tabs_->tabBar()->moveTab(from, std::clamp(slot.index - (slot.index > from), 0, tabs_->count() - 1));
    } else {
        rebuilding_ = true;
        customTiles_ = true;
        int to = slot.index;
        for (QTabWidget* pane : panes_)
            if (const int i = pane->indexOf(view); i >= 0) {
                if (pane == slot.bar && i < to) --to;
                pane->removeTab(i);
            }
        const int t = slot.bar->insertTab(to, view, tabs_->tabText(from));
        slot.bar->setTabToolTip(t, tabs_->tabToolTip(from));
        view->show();
        tabs_->setTabVisible(from, true);
        removeFrame(view);
        slot.bar->setCurrentWidget(view);
        rebuilding_ = false;
        dropEmptyPanes();
    }
    tabs_->setCurrentIndex(indexOf(view));
    activate(view);
    showCurrent();
    view->setFocus();
    emit documentMoved();
}

void DocumentArea::showDropMark(const Slot& slot)
{
    if (!slot.bar) {
        if (mark_) mark_->hide();
        return;
    }
    if (!mark_) {
        mark_ = new QWidget(this);
        mark_->setAttribute(Qt::WA_TransparentForMouseEvents);
        mark_->setStyleSheet(QStringLiteral("background: #3b8eea;"));
    }
    const QTabBar* bar = slot.bar->tabBar();
    int last = -1; // l'onglet visible avant la place
    for (int i = 0; i < std::min(slot.index, bar->count()); ++i)
        if (bar->isTabVisible(i)) last = i;
    const QPoint at = slot.bar->mapTo(this, QPoint(0, 0)) + QPoint(last < 0 ? 0 : bar->tabRect(last).right() - 1, 0);
    mark_->setGeometry(QRect(at, QSize(3, bar->isVisible() && bar->height() > 0 ? bar->height() : 30)));
    mark_->show();
    mark_->raise();
}

void DocumentArea::endTabDrag()
{
    drag_ = {};
    showDropMark({});
    if (ghost_) ghost_->hide();
}

bool DocumentArea::tabDragEvent(QObject* watched, QEvent* event)
{
    const auto type = event->type();
    if (type == QEvent::MouseButtonPress) {
        if (drag_.view) endTabDrag();
        const auto* m = static_cast<QMouseEvent*>(event);
        auto* bar = qobject_cast<QTabBar*>(watched);
        auto* owner = bar ? qobject_cast<QTabWidget*>(bar->parentWidget()) : nullptr;
        if (!owner || m->button() != Qt::LeftButton || (owner != tabs_ && std::ranges::find(panes_, owner) == panes_.end())) return false;
        const int i = bar->tabAt(m->position().toPoint());
        if (i >= 0) drag_ = {bar, owner == tabs_ ? documentAt(i) : owner->widget(i), m->globalPosition().toPoint(), m->position().toPoint()};
        return false;
    }
    if (!drag_.view) return false;
    if (drag_.torn && (type == QEvent::ShortcutOverride || type == QEvent::KeyPress) && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept(); // Échap : l'onglet reste où il était
        if (type == QEvent::KeyPress) endTabDrag();
        return true;
    }
    if (type == QEvent::MouseMove && (drag_.torn || watched == drag_.bar)) {
        const auto* m = static_cast<QMouseEvent*>(event);
        const QPoint at = m->globalPosition().toPoint();
        if (!(m->buttons() & Qt::LeftButton)) { // le relâchement s'est perdu
            endTabDrag();
            return false;
        }
        if (!drag_.torn) {
            // Dans la barre, l'onglet change de rang ; il en sort à 20 pixels au-dessus ou au-dessous, ou sur une autre
            const int y = drag_.bar->mapFromGlobal(at).y();
            const QTabWidget* other = slotAt(at).bar;
            if (y > -20 && y < drag_.bar->height() + 20 && (!other || other == drag_.bar->parentWidget())) return false;
            const QPointer<QTabBar> bar = drag_.bar;
            const TabDrag kept = std::exchange(drag_, {});
            QMouseEvent done(QEvent::MouseButtonRelease, kept.inBar, kept.press, Qt::LeftButton, Qt::NoButton, m->modifiers());
            QCoreApplication::sendEvent(bar, &done); // la barre finit son propre glisser
            drag_ = kept;
            if (!drag_.view || !drag_.bar) return false;
            drag_.torn = true;
            if (!ghost_) {
                ghost_ = new QLabel(window());
                ghost_->setObjectName(QStringLiteral("documentTabGhost"));
                ghost_->setAttribute(Qt::WA_TransparentForMouseEvents);
                ghost_->setStyleSheet(QStringLiteral("background: #3a3a3a; border: 1px solid #1e1e1e; padding: 4px 10px;"));
            }
            ghost_->setText(tabs_->tabText(indexOf(drag_.view)));
            ghost_->adjustSize();
        }
        ghost_->move(window()->mapFromGlobal(at) + QPoint(12, 6));
        ghost_->show();
        ghost_->raise();
        showDropMark(slotAt(at));
        return true;
    }
    if (type == QEvent::MouseButtonRelease && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        const TabDrag held = drag_;
        endTabDrag();
        if (!held.torn) return false;
        if (held.view) dropDocument(held.view, static_cast<QMouseEvent*>(event)->globalPosition().toPoint());
        return true;
    }
    return false;
}

void DocumentArea::setTitle(QWidget* view, const QString& title, const QString& toolTip)
{
    const int i = indexOf(view);
    if (i < 0) return;
    tabs_->setTabText(i, title);
    tabs_->setTabToolTip(i, toolTip);
    for (QTabWidget* pane : panes_)
        if (const int k = pane->indexOf(view); k >= 0) {
            pane->setTabText(k, title);
            pane->setTabToolTip(k, toolTip);
        }
    for (const QPointer<FloatFrame>& f : floats_)
        if (f && f->view == view) {
            f->title->setText(title);
            f->setToolTip(toolTip);
        }
}

int DocumentArea::frames(Layout layout)
{
    switch (layout) {
    case Layout::TwoUpHorizontal:
    case Layout::TwoUpVertical: return 2;
    case Layout::ThreeUpHorizontal:
    case Layout::ThreeUpVertical:
    case Layout::ThreeUpStacked: return 3;
    case Layout::FourUp: return 4;
    case Layout::SixUp: return 6;
    default: return 0;
    }
}

void DocumentArea::dock(QWidget* view)
{
    for (int i = 0; i < tabs_->count(); ++i) {
        auto* page = static_cast<Page*>(tabs_->widget(i));
        if (page->view != view) continue;
        page->layout()->addWidget(view);
        view->show();
        tabs_->setTabVisible(i, true);
    }
}

std::vector<QWidget*> DocumentArea::tiledDocuments() const
{
    std::vector<QWidget*> out;
    QWidget* current = documentAt(tabs_->currentIndex());
    if (current && !isFloating(current)) out.push_back(current);
    for (int i = 0; i < tabs_->count(); ++i)
        if (QWidget* v = documentAt(i); v && v != current && !isFloating(v)) out.push_back(v);
    return out;
}

std::vector<QTabWidget*> DocumentArea::readingOrder() const
{
    if (customized() || (layout_ != Layout::FourUp && layout_ != Layout::SixUp) || panes_.size() < 2) return panes_;
    const size_t perRow = panes_.size() / 2; // grilles construites rangée par rangée
    std::vector<QTabWidget*> out;
    for (size_t c = 0; c < perRow; ++c) {
        out.push_back(panes_[c]);
        out.push_back(panes_[perRow + c]);
    }
    return out;
}

std::vector<DocumentArea::Group> DocumentArea::currentGroups() const
{
    std::vector<Group> out;
    QWidget* active = documentAt(tabs_->currentIndex());
    if (panes_.empty()) { // la barre d'onglets est un cadre
        Group g;
        for (int i = 0; i < tabs_->count(); ++i)
            if (QWidget* v = documentAt(i); v && !isFloating(v)) g.docs.push_back(v);
        if (!g.docs.empty()) {
            g.shown = std::ranges::find(g.docs, active) != g.docs.end() ? active : g.docs.back();
            out.push_back(g);
        }
    }
    for (QTabWidget* pane : readingOrder()) {
        Group g;
        for (int i = 0; i < pane->count(); ++i) g.docs.push_back(pane->widget(i));
        g.shown = pane->currentWidget();
        if (!g.docs.empty()) out.push_back(g);
    }
    // Fenêtres flottantes : un cadre d'un onglet chacune, dans l'ordre d'empilement (de l'arrière vers l'avant)
    for (QObject* o : children())
        for (const QPointer<FloatFrame>& f : floats_)
            if (f && o == f.data() && f->view) out.push_back({{f->view.data()}, f->view.data()});
    return out;
}

std::vector<DocumentArea::Group> DocumentArea::regroup(std::vector<Group> g, int n, QWidget* active)
{
    const auto holds = [active](const Group& x) { return std::ranges::find(x.docs, active) != x.docs.end(); };
    if (static_cast<int>(g.size()) > n) {
        // Plus de cadres que la disposition n'en demande : le cadre du document actif en tête, les suivants dans
        // l'ordre, le reste rejoint le cadre du document actif
        const auto lead = std::ranges::find_if(g, holds);
        const size_t first = lead == g.end() ? 0 : static_cast<size_t>(lead - g.begin());
        std::vector<Group> out{g[first]};
        for (size_t i = 0; i < g.size(); ++i) {
            if (i == first) continue;
            if (static_cast<int>(out.size()) < n) out.push_back(g[i]);
            else out.front().docs.insert(out.front().docs.end(), g[i].docs.begin(), g[i].docs.end());
        }
        g = std::move(out);
    }
    // Moins de cadres : chacun garde sa place ; chaque nouveau cadre prend le dernier onglet qui n'est pas le
    // document actif dans le dernier cadre qui a plus d'un onglet
    while (static_cast<int>(g.size()) < n) {
        auto from = std::find_if(g.rbegin(), g.rend(), [](const Group& x) { return x.docs.size() > 1; });
        if (from == g.rend()) {
            g.push_back({}); // pas assez de documents : cadre vide
            continue;
        }
        auto& d = from->docs;
        auto k = std::find_if(d.rbegin(), d.rend(), [active](QWidget* v) { return v != active; });
        QWidget* v = *k;
        d.erase(std::next(k).base());
        if (from->shown == v) from->shown = d.back();
        g.push_back({{v}, v});
    }
    for (Group& x : g)
        if (holds(x)) x.shown = active; // le document actif reste affiché
    return g;
}

void DocumentArea::buildTiles(const std::vector<Group>* preset)
{
    rebuilding_ = true;
    customTiles_ = false;
    const int current = tabs_->currentIndex();
    // Les vues reviennent dans leurs pages avant que les cadres soient supprimés
    for (QTabWidget* pane : panes_)
        while (pane->count() > 0) {
            QWidget* v = pane->widget(0);
            pane->removeTab(0);
            dock(v);
        }
    panes_.clear();
    while (QLayoutItem* item = tiles_->layout()->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const std::vector<QWidget*> docs = tiledDocuments();
    if (layout_ != Layout::Tabs && !docs.empty()) {
        const int n = static_cast<int>(docs.size());
        int nFrames = frames(layout_);
        if (nFrames == 0) nFrames = n; // Tout en mosaïque, Mosaïque : un cadre par document
        const auto pane = [this] {
            auto* p = new QTabWidget;
            p->setDocumentMode(true);
            p->setTabsClosable(true);
            p->setMovable(true);
            p->setObjectName(QStringLiteral("documentFrame"));
            if (largeTabs_) p->tabBar()->setStyleSheet(kLargeTabs);
            connect(p, &QTabWidget::currentChanged, this, [this, p](int i) {
                if (!rebuilding_ && i >= 0) activate(p->widget(i));
            });
            connect(p, &QTabWidget::tabCloseRequested, this, [this, p](int i) { emit closeRequested(indexOf(p->widget(i))); });
            panes_.push_back(p);
            return p;
        };
        const auto line = [&](Qt::Orientation o, int k) {
            auto* s = new QSplitter(o);
            s->setChildrenCollapsible(false);
            s->setHandleWidth(3);
            for (int i = 0; i < k; ++i) s->addWidget(pane());
            return s;
        };
        QSplitter* root = nullptr;
        switch (layout_) {
        case Layout::TileAllVertically:
        case Layout::TwoUpVertical:
        case Layout::ThreeUpVertical: root = line(Qt::Horizontal, nFrames); break; // côte à côte
        case Layout::TileAllHorizontally:
        case Layout::TwoUpHorizontal:
        case Layout::ThreeUpHorizontal: root = line(Qt::Vertical, nFrames); break; // les uns sous les autres
        case Layout::ThreeUpStacked: // un grand cadre à gauche, deux empilés à droite
            root = line(Qt::Horizontal, 1);
            root->addWidget(line(Qt::Vertical, 2));
            break;
        case Layout::FourUp:
        case Layout::SixUp: { // deux rangées de deux ou trois cadres
            root = new QSplitter(Qt::Vertical);
            root->setChildrenCollapsible(false);
            root->setHandleWidth(3);
            const int perRow = nFrames / 2;
            root->addWidget(line(Qt::Horizontal, perRow));
            root->addWidget(line(Qt::Horizontal, perRow));
            break;
        }
        default: { // Mosaïque : grille presque carrée, remplie colonne par colonne (PhotoCraft #16887)
            const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(n))));
            const int rows = (n + cols - 1) / cols;
            root = new QSplitter(Qt::Horizontal);
            root->setChildrenCollapsible(false);
            root->setHandleWidth(3);
            for (int c = 0; c * rows < n; ++c) root->addWidget(line(Qt::Vertical, std::min(rows, n - c * rows)));
            break;
        }
        }
        // Cadres de taille égale
        const std::function<void(QSplitter*)> even = [&](QSplitter* s) {
            s->setSizes(QList<int>(s->count(), 1000));
            for (int i = 0; i < s->count(); ++i)
                if (auto* sub = qobject_cast<QSplitter*>(s->widget(i))) even(sub);
        };
        even(root);
        tiles_->layout()->addWidget(root);
        if (preset) {
            // Cadres donnés par regroup() (PhotoCraft #19780), placés colonne par colonne
            const std::vector<QTabWidget*> frames = readingOrder();
            for (size_t i = 0; i < preset->size() && i < frames.size(); ++i) {
                for (QWidget* v : (*preset)[i].docs) {
                    const int t = frames[i]->addTab(v, tabs_->tabText(indexOf(v)));
                    frames[i]->setTabToolTip(t, tabs_->tabToolTip(indexOf(v)));
                    v->show();
                }
                if ((*preset)[i].shown) frames[i]->setCurrentWidget((*preset)[i].shown);
            }
        } else if (frames(layout_) > 0) {
            // 2, 3, 4 et 6 vues (PhotoCraft #16884, placements mesurés) : chaque autre cadre prend un document depuis la
            // fin de la barre d'onglets, le document actif sauté ; le cadre du document actif garde celui-ci et tous les
            // autres, dans l'ordre des onglets. Dans les grilles, les cadres se remplissent colonne par colonne.
            std::vector<QTabWidget*> order;
            if (layout_ == Layout::FourUp || layout_ == Layout::SixUp) {
                const int perRow = nFrames / 2;
                for (int k = 1; k < nFrames; ++k) order.push_back(panes_[static_cast<size_t>((k % 2) * perRow + k / 2)]);
            } else {
                order.assign(panes_.begin() + 1, panes_.end());
            }
            std::vector<QWidget*> strip; // la barre d'onglets, dans son ordre
            for (int i = 0; i < tabs_->count(); ++i)
                if (QWidget* v = documentAt(i); v && !isFloating(v)) strip.push_back(v);
            QHash<QWidget*, QTabWidget*> home;
            size_t next = strip.size();
            for (QTabWidget* pane : order) {
                while (next > 0 && strip[next - 1] == docs.front()) --next;
                if (next == 0) break;
                home.insert(strip[--next], pane);
            }
            for (QWidget* v : strip) {
                QTabWidget* p = home.value(v, panes_.front());
                const int t = p->addTab(v, tabs_->tabText(indexOf(v)));
                p->setTabToolTip(t, tabs_->tabToolTip(indexOf(v)));
                v->show();
            }
            for (QTabWidget* p : panes_) p->setCurrentIndex(0);
            panes_.front()->setCurrentWidget(docs.front());
        } else {
            // Mosaïque et Tout en mosaïque : un document par cadre, dans l'ordre de la barre d'onglets (PhotoCraft #16887)
            std::vector<QWidget*> strip;
            for (int i = 0; i < tabs_->count(); ++i)
                if (QWidget* v = documentAt(i); v && !isFloating(v)) strip.push_back(v);
            for (int i = 0; i < n && i < static_cast<int>(strip.size()); ++i) {
                QTabWidget* p = panes_[static_cast<size_t>(std::min(i, static_cast<int>(panes_.size()) - 1))];
                const int t = p->addTab(strip[static_cast<size_t>(i)], tabs_->tabText(indexOf(strip[static_cast<size_t>(i)])));
                p->setTabToolTip(t, tabs_->tabToolTip(indexOf(strip[static_cast<size_t>(i)])));
                strip[static_cast<size_t>(i)]->show();
            }
            for (QTabWidget* p : panes_) p->setCurrentIndex(0);
        }
    }
    tabs_->setCurrentIndex(current);
    rebuilding_ = false;
    showCurrent();
}

void DocumentArea::showCurrent()
{
    if (tabs_->count() == 0) stack_->setCurrentWidget(welcome_);
    else if (!panes_.empty()) stack_->setCurrentWidget(tiles_);
    else stack_->setCurrentWidget(tabs_);
    for (const QPointer<FloatFrame>& f : floats_)
        if (f) f->raise();
    showBehindFloat();
}

void DocumentArea::showBehindFloat()
{
    const int current = tabs_->currentIndex();
    QWidget* view = documentAt(current);
    if (!view || rebuilding_ || !panes_.empty()) return;
    if (!isFloating(view)) {
        behind_ = view;
        return;
    }
    int shown = behind_ && !isFloating(behind_) ? indexOf(behind_) : -1;
    for (int d = 1; shown < 0 && d < tabs_->count(); ++d) // sinon le plus proche
        for (const int i : {current - d, current + d})
            if (shown < 0 && documentAt(i) && !isFloating(documentAt(i))) shown = i;
    // La pile seule : l'onglet courant reste celui du document actif
    auto* pages = tabs_->findChild<QStackedWidget*>(QString(), Qt::FindDirectChildrenOnly);
    if (shown >= 0 && pages) pages->setCurrentWidget(tabs_->widget(shown));
}

void DocumentArea::activate(QWidget* view)
{
    const int i = indexOf(view);
    if (i >= 0 && i != tabs_->currentIndex()) tabs_->setCurrentIndex(i);
    if (QWidget* f = floatingFrame(view)) f->raise();
}

void DocumentArea::arrange(Layout layout)
{
    // 2 vues, 3 vues verticales, 4 et 6 vues depuis des documents déjà répartis (plusieurs cadres ou fenêtres
    // flottantes) : les cadres existants sont gardés (PhotoCraft #19780). Les autres dispositions repartent de la
    // barre d'onglets.
    // Tout regrouper dans des onglets les réunit dans l'ordre des cadres, celui du document actif d'abord, et la barre
    // d'onglets prend cet ordre. Hors de ces cas (plusieurs cadres à côté de plusieurs fenêtres flottantes),
    // l'ordre de la barre reste.
    QWidget* active = documentAt(tabs_->currentIndex());
    std::vector<Group> preset = currentGroups();
    const bool mixed = panes_.size() > 1 && std::ranges::count_if(floats_, [](const QPointer<FloatFrame>& f) { return !f.isNull(); }) > 1;
    const bool inPaneOrder = preset.size() > 1 && !mixed && std::ranges::any_of(preset, [active](const Group& g) {
        return std::ranges::find(g.docs, active) != g.docs.end();
    });
    const bool keep = layout == Layout::TwoUpHorizontal || layout == Layout::TwoUpVertical || layout == Layout::ThreeUpVertical
                      || layout == Layout::FourUp || layout == Layout::SixUp;
    if (inPaneOrder && layout == Layout::Tabs) {
        std::vector<Group> joined = regroup(std::move(preset), 1, active);
        int to = 0;
        for (QWidget* v : joined.front().docs)
            if (const int from = indexOf(v); from >= 0) {
                if (from != to) tabs_->tabBar()->moveTab(from, to);
                ++to;
            }
    }
    if (!keep || !inPaneOrder) preset.clear();
    else preset = regroup(std::move(preset), frames(layout), active);
    // Les fenêtres flottantes reviennent dans la disposition
    for (QPointer<FloatFrame>& f : floats_) {
        if (!f) continue;
        QWidget* v = f->view;
        dock(v);
        f->hide();
        f->deleteLater();
    }
    floats_.clear();
    layout_ = layout;
    buildTiles(preset.empty() ? nullptr : &preset);
    // Le document actif reste l'onglet affiché
    if (QWidget* v = documentAt(tabs_->currentIndex())) activate(v);
}

QSize DocumentArea::imageFrameSize(QSize image, QSize available)
{
    const QSize least(240, 160); // place des commandes de la fenêtre
    available = available.expandedTo(least);
    image = image.expandedTo({1, 1});
    const double up = std::max(double(least.width()) / image.width(), double(least.height()) / image.height());
    const double down = std::min(double(available.width()) / image.width(), double(available.height()) / image.height());
    const double scale = std::min(std::max(1.0, up), down);
    return QSize(static_cast<int>(std::ceil(image.width() * scale)), static_cast<int>(std::ceil(image.height() * scale))).expandedTo(least).boundedTo(available);
}

void DocumentArea::placeFloat(FloatFrame* f, int slot, bool cascade)
{
    // À la taille de l'image à 100 % (la moitié de la zone pour Cascade), en escalier depuis le coin supérieur gauche
    const QSize image = imageSize && !cascade ? imageSize(f->view) : QSize();
    const QSize size = image.isEmpty() ? QSize(std::max(240, width() / 2), std::max(180, height() / 2)) : imageFrameSize(image, this->size());
    const int step = 26;
    const int room = std::max(1, std::min((width() - size.width()) / step, (height() - size.height()) / step) + 1);
    const int k = slot % room;
    f->setGeometry(QRect(QPoint(k * step, k * step), size));
}

void DocumentArea::floatDocument(QWidget* view)
{
    const int index = indexOf(view);
    if (index < 0) return;
    if (QWidget* f = floatingFrame(view)) {
        f->raise();
        return;
    }
    for (QTabWidget* pane : panes_)
        if (const int i = pane->indexOf(view); i >= 0) pane->removeTab(i);
    auto* f = new FloatFrame(this, view);
    f->title->setText(tabs_->tabText(index));
    f->setToolTip(tabs_->tabToolTip(index));
    connect(f->close, &QToolButton::clicked, this, [this, view] { emit closeRequested(indexOf(view)); });
    placeFloat(f, static_cast<int>(floats_.size()), false);
    floats_.push_back(f);
    view->show();
    f->show();
    f->raise();
    // L'onglet disparaît de la barre ; le document reste actif
    tabs_->setTabVisible(index, false);
    tabs_->setCurrentIndex(index);
    if (customTiles_) dropEmptyPanes();
    else if (!panes_.empty()) buildTiles();
    showCurrent();
}

void DocumentArea::floatAll()
{
    const QWidget* current = documentAt(tabs_->currentIndex());
    layout_ = Layout::Tabs;
    buildTiles();
    for (int i = 0; i < tabs_->count(); ++i)
        if (QWidget* v = documentAt(i); v != current) floatDocument(v);
    if (current) {
        // Le document actif le reste, même si sa fenêtre flottait déjà, et finit l'escalier au premier plan (PhotoCraft #28371)
        floatDocument(const_cast<QWidget*>(current));
        activate(const_cast<QWidget*>(current));
        if (QWidget* f = floatingFrame(current)) {
            const auto at = std::ranges::find_if(floats_, [f](const QPointer<FloatFrame>& p) { return p.data() == f; });
            if (at != floats_.end()) std::rotate(at, at + 1, floats_.end());
        }
    }
    int slot = 0;
    for (const QPointer<FloatFrame>& f : floats_)
        if (f) {
            placeFloat(f, slot++, false);
            f->raise();
        }
}

void DocumentArea::cascade()
{
    floatAll();
    // Escalier dans l'ordre des onglets, chaque fenêtre au-dessus de la précédente pour que tous les titres se voient ;
    // le document actif en dernier, au premier plan
    const int current = tabs_->currentIndex();
    std::vector<int> order;
    for (int i = 0; i < tabs_->count(); ++i)
        if (i != current) order.push_back(i);
    if (current >= 0) order.push_back(current);
    int slot = 0;
    for (int i : order)
        if (auto* f = static_cast<FloatFrame*>(floatingFrame(documentAt(i)))) {
            placeFloat(f, slot++, true);
            f->raise();
        }
}

bool DocumentArea::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == welcome_ && event->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        emit openRequested();
        return true;
    }
    if (watched->isWidgetType() && tabDragEvent(watched, event)) return true;
    if (event->type() != QEvent::MouseButtonPress || !watched->isWidgetType()) return false;
    // Clic dans une vue de document (ou dans une fenêtre flottante) : elle devient active
    for (auto* w = static_cast<QWidget*>(watched); w && w != this; w = w->parentWidget()) {
        if (auto* f = dynamic_cast<FloatFrame*>(w)) {
            if (f->view) activate(f->view);
            return false;
        }
        if (w->parentWidget() && (dynamic_cast<Page*>(w->parentWidget()) || qobject_cast<QStackedWidget*>(w->parentWidget())) && indexOf(w) >= 0) {
            activate(w);
            return false;
        }
    }
    return false;
}
