#include "layerspanel.h"

#include "blendcombo.h"
#include "icons.h"
#include "imagedialogs.h"
#include "session.h"

#include <QBoxLayout>
#include <QComboBox>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <functional>
#include <optional>

namespace {

constexpr int kVisibleRole = Qt::UserRole + 1;
constexpr int kMaskRole = Qt::UserRole + 2;      // vignette du masque (QPixmap), absente sans masque
constexpr int kMaskStateRole = Qt::UserRole + 3; // bits : 1 activé, 2 lié, 4 cible
constexpr int kLinkWidth = 12;
constexpr int kLockRole = Qt::UserRole + 4; // bits de img::Lock
constexpr int kLockWidth = 22;
constexpr int kDepthRole = Qt::UserRole + 5;    // profondeur dans les groupes
constexpr int kGroupRole = Qt::UserRole + 6;    // 0 : calque ; 1 : groupe fermé ; 2 : groupe ouvert
constexpr int kSelectedRole = Qt::UserRole + 7; // sélectionné avec le calque actif
constexpr int kShownRole = Qt::UserRole + 8;    // faux : un groupe parent est masqué (œil estompé)
constexpr int kBackgroundRole = Qt::UserRole + 9; // calque Arrière-plan
constexpr int kIndent = 16, kArrowWidth = 16, kFolderW = 24;
constexpr int kEyeWidth = 30, kThumbW = 44, kThumbH = 34, kRowHeight = 42;

// Vignette d'un calque sur damier, échantillonnée dans les tuiles (peu coûteux même sur une grande image).
QPixmap thumbnail(const img::Layer& layer, int docW, int docH)
{
    const double scale = std::min(kThumbW / double(docW), kThumbH / double(docH));
    const int w = std::max(1, int(docW * scale)), h = std::max(1, int(docH * scale));
    QImage im(w, h, QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < h; ++y) {
        uchar* line = im.scanLine(y);
        for (int x = 0; x < w; ++x) {
            const img::Rgba8 c = layer.pixelAt(int((x + 0.5) / scale), int((y + 0.5) / scale));
            line[x * 4] = c.r;
            line[x * 4 + 1] = c.g;
            line[x * 4 + 2] = c.b;
            line[x * 4 + 3] = c.a;
        }
    }
    QPixmap pm(w, h);
    QPainter p(&pm);
    for (int y = 0; y < h; y += 6)
        for (int x = 0; x < w; x += 6) p.fillRect(x, y, 6, 6, ((x + y) / 6) % 2 ? QColor(0xcc, 0xcc, 0xcc) : Qt::white);
    p.drawImage(0, 0, im);
    return pm;
}

// Vignette d'un masque de fusion : ses gris.
QPixmap maskThumbnail(const img::LayerMask& mask, int docW, int docH)
{
    const double scale = std::min(kThumbW / double(docW), kThumbH / double(docH));
    const int w = std::max(1, int(docW * scale)), h = std::max(1, int(docH * scale));
    QImage im(w, h, QImage::Format_Grayscale8);
    for (int y = 0; y < h; ++y) {
        uchar* line = im.scanLine(y);
        for (int x = 0; x < w; ++x) line[x] = mask.value(int((x + 0.5) / scale), int((y + 0.5) / scale));
    }
    return QPixmap::fromImage(im);
}

class LayerDelegate : public QStyledItemDelegate {
public:
    using Clicked = std::function<void(int row, LayersPanel::Click)>;
    LayerDelegate(QObject* parent, Clicked clicked) : QStyledItemDelegate(parent), clicked_(std::move(clicked)) {}

