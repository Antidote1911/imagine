#include "layerspanel.h"

#include "icons.h"
#include "session.h"

#include <QBoxLayout>
#include <QComboBox>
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

namespace {

constexpr int kVisibleRole = Qt::UserRole + 1;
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
            const img::Rgba8 c = layer.pixels.pixel(int((x + 0.5) / scale), int((y + 0.5) / scale));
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

class LayerDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    static QRect nameRect(const QRect& row) { return row.adjusted(kEyeWidth + kThumbW + 14, 0, -4, 0); }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {120, kRowHeight}; }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index) const override
    {
        const QRect r = opt.rect;
        const bool selected = opt.state & QStyle::State_Selected;
        p->fillRect(r, selected ? QColor(0x4a, 0x4a, 0x50) : QColor(0x33, 0x33, 0x37));
        p->setPen(QColor(0x1c, 0x1c, 0x1e));
        p->drawLine(r.bottomLeft(), r.bottomRight());
        p->drawLine(r.left() + kEyeWidth, r.top(), r.left() + kEyeWidth, r.bottom());

        if (index.data(kVisibleRole).toBool())
            p->drawPixmap(r.left() + (kEyeWidth - 16) / 2, r.center().y() - 8, icons::pixmap(QStringLiteral("eye"), 16, QColor(0xd2, 0xd2, 0xd6)));

        const QPixmap thumb = index.data(Qt::DecorationRole).value<QPixmap>();
        const QRect box(r.left() + kEyeWidth + 6, r.center().y() - kThumbH / 2, kThumbW, kThumbH);
        const QRect tr(box.center().x() - thumb.width() / 2, box.center().y() - thumb.height() / 2, thumb.width(), thumb.height());
        p->drawPixmap(tr.topLeft(), thumb);
        p->setPen(selected ? Qt::white : QColor(0x1c, 0x1c, 0x1e));
        p->drawRect(tr.adjusted(-1, -1, 0, 0));

        p->setPen(QColor(0xdc, 0xdc, 0xde));
        p->drawText(nameRect(r), Qt::AlignVCenter | Qt::AlignLeft, opt.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, nameRect(r).width()));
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
        }
        return QStyledItemDelegate::editorEvent(e, model, opt, index);
    }

    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& opt, const QModelIndex&) const override
    {
        const QRect r = nameRect(opt.rect);
        editor->setGeometry(r.left(), r.center().y() - 12, r.width(), 24);
    }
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
    using BM = img::BlendMode;
    const auto mode = [this](const QString& name, BM m) { blend_->addItem(name, static_cast<int>(m)); };
    mode(tr("Normal"), BM::Normal);
    blend_->insertSeparator(blend_->count());
    mode(tr("Obscurcir"), BM::Darken);
    mode(tr("Produit"), BM::Multiply);
    mode(tr("Densité couleur +"), BM::ColorBurn);
    blend_->insertSeparator(blend_->count());
    mode(tr("Eclaircir"), BM::Lighten);
    mode(tr("Superposition"), BM::Screen);
    mode(tr("Densité couleur -"), BM::ColorDodge);
    mode(tr("Densité linéaire - (Ajout)"), BM::Add);
    blend_->insertSeparator(blend_->count());
    mode(tr("Incrustation"), BM::Overlay);
    mode(tr("Lumière tamisée"), BM::SoftLight);
    mode(tr("Lumière crue"), BM::HardLight);
    blend_->insertSeparator(blend_->count());
    mode(tr("Différence"), BM::Difference);
    mode(tr("Exclusion"), BM::Exclusion);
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
    lockRow->addWidget(smallButton("grid-2x2", tr("Verrouiller les pixels transparents"), false));
    lockRow->addWidget(smallButton("brush", tr("Verrouiller les pixels de l'image"), false));
    lockRow->addWidget(smallButton("move", tr("Verrouiller la position"), false));
    lockRow->addWidget(smallButton("frame", tr("Empêcher l'imbrication automatique dans les plans de travail"), false));
    lockRow->addWidget(smallButton("lock", tr("Tout verrouiller"), false));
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
    list_->setItemDelegate(new LayerDelegate(list_));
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
    foot->addWidget(smallButton("circle-dot", tr("Ajouter un masque de fusion"), false));
    foot->addWidget(smallButton("contrast", tr("Créer un calque de remplissage ou de réglage"), false));
    foot->addWidget(smallButton("folder", tr("Créer un groupe"), false));
    QToolButton* add = smallButton("square-plus", tr("Créer un calque"), true);
    QToolButton* remove = smallButton("trash-2", tr("Supprimer le calque"), true);
    foot->addWidget(add);
    foot->addWidget(remove);
    root->addWidget(footer_);

    opacityCommit_ = new QTimer(this);
    opacityCommit_->setSingleShot(true);
    opacityCommit_->setInterval(400);

    connect(add, &QToolButton::clicked, this, [this] {
        if (session_) session_->addLayer();
    });
    connect(remove, &QToolButton::clicked, this, [this] {
        if (session_) session_->removeLayer();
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
        if (!session_) return;
        const int n = list_->count(), toRow = dest > start ? dest - 1 : dest;
        session_->moveLayerTo(n - 1 - start, n - 1 - toRow);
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
    return list_->count() - 1 - row;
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
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const img::Layer& l = doc.layer(i);
        auto* item = new QListWidgetItem(QString::fromStdString(l.name), list_);
        item->setFlags((item->flags() | Qt::ItemIsEditable | Qt::ItemIsDragEnabled) & ~Qt::ItemIsDropEnabled);
        item->setData(kVisibleRole, l.visible);
        item->setData(Qt::DecorationRole, thumbnail(l, doc.width(), doc.height()));
    }
    list_->setCurrentRow(doc.layerCount() - 1 - doc.active());
    if (const img::Layer* a = doc.activeLayer()) {
        blend_->setCurrentIndex(blend_->findData(static_cast<int>(a->blend)));
        opacity_->setValue((a->opacity * 100 + 127) / 255);
    }
}

void LayersPanel::updateThumbnails()
{
    if (!session_) return;
    img::Document& doc = session_->doc();
    if (doc.layerCount() != list_->count()) return; // une reconstruction est en attente
    const QSignalBlocker block(list_);
    for (int row = 0; row < list_->count(); ++row)
        list_->item(row)->setData(Qt::DecorationRole, thumbnail(doc.layer(layerIndexOfRow(row)), doc.width(), doc.height()));
}
