#include "pathspanel.h"

#include "actionrecorder.h"
#include "deletekey.h"

#include "icons.h"
#include "session.h"

#include <QApplication>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QListWidget>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QToolButton>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace {

constexpr std::array<int, 4> kThumbSides{0, 24, 36, 64};

QIcon samplePath(int side)
{
    QPixmap pix(side, side);
    pix.fill(Qt::white);
    QPainter painter(&pix);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setWindow(0, 0, 64, 64);
    QPainterPath leaf;
    leaf.moveTo(9, 55);
    leaf.cubicTo(5, 23, 24, 10, 55, 9);
    leaf.cubicTo(54, 35, 44, 54, 15, 54);
    leaf.lineTo(40, 25);
    leaf.closeSubpath();
    painter.fillPath(leaf, QColor(80, 80, 80));
    painter.end();
    return QIcon(pix);
}

QToolButton* footButton(const char* icon, const QString& tip)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setIconSize({16, 16});
    b->setToolTip(tip);
    b->setAutoRaise(true);
    return b;
}

// Le tracé de la symétrie de peinture en vigueur porte un papillon à droite de sa ligne
constexpr int kSymmetryRole = Qt::UserRole + 1;

class PathDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        constexpr int side = 14;
        QStyledItemDelegate::paint(p, option, index);
        if (index.data(kSymmetryRole).toBool()) icons::get(QStringLiteral("flip-horizontal-2")).paint(p, QRect(option.rect.right() - side - 4, option.rect.center().y() - side / 2, side, side));
    }
};