    static bool hasMask(const QModelIndex& index) { return !index.data(kMaskRole).isNull(); }
    static bool isGroup(const QModelIndex& index) { return index.data(kGroupRole).toInt() != 0; }
    static int left(const QRect& row, const QModelIndex& index) { return row.left() + kEyeWidth + 6 + index.data(kDepthRole).toInt() * kIndent; }
    // Triangle d'un groupe, devant son dossier
    static QRect arrowBox(const QRect& row, const QModelIndex& index) { return {left(row, index) - 2, row.top(), kArrowWidth, row.height()}; }
    static QRect layerBox(const QRect& row, const QModelIndex& index)
    {
        if (isGroup(index)) return {left(row, index) + kArrowWidth, row.center().y() - kThumbH / 2, kFolderW, kThumbH};
        return {left(row, index), row.center().y() - kThumbH / 2, kThumbW, kThumbH};
    }
    static QRect maskBox(const QRect& row, const QModelIndex& index)
    {
        const QRect b = layerBox(row, index);
        return {b.right() + 1 + kLinkWidth, b.top(), kThumbW, kThumbH};
    }
    static QRect lockBox(const QRect& row) { return {row.right() - kLockWidth, row.top(), kLockWidth, row.height()}; }
    static QRect nameRect(const QRect& row, const QModelIndex& index)
    {
        const int x = (hasMask(index) ? maskBox(row, index) : layerBox(row, index)).right() + 9;
        return {x, row.top(), row.right() - kLockWidth - 4 - x, row.height()};
    }

