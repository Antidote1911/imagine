#include "pathspanel.h"

#include "icons.h"
#include "session.h"

#include <QApplication>
#include <QBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QToolButton>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kThumb = 36; // hauteur des vignettes

QToolButton* footButton(const char* icon, const QString& tip)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setIconSize({16, 16});
    b->setToolTip(tip);
    b->setAutoRaise(true);
    return b;
}

bool altHeld()
{
    return QApplication::keyboardModifiers() & Qt::AltModifier;
}

} // namespace

PathsPanel::PathsPanel(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("pathsList"));
    list_->setIconSize({kThumb * 2, kThumb});
    list_->setFrameShape(QFrame::NoFrame);
    list_->setStyleSheet(QStringLiteral("QListWidget { background: #323232; border: none; }"));
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    list_->viewport()->installEventFilter(this);
    root->addWidget(list_, 1);
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (rebuilding_ || !session_) return;
        session_->setActivePath(indexOfRow(row));
    });
    connect(list_, &QListWidget::itemDoubleClicked, this, [this] { emit actionRequested(Action::Rename, true); });
    connect(list_, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QMenu menu;
        fillRowMenu(menu);
        menu.exec(list_->viewport()->mapToGlobal(pos));
    });

    // Boutons du bas, dans l'ordre de Photoshop
    auto* footer = new QWidget;
    auto* foot = new QHBoxLayout(footer);
    foot->setContentsMargins(6, 2, 6, 4);
    foot->addStretch();
    fill_ = footButton("paint-bucket", tr("Remplir le tracé avec la couleur de premier plan"));
    stroke_ = footButton("circle", tr("Contour du tracé avec la forme"));
    selection_ = footButton("circle-dashed", tr("Récupérer le tracé comme sélection"));
    workPath_ = footButton("spline", tr("Créer un tracé de travail à partir de la sélection"));
    mask_ = footButton("circle-dot", tr("Ajouter un masque"));
    add_ = footButton("square-plus", tr("Créer un tracé"));
    remove_ = footButton("trash-2", tr("Supprimer le tracé"));
    fill_->setObjectName(QStringLiteral("pathFill"));
    stroke_->setObjectName(QStringLiteral("pathStroke"));
    selection_->setObjectName(QStringLiteral("pathSelection"));
    workPath_->setObjectName(QStringLiteral("pathFromSelection"));
    add_->setObjectName(QStringLiteral("pathNew"));
    remove_->setObjectName(QStringLiteral("pathDelete"));
    const std::pair<QToolButton*, Action> buttons[] = {{fill_, Action::Fill},         {stroke_, Action::Stroke}, {selection_, Action::Selection},
                                                       {workPath_, Action::WorkPath}, {mask_, Action::Mask},     {add_, Action::New},
                                                       {remove_, Action::Delete}};
    for (const auto& [b, a] : buttons) {
        foot->addWidget(b);
        const Action action = a;
        connect(b, &QToolButton::clicked, this, [this, action] { emit actionRequested(action, altHeld()); });
    }
    root->addWidget(footer);
    rebuild();
}

void PathsPanel::setSession(Session* session)
{
    if (session_ == session) return;
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    if (session_) {
        connect(session_, &Session::pathsChanged, this, &PathsPanel::rebuild);
        connect(session_, &Session::selectionChanged, this, &PathsPanel::updateButtons);
        connect(session_, &Session::sizeChanged, this, &PathsPanel::rebuild);
        connect(session_, &Session::layersChanged, this, &PathsPanel::rebuild); // tracé du calque actif
    }
    rebuild();
}

int PathsPanel::indexOfRow(int row) const
{
    if (!session_ || row < 0) return -1;
    return row < static_cast<int>(session_->paths().size()) ? row : Session::kLayerPath;
}

QImage PathsPanel::thumbnail(const img::Path& path) const
{
    const img::Document& doc = session_->doc();
    const double scale = static_cast<double>(kThumb) / std::max(doc.width(), doc.height());
    const int w = std::max(1, static_cast<int>(std::lround(doc.width() * scale))), h = std::max(1, static_cast<int>(std::lround(doc.height() * scale)));
    // Le tracé, réduit, en gris foncé sur blanc
    img::Path small = path;
    for (img::Subpath& s : small.subpaths)
        for (img::Knot& k : s.knots)
            for (img::PathPoint* p : {&k.anchor, &k.in, &k.out}) *p = {p->x * scale, p->y * scale};
    const std::vector<float> cov = img::pathCoverage(small, {0, 0, w, h});
    QImage im(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int v = 255 - static_cast<int>(std::lround(cov[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] * 175));
            im.setPixel(x, y, qRgb(v, v, v));
        }
    return im;
}