void markSymmetry(QListWidgetItem* item)
{
    item->setData(kSymmetryRole, true);
    item->setToolTip(QCoreApplication::translate("PathsPanel", "Tracé de symétrie"));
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
    list_->setItemDelegate(new PathDelegate(list_));
    list_->setObjectName(QStringLiteral("pathsList"));
    new DeleteKey(list_, [this](bool press) { return deleteKey && deleteKey(press); });
    const int size = QSettings().value(QStringLiteral("paths/thumbnailSize"), 2).toInt();
    const int side = kThumbSides[size >= 0 && size < int(kThumbSides.size()) ? size : 2];
    list_->setIconSize({side, side});
    list_->setFrameShape(QFrame::NoFrame);
    list_->setStyleSheet(QStringLiteral("QListWidget { background: #323232; border: none; }"));
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    list_->viewport()->installEventFilter(this);
    list_->installEventFilter(this);
    root->addWidget(list_, 1);
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (rebuilding_ || !session_) return;
        if (row >= 0 && !list_->item(row)->isSelected()) {
            // Qt rend courante la première ligne d'une liste qui reçoit le clavier sans en avoir une : ce n'est pas un choix
            rebuilding_ = true;
            list_->selectionModel()->clearCurrentIndex();
            rebuilding_ = false;
            return;
        }
        const int i = indexOfRow(row), before = session_->chosenPath();
        session_->setActivePath(i);
        if (session_->chosenPath() != before) recordActive();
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
    mask_ = footButton("circle-dot", tr("Ajouter un masque vectoriel"));
    add_ = footButton("square-plus", tr("Créer un tracé"));
    remove_ = footButton("trash-2", tr("Supprimer le tracé"));
    fill_->setObjectName(QStringLiteral("pathFill"));
    stroke_->setObjectName(QStringLiteral("pathStroke"));
    selection_->setObjectName(QStringLiteral("pathSelection"));
    workPath_->setObjectName(QStringLiteral("pathFromSelection"));
    mask_->setObjectName(QStringLiteral("pathMask"));
    add_->setObjectName(QStringLiteral("pathNew"));
    remove_->setObjectName(QStringLiteral("pathDelete"));
    const std::pair<QToolButton*, Action> buttons[] = {{fill_, Action::Fill},         {stroke_, Action::Stroke}, {selection_, Action::Selection},
                                                       {workPath_, Action::WorkPath}, {mask_, Action::Mask},     {add_, Action::New},
                                                       {remove_, Action::Delete}};
    for (const auto& [b, a] : buttons) {
        foot->addWidget(b);
        const Action action = a;
        connect(b, &QToolButton::clicked, this, [this, action] {
            bool dialog = altHeld();
            int operation = -1;
            if (action == Action::Selection && dialog) {
                // Alt propose Soustraire, Maj + Alt Intersection ; Maj + Ctrl + Alt charge sans boîte (PhotoCraft #29278)
                const Qt::KeyboardModifiers mods = QApplication::keyboardModifiers();
                const bool shift = mods & Qt::ShiftModifier;
                if (shift && (mods & Qt::ControlModifier)) dialog = false;
                else operation = static_cast<int>(shift ? img::Mask::Op::Intersect : img::Mask::Op::Subtract);
            }
            emit actionRequested(action, dialog, operation);
        });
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
    const double scale = static_cast<double>(list_->iconSize().height()) / std::max(doc.width(), doc.height());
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
        const int side = list_->iconSize().height();
        const int height = std::max(side, list_->fontMetrics().height()) + 6;
        const auto icon = [&](const img::Path& path) {
            return side ? QIcon(QPixmap::fromImage(thumbnail(path))) : QIcon();
        };
        const auto& paths = session_->paths();
        for (int i = 0; i < static_cast<int>(paths.size()); ++i) {
            auto* item = new QListWidgetItem(icon(paths[static_cast<size_t>(i)].path),
                                             QString::fromStdString(paths[static_cast<size_t>(i)].name), list_);
            QFont f = item->font();
            f.setItalic(paths[static_cast<size_t>(i)].work); // tracé de travail en italique
            f.setBold(paths[static_cast<size_t>(i)].clipping); // tracé de détourage en gras, comme Photoshop
            item->setFont(f);
            if (session_->isSymmetryPath(i)) markSymmetry(item);
            item->setSizeHint({0, height});
        }
        // Le tracé du calque actif, en dernier et en italique, comme dans Photoshop
        if (session_->hasLayerPath()) {
            auto* item = new QListWidgetItem(icon(*session_->pathAt(Session::kLayerPath)), session_->layerPathName(), list_);
            QFont f = item->font();
            f.setItalic(true);
            item->setFont(f);
            if (session_->isSymmetryPath(Session::kLayerPath)) markSymmetry(item);
            item->setSizeHint({0, height});
        }
        const int active = session_->chosenPath();
        list_->setCurrentRow(active == Session::kLayerPath ? (session_->hasLayerPath() ? static_cast<int>(paths.size()) : -1) : active);
        if (!session_->pathAt(active)) list_->clearSelection();
    }
    rebuilding_ = false;
    updateButtons();
}

// Le tracé visé devient une étape
void PathsPanel::recordPath(int index) const
{
    recorder::add(recorder::pathChoice(session_->doc(), index));
}

void PathsPanel::recordActive() const { recordPath(session_->chosenPath()); }

void PathsPanel::updateButtons()
{
    const bool has = session_ && session_->pathAt(session_->chosenPath());
    for (QToolButton* b : {fill_, stroke_, selection_, remove_}) b->setEnabled(has);
    if (has && session_->chosenPath() == Session::kLayerPath && session_->doc().activeLayer()->shape) remove_->setEnabled(false);
    workPath_->setEnabled(session_ && session_->doc().hasSelection());
    add_->setEnabled(session_ != nullptr);
    // Le tracé devient le masque vectoriel du calque, comme Calque › Masque vectoriel › Tracé sélectionné
    const img::Layer* layer = session_ ? session_->doc().activeLayer() : nullptr;
    mask_->setEnabled(has && session_->chosenPath() != Session::kLayerPath && layer && session_->doc().selectedLayers().size() < 2 && !layer->vmask && !layer->shape &&
                      !(layer->locks & img::LockAll));
}