    // Vignette centrée dans sa case, avec un cadre ; la cible des outils a un cadre blanc doublé.
    static void drawThumb(QPainter* p, const QRect& box, const QPixmap& thumb, bool target, bool selected)
    {
        const QRect r(box.center().x() - thumb.width() / 2, box.center().y() - thumb.height() / 2, thumb.width(), thumb.height());
        p->drawPixmap(r.topLeft(), thumb);
        p->setPen(target && selected ? Qt::white : QColor(0x1c, 0x1c, 0x1e));
        p->drawRect(r.adjusted(-1, -1, 0, 0));
        if (target && selected) p->drawRect(r.adjusted(-3, -3, 2, 2));
    }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {120, kRowHeight}; }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index) const override
    {
        const QRect r = opt.rect;
        const bool selected = (opt.state & QStyle::State_Selected) || index.data(kSelectedRole).toBool();
        p->fillRect(r, selected ? QColor(0x4a, 0x4a, 0x50) : QColor(0x33, 0x33, 0x37));
        p->setPen(QColor(0x1c, 0x1c, 0x1e));
        p->drawLine(r.bottomLeft(), r.bottomRight());
        p->drawLine(r.left() + kEyeWidth, r.top(), r.left() + kEyeWidth, r.bottom());

        if (index.data(kVisibleRole).toBool()) // œil estompé quand un groupe parent est masqué
            p->drawPixmap(r.left() + (kEyeWidth - 16) / 2, r.center().y() - 8,
                          icons::pixmap(QStringLiteral("eye"), 16, index.data(kShownRole).toBool() ? QColor(0xd2, 0xd2, 0xd6) : QColor(0x6a, 0x6a, 0x70)));

        const bool mask = hasMask(index);
        const int state = index.data(kMaskStateRole).toInt();
        if (isGroup(index)) { // triangle et dossier
            const QRect a = arrowBox(r, index);
            const QString arrow = index.data(kGroupRole).toInt() == 2 ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right");
            p->drawPixmap(a.center().x() - 6, a.center().y() - 6, icons::pixmap(arrow, 12, QColor(0xd2, 0xd2, 0xd6)));
            const QRect f = layerBox(r, index);
            p->drawPixmap(f.center().x() - 9, f.center().y() - 9, icons::pixmap(QStringLiteral("folder"), 18, QColor(0xd2, 0xd2, 0xd6)));
            if (mask && selected && !(state & 4)) { // le groupe est la cible (et non son masque)
                p->setPen(Qt::white);
                p->drawRect(f.adjusted(-1, 3, 0, -4));
            }
        } else {
            drawThumb(p, layerBox(r, index), index.data(Qt::DecorationRole).value<QPixmap>(), !(state & 4), selected);
        }
        if (mask) {
            const QRect box = maskBox(r, index);
            drawThumb(p, box, index.data(kMaskRole).value<QPixmap>(), state & 4, selected);
            if (state & 2) // chaînon entre les deux vignettes : masque lié
                p->drawPixmap(box.left() - kLinkWidth + 1, r.center().y() - 5, icons::pixmap(QStringLiteral("link"), 10, QColor(0xd2, 0xd2, 0xd6)));
            if (!(state & 1)) { // masque désactivé : croix rouge
                p->setPen(QPen(QColor(0xe0, 0x30, 0x30), 2));
                p->drawLine(box.topLeft() + QPoint(4, 4), box.bottomRight() - QPoint(4, 4));
                p->drawLine(box.topRight() + QPoint(-4, 4), box.bottomLeft() + QPoint(4, -4));
            }
        }

        // Cadenas au bout de la ligne : plein pour « Tout verrouiller », estompé pour un verrou partiel
        const bool background = index.data(kBackgroundRole).toBool();
        if (const int locks = index.data(kLockRole).toInt(); locks || background) {
            const QColor c = (locks & img::LockAll) || background ? QColor(0xd2, 0xd2, 0xd6) : QColor(0x8a, 0x8a, 0x90);
            p->drawPixmap(r.right() - kLockWidth + 2, r.center().y() - 7, icons::pixmap(QStringLiteral("lock"), 14, c));
        }
        p->setPen(QColor(0xdc, 0xdc, 0xde));
        const QRect name = nameRect(r, index);
        // Comme dans Photoshop, le nom de l'arrière-plan est en italique
        QFont font = opt.font;
        font.setItalic(background);
        p->setFont(font);
        p->drawText(name, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(font).elidedText(index.data().toString(), Qt::ElideRight, name.width()));
    }

    // Clic dans la colonne de l'œil : affiche ou masque le calque.
    bool editorEvent(QEvent* e, QAbstractItemModel* model, const QStyleOptionViewItem& opt, const QModelIndex& index) override
    {
        if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonDblClick) {
            auto* me = static_cast<QMouseEvent*>(e);
            if (me->button() == Qt::LeftButton && me->position().x() < opt.rect.left() + kEyeWidth) {
                if (e->type() == QEvent::MouseButtonPress) model->setData(index, !index.data(kVisibleRole).toBool(), kVisibleRole);
                return true;
            }
            // Vignettes : la ligne est d'abord choisie par la liste, l'action suit
            const QPoint pos = me->position().toPoint();
            const bool ctrl = me->modifiers() & Qt::ControlModifier, shift = me->modifiers() & Qt::ShiftModifier;
            const QRect r = opt.rect;
            std::optional<LayersPanel::Click> what;
            const bool background = index.data(kBackgroundRole).toBool();
            if (me->button() != Qt::LeftButton) {
            } else if (background && lockBox(r).contains(pos)) {
                what = LayersPanel::Click::Unlock;
            } else if (background && e->type() == QEvent::MouseButtonDblClick && !layerBox(r, index).contains(pos)) {
                what = LayersPanel::Click::FromBackground; // au lieu de renommer
            } else if (isGroup(index) && arrowBox(r, index).contains(pos)) {
                what = LayersPanel::Click::Expand;
            } else if (!isGroup(index) && layerBox(r, index).contains(pos)) {
                what = ctrl ? LayersPanel::Click::SelectPixels : shift ? LayersPanel::Click::Range : LayersPanel::Click::LayerThumb;
            } else if (hasMask(index) && maskBox(r, index).contains(pos)) {
                what = ctrl ? LayersPanel::Click::SelectMask : shift ? LayersPanel::Click::MaskToggle : LayersPanel::Click::MaskThumb;
            } else if (hasMask(index) && pos.x() >= layerBox(r, index).right() && pos.x() < maskBox(r, index).left()) {
                what = LayersPanel::Click::Link;
            } else if (ctrl || shift) { // reste de la ligne : sélection de plusieurs calques
                what = ctrl ? LayersPanel::Click::Toggle : LayersPanel::Click::Range;
            } else if (isGroup(index) && layerBox(r, index).contains(pos)) {
                what = LayersPanel::Click::LayerThumb;
            }
            if (what) {
                using C = LayersPanel::Click;
                if (e->type() == QEvent::MouseButtonPress || *what == C::FromBackground) clicked_(index.row(), *what);
                // La liste ne change pas sa ligne courante quand le clic sélectionne plusieurs calques ou ouvre un groupe
                return e->type() == QEvent::MouseButtonDblClick || (*what != C::LayerThumb);
            }
        }
        return QStyledItemDelegate::editorEvent(e, model, opt, index);
    }

    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& opt, const QModelIndex& index) const override
    {
        const QRect r = nameRect(opt.rect, index);
        editor->setGeometry(r.left(), r.center().y() - 12, r.width(), 24);
    }