void PathsPanel::rebuild()
{
    rebuilding_ = true;
    const QSignalBlocker block(list_);
    list_->clear();
    if (session_) {
        const auto& paths = session_->paths();
        for (int i = 0; i < static_cast<int>(paths.size()); ++i) {
            auto* item = new QListWidgetItem(QIcon(QPixmap::fromImage(thumbnail(paths[static_cast<size_t>(i)].path))),
                                             QString::fromStdString(paths[static_cast<size_t>(i)].name), list_);
            QFont f = item->font();
            f.setItalic(paths[static_cast<size_t>(i)].work); // tracé de travail en italique
            f.setBold(paths[static_cast<size_t>(i)].clipping); // tracé de détourage en gras, comme Photoshop
            item->setFont(f);
            // Le tracé d'où vient la symétrie de peinture : en bulle d'aide « Tracé de symétrie »
            if (symmetry_ && *symmetry_ && (*symmetry_)->mode == img::SymmetryMode::Path && (*symmetry_)->source == paths[static_cast<size_t>(i)].name)
                item->setToolTip(tr("Tracé de symétrie"));
            item->setSizeHint({0, kThumb + 6});
        }
        // Le tracé du calque actif, en dernier et en italique, comme dans Photoshop
        if (session_->hasLayerPath()) {
            auto* item = new QListWidgetItem(QIcon(QPixmap::fromImage(thumbnail(*session_->pathAt(Session::kLayerPath)))), session_->layerPathName(), list_);
            QFont f = item->font();
            f.setItalic(true);
            item->setFont(f);
            item->setSizeHint({0, kThumb + 6});
        }
        const int active = session_->activePath();
        list_->setCurrentRow(active == Session::kLayerPath ? (session_->hasLayerPath() ? static_cast<int>(paths.size()) : -1) : active);
        if (!session_->pathAt(active)) list_->clearSelection();
    }
    rebuilding_ = false;
    updateButtons();
}

void PathsPanel::updateButtons()
{
    const bool has = session_ && session_->pathAt(session_->activePath());
    for (QToolButton* b : {fill_, stroke_, selection_, remove_}) b->setEnabled(has);
    if (has && session_->activePath() == Session::kLayerPath && session_->doc().activeLayer()->shape) remove_->setEnabled(false);
    workPath_->setEnabled(session_ && session_->doc().hasSelection());
    add_->setEnabled(session_ != nullptr);
    mask_->setEnabled(false); // pas encore fait : les masques vectoriels
}

bool PathsPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == list_->viewport() && event->type() == QEvent::MouseButtonPress && session_) {
        auto* e = static_cast<QMouseEvent*>(event);
        QListWidgetItem* item = list_->itemAt(e->position().toPoint());
        // Un clic dans le vide : plus aucun tracé choisi
        if (!item) {
            session_->setActivePath(-1);
            return true;
        }
        // Ctrl + clic sur la vignette : le tracé devient la sélection
        if ((e->modifiers() & Qt::ControlModifier) && e->position().x() < kThumb * 2 + 8) {
            session_->selectionFromPath(indexOfRow(list_->row(item)), 0, true, img::Mask::Op::Replace);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void PathsPanel::fillPanelMenu(QMenu& menu)
{
    {
        const bool has = session_ && session_->pathAt(session_->activePath());
        menu.addAction(tr("Nouveau tracé…"), this, [this] { emit actionRequested(Action::New, true); })->setEnabled(session_ != nullptr);
        menu.addAction(tr("Dupliquer le tracé…"), this, [this] { emit actionRequested(Action::Duplicate, true); })->setEnabled(has);
        menu.addAction(tr("Supprimer le tracé"), this, [this] { emit actionRequested(Action::Delete, false); })
            ->setEnabled(has && !(session_->activePath() == Session::kLayerPath && session_->doc().activeLayer()->shape));
        menu.addSeparator();
        menu.addAction(tr("Créer un tracé de travail…"), this, [this] { emit actionRequested(Action::WorkPath, true); })
            ->setEnabled(session_ && session_->doc().hasSelection());
        menu.addAction(tr("Définir une sélection…"), this, [this] { emit actionRequested(Action::Selection, true); })->setEnabled(has);
        menu.addAction(tr("Fond du tracé…"), this, [this] { emit actionRequested(Action::Fill, true); })->setEnabled(has);
        menu.addAction(tr("Contour du tracé…"), this, [this] { emit actionRequested(Action::Stroke, true); })->setEnabled(has);
        menu.addSeparator();
        // Un tracé enregistré au moins (le tracé de travail ne peut pas l'être, comme dans Photoshop)
        const bool saved = session_ && std::any_of(session_->paths().begin(), session_->paths().end(), [](const img::NamedPath& p) { return !p.work; });
        QAction* clip = menu.addAction(tr("Tracé de détourage…"), this, [this] { emit actionRequested(Action::Clipping, true); });
        clip->setObjectName(QStringLiteral("pathClipping"));
        clip->setEnabled(saved && !session_->isTransforming());
        menu.addSeparator();
        menu.addAction(tr("Options de panneau…"))->setEnabled(false); // pas encore fait
    }
}

void PathsPanel::setSymmetry(const std::optional<img::Symmetry>* symmetry)
{
    symmetry_ = symmetry;
    rebuild();
}

void PathsPanel::fillRowMenu(QMenu& menu)
{
    fillPanelMenu(menu);
    // La ligne d'un tracé du panneau : il peut devenir la symétrie de peinture, sauf s'il l'est déjà
    const int active = session_ ? session_->activePath() : -1;
    const bool named = active >= 0 && active < static_cast<int>(session_->paths().size());
    const bool on = symmetry_ && symmetry_->has_value();
    const bool isSource = named && on && (*symmetry_)->mode == img::SymmetryMode::Path && (*symmetry_)->source == session_->paths()[static_cast<size_t>(active)].name;
    menu.addSeparator();
    QAction* make = menu.addAction(tr("Créer un tracé de symétrie"), this, [this] { emit actionRequested(Action::Symmetry, false); });
    make->setObjectName(QStringLiteral("pathSymmetry"));
    make->setEnabled(named && !isSource);
    QAction* off = menu.addAction(tr("Désactiver le tracé de symétrie"), this, [this] { emit actionRequested(Action::SymmetryOff, false); });
    off->setObjectName(QStringLiteral("pathSymmetryOff"));
    off->setEnabled(on);
}