// Glisser un tracé sur un bouton du bas : la commande de ce bouton pour lui (PhotoCraft #6553)
void PathsPanel::dropAt(QPoint pos)
{
    if (!session_ || dragRow_ < 0 || dragRow_ >= list_->count()) return;
    const QPoint global = list_->viewport()->mapToGlobal(pos);
    const auto over = [&](const QToolButton* b) { return b->isVisible() && b->isEnabled() && b->rect().contains(b->mapFromGlobal(global)); };
    if (over(remove_)) emit actionRequested(Action::Delete, false);
    else if (over(selection_)) emit actionRequested(Action::Selection, false, static_cast<int>(img::Mask::Op::Replace)); // telle quelle
    else if (over(add_)) emit actionRequested(Action::Duplicate, false);
}

bool PathsPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == list_->viewport() && dragRow_ >= 0) {
        if (event->type() == QEvent::MouseMove) {
            const QPoint pos = static_cast<QMouseEvent*>(event)->position().toPoint();
            if (!dragging_ && (pos - dragFrom_).manhattanLength() >= QApplication::startDragDistance()) {
                dragging_ = true;
                list_->viewport()->setCursor(Qt::ClosedHandCursor);
            }
            return true; // la liste choisirait la ligne survolée
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            const bool was = std::exchange(dragging_, false);
            list_->viewport()->unsetCursor();
            if (was) dropAt(static_cast<QMouseEvent*>(event)->position().toPoint());
            dragRow_ = -1;
            if (was) return true;
        }
    }
    if (watched == list_ && event->type() == QEvent::KeyPress) {
        const auto* e = static_cast<QKeyEvent*>(event);
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !(e->modifiers() & ~Qt::KeypadModifier) && !e->isAutoRepeat()) emit enterPressed();
    }
    if (watched == list_->viewport() && event->type() == QEvent::MouseButtonPress && session_) {
        auto* e = static_cast<QMouseEvent*>(event);
        QListWidgetItem* item = list_->itemAt(e->position().toPoint());
        // Un clic dans le vide : plus aucun tracé choisi
        if (!item) {
            const bool had = session_->chosenPath() != -1;
            session_->setActivePath(-1);
            session_->syncLayerPath(); // la forme du calque actif se montre toujours
            if (had) recordActive();
            return true;
        }
        // Ctrl + clic sur la vignette : le tracé devient la sélection ; Maj l'ajoute, Alt la soustrait, les deux gardent l'intersection
        // (PhotoCraft #3449)
        if ((e->modifiers() & Qt::ControlModifier) && !item->icon().isNull() && e->position().x() < list_->iconSize().width() + 8) {
            const int i = indexOfRow(list_->row(item));
            const bool shift = e->modifiers() & Qt::ShiftModifier, alt = e->modifiers() & Qt::AltModifier;
            const img::Mask::Op op = shift && alt ? img::Mask::Op::Intersect : shift ? img::Mask::Op::Add : alt ? img::Mask::Op::Subtract : img::Mask::Op::Replace;
            if (!session_->selectionFromPath(i, 0, true, op)) return true;
            const int active = session_->chosenPath();
            if (i != active) recordPath(i);
            recorder::add({.kind = recorder::Kind::PathSelection, .v = {double(op), 0, 1}});
            if (i != active) recordActive();
            return true;
        }
        // La liste annonce la ligne courante avant de la choisir : ce clic passerait pour un simple gain de clavier
        const int row = list_->row(item);
        if (!(e->modifiers() & Qt::ControlModifier)) list_->setCurrentRow(row); // peut refaire les lignes
        if (e->button() == Qt::LeftButton && e->modifiers() == Qt::NoModifier) {
            dragRow_ = row;
            dragFrom_ = e->position().toPoint();
            dragging_ = false;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void PathsPanel::fillPanelMenu(QMenu& menu)
{
    {
        const bool has = session_ && session_->pathAt(session_->chosenPath());
        menu.addAction(tr("Nouveau tracé…"), this, [this] { emit actionRequested(Action::New, true); })->setEnabled(session_ != nullptr);
        menu.addAction(tr("Dupliquer le tracé…"), this, [this] { emit actionRequested(Action::Duplicate, true); })->setEnabled(has);
        QAction* drop = menu.addAction(tr("Supprimer le tracé"), this, [this] { emit actionRequested(Action::Delete, false); });
        drop->setObjectName(QStringLiteral("pathDeleteLine"));
        drop->setEnabled(has && !(session_->chosenPath() == Session::kLayerPath && session_->doc().activeLayer()->shape));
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
        menu.addAction(tr("Options de panneau…"), this, &PathsPanel::panelOptions)->setObjectName(QStringLiteral("pathPanelOptions"));
    }
}

void PathsPanel::panelOptions()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Options du panneau Tracés"));
    dlg.setObjectName(QStringLiteral("pathsPanelOptions"));
    auto* layout = new QVBoxLayout(&dlg);
    auto* box = new QGroupBox(tr("Taille des vignettes"));
    auto* sizes = new QHBoxLayout(box);
    QButtonGroup buttons(&dlg);
    const QStringList labels{tr("Aucune"), tr("Petite"), tr("Moyenne"), tr("Grande")};
    for (int i = 0; i < int(kThumbSides.size()); ++i) {
        const int side = kThumbSides[i];
        auto* radio = new QRadioButton;
        radio->setObjectName(QStringLiteral("thumbnailSize%1").arg(i));
        radio->setAccessibleName(labels[i]);
        radio->setToolTip(labels[i]);
        if (side == 0) radio->setText(labels[i]);
        else {
            radio->setIcon(samplePath(side));
            radio->setIconSize({side, side});
        }
        buttons.addButton(radio, i);
        radio->setChecked(list_->iconSize().height() == side);
        sizes->addWidget(radio);
    }
    layout->addWidget(box);
    auto* actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(actions, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(actions, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(actions);
    if (dlg.exec() != QDialog::Accepted || buttons.checkedId() < 0) return;
    const int side = kThumbSides[buttons.checkedId()];
    if (list_->iconSize().height() == side) return;
    QSettings().setValue(QStringLiteral("paths/thumbnailSize"), buttons.checkedId());
    list_->setIconSize({side, side});
    rebuild();
}

void PathsPanel::fillRowMenu(QMenu& menu)
{
    fillPanelMenu(menu);
    // La ligne d'un calque de forme : son tracé est la forme, « Supprimer le tracé » supprime le calque (PhotoCraft #6552).
    // La corbeille et le menu du panneau restent grisés
    if (session_ && session_->chosenPath() == Session::kLayerPath && session_->hasLayerPath() && session_->doc().activeLayer()->shape)
        if (QAction* drop = menu.findChild<QAction*>(QStringLiteral("pathDeleteLine"), Qt::FindDirectChildrenOnly)) drop->setEnabled(!session_->doc().activeLayer()->allLocks());
    // La ligne d'un tracé du panneau : il peut devenir la symétrie de peinture, sauf s'il l'est déjà
    const int active = session_ ? session_->chosenPath() : -1;
    const bool named = active >= 0 && active < static_cast<int>(session_->paths().size());
    const bool on = session_ && session_->symmetry();
    const bool layer = session_ && active == Session::kLayerPath && session_->hasLayerPath();
    const bool isSource = session_ && session_->isSymmetryPath(active);
    menu.addSeparator();
    QAction* make = menu.addAction(tr("Créer un tracé de symétrie"), this, [this] { emit actionRequested(Action::Symmetry, false); });
    make->setObjectName(QStringLiteral("pathSymmetry"));
    make->setEnabled((named || layer) && !isSource);
    QAction* off = menu.addAction(tr("Désactiver le tracé de symétrie"), this, [this] { emit actionRequested(Action::SymmetryOff, false); });
    off->setObjectName(QStringLiteral("pathSymmetryOff"));
    off->setEnabled(on);
}