private:
    Clicked clicked_;
};

QToolButton* smallButton(const char* icon, const QString& tip, bool enabled)
{
    auto* b = new QToolButton;
    b->setIcon(icons::get(QLatin1String(icon)));
    b->setIconSize({16, 16});
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setEnabled(enabled);
    return b;
}

} // namespace

LayersPanel::LayersPanel(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 4, 0, 0);
    root->setSpacing(4);

    header_ = new QWidget;
    auto* head = new QVBoxLayout(header_);
    head->setContentsMargins(6, 0, 6, 0);
    head->setSpacing(4);

    // Ligne 1 : filtre des calques (pas encore fait)
    auto* filter = new QHBoxLayout;
    auto* kind = new QComboBox;
    kind->addItem(icons::get(QStringLiteral("search")), tr("Type"));
    kind->setEnabled(false);
    filter->addWidget(kind);
    filter->addWidget(smallButton("image", tr("Filtre pour les calques de pixels"), false));
    filter->addWidget(smallButton("contrast", tr("Filtre pour les calques de réglage"), false));
    filter->addWidget(smallButton("type", tr("Filtre pour les calques de texte"), false));
    filter->addWidget(smallButton("shapes", tr("Filtre pour les calques de forme"), false));
    filter->addWidget(smallButton("layers", tr("Filtre pour les objets dynamiques"), false));
    filter->addStretch();
    head->addLayout(filter);

    // Ligne 2 : mode de fusion et opacité. Ordre et groupes du menu de Photoshop.
    auto* blendRow = new QHBoxLayout;
    blend_ = new QComboBox;
    blend_->setToolTip(tr("Définir le mode de fusion du calque"));
    fillBlendModes(blend_);
    opacity_ = new QSpinBox;
    opacity_->setRange(0, 100);
    opacity_->setSuffix(QStringLiteral(" %"));
    opacity_->setFixedWidth(64);
    blendRow->addWidget(blend_, 1);
    blendRow->addWidget(new QLabel(tr("Opacité :")));
    blendRow->addWidget(opacity_);
    head->addLayout(blendRow);

    // Ligne 3 : verrous et fond (pas encore faits)
    auto* lockRow = new QHBoxLayout;
    lockRow->addWidget(new QLabel(tr("Verrou :")));
    locks_[0] = smallButton("grid-2x2", tr("Verrouiller les pixels transparents"), true);
    locks_[1] = smallButton("brush", tr("Verrouiller les pixels de l'image"), true);
    locks_[2] = smallButton("move", tr("Verrouiller la position"), true);
    locks_[3] = smallButton("lock", tr("Tout verrouiller"), true);
    for (QToolButton* b : locks_) b->setCheckable(true);
    lockRow->addWidget(locks_[0]);
    lockRow->addWidget(locks_[1]);
    lockRow->addWidget(locks_[2]);
    lockRow->addWidget(smallButton("frame", tr("Empêcher l'imbrication automatique dans les plans de travail"), false));
    lockRow->addWidget(locks_[3]);
    lockRow->addStretch();
    lockRow->addWidget(new QLabel(tr("Fond :")));
    auto* fill = new QSpinBox;
    fill->setRange(0, 100);
    fill->setValue(100);
    fill->setSuffix(QStringLiteral(" %"));
    fill->setFixedWidth(64);
    fill->setEnabled(false);
    lockRow->addWidget(fill);
    head->addLayout(lockRow);
    root->addWidget(header_);

    list_ = new QListWidget;
    // Les actions des vignettes passent après le changement de calque actif que le clic provoque
    list_->setItemDelegate(new LayerDelegate(list_, [this](int row, Click what) {
        QTimer::singleShot(0, this, [this, row, what] { clicked(row, what); });
    }));
    list_->setEditTriggers(QAbstractItemView::DoubleClicked);
    list_->setDragDropMode(QAbstractItemView::InternalMove);
    list_->setFrameShape(QFrame::NoFrame);
    list_->setStyleSheet(QStringLiteral("QListWidget { background: #2b2b2e; }"));
    root->addWidget(list_, 1);

    // Boutons du bas, dans l'ordre de Photoshop
    footer_ = new QWidget;
    auto* foot = new QHBoxLayout(footer_);
    foot->setContentsMargins(6, 2, 6, 4);
    foot->addStretch();
    foot->addWidget(smallButton("link", tr("Lier les calques"), false));
    auto* fx = new QToolButton;
    fx->setText(QStringLiteral("fx"));
    fx->setToolTip(tr("Ajouter un style de calque"));
    fx->setAutoRaise(true);
    fx->setEnabled(false);
    foot->addWidget(fx);
    QToolButton* addMask = addMask_ = smallButton("circle-dot", tr("Ajouter un masque de fusion"), true);
    foot->addWidget(addMask);
    foot->addWidget(smallButton("contrast", tr("Créer un calque de remplissage ou de réglage"), false));
    QToolButton* addGroup = smallButton("folder", tr("Créer un groupe"), true);
    foot->addWidget(addGroup);
    QToolButton* add = smallButton("square-plus", tr("Créer un calque"), true);
    QToolButton* remove = smallButton("trash-2", tr("Supprimer le calque"), true);
    foot->addWidget(add);
    foot->addWidget(remove);
    root->addWidget(footer_);

    opacityCommit_ = new QTimer(this);
    opacityCommit_->setSingleShot(true);
    opacityCommit_->setInterval(400);

    // Ajouter un masque : il fait apparaître la sélection s'il y en a une, sinon tout ; Alt : il masque
    connect(addMask, &QToolButton::clicked, this, [this] {
        if (!session_) return;
        const bool alt = QGuiApplication::keyboardModifiers() & Qt::AltModifier, selected = session_->doc().hasSelection();
        using K = Session::MaskKind;
        session_->addMask(selected ? (alt ? K::HideSelection : K::RevealSelection) : (alt ? K::HideAll : K::RevealAll));
    });
    // Chaque bouton de verrou change un bit du calque actif
    static constexpr uint8_t kBits[4] = {img::LockTransparency, img::LockPixels, img::LockPosition, img::LockAll};
    for (int k = 0; k < 4; ++k)
        connect(locks_[k], &QToolButton::clicked, this, [this, k](bool on) {
            if (!session_ || !session_->doc().activeLayer()) return;
            const uint8_t now = session_->doc().activeLayer()->locks;
            session_->setLayerLocks(session_->doc().active(), on ? now | kBits[k] : now & ~kBits[k]);
        });
    connect(add, &QToolButton::clicked, this, [this] {
        if (session_) session_->addLayer();
    });
    connect(addGroup, &QToolButton::clicked, this, [this] {
        if (session_) session_->newGroup(session_->nextGroupName());
    });
    connect(remove, &QToolButton::clicked, this, [this] {
        if (!session_) return;
        bool withContent = true;
        if (session_->activeIsGroup() && session_->doc().selectedLayers().size() == 1) {
            const auto answer = askDeleteGroup(this);
            if (!answer) return;
            withContent = *answer;
        }
        session_->removeLayer(withContent);
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (session_ && row >= 0) session_->setActiveLayer(layerIndexOfRow(row));
    });
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!session_) return;
        const int i = layerIndexOfRow(list_->row(item));
        const bool visible = item->data(kVisibleRole).toBool();
        const QString name = item->text();
        session_->setLayerVisible(i, visible);
        session_->renameLayer(i, name);
    });
    // Glisser un calque dans la liste change sa place dans la pile.
    connect(list_->model(), &QAbstractItemModel::rowsMoved, this, [this](const QModelIndex&, int start, int, const QModelIndex&, int dest) {
        if (session_) dropped(start, dest > start ? dest - 1 : dest);
    });
    connect(blend_, &QComboBox::activated, this, [this](int index) {
        if (session_) session_->setLayerBlend(session_->doc().active(), static_cast<img::BlendMode>(blend_->itemData(index).toInt()));
    });
    connect(opacity_, &QSpinBox::valueChanged, this, [this](int v) {
        if (!session_) return;
        session_->setLayerOpacity(session_->doc().active(), v);
        opacityCommit_->start();
    });
    connect(opacityCommit_, &QTimer::timeout, this, [this] {
        if (session_) session_->commitLayerOpacity();
    });
    rebuild();
}

int LayersPanel::layerIndexOfRow(int row) const
{
    return row >= 0 && row < static_cast<int>(rows_.size()) ? rows_[static_cast<size_t>(row)] : -1;
}

std::vector<int> LayersPanel::visibleLayers() const
{
    std::vector<int> out;
    if (!session_) return out;
    const img::Document& doc = session_->doc();
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        bool hidden = false;
        for (int p = doc.parentOf(i); p >= 0 && !hidden; p = doc.parentOf(p)) hidden = !doc.layers()[static_cast<size_t>(p)].expanded;
        if (!hidden) out.push_back(i);
    }
    return out;
}

// La ligne start (calque i) a été posée à la ligne toRow. On regarde les lignes qui l'entourent maintenant :
// juste sous un groupe ouvert, il entre en haut de ce groupe ; sinon il se place juste au-dessus du calque
// du dessous, à sa profondeur ; tout en bas, au bas de la pile.
void LayersPanel::dropped(int start, int toRow)
{
    std::vector<int> rows = rows_;
    const int i = rows[static_cast<size_t>(start)];
    rows.erase(rows.begin() + start);
    const img::Document& doc = session_->doc();
    const int above = toRow > 0 ? rows[static_cast<size_t>(toRow - 1)] : -1;
    const int below = toRow < static_cast<int>(rows.size()) ? rows[static_cast<size_t>(toRow)] : -1;
    int pos = 0, depth = 0; // pos : index d'insertion, le bloc encore en place
    if (above >= 0 && doc.isGroup(above) && doc.layers()[static_cast<size_t>(above)].expanded) {
        pos = above;
        depth = doc.depth(above) + 1;
    } else if (below >= 0) {
        pos = below + 1;
        depth = doc.depth(below);
    }
    const int s = doc.subtreeStart(i), count = i - s + 1;
    if (pos > s && pos <= i) { // dans son propre contenu
        rebuild();
        return;
    }
    session_->moveLayerBlock(i, pos > i ? pos - count : pos, depth);
}

void LayersPanel::setSession(Session* session)
{
    if (session_ == session) return;
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    if (session_) {
        // Liste reconstruite après coup : jamais pendant qu'elle émet un de ses propres signaux.
        connect(session_, &Session::layersChanged, this, &LayersPanel::rebuild, Qt::QueuedConnection);
        connect(session_, &Session::historyChanged, this, &LayersPanel::updateThumbnails, Qt::QueuedConnection);
    }
    rebuild();
}

void LayersPanel::rebuild()
{
    const QSignalBlocker b1(list_), b2(blend_), b3(opacity_);
    list_->clear();
    const bool on = session_ != nullptr;
    for (QWidget* w : {header_, static_cast<QWidget*>(list_), footer_}) w->setEnabled(on);
    if (!on) return;

    img::Document& doc = session_->doc();
    rows_ = visibleLayers();
    for (int i : rows_) {
        const img::Layer& l = doc.layer(i);
        auto* item = new QListWidgetItem(QString::fromStdString(l.name), list_);
        item->setFlags((item->flags() | Qt::ItemIsEditable | Qt::ItemIsDragEnabled) & ~Qt::ItemIsDropEnabled);
        item->setData(kVisibleRole, l.visible);
        item->setData(kLockRole, l.locks);
        item->setData(kBackgroundRole, l.background);
        item->setData(kDepthRole, l.depth);
        item->setData(kGroupRole, l.group ? (l.expanded ? 2 : 1) : 0);
        item->setData(kSelectedRole, i != doc.active() && doc.isSelected(i));
        item->setData(kShownRole, doc.parentOf(i) < 0 || doc.shown(doc.parentOf(i)));
        if (!l.group) item->setData(Qt::DecorationRole, thumbnail(l, doc.width(), doc.height()));
        if (l.mask) {
            item->setData(kMaskRole, maskThumbnail(*l.mask, doc.width(), doc.height()));
            const bool target = i == doc.active() && session_->editingMask();
            item->setData(kMaskStateRole, (l.mask->enabled ? 1 : 0) | (l.mask->linked ? 2 : 0) | (target ? 4 : 0));
        }
    }
    // Le calque actif peut être dans un groupe fermé : aucune ligne n'est alors courante
    const auto at = std::find(rows_.begin(), rows_.end(), doc.active());
    list_->setCurrentRow(at == rows_.end() ? -1 : static_cast<int>(at - rows_.begin()));
    if (const img::Layer* a = doc.activeLayer()) {
        setPassThroughOffered(blend_, a->group);
        blend_->setCurrentIndex(blend_->findData(static_cast<int>(a->blend)));
        opacity_->setValue((a->opacity * 100 + 127) / 255);
        // « Tout verrouiller » coche les autres verrous et les grise, ainsi que le mode et l'opacité. L'arrière-plan
        // a ses pixels transparents et sa position verrouillés, et tous les verrous grisés, comme dans Photoshop.
        const bool all = a->locks & img::LockAll, background = a->background;
        static constexpr uint8_t kBits[3] = {img::LockTransparency, img::LockPixels, img::LockPosition};
        for (int k = 0; k < 3; ++k) {
            const QSignalBlocker b(locks_[k]);
            locks_[k]->setChecked(all || (a->locks & kBits[k]) || (background && k != 1));
            locks_[k]->setEnabled(!all && !background);
        }
        const QSignalBlocker b(locks_[3]);
        locks_[3]->setChecked(all);
        locks_[3]->setEnabled(!background);
        // Sur l'arrière-plan, changer le mode ou l'opacité le change en « Calque 0 » (comme PhotoCraft)
        blend_->setEnabled(!all);
        opacity_->setEnabled(!all);
    }
}

void LayersPanel::updateThumbnails()
{
    if (!session_) return;
    img::Document& doc = session_->doc();
    if (visibleLayers() != rows_ || static_cast<int>(rows_.size()) != list_->count()) return; // une reconstruction est en attente
    const QSignalBlocker block(list_);
    for (int row = 0; row < list_->count(); ++row) {
        const img::Layer& l = doc.layer(layerIndexOfRow(row));
        if (!l.group) list_->item(row)->setData(Qt::DecorationRole, thumbnail(l, doc.width(), doc.height()));
        if (l.mask) list_->item(row)->setData(kMaskRole, maskThumbnail(*l.mask, doc.width(), doc.height()));
    }
}

void LayersPanel::clicked(int row, Click what)
{
    if (!session_ || row < 0 || row >= list_->count()) return;
    const int i = layerIndexOfRow(row);
    if (what == Click::SelectPixels || what == Click::SelectMask) {
        session_->selectFromLayer(i, what == Click::SelectMask);
        return;
    }
    if (what == Click::Unlock) { // directement « Calque 0 », sans boîte de dialogue
        session_->setActiveLayer(i);
        session_->layerFromBackground(tr("Calque 0"));
        return;
    }
    if (what == Click::FromBackground) {
        session_->setActiveLayer(i);
        if (const auto l = askNewLayer(this, tr("Calque 0"))) session_->layerFromBackground(l->name, l->mode, l->opacity);
        return;
    }
    if (what == Click::Expand) {
        session_->setGroupExpanded(i, !session_->doc().layers()[static_cast<size_t>(i)].expanded);
        return;
    }
    if (what == Click::Toggle) {
        session_->toggleLayerSelected(i);
        return;
    }
    if (what == Click::Range) {
        session_->selectLayerRange(i, rows_);
        return;
    }
    session_->setActiveLayer(i);
    const img::Layer& l = session_->doc().layer(i);
    switch (what) {
    case Click::LayerThumb: session_->setEditingMask(false); break;
    case Click::MaskThumb: session_->setEditingMask(true); break;
    case Click::MaskToggle: session_->setMaskEnabled(!(l.mask && l.mask->enabled)); break;
    case Click::Link: session_->setMaskLinked(!(l.mask && l.mask->linked)); break;
    default: break;
    }
}
